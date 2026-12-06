// 設定のプリセット
//
// 今の設定（この MOD の設定ぜんぶ）に名前をつけて保存し、ワンクリックで切り替える。
// 保存先は MOD の saved value「presets」（{ 名前: { 設定名: 値 } }）。
#include <Geode/Geode.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/TextInput.hpp>

#include "Cfg.hpp"
#include "Menu.hpp"
#include "Translate.hpp"

using namespace geode::prelude;

void jpApplyHitboxes(); // Hitbox.cpp

namespace {

bool ja() { return jp::flag("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

// プリセットに入れない設定（人ごとの ID など）
bool skipKey(std::string_view key) {
    return key == "discord-client-id";
}

matjson::Value allPresets() {
    auto v = Mod::get()->getSavedValue<matjson::Value>("presets", matjson::makeObject({}));
    return v.isObject() ? v : matjson::makeObject({});
}

// 今の設定をまとめる
matjson::Value snapshot() {
    auto mod = Mod::get();
    auto obj = matjson::makeObject({});
    for (auto const& key : mod->getSettingKeys()) {
        if (skipKey(key)) continue;
        auto s = mod->getSetting(key);
        if (!s) continue;
        matjson::Value v;
        if (s->save(v)) obj[key] = v;
    }
    return obj;
}

// 反映（設定の値が変わったときにしていることをまとめて行う）
void applySideEffects() {
    jp::invalidateSettings();
    jpApplyImeSetting();
    jpApplyHitboxes();
    jpApplyPracticeMusic();
    jpApplyEditorPatches();
    jpRefreshDiscord();
    jpRetranslateScene();
}

// 名前を入れる小さな画面
class NamePopup : public Popup {
    TextInput* m_input = nullptr;
    std::function<void(std::string)> m_done;

    bool init(std::string const& suggestion, std::function<void(std::string)> done) {
        if (!Popup::init(280.f, 130.f, "GJ_square05.png")) return false;
        m_done = std::move(done);
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(tr("プリセットの名前", "Preset name"), "goldFont.fnt");
        title->setScale(0.6f);
        title->setPosition({size.width / 2, size.height - 20.f});
        m_mainLayer->addChild(title);
        m_input = TextInput::create(size.width - 40.f, tr("例: 練習用", "e.g. Practice"), "chatFont.fnt");
        m_input->setMaxCharCount(24);
        m_input->setString(suggestion);
        m_input->setPosition({size.width / 2, size.height / 2 + 2.f});
        m_mainLayer->addChild(m_input);
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu);
        auto spr = ButtonSprite::create(tr("保存", "Save"), "goldFont.fnt", "GJ_button_01.png", 0.8f);
        spr->setScale(0.6f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(NamePopup::onOk));
        btn->setPosition({size.width / 2, 22.f});
        menu->addChild(btn);
        return true;
    }

    void onOk(CCObject*) {
        auto name = m_input->getString();
        if (name.empty()) return;
        auto done = m_done;
        this->onClose(nullptr);
        if (done) done(name);
    }

public:
    static NamePopup* create(std::string const& suggestion, std::function<void(std::string)> done) {
        auto ret = new NamePopup();
        if (ret->init(suggestion, std::move(done))) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

} // namespace

std::vector<std::string> jpPresetNames() {
    std::vector<std::string> names;
    for (auto const& [k, _] : allPresets()) names.push_back(k);
    return names;
}

void jpPresetSave(std::string const& name) {
    auto all = allPresets();
    all[name] = snapshot();
    Mod::get()->setSavedValue("presets", all);
}

bool jpPresetApply(std::string const& name) {
    auto all = allPresets();
    if (!all.contains(name)) return false;
    auto const& p = all[name];
    auto mod = Mod::get();
    for (auto const& [key, value] : p) {
        if (skipKey(key)) continue;
        if (auto s = mod->getSetting(key)) (void)s->load(value);
    }
    applySideEffects();
    return true;
}

void jpPresetDelete(std::string const& name) {
    auto all = allPresets();
    if (!all.contains(name)) return;
    auto out = matjson::makeObject({});
    for (auto const& [k, v] : all) if (k != name) out[k] = v;
    Mod::get()->setSavedValue("presets", out);
}

// 今の設定とぴったり同じプリセットの名前（なければ空）
std::string jpPresetCurrent() {
    auto now = snapshot();
    for (auto const& [name, p] : allPresets()) {
        bool same = true;
        for (auto const& [key, value] : p) {
            if (!now.contains(key) || now[key] != value) {
                same = false;
                break;
            }
        }
        if (same) return name;
    }
    return "";
}

// 名前を聞いてから保存する
void jpPresetAskAndSave(std::function<void()> after) {
    auto names = jpPresetNames();
    auto suggestion = ja() ? fmt::format("プリセット{}", names.size() + 1) : fmt::format("Preset {}", names.size() + 1);
    if (auto p = NamePopup::create(suggestion, [after = std::move(after)](std::string name) {
            jpPresetSave(name);
            Notification::create(ja() ? fmt::format("「{}」に保存しました", name) : fmt::format("Saved as \"{}\"", name),
                NotificationIcon::Success, 2.f)->show();
            if (after) after();
        })) {
        p->show();
    }
}
