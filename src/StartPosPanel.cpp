// 開始位置の一覧画面（プレイ中の F7 か、ポーズ画面の「開始位置」ボタン）
//
// 上: 一覧（％・モード・速さ・ベスト・回数）。「行く」でそこから始める
// 下: 置く（ここ・％指定・10％ごと・死んだ所の手前）、ランダム、全部消す
#include <Geode/Geode.hpp>
#include <Geode/ui/NineSlice.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/TextInput.hpp>

#include "Cfg.hpp"
#include "StartPos.hpp"

using namespace geode::prelude;

namespace {

bool ja() { return jp::flag("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

void toast(std::string const& text, bool ok) {
    Notification::create(text, ok ? NotificationIcon::Success : NotificationIcon::Info, 1.8f)->show();
}

// 1 行だけ入力する小さな画面（名前・％）
class StartPosInputPopup : public Popup {
    TextInput* m_input = nullptr;
    std::function<void(std::string)> m_done;

    bool init(char const* titleText, char const* hint, std::string const& value, bool number, std::function<void(std::string)> done) {
        if (!Popup::init(280.f, 130.f, "GJ_square05.png")) return false;
        m_done = std::move(done);
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(titleText, "goldFont.fnt");
        title->setScale(0.6f);
        title->setPosition({size.width / 2, size.height - 20.f});
        m_mainLayer->addChild(title);
        m_input = TextInput::create(size.width - 40.f, hint, "chatFont.fnt");
        if (number) m_input->setCommonFilter(CommonFilter::Float);
        m_input->setMaxCharCount(number ? 6 : 30);
        m_input->setString(value);
        m_input->setPosition({size.width / 2, size.height / 2 + 2.f});
        m_mainLayer->addChild(m_input);
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu);
        auto spr = ButtonSprite::create("OK", "goldFont.fnt", "GJ_button_01.png", 0.8f);
        spr->setScale(0.6f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(StartPosInputPopup::onOk));
        btn->setPosition({size.width / 2, 22.f});
        menu->addChild(btn);
        return true;
    }

    void onOk(CCObject*) {
        std::string text = m_input->getString();
        auto done = m_done;
        this->onClose(nullptr);
        if (done) done(text);
    }

public:
    static void open(char const* title, char const* hint, std::string const& value, bool number, std::function<void(std::string)> done) {
        auto ret = new StartPosInputPopup();
        if (ret->init(title, hint, value, number, std::move(done))) {
            ret->autorelease();
            ret->show();
            return;
        }
        delete ret;
    }
};

class StartPosPanel : public Popup {
    std::vector<sp::Row> m_rows;
    CCNode* m_page = nullptr;
    int m_pageIndex = 0;
    static constexpr int kPerPage = 5;

    bool init() {
        if (!Popup::init(430.f, 286.f, "GJ_square05.png")) return false;
        this->setID("startpos-panel"_spr);
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(tr("開始位置", "Start positions"), "goldFont.fnt");
        title->setScale(0.65f);
        title->setPosition({size.width / 2, size.height - 18.f});
        m_mainLayer->addChild(title);

        // いま使っているもののページを開く
        auto rows = sp::rows();
        for (auto const& r : rows) if (r.active) m_pageIndex = r.index / kPerPage;
        this->build();
        return true;
    }

    CCLabelBMFont* label(std::string const& text, char const* font, float scale, CCPoint pos, float maxW, ccColor3B color = {255, 255, 255}) {
        auto l = CCLabelBMFont::create(text.c_str(), font);
        if (maxW > 0.f && l->getContentSize().width * scale > maxW) scale = maxW / l->getContentSize().width;
        l->setScale(scale);
        l->setAnchorPoint({0.f, 0.5f});
        l->setPosition(pos);
        l->setColor(color);
        m_page->addChild(l, 1);
        return l;
    }

    CCMenuItemSpriteExtra* button(CCMenu* menu, char const* text, char const* bg, float scale, SEL_MenuHandler sel, CCPoint pos, int tag = 0) {
        auto spr = ButtonSprite::create(text, "bigFont.fnt", bg, 0.6f);
        spr->setScale(scale);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, sel);
        btn->setTag(tag);
        btn->setPosition(pos);
        menu->addChild(btn);
        return btn;
    }

    CCNode* plate(float y, float h, bool active) {
        auto p = NineSlice::create("square02b_001.png");
        p->setContentSize({m_mainLayer->getContentSize().width - 28.f, h});
        p->setColor(active ? ccColor3B{30, 70, 40} : ccColor3B{0, 0, 0});
        p->setOpacity(active ? 160 : 90);
        p->setAnchorPoint({0.f, 0.5f});
        p->setPosition({14.f, y});
        m_page->addChild(p);
        return p;
    }

    void build() {
        if (m_page) m_page->removeFromParent();
        m_rows = sp::rows();
        auto size = m_mainLayer->getContentSize();
        m_page = CCNode::create();
        m_mainLayer->addChild(m_page, 2);
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_page->addChild(menu, 3);

        int pages = std::max(1, (int(m_rows.size()) + kPerPage - 1) / kPerPage);
        m_pageIndex = std::clamp(m_pageIndex, 0, pages - 1);

        // 先頭: レベルの最初（ここから始めた挑戦だけが記録に残る）
        float y = size.height - 46.f;
        bool fromStart = sp::atLevelStart();
        plate(y, 22.f, fromStart);
        label(tr("レベルの最初から（記録が残る）", "From the level start (counts)"), "bigFont.fnt", 0.32f, {24.f, y}, 280.f);
        if (!fromStart) button(menu, tr("行く", "Go"), "GJ_button_01.png", 0.42f, menu_selector(StartPosPanel::onGo), {size.width - 40.f, y}, -1);
        y -= 28.f;

        if (m_rows.empty()) {
            label(tr("まだ開始位置がありません。下のボタンか、プレイ中に F6 で置けます", "No start positions yet. Use the buttons below or press F6 while playing"),
                "chatFont.fnt", 0.6f, {24.f, y - 30.f}, size.width - 48.f, {180, 180, 195});
        }
        for (int k = 0; k < kPerPage; ++k) {
            int i = m_pageIndex * kPerPage + k;
            if (i >= int(m_rows.size())) break;
            auto const& r = m_rows[i];
            plate(y, 25.f, r.active);
            std::string head = r.percent >= 0 ? fmt::format("{}{:.1f}%", r.mine ? "" : tr("約 ", "~"), r.percent) : fmt::format("#{}", r.index + 1);
            if (!r.name.empty()) head += "  " + r.name;
            else if (!r.mine) head += tr("  レベルのもの", "  In level");
            label(head, "bigFont.fnt", 0.34f, {24.f, y + 5.f}, 235.f, r.active ? ccColor3B{140, 255, 160} : ccColor3B{255, 255, 255});
            std::string sub = r.info;
            if (r.tries > 0) {
                sub += fmt::format("   {} {}", r.tries, tr("回", "tries"));
                if (r.best > 0) sub += fmt::format("   {} {}%", tr("ベスト", "Best"), r.best);
                if (r.passes > 0) sub += fmt::format("   {} {}", tr("区間成功", "Passes"), r.passes);
            }
            label(sub, "chatFont.fnt", 0.48f, {24.f, y - 7.f}, 235.f, {180, 180, 195});
            button(menu, tr("行く", "Go"), "GJ_button_01.png", 0.42f, menu_selector(StartPosPanel::onGo), {size.width - 134.f, y}, i);
            if (r.mine) {
                button(menu, tr("名前", "Name"), "GJ_button_04.png", 0.36f, menu_selector(StartPosPanel::onName), {size.width - 84.f, y}, i);
                button(menu, "x", "GJ_button_06.png", 0.4f, menu_selector(StartPosPanel::onRemove), {size.width - 38.f, y}, i);
            }
            y -= 28.f;
        }

        // ページ送り
        if (pages > 1) {
            for (int d : {-1, 1}) {
                auto spr = CCSprite::createWithSpriteFrameName("navArrowBtn_001.png");
                spr->setScale(0.35f);
                if (d < 0) spr->setFlipX(true);
                auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(StartPosPanel::onPage));
                btn->setTag(d);
                btn->setPosition({size.width - 66.f + d * 28.f, size.height - 20.f});
                menu->addChild(btn);
            }
            auto l = label(fmt::format("{}/{}", m_pageIndex + 1, pages), "goldFont.fnt", 0.35f, {size.width - 66.f, size.height - 20.f}, 0.f);
            l->setAnchorPoint({0.5f, 0.5f});
        }

        // 置く・その他
        bool plat = sp::platformer();
        struct B { char const* t; SEL_MenuHandler sel; char const* bg; bool show; };
        int worst = sp::worstPercent();
        auto worstText = worst >= 0 ? fmt::format("{} ({}%)", tr("いちばん死ぬ所の手前", "Before worst spot"), worst) : std::string(tr("いちばん死ぬ所の手前", "Before worst spot"));
        B const top[] = {
            {tr("ここに置く", "Place here"), menu_selector(StartPosPanel::onHere), "GJ_button_01.png", true},
            {tr("死んだ所の手前", "Before last death"), menu_selector(StartPosPanel::onDeath), "GJ_button_01.png", true},
            {worstText.c_str(), menu_selector(StartPosPanel::onWorst), "GJ_button_01.png", !plat},
        };
        B const bottom[] = {
            {tr("％で置く", "Place at %"), menu_selector(StartPosPanel::onPercent), "GJ_button_02.png", !plat},
            {tr("10%ごとに置く", "Every 10%"), menu_selector(StartPosPanel::onEvery), "GJ_button_02.png", !plat},
            {tr("ランダムに行く", "Go random"), menu_selector(StartPosPanel::onRandom), "GJ_button_04.png", !m_rows.empty()},
            {tr("置いたものを全部消す", "Delete all mine"), menu_selector(StartPosPanel::onRemoveAll), "GJ_button_06.png", std::any_of(m_rows.begin(), m_rows.end(), [](auto const& r) { return r.mine; })},
        };
        auto place = [&](auto const& list, float rowY) {
            std::vector<CCMenuItemSpriteExtra*> made;
            float total = 0.f;
            for (auto const& b : list) {
                if (!b.show) continue;
                auto btn = button(menu, b.t, b.bg, 0.38f, b.sel, {0, 0});
                made.push_back(btn);
                total += btn->getScaledContentSize().width;
            }
            float gap = 6.f;
            total += gap * float(std::max(0, int(made.size()) - 1));
            float fit = std::min(1.f, (size.width - 24.f) / std::max(1.f, total));
            float x = size.width / 2 - total * fit / 2;
            for (auto btn : made) {
                float w = btn->getScaledContentSize().width * fit;
                if (fit < 1.f) {
                    btn->setScale(btn->getScale() * fit);
                    btn->m_baseScale = btn->getScale();
                }
                btn->setPosition({x + w / 2, rowY});
                x += w + gap * fit;
            }
        };
        place(top, 44.f);
        place(bottom, 20.f);
        handleTouchPriority(this);
    }

    void refresh() {
        Loader::get()->queueInMainThread([self = Ref(this)] { self->build(); });
    }

    // 置いた結果を知らせて、一覧を作り直す
    void report(std::string const& why) {
        toast(why.empty() ? std::string(tr("開始位置を置きました", "Start position placed")) : why, why.empty());
        this->refresh();
    }

    void onGo(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        this->onClose(nullptr);
        sp::go(i);
    }

    void onRandom(CCObject*) {
        this->onClose(nullptr);
        sp::goRandom();
    }

    void onHere(CCObject*) { this->report(sp::placeHere()); }
    void onDeath(CCObject*) { this->report(sp::placeBeforeLastDeath()); }
    void onWorst(CCObject*) { this->report(sp::placeBeforeWorst()); }

    void onPercent(CCObject*) {
        StartPosInputPopup::open(tr("何％に置く？", "Place at what %?"), tr("例: 45.5", "e.g. 45.5"), "", true, [self = Ref(this)](std::string text) {
            if (text.empty()) return;
            self->report(sp::placeAtPercent(std::clamp(std::atof(text.c_str()), 0.0, 100.0)));
        });
    }

    void onEvery(CCObject*) {
        int n = sp::placeEvery(10);
        toast(n > 0 ? (ja() ? fmt::format("{} か所に置きました", n) : fmt::format("Placed {}", n))
                    : std::string(tr("置ける場所がありません（一度進んだ所までに置けます）", "Nowhere to place (only up to where you've reached)")), n > 0);
        this->refresh();
    }

    void onName(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        if (i < 0 || i >= int(m_rows.size())) return;
        StartPosInputPopup::open(tr("開始位置の名前", "Start position name"), tr("例: 難しいシップ", "e.g. Hard ship"), m_rows[i].name, false, [self = Ref(this), i](std::string text) {
            sp::rename(i, text);
            self->refresh();
        });
    }

    void onRemove(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        if (i < 0 || i >= int(m_rows.size())) return;
        // 使っているものを消すと、レベルの最初に戻るので画面も閉じる
        bool active = m_rows[i].active;
        if (active) this->onClose(nullptr);
        sp::remove(i);
        if (!active) this->refresh();
    }

    void onRemoveAll(CCObject*) {
        createQuickPopup(tr("全部消す", "Delete all"), tr("自分で置いた開始位置を全部消しますか？\n（レベルにもともとあるものは残ります）", "Delete all start positions you placed?\n(The ones in the level stay)"),
            tr("やめる", "Cancel"), tr("消す", "Delete"), [self = Ref(this)](FLAlertLayer*, bool yes) {
                if (!yes) return;
                bool active = std::any_of(self->m_rows.begin(), self->m_rows.end(), [](auto const& r) { return r.mine && r.active; });
                if (active) self->onClose(nullptr);
                sp::removeAllMine();
                if (!active) self->refresh();
            });
    }

    void onPage(CCObject* sender) {
        m_pageIndex += static_cast<CCNode*>(sender)->getTag();
        this->refresh();
    }

public:
    static StartPosPanel* create() {
        auto ret = new StartPosPanel();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

} // namespace

void jpOpenStartPosPanel() {
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    if (!scene || !sp::usable()) {
        toast(tr("レベルを遊んでいるときに使えます", "Use this while playing a level"), false);
        return;
    }
    if (scene->getChildByID("startpos-panel"_spr)) return;
    // プレイ中なら、まずポーズする
    if (!scene->getChildByType<PauseLayer>(0)) {
        if (auto pl = PlayLayer::get()) pl->pauseGame(false);
    }
    if (auto p = StartPosPanel::create()) p->show();
}
