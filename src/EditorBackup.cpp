// エディターの自動バックアップ
//
// エディターで決めた分数ごとに、レベルの中身（圧縮したレベル文字列）を MOD のセーブフォルダの
// backups\<レベル名>\ に保存する（1 レベル 10 個まで、古いものから消す）。
// エディターのポーズ画面の「バックアップ」から一覧を開き、「戻す」で別のレベルとして作り直せる。
#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/modify/EditorPauseLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/NineSlice.hpp>

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "Cfg.hpp"

using namespace geode::prelude;

namespace {

bool ja() { return jp::flag("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

constexpr size_t kKeep = 10;

std::string safeName(std::string name) {
    for (auto& c : name) if (std::string_view("\\/:*?\"<>|").find(c) != std::string_view::npos) c = '_';
    if (name.empty()) name = "untitled";
    return name;
}

std::filesystem::path backupDir(GJGameLevel* level) {
    auto dir = std::filesystem::path(Mod::get()->getSaveDir().native()) / "backups";
    if (level) dir /= std::filesystem::path(std::u8string(reinterpret_cast<char8_t const*>(safeName(level->m_levelName).c_str())));
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::vector<std::filesystem::path> listBackups(GJGameLevel* level) {
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    for (auto const& e : std::filesystem::directory_iterator(backupDir(level), ec)) {
        if (e.path().extension() == ".kbak") out.push_back(e.path());
    }
    // 名前に日時が入っているので、名前の逆順＝新しい順
    std::sort(out.begin(), out.end(), [](auto const& a, auto const& b) { return a.filename() > b.filename(); });
    return out;
}

// いまのレベルを保存する
bool backupNow(bool notify) {
    auto lel = LevelEditorLayer::get();
    if (!lel || !lel->m_level) return false;
    auto raw = lel->getLevelString();
    if (raw.empty()) return false;
    auto data = ZipUtils::compressString(raw, false, 0, 11);

    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    auto file = backupDir(lel->m_level) / fmt::format("{:04}{:02}{:02}-{:02}{:02}{:02}.kbak",
        tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    {
        std::ofstream out(file, std::ios::binary);
        out << "karuwaka-backup 1\n";
        out << "song " << lel->m_level->m_songID << " " << lel->m_level->m_audioTrack << "\n";
        out << "data " << data << "\n";
        if (!out.good()) return false;
    }
    // 多すぎる分は古いものから消す
    auto all = listBackups(lel->m_level);
    std::error_code ec;
    for (size_t i = kKeep; i < all.size(); ++i) std::filesystem::remove(all[i], ec);
    if (notify) {
        Notification::create(tr("バックアップしました", "Backed up"), NotificationIcon::Success, 1.2f)->show();
    }
    return true;
}

// 「20261206-103000.kbak」→「12/06 10:30」
std::string prettyTime(std::filesystem::path const& p) {
    auto s = p.stem().string();
    if (s.size() < 15) return s;
    return fmt::format("{}/{} {}:{}", s.substr(4, 2), s.substr(6, 2), s.substr(9, 2), s.substr(11, 2));
}

// バックアップから、新しいレベルを作る
bool restoreBackup(std::filesystem::path const& file, std::string const& baseName) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    std::string line, data;
    int songID = 0, audioTrack = 0;
    while (std::getline(in, line)) {
        if (line.starts_with("song ")) {
            std::istringstream ls(line.substr(5));
            ls >> songID >> audioTrack;
        }
        else if (line.starts_with("data ")) data = line.substr(5);
    }
    if (data.empty()) return false;
    auto level = GameLevelManager::sharedState()->createNewLevel();
    if (!level) return false;
    level->m_levelName = fmt::format("{} ({})", baseName, prettyTime(file)).substr(0, 20);
    level->m_levelString = data;
    level->m_songID = songID;
    level->m_audioTrack = audioTrack;
    return true;
}

// ---------- 一覧 ----------
class BackupPopup : public Popup {
    Ref<GJGameLevel> m_level;
    std::vector<std::filesystem::path> m_list;

    bool init(GJGameLevel* level) {
        if (!Popup::init(340.f, 250.f, "GJ_square05.png")) return false;
        m_level = level;
        m_list = listBackups(level);
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(tr("バックアップ", "Backups"), "goldFont.fnt");
        title->setScale(0.65f);
        title->setPosition({size.width / 2, size.height - 20.f});
        m_mainLayer->addChild(title);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu, 2);

        if (m_list.empty()) {
            auto l = CCLabelBMFont::create(tr("まだバックアップがありません", "No backups yet"), "chatFont.fnt");
            l->setScale(0.6f);
            l->setPosition({size.width / 2, size.height / 2 + 10.f});
            m_mainLayer->addChild(l);
        }
        float y = size.height - 48.f;
        for (size_t i = 0; i < m_list.size() && i < 6; ++i) {
            auto plate = NineSlice::create("square02b_001.png");
            plate->setContentSize({size.width - 24.f, 24.f});
            plate->setColor({0, 0, 0});
            plate->setOpacity(90);
            plate->setAnchorPoint({0.f, 0.5f});
            plate->setPosition({12.f, y});
            m_mainLayer->addChild(plate);
            auto l = CCLabelBMFont::create(prettyTime(m_list[i]).c_str(), "chatFont.fnt");
            l->setScale(0.6f);
            l->setAnchorPoint({0.f, 0.5f});
            l->setPosition({22.f, y});
            m_mainLayer->addChild(l);
            auto spr = ButtonSprite::create(tr("戻す", "Restore"), "bigFont.fnt", "GJ_button_01.png", 0.6f);
            spr->setScale(0.4f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(BackupPopup::onRestore));
            btn->setTag(int(i));
            btn->setPosition({size.width - 44.f, y});
            menu->addChild(btn);
            y -= 27.f;
        }

        auto nowSpr = ButtonSprite::create(tr("いま保存", "Back up now"), "goldFont.fnt", "GJ_button_01.png", 0.8f);
        nowSpr->setScale(0.5f);
        auto nowBtn = CCMenuItemSpriteExtra::create(nowSpr, this, menu_selector(BackupPopup::onNow));
        nowBtn->setPosition({size.width / 2 - 60.f, 24.f});
        menu->addChild(nowBtn);
        auto folderSpr = ButtonSprite::create(tr("フォルダを開く", "Open folder"), "goldFont.fnt", "GJ_button_04.png", 0.8f);
        folderSpr->setScale(0.5f);
        auto folderBtn = CCMenuItemSpriteExtra::create(folderSpr, this, menu_selector(BackupPopup::onFolder));
        folderBtn->setPosition({size.width / 2 + 60.f, 24.f});
        menu->addChild(folderBtn);
        handleTouchPriority(this);
        return true;
    }

    void onRestore(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        if (i < 0 || size_t(i) >= m_list.size()) return;
        bool ok = restoreBackup(m_list[i], std::string(m_level->m_levelName));
        if (ok) {
            createQuickPopup(tr("戻しました", "Restored"),
                tr("バックアップを、新しいレベルとして「作成したレベル」に作りました。\n今のレベルはそのままです。",
                   "The backup was created as a new level in your created levels.\nThe current level is unchanged."),
                "OK", nullptr, [](FLAlertLayer*, bool) {});
        }
        else {
            Notification::create(tr("戻せませんでした", "Couldn't restore"), NotificationIcon::Error, 2.f)->show();
        }
    }

    void onNow(CCObject*) {
        if (backupNow(true)) {
            Ref<GJGameLevel> level = m_level;
            this->onClose(nullptr);
            if (auto p = BackupPopup::create(level)) p->show();
        }
    }

    void onFolder(CCObject*) { utils::file::openFolder(backupDir(m_level).string()); }

public:
    static BackupPopup* create(GJGameLevel* level) {
        auto ret = new BackupPopup();
        if (ret->init(level)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

// 時間を数えて、決めた分数ごとに保存する
class BackupTimer : public CCNode {
    float m_elapsed = 0.f;

public:
    static BackupTimer* create() {
        auto ret = new BackupTimer();
        if (ret->init()) {
            ret->autorelease();
            ret->schedule(schedule_selector(BackupTimer::tick), 1.f);
            return ret;
        }
        delete ret;
        return nullptr;
    }

    void tick(float dt) {
        if (!jp::flag("editor-autobackup")) {
            m_elapsed = 0.f;
            return;
        }
        auto lel = LevelEditorLayer::get();
        if (!lel) return;
        // テストプレイ中は保存しない（オブジェクトが動いているため）
        if (lel->m_playbackMode != PlaybackMode::Not) return;
        m_elapsed += dt;
        float limit = float(std::clamp<int64_t>(jp::integer("editor-backup-minutes"), 1, 60)) * 60.f;
        if (m_elapsed >= limit) {
            m_elapsed = 0.f;
            backupNow(true);
        }
    }
};

} // namespace

void jpOpenBackups() {
    auto lel = LevelEditorLayer::get();
    if (!lel || !lel->m_level) return;
    if (auto p = BackupPopup::create(lel->m_level)) p->show();
}

class $modify(EBEditorUI, EditorUI) {
    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;
        if (auto t = BackupTimer::create()) {
            t->setID("backup-timer"_spr);
            this->addChild(t);
        }
        return true;
    }
};

// エディターのポーズ画面に「バックアップ」ボタン（メモの上）
class $modify(EBPauseLayer, EditorPauseLayer) {
    void customSetup() {
        EditorPauseLayer::customSetup();
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("editor-backup-menu"_spr);
        menu->setPosition({0, 0});
        auto spr = ButtonSprite::create(tr("バックアップ", "Backups"), "goldFont.fnt", "GJ_button_04.png", 0.8f);
        spr->setScale(0.6f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(EBPauseLayer::onKaruwakaBackups));
        btn->setPosition({win.width - 60.f, 52.f});
        menu->addChild(btn);
        this->addChild(menu, 10);
    }

    void onKaruwakaBackups(CCObject*) { jpOpenBackups(); }
};
