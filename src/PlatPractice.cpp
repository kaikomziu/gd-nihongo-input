// プラットフォーマーの練習: 場所のメモと区間ループ
//
// 14. メモ: ポーズ画面の「メモを置く」で、今いる場所にメモを残す。その場所に近づくと画面の上に出る。
//     保存は saved value「cpmemo:<レベル>」に「x,y|文」の一覧。
// 15. 区間ループ: 練習モードのポーズ画面の「ここまでループ」で、今いる場所をゴールにする。
//     ゴールに着いたら自動で最後のチェックポイントに戻る（成功の回数と挑戦の回数を出す）。
#include <Geode/Geode.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/TextInput.hpp>

#include "Cfg.hpp"

using namespace geode::prelude;

namespace {

bool ja() { return jp::flag("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

constexpr float kMemoRadius = 90.f;  // 3 ブロック以内に来たらメモを出す
constexpr float kGoalRadius = 45.f;  // 1.5 ブロック以内に来たらゴール

struct Memo {
    CCPoint pos;
    std::string text;
};

std::string memoKey(GJGameLevel* level) {
    int id = level->m_levelID.value();
    if (level->m_levelType == GJLevelType::Main) return fmt::format("cpmemo:main:{}", id);
    if (id > 0) return fmt::format("cpmemo:{}", id);
    return "cpmemo:local:" + std::string(level->m_levelName);
}

std::vector<Memo> loadMemos(GJGameLevel* level) {
    std::vector<Memo> out;
    for (auto const& line : Mod::get()->getSavedValue<std::vector<std::string>>(memoKey(level), {})) {
        auto comma = line.find(','), bar = line.find('|');
        if (comma == std::string::npos || bar == std::string::npos || comma > bar) continue;
        out.push_back({{float(std::atof(line.substr(0, comma).c_str())), float(std::atof(line.substr(comma + 1, bar - comma - 1).c_str()))}, line.substr(bar + 1)});
    }
    return out;
}

void saveMemos(GJGameLevel* level, std::vector<Memo> const& memos) {
    std::vector<std::string> lines;
    for (auto const& m : memos) lines.push_back(fmt::format("{:.0f},{:.0f}|{}", m.pos.x, m.pos.y, m.text));
    Mod::get()->setSavedValue(memoKey(level), lines);
}

float dist2(CCPoint a, CCPoint b) {
    float dx = a.x - b.x, dy = a.y - b.y;
    return dx * dx + dy * dy;
}

// 区間ループの状態
bool g_loopOn = false;
CCPoint g_loopGoal{};
int g_loopTries = 0, g_loopClears = 0;

void reloadMemosNow(); // 下で定義（置いたメモをすぐ出せるよう読み直す）

// メモを書く小さな画面
class MemoInputPopup : public Popup {
    TextInput* m_input = nullptr;
    CCPoint m_pos;

    bool init(CCPoint pos) {
        if (!Popup::init(300.f, 130.f, "GJ_square05.png")) return false;
        m_pos = pos;
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(tr("この場所にメモ", "Note for this spot"), "goldFont.fnt");
        title->setScale(0.6f);
        title->setPosition({size.width / 2, size.height - 20.f});
        m_mainLayer->addChild(title);
        m_input = TextInput::create(size.width - 40.f, tr("例: ここは右ダッシュ", "e.g. dash right here"), "chatFont.fnt");
        m_input->setMaxCharCount(60);
        m_input->setPosition({size.width / 2, size.height / 2 + 2.f});
        m_mainLayer->addChild(m_input);
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu);
        auto spr = ButtonSprite::create(tr("置く", "Place"), "goldFont.fnt", "GJ_button_01.png", 0.8f);
        spr->setScale(0.6f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(MemoInputPopup::onOk));
        btn->setPosition({size.width / 2, 22.f});
        menu->addChild(btn);
        return true;
    }

    void onOk(CCObject*) {
        auto text = m_input->getString();
        auto pl = PlayLayer::get();
        if (!text.empty() && pl && pl->m_level) {
            for (auto& c : text) if (c == '|') c = '/';
            auto memos = loadMemos(pl->m_level);
            memos.push_back({m_pos, text});
            saveMemos(pl->m_level, memos);
            reloadMemosNow();
            Notification::create(tr("メモを置きました", "Note placed"), NotificationIcon::Success, 1.5f)->show();
        }
        this->onClose(nullptr);
    }

public:
    static MemoInputPopup* create(CCPoint pos) {
        auto ret = new MemoInputPopup();
        if (ret->init(pos)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

// プレイ中の表示（メモ・ループ）
class PlatPracticeNode : public CCNode {
    CCLabelBMFont* m_memo = nullptr;
    CCLabelBMFont* m_loop = nullptr;
    std::vector<Memo> m_memos;
    int m_shownMemo = -1; // いま近くにいるメモ（離れるまで出し直さない）

public:
    static PlatPracticeNode* create(GJGameLevel* level) {
        auto ret = new PlatPracticeNode();
        if (ret->init()) {
            ret->autorelease();
            ret->setup(level);
            return ret;
        }
        delete ret;
        return nullptr;
    }

    void setup(GJGameLevel* level) {
        this->setID("plat-practice"_spr);
        m_memos = loadMemos(level);
        auto win = CCDirector::sharedDirector()->getWinSize();
        m_memo = CCLabelBMFont::create("", "bigFont.fnt");
        m_memo->setScale(0.38f);
        m_memo->setColor({255, 230, 140});
        m_memo->setOpacity(0);
        m_memo->setPosition({win.width / 2, win.height - 88.f});
        this->addChild(m_memo);
        m_loop = CCLabelBMFont::create("", "chatFont.fnt");
        m_loop->setScale(0.55f);
        m_loop->setColor({140, 210, 255});
        m_loop->setPosition({win.width / 2, win.height - 104.f});
        this->addChild(m_loop);
        this->scheduleUpdate();
    }

    void reloadMemos(GJGameLevel* level) { m_memos = loadMemos(level); }

    void update(float) override {
        auto pl = PlayLayer::get();
        if (!pl || !pl->m_player1 || pl->m_isPaused) return;
        auto pos = pl->m_player1->getPosition();

        // メモ
        int nearIdx = -1;
        for (int i = 0; i < int(m_memos.size()); ++i) {
            if (dist2(pos, m_memos[i].pos) < kMemoRadius * kMemoRadius) {
                nearIdx = i;
                break;
            }
        }
        if (nearIdx != m_shownMemo) {
            m_shownMemo = nearIdx;
            if (nearIdx >= 0) {
                m_memo->setString(m_memos[nearIdx].text.c_str());
                m_memo->stopAllActions();
                m_memo->setOpacity(255);
                m_memo->runAction(CCSequence::create(CCDelayTime::create(3.f), CCFadeOut::create(0.4f), nullptr));
            }
        }

        // 区間ループ
        bool loop = g_loopOn && pl->m_isPracticeMode;
        m_loop->setVisible(loop);
        if (!loop) return;
        m_loop->setString((ja() ? fmt::format("区間ループ  成功 {} / {} 回", g_loopClears, g_loopTries)
                                : fmt::format("Section loop  {} / {} cleared", g_loopClears, g_loopTries)).c_str());
        if (!pl->m_player1->m_isDead && dist2(pos, g_loopGoal) < kGoalRadius * kGoalRadius) {
            ++g_loopClears;
            ++g_loopTries;
            pl->resetLevel(); // 練習モードなので、最後のチェックポイントに戻る
        }
    }
};

PlatPracticeNode* nodeOf(PlayLayer* pl) { return typeinfo_cast<PlatPracticeNode*>(pl->getChildByID("plat-practice"_spr)); }

void reloadMemosNow() {
    if (auto pl = PlayLayer::get()) {
        if (auto n = nodeOf(pl)) n->reloadMemos(pl->m_level);
    }
}

} // namespace

class $modify(PPPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        g_loopOn = false;
        g_loopTries = g_loopClears = 0;
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        if (m_isPlatformer) {
            if (auto n = PlatPracticeNode::create(level)) this->addChild(n, 1001);
        }
        return true;
    }

    void destroyPlayer(PlayerObject* player, GameObject* obj) {
        bool wasDead = m_playerDied;
        PlayLayer::destroyPlayer(player, obj);
        // ループ中に死んだら、挑戦の回数だけ増やす
        if (!wasDead && m_playerDied && g_loopOn && m_isPracticeMode) ++g_loopTries;
    }

    void togglePracticeMode(bool practice) {
        PlayLayer::togglePracticeMode(practice);
        if (!practice) g_loopOn = false;
    }
};

// ポーズ画面に「メモを置く」「ここまでループ」
class $modify(PPPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto pl = PlayLayer::get();
        if (!pl || !pl->m_isPlatformer || !jp::flag("plat-practice-tools")) return;
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("plat-practice-menu"_spr);
        menu->setPosition({0, 0});
        this->addChild(menu, 10);
        auto add = [&](char const* text, SEL_MenuHandler sel, float y) {
            auto spr = ButtonSprite::create(text, "goldFont.fnt", "GJ_button_04.png", 0.8f);
            spr->setScale(0.5f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, sel);
            btn->setPosition({70.f, y});
            menu->addChild(btn);
        };
        add(tr("メモを置く", "Place note"), menu_selector(PPPauseLayer::onPlaceMemo), 52.f);
        if (pl->m_isPracticeMode) {
            add(g_loopOn ? tr("ループをやめる", "Stop loop") : tr("ここまでループ", "Loop to here"), menu_selector(PPPauseLayer::onLoop), 26.f);
        }
    }

    void onPlaceMemo(CCObject*) {
        auto pl = PlayLayer::get();
        if (!pl || !pl->m_player1) return;
        auto pos = pl->m_player1->getPosition();
        if (auto p = MemoInputPopup::create(pos)) p->show();
    }

    void onLoop(CCObject* sender) {
        auto pl = PlayLayer::get();
        if (!pl || !pl->m_player1) return;
        if (g_loopOn) {
            g_loopOn = false;
            Notification::create(tr("区間ループをやめました", "Section loop off"), NotificationIcon::Info, 1.5f)->show();
        }
        else {
            g_loopOn = true;
            g_loopGoal = pl->m_player1->getPosition();
            g_loopTries = g_loopClears = 0;
            Notification::create(tr("ここをゴールにしました。最後のチェックポイントから練習します", "Goal set here. Practicing from your last checkpoint"),
                NotificationIcon::Success, 2.5f)->show();
        }
        // ボタンの文字を変える
        if (auto btn = typeinfo_cast<CCMenuItemSpriteExtra*>(sender)) {
            if (auto spr = typeinfo_cast<ButtonSprite*>(btn->getNormalImage())) spr->setString(g_loopOn ? tr("ループをやめる", "Stop loop") : tr("ここまでループ", "Loop to here"));
        }
    }
};
