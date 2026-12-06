// プラットフォーマーの操作
//
// 5. 左右の同時押しの扱い（設定 plat-socd）
//    0: GD のまま / 1: 後から押したほうを優先 / 2: 両方押したら止まる / 3: 先に押したほうを優先
//    押しているキー（実際）から「ゲームに渡す左右」を決め、変わったぶんだけゲームに渡す。
// 6. キーの割り当て（設定 plat-left-key / plat-right-key / plat-jump-key、空なら使わない）
//    決めたキーを押すと、左・右・ジャンプとしてゲームに送る（GD のもとのキーもそのまま使える）。
#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/utils/Keyboard.hpp>

#include "Cfg.hpp"

using namespace geode::prelude;

bool jpKeyNameIs(std::string const& name, enumKeyCodes key); // Menu.cpp
bool jpReplayPlaying();                                      // Replay.cpp

namespace {

// [プレイヤー][0=左 1=右]
bool g_held[2][2] = {};      // 実際に押しているか
bool g_sent[2][2] = {};      // ゲームに「押している」と渡しているか
int g_order[2][2] = {};      // 押した順番（大きいほど新しい）
int g_counter = 0;
bool g_forwarding = false;   // 自分でゲームに渡しているところ

void resetState() {
    for (auto& p : g_held) p[0] = p[1] = false;
    for (auto& p : g_sent) p[0] = p[1] = false;
    for (auto& p : g_order) p[0] = p[1] = 0;
}

} // namespace

class $modify(PIBaseLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        int mode = int(jp::integer("plat-socd"));
        auto pl = PlayLayer::get();
        bool target = pl == static_cast<GJBaseGameLayer*>(this) && pl->m_isPlatformer;
        if (g_forwarding || mode <= 0 || !target || (button != 2 && button != 3) || jpReplayPlaying()) {
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }
        int p = isPlayer1 ? 0 : 1;
        int side = button == 2 ? 0 : 1;
        if (down && !g_held[p][side]) g_order[p][side] = ++g_counter;
        g_held[p][side] = down;

        // ゲームに渡す左右を決める
        bool want[2] = {g_held[p][0], g_held[p][1]};
        if (want[0] && want[1]) {
            bool leftNewer = g_order[p][0] > g_order[p][1];
            if (mode == 1) want[leftNewer ? 1 : 0] = false;      // 後から押したほう
            else if (mode == 2) want[0] = want[1] = false;       // 止まる
            else want[leftNewer ? 0 : 1] = false;                // 先に押したほう
        }
        // 変わったぶんだけ渡す（離すほうを先に）
        for (bool pass : {false, true}) {
            for (int s = 0; s < 2; ++s) {
                if (want[s] == g_sent[p][s] || want[s] != pass) continue;
                g_sent[p][s] = want[s];
                g_forwarding = true;
                GJBaseGameLayer::handleButton(want[s], s == 0 ? 2 : 3, isPlayer1);
                g_forwarding = false;
            }
        }
    }
};

class $modify(PIPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        resetState();
        return PlayLayer::init(level, dontCreateObjects);
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        // GD は挑戦のやり直しで入力を離すので、こちらも合わせる（押しっぱなしは次に押したときに戻る）
        for (auto& p : g_sent) p[0] = p[1] = false;
    }
};

$on_mod(Loaded) {
    KeyboardInputEvent().listen([](KeyboardInputData& data) {
        auto pl = PlayLayer::get();
        if (!pl || !pl->m_isPlatformer || pl->m_isPaused) return ListenerResult::Propagate;
        auto name = [](char const* key) { return jp::text(key); };
        int button = 0;
        auto left = name("plat-left-key"), right = name("plat-right-key"), jump = name("plat-jump-key");
        if (!left.empty() && jpKeyNameIs(left, data.key)) button = 2;
        else if (!right.empty() && jpKeyNameIs(right, data.key)) button = 3;
        else if (!jump.empty() && jpKeyNameIs(jump, data.key)) button = 1;
        if (button == 0) return ListenerResult::Propagate;
        if (data.action == KeyboardInputData::Action::Repeat) return ListenerResult::Stop;
        bool down = data.action == KeyboardInputData::Action::Press;
        pl->queueButton(button, down, false, 0.0);
        return ListenerResult::Stop;
    });
}
