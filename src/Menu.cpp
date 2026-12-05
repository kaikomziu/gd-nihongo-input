// karuwaka menu: F2 で開くこの MOD の設定画面（左にタブ、右に設定の一覧）
#include <Geode/Geode.hpp>
#include <Geode/binding/CCMenuItemToggler.hpp>
#include <Geode/binding/FLAlertLayer.hpp>
#include <Geode/ui/NineSlice.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/Notification.hpp>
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

enum class Tab { General, Display, Play, Friends, About };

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

class KaruwakaMenu : public Popup, public LevelManagerDelegate, public UploadActionDelegate {
protected:
    Tab m_tab = Tab::General;
    CCNode* m_side = nullptr;
    CCNode* m_body = nullptr;

    // フレンドタブ
    TextInput* m_nameInput = nullptr;
    TextInput* m_msgInput = nullptr;
    std::string m_query;          // 最後に検索した名前
    std::string m_message;        // 申請に付けるメッセージ
    std::string m_status;         // 「検索中...」などの表示
    Ref<CCArray> m_users;         // 検索結果（GJUserScore）
    int m_sendingTo = 0;          // 申請を送っている相手の accountID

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
            {Tab::Play, "プレイ", "Gameplay"},
            {Tab::Friends, "フレンド", "Friends"},
            {Tab::About, "情報", "About"},
        };

        float y = kHeight - kPad - 70.f;
        for (auto const& it : items) {
            bool sel = it.tab == m_tab;
            float w = kSideW - 12.f, hh = 26.f;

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
            y -= hh + 4.f;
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
        m_nameInput = nullptr;
        m_msgInput = nullptr;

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
            case Tab::Play: this->buildPlay(menu); break;
            case Tab::Friends: this->buildFriends(menu); break;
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
        this->checkRow(menu, 2, "update-check", tr("更新を確認", "Update check"),
            tr("起動したとき、GitHub に\n新しいバージョンがあるか確認します。", "Check GitHub for a new\nversion when the game starts."));
    }

    // プレイ: 当たり判定（チェックすると「練習モードでのみ」が下に開く）、練習で本来の曲
    void buildPlay(CCMenu* menu) {
        this->heading(tr("プレイ", "Gameplay"), kHeight - kPad - 20.f);
        this->checkRow(menu, 0, "show-hitboxes", tr("当たり判定を表示", "Show hitboxes"),
            tr("プレイ中に当たり判定を\n表示します。", "Show hitboxes\nwhile playing."));
        this->checkRow(menu, 1, "practice-music", tr("練習で本来の曲", "Practice: real song"),
            tr("練習モードでも、練習用の曲ではなく\nレベル本来の曲を流します。", "Play the level's own song\nin practice mode."));

        // 右の列に続ける（左の列は当たり判定の子の項目が開く場所）
        this->checkRow(menu, 3, "smart-startpos", tr("スマート開始位置", "Smart StartPos"),
            tr("開始位置のゲームモード・速さ・\n大きさ・重力などを、手前の\nポータルに合わせて直します。\n\nアイデア元: QOLMOD（TheSillyDoggo）", "Fix the gamemode, speed, size,\ngravity etc. of start positions\nto match the portals before them.\n\nIdea from QOLMod (TheSillyDoggo)"));
        this->checkRow(menu, 5, "practice-complete", tr("練習の一発クリア", "Practice 1-run"),
            tr("練習モードでも、0% から\nチェックポイントを使わずに\n一回でクリアしたら\n通常のクリアにします。\n\nアイデア元: QOLMOD（TheSillyDoggo）", "In practice mode, a clear from 0%\nin one run without checkpoints\ncounts as a normal completion.\n\nIdea from QOLMod (TheSillyDoggo)"));

        // 左の列の 3 段目から（2 段目は当たり判定の子の項目が開く場所）
        this->checkRow(menu, 4, "accurate-percent", tr("細かい％表示", "Accurate %"),
            tr("プレイ中のパーセントを\n小数点第二位まで表示します。\n（例: 45.67%）", "Show the progress percentage\nwith two decimals (e.g. 45.67%)."));
        this->checkRow(menu, 6, "no-slider-limit", tr("スライダー制限なし", "No slider limit"),
            tr("エディターのスライダーを、\nいつもの最小・最大より\n先まで動かせるようにします。", "Let editor sliders go past\ntheir usual min and max."));

        this->checkRow(menu, 7, "noclip", tr("Noclip（壁抜け）", "Noclip"),
            tr("障害物に当たっても死ななくなります。\nNoclip で助かった挑戦は、\nクリアしても記録に残りません\n（練習クリア扱い）。", "You won't die when hitting obstacles.\nRuns saved by noclip are not\nrecorded (practice completion)."));

        if (Mod::get()->getSettingValue<bool>("show-hitboxes")) {
            this->subRow(menu, cell(0), "hitboxes-practice-only", tr("練習モードでのみ表示", "Practice mode only"));
        }
    }

    // 親の項目の下に開く子の項目（プルダウン風）
    void subRow(CCMenu* menu, CCPoint parent, char const* setting, char const* label) {
        float colW = (bodyW() - 16.f) / 2;
        float x = parent.x + 22.f, y = parent.y - 30.f;

        // 親からつながる線と、開いた板
        auto line = CCLayerColor::create({255, 255, 255, 90}, 2.f, 18.f);
        line->setPosition({parent.x + 15.f, y});
        m_body->addChild(line);
        auto plate = panel(colW - 20.f, 24.f, 90, {30, 30, 40});
        plate->setPosition({x, y - 12.f});
        m_body->addChild(plate);
        auto bar = CCLayerColor::create({kAccent.r, kAccent.g, kAccent.b, 255}, 3.f, 16.f);
        bar->setPosition({x + 3.f, y - 8.f});
        m_body->addChild(bar);

        auto off = CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png");
        auto on = CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png");
        auto toggler = CCMenuItemToggler::create(off, on, this, menu_selector(KaruwakaMenu::onCheck));
        toggler->setScale(0.5f);
        toggler->toggle(Mod::get()->getSettingValue<bool>(setting));
        toggler->setUserObject(CCString::create(setting));
        toggler->setPosition({x + 20.f, y});
        menu->addChild(toggler);

        auto text = CCLabelBMFont::create(label, "bigFont.fnt");
        text->setAnchorPoint({0.f, 0.5f});
        fitWidth(text, colW - 60.f, 0.34f);
        text->setPosition({x + 34.f, y});
        m_body->addChild(text);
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
            tr("スマート開始位置・練習の一発クリアのアイデア元: QOLMOD（TheSillyDoggo）", "Smart StartPos / Practice 1-run idea: QOLMod by TheSillyDoggo"),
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
        btn->setPosition({bodyX() + bodyW() / 2 - 60.f, kPad + 30.f});
        menu->addChild(btn);

        auto updSpr = ButtonSprite::create(tr("更新を確認", "Check update"), "goldFont.fnt", "GJ_button_01.png", 0.8f);
        updSpr->setScale(0.7f);
        auto updBtn = CCMenuItemSpriteExtra::create(updSpr, this, menu_selector(KaruwakaMenu::onCheckUpdate));
        updBtn->setPosition({bodyX() + bodyW() / 2 + 50.f, kPad + 30.f});
        menu->addChild(updBtn);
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
        else if (setting == "show-hitboxes" || setting == "hitboxes-practice-only") {
            jpApplyHitboxes();
            // 「当たり判定を表示」を切り替えたら、子の項目を開く・閉じる
            if (setting == "show-hitboxes") {
                Loader::get()->queueInMainThread([self = Ref(this)] { self->buildBody(); });
            }
        }
        else if (setting == "practice-music") {
            jpApplyPracticeMusic();
        }
        else if (setting == "smart-startpos" || setting == "practice-complete"
                 || setting == "accurate-percent" || setting == "no-slider-limit" || setting == "noclip") {
            // 次にレベルに入ったとき・次のクリアから効く
        }
        else if (setting == "update-check") {
            // 次の起動から効く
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

    // ---------- フレンド: 名前で検索して申請を送る ----------
    void buildFriends(CCMenu* menu) {
        this->heading(tr("フレンド申請", "Friend request"), kHeight - kPad - 20.f);
        float left = bodyX() + 12.f;
        float top = kHeight - kPad - 48.f;

        // 名前の入力欄と検索ボタン
        m_nameInput = TextInput::create(150.f, tr("ユーザー名", "Username"));
        m_nameInput->setScale(0.8f);
        m_nameInput->setAnchorPoint({0.f, 0.5f});
        m_nameInput->setPosition({left, top});
        m_nameInput->setMaxCharCount(20);
        m_nameInput->setString(m_query);
        m_body->addChild(m_nameInput);

        auto searchSpr = ButtonSprite::create(tr("検索", "Search"), "bigFont.fnt", "GJ_button_01.png", 0.6f);
        searchSpr->setScale(0.6f);
        auto searchBtn = CCMenuItemSpriteExtra::create(searchSpr, this, menu_selector(KaruwakaMenu::onSearchUser));
        searchBtn->setPosition({left + 150.f * 0.8f + 34.f, top});
        menu->addChild(searchBtn);

        // 申請に付けるメッセージ（任意）
        m_msgInput = TextInput::create(250.f, tr("メッセージ（なくてもいい）", "Message (optional)"), "chatFont.fnt");
        m_msgInput->setScale(0.7f);
        m_msgInput->setAnchorPoint({0.f, 0.5f});
        m_msgInput->setPosition({left, top - 26.f});
        m_msgInput->setMaxCharCount(140);
        m_msgInput->setString(m_message);
        m_msgInput->setCallback([this](std::string const& v) { m_message = v; });
        m_body->addChild(m_msgInput);

        float y = top - 52.f;
        if (!m_status.empty()) {
            auto st = CCLabelBMFont::create(m_status.c_str(), "chatFont.fnt");
            st->setAnchorPoint({0.f, 0.5f});
            fitWidth(st, bodyW() - 24.f, 0.6f);
            st->setColor({200, 200, 200});
            st->setPosition({left, y});
            m_body->addChild(st);
            y -= 20.f;
        }

        if (!m_users) return;
        int myId = GJAccountManager::sharedState()->m_accountID;
        int shown = 0;
        for (auto user : CCArrayExt<GJUserScore*>(m_users)) {
            if (shown >= 5) break;
            ++shown;

            auto row = panel(bodyW() - 16.f, 20.f, 70);
            row->setPosition({bodyX() + 8.f, y - 10.f});
            m_body->addChild(row);

            auto name = CCLabelBMFont::create(user->m_userName.c_str(), "goldFont.fnt");
            name->setAnchorPoint({0.f, 0.5f});
            fitWidth(name, bodyW() - 150.f, 0.45f);
            name->setPosition({left, y});
            m_body->addChild(name);

            // プロフィールを開く
            auto profSpr = ButtonSprite::create(tr("見る", "View"), "bigFont.fnt", "GJ_button_02.png", 0.6f);
            profSpr->setScale(0.42f);
            auto profBtn = CCMenuItemSpriteExtra::create(profSpr, this, menu_selector(KaruwakaMenu::onViewProfile));
            profBtn->setTag(user->m_accountID);
            profBtn->setPosition({bodyX() + bodyW() - 92.f, y});
            menu->addChild(profBtn);

            // 申請する（自分には送れない）
            if (user->m_accountID > 0 && user->m_accountID != myId) {
                auto reqSpr = ButtonSprite::create(tr("申請", "Add"), "bigFont.fnt", "GJ_button_01.png", 0.6f);
                reqSpr->setScale(0.42f);
                auto reqBtn = CCMenuItemSpriteExtra::create(reqSpr, this, menu_selector(KaruwakaMenu::onRequestFriend));
                reqBtn->setTag(user->m_accountID);
                reqBtn->setUserObject(CCString::create(user->m_userName));
                reqBtn->setPosition({bodyX() + bodyW() - 38.f, y});
                menu->addChild(reqBtn);
            }
            y -= 24.f;
        }
    }

    void refreshFriends() {
        if (m_tab != Tab::Friends) return;
        Loader::get()->queueInMainThread([self = Ref(this)] { self->buildBody(); });
    }

    void onSearchUser(CCObject*) {
        if (!m_nameInput) return;
        auto query = std::string(m_nameInput->getString());
        query.erase(0, query.find_first_not_of(' '));
        while (!query.empty() && query.back() == ' ') query.pop_back();
        if (query.empty()) return;
        m_query = query;
        m_users = nullptr;

        auto glm = GameLevelManager::sharedState();
        auto obj = GJSearchObject::create(SearchType::Users, query);
        if (auto stored = glm->getStoredOnlineLevels(obj->getKey())) {
            this->showUsers(stored);
            return;
        }
        m_status = tr("検索中...", "Searching...");
        glm->m_levelManagerDelegate = this;
        glm->getUsers(obj);
        this->refreshFriends();
    }

    void showUsers(CCArray* users) {
        m_users = users;
        int n = users ? int(users->count()) : 0;
        if (n == 0) m_status = tr("見つかりませんでした", "No users found");
        else m_status = ja() ? fmt::format("{} 人見つかりました", n) : fmt::format("Found {} user(s)", n);
        this->refreshFriends();
    }

    // GameLevelManager からの検索結果
    void loadLevelsFinished(CCArray* levels, char const* key) override { this->onUsersLoaded(levels); }
    void loadLevelsFinished(CCArray* levels, char const* key, int) override { this->onUsersLoaded(levels); }
    void loadLevelsFailed(char const* key) override { this->onUsersFailed(); }
    void loadLevelsFailed(char const* key, int) override { this->onUsersFailed(); }
    void setupPageInfo(std::string, char const*) override {}

    void onUsersLoaded(CCArray* levels) {
        auto glm = GameLevelManager::sharedState();
        if (glm->m_levelManagerDelegate == this) glm->m_levelManagerDelegate = nullptr;
        this->showUsers(levels);
    }

    void onUsersFailed() {
        auto glm = GameLevelManager::sharedState();
        if (glm->m_levelManagerDelegate == this) glm->m_levelManagerDelegate = nullptr;
        m_users = nullptr;
        m_status = tr("見つかりませんでした", "No users found");
        this->refreshFriends();
    }

    void onViewProfile(CCObject* sender) {
        int id = static_cast<CCNode*>(sender)->getTag();
        if (id > 0) ProfilePage::create(id, id == GJAccountManager::sharedState()->m_accountID)->show();
    }

    void onRequestFriend(CCObject* sender) {
        if (GJAccountManager::sharedState()->m_accountID <= 0) {
            FLAlertLayer::create(tr("ログインが必要です", "Login required"),
                tr("フレンド申請を送るには\nGD のアカウントにログインしてください。", "Log in to your GD account\nto send friend requests."), "OK")->show();
            return;
        }
        int id = static_cast<CCNode*>(sender)->getTag();
        std::string name = static_cast<CCString*>(static_cast<CCNode*>(sender)->getUserObject())->getCString();
        auto text = ja() ? fmt::format("{} さんにフレンド申請を\n送りますか？", name)
                         : fmt::format("Send a friend request\nto {}?", name);
        createQuickPopup(tr("フレンド申請", "Friend request"), text, tr("やめる", "Cancel"), tr("送る", "Send"),
            [self = Ref(this), id](FLAlertLayer*, bool yes) {
                if (yes) self->sendRequest(id);
            });
    }

    void sendRequest(int accountID) {
        auto glm = GameLevelManager::sharedState();
        m_sendingTo = accountID;
        glm->m_uploadActionDelegate = this;
        if (!glm->uploadFriendRequest(accountID, m_message)) {
            glm->m_uploadActionDelegate = nullptr;
            m_sendingTo = 0;
            Notification::create(tr("今は送れません（少し待ってからもう一度）", "Could not send now, try again later"),
                NotificationIcon::Error)->show();
        }
    }

    // フレンド申請の送信結果
    void uploadActionFinished(int id, int response) override {
        this->clearUploadDelegate();
        Notification::create(tr("フレンド申請を送りました", "Friend request sent"), NotificationIcon::Success)->show();
    }

    void uploadActionFailed(int id, int response) override {
        this->clearUploadDelegate();
        // GD の返り値: -2 などはすでに申請済み・相手が受け付けていないなど
        Notification::create(ja() ? fmt::format("送れませんでした（{}）", response)
                                  : fmt::format("Failed to send ({})", response),
            NotificationIcon::Error)->show();
    }

    void clearUploadDelegate() {
        auto glm = GameLevelManager::sharedState();
        if (glm->m_uploadActionDelegate == this) glm->m_uploadActionDelegate = nullptr;
        m_sendingTo = 0;
    }

    void onClose(CCObject* sender) override {
        auto glm = GameLevelManager::sharedState();
        if (glm->m_levelManagerDelegate == this) glm->m_levelManagerDelegate = nullptr;
        if (glm->m_uploadActionDelegate == this) glm->m_uploadActionDelegate = nullptr;
        Popup::onClose(sender);
    }

    void onCheckUpdate(CCObject*) { jpCheckUpdate(true); }

    void onGithub(CCObject*) {
        utils::web::openLinkInBrowser("https://github.com/kaikomziu/gd-nihongo-input");
    }

public:
    ~KaruwakaMenu() override {
        // 閉じずに消えたときも、GD に自分を呼ばせないようにする
        auto glm = GameLevelManager::sharedState();
        if (glm->m_levelManagerDelegate == this) glm->m_levelManagerDelegate = nullptr;
        if (glm->m_uploadActionDelegate == this) glm->m_uploadActionDelegate = nullptr;
    }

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
