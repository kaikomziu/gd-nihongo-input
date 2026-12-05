// karuwaka menu: F2 で開くこの MOD の設定画面
//
// 左: タブ。右: 見出し＋「1 行 1 項目」のカードの一覧（多いときはスクロール）。
// カードには名前と短い説明を並べ、カードのどこを押してもチェックが切り替わる。
#include <Geode/Geode.hpp>
#include <Geode/binding/CCMenuItemToggler.hpp>
#include <Geode/binding/FLAlertLayer.hpp>
#include <Geode/ui/NineSlice.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/Scrollbar.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>

#include <Windows.h>

#include <array>
#include <functional>
#include <vector>

#include "Menu.hpp"
#include "Translate.hpp"

using namespace geode::prelude;

namespace {

constexpr char const* kMenuId = "karuwaka-menu"_spr;
constexpr float kWidth = 440.f;
constexpr float kHeight = 260.f;
constexpr float kSideW = 118.f;  // 左のタブ列の幅
constexpr float kPad = 10.f;
constexpr float kHeaderH = 44.f; // 右側の見出しの高さ

ccColor3B const kAccent{255, 120, 170}; // 選択中のタブ・強調の色
ccColor3B const kSubText{170, 170, 185}; // 説明文の色

// メニューの表示言語は「日本語化」の設定に合わせる
bool ja() { return jp::translateEnabled(); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

// フォントの候補（矢印で順に切り替える）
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

CCLabelBMFont* makeLabel(char const* text, char const* font, float scale, float maxW, ccColor3B color = {255, 255, 255}) {
    auto l = CCLabelBMFont::create(text, font);
    l->setAnchorPoint({0.f, 0.5f});
    fitWidth(l, maxW, scale);
    l->setColor(color);
    return l;
}

class KaruwakaMenu : public Popup, public LevelManagerDelegate, public UploadActionDelegate {
protected:
    Tab m_tab = Tab::General;
    CCNode* m_side = nullptr;
    CCNode* m_body = nullptr;
    ScrollLayer* m_scroll = nullptr;

    // 一覧を作るときの材料（高さと、置く処理）
    struct Item {
        float h;
        std::function<void(CCNode* parent, CCMenu* menu, float top, float w)> place;
    };
    std::vector<Item> m_items;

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

        // 上: アイコンと MOD の名前
        float cx = kPad + kSideW / 2;
        auto icon = CCSprite::create("kmenu.png"_spr);
        if (icon) {
            icon->setScale(22.f / std::max(1.f, icon->getContentSize().height));
            icon->setPosition({kPad + 20.f, kHeight - kPad - 22.f});
            m_side->addChild(icon);
        }
        auto name = makeLabel("karuwaka", "goldFont.fnt", 0.5f, kSideW - 44.f);
        name->setPosition({kPad + 36.f, kHeight - kPad - 17.f});
        m_side->addChild(name);
        auto sub = makeLabel("menu", "bigFont.fnt", 0.3f, kSideW - 44.f, kSubText);
        sub->setPosition({kPad + 37.f, kHeight - kPad - 31.f});
        m_side->addChild(sub);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_side->addChild(menu);

        struct TabItem { Tab tab; char const* jaText; char const* enText; };
        TabItem const items[] = {
            {Tab::General, "一般", "General"},
            {Tab::Display, "表示", "Display"},
            {Tab::Play, "プレイ", "Gameplay"},
            {Tab::Friends, "フレンド", "Friends"},
            {Tab::About, "情報", "About"},
        };

        float w = kSideW - 12.f, hh = 26.f;
        float y = kHeight - kPad - 62.f;
        for (auto const& it : items) {
            bool sel = it.tab == m_tab;
            auto node = CCNode::create();
            node->setContentSize({w, hh});
            node->addChild(panel(w, hh, sel ? 210 : 70, sel ? ccColor3B{45, 42, 60} : ccColor3B{0, 0, 0}));
            if (sel) {
                auto bar = CCLayerColor::create({kAccent.r, kAccent.g, kAccent.b, 255}, 3.f, hh - 10.f);
                bar->setPosition({5.f, 5.f});
                node->addChild(bar);
            }
            auto label = makeLabel(ja() ? it.jaText : it.enText, "bigFont.fnt", 0.4f, w - 26.f,
                sel ? ccColor3B{255, 255, 255} : ccColor3B{175, 175, 190});
            label->setPosition({15.f, hh / 2});
            node->addChild(label);

            auto btn = CCMenuItemSpriteExtra::create(node, this, menu_selector(KaruwakaMenu::onTab));
            btn->setTag(static_cast<int>(it.tab));
            btn->m_scaleMultiplier = 1.03f;
            btn->setPosition({kPad + 6.f + w / 2, y});
            menu->addChild(btn);
            y -= hh + 5.f;
        }

        // 下: バージョンと F2 の案内
        auto ver = makeLabel(Mod::get()->getVersion().toVString().c_str(), "chatFont.fnt", 0.45f, kSideW - 16.f, kSubText);
        ver->setAnchorPoint({0.5f, 0.5f});
        ver->setPosition({cx, kPad + 22.f});
        m_side->addChild(ver);
        auto hint = makeLabel(tr("F2 で開く／閉じる", "F2 to open/close"), "chatFont.fnt", 0.45f, kSideW - 16.f, {130, 130, 145});
        hint->setAnchorPoint({0.5f, 0.5f});
        hint->setPosition({cx, kPad + 10.f});
        m_side->addChild(hint);
    }

    // ---------- 右: 見出しと一覧 ----------
    float bodyX() const { return kPad * 2 + kSideW; }
    float bodyW() const { return kWidth - bodyX() - kPad; }

    void buildBody() {
        // 作り直すとき、スクロール位置を覚えておく（同じタブのときだけ戻す）
        static Tab s_lastTab = Tab::General;
        float keepScroll = (m_scroll && s_lastTab == m_tab) ? m_scroll->getScrollFromTop() : 0.f;
        s_lastTab = m_tab;

        if (m_body) m_body->removeFromParent();
        m_body = CCNode::create();
        m_mainLayer->addChild(m_body);
        m_scroll = nullptr;
        m_nameInput = nullptr;
        m_msgInput = nullptr;
        m_items.clear();

        auto bg = panel(bodyW(), kHeight - kPad * 2, 110);
        bg->setPosition({bodyX(), kPad});
        m_body->addChild(bg);

        struct Head { char const* jaT; char const* enT; char const* jaS; char const* enS; };
        Head head{};
        switch (m_tab) {
            case Tab::General: head = {"一般", "General", "言葉とアップデート", "Language and updates"}; break;
            case Tab::Display: head = {"表示", "Display", "日本語の文字の見た目", "How Japanese text looks"}; break;
            case Tab::Play: head = {"プレイ", "Gameplay", "プレイ・練習・エディターの便利機能", "Gameplay, practice and editor tools"}; break;
            case Tab::Friends: head = {"フレンド", "Friends", "名前で探してフレンド申請を送る", "Find players and send friend requests"}; break;
            case Tab::About: head = {"情報", "About", "この MOD について", "About this mod"}; break;
        }
        auto title = makeLabel(ja() ? head.jaT : head.enT, "goldFont.fnt", 0.62f, bodyW() - 24.f);
        title->setPosition({bodyX() + 12.f, kHeight - kPad - 16.f});
        m_body->addChild(title);
        auto subtitle = makeLabel(ja() ? head.jaS : head.enS, "chatFont.fnt", 0.55f, bodyW() - 24.f, kSubText);
        subtitle->setPosition({bodyX() + 12.f, kHeight - kPad - 33.f});
        m_body->addChild(subtitle);
        auto line = CCLayerColor::create({255, 255, 255, 30}, bodyW() - 20.f, 1.f);
        line->setPosition({bodyX() + 10.f, kHeight - kPad - kHeaderH + 2.f});
        m_body->addChild(line);

        // 一覧の中身を集める
        float topReserve = 0.f; // 一覧の上に固定で置く部分（フレンドの入力欄）
        switch (m_tab) {
            case Tab::General: this->listGeneral(); break;
            case Tab::Display: this->listDisplay(); break;
            case Tab::Play: this->listPlay(); break;
            case Tab::Friends: topReserve = this->buildFriendInputs(); this->listFriends(); break;
            case Tab::About: this->listAbout(); break;
        }

        // スクロールする一覧
        float viewX = bodyX() + 8.f;
        float viewY = kPad + 6.f;
        float viewW = bodyW() - 16.f;
        float viewH = kHeight - kPad - kHeaderH - topReserve - viewY;
        float listW = viewW - 10.f; // 右はスクロールバーの場所

        float total = 0.f;
        for (auto const& it : m_items) total += it.h;
        float contentH = std::max(total, viewH);

        m_scroll = ScrollLayer::create({viewW, viewH});
        // Geode v6 の ScrollLayer は位置の基準が中央なので、左下を基準にする
        m_scroll->ignoreAnchorPointForPosition(false);
        m_scroll->setAnchorPoint({0.f, 0.f});
        m_scroll->setPosition({viewX, viewY});
        m_scroll->m_contentLayer->setContentSize({viewW, contentH});
        m_body->addChild(m_scroll);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        menu->setContentSize({viewW, contentH});
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({0, 0});
        m_scroll->m_contentLayer->addChild(menu, 2);

        float top = contentH;
        for (auto const& it : m_items) {
            it.place(m_scroll->m_contentLayer, menu, top, listW);
            top -= it.h;
        }

        m_scroll->scrollToTop();
        if (keepScroll > 0.f) m_scroll->scrollToFromTop(keepScroll);

        if (total > viewH) {
            auto bar = Scrollbar::create(m_scroll);
            bar->setPosition({viewX + viewW - 4.f, viewY + viewH / 2});
            m_body->addChild(bar);
        }

        handleTouchPriority(this);
    }

    // ---------- 一覧の部品 ----------
    // 見出し
    void section(char const* text) {
        std::string t = text;
        m_items.push_back({22.f, [t](CCNode* parent, CCMenu*, float top, float w) {
            auto l = makeLabel(t.c_str(), "bigFont.fnt", 0.32f, w - 10.f, kAccent);
            l->setPosition({4.f, top - 12.f});
            parent->addChild(l);
        }});
    }

    // チェックの項目（カード全体を押しても切り替わる）。indent が 0 でなければ、上の項目の子として開く
    void toggle(char const* setting, char const* title, char const* desc, float indent = 0.f) {
        std::string s = setting, t = title, d = desc ? desc : "";
        bool child = indent > 0.f;
        float h = child ? 30.f : (d.empty() ? 30.f : 38.f);
        m_items.push_back({h + 4.f, [this, s, t, d, indent, child, h](CCNode* parent, CCMenu* menu, float top, float w) {
            float x = indent, cw = w - indent, y = top - 2.f - h;
            if (child) {
                // 親とつなぐ線
                auto line = CCLayerColor::create({255, 255, 255, 70}, 2.f, h / 2 + 6.f);
                line->setPosition({indent - 10.f, y + h / 2});
                parent->addChild(line);
                auto tick = CCLayerColor::create({255, 255, 255, 70}, 8.f, 2.f);
                tick->setPosition({indent - 10.f, y + h / 2});
                parent->addChild(tick);
            }
            auto plate = panel(cw, h, child ? 60 : 85, child ? ccColor3B{25, 25, 40} : ccColor3B{0, 0, 0});
            plate->setPosition({x, y});
            parent->addChild(plate, 0);

            // カード全体のボタン（押すとチェックを切り替える）
            auto hit = CCNode::create();
            hit->setContentSize({cw, h});
            auto cardBtn = CCMenuItemSpriteExtra::create(hit, this, menu_selector(KaruwakaMenu::onCardTap));
            cardBtn->m_scaleMultiplier = 1.f;
            cardBtn->setPosition({x + cw / 2, y + h / 2});

            auto off = CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png");
            auto on = CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png");
            auto toggler = CCMenuItemToggler::create(off, on, this, menu_selector(KaruwakaMenu::onCheck));
            toggler->setScale(child ? 0.42f : 0.5f);
            toggler->toggle(Mod::get()->getSettingValue<bool>(s));
            toggler->setUserObject(CCString::create(s));
            toggler->setPosition({x + 16.f, y + h / 2});
            menu->addChild(toggler); // チェックを先に置く（重なったときはチェックが優先）
            cardBtn->setUserObject(toggler);
            menu->addChild(cardBtn);

            float tx = x + 32.f, tw = cw - 40.f;
            if (d.empty()) {
                auto tl = makeLabel(t.c_str(), "bigFont.fnt", child ? 0.3f : 0.36f, tw);
                tl->setPosition({tx, y + h / 2});
                parent->addChild(tl, 1);
            }
            else {
                auto tl = makeLabel(t.c_str(), "bigFont.fnt", 0.36f, tw);
                tl->setPosition({tx, y + h / 2 + 7.f});
                parent->addChild(tl, 1);
                auto dl = makeLabel(d.c_str(), "chatFont.fnt", 0.5f, tw, kSubText);
                dl->setPosition({tx, y + h / 2 - 8.f});
                parent->addChild(dl, 1);
            }
        }});
    }

    // 「名前  ◀ 値 ▶」の項目
    void stepper(char const* title, char const* desc, std::string value, int tag) {
        std::string t = title, d = desc ? desc : "";
        float h = 38.f;
        m_items.push_back({h + 4.f, [this, t, d, value, tag, h](CCNode* parent, CCMenu* menu, float top, float w) {
            float y = top - 2.f - h;
            auto plate = panel(w, h, 85);
            plate->setPosition({0.f, y});
            parent->addChild(plate, 0);

            float ctrlW = 110.f;
            float tw = w - ctrlW - 20.f;
            auto tl = makeLabel(t.c_str(), "bigFont.fnt", 0.36f, tw);
            tl->setPosition({10.f, y + h / 2 + (d.empty() ? 0.f : 7.f)});
            parent->addChild(tl, 1);
            if (!d.empty()) {
                auto dl = makeLabel(d.c_str(), "chatFont.fnt", 0.5f, tw, kSubText);
                dl->setPosition({10.f, y + h / 2 - 8.f});
                parent->addChild(dl, 1);
            }

            // 右側: ◀ 値 ▶
            float cx = w - ctrlW / 2 - 6.f;
            auto box = panel(ctrlW - 28.f, 22.f, 120, {20, 20, 30});
            box->setPosition({cx - (ctrlW - 28.f) / 2, y + h / 2 - 11.f});
            parent->addChild(box, 0);
            auto vl = makeLabel(value.c_str(), "bigFont.fnt", 0.32f, ctrlW - 36.f);
            vl->setAnchorPoint({0.5f, 0.5f});
            vl->setPosition({cx, y + h / 2});
            parent->addChild(vl, 1);
            for (int dir : {-1, 1}) {
                auto spr = CCSprite::createWithSpriteFrameName("GJ_arrow_03_001.png");
                spr->setScale(0.3f);
                if (dir > 0) spr->setFlipX(true);
                auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(KaruwakaMenu::onStep));
                btn->setTag(tag * 2 + (dir > 0 ? 1 : 0));
                btn->setPosition({cx + dir * (ctrlW / 2 - 6.f), y + h / 2});
                menu->addChild(btn);
            }
        }});
    }

    // 文章（複数行は \n で区切る）
    void text(std::string body, float scale = 0.55f, ccColor3B color = {230, 230, 235}) {
        std::vector<std::string> lines;
        size_t i = 0;
        while (true) {
            auto j = body.find('\n', i);
            lines.push_back(body.substr(i, j == std::string::npos ? std::string::npos : j - i));
            if (j == std::string::npos) break;
            i = j + 1;
        }
        float lh = 16.f * scale / 0.55f;
        m_items.push_back({lines.size() * lh + 4.f, [lines, scale, color, lh](CCNode* parent, CCMenu*, float top, float w) {
            float y = top - 2.f - lh / 2;
            for (auto const& l : lines) {
                auto label = makeLabel(l.c_str(), "chatFont.fnt", scale, w - 10.f, color);
                label->setPosition({6.f, y});
                parent->addChild(label);
                y -= lh;
            }
        }});
    }

    void gap(float h) {
        m_items.push_back({h, [](CCNode*, CCMenu*, float, float) {}});
    }

    // ---------- 各タブの中身 ----------
    void listGeneral() {
        this->section(tr("言葉", "Language"));
        this->toggle("translate", tr("日本語化", "Japanese UI"),
            tr("GD と Geode のメニューやボタンを日本語にする", "Translate GD and Geode menus into Japanese"));
        this->toggle("ime", tr("日本語入力", "Japanese input"),
            tr("入力欄で IME（日本語入力）を使えるようにする", "Use the IME (Japanese input) in text fields"));
        this->section(tr("アップデート", "Updates"));
        this->toggle("update-check", tr("起動時に更新を確認", "Check for updates on start"),
            tr("GitHub に新しいバージョンがあれば知らせる", "Tell me when a new version is on GitHub"));
    }

    void listDisplay() {
        auto mod = Mod::get();
        this->section(tr("日本語の文字", "Japanese text"));
        this->toggle("outline", tr("黒いフチ", "Outline"),
            tr("日本語の文字に黒いフチを付ける", "Draw a black outline around Japanese text"));
        this->stepper(tr("文字の大きさ", "Text size"), tr("いつもの文字に対する大きさ", "Size compared to normal text"),
            fmt::format("{:.2f}", mod->getSettingValue<double>("font-scale")), 0);
        this->stepper(tr("フォント", "Font"), tr("日本語を描く Windows のフォント", "Windows font used for Japanese"),
            mod->getSettingValue<std::string>("font"), 1);
    }

    void listPlay() {
        this->section(tr("表示", "Display"));
        this->toggle("show-hitboxes", tr("当たり判定を表示", "Show hitboxes"),
            tr("プレイ中に当たり判定を表示する", "Show hitboxes while playing"));
        if (Mod::get()->getSettingValue<bool>("show-hitboxes")) {
            this->toggle("hitboxes-practice-only", tr("練習モードでのみ表示", "Practice mode only"), nullptr, 26.f);
        }
        this->toggle("accurate-percent", tr("細かい％表示", "Accurate percentage"),
            tr("パーセントを小数点第二位まで表示（例: 45.67%）", "Show two decimals (e.g. 45.67%)"));

        this->toggle("show-fps", tr("FPS 表示", "Show FPS"),
            tr("プレイ中、左上に FPS を表示する", "Show the frame rate in the top left"));
        this->toggle("show-keys", tr("押しているキーを表示", "Show inputs"),
            tr("左下に ←・クリック・→ のどれを押しているか表示", "Show left / jump / right at the bottom left"));
        this->toggle("best-marker", tr("ベストの位置の線", "Best marker"),
            tr("進行バーの上に自己ベストの位置を線で出す", "Show your best % as a line on the progress bar"));
        this->toggle("death-markers", tr("死んだ位置の表示", "Death markers"),
            tr("このレベルで死んだ場所に × の印を置く", "Mark where you died with an ×"));

        this->section(tr("死んだとき", "On death"));
        this->toggle("instant-respawn", tr("すぐリスポーン", "Instant respawn"),
            tr("死んだらすぐにやり直す", "Respawn right after you die"));
        this->toggle("no-death-effect", tr("死亡エフェクトなし", "No death effect"),
            tr("死んだときの爆発のエフェクトを出さない", "Don't show the death explosion"));

        this->section(tr("練習", "Practice"));
        this->toggle("practice-music", tr("練習で本来の曲", "Real song in practice"),
            tr("練習モードでもレベル本来の曲を流す", "Play the level's own song in practice mode"));
        this->toggle("checkpoint-input-fix", tr("チェックポイントの押しっぱなしリセット", "Checkpoint input fix"),
            tr("再開時に押しっぱなし状態で始まって詰むのを防ぐ", "Don't respawn in a stuck held-button state"));
        this->toggle("practice-complete", tr("練習の一発クリア", "Practice one-run clear"),
            tr("0% からチェックポイントなしで一発クリアしたら通常クリア", "A clear from 0% without checkpoints counts"));

        this->section(tr("開始位置", "Start position"));
        this->toggle("startpos-switcher", tr("開始位置の切り替え", "StartPos switcher"),
            tr("プレイ中に Q / E で開始位置を前・次に切り替える", "Press Q / E to switch start positions"));
        this->toggle("smart-startpos", tr("スマート開始位置", "Smart StartPos"),
            tr("ゲームモード・速さ・重力などを手前のポータルに合わせる", "Match gamemode, speed, gravity to the portals"));

        this->section(tr("エディター", "Editor"));
        this->toggle("no-slider-limit", tr("スライダー制限なし", "No slider limit"),
            tr("スライダーをいつもの最小・最大より先まで動かせる", "Let sliders go past their min and max"));

        this->section(tr("チート", "Cheats"));
        this->toggle("noclip", tr("Noclip（壁抜け）", "Noclip"),
            tr("当たっても死なない。助かった挑戦は記録に残らない", "You won't die. Saved runs are not recorded"));

        this->gap(4.f);
        this->text(tr("スマート開始位置・練習の一発クリアのアイデア元: QOLMOD（TheSillyDoggo）",
                      "Smart StartPos / Practice one-run idea: QOLMod by TheSillyDoggo"), 0.45f, {140, 140, 155});
    }

    void listAbout() {
        auto mod = Mod::get();
        // 名前とバージョンのカード
        m_items.push_back({52.f, [mod](CCNode* parent, CCMenu*, float top, float w) {
            float y = top - 50.f;
            auto plate = panel(w, 48.f, 85);
            plate->setPosition({0.f, y});
            parent->addChild(plate);
            if (auto icon = CCSprite::create("kmenu.png"_spr)) {
                icon->setScale(34.f / std::max(1.f, icon->getContentSize().height));
                icon->setPosition({26.f, y + 24.f});
                parent->addChild(icon);
            }
            auto name = makeLabel("karuwaka super mod++", "goldFont.fnt", 0.55f, w - 60.f);
            name->setPosition({50.f, y + 31.f});
            parent->addChild(name);
            auto info = makeLabel(fmt::format("{} {}   {} かるわか", tr("バージョン", "Version"),
                mod->getVersion().toVString(), tr("作者", "Author")).c_str(), "chatFont.fnt", 0.55f, w - 60.f, kSubText);
            info->setPosition({50.f, y + 13.f});
            parent->addChild(info);
        }});
        this->gap(4.f);
        this->text(tr("GD で日本語を入力・表示できるようにする MOD。\nMOD がない人には、日本語がローマ字で見えます。\nGD と Geode の画面の日本語化、プレイの便利機能も入っています。",
                      "Type and show Japanese in GD.\nPlayers without this mod see romaji.\nAlso translates GD and Geode, and adds gameplay tools."));
        this->gap(4.f);
        this->text(tr("クレジット: スマート開始位置・練習の一発クリアは\nQOLMOD（TheSillyDoggo）の機能がアイデア元です。",
                      "Credits: Smart StartPos and Practice one-run clear\nare based on ideas from QOLMod by TheSillyDoggo."), 0.48f, {150, 150, 165});
        this->gap(6.f);

        // ボタンの行
        m_items.push_back({36.f, [this](CCNode* parent, CCMenu* menu, float top, float w) {
            float y = top - 18.f;
            auto gh = ButtonSprite::create("GitHub", "goldFont.fnt", "GJ_button_04.png", 0.8f);
            gh->setScale(0.62f);
            auto ghBtn = CCMenuItemSpriteExtra::create(gh, this, menu_selector(KaruwakaMenu::onGithub));
            ghBtn->setPosition({w / 2 - 60.f, y});
            menu->addChild(ghBtn);
            auto upd = ButtonSprite::create(tr("更新を確認", "Check update"), "goldFont.fnt", "GJ_button_01.png", 0.8f);
            upd->setScale(0.62f);
            auto updBtn = CCMenuItemSpriteExtra::create(upd, this, menu_selector(KaruwakaMenu::onCheckUpdate));
            updBtn->setPosition({w / 2 + 55.f, y});
            menu->addChild(updBtn);
        }});
    }

    // ---------- フレンド ----------
    // 一覧の上に固定で置く入力欄（スクロールの中に入力欄を入れると操作しにくいため）。使った高さを返す
    float buildFriendInputs() {
        float x = bodyX() + 8.f, w = bodyW() - 16.f;
        float top = kHeight - kPad - kHeaderH - 2.f;
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_body->addChild(menu, 3);

        // 1 行目: ユーザー名 [入力] [検索]
        float rowH = 28.f;
        float y1 = top - rowH;
        auto p1 = panel(w, rowH, 85);
        p1->setPosition({x, y1});
        m_body->addChild(p1);
        auto c1 = makeLabel(tr("ユーザー名", "Username"), "bigFont.fnt", 0.3f, 70.f);
        c1->setPosition({x + 8.f, y1 + rowH / 2});
        m_body->addChild(c1);
        m_nameInput = TextInput::create(150.f, "");
        m_nameInput->setScale(0.65f);
        m_nameInput->setPosition({x + 82.f + 150.f * 0.65f / 2, y1 + rowH / 2});
        m_nameInput->setMaxCharCount(20);
        m_nameInput->setString(m_query);
        m_nameInput->setCallback([this](std::string const& v) { m_query = v; });
        m_body->addChild(m_nameInput, 2);
        auto searchSpr = ButtonSprite::create(tr("検索", "Search"), "bigFont.fnt", "GJ_button_01.png", 0.6f);
        searchSpr->setScale(0.5f);
        auto searchBtn = CCMenuItemSpriteExtra::create(searchSpr, this, menu_selector(KaruwakaMenu::onSearchUser));
        searchBtn->setPosition({x + w - 30.f, y1 + rowH / 2});
        menu->addChild(searchBtn);

        // 2 行目: メッセージ [入力]
        float y2 = y1 - 4.f - rowH;
        auto p2 = panel(w, rowH, 85);
        p2->setPosition({x, y2});
        m_body->addChild(p2);
        auto c2 = makeLabel(tr("メッセージ", "Message"), "bigFont.fnt", 0.3f, 70.f);
        c2->setPosition({x + 8.f, y2 + rowH / 2});
        m_body->addChild(c2);
        float msgW = (w - 92.f) / 0.65f;
        m_msgInput = TextInput::create(msgW, "", "chatFont.fnt");
        m_msgInput->setScale(0.65f);
        m_msgInput->setPosition({x + 82.f + msgW * 0.65f / 2, y2 + rowH / 2});
        m_msgInput->setMaxCharCount(140);
        m_msgInput->setString(m_message);
        m_msgInput->setCallback([this](std::string const& v) { m_message = v; });
        m_body->addChild(m_msgInput, 2);

        return (top - y2) + 6.f;
    }

    void listFriends() {
        this->text(m_status.empty() ? std::string(tr("名前を入れて「検索」。メッセージはなくても送れます", "Enter a name and press Search. The message is optional"))
                                    : m_status, 0.5f, kSubText);
        if (!m_users) return;
        int myId = GJAccountManager::sharedState()->m_accountID;
        int shown = 0;
        for (auto user : CCArrayExt<GJUserScore*>(m_users)) {
            if (shown++ >= 10) break;
            std::string name = user->m_userName;
            int id = user->m_accountID;
            bool canAdd = id > 0 && id != myId;
            m_items.push_back({30.f, [this, name, id, canAdd](CCNode* parent, CCMenu* menu, float top, float w) {
                float h = 26.f, y = top - 2.f - h;
                auto plate = panel(w, h, 85);
                plate->setPosition({0.f, y});
                parent->addChild(plate);
                auto nl = makeLabel(name.c_str(), "goldFont.fnt", 0.45f, w - 130.f);
                nl->setPosition({10.f, y + h / 2});
                parent->addChild(nl);

                auto viewSpr = ButtonSprite::create(tr("見る", "View"), "bigFont.fnt", "GJ_button_02.png", 0.6f);
                viewSpr->setScale(0.4f);
                auto viewBtn = CCMenuItemSpriteExtra::create(viewSpr, this, menu_selector(KaruwakaMenu::onViewProfile));
                viewBtn->setTag(id);
                viewBtn->setPosition({w - 90.f, y + h / 2});
                menu->addChild(viewBtn);
                if (canAdd) {
                    auto reqSpr = ButtonSprite::create(tr("申請", "Add"), "bigFont.fnt", "GJ_button_01.png", 0.6f);
                    reqSpr->setScale(0.4f);
                    auto reqBtn = CCMenuItemSpriteExtra::create(reqSpr, this, menu_selector(KaruwakaMenu::onRequestFriend));
                    reqBtn->setTag(id);
                    reqBtn->setUserObject(CCString::create(name));
                    reqBtn->setPosition({w - 36.f, y + h / 2});
                    menu->addChild(reqBtn);
                }
            }});
        }
    }

    void refreshFriends() {
        if (m_tab != Tab::Friends) return;
        Loader::get()->queueInMainThread([self = Ref(this)] { self->buildBody(); });
    }

    void onSearchUser(CCObject*) {
        auto query = m_nameInput ? std::string(m_nameInput->getString()) : m_query;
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
        Notification::create(ja() ? fmt::format("送れませんでした（{}）", response)
                                  : fmt::format("Failed to send ({})", response),
            NotificationIcon::Error)->show();
    }

    void clearUploadDelegate() {
        auto glm = GameLevelManager::sharedState();
        if (glm->m_uploadActionDelegate == this) glm->m_uploadActionDelegate = nullptr;
        m_sendingTo = 0;
    }

    // ---------- 操作 ----------
    void onTab(CCObject* sender) {
        auto tab = static_cast<Tab>(static_cast<CCNode*>(sender)->getTag());
        if (tab == m_tab) return;
        m_tab = tab;
        Loader::get()->queueInMainThread([self = Ref(this)] { self->rebuild(); });
    }

    // カードを押したら、そのカードのチェックを押したことにする
    void onCardTap(CCObject* sender) {
        if (auto toggler = typeinfo_cast<CCMenuItemToggler*>(static_cast<CCNode*>(sender)->getUserObject())) {
            toggler->activate();
        }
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
        else if (setting == "translate" || setting == "outline") {
            // 今の画面のラベルを作り直す。日本語化はメニューの言語も変わる
            jpRetranslateScene();
            if (setting == "translate") {
                Loader::get()->queueInMainThread([self = Ref(this)] { self->rebuild(); });
            }
        }
        // ほかの設定は、次にレベルに入ったとき・次の起動から効く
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
