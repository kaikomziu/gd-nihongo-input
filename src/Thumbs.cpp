// レベルのサムネイル（自分で撮る＋みんなで共有）
//
// 撮る: レベルを遊び始めて 1.5 秒ほどのところで、UI（進行バー・％・ボタン・この MOD の表示）を隠した
//   画面を横 480 ピクセルほどの JPEG で撮り、MOD のセーブフォルダの thumbnails に「レベル ID.jpg」で保存する。
// 共有: 撮った画像を karuwaka super mod++ のサーバー（Appwrite）に送る。サーバー側の関数が中身を確かめて、
//   そのレベルにまだ画像がなければ保存する。遊んだことのないレベルは、サーバーにあれば取ってきて使う。
// 出す: レベル一覧の各レベルの背景・レベル画面の背景・レベルのツールの「プレビュー」。
//   Level Thumbnails MOD が入っているときは、一覧と背景はそちらに任せて、ここでは描かない。
#include <Geode/Geode.hpp>
#include <Geode/modify/LevelCell.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/base64.hpp>
#include <Geode/utils/web.hpp>

#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <unordered_set>

#include "Cfg.hpp"

using namespace geode::prelude;

namespace {

// サムネイル共有サーバー（Appwrite）
constexpr char const* kEndpoint = "https://sgp.cloud.appwrite.io/v1";
constexpr char const* kProject = "6b01a1c500206040e819";
constexpr char const* kBucket = "gd-thumbs";
constexpr char const* kUploadFunction = "gd-thumbs-upload";

bool ja() { return jp::flag("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

std::filesystem::path thumbDir() {
    auto dir = std::filesystem::path(Mod::get()->getSaveDir().native()) / "thumbnails";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::string levelKey(GJGameLevel* l) {
    int id = l->m_levelID.value();
    if (id > 0) return fmt::format("{}", id);
    return fmt::format("local_{:08x}", std::hash<std::string>{}(std::string(l->m_levelName)) & 0xffffffff);
}

// 保存先（JPEG）。前の版の PNG があればそれも使う
std::filesystem::path thumbPath(GJGameLevel* l) { return thumbDir() / (levelKey(l) + ".jpg"); }

std::filesystem::path existingThumb(GJGameLevel* l) {
    std::error_code ec;
    auto jpg = thumbPath(l);
    if (std::filesystem::exists(jpg, ec)) return jpg;
    auto png = thumbDir() / (levelKey(l) + ".png");
    if (std::filesystem::exists(png, ec)) return png;
    return {};
}

bool hasThumb(GJGameLevel* l) { return l && !existingThumb(l).empty(); }

std::unordered_set<std::string> g_stale; // 撮り直して読み込み直しが必要な画像

CCTexture2D* thumbTexture(GJGameLevel* l) {
    if (!l) return nullptr;
    auto file = existingThumb(l);
    if (file.empty()) return nullptr;
    auto path = file.string();
    auto cache = CCTextureCache::sharedTextureCache();
    if (g_stale.erase(path)) cache->removeTextureForKey(path.c_str());
    return cache->addImage(path.c_str(), false);
}

bool otherThumbModLoaded() { return Loader::get()->isModLoaded("cdc.level_thumbnails"); }

std::unordered_set<int> g_retake; // 撮り直しを頼まれたレベル

// ---------- サーバーとのやりとり ----------
std::unordered_set<int> g_missing;  // サーバーにも無かったレベル（この起動中は聞き直さない）
std::unordered_map<int, std::vector<std::function<void()>>> g_waiting; // 取ってきている途中のレベルと、届いたら呼ぶもの

web::WebRequest request() {
    web::WebRequest req;
    req.userAgent("karuwaka-super-mod");
    req.timeout(asp::Duration::fromSecs(15));
    return req;
}

// サーバーからサムネイルを取ってくる。手に入ったら done を呼ぶ
void fetchThumb(GJGameLevel* level, std::function<void()> done) {
    int id = level->m_levelID.value();
    if (id <= 0 || !jp::flag("thumbnails-download") || g_missing.contains(id)) return;
    auto& waiters = g_waiting[id];
    waiters.push_back(std::move(done));
    if (waiters.size() > 1) return; // もう取りに行っている
    auto path = thumbPath(level);
    auto url = fmt::format("{}/storage/buckets/{}/files/{}/view?project={}", kEndpoint, kBucket, id, kProject);
    async::spawn(request().get(url), [id, path](web::WebResponse res) {
        auto callbacks = std::move(g_waiting[id]);
        g_waiting.erase(id);
        auto const& data = res.data();
        if (!res.ok() || data.size() < 1000) {
            g_missing.insert(id);
            return;
        }
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<char const*>(data.data()), std::streamsize(data.size()));
        out.close();
        g_stale.insert(path.string());
        for (auto& cb : callbacks) cb();
    });
}

// 撮った画像をサーバーに送る（サーバーの関数が確かめて、まだ無ければ保存する）
void uploadThumb(int levelId, std::filesystem::path const& file) {
    if (levelId <= 0 || !jp::flag("thumbnails-share")) return;
    std::ifstream in(file, std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.size() < 5 * 1024 || bytes.size() > 180 * 1024) {
        log::info("サムネイルの大きさが送れる範囲外なので送りません（{} バイト）", bytes.size());
        return;
    }
    auto inner = matjson::makeObject({
        {"levelId", levelId},
        {"image", utils::base64::encode(bytes, utils::base64::Base64Variant::Normal)},
    });
    auto outer = matjson::makeObject({
        {"body", inner.dump(matjson::NO_INDENTATION)},
        {"async", true},
    });
    auto req = request();
    req.header("X-Appwrite-Project", kProject);
    req.bodyJSON(outer);
    auto url = fmt::format("{}/functions/{}/executions", kEndpoint, kUploadFunction);
    async::spawn(req.post(url), [levelId](web::WebResponse res) {
        if (res.ok()) log::info("サムネイルを共有しました（レベル {}）", levelId);
        else log::warn("サムネイルを共有できませんでした（レベル {}、{}）", levelId, res.code());
    });
}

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
    hide(pl->m_attemptLabel); // 「挑戦 1」
    hide(pl->getChildByID("overlay"_spr));
    for (auto child : CCArrayExt<CCNode*>(scene->getChildren())) {
        if (child != pl) hide(child); // ポップアップなど
    }

    // 横 480 ピクセルほどで撮る（中身の倍率に合わせて縮める）
    auto win = director->getWinSize();
    float csf = CC_CONTENT_SCALE_FACTOR();
    float s = std::min(1.f, 480.f / (win.width * csf));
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
            ok = img->saveToFile(path.c_str(), true); // .jpg なので JPEG で保存される
            img->release();
            g_stale.insert(path);
        }
    }
    for (auto& [n, v] : hidden) n->setVisible(v);
    if (ok) uploadThumb(pl->m_level->m_levelID.value(), thumbPath(pl->m_level));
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
    CCNode* m_image = nullptr;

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

        this->showImage();
        if (!hasThumb(level)) {
            WeakRef<ThumbPopup> self = this;
            fetchThumb(level, [self] {
                if (auto p = self.lock()) p->showImage();
            });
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

    void showImage() {
        if (m_image) m_image->removeFromParent();
        auto size = m_mainLayer->getContentSize();
        float imgW = size.width - 30.f, imgH = imgW * 9.f / 16.f;
        auto pos = CCPoint{15.f, size.height - 34.f - imgH};
        if (auto tex = thumbTexture(m_level)) {
            m_image = thumbFill(tex, {imgW, imgH}, 255, {255, 255, 255});
            m_image->setPosition(pos);
            m_mainLayer->addChild(m_image);
            return;
        }
        m_image = CCNode::create();
        m_image->setPosition(pos);
        m_mainLayer->addChild(m_image);
        auto box = CCLayerColor::create({0, 0, 0, 120}, imgW, imgH);
        m_image->addChild(box);
        auto l = CCLabelBMFont::create(tr("まだサムネイルがありません。\nこのレベルを一度遊ぶと、自動で撮られます。",
                                          "No thumbnail yet.\nPlay this level once and one is taken automatically."), "chatFont.fnt");
        l->setScale(0.65f);
        l->setAlignment(kCCTextAlignmentCenter);
        l->setPosition({imgW / 2, imgH / 2});
        m_image->addChild(l);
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
    // 欄の右側に画像をはっきり出し、左へ向かって欄の背景の色に溶け込ませる（Level Thumbnails と同じ見せ方）
    void addThumb() {
        if (!m_backgroundLayer || m_backgroundLayer->getChildByID("thumbnail"_spr)) return;
        auto tex = thumbTexture(m_level);
        if (!tex) return;
        float w = m_width * 0.58f, h = m_height;
        auto node = CCNode::create();
        node->setID("thumbnail"_spr);
        node->setPosition({m_width - w, 0.f});
        node->addChild(thumbFill(tex, {w, h}, 255, {210, 210, 210}));
        auto bg = m_backgroundLayer->getColor();
        auto fade = CCLayerGradient::create({bg.r, bg.g, bg.b, 255}, {bg.r, bg.g, bg.b, 0}, {1.f, 0.f});
        fade->setContentSize({w * 0.6f, h});
        node->addChild(fade);
        m_backgroundLayer->addChild(node, 1); // 背景の色の上、文字やボタン（m_mainLayer）の下
    }

    void loadFromLevel(GJGameLevel* level) {
        LevelCell::loadFromLevel(level);
        if (!jp::flag("thumbnails") || otherThumbModLoaded() || !level) return;
        if (hasThumb(level)) {
            this->addThumb();
            return;
        }
        // 遊んだことがなければサーバーから取ってくる
        WeakRef<LevelCell> self = this;
        fetchThumb(level, [self] {
            if (auto cell = self.lock()) static_cast<THLevelCell*>(cell.data())->addThumb();
        });
    }
};

class $modify(THLevelInfoLayer, LevelInfoLayer) {
    void addThumbBg() {
        if (this->getChildByID("thumbnail-bg"_spr)) return;
        if (auto tex = thumbTexture(m_level)) {
            auto win = CCDirector::sharedDirector()->getWinSize();
            auto img = thumbFill(tex, win, 255, {90, 90, 110});
            img->setID("thumbnail-bg"_spr);
            this->addChild(img, -1);
        }
    }

    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;
        if (!jp::flag("thumbnails") || otherThumbModLoaded() || !level) return true;
        if (hasThumb(level)) {
            this->addThumbBg();
        }
        else {
            WeakRef<LevelInfoLayer> self = this;
            fetchThumb(level, [self] {
                if (auto layer = self.lock()) static_cast<THLevelInfoLayer*>(layer.data())->addThumbBg();
            });
        }
        return true;
    }
};
