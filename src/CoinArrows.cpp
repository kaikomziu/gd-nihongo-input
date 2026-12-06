// 取っていないコインの方向（プラットフォーマー）
//
// レベルの中のコイン（シークレットコイン 142・ユーザーコイン 1329）のうち、まだ取っていないもので
// 画面の外にあるものを、画面の端に矢印と距離（ブロック）で出す。
// 取ったかどうか: destroyObject で消えたもの（GD は画面の外のものを見えなくするので、見えるかどうかでは判定しない）。
#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <unordered_set>

#include "Cfg.hpp"

using namespace geode::prelude;

namespace {

std::vector<Ref<GameObject>> g_coins;
std::unordered_set<GameObject*> g_taken;

bool isCoin(GameObject* obj) { return obj && (obj->m_objectID == 142 || obj->m_objectID == 1329); }

class CoinArrows : public CCNode {
    CCDrawNode* m_draw = nullptr;
    std::vector<CCLabelBMFont*> m_labels;

public:
    static CoinArrows* create() {
        auto ret = new CoinArrows();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool init() override {
        if (!CCNode::init()) return false;
        this->setID("coin-arrows"_spr);
        m_draw = CCDrawNode::create();
        this->addChild(m_draw);
        for (int i = 0; i < 6; ++i) {
            auto l = CCLabelBMFont::create("", "bigFont.fnt");
            l->setScale(0.25f);
            l->setVisible(false);
            this->addChild(l);
            m_labels.push_back(l);
        }
        this->scheduleUpdate();
        return true;
    }

    void update(float) override {
        m_draw->clear();
        for (auto l : m_labels) l->setVisible(false);
        auto pl = PlayLayer::get();
        if (!pl || !jp::flag("plat-coins") || !pl->m_objectLayer || !pl->m_player1) return;
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto toWorld = pl->m_objectLayer->nodeToWorldTransform();
        auto playerWorld = CCPointApplyAffineTransform(pl->m_player1->getPosition(), toWorld);
        CCPoint center = win / 2;
        float margin = 22.f;
        size_t used = 0;

        for (auto const& coin : g_coins) {
            if (g_taken.contains(coin.data())) continue;
            auto w = CCPointApplyAffineTransform(coin->getPosition(), toWorld);
            bool onScreen = w.x >= 0 && w.x <= win.width && w.y >= 0 && w.y <= win.height;
            if (onScreen) continue;
            // 画面の真ん中からコインへの向きで、画面の端の位置を決める
            CCPoint dir = w - center;
            float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
            if (len < 1.f) continue;
            dir = dir / len;
            float tx = std::abs(dir.x) > 0.0001f ? (win.width / 2 - margin) / std::abs(dir.x) : 1e9f;
            float ty = std::abs(dir.y) > 0.0001f ? (win.height / 2 - margin) / std::abs(dir.y) : 1e9f;
            CCPoint tip = center + dir * std::min(tx, ty);
            // 矢印（三角）
            CCPoint side{-dir.y, dir.x};
            CCPoint verts[3] = {tip + dir * 9.f, tip + side * 6.f - dir * 3.f, tip - side * 6.f - dir * 3.f};
            ccColor4F gold{1.f, 0.84f, 0.27f, 0.95f};
            m_draw->drawPolygon(verts, 3, gold, 1.f, {0, 0, 0, 0.6f});
            // 距離（プレイヤーから、ブロック）
            if (used < m_labels.size()) {
                CCPoint d = w - playerWorld;
                float blocks = std::sqrt(d.x * d.x + d.y * d.y) / (30.f * pl->m_objectLayer->getScale());
                auto l = m_labels[used++];
                l->setString(fmt::format("{}", int(std::round(blocks))).c_str());
                l->setPosition(tip - dir * 12.f);
                l->setVisible(true);
            }
        }
    }
};

} // namespace

class $modify(CAPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        g_coins.clear();
        g_taken.clear();
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        if (m_isPlatformer && m_objects) {
            for (auto obj : CCArrayExt<GameObject*>(m_objects)) {
                if (isCoin(obj)) g_coins.push_back(obj);
            }
            if (!g_coins.empty()) {
                if (auto a = CoinArrows::create()) this->addChild(a, 1000);
            }
        }
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        // 最初からやり直したときだけ、コインは戻る（チェックポイントからの再開では取ったまま）
        if (!m_checkpointArray || m_checkpointArray->count() == 0) g_taken.clear();
    }

    void onQuit() {
        g_coins.clear();
        g_taken.clear();
        PlayLayer::onQuit();
    }
};

class $modify(CABaseLayer, GJBaseGameLayer) {
    void destroyObject(GameObject* obj) {
        if (isCoin(obj)) g_taken.insert(obj);
        GJBaseGameLayer::destroyObject(obj);
    }
};
