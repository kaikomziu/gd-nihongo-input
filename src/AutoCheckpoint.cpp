// チェックポイントの自動配置（プラットフォーマーの練習モード）
//
// 練習モードで地面にいるとき、決めた秒数（plat-autocp-sec）ごとにチェックポイントを置く。
// 置くのは GD の「チェックポイントを置こうとする」フラグ（m_tryPlaceCheckpoint）を立てるだけなので、
// 置けるかどうかは GD が判断する。止まっているときに増えすぎないよう、前の自動チェックポイントから
// 3 ブロック以上動いたときだけ置く。
#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include "Cfg.hpp"

using namespace geode::prelude;

namespace {

class AutoCheckpoint : public CCNode {
    float m_elapsed = 0.f;
    CCPoint m_lastPos{};
    bool m_hasLast = false;

public:
    static AutoCheckpoint* create() {
        auto ret = new AutoCheckpoint();
        if (ret->init()) {
            ret->autorelease();
            ret->setID("auto-checkpoint"_spr);
            ret->scheduleUpdate();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    void update(float dt) override {
        auto pl = PlayLayer::get();
        if (!pl || !jp::flag("plat-autocp") || !pl->m_isPracticeMode || pl->m_isPaused) {
            m_elapsed = 0.f;
            return;
        }
        auto p = pl->m_player1;
        if (!p || p->m_isDead) return;
        m_elapsed += dt;
        float interval = float(std::clamp<int64_t>(jp::integer("plat-autocp-sec"), 1, 10));
        if (m_elapsed < interval || !p->m_isOnGround) return;
        auto pos = p->getPosition();
        if (m_hasLast) {
            float dx = pos.x - m_lastPos.x, dy = pos.y - m_lastPos.y;
            if (dx * dx + dy * dy < 90.f * 90.f) return; // 3 ブロック動いていない
        }
        pl->m_tryPlaceCheckpoint = true;
        m_lastPos = pos;
        m_hasLast = true;
        m_elapsed = 0.f;
    }
};

} // namespace

class $modify(ACPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        if (m_isPlatformer) {
            if (auto a = AutoCheckpoint::create()) this->addChild(a);
        }
        return true;
    }
};
