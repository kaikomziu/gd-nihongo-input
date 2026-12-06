// リプレイを見るための操作バー
//
// リプレイの再生中、画面の下に再生バーとボタンを出す。
//   再生バー: 今の位置 / 全体（最後の入力まで）。クリック・ドラッグでその位置へ
//   ボタン:   最初から / 5 秒戻る / 再生・一時停止 / 5 秒進む / 速さ（0.25〜4 倍）
//   キー:     Space 一時停止、← → 5 秒、↑ ↓ 速さ
// リプレイは入力の記録なので、位置を飛ばすときは（戻るなら最初からやり直して）音を消して早送りする。
// 速さはスピードハックの処理（Extras.cpp）で、ゲームの時間に掛ける。
#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/utils/Keyboard.hpp>

#include "Cfg.hpp"

using namespace geode::prelude;

bool jpReplayPlaying();        // Replay.cpp
unsigned jpReplayLastTick();   // Replay.cpp
double jpReplayTotalTime();    // Replay.cpp（わからなければ -1）
long long jpReplayTickForTime(double t); // Replay.cpp（古いリプレイなら -1）
bool jpExportActive();         // VideoExport.cpp
bool jpExportArmed();          // VideoExport.cpp

namespace {

constexpr float kSpeeds[] = {0.25f, 0.5f, 1.f, 2.f, 4.f};
constexpr float kSeekSpeed = 16.f;
constexpr double kTicksPerSec = 240.0; // 時刻のない古いリプレイで、割合がまだわからないときだけ使う

int g_speedIdx = 2;     // 1 倍
bool g_paused = false;
long long g_seekTarget = -1; // 飛ばす先のステップ（-1 なら飛ばしていない）
bool g_pausedBeforeSeek = false;
float g_volumeBefore = 1.f;

bool viewerActive() { return jpReplayPlaying() && !jpExportActive() && !jpExportArmed() && jp::flag("replay-viewer"); }

FMOD::ChannelGroup* gdChannel() {
    auto engine = FMODAudioEngine::sharedEngine();
    return engine ? engine->m_globalChannel : nullptr;
}

void applySound() {
    auto ch = gdChannel();
    if (!ch) return;
    ch->setPaused(g_paused && g_seekTarget < 0);
}

unsigned currentTick() {
    auto pl = PlayLayer::get();
    return pl ? pl->m_gameState.m_currentProgress : 0;
}

double currentTime() {
    auto pl = PlayLayer::get();
    return pl ? pl->m_attemptTime : 0.0;
}

std::string fmtSec(double t) {
    int s = int(std::max(0.0, t));
    return fmt::format("{}:{:02}", s / 60, s % 60);
}

// 1 秒あたりのステップ（今までの進み方から出す）
double ticksPerSec() {
    double t = currentTime();
    unsigned tick = currentTick();
    return (t > 1.0 && tick > 0) ? double(tick) / t : kTicksPerSec;
}

// 全体の時間。保存されていなければ、今までの進み方から見積もる（approx = true）
double totalTime(bool& approx) {
    double saved = jpReplayTotalTime();
    if (saved > 0) {
        approx = false;
        return std::max(saved, currentTime());
    }
    approx = true;
    double est = double(jpReplayLastTick()) / ticksPerSec();
    return std::max(est, currentTime());
}

// ある時刻（秒）のステップ
long long tickForTime(double t) {
    long long tick = jpReplayTickForTime(t);
    if (tick >= 0) return tick;
    return (long long)(t * ticksPerSec());
}

void endSeek() {
    if (g_seekTarget < 0) return;
    g_seekTarget = -1;
    if (auto ch = gdChannel()) ch->setVolume(g_volumeBefore);
    g_paused = g_pausedBeforeSeek;
    applySound();
}

// その位置へ飛ぶ
void seekTo(long long target) {
    auto pl = PlayLayer::get();
    if (!pl) return;
    target = std::max<long long>(target, 0);
    if (g_seekTarget < 0) {
        g_pausedBeforeSeek = g_paused;
        if (auto ch = gdChannel()) {
            ch->getVolume(&g_volumeBefore);
            ch->setVolume(0.f);
        }
    }
    if (target < (long long)currentTick()) pl->resetLevel(); // 戻るときは最初からやり直す
    g_seekTarget = target;
    g_paused = false;
    applySound();
}

void togglePause() {
    if (g_seekTarget >= 0) return;
    g_paused = !g_paused;
    applySound();
}

void changeSpeed(int dir) { g_speedIdx = std::clamp(g_speedIdx + dir, 0, int(std::size(kSpeeds)) - 1); }

// 操作バー（ボタンも自分で当たり判定する。ゲームのクリックより先に受け取る）
class ReplayBar : public CCLayer {
    CCLayerColor* m_track = nullptr;
    CCLayerColor* m_fill = nullptr;
    CCLabelBMFont* m_time = nullptr;
    CCLabelBMFont* m_play = nullptr;
    CCLabelBMFont* m_speed = nullptr;
    struct Btn { CCRect rect; int id; };
    std::vector<Btn> m_btns;
    CCRect m_trackRect;
    bool m_dragging = false;

public:
    static ReplayBar* create() {
        auto ret = new ReplayBar();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool init() override {
        if (!CCLayer::init()) return false;
        this->setID("replay-bar"_spr);
        auto win = CCDirector::sharedDirector()->getWinSize();
        float h = 38.f, y0 = 4.f;
        auto bg = CCLayerColor::create({0, 0, 0, 150}, win.width - 16.f, h);
        bg->setPosition({8.f, y0});
        this->addChild(bg);

        // ボタン（左から）: 最初から / 5 秒戻る / 再生 / 5 秒進む / 速さ
        char const* labels[] = {"|<", "-5", "||", "+5", "1x"};
        float x = 22.f;
        for (int i = 0; i < 5; ++i) {
            float w = i == 4 ? 34.f : 26.f;
            auto plate = CCLayerColor::create({255, 255, 255, 30}, w, 20.f);
            plate->setPosition({x, y0 + 9.f});
            this->addChild(plate);
            auto l = CCLabelBMFont::create(labels[i], "bigFont.fnt");
            l->setScale(0.32f);
            l->setPosition({x + w / 2, y0 + 19.f});
            this->addChild(l);
            if (i == 2) m_play = l;
            if (i == 4) m_speed = l;
            m_btns.push_back({CCRect(x, y0 + 5.f, w, 28.f), i});
            x += w + 5.f;
        }
        // 再生バー
        float tx = x + 8.f, tw = win.width - tx - 116.f; // 右は時間の文字の場所
        m_track = CCLayerColor::create({255, 255, 255, 60}, tw, 5.f);
        m_track->setPosition({tx, y0 + 17.f});
        this->addChild(m_track);
        m_fill = CCLayerColor::create({255, 120, 170, 255}, 1.f, 5.f);
        m_fill->setPosition({tx, y0 + 17.f});
        this->addChild(m_fill);
        m_trackRect = CCRect(tx - 4.f, y0 + 4.f, tw + 8.f, 30.f);
        m_time = CCLabelBMFont::create("0:00 / 0:00", "chatFont.fnt");
        m_time->setScale(0.55f);
        m_time->setAnchorPoint({1.f, 0.5f});
        m_time->setPosition({win.width - 16.f, y0 + 19.f});
        this->addChild(m_time);

        this->setTouchEnabled(true);
        this->scheduleUpdate();
        return true;
    }

    void registerWithTouchDispatcher() override {
        CCTouchDispatcher::get()->addTargetedDelegate(this, -510, true);
    }

    void seekToX(float x) {
        float f = std::clamp((x - m_track->getPositionX()) / m_track->getContentSize().width, 0.f, 1.f);
        bool approx = false;
        seekTo(tickForTime(f * totalTime(approx)));
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (!this->isVisible()) return false;
        auto p = this->convertTouchToNodeSpace(touch);
        if (m_trackRect.containsPoint(p)) {
            m_dragging = true;
            this->seekToX(p.x);
            return true;
        }
        for (auto const& b : m_btns) {
            if (!b.rect.containsPoint(p)) continue;
            switch (b.id) {
                case 0: seekTo(0); break;
                case 1: seekTo(tickForTime(currentTime() - 5.0)); break;
                case 2: togglePause(); break;
                case 3: seekTo(tickForTime(currentTime() + 5.0)); break;
                case 4: g_speedIdx = (g_speedIdx + 1) % int(std::size(kSpeeds)); break;
            }
            return true;
        }
        return false; // バーの外はゲームに渡す
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        if (m_dragging) this->seekToX(this->convertTouchToNodeSpace(touch).x);
    }

    void ccTouchEnded(CCTouch*, CCEvent*) override { m_dragging = false; }
    void ccTouchCancelled(CCTouch*, CCEvent*) override { m_dragging = false; }

    void update(float) override {
        bool on = viewerActive();
        this->setVisible(on);
        if (!on) return;
        long long now = currentTick();
        // 飛ばし終わったか
        if (g_seekTarget >= 0 && now >= g_seekTarget) endSeek();
        // 位置と長さは時間で出す（ステップの進み方はレベルによって一定でないため）
        bool approx = false;
        double total = totalTime(approx);
        double nowT = currentTime();
        float t = total > 0 ? float(nowT / total) : 0.f;
        m_fill->setContentSize({std::max(1.f, m_track->getContentSize().width * std::clamp(t, 0.f, 1.f)), 5.f});
        m_time->setString(fmt::format("{} / {}{}", fmtSec(nowT), approx ? (jp::flag("translate") ? "約" : "~") : "", fmtSec(total)).c_str());
        m_play->setString(g_seekTarget >= 0 ? ">>" : g_paused ? ">" : "||");
        float sp = kSpeeds[g_speedIdx];
        m_speed->setString(sp < 1.f ? fmt::format("{}x", sp).c_str() : fmt::format("{:.0f}x", sp).c_str());
    }
};

} // namespace

// スピードハックの処理から呼ばれる: リプレイを見ているときの速さ
float jpReplayViewSpeed() {
    if (!viewerActive()) return 1.f;
    if (g_seekTarget >= 0) return kSeekSpeed;
    if (g_paused) return 0.f;
    return kSpeeds[g_speedIdx];
}

class $modify(RVPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        g_paused = false;
        g_seekTarget = -1;
        g_speedIdx = 2;
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        if (jpReplayPlaying()) {
            if (auto bar = ReplayBar::create()) this->addChild(bar, 1005);
        }
        return true;
    }

    void onQuit() {
        // 止めた音・消した音を戻してから出る
        if (g_seekTarget >= 0) endSeek();
        g_paused = false;
        applySound();
        PlayLayer::onQuit();
    }
};

$on_mod(Loaded) {
    KeyboardInputEvent().listen([](KeyboardInputData& data) {
        if (!viewerActive() || !PlayLayer::get() || PlayLayer::get()->m_isPaused) return ListenerResult::Propagate;
        if (data.action == KeyboardInputData::Action::Release) return ListenerResult::Propagate;
        bool press = data.action == KeyboardInputData::Action::Press;
        switch (data.key) {
            case KEY_Space: if (press) togglePause(); return ListenerResult::Stop;
            case KEY_Left: seekTo(tickForTime(currentTime() - 5.0)); return ListenerResult::Stop;
            case KEY_Right: seekTo(tickForTime(currentTime() + 5.0)); return ListenerResult::Stop;
            case KEY_Up: if (press) changeSpeed(1); return ListenerResult::Stop;
            case KEY_Down: if (press) changeSpeed(-1); return ListenerResult::Stop;
            default: return ListenerResult::Propagate;
        }
    });
}
