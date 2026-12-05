// レベルのサムネイル（自分で遊んだレベルの画面を自動で撮る）
//
// 撮る: レベルを遊び始めて 1.5 秒ほどのところで、UI（進行バー・％・ボタン・この MOD の表示）を隠した
//   画面を小さく撮って、MOD のセーブフォルダの thumbnails に「レベル ID.png」で保存する（1 レベル 1 枚）。
// 出す: レベル一覧の各レベルの背景・レベル画面の背景・レベルのツールの「プレビュー」。
//   Level Thumbnails MOD が入っているときは、一覧と背景はそちらに任せて、ここでは描かない。
#include <Geode/Geode.hpp>
#include <Geode/modify/LevelCell.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Notification.hpp>

#include <filesystem>
#include <unordered_set>

#include "Cfg.hpp"

using namespace geode::prelude;

namespace {

bool ja() { return jp::flag("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

std::filesystem::path thumbDir() {
    auto dir = std::filesystem::path(Mod::get()->getSaveDir().native()) / "thumbnails";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::filesystem::path thumbPath(GJGameLevel* l) {
    int id = l->m_levelID.value();
    if (id > 0) return thumbDir() / fmt::format("{}.png", id);
    return thumbDir() / fmt::format("local_{:08x}.png", std::hash<std::string>{}(std::string(l->m_levelName)) & 0xffffffff);
}

bool hasThumb(GJGameLevel* l) {
    std::error_code ec;
    return l && std::filesystem::exists(thumbPath(l), ec);
}

// サムネイルの画像（撮り直したら読み込み直す）
std::unordered_set<std::string> g_stale;

CCTexture2D* thumbTexture(GJGameLevel* l) {
    if (!hasThumb(l)) return nullptr;
    auto path = thumbPath(l).string();
    auto cache = CCTextureCache::sharedTextureCache();
    if (g_stale.erase(path)) cache->removeTextureForKey(path.c_str());
    return cache->addImage(path.c_str(), false);
}

bool otherThumbModLoaded() {
    return Loader::get()->isModLoaded("cdc.level_thumbnails");
}

// 撮り直しを頼まれたレベル
std::unordered_set<int> g_retake;

// 今の画面を UI なしで撮って保存する
bool captureThumb(PlayLayer* pl) {
    auto director = CCDirector::sharedDirector();
    auto scene = director->getRunningScene();
    if (!scene || !pl->m_level) return false;

    // UI を一時的に隠す（画面に映る前に戻すので、ちらつかない）
    std::vector<std::pair<CCNode*, bool>> hidden;
    auto hide = [&](CCNode* n) {
        if (!n) return;
        hidden.push_back({n, n->isVisible()});
        n->setVisible(false);
    };
    hide(pl->m_uiLayer);
    hide(pl->m_progressBar);
    hide(pl->m_percentageLabel);
    hide(pl->getChildByID("overlay"_spr));
    for (auto child : CCArrayExt<CCNode*>(scene->getChildren())) {
        if (child != pl) hide(child); // ポップアップなど
    }

    // 画面の 1/3 の大きさで撮る
    auto win = director->getWinSize();
    float s = 1.f / 3.f;
    auto rt = CCRenderTexture::create(int(win.width * s), int(win.height * s), kCCTexture2DPixelFormat_RGBA8888);
    bool ok = false;
    if (rt) {
        auto oldScale = scene->getScale();
        auto oldAnchor = scene->getAnchorPoint();
        auto oldPos = scene->getPosition();
        scene->setAnchorPoint({0.f, 0.f});
        scene->setPosition({0.f, 0.f});
        scene->setScale(s);
        rt->begin();
        scene->visit();
        rt->end();
        scene->setScale(oldScale);
        scene->setAnchorPoint(oldAnchor);
        scene->setPosition(oldPos);
        if (auto img = rt->newCCImage(true)) {
            auto path = thumbPath(pl->m_level).string();
            ok = img->saveToFile(path.c_str(), false);
            img->release();
            g_stale.insert(path);
        }
    }
    for (auto& [n, v] : hidden) n->setVisible(v);
    return ok;
}

// 画像をノードの大きさいっぱいに（はみ出しは切る）並べた、切り抜きノード
CCNode* thumbFill(CCTexture2D* tex, CCSize size, GLubyte opacity, ccColor3B color) {
    auto clip = CCClippingNode::create();
    auto stencil = CCLayerColor::create({255, 255, 255, 255}, size.width, size.height);
    clip->setStencil(stencil);
    clip->setContentSize(size);
    auto spr = CCSprite::createWithTexture(tex);
    float scale = std::max(size.width / spr->getContentSize().width, size.height / spr->getContentSize().height);
    spr->setScale(scale);
    spr->setPosition({size.width / 2, size.height / 2});
    spr->setOpacity(opacity);
    spr->setColor(color);
    clip->addChild(spr);
    return clip;
}

// ---------- 大きく見る ----------
class ThumbPopup : public Popup {
    Ref<GJGameLevel> m_level;

    bool init(GJGameLevel* level) {
        if (!Popup::init(400.f, 270.f, "GJ_square05.png")) return false;
        m_level = level;
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(std::string(level->m_levelName).c_str(), "goldFont.fnt");
        title->setScale(0.6f);
        float maxW = size.width - 60.f;
        if (title->getScaledContentSize().width > maxW) title->setScale(0.6f * maxW / title->getScaledContentSize().width);
        title->setPosition({size.width / 2, size.height - 18.f});
        m_mainLayer->addChild(title);

        float imgW = size.width - 30.f, imgH = imgW * 9.f / 16.f;
        if (auto tex = thumbTexture(level)) {
            auto img = thumbFill(tex, {imgW, imgH}, 255, {255, 255, 255});
            img->setPosition({15.f, size.height - 34.f - imgH});
            m_mainLayer->addChild(img);
        }
        else {
            auto box = CCLayerColor::create({0, 0, 0, 120}, imgW, imgH);
            box->setPosition({15.f, size.height - 34.f - imgH});
            m_mainLayer->addChild(box);
            auto l = CCLabelBMFont::create(tr("まだサムネイルがありません。\nこのレベルを一度遊ぶと、自動で撮られます。",
                                              "No thumbnail yet.\nPlay this level once and one is taken automatically."), "chatFont.fnt");
            l->setScale(0.65f);
            l->setAlignment(kCCTextAlignmentCenter);
            l->setPosition({size.width / 2, size.height - 34.f - imgH / 2});
            m_mainLayer->addChild(l);
        }

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu);
        auto spr = ButtonSprite::create(tr("次に遊んだときに撮り直す", "Retake next time I play"), "goldFont.fnt", "GJ_button_04.png", 0.8f);
        spr->setScale(0.5f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(ThumbPopup::onRetake));
        btn->setPosition({size.width / 2, 20.f});
        menu->addChild(btn);
        return true;
    }

    void onRetake(CCObject*) {
        g_retake.insert(m_level->m_levelID.value());
        Notification::create(tr("次にこのレベルを遊んだとき、サムネイルを撮り直します", "The thumbnail will be retaken next time you play"),
            NotificationIcon::Info)->show();
    }

public:
    static ThumbPopup* create(GJGameLevel* level) {
        auto ret = new ThumbPopup();
        if (ret->init(level)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

} // namespace

// レベルのツールの「プレビュー」から呼ぶ
void jpOpenLevelPreview(GJGameLevel* level) {
    if (!level) return;
    if (auto p = ThumbPopup::create(level)) p->show();
}

void jpOpenThumbFolder() {
    utils::file::openFolder(thumbDir().string());
}

class $modify(THPlayLayer, PlayLayer) {
    struct Fields {
        float aliveTime = 0.f;
        bool done = false;
    };

    void resetLevel() {
        PlayLayer::resetLevel();
        m_fields->aliveTime = 0.f;
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto f = m_fields.self();
        if (f->done || !m_level || !jp::flag("thumbnails") || m_playerDied) return;
        int id = m_level->m_levelID.value();
        bool retake = g_retake.contains(id);
        if (hasThumb(m_level) && !retake) {
            f->done = true;
            return;
        }
        f->aliveTime += dt;
        if (f->aliveTime < 1.5f) return;
        f->done = true;
        g_retake.erase(id);
        if (captureThumb(this)) log::info("サムネイルを保存しました: {}", std::string(m_level->m_levelName));
    }
};

class $modify(THLevelCell, LevelCell) {
    void loadFromLevel(GJGameLevel* level) {
        LevelCell::loadFromLevel(level);
        if (!jp::flag("thumbnails") || otherThumbModLoaded() || !m_backgroundLayer) return;
        auto tex = thumbTexture(level);
        if (!tex) return;
        CCSize size{m_width, m_height};
        auto img = thumbFill(tex, size, 110, {200, 200, 200});
        img->setID("thumbnail"_spr);
        m_backgroundLayer->addChild(img, 1); // 背景の色の上、文字やボタン（m_mainLayer）の下
    }
};

class $modify(THLevelInfoLayer, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;
        if (!jp::flag("thumbnails") || otherThumbModLoaded()) return true;
        if (auto tex = thumbTexture(level)) {
            auto win = CCDirector::sharedDirector()->getWinSize();
            auto img = thumbFill(tex, win, 255, {90, 90, 110});
            img->setID("thumbnail-bg"_spr);
            this->addChild(img, -1);
        }
        return true;
    }
};
