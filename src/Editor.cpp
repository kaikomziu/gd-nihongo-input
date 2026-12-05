// エディターの便利機能
//   ズーム上限解除 / オブジェクト制限解除 / コピペ拡張（PC のクリップボード経由）/ エディター内メモ
#include <Geode/Geode.hpp>
#include <Geode/modify/EditorPauseLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/Keyboard.hpp>

#include <cstring>

using namespace geode::prelude;

namespace {

bool setting(char const* key) { return Mod::get()->getSettingValue<bool>(key); }
bool ja() { return Mod::get()->getSettingValue<bool>("translate"); }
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

class MemoPopup : public Popup {
    TextInput* m_input = nullptr;
    std::string m_key;

    bool init() {
        if (!Popup::init(340.f, 220.f, "GJ_square05.png")) return false;
        m_key = memoKey();
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(tr("エディターのメモ", "Editor notes"), "goldFont.fnt");
        title->setScale(0.65f);
        title->setPosition({size.width / 2, size.height - 20.f});
        m_mainLayer->addChild(title);
        auto sub = CCLabelBMFont::create(tr("このレベル用のメモ（自動で保存）", "Notes for this level (saved automatically)"), "chatFont.fnt");
        sub->setScale(0.55f);
        sub->setColor({170, 170, 185});
        sub->setPosition({size.width / 2, size.height - 38.f});
        m_mainLayer->addChild(sub);

        m_input = TextInput::createMultiline({size.width - 30.f, size.height - 70.f}, "", "chatFont.fnt");
        m_input->setPosition({size.width / 2, (size.height - 50.f) / 2 + 6.f});
        m_input->setMaxCharCount(2000);
        m_input->setString(Mod::get()->getSavedValue<std::string>(m_key, ""));
        m_input->setCallback([this](std::string const& v) { Mod::get()->setSavedValue(m_key, v); });
        m_mainLayer->addChild(m_input);
        return true;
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
        if (data.key != KEY_C && data.key != KEY_V && data.key != KEY_M) return ListenerResult::Propagate;
        if (!editorFree()) return ListenerResult::Propagate;
        if (data.key == KEY_M) {
            jpOpenEditorMemo();
            return ListenerResult::Stop;
        }
        if (!setting("editor-clipboard")) return ListenerResult::Propagate;
        if (data.key == KEY_C) copyToSystem();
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
