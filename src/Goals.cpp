// やり込みチェック表
//
// レベルごとの目標の一覧。ゲームの記録から自動で判定するもの（ノーマル 100%・練習 100%・リプレイあり）と、
// 自分でチェックを付けるもの（はじめから 3 つ＋自分で足せる）を並べる。
// 保存は saved value「goals:<レベル>」に「済|文」の一覧。
#include <Geode/Geode.hpp>
#include <Geode/binding/CCMenuItemToggler.hpp>
#include <Geode/ui/TextInput.hpp>

#include "Cfg.hpp"

using namespace geode::prelude;

std::vector<unsigned> jpReferencePresses(GJGameLevel* level); // Replay.cpp（リプレイがあるかの判定に使う）

namespace {

bool ja() { return jp::flag("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

struct Goal {
    bool done = false;
    std::string text;
};

std::string goalKey(GJGameLevel* level) {
    int id = level->m_levelID.value();
    if (level->m_levelType == GJLevelType::Main) return fmt::format("goals:main:{}", id);
    if (id > 0) return fmt::format("goals:{}", id);
    return "goals:local:" + std::string(level->m_levelName);
}

std::vector<Goal> loadGoals(GJGameLevel* level) {
    auto key = goalKey(level);
    if (!Mod::get()->hasSavedValue(key)) {
        // はじめての表には、よくある目標を入れておく
        return {
            {false, tr("コインを全部とる", "Collect all coins")},
            {false, tr("練習モードを使わずにクリア", "Beat it without practice mode")},
            {false, tr("100 回以内でクリア", "Beat it within 100 attempts")},
        };
    }
    std::vector<Goal> out;
    for (auto const& line : Mod::get()->getSavedValue<std::vector<std::string>>(key, {})) {
        auto bar = line.find('|');
        if (bar == std::string::npos) continue;
        out.push_back({line.substr(0, bar) == "1", line.substr(bar + 1)});
    }
    return out;
}

void saveGoals(GJGameLevel* level, std::vector<Goal> const& goals) {
    std::vector<std::string> lines;
    for (auto const& g : goals) lines.push_back(fmt::format("{}|{}", g.done ? 1 : 0, g.text));
    Mod::get()->setSavedValue(goalKey(level), lines);
}

class GoalsPopup : public Popup {
    Ref<GJGameLevel> m_level;
    std::vector<Goal> m_goals;
    CCNode* m_page = nullptr;
    TextInput* m_input = nullptr;

    bool init(GJGameLevel* level) {
        if (!Popup::init(360.f, 270.f, "GJ_square05.png")) return false;
        m_level = level;
        m_goals = loadGoals(level);
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(tr("やり込みチェック表", "Goals"), "goldFont.fnt");
        title->setScale(0.62f);
        title->setPosition({size.width / 2, size.height - 18.f});
        m_mainLayer->addChild(title);
        auto sub = CCLabelBMFont::create(std::string(level->m_levelName).c_str(), "chatFont.fnt");
        sub->setScale(0.5f);
        sub->setColor({170, 170, 185});
        sub->setPosition({size.width / 2, size.height - 34.f});
        m_mainLayer->addChild(sub);
        this->build();
        return true;
    }

    void build() {
        if (m_page) m_page->removeFromParent();
        auto size = m_mainLayer->getContentSize();
        m_page = CCNode::create();
        m_mainLayer->addChild(m_page, 2);
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_page->addChild(menu, 3);

        float y = size.height - 54.f;
        float rowH = 20.f;
        int doneCount = 0, total = 0;

        // 自動で判定するもの
        struct Auto { char const* ja; char const* en; bool done; };
        Auto const autos[] = {
            {"ノーマルモードで 100%", "100% in normal mode", m_level->m_normalPercent.value() >= 100},
            {"練習モードで 100%", "100% in practice mode", m_level->m_practicePercent >= 100},
            {"クリアのリプレイを保存", "Saved a clear replay", !jpReferencePresses(m_level).empty()},
        };
        for (auto const& a : autos) {
            auto mark = CCSprite::createWithSpriteFrameName(a.done ? "GJ_checkOn_001.png" : "GJ_checkOff_001.png");
            mark->setScale(0.42f);
            mark->setOpacity(a.done ? 255 : 120);
            mark->setPosition({26.f, y});
            m_page->addChild(mark);
            auto l = CCLabelBMFont::create(fmt::format("{}  {}", tr(a.ja, a.en), tr("（自動）", "(auto)")).c_str(), "chatFont.fnt");
            l->setScale(0.52f);
            l->setAnchorPoint({0.f, 0.5f});
            l->setColor(a.done ? ccColor3B{255, 214, 120} : ccColor3B{200, 200, 210});
            l->setPosition({42.f, y});
            m_page->addChild(l);
            if (a.done) ++doneCount;
            ++total;
            y -= rowH;
        }
        y -= 4.f;

        // 自分で付けるもの
        int maxRows = 4; // 下の入力欄と重ならない数
        for (int i = 0; i < int(m_goals.size()) && i < maxRows; ++i) {
            auto const& g = m_goals[i];
            auto off = CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png");
            auto on = CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png");
            auto tog = CCMenuItemToggler::create(off, on, this, menu_selector(GoalsPopup::onCheck));
            tog->setScale(0.42f);
            tog->toggle(g.done);
            tog->setTag(i);
            tog->setPosition({26.f, y});
            menu->addChild(tog);
            auto l = CCLabelBMFont::create(g.text.c_str(), "chatFont.fnt");
            float sc = 0.52f, maxW = size.width - 100.f;
            if (l->getContentSize().width * sc > maxW) sc = maxW / l->getContentSize().width;
            l->setScale(sc);
            l->setAnchorPoint({0.f, 0.5f});
            l->setColor(g.done ? ccColor3B{255, 214, 120} : ccColor3B{235, 235, 240});
            l->setPosition({42.f, y});
            m_page->addChild(l);
            auto del = CCSprite::createWithSpriteFrameName("GJ_deleteIcon_001.png");
            del->setScale(0.38f);
            auto delBtn = CCMenuItemSpriteExtra::create(del, this, menu_selector(GoalsPopup::onDelete));
            delBtn->setTag(i);
            delBtn->setPosition({size.width - 22.f, y});
            menu->addChild(delBtn);
            if (g.done) ++doneCount;
            ++total;
            y -= rowH;
        }
        if (int(m_goals.size()) > maxRows) {
            auto more = CCLabelBMFont::create(fmt::format(fmt::runtime(ja() ? "ほか {} 個" : "{} more"), int(m_goals.size()) - maxRows).c_str(), "chatFont.fnt");
            more->setScale(0.45f);
            more->setColor({170, 170, 185});
            more->setPosition({size.width / 2, y + 6.f});
            m_page->addChild(more);
        }

        // 下: 目標を足す・達成数
        m_input = TextInput::create(size.width - 120.f, tr("目標を書いて「追加」", "Write a goal and press Add"), "chatFont.fnt");
        m_input->setMaxCharCount(60);
        m_input->setPosition({14.f + (size.width - 120.f) / 2, 46.f});
        m_page->addChild(m_input);
        auto addSpr = ButtonSprite::create(tr("追加", "Add"), "bigFont.fnt", "GJ_button_01.png", 0.6f);
        addSpr->setScale(0.5f);
        auto addBtn = CCMenuItemSpriteExtra::create(addSpr, this, menu_selector(GoalsPopup::onAdd));
        addBtn->setPosition({size.width - 52.f, 46.f});
        menu->addChild(addBtn);
        auto count = CCLabelBMFont::create(fmt::format("{} / {}", doneCount, total).c_str(), "goldFont.fnt");
        count->setScale(0.5f);
        count->setPosition({size.width / 2, 18.f});
        m_page->addChild(count);
        handleTouchPriority(this);
    }

    void refresh() {
        saveGoals(m_level, m_goals);
        Loader::get()->queueInMainThread([self = Ref(this)] { self->build(); });
    }

    void onCheck(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        if (i < 0 || i >= int(m_goals.size())) return;
        m_goals[i].done = !static_cast<CCMenuItemToggler*>(sender)->isToggled();
        this->refresh();
    }

    void onDelete(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        if (i < 0 || i >= int(m_goals.size())) return;
        m_goals.erase(m_goals.begin() + i);
        this->refresh();
    }

    void onAdd(CCObject*) {
        if (!m_input) return;
        auto text = m_input->getString();
        if (text.empty()) return;
        for (auto& c : text) if (c == '|') c = '/';
        m_goals.push_back({false, text});
        this->refresh();
    }

public:
    static GoalsPopup* create(GJGameLevel* level) {
        auto ret = new GoalsPopup();
        if (ret->init(level)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

} // namespace

void jpOpenGoals(GJGameLevel* level) {
    if (!level) return;
    if (auto p = GoalsPopup::create(level)) p->show();
}
