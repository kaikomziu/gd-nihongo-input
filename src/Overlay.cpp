// プレイ中の表示と死亡まわり
//   FPS 表示 / 押しているキーの表示 / 「記録されません」表示
//   ベストの位置の線 / 死んだ位置の表示 / すぐリスポーン / 死亡エフェクト削除
#include <Geode/Geode.hpp>

#include "Cfg.hpp"
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>

using namespace geode::prelude;

// スピードハックが効いているか（Extras.cpp）・リプレイを再生中か（Replay.cpp）
bool jpSpeedhackActive();
bool jpReplayPlaying();

namespace {

bool setting(char const* key) { return jp::flag(key); }
bool ja() { return jp::flag("translate"); }

constexpr int kRespawnTag = 0x10; // GD が死亡後のリセット予約に使うタグ

// 押しているキー（P1）
bool g_keyJump = false, g_keyLeft = false, g_keyRight = false;
bool g_keyJump2 = false; // P2 のジャンプ

// 画面の上に重ねる表示（FPS・キー・記録されません）
class Overlay : public CCNode {
    CCLabelBMFont* m_fps = nullptr;
    CCLabelBMFont* m_safe = nullptr;
    CCNode* m_keys = nullptr;
    CCLayerColor* m_keyBg[3] = {};
    float m_acc = 0.f;
    int m_frames = 0;

public:
    static Overlay* create() {
        auto ret = new Overlay();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool init() override {
        if (!CCNode::init()) return false;
        auto win = CCDirector::sharedDirector()->getWinSize();
        this->setID("overlay"_spr);

        // FPS（左上）
        m_fps = CCLabelBMFont::create("FPS", "bigFont.fnt");
        m_fps->setAnchorPoint({0.f, 1.f});
        m_fps->setScale(0.35f);
        m_fps->setOpacity(200);
        m_fps->setPosition({6.f, win.height - 4.f});
        this->addChild(m_fps);

        // 記録されません（上の中央）
        m_safe = CCLabelBMFont::create(ja() ? "記録されません" : "Not recorded", "bigFont.fnt");
        m_safe->setScale(0.32f);
        m_safe->setColor({255, 110, 110});
        m_safe->setOpacity(210);
        m_safe->setPosition({win.width / 2, win.height - 30.f});
        this->addChild(m_safe);

        // キー表示（左下）: ← クリック →
        m_keys = CCNode::create();
        m_keys->setPosition({8.f, 8.f});
        this->addChild(m_keys);
        char const* names[3] = {"<", ja() ? "クリック" : "Click", ">"};
        float widths[3] = {20.f, 56.f, 20.f};
        float x = 0.f;
        for (int i : {0, 1, 2}) {
            auto bg = CCLayerColor::create({0, 0, 0, 120}, widths[i], 20.f);
            bg->setPosition({x, 0.f});
            m_keys->addChild(bg);
            m_keyBg[i] = bg;
            auto l = CCLabelBMFont::create(names[i], "bigFont.fnt");
            l->setScale(0.3f);
            l->setPosition({x + widths[i] / 2, 10.f});
            m_keys->addChild(l);
            x += widths[i] + 3.f;
        }

        this->refresh();
        this->scheduleUpdate();
        return true;
    }

    void refresh() {
        m_fps->setVisible(setting("show-fps"));
        m_keys->setVisible(setting("show-keys"));
        m_safe->setVisible(setting("noclip") || jpSpeedhackActive() || jpReplayPlaying());
    }

    float m_refreshAcc = 0.f;

    void update(float dt) override {
        // 表示の ON/OFF の確認は 0.25 秒ごと（毎フレームはしない）
        m_refreshAcc += dt;
        if (m_refreshAcc >= 0.25f) {
            m_refreshAcc = 0.f;
            this->refresh();
        }
        if (m_fps->isVisible()) {
            m_acc += dt;
            ++m_frames;
            if (m_acc >= 0.5f) {
                m_fps->setString(fmt::format("{} FPS", int(m_frames / m_acc + 0.5f)).c_str());
                m_acc = 0.f;
                m_frames = 0;
            }
        }
        if (m_keys->isVisible()) {
            bool on[3] = {g_keyLeft, g_keyJump, g_keyRight};
            for (int i : {0, 1, 2}) {
                m_keyBg[i]->setColor(on[i] ? ccColor3B{255, 120, 170} : ccColor3B{0, 0, 0});
                m_keyBg[i]->setOpacity(on[i] ? 220 : 120);
            }
        }
    }
};

} // namespace

class $modify(OVPlayLayer, PlayLayer) {
    struct Fields {
        CCLayerColor* bestMarker = nullptr;
        std::vector<CCPoint> deaths; // このレベルで死んだ位置
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        g_keyJump = g_keyLeft = g_keyRight = g_keyJump2 = false;
        if (auto ov = Overlay::create()) this->addChild(ov, 1000);
        this->updateBestMarker();
        return true;
    }

    // 進行バーの上に、自己ベストの位置の線を出す
    void updateBestMarker() {
        auto f = m_fields.self();
        if (!m_progressBar || !m_level || m_isPlatformer) return;
        if (!setting("best-marker")) {
            if (f->bestMarker) f->bestMarker->setVisible(false);
            return;
        }
        int best = m_isPracticeMode ? m_level->m_practicePercent : m_level->m_normalPercent.value();
        auto size = m_progressBar->getContentSize();
        if (!f->bestMarker) {
            f->bestMarker = CCLayerColor::create({255, 214, 70, 255}, 1.5f, size.height - 4.f);
            m_progressBar->addChild(f->bestMarker, 10);
        }
        f->bestMarker->setVisible(best > 0 && best < 100);
        f->bestMarker->setPosition({2.f + (size.width - 4.f) * best / 100.f, 2.f});
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        this->updateBestMarker();
    }

    void destroyPlayer(PlayerObject* player, GameObject* obj) {
        bool wasDead = m_playerDied;
        PlayLayer::destroyPlayer(player, obj);
        if (wasDead || !m_playerDied) return; // Noclip などで死ななかった

        // 死んだ位置に印を置く
        if (setting("death-markers") && player && m_objectLayer) {
            auto pos = player->getPosition();
            auto f = m_fields.self();
            f->deaths.push_back(pos);
            if (f->deaths.size() <= 200) {
                auto mark = CCLabelBMFont::create("x", "bigFont.fnt");
                mark->setScale(0.6f);
                mark->setColor({255, 70, 70});
                mark->setOpacity(170);
                mark->setPosition(pos);
                m_objectLayer->addChild(mark, 9999);
            }
        }

        // すぐリスポーン: GD のリセット予約を短い待ち時間に入れ替える
        if (setting("instant-respawn") && this->getActionByTag(kRespawnTag)) {
            this->stopActionByTag(kRespawnTag);
            auto seq = CCSequence::create(
                CCDelayTime::create(0.05f),
                CCCallFunc::create(this, callfunc_selector(PlayLayer::delayedResetLevel)),
                nullptr
            );
            seq->setTag(kRespawnTag);
            this->runAction(seq);
        }
    }
};

// 押しているジャンプボタン（StartPos.cpp のチェックポイントのリセットで使う）
bool jpIsJumpHeld(bool player1) { return player1 ? g_keyJump : g_keyJump2; }

// 押しているキーを覚える
class $modify(OVBaseLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        if (!isPlayer1) {
            if (button == 1) g_keyJump2 = down;
            return;
        }
        if (button == 1) g_keyJump = down;
        else if (button == 2) g_keyLeft = down;
        else if (button == 3) g_keyRight = down;
    }
};

// 死亡エフェクトを出さない（アイコンは消すだけ）
class $modify(OVPlayerObject, PlayerObject) {
    void playDeathEffect() {
        if (setting("no-death-effect") && PlayLayer::get()) {
            this->setVisible(false);
            return;
        }
        PlayerObject::playDeathEffect();
    }
};
