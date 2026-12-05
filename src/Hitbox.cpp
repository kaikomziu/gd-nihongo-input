// 当たり判定を表示する
//
// GD は PlayLayer::shouldDrawDebugHitboxes() が true のときだけ当たり判定を描く
// （本来は「練習モード」かつ「オプションの Show Hitboxes が ON」）。
// 設定「当たり判定を表示」が ON なら true を返す。「練習モードでのみ」が ON なら練習中だけ。
//
// ほかの MOD（Eclipse・QOL MOD など）も毎フレームの PlayLayer::updateVisibility をフックしていて、
// ノーマルモードでは描画ノードを隠したり消したりすることがある。
// そこで updateVisibility の一番外側（ほかの MOD の処理がすべて終わったあと）で、表示し直して描き直す。
#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

using namespace geode::prelude;

namespace {

bool wantHitboxes(PlayLayer* pl) {
    auto mod = Mod::get();
    if (!mod->getSettingValue<bool>("show-hitboxes")) return false;
    if (mod->getSettingValue<bool>("hitboxes-practice-only") && !pl->m_isPracticeMode) return false;
    return true;
}

} // namespace

class $modify(HBPlayLayer, PlayLayer) {
    static void onModify(auto& self) {
        // 一番最初に呼ばれる＝後ろの処理は一番最後に動く
        (void)self.setHookPriority("PlayLayer::updateVisibility", Priority::First);
    }

    bool shouldDrawDebugHitboxes() {
        if (wantHitboxes(this)) return true;
        return PlayLayer::shouldDrawDebugHitboxes();
    }

    void updateVisibility(float dt) {
        PlayLayer::updateVisibility(dt);
        if (!m_debugDrawNode || !wantHitboxes(this)) return;
        // ほかの MOD に隠されたり消されたりしていても、最後に描き直す
        m_debugDrawNode->setVisible(true);
        this->updateDebugDraw();
    }
};

// メニューで切り替えたとき、残っている描画を消す（必要ならすぐ描き直される）
void jpApplyHitboxes() {
    auto pl = PlayLayer::get();
    if (!pl || !pl->m_debugDrawNode) return;
    pl->m_debugDrawNode->clear();
    // もう描かないなら隠す（描くなら次のフレームで描き直される）
    if (!pl->shouldDrawDebugHitboxes()) pl->m_debugDrawNode->setVisible(false);
}
