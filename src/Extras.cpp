// スピードハック・トレイル表示・アイコンハック
//
// スピードハック: ゲーム全体の進む速さを変える（音の速さも合わせる）。
//   1 倍以外で遊んだ挑戦は、Noclip と同じく記録に残さない（PracticeTools.cpp）。
// トレイル表示: プレイヤーの軌跡を常に出す。
// アイコンハック: まだ手に入れていないアイコン・色も選べるようにする（自分の画面での見た目だけ）。
#include <Geode/Geode.hpp>

#include "Cfg.hpp"
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/GameManager.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/fmod/fmod.hpp>

#include <cmath>

using namespace geode::prelude;

namespace {

bool setting(char const* key) { return jp::flag(key); }

float speedValue() {
    if (!setting("speedhack")) return 1.f;
    return float(std::clamp(jp::num("speed"), 0.1, 3.0));
}

float g_appliedPitch = 1.f;

// 音の速さをゲームの速さに合わせる
void applyPitch(float speed) {
    if (std::abs(speed - g_appliedPitch) < 0.0001f) return;
    auto engine = FMODAudioEngine::sharedEngine();
    if (!engine || !engine->m_globalChannel) return;
    engine->m_globalChannel->setPitch(speed);
    g_appliedPitch = speed;
}

} // namespace

// スピードハックが効いているか（記録しない判定・「記録されません」表示で使う）
bool jpSpeedhackActive() {
    return std::abs(speedValue() - 1.f) > 0.001f;
}

float jpExportSpeed(); // VideoExport.cpp: mp4 の書き出し中の倍速
float jpReplayViewSpeed(); // ReplayViewer.cpp: リプレイを見ているときの速さ（一時停止は 0、位置を飛ばすときは速く）

class $modify(EXScheduler, CCScheduler) {
    void update(float dt) {
        float speed = speedValue() * jpExportSpeed() * jpReplayViewSpeed();
        applyPitch(speed > 0.f ? speed : 1.f); // 一時停止（0）のときは音のほうを止めるので、高さは変えない
        CCScheduler::update(dt * speed);
    }
};

class $modify(EXPlayLayer, PlayLayer) {
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (!setting("always-trail")) return;
        for (auto player : {m_player1, m_player2}) {
            if (!player || !player->m_regularTrail || !player->isVisible()) continue;
            player->m_regularTrail->setVisible(true);
            player->m_regularTrail->resumeStroke();
        }
    }
};

class $modify(EXGameManager, GameManager) {
    bool isIconUnlocked(int id, IconType type) {
        if (setting("icon-hack")) return true;
        return GameManager::isIconUnlocked(id, type);
    }

    bool isColorUnlocked(int id, UnlockType type) {
        if (setting("icon-hack")) return true;
        return GameManager::isColorUnlocked(id, type);
    }
};
