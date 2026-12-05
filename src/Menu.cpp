// karuwaka menu: F2 で開くこの MOD の設定画面
#include <Geode/Geode.hpp>
#include <Geode/binding/CCMenuItemToggler.hpp>

#include <Windows.h>

#include "Menu.hpp"
#include "Translate.hpp"

using namespace geode::prelude;

namespace {

constexpr char const* kMenuId = "karuwaka-menu"_spr;

// メニューの表示言語は「日本語化」の設定に合わせる
bool isJapaneseUi() {
    return jp::translateEnabled();
}

struct Row {
    char const* setting;
    char const* labelJa;
    char const* hintJa;
    char const* labelEn;
    char const* hintEn;
};

Row const kRows[] = {
    {"translate", "日本語化", "ゲームのメニューやボタンを日本語にする",
     "Japanese UI", "Translate menus and buttons into Japanese"},
    {"ime", "日本語入力", "入力欄で IME（日本語）を使えるようにする",
     "Japanese input", "Use the IME (Japanese) in text fields"},
};

class KaruwakaMenu : public Popup {
protected:
    CCNode* m_content = nullptr;

    bool init() {
        if (!Popup::init(320.f, 190.f)) return false;
        this->setID(kMenuId);
        this->build();
        return true;
    }

    // 中身を作る（言語が変わったら作り直す）
    void build() {
        if (m_content) m_content->removeFromParent();
        m_content = CCNode::create();
        m_mainLayer->addChild(m_content);

        bool ja = isJapaneseUi();
        auto size = m_mainLayer->getContentSize();

        auto title = CCLabelBMFont::create("karuwaka menu", "goldFont.fnt");
        title->setScale(0.8f);
        title->setPosition({size.width / 2, size.height - 24.f});
        m_content->addChild(title);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_content->addChild(menu);

        float y = size.height - 70.f;
        int tag = 0;
        for (auto const& row : kRows) {
            auto toggler = CCMenuItemToggler::createWithStandardSprites(
                this, menu_selector(KaruwakaMenu::onToggle), 0.8f
            );
            toggler->toggle(Mod::get()->getSettingValue<bool>(row.setting));
            toggler->setTag(tag++);
            toggler->setPosition({40.f, y - 4.f});
            menu->addChild(toggler);

            auto label = CCLabelBMFont::create(ja ? row.labelJa : row.labelEn, "bigFont.fnt");
            label->setAnchorPoint({0.f, 0.5f});
            label->setScale(0.55f);
            label->setPosition({64.f, y + 4.f});
            m_content->addChild(label);

            auto hint = CCLabelBMFont::create(ja ? row.hintJa : row.hintEn, "chatFont.fnt");
            hint->setAnchorPoint({0.f, 0.5f});
            hint->setScale(0.6f);
            hint->setColor({200, 200, 200});
            hint->setPosition({64.f, y - 14.f});
            m_content->addChild(hint);

            y -= 52.f;
        }
    }

    void onToggle(CCObject* sender) {
        // toggle される前に呼ばれるので、今の状態の逆が新しい値
        auto toggler = static_cast<CCMenuItemToggler*>(sender);
        auto const& row = kRows[toggler->getTag()];
        bool next = !toggler->isToggled();
        Mod::get()->setSettingValue<bool>(row.setting, next);

        if (std::string_view(row.setting) == "ime") {
            jpApplyImeSetting();
        }
        else {
            // 今の画面のラベルも作り直し、メニューも新しい言語で作り直す
            jpRetranslateScene();
            Loader::get()->queueInMainThread([self = Ref(this)] { self->build(); });
        }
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
