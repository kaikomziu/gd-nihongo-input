// マイレベル（好きなレベルを登録しておく場所）
//
// 公式レベルを選ぶ画面で、公式レベルのページの後ろに、登録したレベルを公式レベルと同じ見た目のページで並べる。
// いちばん後ろは「＋」のページで、押すと登録・並べ替え・削除の画面が開く。
// （BoomScrollLayer がページの一覧を作るときに、登録したレベルと「＋」の目印を足している）
// K++ ツールの「マイレベルに追加」からも登録できる。
// レベルの ID・名前・作者を saved value「mylevels」に「ID|名前|作者」の一覧で残す。
// 「遊ぶ」は、ダウンロード済みならそのまま、まだなら ID で検索してからレベル画面を開く。
#include <Geode/Geode.hpp>
#include <Geode/modify/BoomScrollLayer.hpp>
#include <Geode/modify/LevelPage.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/TextInput.hpp>

#include "Cfg.hpp"

using namespace geode::prelude;

int jpMyLevelsPlusPage(); // 下で定義:「＋」のページの番号

namespace {

bool ja() { return jp::flag("translate"); }

constexpr int kPlusId = -200;   // 「＋」のページの目印にするレベル ID
bool g_changed = false;         // マイレベルの一覧を変えたか（閉じたら画面を作り直す）
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

struct MyLevel {
    int id = 0;
    std::string name;
    std::string creator;
    std::string face; // 難易度の顔の画像名（登録したときの。古い登録には空）
    int stars = 0;
    int coins = 0;
};

// レベルの難易度の顔の画像名（00 未評価、01〜05 イージー〜インセイン、06〜10 デーモン、auto オート）
std::string faceFrame(GJGameLevel* level) {
    if (level->m_autoLevel) return "difficulty_auto_btn_001.png";
    if (level->m_demon.value() != 0) {
        int d = 6; // ハードデーモン
        switch (level->m_demonDifficulty) {
            case 3: d = 7; break;  // イージー
            case 4: d = 8; break;  // ミディアム
            case 5: d = 9; break;  // インセイン
            case 6: d = 10; break; // エクストリーム
        }
        return fmt::format("difficulty_{:02}_btn_001.png", d);
    }
    int idx = level->m_ratings > 0 ? level->m_ratingsSum / level->m_ratings : 0;
    return fmt::format("difficulty_{:02}_btn_001.png", std::clamp(idx, 0, 5));
}

// 難易度などの情報を持っているレベルか（ダウンロード済み・検索結果）
bool hasRating(GJGameLevel* level) {
    return level->m_autoLevel || level->m_demon.value() != 0 || level->m_ratings > 0;
}

std::vector<MyLevel> loadList() {
    std::vector<MyLevel> out;
    for (auto const& line : Mod::get()->getSavedValue<std::vector<std::string>>("mylevels", {})) {
        // 「ID|名前|作者|顔|星|コイン」（後ろの 3 つは古い登録にはない）
        std::vector<std::string> parts;
        size_t start = 0;
        while (true) {
            auto bar = line.find('|', start);
            parts.push_back(line.substr(start, bar == std::string::npos ? std::string::npos : bar - start));
            if (bar == std::string::npos) break;
            start = bar + 1;
        }
        if (parts.size() < 3) continue;
        int id = std::atoi(parts[0].c_str());
        if (id <= 0) continue;
        MyLevel lv{id, parts[1], parts[2]};
        if (parts.size() >= 6) {
            lv.face = parts[3];
            lv.stars = std::atoi(parts[4].c_str());
            lv.coins = std::atoi(parts[5].c_str());
        }
        out.push_back(lv);
    }
    return out;
}

void saveList(std::vector<MyLevel> const& list) {
    std::vector<std::string> lines;
    for (auto const& l : list) {
        auto clean = [](std::string s) {
            for (auto& c : s) if (c == '|') c = '/';
            return s;
        };
        lines.push_back(fmt::format("{}|{}|{}|{}|{}|{}", l.id, clean(l.name), clean(l.creator), l.face, l.stars, l.coins));
    }
    Mod::get()->setSavedValue("mylevels", lines);
    g_changed = true;
}

// 登録する（もうあれば false）
bool addLevel(GJGameLevel* level) {
    if (!level || level->m_levelID.value() <= 0) return false;
    auto list = loadList();
    for (auto const& l : list) if (l.id == level->m_levelID.value()) return false;
    list.push_back({level->m_levelID.value(), std::string(level->m_levelName), std::string(level->m_creatorName),
                    hasRating(level) ? faceFrame(level) : std::string(), level->m_stars.value(), level->m_coins});
    saveList(list);
    return true;
}

// ID でレベルを探す（GameLevelManager の検索を使う）。見つかったら done(level)、なければ done(nullptr)
class LevelFinder : public CCNode, public LevelManagerDelegate {
    int m_id = 0;
    std::function<void(GJGameLevel*)> m_done;
    LevelManagerDelegate* m_prev = nullptr;

    void finish(CCArray* levels) {
        auto glm = GameLevelManager::sharedState();
        if (glm->m_levelManagerDelegate == this) glm->m_levelManagerDelegate = m_prev;
        GJGameLevel* found = nullptr;
        if (levels) {
            for (auto l : CCArrayExt<GJGameLevel*>(levels)) {
                if (l->m_levelID.value() == m_id) {
                    found = l;
                    break;
                }
            }
        }
        auto done = std::move(m_done);
        Ref<LevelFinder> keep = this;
        this->removeFromParent();
        if (done) done(found);
    }

public:
    static void find(int id, std::function<void(GJGameLevel*)> done) {
        auto glm = GameLevelManager::sharedState();
        auto obj = GJSearchObject::create(SearchType::Search, std::to_string(id));
        if (auto stored = glm->getStoredOnlineLevels(obj->getKey())) {
            for (auto l : CCArrayExt<GJGameLevel*>(stored)) {
                if (l->m_levelID.value() == id) {
                    done(l);
                    return;
                }
            }
        }
        auto f = new LevelFinder();
        f->init();
        f->autorelease();
        f->m_id = id;
        f->m_done = std::move(done);
        // 検索の結果が届くまで消えないよう、今の画面にぶら下げておく
        if (auto scene = CCDirector::sharedDirector()->getRunningScene()) scene->addChild(f);
        f->m_prev = glm->m_levelManagerDelegate;
        glm->m_levelManagerDelegate = f;
        glm->getOnlineLevels(obj);
    }

    void loadLevelsFinished(CCArray* levels, char const*) override { this->finish(levels); }
    void loadLevelsFinished(CCArray* levels, char const*, int) override { this->finish(levels); }
    void loadLevelsFailed(char const*) override { this->finish(nullptr); }
    void loadLevelsFailed(char const*, int) override { this->finish(nullptr); }
    void setupPageInfo(std::string, char const*) override {}
};

void openLevel(GJGameLevel* level) {
    CCDirector::sharedDirector()->pushScene(CCTransitionFade::create(0.5f, LevelInfoLayer::scene(level, false)));
}

class MyLevelsPopup : public Popup {
    std::vector<MyLevel> m_list;
    CCNode* m_page = nullptr;
    TextInput* m_input = nullptr;
    int m_pageIndex = 0;
    static constexpr int kPerPage = 5;

    bool init() {
        if (!Popup::init(420.f, 280.f, "GJ_square05.png")) return false;
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(tr("マイレベル", "My levels"), "goldFont.fnt");
        title->setScale(0.7f);
        title->setPosition({size.width / 2, size.height - 20.f});
        m_mainLayer->addChild(title);

        // 上: ID を入れて追加
        m_input = TextInput::create(size.width - 140.f, tr("レベル ID を入れて「追加」", "Enter a level ID and press Add"), "chatFont.fnt");
        m_input->setCommonFilter(CommonFilter::Int);
        m_input->setMaxCharCount(12);
        m_input->setPosition({20.f + (size.width - 140.f) / 2, size.height - 50.f});
        m_mainLayer->addChild(m_input);
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu, 3);
        auto addSpr = ButtonSprite::create(tr("追加", "Add"), "bigFont.fnt", "GJ_button_01.png", 0.6f);
        addSpr->setScale(0.55f);
        auto addBtn = CCMenuItemSpriteExtra::create(addSpr, this, menu_selector(MyLevelsPopup::onAdd));
        addBtn->setPosition({size.width - 60.f, size.height - 50.f});
        menu->addChild(addBtn);

        this->build();
        return true;
    }

    void build() {
        if (m_page) m_page->removeFromParent();
        m_list = loadList();
        auto size = m_mainLayer->getContentSize();
        m_page = CCNode::create();
        m_mainLayer->addChild(m_page, 2);
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_page->addChild(menu, 3);

        int pages = std::max(1, (int(m_list.size()) + kPerPage - 1) / kPerPage);
        m_pageIndex = std::clamp(m_pageIndex, 0, pages - 1);

        if (m_list.empty()) {
            auto l = CCLabelBMFont::create(tr("まだ登録されていません。\n上に ID を入れるか、レベル画面の K++ ツールの\n「マイレベルに追加」で登録できます。",
                                              "Nothing here yet.\nEnter an ID above, or use \"Add to my levels\"\nin K++ tools on a level page."), "chatFont.fnt");
            l->setScale(0.6f);
            l->setAlignment(kCCTextAlignmentCenter);
            l->setPosition({size.width / 2, size.height / 2 - 10.f});
            m_page->addChild(l);
        }

        float rowH = 34.f;
        float y = size.height - 86.f;
        for (int k = 0; k < kPerPage; ++k) {
            int i = m_pageIndex * kPerPage + k;
            if (i >= int(m_list.size())) break;
            auto const& lv = m_list[i];
            auto plate = CCLayerColor::create({0, 0, 0, 90}, size.width - 30.f, rowH - 4.f);
            plate->setPosition({15.f, y - rowH / 2 + 2.f});
            m_page->addChild(plate);
            auto name = CCLabelBMFont::create(lv.name.empty() ? fmt::format("ID {}", lv.id).c_str() : lv.name.c_str(), "bigFont.fnt");
            float sc = 0.42f, maxW = size.width - 220.f;
            if (name->getContentSize().width * sc > maxW) sc = maxW / name->getContentSize().width;
            name->setScale(sc);
            name->setAnchorPoint({0.f, 0.5f});
            name->setPosition({24.f, y + 6.f});
            m_page->addChild(name);
            // 作者・ID・自分の記録（ダウンロード済みなら）
            std::string info = fmt::format("{}  ID {}", lv.creator.empty() ? std::string() : "by " + lv.creator, lv.id);
            if (auto saved = GameLevelManager::sharedState()->getSavedLevel(lv.id)) {
                info += fmt::format("   {} {}%", tr("ベスト", "Best"), saved->m_normalPercent.value());
            }
            auto sub = CCLabelBMFont::create(info.c_str(), "chatFont.fnt");
            sub->setScale(0.45f);
            sub->setColor({180, 180, 195});
            sub->setAnchorPoint({0.f, 0.5f});
            sub->setPosition({24.f, y - 8.f});
            m_page->addChild(sub);

            struct B { char const* t; char const* bg; SEL_MenuHandler sel; float x; };
            B const btns[] = {
                {tr("遊ぶ", "Play"), "GJ_button_01.png", menu_selector(MyLevelsPopup::onPlay), size.width - 150.f},
                {"^", "GJ_button_04.png", menu_selector(MyLevelsPopup::onUp), size.width - 102.f},
                {"v", "GJ_button_04.png", menu_selector(MyLevelsPopup::onDown), size.width - 70.f},
                {"x", "GJ_button_06.png", menu_selector(MyLevelsPopup::onRemove), size.width - 36.f},
            };
            for (auto const& b : btns) {
                auto spr = ButtonSprite::create(b.t, "bigFont.fnt", b.bg, 0.6f);
                spr->setScale(0.4f);
                auto btn = CCMenuItemSpriteExtra::create(spr, this, b.sel);
                btn->setTag(i);
                btn->setPosition({b.x, y});
                menu->addChild(btn);
            }
            y -= rowH;
        }

        // ページ送り
        if (pages > 1) {
            for (int d : {-1, 1}) {
                auto spr = CCSprite::createWithSpriteFrameName("navArrowBtn_001.png");
                spr->setScale(0.45f);
                if (d < 0) spr->setFlipX(true);
                auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(MyLevelsPopup::onPage));
                btn->setTag(d);
                btn->setPosition({size.width / 2 + d * 60.f, 18.f});
                menu->addChild(btn);
            }
            auto pl = CCLabelBMFont::create(fmt::format("{} / {}", m_pageIndex + 1, pages).c_str(), "goldFont.fnt");
            pl->setScale(0.45f);
            pl->setPosition({size.width / 2, 18.f});
            m_page->addChild(pl);
        }
        handleTouchPriority(this);
    }

    void refresh() {
        Loader::get()->queueInMainThread([self = Ref(this)] { self->build(); });
    }

    void onAdd(CCObject*) {
        int id = std::atoi(m_input->getString().c_str());
        if (id <= 0) return;
        for (auto const& l : loadList()) {
            if (l.id == id) {
                Notification::create(tr("もう登録されています", "Already added"), NotificationIcon::Info, 1.5f)->show();
                return;
            }
        }
        Notification::create(tr("レベルを探しています...", "Looking up the level..."), NotificationIcon::Loading, 1.5f)->show();
        Ref<MyLevelsPopup> self = this;
        LevelFinder::find(id, [self, id](GJGameLevel* level) {
            if (!level) {
                Notification::create(ja() ? fmt::format("ID {} のレベルが見つかりませんでした", id) : fmt::format("Level {} not found", id),
                    NotificationIcon::Error, 2.f)->show();
                return;
            }
            addLevel(level);
            Notification::create(ja() ? fmt::format("「{}」を登録しました", std::string(level->m_levelName)) : fmt::format("Added \"{}\"", std::string(level->m_levelName)),
                NotificationIcon::Success, 2.f)->show();
            self->m_input->setString("");
            int pages = std::max(1, (int(loadList().size()) + kPerPage - 1) / kPerPage);
            self->m_pageIndex = pages - 1;
            self->refresh();
        });
    }

    void onPlay(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        if (i < 0 || i >= int(m_list.size())) return;
        int id = m_list[i].id;
        if (auto saved = GameLevelManager::sharedState()->getSavedLevel(id)) {
            this->onClose(nullptr);
            openLevel(saved);
            return;
        }
        Notification::create(tr("レベルを探しています...", "Looking up the level..."), NotificationIcon::Loading, 1.5f)->show();
        Ref<MyLevelsPopup> self = this;
        LevelFinder::find(id, [self, id](GJGameLevel* level) {
            if (!level) {
                Notification::create(ja() ? fmt::format("ID {} のレベルが見つかりませんでした", id) : fmt::format("Level {} not found", id),
                    NotificationIcon::Error, 2.f)->show();
                return;
            }
            Ref<GJGameLevel> keep = level;
            self->onClose(nullptr);
            openLevel(keep);
        });
    }

    void move(int i, int d) {
        int j = i + d;
        if (i < 0 || j < 0 || i >= int(m_list.size()) || j >= int(m_list.size())) return;
        std::swap(m_list[i], m_list[j]);
        saveList(m_list);
        if (j / kPerPage != m_pageIndex) m_pageIndex = j / kPerPage;
        this->refresh();
    }

    void onUp(CCObject* sender) { this->move(static_cast<CCNode*>(sender)->getTag(), -1); }
    void onDown(CCObject* sender) { this->move(static_cast<CCNode*>(sender)->getTag(), 1); }

    void onRemove(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        if (i < 0 || i >= int(m_list.size())) return;
        auto name = m_list[i].name;
        Ref<MyLevelsPopup> self = this;
        createQuickPopup(tr("マイレベルから外す", "Remove"),
            ja() ? fmt::format("「{}」をマイレベルから外しますか？", name) : fmt::format("Remove \"{}\" from my levels?", name),
            tr("やめる", "Cancel"), tr("外す", "Remove"), [self, i](FLAlertLayer*, bool yes) {
                if (!yes) return;
                auto list = loadList();
                if (i < int(list.size())) list.erase(list.begin() + i);
                saveList(list);
                self->refresh();
            });
    }

    void onPage(CCObject* sender) {
        m_pageIndex += static_cast<CCNode*>(sender)->getTag();
        this->refresh();
    }

    void onClose(CCObject* sender) override {
        Popup::onClose(sender);
        // 公式レベルの画面で一覧を変えたら、ページを作り直して「＋」のページを開く
        if (!g_changed) return;
        g_changed = false;
        auto scene = CCDirector::sharedDirector()->getRunningScene();
        if (scene && scene->getChildByType<LevelSelectLayer>(0)) {
            Loader::get()->queueInMainThread([] {
                CCDirector::sharedDirector()->replaceScene(LevelSelectLayer::scene(jpMyLevelsPlusPage()));
            });
        }
    }

public:
    static MyLevelsPopup* create() {
        auto ret = new MyLevelsPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

} // namespace

void jpOpenMyLevels() {
    if (auto p = MyLevelsPopup::create()) p->show();
}

// K++ ツールから: このレベルをマイレベルに追加
void jpAddToMyLevels(GJGameLevel* level) {
    if (!level || level->m_levelID.value() <= 0 || level->m_levelType == GJLevelType::Main) {
        Notification::create(tr("オンラインのレベルだけ登録できます", "Only online levels can be added"), NotificationIcon::Info, 2.f)->show();
        return;
    }
    bool added = addLevel(level);
    Notification::create(added ? (ja() ? fmt::format("「{}」をマイレベルに追加しました", std::string(level->m_levelName))
                                       : fmt::format("Added \"{}\" to my levels", std::string(level->m_levelName)))
                               : std::string(tr("もうマイレベルにあります", "Already in my levels")),
        added ? NotificationIcon::Success : NotificationIcon::Info, 2.f)->show();
}

// ---------- 公式レベルの画面にページを足す ----------
namespace {
int g_officialPages = 0; // 公式レベルのページの数（足す前）

// 登録したレベルのページ用のレベル。ダウンロード済みならそれ、まだなら ID と名前だけのもの
GJGameLevel* pageLevel(MyLevel const& lv) {
    if (auto saved = GameLevelManager::sharedState()->getSavedLevel(lv.id)) return saved;
    auto level = GJGameLevel::create();
    level->m_levelID = lv.id;
    level->m_levelName = lv.name.empty() ? fmt::format("ID {}", lv.id) : lv.name;
    level->m_creatorName = lv.creator;
    level->m_levelType = GJLevelType::Saved;
    return level;
}

bool isPlus(GJGameLevel* level) { return level && level->m_levelID.value() == kPlusId; }
} // namespace

int jpMyLevelsPlusPage() { return std::max(0, g_officialPages + int(loadList().size())); }

class $modify(MLBoomScrollLayer, BoomScrollLayer) {
    bool init(CCArray* pages, int offset, bool looped, CCArray* dynamicObjects, DynamicScrollDelegate* delegate) {
        // 公式レベルを選ぶ画面のときだけ、後ろにマイレベルと「＋」を足す
        if (dynamicObjects && delegate && typeinfo_cast<LevelSelectLayer*>(delegate) && jp::flag("my-levels")) {
            g_officialPages = int(dynamicObjects->count());
            for (auto const& lv : loadList()) dynamicObjects->addObject(pageLevel(lv));
            auto plus = GJGameLevel::create();
            plus->m_levelID = kPlusId;
            plus->m_levelName = "+";
            dynamicObjects->addObject(plus);
        }
        return BoomScrollLayer::init(pages, offset, looped, dynamicObjects, delegate);
    }
};

class $modify(MLLevelPage, LevelPage) {
    struct Fields {
        std::vector<Ref<CCNode>> hidden; // 「＋」のページで隠したもの（ほかのページになったら戻す）
    };

    void updateDynamicPage(GJGameLevel* level) {
        // 前に「＋」のページだったなら、隠したものを戻し、「＋」を外す
        for (auto& n : m_fields->hidden) n->setVisible(true);
        m_fields->hidden.clear();
        if (auto old = this->getChildByID("my-levels-plus"_spr)) old->removeFromParent();
        if (auto old = this->getChildByID("my-levels-tag"_spr)) old->removeFromParent();
        // 登録レベル用に変えたコイン・星の見た目を戻しておく（このページが公式レベルに使い回されるため）
        if (m_coins) {
            for (auto obj : CCArrayExt<CCObject*>(m_coins)) {
                if (auto coin = typeinfo_cast<CCSprite*>(obj)) {
                    coin->setColor({255, 255, 255});
                    coin->setOpacity(255);
                    coin->setVisible(true);
                }
            }
        }
        if (m_starsSprite) m_starsSprite->setVisible(true);
        if (m_starsLabel) m_starsLabel->setVisible(true);

        LevelPage::updateDynamicPage(level);
        auto win = CCDirector::sharedDirector()->getWinSize();

        if (isPlus(level)) {
            // いつものカードや％のバーを隠して、大きな「＋」を出す
            auto hide = [this](CCNode* n) {
                if (n && n->isVisible()) {
                    n->setVisible(false);
                    m_fields->hidden.push_back(n);
                }
            };
            hide(m_levelMenu);
            for (auto arr : {m_levelObjects, m_progressObjects, m_coins, m_dynamicObjects}) {
                if (!arr) continue;
                for (auto obj : CCArrayExt<CCObject*>(arr)) hide(typeinfo_cast<CCNode*>(obj));
            }
            auto menu = CCMenu::create();
            menu->setID("my-levels-plus"_spr);
            menu->setPosition({0, 0});
            this->addChild(menu, 20);
            CCNode* spr = CircleButtonSprite::createWithSpriteFrameName("GJ_plusBtn_001.png", 1.2f, CircleBaseColor::Green, CircleBaseSize::Large);
            if (!spr) spr = ButtonSprite::create("+", "bigFont.fnt", "GJ_button_01.png", 1.f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(MLLevelPage::onMyLevels));
            btn->setPosition({win.width / 2, win.height / 2 + 20.f});
            menu->addChild(btn);
            auto title = CCLabelBMFont::create(tr("マイレベル", "My levels"), "bigFont.fnt");
            title->setScale(0.8f);
            title->setPosition({win.width / 2, win.height / 2 - 52.f});
            menu->addChild(title);
            auto sub = CCLabelBMFont::create(tr("好きなレベルを登録すると、ここにページができます", "Add your favorite levels to get pages here"), "chatFont.fnt");
            sub->setScale(0.65f);
            sub->setPosition({win.width / 2, win.height / 2 - 76.f});
            menu->addChild(sub);
            return;
        }

        // 登録したレベルのページ: 公式レベル用の表示を、そのレベルの本当の情報で上書きする
        if (level && level->m_levelType != GJLevelType::Main && level->m_levelID.value() > 0) {
            this->fixForOnlineLevel(level);
            auto tag = CCLabelBMFont::create(tr("マイレベル", "My level"), "goldFont.fnt");
            tag->setID("my-levels-tag"_spr);
            tag->setScale(0.5f);
            tag->setPosition({win.width / 2, win.height - 52.f});
            this->addChild(tag, 20);
        }
    }

    void fixForOnlineLevel(GJGameLevel* level) {
        // 登録したときに保存した情報（ダウンロードしていないレベルはこちらを使う）
        MyLevel saved;
        for (auto const& l : loadList()) if (l.id == level->m_levelID.value()) saved = l;
        bool live = hasRating(level);
        std::string face = live ? faceFrame(level) : (saved.face.empty() ? "difficulty_00_btn_001.png" : saved.face);
        int stars = live ? level->m_stars.value() : saved.stars;
        int coins = live ? level->m_coins : saved.coins;

        // 難易度の顔
        if (m_difficultySprite) {
            if (auto frame = CCSpriteFrameCache::sharedSpriteFrameCache()->spriteFrameByName(face.c_str())) {
                m_difficultySprite->setDisplayFrame(frame);
            }
        }
        // 星
        if (m_starsLabel) m_starsLabel->setString(fmt::format("{}", stars).c_str());
        if (m_starsSprite) m_starsSprite->setVisible(stars > 0);
        if (m_starsLabel) m_starsLabel->setVisible(stars > 0);
        // コイン: そのレベルにある数だけ出して、取ったものは明るく
        if (m_coins) {
            auto gsm = GameStatsManager::sharedState();
            for (int i = 0; i < int(m_coins->count()); ++i) {
                auto coin = typeinfo_cast<CCSprite*>(m_coins->objectAtIndex(unsigned(i)));
                if (!coin) continue;
                bool exists = i < coins;
                coin->setVisible(exists);
                if (!exists) continue;
                auto key = level->getCoinKey(i + 1);
                bool got = gsm->hasUserCoin(key) || gsm->hasPendingUserCoin(key);
                coin->setColor(got ? ccColor3B{255, 255, 255} : ccColor3B{90, 90, 90});
                coin->setOpacity(got ? 255 : 200);
            }
        }
        // オーブ:「取った数 / もらえる数」。もらえないレベルなら隠す
        int total = live ? GameStatsManager::sharedState()->getBaseCurrencyForLevel(level) : 0;
        int got = live ? GameStatsManager::sharedState()->getAwardedCurrencyForLevel(level, 0) : 0;
        this->fixOrbs(this, total, got);
    }

    // 「数字/数字」のラベル（オーブ）を探して直す。すぐ右にあるオーブの絵も一緒に隠す
    void fixOrbs(CCNode* node, int total, int got) {
        if (!node || !node->getChildren()) return;
        auto children = CCArrayExt<CCNode*>(node->getChildren());
        for (size_t i = 0; i < children.size(); ++i) {
            auto child = children[i];
            if (auto label = typeinfo_cast<CCLabelBMFont*>(child)) {
                std::string text = label->getString();
                auto slash = text.find('/');
                bool isRatio = slash != std::string::npos && slash > 0 && slash + 1 < text.size()
                    && std::all_of(text.begin(), text.end(), [](char c) { return std::isdigit((unsigned char)c) || c == '/'; });
                if (isRatio) {
                    if (total > 0) {
                        label->setString(fmt::format("{}/{}", got, total).c_str());
                        label->setVisible(true);
                    }
                    else {
                        label->setVisible(false);
                        // 次の子がオーブの絵（スプライト）なら隠す
                        if (i + 1 < children.size()) {
                            if (auto icon = typeinfo_cast<CCSprite*>(children[i + 1]); icon && !typeinfo_cast<CCLabelBMFont*>(icon)) {
                                icon->setVisible(false);
                                m_fields->hidden.push_back(icon);
                            }
                        }
                        m_fields->hidden.push_back(label);
                    }
                    continue;
                }
            }
            this->fixOrbs(child, total, got);
        }
    }

    // 登録したレベルは、ダウンロードや設定のためにレベル画面を開く
    void onPlay(CCObject* sender) {
        if (m_level && m_level->m_levelType != GJLevelType::Main && m_level->m_levelID.value() > 0) {
            Ref<GJGameLevel> level = m_level;
            CCDirector::sharedDirector()->pushScene(CCTransitionFade::create(0.5f, LevelInfoLayer::scene(level, false)));
            return;
        }
        if (isPlus(m_level)) return;
        LevelPage::onPlay(sender);
    }

    void onMyLevels(CCObject*) { jpOpenMyLevels(); }
};
