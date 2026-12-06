// プレイ中の表示と死亡まわり
//   FPS 表示 / 押しているキーの表示 / 「記録されません」表示 / ゲームモードと速さの表示
//   ベストの位置の線 / 死んだ位置の表示 / すぐリスポーン / 死亡エフェクト削除
#include <Geode/Geode.hpp>

#include "Cfg.hpp"
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>

#include <chrono>
#include <deque>

using namespace geode::prelude;

// スピードハックが効いているか（Extras.cpp）・リプレイを再生中か（Replay.cpp）
bool jpSpeedhackActive();
bool jpReplayPlaying();
bool jpExportActive(); // VideoExport.cpp: mp4 に書き出し中か

namespace {

bool setting(char const* key) { return jp::flag(key); }
bool ja() { return jp::flag("translate"); }

constexpr int kRespawnTag = 0x10; // GD が死亡後のリセット予約に使うタグ

// 押しているキー [プレイヤー][0=左 1=ジャンプ 2=右]
bool g_key[2][3] = {};

// クリック数（ジャンプを押した回数）。CPS は直近 1 秒の押した時刻から数える
using Clock = std::chrono::steady_clock;
std::deque<Clock::time_point> g_clickTimes;
int g_clicksAttempt = 0; // この挑戦での合計
int g_clicksTotal = 0;   // レベルに入ってからの合計

void resetKeys() {
    for (auto& p : g_key) for (auto& k : p) k = false;
}

int currentCps() {
    auto now = Clock::now();
    while (!g_clickTimes.empty() && now - g_clickTimes.front() > std::chrono::seconds(1)) g_clickTimes.pop_front();
    return int(g_clickTimes.size());
}

ccColor3B lerpColor(ccColor3B a, ccColor3B b, float t) {
    auto f = [t](GLubyte x, GLubyte y) { return GLubyte(x + (y - x) * t); };
    return {f(a.r, b.r), f(a.g, b.g), f(a.b, b.b)};
}

// キー表示の 1 個分（角の丸い板＋文字）
struct KeyBox {
    CCScale9Sprite* bg = nullptr;
    CCLabelBMFont* label = nullptr;
    float glow = 0.f; // 押した瞬間 1、離すとなめらかに 0 へ
    bool used = false;
};

// 画面の上に重ねる表示（FPS・キー・記録されません）
class Overlay : public CCNode {
    CCLabelBMFont* m_fps = nullptr;
    CCLabelBMFont* m_safe = nullptr;
    CCLabelBMFont* m_mode = nullptr;
    std::string m_modeText;
    CCNode* m_keys = nullptr;
    KeyBox m_box[2][3];
    CCLabelBMFont* m_stats = nullptr;
    // いまのキー表示の並び（変わったときだけ作り直す）
    int m_layoutKey = -1;
    int m_lastCps = -1, m_lastClicks = -1;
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

        // ゲームモードと速さ（左上、FPS の下）
        m_mode = CCLabelBMFont::create("", "bigFont.fnt");
        m_mode->setAnchorPoint({0.f, 1.f});
        m_mode->setScale(0.3f);
        m_mode->setOpacity(200);
        this->addChild(m_mode);

        // 記録されません（上の中央）
        m_safe = CCLabelBMFont::create(ja() ? "記録されません" : "Not recorded", "bigFont.fnt");
        m_safe->setScale(0.32f);
        m_safe->setColor({255, 110, 110});
        m_safe->setOpacity(210);
        m_safe->setPosition({win.width / 2, win.height - 30.f});
        this->addChild(m_safe);

        // キー表示（位置と並びは layoutKeys で決める）
        m_keys = CCNode::create();
        m_keys->setID("keys"_spr);
        this->addChild(m_keys);

        this->refresh();
        this->scheduleUpdate();
        return true;
    }

    void refresh() {
        m_fps->setVisible(setting("show-fps"));
        m_keys->setVisible(setting("show-keys"));
        // 「記録されません」: 設定で消せる。mp4 の書き出し中は、見た人が誤解しないよう出さない
        m_safe->setVisible(setting("show-safe-label") && !jpExportActive() && (setting("noclip") || jpSpeedhackActive() || jpReplayPlaying()));
        if (m_keys->isVisible()) this->layoutKeys();
        m_mode->setVisible(setting("show-mode"));
        auto win = CCDirector::sharedDirector()->getWinSize();
        m_mode->setPosition({6.f, win.height - (m_fps->isVisible() ? 18.f : 4.f)});
    }

    // 1 人分の「シップ・2 倍速・ミニ・逆さ」
    static std::string describe(PlayerObject* p) {
        if (!p) return "";
        bool j = ja();
        std::string mode;
        if (p->m_isShip) mode = p->m_isPlatformer ? (j ? "ジェットパック" : "Jetpack") : (j ? "シップ" : "Ship");
        else if (p->m_isBall) mode = j ? "ボール" : "Ball";
        else if (p->m_isBird) mode = "UFO";
        else if (p->m_isDart) mode = j ? "ウェーブ" : "Wave";
        else if (p->m_isRobot) mode = j ? "ロボット" : "Robot";
        else if (p->m_isSpider) mode = j ? "スパイダー" : "Spider";
        else if (p->m_isSwing) mode = j ? "スイング" : "Swing";
        else mode = j ? "キューブ" : "Cube";
        // 速さ（GD の内部の値 → 表示の倍率）
        float s = p->m_playerSpeed;
        char const* speed = s < 0.8f ? "0.5x" : s < 1.0f ? "1x" : s < 1.2f ? "2x" : s < 1.45f ? "3x" : "4x";
        std::string out = mode + "  " + speed;
        if (p->m_vehicleSize < 0.9f) out += j ? "  ミニ" : "  Mini";
        if (p->m_isUpsideDown) out += j ? "  逆さ" : "  Flipped";
        return out;
    }

    void updateMode() {
        auto pl = PlayLayer::get();
        if (!pl || !pl->m_player1) return;
        auto text = describe(pl->m_player1);
        if (pl->m_gameState.m_isDualMode && pl->m_player2) text += "   /   P2: " + describe(pl->m_player2);
        if (text != m_modeText) {
            m_modeText = text;
            m_mode->setString(text.c_str());
        }
    }

    // キー表示を並べる。プラットフォーマーなら ← ジャンプ →、ふつうはジャンプだけ。2P は 2 段
    void layoutKeys() {
        auto pl = PlayLayer::get();
        bool plat = pl && pl->m_isPlatformer;
        bool two = pl && pl->m_level && pl->m_level->m_twoPlayerMode;
        int corner = std::clamp(int(jp::integer("keys-pos")), 0, 3);
        bool stats = setting("keys-cps");
        float scale = float(std::clamp(jp::num("keys-scale"), 0.5, 2.0));
        int key = (plat ? 1 : 0) | (two ? 2 : 0) | (stats ? 4 : 0) | (corner << 3) | (int(scale * 100) << 5);
        if (key == m_layoutKey) return;
        m_layoutKey = key;

        m_keys->removeAllChildren();
        for (auto& row : m_box) for (auto& b : row) b = KeyBox{};
        m_stats = nullptr;
        m_lastCps = m_lastClicks = -1;

        constexpr float h = 24.f, gap = 3.f, arrowW = 26.f;
        float jumpW = plat ? 66.f : 92.f;
        float rowW = plat ? arrowW * 2 + jumpW + gap * 2 : jumpW;
        float statsH = stats ? 13.f : 0.f;
        int rows = two ? 2 : 1;
        float totalH = rows * h + (rows - 1) * gap + statsH;

        for (int r = 0; r < rows; ++r) {
            // 1P を上の段にする
            float y = statsH + (rows - 1 - r) * (h + gap);
            float x = 0.f;
            for (int c = 0; c < 3; ++c) {
                if (!plat && c != 1) continue;
                float w = c == 1 ? jumpW : arrowW;
                auto& b = m_box[r][c];
                // 角を小さく丸めるため、2 倍の大きさで作って 0.5 倍にする
                b.bg = CCScale9Sprite::create("square02b_001.png", {0, 0, 80, 80});
                b.bg->setContentSize({w * 2, h * 2});
                b.bg->setScale(0.5f);
                b.bg->setPosition({x + w / 2, y + h / 2});
                m_keys->addChild(b.bg);

                std::string text;
                if (c == 0) text = "<";
                else if (c == 2) text = ">";
                else {
                    text = ja() ? "ジャンプ" : "Jump";
                    if (two) text = (r == 0 ? "1P " : "2P ") + text;
                }
                b.label = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
                float maxW = w - 6.f;
                float ls = 0.32f;
                if (b.label->getContentSize().width * ls > maxW) ls = maxW / b.label->getContentSize().width;
                b.label->setScale(ls);
                b.label->setPosition(b.bg->getPosition());
                m_keys->addChild(b.label, 1);
                b.used = true;
                x += w + gap;
            }
        }

        if (stats) {
            m_stats = CCLabelBMFont::create("0 CPS", "bigFont.fnt");
            m_stats->setScale(0.26f);
            m_stats->setOpacity(210);
            m_stats->setPosition({rowW / 2, statsH / 2 - 1.f});
            m_keys->addChild(m_stats, 1);
        }

        // 四隅のどこに置くか（0=左下 1=右下 2=左上 3=右上）。左上は FPS の下にずらす
        auto win = CCDirector::sharedDirector()->getWinSize();
        bool right = corner == 1 || corner == 3;
        bool top = corner >= 2;
        m_keys->setContentSize({rowW, totalH});
        m_keys->ignoreAnchorPointForPosition(false);
        m_keys->setAnchorPoint({right ? 1.f : 0.f, top ? 1.f : 0.f});
        m_keys->setScale(scale);
        float topY = win.height - 6.f - (corner == 2 && setting("show-fps") ? 14.f : 0.f);
        m_keys->setPosition({right ? win.width - 8.f : 8.f, top ? topY : 8.f});
        this->paintKeys(0.f);
    }

    // 押しているキーの色と大きさ
    void paintKeys(float dt) {
        ccColor3B const idle{30, 30, 40}, on{255, 120, 170};
        for (int r = 0; r < 2; ++r) {
            for (int c = 0; c < 3; ++c) {
                auto& b = m_box[r][c];
                if (!b.used) continue;
                bool down = g_key[r][c];
                float before = b.glow;
                if (down) b.glow = 1.f;
                else b.glow = std::max(0.f, b.glow - dt * 7.f);
                if (dt > 0.f && before == b.glow && !down) continue; // 変化なし
                b.bg->setColor(lerpColor(idle, on, b.glow));
                b.bg->setOpacity(GLubyte(130 + 100 * b.glow));
                b.bg->setScale(0.5f * (down ? 0.93f : 1.f));
                b.label->setColor(lerpColor({200, 200, 210}, {255, 255, 255}, b.glow));
            }
        }
        if (m_stats) {
            int cps = currentCps();
            if (cps != m_lastCps || g_clicksAttempt != m_lastClicks) {
                m_lastCps = cps;
                m_lastClicks = g_clicksAttempt;
                m_stats->setString(fmt::format("{} CPS  /  {}", cps, g_clicksAttempt).c_str());
            }
        }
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
        if (m_keys->isVisible()) this->paintKeys(dt);
        if (m_mode->isVisible()) this->updateMode();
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
        resetKeys();
        g_clickTimes.clear();
        g_clicksAttempt = g_clicksTotal = 0;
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
        g_clicksAttempt = 0;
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
                mark->setTag(0x4b2b2b); // Level Thumbnails の撮影のときに隠す目印（LtLink.cpp）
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
bool jpIsJumpHeld(bool player1) { return g_key[player1 ? 0 : 1][1]; }

// 押しているキーを覚える
class $modify(OVBaseLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        if (button < 1 || button > 3) return;
        // button: 1=ジャンプ 2=左 3=右
        int c = button == 1 ? 1 : (button == 2 ? 0 : 2);
        bool& k = g_key[isPlayer1 ? 0 : 1][c];
        if (down && !k && c == 1) {
            g_clickTimes.push_back(Clock::now());
            ++g_clicksAttempt;
            ++g_clicksTotal;
        }
        k = down;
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

// ほかの MOD への値の受け渡し用（ModLinks.cpp）
int jpCps() { return currentCps(); }
int jpClicksAttempt() { return g_clicksAttempt; }
std::string jpModeText() {
    auto pl = PlayLayer::get();
    return pl && pl->m_player1 ? Overlay::describe(pl->m_player1) : std::string();
}
