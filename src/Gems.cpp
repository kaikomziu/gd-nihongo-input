// 隠れた名作（Hidden Gems）ガチャ
//
// オンラインの「マジック」「新着」「トレンドの奥のほう」から何ページか取ってきて、
// ダウンロード数が少ない（100〜5,000）のに、いいね率（いいね ÷ DL）が高いレベルを探す。
// 上位の中からランダムに 1 つを「今日の 1 レベル」として出す（その日のうちは同じレベル。引き直しもできる）。
#include <Geode/Geode.hpp>
#include <Geode/ui/NineSlice.hpp>
#include <Geode/ui/Notification.hpp>

#include <algorithm>
#include <ctime>
#include <random>

using namespace geode::prelude;

namespace {

bool ja() { return Mod::get()->getSettingValue<bool>("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

constexpr int kMinDl = 100;
constexpr int kMaxDl = 5000;

std::string today() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    return fmt::format("{:04}-{:02}-{:02}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}

// いいね率（DL が少なすぎるものは低めに見る）
double gemScore(GJGameLevel* l) {
    if (l->m_downloads < kMinDl || l->m_downloads > kMaxDl || l->m_likes < 5) return -1.0;
    double ratio = double(l->m_likes) / double(l->m_downloads);
    // 少しだけ DL 数の多さも足して、たまたまの高率を抑える
    return ratio * (1.0 + std::log10(double(l->m_downloads)) / 10.0);
}

class GemPopup : public Popup, public LevelManagerDelegate {
    struct Query { SearchType type; int page; };
    std::vector<Query> m_queries;
    size_t m_next = 0;
    std::vector<Ref<GJGameLevel>> m_candidates;
    Ref<GJGameLevel> m_pick;
    LevelManagerDelegate* m_prev = nullptr;
    bool m_waiting = false;
    bool m_byId = false; // 今日のレベルを ID で取り直しているところ
    CCNode* m_content = nullptr;

    bool init() {
        if (!Popup::init(360.f, 230.f, "GJ_square05.png")) return false;
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(ja() ? "隠れた名作ガチャ" : "Hidden Gems", "goldFont.fnt");
        title->setScale(0.7f);
        title->setPosition({size.width / 2, size.height - 20.f});
        m_mainLayer->addChild(title);
        auto sub = CCLabelBMFont::create(tr("DL が少ないのに、いいね率が高いレベル", "Few downloads, high like rate"), "chatFont.fnt");
        sub->setScale(0.55f);
        sub->setColor({170, 170, 185});
        sub->setPosition({size.width / 2, size.height - 38.f});
        m_mainLayer->addChild(sub);

        // 今日のレベルがもう決まっていれば、それを出す
        auto mod = Mod::get();
        int savedId = mod->getSavedValue<int>("gem-level", 0);
        if (mod->getSavedValue<std::string>("gem-date", "") == today() && savedId > 0) {
            this->fetchById(savedId);
        }
        else {
            this->roll();
        }
        return true;
    }

    void setDelegate() {
        auto glm = GameLevelManager::sharedState();
        if (glm->m_levelManagerDelegate != this) m_prev = glm->m_levelManagerDelegate;
        glm->m_levelManagerDelegate = this;
    }

    void restoreDelegate() {
        auto glm = GameLevelManager::sharedState();
        if (glm->m_levelManagerDelegate == this) glm->m_levelManagerDelegate = m_prev;
    }

    void clearContent() {
        if (m_content) m_content->removeFromParent();
        m_content = CCNode::create();
        m_mainLayer->addChild(m_content);
    }

    void showStatus(std::string const& text) {
        this->clearContent();
        auto size = m_mainLayer->getContentSize();
        auto l = CCLabelBMFont::create(text.c_str(), "chatFont.fnt");
        l->setScale(0.7f);
        l->setPosition({size.width / 2, size.height / 2 - 6.f});
        m_content->addChild(l);
    }

    // ---------- 探す ----------
    void roll() {
        std::mt19937 rng{std::random_device{}()};
        auto pick = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
        m_queries = {
            {SearchType::Magic, pick(0, 15)},
            {SearchType::Magic, pick(16, 40)},
            {SearchType::Trending, pick(10, 40)},
            {SearchType::Recent, pick(3, 20)},
        };
        m_next = 0;
        m_candidates.clear();
        m_byId = false;
        this->nextQuery();
    }

    void nextQuery() {
        if (m_next >= m_queries.size()) {
            this->finishRoll();
            return;
        }
        this->showStatus(ja() ? fmt::format("さがし中... ({} / {})", m_next + 1, m_queries.size())
                              : fmt::format("Searching... ({} / {})", m_next + 1, m_queries.size()));
        auto q = m_queries[m_next++];
        auto obj = GJSearchObject::create(q.type);
        obj->m_page = q.page;
        auto glm = GameLevelManager::sharedState();
        if (auto stored = glm->getStoredOnlineLevels(obj->getKey())) {
            this->addCandidates(stored);
            Loader::get()->queueInMainThread([self = Ref(this)] { self->nextQuery(); });
            return;
        }
        m_waiting = true;
        this->setDelegate();
        glm->getOnlineLevels(obj);
    }

    void addCandidates(CCArray* levels) {
        if (!levels) return;
        for (auto l : CCArrayExt<GJGameLevel*>(levels)) {
            if (l && gemScore(l) > 0.0) m_candidates.push_back(l);
        }
    }

    void finishRoll() {
        if (m_candidates.empty()) {
            this->showResultButtons(tr("今回は見つかりませんでした。もう一回引いてみて！", "Nothing this time. Try again!"));
            return;
        }
        std::stable_sort(m_candidates.begin(), m_candidates.end(),
            [](auto const& a, auto const& b) { return gemScore(a) > gemScore(b); });
        // 上位 5 つの中からランダム
        std::mt19937 rng{std::random_device{}()};
        size_t top = std::min<size_t>(5, m_candidates.size());
        m_pick = m_candidates[std::uniform_int_distribution<size_t>(0, top - 1)(rng)];
        Mod::get()->setSavedValue("gem-date", today());
        Mod::get()->setSavedValue("gem-level", m_pick->m_levelID.value());
        this->showPick();
    }

    void fetchById(int id) {
        m_byId = true;
        this->showStatus(tr("今日のレベルを読み込み中...", "Loading today's level..."));
        auto obj = GJSearchObject::create(SearchType::Search, fmt::format("{}", id));
        auto glm = GameLevelManager::sharedState();
        if (auto stored = glm->getStoredOnlineLevels(obj->getKey())) {
            this->onById(stored);
            return;
        }
        m_waiting = true;
        this->setDelegate();
        glm->getOnlineLevels(obj);
    }

    void onById(CCArray* levels) {
        m_byId = false;
        if (levels && levels->count() > 0) {
            m_pick = static_cast<GJGameLevel*>(levels->objectAtIndex(0));
            this->showPick();
        }
        else {
            this->roll();
        }
    }

    // GameLevelManager からの結果
    void onLoaded(CCArray* levels) {
        if (!m_waiting) return;
        m_waiting = false;
        this->restoreDelegate();
        if (m_byId) {
            this->onById(levels);
            return;
        }
        this->addCandidates(levels);
        this->nextQuery();
    }
    void onFailed() {
        if (!m_waiting) return;
        m_waiting = false;
        this->restoreDelegate();
        if (m_byId) {
            this->onById(nullptr);
            return;
        }
        this->nextQuery();
    }
    void loadLevelsFinished(CCArray* levels, char const*) override { this->onLoaded(levels); }
    void loadLevelsFinished(CCArray* levels, char const*, int) override { this->onLoaded(levels); }
    void loadLevelsFailed(char const*) override { this->onFailed(); }
    void loadLevelsFailed(char const*, int) override { this->onFailed(); }
    void setupPageInfo(std::string, char const*) override {}

    // ---------- 表示 ----------
    void showPick() {
        this->clearContent();
        auto size = m_mainLayer->getContentSize();
        auto l = m_pick.data();

        auto badge = CCLabelBMFont::create(tr("今日の 1 レベル", "Today's gem"), "bigFont.fnt");
        badge->setScale(0.35f);
        badge->setColor({255, 120, 170});
        badge->setPosition({size.width / 2, size.height - 62.f});
        m_content->addChild(badge);

        auto card = NineSlice::create("square02b_001.png");
        card->setContentSize({size.width - 40.f, 80.f});
        card->setColor({0, 0, 0});
        card->setOpacity(90);
        card->setPosition({size.width / 2, size.height / 2 - 8.f});
        m_content->addChild(card);

        auto name = CCLabelBMFont::create(std::string(l->m_levelName).c_str(), "goldFont.fnt");
        name->setScale(0.7f);
        float maxW = size.width - 60.f;
        if (name->getScaledContentSize().width > maxW) name->setScale(0.7f * maxW / name->getScaledContentSize().width);
        name->setPosition({size.width / 2, size.height / 2 + 16.f});
        m_content->addChild(name);
        auto by = CCLabelBMFont::create(fmt::format("by {}", std::string(l->m_creatorName)).c_str(), "chatFont.fnt");
        by->setScale(0.6f);
        by->setPosition({size.width / 2, size.height / 2 - 4.f});
        m_content->addChild(by);
        double ratio = l->m_downloads > 0 ? 100.0 * l->m_likes / l->m_downloads : 0.0;
        auto stats = CCLabelBMFont::create(
            (ja() ? fmt::format("DL {}   いいね {}   いいね率 {:.1f}%", l->m_downloads, l->m_likes, ratio)
                  : fmt::format("DL {}   Likes {}   Like rate {:.1f}%", l->m_downloads, l->m_likes, ratio)).c_str(),
            "chatFont.fnt");
        stats->setScale(0.55f);
        stats->setColor({170, 170, 185});
        stats->setPosition({size.width / 2, size.height / 2 - 24.f});
        m_content->addChild(stats);

        this->addButtons(true);
    }

    void showResultButtons(char const* text) {
        this->showStatus(text);
        this->addButtons(false);
    }

    void addButtons(bool canOpen) {
        auto size = m_mainLayer->getContentSize();
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_content->addChild(menu);
        auto again = ButtonSprite::create(tr("もう一回引く", "Roll again"), "goldFont.fnt", "GJ_button_04.png", 0.8f);
        again->setScale(0.6f);
        auto againBtn = CCMenuItemSpriteExtra::create(again, this, menu_selector(GemPopup::onAgain));
        againBtn->setPosition({canOpen ? size.width / 2 - 70.f : size.width / 2, 28.f});
        menu->addChild(againBtn);
        if (canOpen) {
            auto open = ButtonSprite::create(tr("見に行く", "Open"), "goldFont.fnt", "GJ_button_01.png", 0.8f);
            open->setScale(0.6f);
            auto openBtn = CCMenuItemSpriteExtra::create(open, this, menu_selector(GemPopup::onOpen));
            openBtn->setPosition({size.width / 2 + 70.f, 28.f});
            menu->addChild(openBtn);
        }
        handleTouchPriority(this);
    }

    void onAgain(CCObject*) {
        if (m_waiting) return;
        this->roll();
    }

    void onOpen(CCObject*) {
        if (!m_pick) return;
        Ref<GJGameLevel> level = m_pick;
        // 開いているポップアップ（ガチャ・karuwaka menu）を閉じてからレベル画面へ
        this->onClose(nullptr);
        if (auto scene = CCDirector::sharedDirector()->getRunningScene()) {
            if (auto menu = typeinfo_cast<FLAlertLayer*>(scene->getChildByID("karuwaka-menu"_spr))) menu->keyBackClicked();
        }
        CCDirector::sharedDirector()->pushScene(CCTransitionFade::create(0.5f, LevelInfoLayer::scene(level, false)));
    }

    void onClose(CCObject* sender) override {
        m_waiting = false;
        this->restoreDelegate();
        Popup::onClose(sender);
    }

public:
    ~GemPopup() override { this->restoreDelegate(); }

    static GemPopup* create() {
        auto ret = new GemPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

} // namespace

void jpOpenGems() {
    if (auto p = GemPopup::create()) p->show();
}
