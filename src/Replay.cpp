// クリアのリプレイ（記録・保存・再生・書き出し）
//
// 記録: ノーマルモードで 0% から遊んでいるあいだ、ボタンを押した・離したステップ（m_currentProgress）を覚える。
//   クリアしたら、その挑戦の入力を MOD のセーブフォルダの replays に .kpr ファイルとして保存する。
// 再生: レベル画面の「リプレイ」から選ぶと、同じステップで同じ入力を入れてクリアを再現する。
//   再生中は自分の入力は無視し、記録にも残らない（練習クリア扱い）。
// 書き出し: replays フォルダの .kpr を友だちに送り、相手の replays に置けば再生できる。
#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/NineSlice.hpp>

#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace geode::prelude;

namespace {

bool ja() { return Mod::get()->getSettingValue<bool>("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

struct Input {
    unsigned tick;
    bool down;
    int button;
    bool p1;
};

struct ReplayFile {
    int levelId = 0;
    std::string levelName;
    std::string date;
    std::vector<Input> inputs;
    std::filesystem::path path;
};

std::filesystem::path replayDir() {
    auto dir = std::filesystem::path(Mod::get()->getSaveDir().native()) / "replays";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

// 記録中の入力と、再生中のリプレイ
std::vector<Input> g_recording;
bool g_recordValid = false;      // この挑戦は 0% からのノーマルモードか
std::vector<Input> g_playback;   // 再生する入力
size_t g_playIndex = 0;
bool g_playing = false;          // 再生中か
bool g_injecting = false;        // 自分で入力を入れているところ
std::vector<Input> g_pending;    // 次にレベルを始めたら再生する入力

bool saveReplay(GJGameLevel* level, std::vector<Input> const& inputs) {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    auto date = fmt::format("{:04}-{:02}-{:02} {:02}:{:02}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
    std::string safe = level->m_levelName;
    for (auto& c : safe) if (std::string_view("\\/:*?\"<>| ").find(c) != std::string_view::npos) c = '_';
    auto file = replayDir() / fmt::format("{}_{}_{:04}{:02}{:02}-{:02}{:02}{:02}.kpr", level->m_levelID.value(), safe,
        tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    std::ofstream out(file, std::ios::binary);
    if (!out) return false;
    out << "karuwaka-replay 1\n";
    out << "level " << level->m_levelID.value() << "\n";
    out << "name " << std::string(level->m_levelName) << "\n";
    out << "date " << date << "\n";
    for (auto const& in : inputs) out << in.tick << " " << (in.down ? 1 : 0) << " " << in.button << " " << (in.p1 ? 1 : 0) << "\n";
    return out.good();
}

std::optional<ReplayFile> loadReplay(std::filesystem::path const& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::string line;
    if (!std::getline(in, line) || !line.starts_with("karuwaka-replay")) return std::nullopt;
    ReplayFile r;
    r.path = path;
    while (std::getline(in, line)) {
        if (line.starts_with("level ")) r.levelId = std::atoi(line.c_str() + 6);
        else if (line.starts_with("name ")) r.levelName = line.substr(5);
        else if (line.starts_with("date ")) r.date = line.substr(5);
        else {
            std::istringstream ls(line);
            unsigned tick;
            int down, button, p1;
            if (ls >> tick >> down >> button >> p1) r.inputs.push_back({tick, down != 0, button, p1 != 0});
        }
    }
    return r;
}

std::vector<ReplayFile> replaysFor(GJGameLevel* level) {
    std::vector<ReplayFile> out;
    std::error_code ec;
    for (auto const& e : std::filesystem::directory_iterator(replayDir(), ec)) {
        if (e.path().extension() != ".kpr") continue;
        auto r = loadReplay(e.path());
        if (!r) continue;
        bool match = level->m_levelID.value() > 0 ? r->levelId == level->m_levelID.value() : r->levelName == std::string(level->m_levelName);
        if (match) out.push_back(std::move(*r));
    }
    std::sort(out.begin(), out.end(), [](auto const& a, auto const& b) { return a.date > b.date; });
    return out;
}

// ---------- リプレイの一覧 ----------
class ReplayPopup : public Popup {
    Ref<GJGameLevel> m_level;
    std::vector<ReplayFile> m_list;

    bool init(GJGameLevel* level) {
        if (!Popup::init(360.f, 240.f, "GJ_square05.png")) return false;
        m_level = level;
        m_list = replaysFor(level);
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(tr("クリアのリプレイ", "Clear replays"), "goldFont.fnt");
        title->setScale(0.65f);
        title->setPosition({size.width / 2, size.height - 20.f});
        m_mainLayer->addChild(title);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu, 2);

        if (m_list.empty()) {
            auto l = CCLabelBMFont::create(tr("まだリプレイがありません。\nノーマルモードで 0% からクリアすると保存されます。",
                                              "No replays yet.\nBeat the level in normal mode from 0% to save one."), "chatFont.fnt");
            l->setScale(0.6f);
            l->setAlignment(kCCTextAlignmentCenter);
            l->setPosition({size.width / 2, size.height / 2 + 6.f});
            m_mainLayer->addChild(l);
        }
        float y = size.height - 50.f;
        for (size_t i = 0; i < m_list.size() && i < 6; ++i) {
            auto plate = NineSlice::create("square02b_001.png");
            plate->setContentSize({size.width - 24.f, 24.f});
            plate->setColor({0, 0, 0});
            plate->setOpacity(90);
            plate->setAnchorPoint({0.f, 0.5f});
            plate->setPosition({12.f, y});
            m_mainLayer->addChild(plate);
            auto l = CCLabelBMFont::create(fmt::format("{}   {} {}", m_list[i].date, m_list[i].inputs.size(),
                ja() ? "回の入力" : "inputs").c_str(), "chatFont.fnt");
            l->setScale(0.55f);
            l->setAnchorPoint({0.f, 0.5f});
            l->setPosition({20.f, y});
            m_mainLayer->addChild(l);
            auto spr = ButtonSprite::create(tr("再生", "Play"), "bigFont.fnt", "GJ_button_01.png", 0.6f);
            spr->setScale(0.4f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(ReplayPopup::onPlay));
            btn->setTag(int(i));
            btn->setPosition({size.width - 40.f, y});
            menu->addChild(btn);
            y -= 28.f;
        }

        // 下: フォルダを開く（書き出し・読み込み用）
        auto folderSpr = ButtonSprite::create(tr("フォルダを開く（書き出し・読み込み）", "Open folder (export / import)"), "goldFont.fnt", "GJ_button_04.png", 0.8f);
        folderSpr->setScale(0.5f);
        auto folderBtn = CCMenuItemSpriteExtra::create(folderSpr, this, menu_selector(ReplayPopup::onFolder));
        folderBtn->setPosition({size.width / 2, 24.f});
        menu->addChild(folderBtn);
        handleTouchPriority(this);
        return true;
    }

    void onPlay(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        if (i < 0 || size_t(i) >= m_list.size()) return;
        g_pending = m_list[i].inputs;
        Ref<GJGameLevel> level = m_level;
        this->onClose(nullptr);
        CCDirector::sharedDirector()->replaceScene(CCTransitionFade::create(0.5f, PlayLayer::scene(level, false)));
    }

    void onFolder(CCObject*) { utils::file::openFolder(replayDir().string()); }

public:
    static ReplayPopup* create(GJGameLevel* level) {
        auto ret = new ReplayPopup();
        if (ret->init(level)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

} // namespace

// リプレイを再生中か（記録しない判定・表示で使う）
bool jpReplayPlaying() { return g_playing; }

void jpOpenReplays(GJGameLevel* level) {
    if (!level) return;
    if (auto p = ReplayPopup::create(level)) p->show();
}

class $modify(RPBaseLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        auto pl = PlayLayer::get();
        if (g_playing && !g_injecting && pl == static_cast<GJBaseGameLayer*>(this)) return; // 再生中は自分の入力を無視
        if (pl == static_cast<GJBaseGameLayer*>(this) && !g_playing && g_recordValid) {
            g_recording.push_back({m_gameState.m_currentProgress, down, button, isPlayer1});
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (g_playing && PlayLayer::get() == static_cast<GJBaseGameLayer*>(this)) {
            unsigned now = m_gameState.m_currentProgress;
            while (g_playIndex < g_playback.size() && g_playback[g_playIndex].tick <= now) {
                auto const& in = g_playback[g_playIndex++];
                g_injecting = true;
                this->handleButton(in.down, in.button, in.p1);
                g_injecting = false;
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

class $modify(RPPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        g_playing = !g_pending.empty();
        g_playback = std::move(g_pending);
        g_pending.clear();
        g_playIndex = 0;
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        g_recording.clear();
        g_recordValid = !m_isPracticeMode && !m_isTestMode && !g_playing;
        if (g_playing) {
            auto label = CCLabelBMFont::create(ja() ? "リプレイ再生中" : "Replay", "bigFont.fnt");
            label->setScale(0.35f);
            label->setColor({120, 200, 255});
            auto win = CCDirector::sharedDirector()->getWinSize();
            label->setPosition({win.width / 2, win.height - 46.f});
            this->addChild(label, 1002);
        }
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        // 記録は「ノーマルモードで 0% から」の挑戦だけ
        g_recording.clear();
        g_recordValid = !m_isPracticeMode && !m_isTestMode && !g_playing;
        g_playIndex = 0; // 再生中なら最初から入れ直す
    }

    void togglePracticeMode(bool practice) {
        PlayLayer::togglePracticeMode(practice);
        if (practice) g_recordValid = false;
    }

    void levelComplete() {
        bool save = g_recordValid && !g_playing && !m_isPracticeMode && !m_isTestMode && !g_recording.empty()
            && Mod::get()->getSettingValue<bool>("save-replays");
        auto inputs = g_recording;
        PlayLayer::levelComplete();
        // Noclip などで練習クリア扱いになったものは保存しない
        if (save && !m_isPracticeMode && m_level) {
            bool ok = saveReplay(m_level, inputs);
            Notification::create(ok ? tr("クリアのリプレイを保存しました", "Saved a replay of your clear")
                                    : tr("リプレイを保存できませんでした", "Could not save the replay"),
                ok ? NotificationIcon::Success : NotificationIcon::Error)->show();
        }
        g_recordValid = false;
    }

    void onQuit() {
        g_playing = false;
        g_playback.clear();
        g_recordValid = false;
        PlayLayer::onQuit();
    }
};
