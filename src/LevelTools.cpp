// レベル画面（LevelInfoLayer）の便利機能
//   ID のワンクリックコピー / 詳細情報の表示とコピー / リプレイ / Layout Map / 曲の自動ダウンロード
#include <Geode/Geode.hpp>

#include "Cfg.hpp"
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/LevelSelectLayer.hpp>
#include <Geode/ui/NineSlice.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>
#include <Geode/ui/Notification.hpp>

#include <algorithm>

using namespace geode::prelude;

// クリアのリプレイ（Replay.cpp）
void jpOpenReplays(GJGameLevel* level);

// あなたの記録（Stats.cpp）
std::string jpLevelStatsLine(GJGameLevel* level);

void jpOpenDiary(GJGameLevel* level); // Diary.cpp
void jpOpenGoals(GJGameLevel* level); // Goals.cpp
void jpOpenMyLevels();                     // MyLevels.cpp
void jpAddToMyLevels(GJGameLevel* level);  // MyLevels.cpp

namespace {

bool ja() { return jp::flag("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

std::string lowerStr(std::string s) {
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

char const* lengthName(GJGameLevel* l) {
    if (l->isPlatformer()) return tr("プラットフォーマー", "Platformer");
    switch (l->m_levelLength) {
        case 0: return "Tiny";
        case 1: return "Short";
        case 2: return "Medium";
        case 3: return "Long";
        case 4: return "XL";
        default: return "?";
    }
}

// GD のバージョン番号（22 → 2.2 など）
std::string gameVersionName(int v) {
    if (v <= 0) return "?";
    if (v < 10) return fmt::format("1.{}", v - 1);
    if (v == 10) return "1.7";
    return fmt::format("{}.{}", v / 10, v % 10);
}

// レベルの詳しい情報（そのままコピーもできる文）
std::string levelDetails(GJGameLevel* l) {
    std::string song = l->m_songID > 0 ? fmt::format("{}", l->m_songID)
                                       : fmt::format("{} #{}", tr("メインの曲", "Main song"), l->m_audioTrack + 1);
    std::string s;
    s += fmt::format("{}: {}\n", tr("名前", "Name"), std::string(l->m_levelName));
    s += fmt::format("{}: {}\n", tr("作者", "Creator"), std::string(l->m_creatorName));
    s += fmt::format("ID: {}\n", l->m_levelID.value());
    s += fmt::format("{}: {}\n", tr("曲", "Song"), song);
    if (!std::string(l->m_songIDs).empty()) s += fmt::format("{}: {}\n", tr("使っている曲", "Songs used"), std::string(l->m_songIDs));
    if (!std::string(l->m_sfxIDs).empty()) s += fmt::format("{}: {}\n", tr("使っている効果音", "SFX used"), std::string(l->m_sfxIDs));
    if (l->m_objectCount.value() > 0) s += fmt::format("{}: {}\n", tr("オブジェクト数", "Objects"), l->m_objectCount.value());
    s += fmt::format("{}: {}\n", tr("長さ", "Length"), lengthName(l));
    s += fmt::format("{}: {}  /  GD {}\n", tr("バージョン", "Version"), l->m_levelVersion, gameVersionName(l->m_gameVersion));
    if (l->m_originalLevel.value() > 0) s += fmt::format("{}: {}\n", tr("元のレベル", "Original"), l->m_originalLevel.value());
    s += fmt::format("{}: {}  /  {}: {}\n", tr("ダウンロード", "Downloads"), l->m_downloads, tr("いいね", "Likes"), l->m_likes);
    if (!std::string(l->m_uploadDate).empty()) s += fmt::format("{}: {}\n", tr("アップロード", "Uploaded"), std::string(l->m_uploadDate));
    if (!std::string(l->m_updateDate).empty()) s += fmt::format("{}: {}\n", tr("更新", "Updated"), std::string(l->m_updateDate));
    if (l->m_twoPlayerMode) s += tr("2 人用\n", "Two player\n");
    if (auto mine = jpLevelStatsLine(l); !mine.empty()) s += mine + "\n";
    if (!s.empty() && s.back() == '\n') s.pop_back();
    return s;
}

void copyText(std::string const& text, char const* doneJa, char const* doneEn) {
    if (utils::clipboard::write(text)) Notification::create(tr(doneJa, doneEn), NotificationIcon::Success)->show();
    else Notification::create(tr("コピーできませんでした", "Could not copy"), NotificationIcon::Error)->show();
}

NineSlice* panel(float w, float h, GLubyte opacity) {
    auto p = NineSlice::create("square02b_001.png");
    p->setContentSize({w, h});
    p->setColor({0, 0, 0});
    p->setOpacity(opacity);
    p->setAnchorPoint({0.f, 0.f});
    return p;
}

// ---------- Layout Map: 「レベル名 layout」で検索して、同じ作者 → 人気順で並べる ----------
class LayoutPopup : public Popup, public LevelManagerDelegate {
    Ref<GJGameLevel> m_level;
    LevelManagerDelegate* m_prevDelegate = nullptr;
    CCNode* m_list = nullptr;
    std::vector<Ref<GJGameLevel>> m_results;

    bool init(GJGameLevel* level) {
        if (!Popup::init(380.f, 250.f, "GJ_square05.png")) return false;
        m_level = level;
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create("Layout Map", "goldFont.fnt");
        title->setScale(0.7f);
        title->setPosition({size.width / 2, size.height - 20.f});
        m_mainLayer->addChild(title);
        auto sub = CCLabelBMFont::create(fmt::format("\"{} layout\"", std::string(level->m_levelName)).c_str(), "chatFont.fnt");
        sub->setScale(0.6f);
        sub->setColor({170, 170, 185});
        sub->setPosition({size.width / 2, size.height - 38.f});
        m_mainLayer->addChild(sub);

        this->showStatus(tr("検索中...", "Searching..."));
        this->search();
        return true;
    }

    void search() {
        auto glm = GameLevelManager::sharedState();
        auto obj = GJSearchObject::create(SearchType::Search, std::string(m_level->m_levelName) + " layout");
        if (auto stored = glm->getStoredOnlineLevels(obj->getKey())) {
            this->showResults(stored);
            return;
        }
        m_prevDelegate = glm->m_levelManagerDelegate;
        glm->m_levelManagerDelegate = this;
        glm->getOnlineLevels(obj);
    }

    void restoreDelegate() {
        auto glm = GameLevelManager::sharedState();
        if (glm->m_levelManagerDelegate == this) glm->m_levelManagerDelegate = m_prevDelegate;
    }

    void loadLevelsFinished(CCArray* levels, char const*) override { this->restoreDelegate(); this->showResults(levels); }
    void loadLevelsFinished(CCArray* levels, char const*, int) override { this->restoreDelegate(); this->showResults(levels); }
    void loadLevelsFailed(char const*) override { this->restoreDelegate(); this->showStatus(tr("見つかりませんでした", "Nothing found")); }
    void loadLevelsFailed(char const*, int) override { this->restoreDelegate(); this->showStatus(tr("見つかりませんでした", "Nothing found")); }
    void setupPageInfo(std::string, char const*) override {}

    void clearList() {
        if (m_list) m_list->removeFromParent();
        m_list = CCNode::create();
        m_mainLayer->addChild(m_list);
    }

    void showStatus(char const* text) {
        this->clearList();
        auto size = m_mainLayer->getContentSize();
        auto l = CCLabelBMFont::create(text, "chatFont.fnt");
        l->setScale(0.7f);
        l->setPosition({size.width / 2, size.height / 2 - 10.f});
        m_list->addChild(l);
    }

    void showResults(CCArray* levels) {
        m_results.clear();
        int myUser = m_level->m_userID.value();
        auto myName = lowerStr(m_level->m_creatorName);
        std::vector<GJGameLevel*> same, others;
        if (levels) {
            for (auto l : CCArrayExt<GJGameLevel*>(levels)) {
                if (!l || l->m_levelID.value() == m_level->m_levelID.value()) continue;
                bool isSame = (myUser > 0 && l->m_userID.value() == myUser) || (!myName.empty() && lowerStr(l->m_creatorName) == myName);
                (isSame ? same : others).push_back(l);
            }
        }
        auto byPopularity = [](GJGameLevel* a, GJGameLevel* b) {
            if (a->m_downloads != b->m_downloads) return a->m_downloads > b->m_downloads;
            return a->m_likes > b->m_likes;
        };
        std::stable_sort(same.begin(), same.end(), byPopularity);
        std::stable_sort(others.begin(), others.end(), byPopularity);
        for (auto l : same) m_results.push_back(l);
        for (auto l : others) m_results.push_back(l);
        size_t sameCount = same.size();

        if (m_results.empty()) {
            this->showStatus(tr("レイアウトは見つかりませんでした", "No layouts found"));
            return;
        }

        this->clearList();
        auto size = m_mainLayer->getContentSize();
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_list->addChild(menu, 2);
        float w = size.width - 24.f, h = 22.f;
        float y = size.height - 54.f;
        for (size_t i = 0; i < m_results.size() && i < 8; ++i) {
            auto l = m_results[i].data();
            float cy = y - h / 2;
            auto plate = panel(w, h, i < sameCount ? 120 : 80);
            plate->setPosition({12.f, cy - h / 2});
            m_list->addChild(plate);
            if (i < sameCount) {
                auto tag = CCLabelBMFont::create(tr("同じ作者", "Same creator"), "bigFont.fnt");
                tag->setScale(0.22f);
                tag->setColor({255, 120, 170});
                tag->setAnchorPoint({0.f, 0.5f});
                tag->setPosition({18.f, cy + 5.f});
                m_list->addChild(tag);
            }
            auto name = CCLabelBMFont::create(std::string(l->m_levelName).c_str(), "goldFont.fnt");
            name->setAnchorPoint({0.f, 0.5f});
            name->setScale(0.42f);
            float maxW = w - 150.f;
            if (name->getScaledContentSize().width > maxW) name->setScale(0.42f * maxW / name->getScaledContentSize().width);
            name->setPosition({18.f, i < sameCount ? cy - 3.f : cy});
            m_list->addChild(name);
            auto info = CCLabelBMFont::create(fmt::format("{}  ⬇{}", std::string(l->m_creatorName), l->m_downloads).c_str(), "chatFont.fnt");
            info->setScale(0.45f);
            info->setColor({170, 170, 185});
            info->setAnchorPoint({1.f, 0.5f});
            info->setPosition({w - 40.f, cy});
            m_list->addChild(info);

            auto spr = ButtonSprite::create(tr("開く", "Open"), "bigFont.fnt", "GJ_button_01.png", 0.6f);
            spr->setScale(0.38f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(LayoutPopup::onOpen));
            btn->setTag(int(i));
            btn->setPosition({w - 10.f, cy});
            menu->addChild(btn);
            y -= h + 3.f;
        }
        handleTouchPriority(this);
    }

    void onOpen(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        if (i < 0 || size_t(i) >= m_results.size()) return;
        Ref<GJGameLevel> level = m_results[i];
        this->onClose(nullptr);
        CCDirector::sharedDirector()->pushScene(CCTransitionFade::create(0.5f, LevelInfoLayer::scene(level, false)));
    }

    void onClose(CCObject* sender) override {
        this->restoreDelegate();
        Popup::onClose(sender);
    }

public:
    ~LayoutPopup() override { this->restoreDelegate(); }

    static LayoutPopup* create(GJGameLevel* level) {
        auto ret = new LayoutPopup();
        if (ret->init(level)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};


// ---------- レベルのツール（K++ ボタンで開く） ----------
void copyLevelId(GJGameLevel* l) {
    copyText(fmt::format("{}", l->m_levelID.value()), "レベル ID をコピーしました", "Level ID copied");
}

void showLevelDetails(GJGameLevel* l) {
    auto details = levelDetails(l);
    createQuickPopup(tr("レベルの詳細", "Level details"), details, tr("閉じる", "Close"), tr("コピー", "Copy"), 380.f,
        [details](FLAlertLayer*, bool copy) {
            if (copy) copyText(details, "詳細をコピーしました", "Details copied");
        });
}

class LevelToolsPopup : public Popup {
    Ref<GJGameLevel> m_level;

    bool init(GJGameLevel* level) {
        if (!Popup::init(300.f, 278.f, "GJ_square05.png")) return false;
        m_level = level;
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(tr("レベルのツール", "Level tools"), "goldFont.fnt");
        title->setScale(0.65f);
        title->setPosition({size.width / 2, size.height - 20.f});
        m_mainLayer->addChild(title);
        auto sub = CCLabelBMFont::create(std::string(level->m_levelName).c_str(), "chatFont.fnt");
        sub->setScale(0.55f);
        sub->setColor({170, 170, 185});
        sub->setPosition({size.width / 2, size.height - 38.f});
        m_mainLayer->addChild(sub);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu);
        struct B { char const* ja; char const* en; SEL_MenuHandler sel; };
        B const buttons[] = {
            {"IDコピー", "Copy ID", menu_selector(LevelToolsPopup::onCopyId)},
            {"詳細", "Details", menu_selector(LevelToolsPopup::onDetails)},
            {"リプレイ", "Replays", menu_selector(LevelToolsPopup::onReplays)},
            {"Layout Map", "Layout Map", menu_selector(LevelToolsPopup::onLayout)},
            {"成長日記", "Diary", menu_selector(LevelToolsPopup::onDiary)},
            {"やり込み表", "Goals", menu_selector(LevelToolsPopup::onGoals)},
            {"マイレベルに追加", "Add to my levels", menu_selector(LevelToolsPopup::onAddMyLevel)},
            {"マイレベル", "My levels", menu_selector(LevelToolsPopup::onMyLevels)},
        };
        // 2 列に並べる
        for (int i = 0; i < int(std::size(buttons)); ++i) {
            auto spr = ButtonSprite::create(ja() ? buttons[i].ja : buttons[i].en, 110, 110, 0.7f, true, "goldFont.fnt", "GJ_button_04.png", 26.f);
            spr->setScale(0.75f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, buttons[i].sel);
            int col = i % 2, row = i / 2;
            float x = size.width / 2 + (col == 0 ? -68.f : 68.f);
            btn->setPosition({x, size.height - 80.f - row * 44.f});
            menu->addChild(btn);
        }
        return true;
    }

    void onCopyId(CCObject*) { copyLevelId(m_level); }
    void onDetails(CCObject*) { showLevelDetails(m_level); }
    void onReplays(CCObject*) { jpOpenReplays(m_level); }
    void onDiary(CCObject*) { jpOpenDiary(m_level); }
    void onGoals(CCObject*) { jpOpenGoals(m_level); }
    void onAddMyLevel(CCObject*) { jpAddToMyLevels(m_level); }
    void onMyLevels(CCObject*) { jpOpenMyLevels(); }
    void onLayout(CCObject*) {
        if (auto p = LayoutPopup::create(m_level)) p->show();
    }

public:
    static LevelToolsPopup* create(GJGameLevel* level) {
        auto ret = new LevelToolsPopup();
        if (ret->init(level)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

} // namespace

class $modify(LTLevelInfoLayer, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        // 自動 LDM: 低画質モードがあるレベルは、最初から低画質モードを ON にする
        if (level && level->m_lowDetailMode && jp::flag("auto-ldm")) {
            level->m_lowDetailModeToggled = true;
        }
        if (!LevelInfoLayer::init(level, challenge)) return false;
        auto win = CCDirector::sharedDirector()->getWinSize();

        auto menu = CCMenu::create();
        menu->setID("level-tools"_spr);
        menu->setPosition({0, 0});
        this->addChild(menu, 10);

        // K++ ボタン（レベルのツール）: 左側のボタン列に入れる。なければフォルダのボタンの下あたり
        auto toolSpr = CircleButtonSprite::createWithSprite("kmenu.png"_spr, 0.85f, CircleBaseColor::Pink, CircleBaseSize::Small);
        auto toolBtn = CCMenuItemSpriteExtra::create(toolSpr, this, menu_selector(LTLevelInfoLayer::onLevelTools));
        toolBtn->setID("level-tools-button"_spr);
        if (auto side = this->getChildByID("left-side-menu")) {
            side->addChild(toolBtn);
            side->updateLayout();
        }
        else {
            toolBtn->setPosition({32.f, win.height / 2 - 40.f});
            menu->addChild(toolBtn);
        }

        // Layout Map: プレイボタンの左（右側は DL 数などの数字があるので）
        CCPoint layoutPos = {win.width / 2 - 75.f, win.height / 2 + 51.f};
        if (m_playBtnMenu && m_playBtnMenu->getChildrenCount() > 0) {
            auto play = static_cast<CCNode*>(m_playBtnMenu->getChildren()->objectAtIndex(0));
            // プレイボタンのメニューは画面に直接置かれているので、位置を足せば画面上の位置になる
            CCPoint world = m_playBtnMenu->getPosition() + play->getPosition();
            layoutPos = CCPoint{world.x - play->getScaledContentSize().width / 2 - 26.f, world.y + 18.f};
        }
        auto layoutSpr = ButtonSprite::create("Layout\nMap", "bigFont.fnt", "GJ_button_02.png", 0.6f);
        layoutSpr->setScale(0.38f);
        auto layoutBtn = CCMenuItemSpriteExtra::create(layoutSpr, this, menu_selector(LTLevelInfoLayer::onLayoutMap));
        layoutBtn->setPosition(layoutPos);
        menu->addChild(layoutBtn);

        // 曲の自動ダウンロード
        if (jp::flag("auto-song-download")) {
            Loader::get()->queueInMainThread([self = Ref(this)] {
                auto w = self->m_songWidget;
                if (w && w->m_downloadBtn && w->m_downloadBtn->isVisible() && w->m_downloadBtn->isEnabled()) {
                    w->onDownload(nullptr);
                }
            });
        }
        return true;
    }

    void onLevelTools(CCObject*) {
        if (m_level) {
            if (auto p = LevelToolsPopup::create(m_level)) p->show();
        }
    }

    void onLayoutMap(CCObject*) {
        if (!m_level) return;
        if (auto p = LayoutPopup::create(m_level)) p->show();
    }
};

// 公式レベルを選ぶ画面にも K++ ボタン（いま表示している公式レベルのツールを開く）
class $modify(LTLevelSelectLayer, LevelSelectLayer) {
    struct Fields {
        CCMenuItemSpriteExtra* plusBtn = nullptr;
    };

    bool init(int page) {
        if (!LevelSelectLayer::init(page)) return false;
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("level-tools"_spr);
        menu->setPosition({0, 0});
        this->addChild(menu, 10);
        auto spr = CircleButtonSprite::createWithSprite("kmenu.png"_spr, 0.85f, CircleBaseColor::Pink, CircleBaseSize::Small);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(LTLevelSelectLayer::onLevelTools));
        btn->setID("level-tools-button"_spr);
        btn->setPosition({28.f, win.height - 72.f});
        menu->addChild(btn);

        // 最後のページにだけ出す「＋」（マイレベル）
        CCNode* plusSpr = CircleButtonSprite::createWithSpriteFrameName("GJ_plusBtn_001.png", 1.f, CircleBaseColor::Green, CircleBaseSize::Medium);
        if (!plusSpr) plusSpr = ButtonSprite::create("+", "bigFont.fnt", "GJ_button_01.png", 1.f); // 画像がないときの代わり
        auto plus = CCMenuItemSpriteExtra::create(plusSpr, this, menu_selector(LTLevelSelectLayer::onMyLevels));
        plus->setID("my-levels-button"_spr);
        plus->setPosition({win.width / 2, win.height / 2 - 10.f});
        plus->setVisible(false);
        menu->addChild(plus);
        auto plusLabel = CCLabelBMFont::create(tr("マイレベル", "My levels"), "bigFont.fnt");
        plusLabel->setScale(0.4f);
        plusLabel->setPosition({plusSpr->getContentSize().width / 2, -12.f});
        plus->addChild(plusLabel);
        m_fields->plusBtn = plus;
        this->schedule(schedule_selector(LTLevelSelectLayer::updatePlus), 0.1f);
        return true;
    }

    // いまのページが最後のページか
    void updatePlus(float) {
        auto btn = m_fields->plusBtn;
        auto scroll = m_scrollLayer;
        if (!btn || !scroll || !scroll->m_pages || scroll->m_pages->count() == 0) return;
        int n = int(scroll->m_pages->count());
        // ページの数は使い回しの数なので、レベルの数（＋近日公開）は m_dynamicObjects などで数える
        int total = n;
        if (auto objs = scroll->m_dynamicObjects; objs && objs->count() > 0) total = int(objs->count());
        int idx = ((scroll->m_page % total) + total) % total;
        btn->setVisible(idx == total - 1);
    }

    void onMyLevels(CCObject*) { jpOpenMyLevels(); }

    // いま真ん中に出ているページの公式レベル
    GJGameLevel* currentLevel() {
        auto scroll = m_scrollLayer;
        if (!scroll) return nullptr;
        // ページの見た目は 3 枚を使い回しているので、レベルはページの一覧（m_dynamicObjects）から取る
        GJGameLevel* level = nullptr;
        if (auto objs = scroll->m_dynamicObjects; objs && objs->count() > 0) {
            int n = int(objs->count());
            int idx = ((scroll->m_page % n) + n) % n;
            level = typeinfo_cast<GJGameLevel*>(objs->objectAtIndex(unsigned(idx)));
        }
        else if (scroll->m_pages && scroll->m_pages->count() > 0) {
            int n = int(scroll->m_pages->count());
            int idx = ((scroll->m_page % n) + n) % n;
            if (auto page = typeinfo_cast<LevelPage*>(scroll->m_pages->objectAtIndex(unsigned(idx)))) level = page->m_level;
        }
        if (!level) return nullptr;
        int id = level->m_levelID.value();
        if (id <= 0) return nullptr; // 「近日公開」などのページ
        // プレイやリプレイに使えるよう、レベルの中身まで入ったものを取り直す
        return GameLevelManager::sharedState()->getMainLevel(id, false);
    }

    void onLevelTools(CCObject*) {
        if (auto level = currentLevel()) {
            if (auto p = LevelToolsPopup::create(level)) p->show();
        }
        else {
            Notification::create(tr("このページにはレベルがありません", "No level on this page"), NotificationIcon::Info, 2.f)->show();
        }
    }
};
