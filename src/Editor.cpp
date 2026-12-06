// エディターの便利機能
//   ズーム上限解除 / オブジェクト制限解除 / コピペ拡張（PC のクリップボード経由）/ エディター内メモ
#include <Geode/Geode.hpp>

#include "Cfg.hpp"
#include <Geode/modify/EditorPauseLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/binding/CCMenuItemToggler.hpp>
#include <Geode/utils/Keyboard.hpp>

#include <cstring>
#include <ctime>

using namespace geode::prelude;

namespace {

bool setting(char const* key) { return jp::flag(key); }
bool ja() { return jp::flag("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

// ---------- GD の中身の書き換え（GD 2.2091 Windows 版のアドレス） ----------
struct PatchDef {
    uintptr_t offset;        // GeometryDash.exe からの位置
    ByteVector expected;     // 元のバイト（違ったら書き換えない）
    ByteVector replacement;  // 書き換えるバイト
};

// ズーム: ズームボタン（＋・－）とマウスホイールの「最大 10 倍で切る」命令（minss）を何もしない命令にする
PatchDef const kZoomPatches[] = {
    {0x1b4b5c, {0xf3, 0x0f, 0x5d, 0x05, 0x88, 0x09, 0x68, 0x00}, ByteVector(8, 0x90)},
    {0x1b4bdc, {0xf3, 0x0f, 0x5d, 0x05, 0x08, 0x09, 0x68, 0x00}, ByteVector(8, 0x90)},
    {0x1c5186, {0xf3, 0x0f, 0x5d, 0x05, 0x5e, 0x03, 0x67, 0x00}, ByteVector(8, 0x90)},
};

// オブジェクト数: 置く・複製・貼り付け・読み込みの「80,000 個まで」の比較の値を最大にする
PatchDef const kObjectPatches[] = {
    {0x1b24eb, {0x80, 0x38, 0x01, 0x00}, {0xff, 0xff, 0xff, 0x7f}}, // EditorUI::onCreate
    {0x1c559a, {0x80, 0x38, 0x01, 0x00}, {0xff, 0xff, 0xff, 0x7f}}, // EditorUI::onDuplicate
    {0x1c5f20, {0x80, 0x38, 0x01, 0x00}, {0xff, 0xff, 0xff, 0x7f}}, // EditorUI::doPasteObjects
    {0x3f039d, {0x80, 0x38, 0x01, 0x00}, {0xff, 0xff, 0xff, 0x7f}}, // LevelEditorLayer::createObjectsFromString
};

std::vector<Patch*> g_zoom, g_objects;

// 元のバイトが合っているときだけ書き換えを用意する（GD の版が違うと壊れるので）
std::vector<Patch*> makePatches(std::span<PatchDef const> defs, char const* name) {
    std::vector<Patch*> out;
    for (auto const& d : defs) {
        auto addr = reinterpret_cast<void*>(base::get() + d.offset);
        if (std::memcmp(addr, d.expected.data(), d.expected.size()) != 0) {
            log::warn("{}: GD の中身が想定と違うので書き換えません（0x{:x}）", name, d.offset);
            for (auto p : out) (void)p->disable();
            return {};
        }
        auto res = Mod::get()->patch(addr, d.replacement);
        if (res.isErr()) {
            log::warn("{}: 書き換えに失敗しました: {}", name, res.unwrapErr());
            continue;
        }
        out.push_back(res.unwrap());
    }
    return out;
}

void setPatches(std::vector<Patch*> const& patches, bool on) {
    for (auto p : patches) {
        if (p->isEnabled() != on) (void)(on ? p->enable() : p->disable());
    }
}

// ---------- メモ ----------
std::string memoKey() {
    auto editor = LevelEditorLayer::get();
    if (!editor || !editor->m_level) return "memo:unknown";
    int id = editor->m_level->m_levelID.value();
    if (id > 0) return fmt::format("memo:{}", id);
    return "memo:local:" + std::string(editor->m_level->m_levelName);
}

// やることリストの 1 行（保存は「済|追加時刻|済んだ時刻|文」）
struct Todo {
    bool done = false;
    int64_t added = 0;
    int64_t doneAt = 0;
    std::string text;
};

std::vector<Todo> loadTodos(std::string const& key) {
    std::vector<Todo> out;
    for (auto const& line : Mod::get()->getSavedValue<std::vector<std::string>>(key + ":todo", {})) {
        auto a = line.find('|'), b = line.find('|', a + 1), c = line.find('|', b + 1);
        if (a == std::string::npos || b == std::string::npos || c == std::string::npos) continue;
        Todo t;
        t.done = line.substr(0, a) == "1";
        t.added = std::atoll(line.substr(a + 1, b - a - 1).c_str());
        t.doneAt = std::atoll(line.substr(b + 1, c - b - 1).c_str());
        t.text = line.substr(c + 1);
        out.push_back(std::move(t));
    }
    return out;
}

void saveTodos(std::string const& key, std::vector<Todo> const& todos) {
    std::vector<std::string> lines;
    for (auto const& t : todos) lines.push_back(fmt::format("{}|{}|{}|{}", t.done ? 1 : 0, t.added, t.doneAt, t.text));
    Mod::get()->setSavedValue(key + ":todo", lines);
}

std::string shortTime(int64_t t) {
    if (t <= 0) return "";
    std::time_t tt = std::time_t(t);
    std::tm tm{};
    localtime_s(&tm, &tt);
    return fmt::format("{:02}/{:02} {:02}:{:02}", tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
}

// メモ（自由に書く）と、やること（時刻つきのチェックリスト）の 2 つのタブ
class MemoPopup : public Popup {
    TextInput* m_input = nullptr;
    TextInput* m_todoInput = nullptr;
    CCNode* m_page = nullptr;
    CCMenu* m_tabMenu = nullptr;
    std::string m_key;
    int m_tab = 0; // 0: メモ / 1: やること
    std::vector<Todo> m_todos;

    bool init() {
        if (!Popup::init(380.f, 250.f, "GJ_square05.png")) return false;
        m_key = memoKey();
        m_todos = loadTodos(m_key);
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(tr("エディターのメモ", "Editor notes"), "goldFont.fnt");
        title->setScale(0.6f);
        title->setPosition({size.width / 2, size.height - 18.f});
        m_mainLayer->addChild(title);
        this->buildTabs();
        this->buildPage();
        return true;
    }

    void buildTabs() {
        if (m_tabMenu) m_tabMenu->removeFromParent();
        auto size = m_mainLayer->getContentSize();
        m_tabMenu = CCMenu::create();
        m_tabMenu->setPosition({0, 0});
        m_mainLayer->addChild(m_tabMenu, 5);
        int left = 0;
        for (auto const& t : m_todos) if (!t.done) ++left;
        std::string names[2] = {tr("メモ", "Notes"), left > 0 ? fmt::format("{} ({})", tr("やること", "To-do"), left) : std::string(tr("やること", "To-do"))};
        for (int i = 0; i < 2; ++i) {
            auto spr = ButtonSprite::create(names[i].c_str(), "bigFont.fnt", i == m_tab ? "GJ_button_02.png" : "GJ_button_04.png", 0.6f);
            spr->setScale(0.45f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(MemoPopup::onTab));
            btn->setTag(i);
            btn->setPosition({size.width / 2 + (i == 0 ? -55.f : 55.f), size.height - 40.f});
            m_tabMenu->addChild(btn);
        }
    }

    void onTab(CCObject* sender) {
        int t = static_cast<CCNode*>(sender)->getTag();
        if (t == m_tab) return;
        m_tab = t;
        Loader::get()->queueInMainThread([self = Ref(this)] {
            self->buildTabs();
            self->buildPage();
        });
    }

    void buildPage() {
        if (m_page) m_page->removeFromParent();
        m_input = nullptr;
        m_todoInput = nullptr;
        auto size = m_mainLayer->getContentSize();
        m_page = CCNode::create();
        m_mainLayer->addChild(m_page, 2);

        if (m_tab == 0) {
            m_input = TextInput::createMultiline({size.width - 30.f, size.height - 72.f}, "", "chatFont.fnt");
            m_input->setPosition({size.width / 2, (size.height - 56.f) / 2 + 4.f});
            m_input->setMaxCharCount(2000);
            m_input->setString(Mod::get()->getSavedValue<std::string>(m_key, ""));
            m_input->setCallback([this](std::string const& v) { Mod::get()->setSavedValue(m_key, v); });
            m_page->addChild(m_input);
            return;
        }

        // やること: 上に入力欄と「追加」、下に一覧
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_page->addChild(menu, 3);
        float top = size.height - 62.f;
        m_todoInput = TextInput::create(size.width - 110.f, tr("やることを書いて「追加」", "Write a task and press Add"), "chatFont.fnt");
        m_todoInput->setPosition({12.f + (size.width - 110.f) / 2, top - 4.f});
        m_todoInput->setMaxCharCount(120);
        m_page->addChild(m_todoInput);
        auto addSpr = ButtonSprite::create(tr("追加", "Add"), "bigFont.fnt", "GJ_button_01.png", 0.6f);
        addSpr->setScale(0.5f);
        auto addBtn = CCMenuItemSpriteExtra::create(addSpr, this, menu_selector(MemoPopup::onAdd));
        addBtn->setPosition({size.width - 48.f, top - 4.f});
        menu->addChild(addBtn);

        // 一覧（新しく足したものが上。済んだものは下に灰色で）
        std::vector<int> order;
        for (int i = int(m_todos.size()) - 1; i >= 0; --i) if (!m_todos[i].done) order.push_back(i);
        for (int i = int(m_todos.size()) - 1; i >= 0; --i) if (m_todos[i].done) order.push_back(i);
        float rowH = 22.f;
        float listTop = top - 24.f;
        float listBottom = 34.f;
        int maxRows = int((listTop - listBottom) / rowH);
        if (order.empty()) {
            auto l = CCLabelBMFont::create(tr("まだありません", "Nothing yet"), "chatFont.fnt");
            l->setScale(0.55f);
            l->setColor({170, 170, 185});
            l->setPosition({size.width / 2, (listTop + listBottom) / 2});
            m_page->addChild(l);
        }
        for (int r = 0; r < int(order.size()) && r < maxRows; ++r) {
            int idx = order[r];
            auto const& t = m_todos[idx];
            float y = listTop - rowH * r - rowH / 2;
            auto off = CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png");
            auto on = CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png");
            auto tog = CCMenuItemToggler::create(off, on, this, menu_selector(MemoPopup::onCheck));
            tog->setScale(0.45f);
            tog->toggle(t.done);
            tog->setTag(idx);
            tog->setPosition({24.f, y});
            menu->addChild(tog);
            auto label = CCLabelBMFont::create(t.text.c_str(), "chatFont.fnt");
            float maxW = size.width - 170.f;
            float sc = 0.55f;
            if (label->getContentSize().width * sc > maxW) sc = maxW / label->getContentSize().width;
            label->setScale(sc);
            label->setAnchorPoint({0.f, 0.5f});
            label->setPosition({40.f, y});
            label->setColor(t.done ? ccColor3B{130, 130, 140} : ccColor3B{235, 235, 240});
            m_page->addChild(label);
            if (t.done) {
                // 打ち消し線
                auto line = CCLayerColor::create({130, 130, 140, 255}, label->getScaledContentSize().width, 1.f);
                line->setPosition({40.f, y});
                m_page->addChild(line);
            }
            auto when = CCLabelBMFont::create((t.done ? fmt::format("{} {}", tr("済", "done"), shortTime(t.doneAt)) : shortTime(t.added)).c_str(), "chatFont.fnt");
            when->setScale(0.45f);
            when->setAnchorPoint({1.f, 0.5f});
            when->setColor({150, 150, 165});
            when->setPosition({size.width - 40.f, y});
            m_page->addChild(when);
            auto del = CCSprite::createWithSpriteFrameName("GJ_deleteIcon_001.png");
            del->setScale(0.4f);
            auto delBtn = CCMenuItemSpriteExtra::create(del, this, menu_selector(MemoPopup::onDelete));
            delBtn->setTag(idx);
            delBtn->setPosition({size.width - 22.f, y});
            menu->addChild(delBtn);
        }
        if (int(order.size()) > maxRows) {
            auto more = CCLabelBMFont::create(fmt::format(fmt::runtime(ja() ? "ほか {} 件（済んだものを消すと見えます）" : "{} more (clear done items to see them)"), int(order.size()) - maxRows).c_str(), "chatFont.fnt");
            more->setScale(0.45f);
            more->setColor({170, 170, 185});
            more->setPosition({size.width / 2, listBottom + 2.f});
            m_page->addChild(more);
        }
        auto clearSpr = ButtonSprite::create(tr("済んだものを消す", "Clear done"), "goldFont.fnt", "GJ_button_04.png", 0.8f);
        clearSpr->setScale(0.45f);
        auto clearBtn = CCMenuItemSpriteExtra::create(clearSpr, this, menu_selector(MemoPopup::onClearDone));
        clearBtn->setPosition({size.width / 2, 18.f});
        menu->addChild(clearBtn);
        handleTouchPriority(this);
    }

    void refresh() {
        saveTodos(m_key, m_todos);
        Loader::get()->queueInMainThread([self = Ref(this)] {
            self->buildTabs();
            self->buildPage();
        });
    }

    void onAdd(CCObject*) {
        if (!m_todoInput) return;
        auto text = m_todoInput->getString();
        if (text.empty()) return;
        for (auto& c : text) if (c == '\n' || c == '|') c = ' ';
        m_todos.push_back({false, int64_t(std::time(nullptr)), 0, text});
        this->refresh();
    }

    void onCheck(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        if (i < 0 || i >= int(m_todos.size())) return;
        // toggle される前に呼ばれるので、今の逆が新しい状態
        bool next = !static_cast<CCMenuItemToggler*>(sender)->isToggled();
        m_todos[i].done = next;
        m_todos[i].doneAt = next ? int64_t(std::time(nullptr)) : 0;
        this->refresh();
    }

    void onDelete(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        if (i < 0 || i >= int(m_todos.size())) return;
        m_todos.erase(m_todos.begin() + i);
        this->refresh();
    }

    void onClearDone(CCObject*) {
        std::erase_if(m_todos, [](Todo const& t) { return t.done; });
        this->refresh();
    }

public:
    static MemoPopup* create() {
        auto ret = new MemoPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

// ---------- コピペ拡張 ----------
void copyToSystem() {
    auto ui = EditorUI::get();
    if (!ui) return;
    ui->onCopy(nullptr);
    auto str = GameManager::get()->m_editorClipboard;
    if (str.empty()) {
        Notification::create(tr("オブジェクトを選んでから使ってください", "Select objects first"), NotificationIcon::Info)->show();
        return;
    }
    utils::clipboard::write(str);
    Notification::create(tr("オブジェクトを PC のクリップボードにコピーしました", "Copied objects to the clipboard"), NotificationIcon::Success)->show();
}

void pasteFromSystem() {
    auto ui = EditorUI::get();
    if (!ui) return;
    auto str = utils::clipboard::read();
    // GD のオブジェクトの文字列は「1,<ID>,2,<x>,...;」の形
    if (str.size() < 4 || !str.starts_with("1,") || str.find(';') == std::string::npos) {
        Notification::create(tr("クリップボードにオブジェクトがありません", "No objects in the clipboard"), NotificationIcon::Info)->show();
        return;
    }
    GameManager::get()->m_editorClipboard = str;
    ui->onPaste(nullptr);
    Notification::create(tr("クリップボードのオブジェクトを貼り付けました", "Pasted objects from the clipboard"), NotificationIcon::Success)->show();
}

// エディターでキーを押せる状態か（ポップアップが出ていない）
bool editorFree() {
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    if (!scene || !LevelEditorLayer::get() || !EditorUI::get()) return false;
    for (auto child : CCArrayExt<CCNode*>(scene->getChildren())) {
        if (typeinfo_cast<FLAlertLayer*>(child) || typeinfo_cast<EditorPauseLayer*>(child)) return false;
    }
    return true;
}

} // namespace

bool jpKeyNameIs(std::string const& name, enumKeyCodes key); // Menu.cpp

// 設定に合わせて書き換えを入れる・外す（メニューからも呼ぶ）
void jpApplyEditorPatches() {
    setPatches(g_zoom, setting("editor-zoom-unlimited"));
    setPatches(g_objects, setting("editor-object-unlimited"));
}

void jpOpenEditorMemo() {
    if (!LevelEditorLayer::get()) {
        Notification::create(tr("メモはエディターの中で使えます", "Notes are available in the editor"), NotificationIcon::Info)->show();
        return;
    }
    if (auto p = MemoPopup::create()) p->show();
}

$on_mod(Loaded) {
    g_zoom = makePatches(kZoomPatches, "ズーム上限解除");
    g_objects = makePatches(kObjectPatches, "オブジェクト制限解除");
    jpApplyEditorPatches();

    // Ctrl+Shift+C / V: PC のクリップボードでコピー・貼り付け、Ctrl+Shift+M: メモ
    KeyboardInputEvent().listen([](KeyboardInputData& data) {
        if (data.action != KeyboardInputData::Action::Press) return ListenerResult::Propagate;
        bool ctrl = data.modifiers & KeyboardModifier::Control;
        bool shift = data.modifiers & KeyboardModifier::Shift;
        if (!ctrl || !shift) return ListenerResult::Propagate;
        auto name = [](char const* key, char const* def) { return jp::text(key).empty() ? std::string(def) : jp::text(key); };
        bool isMemo = jpKeyNameIs(name("memo-key", "M"), data.key);
        bool isCopy = jpKeyNameIs(name("clip-copy-key", "C"), data.key);
        bool isPaste = jpKeyNameIs(name("clip-paste-key", "V"), data.key);
        if (!isMemo && !isCopy && !isPaste) return ListenerResult::Propagate;
        if (!editorFree()) return ListenerResult::Propagate;
        if (isMemo) {
            jpOpenEditorMemo();
            return ListenerResult::Stop;
        }
        if (!setting("editor-clipboard")) return ListenerResult::Propagate;
        if (isCopy) copyToSystem();
        else pasteFromSystem();
        return ListenerResult::Stop;
    }).leak();
}

// エディターのポーズ画面に「メモ」ボタン
class $modify(EDPauseLayer, EditorPauseLayer) {
    void customSetup() {
        EditorPauseLayer::customSetup();
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("editor-memo-menu"_spr);
        menu->setPosition({0, 0});
        auto spr = ButtonSprite::create(tr("メモ", "Notes"), "goldFont.fnt", "GJ_button_04.png", 0.8f);
        spr->setScale(0.6f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(EDPauseLayer::onKaruwakaMemo));
        btn->setPosition({win.width - 45.f, 25.f});
        menu->addChild(btn);
        this->addChild(menu, 10);
    }

    void onKaruwakaMemo(CCObject*) {
        if (auto p = MemoPopup::create()) p->show();
    }
};
