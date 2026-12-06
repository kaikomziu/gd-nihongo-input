// 早い・遅いの判定
//
// そのレベルの自分のクリアのリプレイ（いちばん新しいもの）を手本にして、ジャンプを押したタイミングが
// 手本より何 ms 早いか遅いかを、音ゲーのように「EARLY / LATE」で出す。
// ゲームは 1 秒に 240 ステップ進むので、1 ステップ ≒ 4.2ms。手本の押したステップのうち一番近いもの
// （前後 150ms 以内で、まだ使っていないもの）と比べる。開始位置から始めたときは比べない。
#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <algorithm>

#include "Cfg.hpp"

using namespace geode::prelude;

std::vector<unsigned> jpReferencePresses(GJGameLevel* level); // Replay.cpp
std::vector<double> jpReferencePressTimes(GJGameLevel* level); // Replay.cpp（時刻のない古いリプレイなら空）
bool jpReplayPlaying();                                       // Replay.cpp
bool jpExportActive();                                        // VideoExport.cpp

namespace {

constexpr double kMsPerTick = 1000.0 / 240.0; // 時刻のない古いリプレイのときだけ使う
constexpr double kWindowMs = 150.0;           // 前後 150ms

std::vector<double> g_ref;    // 手本の押したタイミング（ms）
bool g_refByTime = false;     // 時刻で比べるか（新しいリプレイ）。false ならステップで比べる
std::vector<bool> g_used;     // もう比べたもの
bool g_active = false;        // この挑戦で判定するか
double g_sum = 0.0;           // この挑戦のずれの合計（平均を出す）
int g_count = 0;

class Judge : public CCNode {
    CCLabelBMFont* m_main = nullptr;
    CCLabelBMFont* m_avg = nullptr;

public:
    static Judge* create() {
        auto ret = new Judge();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool init() override {
        if (!CCNode::init()) return false;
        this->setID("timing-judge"_spr);
        auto win = CCDirector::sharedDirector()->getWinSize();
        m_main = CCLabelBMFont::create("", "bigFont.fnt");
        m_main->setScale(0.45f);
        m_main->setPosition({win.width / 2, win.height * 0.28f});
        m_main->setOpacity(0);
        this->addChild(m_main);
        m_avg = CCLabelBMFont::create("", "chatFont.fnt");
        m_avg->setScale(0.5f);
        m_avg->setOpacity(170);
        m_avg->setPosition({win.width / 2, win.height * 0.28f - 14.f});
        this->addChild(m_avg);
        return true;
    }

    void show(double ms) {
        double a = std::abs(ms);
        std::string word;
        ccColor3B color;
        if (a <= 8.5) {
            word = "PERFECT";
            color = {255, 230, 120};
        }
        else if (a <= 25.0) {
            word = ms < 0 ? "GOOD -" : "GOOD +";
            color = {140, 230, 150};
        }
        else if (ms < 0) {
            word = "EARLY";
            color = {120, 190, 255};
        }
        else {
            word = "LATE";
            color = {255, 160, 110};
        }
        auto text = word.starts_with("PERFECT") ? word : fmt::format("{} {}ms", word.starts_with("GOOD") ? std::string("GOOD") : word, int(std::round(a)));
        m_main->setString(text.c_str());
        m_main->setColor(color);
        m_main->stopAllActions();
        m_main->setOpacity(255);
        m_main->setScale(0.52f);
        m_main->runAction(CCScaleTo::create(0.08f, 0.45f));
        m_main->runAction(CCSequence::create(CCDelayTime::create(0.35f), CCFadeOut::create(0.3f), nullptr));
        if (g_count > 0) {
            double avg = g_sum / g_count;
            auto avgText = jp::flag("translate")
                ? fmt::format("平均 {}{:.0f}ms（{} 回）", avg >= 0 ? "+" : "", avg, g_count)
                : fmt::format("avg {}{:.0f}ms ({})", avg >= 0 ? "+" : "", avg, g_count);
            m_avg->setString(avgText.c_str());
        }
    }

    void clearAvg() { m_avg->setString(""); }
};

Judge* currentJudge() {
    auto pl = PlayLayer::get();
    return pl ? typeinfo_cast<Judge*>(pl->getChildByID("timing-judge"_spr)) : nullptr;
}

void resetAttempt(PlayLayer* pl) {
    g_used.assign(g_ref.size(), false);
    g_sum = 0.0;
    g_count = 0;
    g_active = jp::flag("timing-judge") && !g_ref.empty() && !jpReplayPlaying() && !pl->m_startPosObject;
    if (auto j = currentJudge()) j->clearAvg();
}

} // namespace

class $modify(TMPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        g_ref.clear();
        g_refByTime = false;
        if (jp::flag("timing-judge")) {
            auto times = jpReferencePressTimes(level);
            if (!times.empty()) {
                g_refByTime = true;
                for (double t : times) g_ref.push_back(t * 1000.0);
            }
            else {
                for (unsigned tick : jpReferencePresses(level)) g_ref.push_back(tick * kMsPerTick);
            }
        }
        if (auto j = Judge::create()) this->addChild(j, 1001);
        resetAttempt(this);
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        resetAttempt(this);
    }
};

class $modify(TMBaseLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        if (!g_active || !down || button != 1 || !isPlayer1 || jpExportActive()) return;
        auto pl = PlayLayer::get();
        if (pl != static_cast<GJBaseGameLayer*>(this)) return;
        // 今のタイミング（ms）: 新しいリプレイは挑戦の時間、古いものはステップから
        double now = g_refByTime ? pl->m_attemptTime * 1000.0 : m_gameState.m_currentProgress * kMsPerTick;
        // 手本の中で一番近い、まだ使っていないもの
        auto it = std::lower_bound(g_ref.begin(), g_ref.end(), now - kWindowMs);
        int best = -1;
        double bestDiff = kWindowMs + 1.0;
        for (; it != g_ref.end() && *it <= now + kWindowMs; ++it) {
            size_t idx = size_t(it - g_ref.begin());
            if (g_used[idx]) continue;
            double d = now - *it;
            if (std::abs(d) < std::abs(bestDiff)) {
                bestDiff = d;
                best = int(idx);
            }
        }
        if (best < 0) return; // 手本にない押し方（余分なクリック）
        g_used[size_t(best)] = true;
        double ms = bestDiff;
        g_sum += ms;
        ++g_count;
        if (auto j = currentJudge()) j->show(ms);
    }
};

// この挑戦の早い・遅いの平均（ms）と回数（ModLinks.cpp で Eclipse に渡す）
double jpTimingAvg(int& count) {
    count = g_count;
    return g_count > 0 ? g_sum / g_count : 0.0;
}
