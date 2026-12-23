// 開始位置の機能と、チェックポイントの押しっぱなしリセット
//
// 開始位置のないレベルでも、遊びながら自分で開始位置を置ける（レベルのデータは書き換えない）。
//   作る     … GD の createLiveStartPosObject。モード・速さ・重力・大きさ・縦の勢いなどはプレイ中の様子から写す
//   切り替え … GD の switchToStartPosObject。開始位置から始めた挑戦は GD のテストモードになり、記録に残らない
//   通った様子 … 進んだところまでの様子を 15 単位ごとに覚えておき、「◯％に置く」「死んだ所の手前に置く」に使う
// GD の一覧（m_startPosObjects）にも入れておく。入れないと、ポーズから戻ったときに GD が外してしまう。
// addLiveStartPosObject は m_levelString を書き換えるので使わない。
//
// 保存（saved value、<レベル> はレベルごとのキー）
//   startpos:<レベル>        … 自分で置いた開始位置
//   startpos-stats:<レベル>  … 開始位置ごとの「回数・ベスト・成功」
//   startpos-deaths:<レベル> … ％ごとの死亡回数（101 個）
//   startpos-last:<レベル>   … 最後に使った開始位置
//
// チェックポイント: 練習モードでチェックポイントから再開したとき、
//   ボタンを押していないのに「押しっぱなし」の状態で始まる（シップが上に行き続けて詰む）のを防ぐ。
#include <Geode/Geode.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/Keyboard.hpp>

#include <algorithm>
#include <array>
#include <deque>
#include <map>
#include <random>
#include <sstream>

#include "Cfg.hpp"
#include "StartPos.hpp"

using namespace geode::prelude;

bool jpIsJumpHeld(bool player1);                             // Overlay.cpp
bool jpReplayPlaying();                                      // Replay.cpp
bool jpKeyNameIs(std::string const& name, enumKeyCodes key); // Menu.cpp

namespace {

bool setting(char const* key) { return jp::flag(key); }
bool ja() { return jp::flag("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

constexpr int kStartPosId = 31;
constexpr float kBucket = 15.f;       // 通った様子を覚える間隔（半ブロック）
constexpr float kSamePlace = 20.f;    // これより近い開始位置は同じ場所とみなす
constexpr float kPassRadius = 60.f;   // 区間の終わりに着いたとみなす距離（プラットフォーマー・左向き）
constexpr double kHistorySec = 8.0;   // 死ぬ前の様子を覚えておく長さ

// プレイヤーの様子（開始位置を作るのに要るもの）
struct Snap {
    CCPoint pos{};
    double percent = -1.0;
    double time = 0.0;
    double yVel = 0.0;
    int mode = 0;
    int speed = 0;
    int channel = 0;
    bool mini = false, flipped = false, dual = false, mirror = false;
    bool left = false, sideways = false, freeMode = false;
};

// 自分で置いた開始位置
struct Spot {
    Snap snap;
    std::string name;
    Ref<StartPosObject> obj;
};

struct Stat {
    int tries = 0, best = 0, passes = 0;
};

// 1 回レベルに入っているあいだの状態（PlayLayer::init で作り直す）
struct Session {
    std::vector<Spot> spots;
    std::map<std::string, Stat> stats;
    std::array<int, 101> deaths{};
    std::map<int, Snap> trail;    // 通った場所（x / kBucket → 様子）
    std::deque<Snap> history;     // この挑戦の直前の様子
    std::deque<Snap> lastDeath;   // 最後に死ぬまでの様子
    double clock = 0.0;           // この挑戦で進んだ時間（秒）
    double sinceSnap = 0.0;
    int streak = 0;               // 区間を続けて成功した回数
    bool passQueued = false;      // 区間の終わりに着いて、やり直しを予約した
    bool randomNext = false;      // 次のやり直しで開始位置を選び直す
    bool switching = false;       // GD の切り替え処理の中
    bool started = false;
    std::string key;
};
Session g;
int g_nextUid = 900000000; // 作った開始位置の番号。GD は番号ごとに再開用のデータを覚えるので、重ならないようにする

PlayLayer* layer() { return PlayLayer::get(); }

std::string levelKey(GJGameLevel* level) {
    int id = level->m_levelID.value();
    if (level->m_levelType == GJLevelType::Main) return fmt::format("main:{}", id);
    if (id > 0) return std::to_string(id);
    return "local:" + std::string(level->m_levelName);
}

std::string posKey(CCPoint p) { return fmt::format("{},{}", int(std::round(p.x)), int(std::round(p.y))); }

// ---------- 様子を写す ----------
int modeOf(PlayerObject* p) {
    if (p->m_isShip) return 1;
    if (p->m_isBall) return 2;
    if (p->m_isBird) return 3;
    if (p->m_isDart) return 4;
    if (p->m_isRobot) return 5;
    if (p->m_isSpider) return 6;
    if (p->m_isSwing) return 7;
    return 0;
}

Speed speedOf(float v) {
    if (v < 0.8f) return Speed::Slow;
    if (v < 1.0f) return Speed::Normal;
    if (v < 1.2f) return Speed::Fast;
    if (v < 1.45f) return Speed::Faster;
    return Speed::Fastest;
}

// 1 秒に進む距離
double unitsPerSec(int speed) {
    switch (Speed(speed)) {
        case Speed::Slow: return 251.16;
        case Speed::Fast: return 387.42;
        case Speed::Faster: return 468.0;
        case Speed::Fastest: return 576.0;
        default: return 311.58;
    }
}

Snap capture(PlayLayer* pl) {
    auto p = pl->m_player1;
    Snap s;
    s.pos = p->getPosition();
    s.percent = pl->m_isPlatformer ? -1.0 : double(pl->getCurrentPercent());
    s.time = g.clock;
    s.yVel = p->getYVelocity();
    s.mode = modeOf(p);
    s.speed = int(speedOf(p->m_playerSpeed));
    s.channel = pl->m_gameState.m_currentChannel;
    s.mini = p->m_vehicleSize < 1.f;
    s.flipped = p->m_isUpsideDown;
    s.dual = pl->m_gameState.m_isDualMode;
    s.mirror = pl->m_gameState.m_isFlipped;
    s.left = p->m_isGoingLeft;
    s.sideways = p->m_isSideways;
    s.freeMode = pl->m_gameState.m_isFreeMode;
    return s;
}

std::string describe(int mode, Speed speed, bool mini, bool flipped, bool dual) {
    char const* jaNames[] = {"キューブ", "シップ", "ボール", "UFO", "ウェーブ", "ロボット", "スパイダー", "スイング"};
    char const* enNames[] = {"Cube", "Ship", "Ball", "UFO", "Wave", "Robot", "Spider", "Swing"};
    int m = std::clamp(mode, 0, 7);
    char const* sp = speed == Speed::Slow ? "0.5x" : speed == Speed::Fast ? "2x" : speed == Speed::Faster ? "3x" : speed == Speed::Fastest ? "4x" : "1x";
    std::string out = fmt::format("{} {}", ja() ? jaNames[m] : enNames[m], sp);
    if (mini) out += tr(" ミニ", " Mini");
    if (flipped) out += tr(" 逆さ", " Flipped");
    if (dual) out += tr(" デュアル", " Dual");
    return out;
}

// ---------- 作る ----------
// 開始位置を作って、GD の一覧に入れる
StartPosObject* makeObject(PlayLayer* pl, Snap const& s) {
    auto obj = pl->createLiveStartPosObject();
    if (!obj || !obj->m_startSettings) return nullptr;
    obj->m_uniqueID = g_nextUid++;
    obj->setStartPos(s.pos);
    auto st = obj->m_startSettings;
    st->m_startMode = s.mode;
    st->m_startSpeed = Speed(s.speed);
    st->m_startMini = s.mini;
    st->m_isFlipped = s.flipped;
    st->m_startDual = s.dual;
    st->m_mirrorMode = s.mirror;
    st->m_reverseGameplay = s.left;
    st->m_rotateGameplay = s.sideways;
    st->m_targetChannel = s.channel;
    st->m_yVelocity = float(s.yVel);
    st->m_freeMode = s.freeMode;
    st->m_online = true; // オンラインのレベルの練習モードでも、GD の一覧に出るように
    if (pl->m_startPosObjects) pl->m_startPosObjects->addObject(obj);
    return obj;
}

Spot* spotOf(StartPosObject* obj) {
    for (auto& s : g.spots) if (s.obj.data() == obj) return &s;
    return nullptr;
}

// 開始位置を左から順に並べて返す（レベルにもともとあるもの＋自分で置いたもの）
std::vector<StartPosObject*> sorted(PlayLayer* pl) {
    std::vector<StartPosObject*> list;
    auto add = [&](StartPosObject* o) {
        if (o && std::find(list.begin(), list.end(), o) == list.end()) list.push_back(o);
    };
    if (pl->m_startPosObjects) {
        for (auto obj : CCArrayExt<CCObject*>(pl->m_startPosObjects)) add(typeinfo_cast<StartPosObject*>(obj));
    }
    // GD の一覧が空のときは、全オブジェクトから探す
    if (list.empty() && pl->m_objects) {
        for (auto obj : CCArrayExt<GameObject*>(pl->m_objects)) {
            if (obj && obj->m_objectID == kStartPosId) add(typeinfo_cast<StartPosObject*>(obj));
        }
    }
    for (auto& s : g.spots) add(s.obj.data());
    std::stable_sort(list.begin(), list.end(), [](auto a, auto b) { return a->getStartPos().x < b->getStartPos().x; });
    return list;
}

int activeIndex(PlayLayer* pl, std::vector<StartPosObject*> const& list) {
    for (int i = 0; i < int(list.size()); ++i) if (list[i] == pl->m_startPosObject) return i;
    return -1;
}

double percentOf(PlayLayer* pl, StartPosObject* obj) {
    if (pl->m_isPlatformer) return -1.0;
    if (auto s = spotOf(obj)) return s->snap.percent;
    // もともとある開始位置は、通ったことがあればその％、なければ長さからの目安
    float x = obj->getStartPos().x;
    if (auto it = g.trail.find(int(x / kBucket)); it != g.trail.end()) return it->second.percent;
    return pl->m_levelLength > 0.f ? std::clamp(100.0 * x / pl->m_levelLength, 0.0, 100.0) : -1.0;
}

Stat& statOf(StartPosObject* obj) { return g.stats[posKey(obj->getStartPos())]; }

// ---------- 保存 ----------
void saveSpots() {
    if (g.key.empty()) return;
    std::vector<std::string> lines;
    for (auto const& sp : g.spots) {
        auto const& s = sp.snap;
        int flags = (s.mini ? 1 : 0) | (s.flipped ? 2 : 0) | (s.dual ? 4 : 0) | (s.mirror ? 8 : 0) | (s.left ? 16 : 0) | (s.sideways ? 32 : 0) | (s.freeMode ? 64 : 0);
        lines.push_back(fmt::format("{} {} {} {} {} {} {} {} {}", s.pos.x, s.pos.y, s.percent, s.mode, s.speed, flags, s.channel, s.yVel, sp.name));
    }
    Mod::get()->setSavedValue("startpos:" + g.key, lines);
}

void saveStats() {
    if (g.key.empty()) return;
    std::vector<std::string> lines;
    for (auto const& [k, s] : g.stats) {
        if (s.tries > 0) lines.push_back(fmt::format("{} {} {} {}", k, s.tries, s.best, s.passes));
    }
    Mod::get()->setSavedValue("startpos-stats:" + g.key, lines);
    if (std::any_of(g.deaths.begin(), g.deaths.end(), [](int n) { return n > 0; })) {
        Mod::get()->setSavedValue("startpos-deaths:" + g.key, std::vector<int>(g.deaths.begin(), g.deaths.end()));
    }
}

void loadAll(PlayLayer* pl) {
    auto mod = Mod::get();
    for (auto const& line : mod->getSavedValue<std::vector<std::string>>("startpos:" + g.key, {})) {
        std::istringstream in(line);
        Spot sp;
        auto& s = sp.snap;
        float x, y;
        int flags = 0;
        if (!(in >> x >> y >> s.percent >> s.mode >> s.speed >> flags >> s.channel >> s.yVel)) continue;
        s.pos = CCPoint(x, y);
        s.mode = std::clamp(s.mode, 0, 7);
        s.speed = std::clamp(s.speed, 0, 4);
        s.mini = flags & 1;
        s.flipped = flags & 2;
        s.dual = flags & 4;
        s.mirror = flags & 8;
        s.left = flags & 16;
        s.sideways = flags & 32;
        s.freeMode = flags & 64;
        std::getline(in >> std::ws, sp.name);
        sp.obj = makeObject(pl, s);
        if (sp.obj) g.spots.push_back(std::move(sp));
    }
    for (auto const& line : mod->getSavedValue<std::vector<std::string>>("startpos-stats:" + g.key, {})) {
        std::istringstream in(line);
        std::string k;
        Stat st;
        if (in >> k >> st.tries >> st.best >> st.passes) g.stats[k] = st;
    }
    auto deaths = mod->getSavedValue<std::vector<int>>("startpos-deaths:" + g.key, {});
    for (size_t i = 0; i < deaths.size() && i < g.deaths.size(); ++i) g.deaths[i] = deaths[i];
}

// ---------- 画面の表示 ----------
void refreshLabel(PlayLayer* pl, bool flash) {
    auto label = typeinfo_cast<CCLabelBMFont*>(pl->getChildByID("startpos-label"_spr));
    if (!label) {
        label = CCLabelBMFont::create("", "bigFont.fnt");
        label->setID("startpos-label"_spr);
        label->setScale(0.36f);
        label->setPosition({CCDirector::sharedDirector()->getWinSize().width / 2, 34.f});
        pl->addChild(label, 1001);
    }
    label->stopAllActions();
    auto list = sorted(pl);
    int cur = activeIndex(pl, list);
    std::string text;
    if (cur < 0) text = tr("開始位置: レベルの最初", "Start: level start");
    else {
        auto obj = list[cur];
        auto const& st = statOf(obj);
        text = fmt::format("{} {} / {}", tr("開始位置", "Start pos"), cur + 1, list.size());
        if (double p = percentOf(pl, obj); p >= 0) text += fmt::format("  {:.0f}%", p);
        if (auto s = spotOf(obj); s && !s->name.empty()) text += "  " + s->name;
        if (!pl->m_isPlatformer && st.best > 0) text += fmt::format("  {} {}%", tr("ベスト", "Best"), st.best);
        if (setting("startpos-section")) {
            int goal = int(jp::integer("startpos-goal"));
            text += jp::integer("startpos-auto") > 0 ? fmt::format("  {} {} / {}", tr("連続", "Streak"), g.streak, goal)
                                                     : fmt::format("  {} {}", tr("成功", "Passes"), st.passes);
        }
    }
    label->setString(text.c_str());
    bool stay = cur >= 0 && setting("startpos-label");
    label->setOpacity(stay ? 150 : flash ? 255 : 0);
    if (flash) {
        label->setOpacity(255);
        label->runAction(CCSequence::create(CCDelayTime::create(1.2f), CCFadeTo::create(0.4f, stay ? 150 : 0), nullptr));
    }
}

// 進行バーに開始位置の印を出す
void refreshMarkers(PlayLayer* pl) {
    if (!pl->m_progressBar) return;
    if (auto old = pl->m_progressBar->getChildByID("startpos-markers"_spr)) old->removeFromParent();
    if (pl->m_isPlatformer || !setting("startpos-markers") || !setting("startpos-tools")) return;
    auto size = pl->m_progressBar->getContentSize();
    auto node = CCNode::create();
    node->setID("startpos-markers"_spr);
    pl->m_progressBar->addChild(node, 11);
    for (auto obj : sorted(pl)) {
        double p = percentOf(pl, obj);
        if (p < 0) continue;
        bool active = obj == pl->m_startPosObject;
        auto mark = CCLayerColor::create(active ? ccColor4B{120, 255, 140, 255} : ccColor4B{120, 200, 255, 220}, active ? 2.5f : 1.5f, size.height - 2.f);
        mark->setPosition({2.f + (size.width - 4.f) * float(p) / 100.f, 1.f});
        node->addChild(mark);
    }
}

void refreshAll(PlayLayer* pl, bool flash) {
    refreshLabel(pl, flash);
    refreshMarkers(pl);
}

void toast(std::string const& text, bool ok) {
    Notification::create(text, ok ? NotificationIcon::Success : NotificationIcon::Info, 1.5f)->show();
}

// ---------- 切り替え ----------
void switchTo(PlayLayer* pl, StartPosObject* obj) {
    g.streak = obj == pl->m_startPosObject ? g.streak : 0;
    g.passQueued = false;
    g.randomNext = false;
    g.switching = true;
    pl->switchToStartPosObject(obj);
    g.switching = false;
    Mod::get()->setSavedValue<std::string>("startpos-last:" + g.key, obj ? posKey(obj->getStartPos()) : "");
    refreshAll(pl, true);
}

// ポーズ画面を閉じてから切り替える
void switchSafely(StartPosObject* obj) {
    Ref<StartPosObject> keep = obj;
    auto run = [keep] {
        if (auto pl = layer()) switchTo(pl, keep.data());
    };
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    if (auto pause = scene ? scene->getChildByType<PauseLayer>(0) : nullptr) {
        pause->onResume(nullptr);
        Loader::get()->queueInMainThread(run);
    }
    else run();
}

StartPosObject* randomSpot(PlayLayer* pl) {
    auto list = sorted(pl);
    if (list.empty()) return nullptr;
    static std::mt19937 rng{std::random_device{}()};
    if (list.size() > 1) std::erase(list, pl->m_startPosObject);
    return list[std::uniform_int_distribution<size_t>(0, list.size() - 1)(rng)];
}

// 置く。もう近くにあれば置かない
std::string addSpot(PlayLayer* pl, Snap const& s) {
    for (auto obj : sorted(pl)) {
        if (ccpDistance(obj->getStartPos(), s.pos) < kSamePlace) return tr("すぐ近くに、もう開始位置があります", "There is already a start position here");
    }
    auto obj = makeObject(pl, s);
    if (!obj) return tr("開始位置を作れませんでした", "Couldn't create the start position");
    g.spots.push_back({s, "", obj});
    saveSpots();
    return "";
}

// 死ぬ前の様子から、決めた秒数だけ前のものを選ぶ
Snap const* beforeDeath() {
    if (g.lastDeath.empty()) return nullptr;
    double until = g.lastDeath.back().time - double(std::clamp<int64_t>(jp::integer("startpos-before"), 1, 5));
    Snap const* found = &g.lastDeath.front();
    for (auto const& s : g.lastDeath) {
        if (s.time > until) break;
        found = &s;
    }
    return found;
}

// 通った様子のうち、その％以下でいちばん近いもの
Snap const* trailAtPercent(double percent) {
    Snap const* found = nullptr;
    for (auto const& [_, s] : g.trail) {
        if (s.percent <= percent && (!found || s.percent > found->percent)) found = &s;
    }
    return found && percent - found->percent <= 1.5 ? found : nullptr;
}

// ポーズ画面やポップアップが出ていないか
bool playingNow(PlayLayer* pl) {
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    if (!scene || pl->getParent() != scene) return false;
    for (auto child : CCArrayExt<CCNode*>(scene->getChildren())) {
        if (typeinfo_cast<FLAlertLayer*>(child) || typeinfo_cast<PauseLayer*>(child)) return false;
    }
    return true;
}

// 区間の終わり（次の開始位置）に着いたか
bool reachedNext(PlayLayer* pl) {
    auto list = sorted(pl);
    int cur = activeIndex(pl, list);
    if (cur < 0 || cur + 1 >= int(list.size())) return false;
    auto goal = list[cur + 1]->getStartPos();
    auto pos = pl->m_player1->getPosition();
    if (pl->m_isPlatformer || pl->m_player1->m_isGoingLeft) return ccpDistance(pos, goal) < kPassRadius;
    return pos.x >= goal.x;
}

// 区間に成功した: 数えて、決めた回数続けて成功したら次（前）の開始位置へ
void onPass() {
    auto pl = layer();
    if (!pl || !pl->m_startPosObject || pl->m_player1->m_isDead) {
        g.passQueued = false;
        return;
    }
    auto list = sorted(pl);
    int cur = activeIndex(pl, list);
    if (cur < 0) return;
    // チェックポイントが残っていると、そこに戻って同じ区間を抜け続けてしまう
    if (pl->m_isPracticeMode) pl->removeAllCheckpoints();
    ++g.streak;
    ++statOf(list[cur]).passes;
    saveStats();
    auto target = list[cur];
    int mode = int(jp::integer("startpos-auto"));
    if (mode > 0 && g.streak >= int(jp::integer("startpos-goal"))) {
        // 1: 次へ進む / 2: 前へ戻る（後ろの区間から順に練習する）
        int next = mode == 1 ? cur + 1 : cur - 1;
        // 次へ進むときは、終わりの目印にしかならない最後の開始位置では止まる
        if (next >= 0 && next < int(list.size()) - (mode == 1 ? 1 : 0)) {
            target = list[next];
            toast(ja() ? fmt::format("{} 回続けて成功！開始位置 {} へ", g.streak, next + 1) : fmt::format("{} in a row! Moving to {}", g.streak, next + 1), true);
        }
        else {
            toast(tr("すべての区間をクリアしました！", "All sections cleared!"), true);
        }
        g.streak = 0;
    }
    switchTo(pl, target);
}

} // namespace

// ---------- 一覧画面（StartPosPanel.cpp）から使う ----------
namespace sp {

bool usable() { return layer() && layer()->m_player1 && !jpReplayPlaying() && jp::rawFlag("startpos-tools"); }
bool platformer() { return layer() && layer()->m_isPlatformer; }
bool atLevelStart() { return layer() && !layer()->m_startPosObject; }

std::vector<Row> rows() {
    std::vector<Row> out;
    auto pl = layer();
    if (!pl) return out;
    auto list = sorted(pl);
    for (int i = 0; i < int(list.size()); ++i) {
        auto obj = list[i];
        Row r;
        r.index = i;
        r.percent = percentOf(pl, obj);
        r.active = obj == pl->m_startPosObject;
        if (auto s = spotOf(obj)) {
            r.mine = true;
            r.name = s->name;
        }
        if (auto st = obj->m_startSettings) r.info = describe(st->m_startMode, st->m_startSpeed, st->m_startMini, st->m_isFlipped, st->m_startDual);
        auto const& st = statOf(obj);
        r.tries = st.tries;
        r.best = st.best;
        r.passes = st.passes;
        out.push_back(std::move(r));
    }
    return out;
}

void go(int index) {
    if (!usable()) return;
    auto list = sorted(layer());
    if (index >= int(list.size())) return;
    switchSafely(index < 0 ? nullptr : list[index]);
}

// 前・次へ（端の先は「レベルの最初」）
void step(int dir) {
    if (!usable()) return;
    auto list = sorted(layer());
    if (list.empty()) return;
    int n = int(list.size());
    int next = activeIndex(layer(), list) + dir;
    if (next >= n) next = -1;
    if (next < -1) next = n - 1;
    switchSafely(next < 0 ? nullptr : list[next]);
}

void goRandom() {
    if (!usable()) return;
    if (auto obj = randomSpot(layer())) switchSafely(obj);
}

void remove(int index) {
    if (!usable()) return;
    auto pl = layer();
    auto list = sorted(pl);
    if (index < 0 || index >= int(list.size())) return;
    Ref<StartPosObject> obj = list[index];
    if (!spotOf(obj)) return; // レベルにもともとあるものは消さない
    // 使っているものを消すときは、レベルの最初に戻す
    if (pl->m_startPosObject == obj.data()) switchSafely(nullptr);
    if (pl->m_startPosObjects) pl->m_startPosObjects->removeObject(obj);
    g.stats.erase(posKey(obj->getStartPos()));
    std::erase_if(g.spots, [&](Spot const& s) { return s.obj == obj; });
    saveSpots();
    saveStats();
    refreshAll(pl, false);
}

void removeAllMine() {
    if (!usable()) return;
    auto pl = layer();
    if (pl->m_startPosObject && spotOf(pl->m_startPosObject)) switchSafely(nullptr);
    for (auto const& s : g.spots) {
        if (pl->m_startPosObjects) pl->m_startPosObjects->removeObject(s.obj);
        g.stats.erase(posKey(s.snap.pos));
    }
    g.spots.clear();
    saveSpots();
    saveStats();
    refreshAll(pl, false);
}

void rename(int index, std::string const& name) {
    if (!usable()) return;
    auto list = sorted(layer());
    if (index < 0 || index >= int(list.size())) return;
    if (auto s = spotOf(list[index])) {
        s->name = name;
        std::replace(s->name.begin(), s->name.end(), '\n', ' ');
        saveSpots();
        refreshLabel(layer(), false);
    }
}

std::string placeHere() {
    if (!usable()) return tr("プレイ中に使えます", "Use this while playing");
    auto pl = layer();
    if (pl->m_player1->m_isDead) return placeBeforeLastDeath();
    auto why = addSpot(pl, capture(pl));
    refreshAll(pl, false);
    return why;
}

std::string placeBeforeLastDeath() {
    if (!usable()) return tr("プレイ中に使えます", "Use this while playing");
    auto s = beforeDeath();
    if (!s) return tr("まだ死んでいません", "You haven't died yet");
    Snap copy = *s;
    auto why = addSpot(layer(), copy);
    refreshAll(layer(), false);
    return why;
}

int worstPercent() {
    auto it = std::max_element(g.deaths.begin(), g.deaths.end());
    return *it > 0 ? int(it - g.deaths.begin()) : -1;
}

std::string placeBeforeWorst() {
    if (!usable()) return tr("プレイ中に使えます", "Use this while playing");
    int worst = worstPercent();
    if (platformer() || worst < 0) return tr("まだ死んだ記録がありません", "No deaths recorded yet");
    auto at = trailAtPercent(worst + 0.99);
    if (!at) return tr("その場所まで一度進むと置けます", "Reach that spot once first");
    // その場所から、決めた秒数ぶん手前へたどる
    double x = at->pos.x - unitsPerSec(at->speed) * double(std::clamp<int64_t>(jp::integer("startpos-before"), 1, 5));
    Snap const* found = nullptr;
    for (auto const& [_, s] : g.trail) {
        if (s.pos.x > x && found) break;
        found = &s;
    }
    if (!found) return tr("その場所まで一度進むと置けます", "Reach that spot once first");
    Snap copy = *found;
    auto why = addSpot(layer(), copy);
    refreshAll(layer(), false);
    return why;
}

std::string placeAtPercent(double percent) {
    if (!usable()) return tr("プレイ中に使えます", "Use this while playing");
    if (platformer()) return tr("プラットフォーマーでは使えません", "Not available in platformer");
    auto s = trailAtPercent(percent);
    if (!s) return tr("その場所まで一度進むと置けます", "Reach that spot once first");
    Snap copy = *s;
    auto why = addSpot(layer(), copy);
    refreshAll(layer(), false);
    return why;
}

int placeEvery(int percentStep) {
    int count = 0;
    for (int p = percentStep; p < 100; p += percentStep) if (placeAtPercent(p).empty()) ++count;
    return count;
}

} // namespace sp

// ---------- キー ----------
$on_mod(Loaded) {
    KeyboardInputEvent().listen([](KeyboardInputData& data) {
        if (data.action != KeyboardInputData::Action::Press) return ListenerResult::Propagate;
        auto pl = layer();
        if (!pl || !playingNow(pl) || jpReplayPlaying()) return ListenerResult::Propagate;
        auto hit = [&](char const* key, char const* def) {
            auto const& v = jp::text(key);
            auto name = v.empty() ? std::string(def) : v;
            return !name.empty() && jpKeyNameIs(name, data.key);
        };

        bool prev = hit("startpos-prev-key", "Q"), next = hit("startpos-next-key", "E");
        if ((prev || next) && jp::rawFlag("startpos-switcher")) {
            // ほかの MOD の切り替えが ON なら任せる。ただし、自分で置いた開始位置はほかの MOD からは見えないので、あればこちらで切り替える
            if (!setting("startpos-switcher") && g.spots.empty()) return ListenerResult::Propagate;
            if (sorted(pl).empty()) return ListenerResult::Propagate;
            sp::step(next ? 1 : -1);
            return ListenerResult::Stop;
        }
        if (!setting("startpos-tools")) return ListenerResult::Propagate;
        if (hit("startpos-place-key", "F6")) {
            auto why = sp::placeHere();
            toast(why.empty() ? std::string(tr("ここに開始位置を置きました", "Start position placed here")) : why, why.empty());
            return ListenerResult::Stop;
        }
        if (hit("startpos-panel-key", "F7")) {
            jpOpenStartPosPanel();
            return ListenerResult::Stop;
        }
        if (hit("startpos-death-key", "F8")) {
            auto why = sp::placeBeforeLastDeath();
            toast(why.empty() ? std::string(tr("最後に死んだ所の手前に置きました", "Placed before your last death")) : why, why.empty());
            return ListenerResult::Stop;
        }
        if (hit("startpos-first-key", "")) {
            sp::go(-1);
            return ListenerResult::Stop;
        }
        if (hit("startpos-random-key", "")) {
            sp::goRandom();
            return ListenerResult::Stop;
        }
        return ListenerResult::Propagate;
    }).leak();
}

class $modify(StartPosPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        g = Session{};
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        g.key = levelKey(level);
        return true;
    }

    // GD が開始位置を選び終わってから、自分で置いた開始位置を読み込む。
    // 設定が ON なら、前に使っていた開始位置から始める
    void startGame() {
        PlayLayer::startGame();
        if (g.started) return;
        g.started = true;
        if (setting("startpos-tools") && !jpReplayPlaying() && m_player1) loadAll(this);
        refreshMarkers(this);
        if (!setting("startpos-remember") || !sp::usable() || m_startPosObject) return;
        auto last = Mod::get()->getSavedValue<std::string>("startpos-last:" + g.key, "");
        if (last.empty()) return;
        Loader::get()->queueInMainThread([last] {
            auto pl = layer();
            if (!pl || pl->m_startPosObject) return;
            for (auto obj : sorted(pl)) {
                if (posKey(obj->getStartPos()) == last) {
                    switchTo(pl, obj);
                    return;
                }
            }
        });
    }

    void resetLevel() {
        // ランダム: 開始位置から遊んでいて死んだら、次は別の開始位置から
        // （練習モードでチェックポイントを置いていたら、そちらを優先する）
        bool fromCheckpoint = m_isPracticeMode && m_checkpointArray && m_checkpointArray->count() > 0;
        if (g.randomNext && !g.switching && m_startPosObject && !fromCheckpoint) {
            if (auto obj = randomSpot(this)) {
                switchTo(this, obj);
                return;
            }
        }
        g.randomNext = false;
        PlayLayer::resetLevel();
        g.history.clear();
        g.clock = g.sinceSnap = 0.0;
        g.passQueued = false;
        if (m_startPosObject && !fromCheckpoint && !jpReplayPlaying()) {
            ++statOf(m_startPosObject).tries;
            refreshLabel(this, false);
        }
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (!m_player1 || m_player1->m_isDead || !setting("startpos-tools")) return;
        // 通った様子を覚える（Noclip のときは壁の中かもしれないので覚えない）
        g.clock += dt;
        g.sinceSnap += dt;
        if (g.sinceSnap >= 0.03 && !setting("noclip")) {
            g.sinceSnap = 0.0;
            auto s = capture(this);
            if (!m_isPlatformer) g.trail.try_emplace(int(s.pos.x / kBucket), s);
            g.history.push_back(s);
            while (g.history.size() > 1 && s.time - g.history.front().time > kHistorySec) g.history.pop_front();
        }
        // 区間練習: 次の開始位置まで来たら、いまの開始位置に戻る
        if (m_startPosObject && !g.passQueued && !jpReplayPlaying() && setting("startpos-section") && reachedNext(this)) {
            g.passQueued = true;
            Loader::get()->queueInMainThread([] { onPass(); });
        }
    }

    void destroyPlayer(PlayerObject* player, GameObject* obj) {
        bool wasDead = m_playerDied;
        PlayLayer::destroyPlayer(player, obj);
        if (wasDead || !m_playerDied || jpReplayPlaying() || !setting("startpos-tools")) return;
        g.lastDeath = g.history;
        g.streak = 0;
        if (!m_isPlatformer) {
            int pct = std::clamp(int(this->getCurrentPercent()), 0, 100);
            ++g.deaths[size_t(pct)];
            if (m_startPosObject) {
                auto& st = statOf(m_startPosObject);
                st.best = std::max(st.best, pct);
            }
        }
        g.randomNext = m_startPosObject && setting("startpos-random");
        saveStats();
    }

    void levelComplete() {
        PlayLayer::levelComplete();
        if (m_startPosObject && !m_isPlatformer && !jpReplayPlaying()) {
            statOf(m_startPosObject).best = 100;
            saveStats();
        }
    }

    void onQuit() {
        saveStats();
        PlayLayer::onQuit();
        g = Session{};
    }

    void loadFromCheckpoint(CheckpointObject* cp) {
        PlayLayer::loadFromCheckpoint(cp);
        if (!setting("checkpoint-input-fix")) return;
        // 実際には押していないのに、押しっぱなしの状態で再開しないようにする
        if (m_player1 && !jpIsJumpHeld(true)) m_player1->releaseButton(PlayerButton::Jump);
        if (m_player2 && !jpIsJumpHeld(false)) m_player2->releaseButton(PlayerButton::Jump);
    }
};

class $modify(StartPosPauseLayer, PauseLayer) {
    struct Fields {
        StartPosObject* queued = nullptr; // ポーズを開いたとき、GD の一覧で選ばれていたもの（比べるだけ）
        bool known = false;
    };

    void customSetup() {
        PauseLayer::customSetup();
        m_fields->queued = this->getQueuedStartPos();
        m_fields->known = true;
        if (!sp::usable()) return;
        // 左上の K++ の下に「開始位置」ボタン
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("startpos-menu"_spr);
        menu->setPosition({0, 0});
        auto spr = ButtonSprite::create(tr("開始位置", "StartPos"), "goldFont.fnt", "GJ_button_02.png", 0.8f);
        spr->setScale(0.42f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(StartPosPauseLayer::onStartPos));
        btn->setPosition({74.f, win.height - 22.f});
        menu->addChild(btn);
        this->addChild(menu, 10);
    }

    void onStartPos(CCObject*) { jpOpenStartPosPanel(); }

    // GD は再開するとき、自分の一覧で選ばれているものと違う開始位置を外してしまう。
    // ポーズ画面で選び直していなければ、いまの開始位置のまま再開する
    void onResume(CCObject* sender) {
        auto pl = layer();
        auto now = pl ? pl->m_startPosObject : nullptr;
        auto queued = this->getQueuedStartPos();
        if (!pl || !m_fields->known || queued != m_fields->queued || queued == now) {
            PauseLayer::onResume(sender);
            return;
        }
        pl->m_startPosObject = queued; // 比べる値だけを合わせる（すぐ戻す）
        PauseLayer::onResume(sender);
        if (layer() == pl) pl->m_startPosObject = now;
    }
};
