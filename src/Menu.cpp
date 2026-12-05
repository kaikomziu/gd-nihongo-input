// karuwaka menu: F2 で開くこの MOD の設定画面（左にタブ、右に設定の一覧）
#include <Geode/Geode.hpp>
#include <Geode/binding/CCMenuItemToggler.hpp>
#include <Geode/binding/FLAlertLayer.hpp>
#include <Geode/ui/NineSlice.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>

#include <Windows.h>

#include <array>

#include "Menu.hpp"
#include "Translate.hpp"

using namespace geode::prelude;

namespace {

constexpr char const* kMenuId = "karuwaka-menu"_spr;
constexpr float kWidth = 440.f;
constexpr float kHeight = 260.f;
constexpr float kSideW = 120.f; // 左のタブ列の幅
constexpr float kPad = 10.f;

ccColor3B const kAccent{255, 120, 170}; // 選択中のタブの色

// メニューの表示言語は「日本語化」の設定に合わせる
bool ja() { return jp::translateEnabled(); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

// フォントの候補（右の矢印で順に切り替える）
constexpr std::array<char const*, 5> kFonts{
    "Meiryo", "Yu Gothic UI", "BIZ UDGothic", "MS Gothic", "Meiryo UI",
};

enum class Tab { General, Display, About };

// 角の丸い板（暗い半透明）
NineSlice* panel(float w, float h, GLubyte opacity, ccColor3B color = {0, 0, 0}) {
    auto p = NineSlice::create("square02b_001.png");
    p->setContentSize({w, h});
    p->setColor(color);
    p->setOpacity(opacity);
    p->setAnchorPoint({0.f, 0.f});
    return p;
}

// 幅に収まるように文字を縮める
void fitWidth(CCLabelBMFont* label, float maxW, float scale) {
    label->setScale(scale);
    float w = label->getContentSize().width * scale;
    if (w > maxW && w > 0.f) label->setScale(scale * maxW / w);
}

class KaruwakaMenu : public Popup {
protected:
    Tab m_tab = Tab::General;
    CCNode* m_side = nullptr;
    CCNode* m_body = nullptr;

    bool init() {
        if (!Popup::init(kWidth, kHeight, "GJ_square05.png")) return false;
        this->setID(kMenuId);
        this->rebuild();
        return true;
    }

    void rebuild() {
        this->buildSide();
        this->buildBody();
    }

    // ---------- 左: タブ ----------
    void buildSide() {
        if (m_side) m_side->removeFromParent();
        m_side = CCNode::create();
        m_mainLayer->addChild(m_side);

        float h = kHeight - kPad * 2;
        auto bg = panel(kSideW, h, 110);
        bg->setPosition({kPad, kPad});
        m_side->addChild(bg);

        // 上: MOD の名前
        auto name = CCLabelBMFont::create("karuwaka", "goldFont.fnt");
        name->setScale(0.6f);
        name->setPosition({kPad + kSideW / 2, kHeight - kPad - 18.f});
        m_side->addChild(name);
        auto sub = CCLabelBMFont::create("menu", "bigFont.fnt");
        sub->setScale(0.35f);
        sub->setColor({200, 200, 200});
        sub->setPosition({kPad + kSideW / 2, kHeight - kPad - 34.f});
        m_side->addChild(sub);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_side->addChild(menu);

        struct Item { Tab tab; char const* jaText; char const* enText; };
        Item const items[] = {
            {Tab::General, "一般", "General"},
            {Tab::Display, "表示", "Display"},
            {Tab::About, "情報", "About"},
        };

        float y = kHeight - kPad - 70.f;
        for (auto const& it : items) {
            bool sel = it.tab == m_tab;
            float w = kSideW - 12.f, hh = 30.f;

            auto node = CCNode::create();
            node->setContentSize({w, hh});
            auto plate = panel(w, hh, sel ? 200 : 90, sel ? ccColor3B{40, 40, 52} : ccColor3B{0, 0, 0});
            node->addChild(plate);
            if (sel) {
                // 選択中: 左に色の帯と白い枠
                auto bar = CCLayerColor::create({kAccent.r, kAccent.g, kAccent.b, 255}, 4.f, hh - 10.f);
                bar->setPosition({4.f, 5.f});
                node->addChild(bar);
                auto frame = NineSlice::create("GJ_square07.png");
                frame->setContentSize({w, hh});
                frame->setAnchorPoint({0.f, 0.f});
                frame->setOpacity(60);
                node->addChild(frame);
            }
            auto label = CCLabelBMFont::create(ja() ? it.jaText : it.enText, "bigFont.fnt");
            fitWidth(label, w - 24.f, 0.45f);
            label->setAnchorPoint({0.f, 0.5f});
            label->setPosition({16.f, hh / 2});
            if (!sel) label->setColor({190, 190, 190});
            node->addChild(label);

            auto btn = CCMenuItemSpriteExtra::create(node, this, menu_selector(KaruwakaMenu::onTab));
            btn->setTag(static_cast<int>(it.tab));
            btn->m_scaleMultiplier = 1.03f;
            btn->setPosition({kPad + 6.f + w / 2, y});
            menu->addChild(btn);
            y -= hh + 6.f;
        }

        // 下: F2 の案内
        auto hint = CCLabelBMFont::create(tr("F2 で開く／閉じる", "F2 to open/close"), "chatFont.fnt");
        fitWidth(hint, kSideW - 16.f, 0.5f);
        hint->setColor({150, 150, 150});
        hint->setPosition({kPad + kSideW / 2, kPad + 12.f});
        m_side->addChild(hint);
    }

    // ---------- 右: 中身 ----------
    float bodyX() const { return kPad * 2 + kSideW; }
    float bodyW() const { return kWidth - bodyX() - kPad; }

    void buildBody() {
        if (m_body) m_body->removeFromParent();
        m_body = CCNode::create();
        m_mainLayer->addChild(m_body);

        auto bg = panel(bodyW(), kHeight - kPad * 2, 110);
        bg->setPosition({bodyX(), kPad});
        m_body->addChild(bg);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        menu->setID("body-menu");
        m_body->addChild(menu);

        switch (m_tab) {
            case Tab::General: this->buildGeneral(menu); break;
            case Tab::Display: this->buildDisplay(menu); break;
            case Tab::About: this->buildAbout(menu); break;
        }
    }

    // 見出し
    void heading(char const* text, float y) {
        auto label = CCLabelBMFont::create(text, "goldFont.fnt");
        fitWidth(label, bodyW() - 24.f, 0.55f);
        label->setAnchorPoint({0.f, 0.5f});
        label->setPosition({bodyX() + 12.f, y});
        m_body->addChild(label);
    }

    // 2 列の格子の 1 マスの左下
    CCPoint cell(int index) const {
        float colW = (bodyW() - 16.f) / 2;
        int col = index % 2, row = index / 2;
        return {bodyX() + 8.f + col * colW, kHeight - kPad - 58.f - row * 44.f};
    }

    // チェックボックス 1 つ（設定の bool と結びつける）
    void checkRow(CCMenu* menu, int index, char const* setting, char const* label, char const* info) {
        auto p = cell(index);
        float colW = (bodyW() - 16.f) / 2;

        auto off = CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png");
        auto on = CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png");
        auto toggler = CCMenuItemToggler::create(off, on, this, menu_selector(KaruwakaMenu::onCheck));
        toggler->setScale(0.7f);
        toggler->toggle(Mod::get()->getSettingValue<bool>(setting));
        toggler->setUserObject(CCString::create(setting));
        toggler->setPosition({p.x + 16.f, p.y});
        menu->addChild(toggler);

        auto text = CCLabelBMFont::create(label, "bigFont.fnt");
        text->setAnchorPoint({0.f, 0.5f});
        fitWidth(text, colW - 60.f, 0.42f);
        text->setPosition({p.x + 36.f, p.y});
        m_body->addChild(text);

        if (info) this->infoButton(menu, {p.x + 40.f + text->getScaledContentSize().width + 8.f, p.y + 6.f}, label, info);
    }

    void infoButton(CCMenu* menu, CCPoint pos, char const* title, char const* desc) {
        auto spr = CCSprite::createWithSpriteFrameName("GJ_infoIcon_001.png");
        spr->setScale(0.45f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(KaruwakaMenu::onInfo));
        btn->setUserObject(CCArray::create(CCString::create(title), CCString::create(desc), nullptr));
        btn->setPosition(pos);
        menu->addChild(btn);
    }

    // 「名前  [<] 値 [>]」の行
    void stepRow(CCMenu* menu, int index, char const* label, std::string const& value, int tag) {
        auto p = cell(index);
        float colW = (bodyW() - 16.f) / 2;

        auto text = CCLabelBMFont::create(label, "bigFont.fnt");
        text->setAnchorPoint({0.f, 0.5f});
        fitWidth(text, colW - 12.f, 0.38f);
        text->setPosition({p.x + 6.f, p.y + 9.f});
        m_body->addChild(text);

        auto val = CCLabelBMFont::create(value.c_str(), "bigFont.fnt");
        fitWidth(val, colW - 70.f, 0.38f);
        val->setPosition({p.x + colW / 2, p.y - 9.f});
        m_body->addChild(val);

        for (int dir : {-1, 1}) {
            auto spr = CCSprite::createWithSpriteFrameName("GJ_arrow_03_001.png");
            spr->setScale(0.35f);
            if (dir > 0) spr->setFlipX(true);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(KaruwakaMenu::onStep));
            btn->setTag(tag * 2 + (dir > 0 ? 1 : 0));
            btn->setPosition({p.x + colW / 2 + dir * (colW / 2 - 16.f), p.y - 9.f});
            menu->addChild(btn);
        }
    }

    void buildGeneral(CCMenu* menu) {
        this->heading(tr("一般", "General"), kHeight - kPad - 20.f);
        this->checkRow(menu, 0, "translate", tr("日本語化", "Japanese UI"),
            tr("ゲームのメニューやボタンを\n日本語にします。", "Translate menus and buttons\ninto Japanese."));
        this->checkRow(menu, 1, "ime", tr("日本語入力", "Japanese input"),
            tr("入力欄で IME（日本語入力）を\n使えるようにします。", "Use the IME (Japanese input)\nin text fields."));
    }

    void buildDisplay(CCMenu* menu) {
        this->heading(tr("日本語の表示", "Japanese text"), kHeight - kPad - 20.f);
        this->checkRow(menu, 0, "outline", tr("黒いフチ", "Outline"),
            tr("日本語の文字に黒いフチを\n付けます。", "Draw a black outline\naround Japanese text."));
        auto mod = Mod::get();
        this->stepRow(menu, 2, tr("文字の大きさ", "Text size"),
            fmt::format("{:.2f}", mod->getSettingValue<double>("font-scale")), 0);
        this->stepRow(menu, 3, tr("フォント", "Font"), mod->getSettingValue<std::string>("font"), 1);
    }

    void buildAbout(CCMenu* menu) {
        auto mod = Mod::get();
        this->heading("karuwaka super mod++", kHeight - kPad - 20.f);

        std::string lines[] = {
            fmt::format("{} {}", tr("バージョン", "Version"), mod->getVersion().toVString()),
            fmt::format("{} かるわか", tr("作者", "Author")),
            tr("日本語の入力・表示と、GD の日本語化", "Japanese input, display and UI translation"),
            tr("MOD がない人には日本語がローマ字で見えます", "Players without this mod see romaji"),
        };
        float y = kHeight - kPad - 50.f;
        for (auto const& line : lines) {
            auto label = CCLabelBMFont::create(line.c_str(), "chatFont.fnt");
            label->setAnchorPoint({0.f, 0.5f});
            fitWidth(label, bodyW() - 24.f, 0.7f);
            label->setPosition({bodyX() + 12.f, y});
            m_body->addChild(label);
            y -= 22.f;
        }

        auto spr = ButtonSprite::create("GitHub", "goldFont.fnt", "GJ_button_04.png", 0.8f);
        spr->setScale(0.7f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(KaruwakaMenu::onGithub));
        btn->setPosition({bodyX() + bodyW() / 2, kPad + 30.f});
        menu->addChild(btn);
    }

    // ---------- 操作 ----------
    void onTab(CCObject* sender) {
        auto tab = static_cast<Tab>(static_cast<CCNode*>(sender)->getTag());
        if (tab == m_tab) return;
        m_tab = tab;
        Loader::get()->queueInMainThread([self = Ref(this)] { self->rebuild(); });
    }

    void onCheck(CCObject* sender) {
        // toggle される前に呼ばれるので、今の状態の逆が新しい値
        auto toggler = static_cast<CCMenuItemToggler*>(sender);
        std::string setting = static_cast<CCString*>(toggler->getUserObject())->getCString();
        bool next = !toggler->isToggled();
        Mod::get()->setSettingValue<bool>(setting, next);

        if (setting == "ime") {
            jpApplyImeSetting();
        }
        else {
            // 日本語化・フチ: 今の画面のラベルを作り直す。日本語化はメニューの言語も変わる
            jpRetranslateScene();
            if (setting == "translate") {
                Loader::get()->queueInMainThread([self = Ref(this)] { self->rebuild(); });
            }
        }
    }

    void onStep(CCObject* sender) {
        int tag = static_cast<CCNode*>(sender)->getTag();
        int dir = (tag % 2) ? 1 : -1;
        auto mod = Mod::get();
        if (tag / 2 == 0) {
            double v = mod->getSettingValue<double>("font-scale") + dir * 0.05;
            v = std::clamp(v, 0.5, 2.0);
            mod->setSettingValue<double>("font-scale", std::round(v * 100.0) / 100.0);
        }
        else {
            auto cur = mod->getSettingValue<std::string>("font");
            int i = 0;
            for (int k = 0; k < int(kFonts.size()); ++k) if (cur == kFonts[k]) i = k;
            i = (i + dir + int(kFonts.size())) % int(kFonts.size());
            mod->setSettingValue<std::string>("font", kFonts[i]);
        }
        jpRetranslateScene();
        Loader::get()->queueInMainThread([self = Ref(this)] { self->buildBody(); });
    }

    void onInfo(CCObject* sender) {
        auto arr = static_cast<CCArray*>(static_cast<CCNode*>(sender)->getUserObject());
        auto title = static_cast<CCString*>(arr->objectAtIndex(0))->getCString();
        auto desc = static_cast<CCString*>(arr->objectAtIndex(1))->getCString();
        FLAlertLayer::create(title, desc, "OK")->show();
    }

    void onGithub(CCObject*) {
        utils::web::openLinkInBrowser("https://github.com/kaikomziu/gd-nihongo-input");
    }

public:
    static KaruwakaMenu* create() {
        auto ret = new KaruwakaMenu();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    void close() { this->onClose(nullptr); }
};

} // namespace

void jpOpenMenu() {
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    if (!scene) return;
    // 開いていたら閉じる（F2 で開閉）
    if (auto open = typeinfo_cast<KaruwakaMenu*>(scene->getChildByID(kMenuId))) {
        open->close();
        return;
    }
    if (auto popup = KaruwakaMenu::create()) popup->show();
}

// 初めて起動したとき、Windows が日本語なら日本語化を ON にしておく
$on_mod(Loaded) {
    auto mod = Mod::get();
    if (!mod->getSavedValue<bool>("translate-initialized", false)) {
        mod->setSavedValue<bool>("translate-initialized", true);
        if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE) {
            mod->setSettingValue<bool>("translate", true);
        }
    }
}

// ---------- ホーム画面・ポーズ画面のボタン ----------

namespace {

// ピンクの丸に「K++」のボタン
CCMenuItemSpriteExtra* menuButton(CCObject* target, SEL_MenuHandler cb, CircleBaseSize size) {
    auto spr = CircleButtonSprite::createWithSprite("kmenu.png"_spr, 0.9f, CircleBaseColor::Pink, size);
    auto btn = CCMenuItemSpriteExtra::create(spr, target, cb);
    btn->setID("karuwaka-menu-button"_spr);
    return btn;
}

} // namespace

class $modify(KMMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        // 下のボタン列（実績・設定・統計…）の右に並べる
        if (auto menu = this->getChildByID("bottom-menu")) {
            menu->addChild(menuButton(this, menu_selector(KMMenuLayer::onKaruwakaMenu), CircleBaseSize::MediumAlt));
            menu->updateLayout();
        }
        return true;
    }

    void onKaruwakaMenu(CCObject*) { jpOpenMenu(); }
};

class $modify(KMPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        // 左上の角に置く
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("karuwaka-pause-menu"_spr);
        menu->setPosition({0, 0});
        auto btn = menuButton(this, menu_selector(KMPauseLayer::onKaruwakaMenu), CircleBaseSize::Small);
        btn->setPosition({30.f, win.height - 30.f});
        menu->addChild(btn);
        this->addChild(menu, 10);
    }

    void onKaruwakaMenu(CCObject*) { jpOpenMenu(); }
};
