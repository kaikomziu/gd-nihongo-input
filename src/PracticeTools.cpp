// スマートスタートポジション、練習モードの一発クリア、Noclip（壁抜け）
//
// スマートスタートポジションと一発クリアは QOLMOD（TheSillyDoggo 作）にある機能をアイデア元にしている。
// QOLMOD のコードは使わず、この MOD 用に一から書いた。
//
// Noclip は死なないようにする機能。使った挑戦は、クリアしても記録に残さない（練習クリア扱い）。
#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <algorithm>
#include <vector>

using namespace geode::prelude;

// スピードハックが効いているか（Extras.cpp）・リプレイを再生中か（Replay.cpp）
bool jpSpeedhackActive();
bool jpReplayPlaying();

namespace {

// 開始位置より前（左）にある、決まった種類のポータルのうち一番近いもの
struct Marker {
    double x;
    int id;
};

int const* lastBefore(std::vector<Marker> const& list, double x) {
    int const* found = nullptr;
    for (auto const& m : list) {
        if (m.x >= x) break;
        found = &m.id;
    }
    return found;
}

// ポータルの ID → ゲームモード（0 キューブ, 1 シップ, 2 ボール, 3 UFO, 4 ウェーブ, 5 ロボット, 6 スパイダー, 7 スイング）
int modeFor(int id) {
    switch (id) {
        case 13: return 1;
        case 47: return 2;
        case 111: return 3;
        case 660: return 4;
        case 745: return 5;
        case 1331: return 6;
        case 1933: return 7;
        default: return 0; // 12 = キューブ
    }
}

// スピードポータルの ID → 速さ
Speed speedFor(int id) {
    switch (id) {
        case 200: return Speed::Slow;
        case 202: return Speed::Fast;
        case 203: return Speed::Faster;
        case 1334: return Speed::Fastest;
        default: return Speed::Normal; // 201
    }
}

bool isMode(int id) { return id == 12 || id == 13 || id == 47 || id == 111 || id == 660 || id == 745 || id == 1331 || id == 1933; }
bool isSpeed(int id) { return id == 200 || id == 201 || id == 202 || id == 203 || id == 1334; }
bool isSize(int id) { return id == 99 || id == 101; }
bool isDual(int id) { return id == 286 || id == 287; }
bool isMirror(int id) { return id == 45 || id == 46; }
bool isGravity(int id) { return id == 10 || id == 11 || id == 2926; }

} // namespace

class $modify(PTPlayLayer, PlayLayer) {
    struct Fields {
        std::vector<Marker> modes, speeds, sizes, duals, mirrors, gravity;
        std::vector<StartPosObject*> startPositions;
        bool clean = true;  // 今の挑戦は 0% から、チェックポイントを使わずに続いているか
        bool noclipUsed = false; // 今の挑戦で Noclip が死亡を止めたか
    };

    // ---------- スマートスタートポジション ----------
    void addObject(GameObject* obj) {
        PlayLayer::addObject(obj);
        if (!obj) return;
        auto f = m_fields.self();
        int id = obj->m_objectID;
        // 開始位置は ID 31（全オブジェクトに型判定をかけると重いので ID で先に絞る）
        if (id == 31) {
            if (auto sp = typeinfo_cast<StartPosObject*>(obj)) f->startPositions.push_back(sp);
            return;
        }
        Marker m{obj->m_positionX, id};
        if (isMode(id)) f->modes.push_back(m);
        else if (isSpeed(id)) f->speeds.push_back(m);
        else if (isSize(id)) f->sizes.push_back(m);
        else if (isDual(id)) f->duals.push_back(m);
        else if (isMirror(id)) f->mirrors.push_back(m);
        else if (isGravity(id)) f->gravity.push_back(m);
    }

    void createObjectsFromSetupFinished() {
        PlayLayer::createObjectsFromSetupFinished();
        if (!Mod::get()->getSettingValue<bool>("smart-startpos")) return;

        auto f = m_fields.self();
        for (auto* list : {&f->modes, &f->speeds, &f->sizes, &f->duals, &f->mirrors, &f->gravity}) {
            std::stable_sort(list->begin(), list->end(), [](Marker const& a, Marker const& b) { return a.x < b.x; });
        }

        for (auto sp : f->startPositions) {
            auto s = sp ? sp->m_startSettings : nullptr;
            if (!s) continue;
            double x = sp->m_positionX;

            if (auto id = lastBefore(f->modes, x)) s->m_startMode = modeFor(*id);
            if (auto id = lastBefore(f->speeds, x)) s->m_startSpeed = speedFor(*id);
            if (auto id = lastBefore(f->sizes, x)) s->m_startMini = *id == 101;
            if (auto id = lastBefore(f->duals, x)) s->m_startDual = *id == 286;
            if (auto id = lastBefore(f->mirrors, x)) s->m_mirrorMode = *id == 45;

            // 重力: 青(10)=普通、黄(11)=逆さ、緑(2926)=反転、を順にたどる
            bool any = false, flipped = false;
            for (auto const& m : f->gravity) {
                if (m.x >= x) break;
                any = true;
                if (m.id == 10) flipped = false;
                else if (m.id == 11) flipped = true;
                else flipped = !flipped;
            }
            if (any) s->m_isFlipped = flipped;
        }
    }

    // ---------- 練習モードの一発クリア ----------
    void resetLevel() {
        // やり直しのたびに「きれいな挑戦」から始める。チェックポイントから再開したら下で取り消す
        m_fields->clean = true;
        m_fields->noclipUsed = false;
        PlayLayer::resetLevel();
        if (m_isTestMode) m_fields->clean = false; // 開始位置からのプレイは対象外
    }

    void loadFromCheckpoint(CheckpointObject* cp) {
        m_fields->clean = false;
        PlayLayer::loadFromCheckpoint(cp);
    }

    // スピードハックを使ったら、その挑戦は記録しない
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (jpSpeedhackActive() || jpReplayPlaying()) m_fields->noclipUsed = true;
    }

    // ---------- Noclip（壁抜け） ----------
    void destroyPlayer(PlayerObject* player, GameObject* obj) {
        // GD の不正検出用のトゲだけは本来どおりにする
        if (Mod::get()->getSettingValue<bool>("noclip") && obj != m_anticheatSpike) {
            m_fields->noclipUsed = true;
            return;
        }
        PlayLayer::destroyPlayer(player, obj);
    }

    void levelComplete() {
        if (m_fields->noclipUsed) {
            // Noclip を使った挑戦は記録に残さない（練習クリアとして終える）
            m_isPracticeMode = true;
            log::info("Noclip かスピードハックを使ったので、このクリアは記録しません");
            PlayLayer::levelComplete();
            return;
        }
        bool promote = m_isPracticeMode && !m_isTestMode && m_fields->clean
            && Mod::get()->getSettingValue<bool>("practice-complete");
        if (promote) {
            // 0% からチェックポイントを使わずに一回でクリアした → 通常のクリアとして扱う
            m_isPracticeMode = false;
            if (m_uiLayer) m_uiLayer->toggleCheckpointsMenu(false);
            log::info("練習モードの一発クリアを通常クリアとして扱います");
        }
        PlayLayer::levelComplete();
    }
};
