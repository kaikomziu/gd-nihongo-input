// karuwaka menu: F2 で開くこの MOD の設定画面
#include <Geode/Geode.hpp>
#include <Geode/binding/CCMenuItemToggler.hpp>

#include <Windows.h>

#include "Menu.hpp"

using namespace geode::prelude;

namespace {

constexpr char const* kMenuId = "karuwaka-menu"_spr;

// 表示言語。GD 本体に言語設定がないので、Windows の表示言語に合わせる
bool isJapaneseUi() {
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE;
}

struct Strings {
    char const* imeLabel;
    char const* imeHint;
};

Strings const& strings() {
    static Strings const ja{
        "日本語入力",
        "入力欄で IME（日本語）を使えるようにする",
    };
    static Strings const en{
        "Japanese input",
        "Use the IME (Japanese) in text fields",
    };
    return isJapaneseUi() ? ja : en;
}

class KaruwakaMenu : public Popup {
protected:
    bool init() {
        if (!Popup::init(300.f, 160.f)) return false;
        auto const& s = strings();
        auto size = m_mainLayer->getContentSize();

        // タイトル（日本語でも同じ名前）
        auto title = CCLabelBMFont::create("karuwaka menu", "goldFont.fnt");
        title->setScale(0.8f);
        title->setPosition({size.width / 2, size.height - 24.f});
        m_mainLayer->addChild(title);

        // 日本語入力 ON/OFF
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu);

        auto toggler = CCMenuItemToggler::createWithStandardSprites(
            this, menu_selector(KaruwakaMenu::onToggleIme), 0.8f
        );
        toggler->toggle(Mod::get()->getSettingValue<bool>("ime"));
        toggler->setPosition({40.f, size.height / 2 - 4.f});
        menu->addChild(toggler);

        auto label = CCLabelBMFont::create(s.imeLabel, "bigFont.fnt");
        label->setAnchorPoint({0.f, 0.5f});
        label->setScale(0.55f);
        label->setPosition({64.f, size.height / 2 + 4.f});
        m_mainLayer->addChild(label);

        auto hint = CCLabelBMFont::create(s.imeHint, "chatFont.fnt");
        hint->setAnchorPoint({0.f, 0.5f});
        hint->setScale(0.6f);
        hint->setColor({200, 200, 200});
        hint->setPosition({64.f, size.height / 2 - 14.f});
        m_mainLayer->addChild(hint);

        this->setID(kMenuId);
        return true;
    }

    void onToggleIme(CCObject* sender) {
        // toggle される前に呼ばれるので、今の状態の逆が新しい値
        auto toggler = static_cast<CCMenuItemToggler*>(sender);
        bool next = !toggler->isToggled();
        Mod::get()->setSettingValue<bool>("ime", next);
        jpApplyImeSetting();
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
};

} // namespace

void jpOpenMenu() {
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    if (!scene || scene->getChildByID(kMenuId)) return; // 二重に開かない
    if (auto popup = KaruwakaMenu::create()) popup->show();
}
