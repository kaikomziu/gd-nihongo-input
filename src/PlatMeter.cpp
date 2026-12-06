// プラットフォーマーの速さメーターとジャンプの記録（右下に出す）
//
// 8. 速さ: 位置の変化から、横と縦の速さを「ブロック/秒」で出す（1 ブロック = 30）
// 9. ジャンプ: 地面から離れてから着地するまでの、いちばん高く上がった高さ（ブロック）と空中にいた時間
#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include "Cfg.hpp"

using namespace geode::prelude;

namespace {

bool ja() { return jp::flag("translate"); }

class PlatMeter : public CCNode {
    CCLabelBMFont* m_speed = nullptr;
    CCLabelBMFont* m_jump = nullptr;
    CCPoint m_lastPos{};
    bool m_hasLast = false;
    float m_acc = 0.f;
    CCPoint m_accStart{};
    // ジャンプ
    bool m_inAir = false;
    float m_startY = 0.f, m_maxY = 0.f, m_airTime = 0.f;

public:
    static PlatMeter* create() {
        auto ret = new PlatMeter();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool init() override {
        if (!CCNode::init()) return false;
        this->setID("plat-meter"_spr);
        auto win = CCDirector::sharedDirector()->getWinSize();
        m_speed = CCLabelBMFont::create("", "bigFont.fnt");
        m_speed->setScale(0.3f);
        m_speed->setAnchorPoint({1.f, 0.f});
        m_speed->setOpacity(210);
        m_speed->setPosition({win.width - 8.f, 22.f});
        this->addChild(m_speed);
        m_jump = CCLabelBMFont::create("", "bigFont.fnt");
        m_jump->setScale(0.26f);
        m_jump->setAnchorPoint({1.f, 0.f});
        m_jump->setOpacity(190);
        m_jump->setPosition({win.width - 8.f, 8.f});
        this->addChild(m_jump);
        this->scheduleUpdate();
        return true;
    }

    void update(float dt) override {
        auto pl = PlayLayer::get();
        bool showSpeed = jp::flag("plat-speed"), showJump = jp::flag("plat-jump");
        m_speed->setVisible(showSpeed);
        m_jump->setVisible(showJump);
        if (!pl || !pl->m_player1 || pl->m_isPaused || (!showSpeed && !showJump)) return;
        auto p = pl->m_player1;
        auto pos = p->getPosition();

        // 速さは 0.15 秒ごとにならして出す（毎フレームだと数字がちらつく）
        if (showSpeed) {
            if (!m_hasLast) {
                m_accStart = pos;
                m_acc = 0.f;
                m_hasLast = true;
            }
            m_acc += dt;
            if (m_acc >= 0.15f) {
                float vx = (pos.x - m_accStart.x) / m_acc / 30.f;
                float vy = (pos.y - m_accStart.y) / m_acc / 30.f;
                // 逆さのときは見た目の上下に合わせる
                if (p->m_isUpsideDown) vy = -vy;
                auto text = ja() ? fmt::format("横 {:+.1f}   縦 {:+.1f}  ブロック/秒", vx, vy)
                                 : fmt::format("X {:+.1f}   Y {:+.1f}  blocks/s", vx, vy);
                m_speed->setString(text.c_str());
                m_accStart = pos;
                m_acc = 0.f;
            }
        }

        // ジャンプ: 地面から離れる → いちばん高いところを覚える → 着地で記録
        if (showJump && !p->m_isDead) {
            float y = p->m_isUpsideDown ? -pos.y : pos.y;
            if (!p->m_isOnGround) {
                if (!m_inAir) {
                    m_inAir = true;
                    m_startY = m_maxY = y;
                    m_airTime = 0.f;
                }
                m_maxY = std::max(m_maxY, y);
                m_airTime += dt;
            }
            else if (m_inAir) {
                m_inAir = false;
                float height = (m_maxY - m_startY) / 30.f;
                if (m_airTime > 0.05f) {
                    auto text = ja() ? fmt::format("前のジャンプ  高さ {:.2f} ブロック   空中 {:.2f} 秒", height, m_airTime)
                                     : fmt::format("Last jump  height {:.2f} blocks   air {:.2f}s", height, m_airTime);
                    m_jump->setString(text.c_str());
                }
            }
        }
        m_lastPos = pos;
    }
};

} // namespace

class $modify(PMPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        if (m_isPlatformer) {
            if (auto m = PlatMeter::create()) this->addChild(m, 1000);
        }
        return true;
    }
};
