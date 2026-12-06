// クリアの記念カード
//
// ノーマルモードでクリアしたとき、クリアした瞬間のゲーム画面（UI なし）を暗くした背景に、
// レベル名・作者・挑戦回数・ジャンプ数・時間・日付・自分のアイコンを並べた画像を作り、
// MOD のセーブフォルダの cards に PNG で保存する。少しあとに、できたカードを見せる。
#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Notification.hpp>

#include <ctime>
#include <filesystem>

#include "Cfg.hpp"

using namespace geode::prelude;

int jpGddlTier(int levelID); // ModLinks.cpp

namespace {

bool ja() { return jp::flag("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

std::filesystem::path cardDir() {
    auto dir = std::filesystem::path(Mod::get()->getSaveDir().native()) / "cards";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

CCLabelBMFont* label(std::string const& text, char const* font, float scale, CCPoint pos, CCPoint anchor = {0.f, 0.5f}, ccColor3B color = {255, 255, 255}) {
    auto l = CCLabelBMFont::create(text.c_str(), font);
    l->setScale(scale);
    l->setAnchorPoint(anchor);
    l->setPosition(pos);
    l->setColor(color);
    return l;
}

// 今のプレイヤーのアイコン（色・光つき）
SimplePlayer* playerIcon() {
    auto gm = GameManager::get();
    auto icon = SimplePlayer::create(gm->getPlayerFrame());
    icon->updatePlayerFrame(gm->getPlayerFrame(), IconType::Cube);
    icon->setColor(gm->colorForIdx(gm->getPlayerColor()));
    icon->setSecondColor(gm->colorForIdx(gm->getPlayerColor2()));
    if (gm->getPlayerGlow()) icon->setGlowOutline(gm->colorForIdx(gm->getPlayerGlowColor()));
    return icon;
}

// Level Thumbnails が保存しているそのレベルの画像（なければ空）。いちばん大きい（画質の高い）ものを選ぶ
std::filesystem::path ltThumbnail(GJGameLevel* level) {
    auto lt = Loader::get()->getLoadedMod("cdc.level_thumbnails");
    // webp を読むには ImagePlus が要る
    if (!lt || !Loader::get()->getLoadedMod("prevter.imageplus") || level->m_levelID.value() <= 0) return {};
    std::error_code ec;
    auto dir = std::filesystem::path(lt->getSaveDir().native()) / "cache";
    auto prefix = fmt::format("{}-", level->m_levelID.value());
    std::filesystem::path best;
    uintmax_t bestSize = 0;
    for (auto const& sub : std::filesystem::directory_iterator(dir, ec)) {
        if (!sub.is_directory(ec)) continue;
        for (auto const& f : std::filesystem::directory_iterator(sub.path(), ec)) {
            if (!f.path().filename().string().starts_with(prefix)) continue;
            auto size = f.file_size(ec);
            if (size > bestSize) {
                bestSize = size;
                best = f.path();
            }
        }
    }
    return best;
}

// カードを見せる
class CardPopup : public Popup {
    Ref<CCRenderTexture> m_rt;
    std::filesystem::path m_file;

    bool init(CCRenderTexture* rt, std::filesystem::path file) {
        if (!Popup::init(420.f, 290.f, "GJ_square05.png")) return false;
        m_rt = rt;
        m_file = std::move(file);
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(tr("クリアの記念カード", "Clear card"), "goldFont.fnt");
        title->setScale(0.6f);
        title->setPosition({size.width / 2, size.height - 18.f});
        m_mainLayer->addChild(title);
        auto spr = CCSprite::createWithTexture(rt->getSprite()->getTexture());
        spr->setFlipY(true);
        float sc = std::min((size.width - 30.f) / spr->getContentSize().width, (size.height - 90.f) / spr->getContentSize().height);
        spr->setScale(sc);
        spr->setPosition({size.width / 2, size.height / 2 + 6.f});
        m_mainLayer->addChild(spr);
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu);
        auto folderSpr = ButtonSprite::create(tr("フォルダを開く", "Open folder"), "goldFont.fnt", "GJ_button_01.png", 0.8f);
        folderSpr->setScale(0.55f);
        auto folderBtn = CCMenuItemSpriteExtra::create(folderSpr, this, menu_selector(CardPopup::onFolder));
        folderBtn->setPosition({size.width / 2, 22.f});
        menu->addChild(folderBtn);
        return true;
    }

    void onFolder(CCObject*) { utils::file::openFolder(m_file.parent_path().string()); }

public:
    static CardPopup* create(CCRenderTexture* rt, std::filesystem::path file) {
        auto ret = new CardPopup();
        if (ret->init(rt, std::move(file))) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

// カードを作って保存する。作った画像（表示用）と保存先を返す
std::pair<Ref<CCRenderTexture>, std::filesystem::path> makeCard(PlayLayer* pl) {
    auto win = CCDirector::sharedDirector()->getWinSize();
    auto level = pl->m_level;

    // 1. 背景: いまのゲーム画面（PlayLayer だけ。クリアの画面や UI は入れない）
    auto bgRt = CCRenderTexture::create(int(win.width), int(win.height), kCCTexture2DPixelFormat_RGBA8888);
    if (!bgRt) return {};
    bool uiVisible = pl->m_uiLayer && pl->m_uiLayer->isVisible();
    if (pl->m_uiLayer) pl->m_uiLayer->setVisible(false);
    bgRt->begin();
    pl->visit();
    bgRt->end();
    if (pl->m_uiLayer) pl->m_uiLayer->setVisible(uiVisible);

    // 2. カードを組み立てる
    auto card = CCNode::create();
    card->setContentSize(win);
    CCSprite* bg = nullptr;
    // Level Thumbnails の画像があれば、それを背景にする（設定）
    if (jp::flag("lt-card-bg")) {
        if (auto thumb = ltThumbnail(level); !thumb.empty()) {
            bg = CCSprite::create(thumb.string().c_str());
            if (bg) {
                auto cs = bg->getContentSize();
                bg->setScale(std::max(win.width / cs.width, win.height / cs.height)); // 画面を覆う大きさ
                bg->setPosition(win / 2);
            }
        }
    }
    if (!bg) {
        bg = CCSprite::createWithTexture(bgRt->getSprite()->getTexture());
        bg->setFlipY(true);
        bg->setPosition(win / 2);
        bg->setScale(win.width / bg->getContentSize().width);
    }
    card->addChild(bg);
    auto shade = CCLayerColor::create({0, 0, 0, 150}, win.width, win.height);
    card->addChild(shade);
    auto band = CCLayerColor::create({0, 0, 0, 120}, win.width, 92.f);
    band->setPosition({0.f, 28.f});
    card->addChild(band);
    auto accent = CCLayerColor::create({255, 120, 170, 255}, 4.f, 92.f);
    accent->setPosition({0.f, 28.f});
    card->addChild(accent);

    float left = 24.f;
    card->addChild(label("LEVEL COMPLETE", "goldFont.fnt", 0.75f, {left, win.height - 40.f}));
    auto nameLabel = label(std::string(level->m_levelName), "bigFont.fnt", 0.85f, {left, win.height - 80.f});
    float maxW = win.width - 130.f;
    if (nameLabel->getScaledContentSize().width > maxW) nameLabel->setScale(0.85f * maxW / nameLabel->getScaledContentSize().width);
    card->addChild(nameLabel);
    // GDDL Integration の Tier（入っていて、わかるときだけ）
    if (int tier = jp::flag("gddl-card") ? jpGddlTier(level->m_levelID.value()) : 0; tier > 0) {
        auto t = label(fmt::format("GDDL Tier {}", tier), "goldFont.fnt", 0.55f, {win.width - 80.f, win.height - 104.f}, {1.f, 0.5f});
        card->addChild(t);
    }
    if (!std::string(level->m_creatorName).empty()) {
        card->addChild(label(fmt::format("by {}", std::string(level->m_creatorName)), "chatFont.fnt", 0.8f, {left, win.height - 104.f}, {0.f, 0.5f}, {210, 210, 220}));
    }

    // 数字（挑戦回数・ジャンプ・時間・日付）
    int attempts = level->m_attempts.value();
    int secs = int(pl->m_attemptTime);
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    struct Stat { std::string head; std::string value; };
    Stat const stats[] = {
        {tr("挑戦回数", "Attempts"), fmt::format("{}", attempts)},
        {tr("ジャンプ", "Jumps"), fmt::format("{}", pl->m_jumps)},
        {tr("時間", "Time"), fmt::format("{}:{:02}", secs / 60, secs % 60)},
        {tr("日付", "Date"), fmt::format("{:04}/{:02}/{:02}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday)},
    };
    float colW = (win.width - left * 2) / 4.f;
    for (int i = 0; i < 4; ++i) {
        float x = left + colW * i;
        card->addChild(label(stats[i].head, "chatFont.fnt", 0.7f, {x, 96.f}, {0.f, 0.5f}, {200, 200, 210}));
        card->addChild(label(stats[i].value, "bigFont.fnt", 0.6f, {x, 66.f}));
    }

    // 右上: 自分のアイコン
    auto icon = playerIcon();
    icon->setScale(1.4f);
    icon->setPosition({win.width - 44.f, win.height - 56.f});
    card->addChild(icon);

    // 下: 小さく MOD の名前
    card->addChild(label("karuwaka super mod++", "chatFont.fnt", 0.5f, {win.width - 12.f, 12.f}, {1.f, 0.5f}, {170, 170, 185}));

    auto rt = CCRenderTexture::create(int(win.width), int(win.height), kCCTexture2DPixelFormat_RGBA8888);
    if (!rt) return {};
    rt->beginWithClear(0, 0, 0, 1);
    card->visit();
    rt->end();

    // 3. PNG で保存
    std::string safe = level->m_levelName;
    for (auto& c : safe) if (std::string_view("\\/:*?\"<>|").find(c) != std::string_view::npos) c = '_';
    auto file = cardDir() / fmt::format("{}_{:04}{:02}{:02}-{:02}{:02}{:02}.png", safe,
        tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    auto img = rt->newCCImage(true);
    bool ok = img && img->saveToFile(file.string().c_str(), false);
    if (img) img->release();
    if (!ok) return {};
    return {rt, file};
}

} // namespace

class $modify(CCPlayLayer, PlayLayer) {
    void levelComplete() {
        bool make = jp::flag("clear-card") && !m_isPracticeMode && !m_isTestMode && m_level;
        PlayLayer::levelComplete();
        if (!make || m_isPracticeMode) return; // Noclip などで練習クリア扱いになったものは作らない
        auto [rt, file] = makeCard(this);
        if (!rt) {
            Notification::create(tr("記念カードを作れませんでした", "Couldn't make the clear card"), NotificationIcon::Error, 2.f)->show();
            return;
        }
        // クリアの画面が落ち着いてから見せる
        this->runAction(CCSequence::create(
            CCDelayTime::create(2.2f),
            CallFuncExt::create([rt = rt, file = file] {
                if (auto p = CardPopup::create(rt, file)) p->show();
            }),
            nullptr
        ));
    }
};
