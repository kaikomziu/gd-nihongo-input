// 当たり判定を表示する
//
// GD は PlayLayer::shouldDrawDebugHitboxes() が true のときだけ当たり判定を描く
// （本来は「練習モード」かつ「オプションの Show Hitboxes が ON」）。
// 設定「当たり判定を表示」が ON なら true を返す。「練習モードでのみ」が ON なら練習中だけ。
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
    bool shouldDrawDebugHitboxes() {
        if (wantHitboxes(this)) {
            if (m_debugDrawNode && !m_debugDrawNode->isVisible()) m_debugDrawNode->setVisible(true);
            return true;
        }
        return PlayLayer::shouldDrawDebugHitboxes();
    }
};

// メニューで切り替えたとき、残っている描画を消す（必要ならすぐ描き直される）
void jpApplyHitboxes() {
    auto pl = PlayLayer::get();
    if (!pl || !pl->m_debugDrawNode) return;
    pl->m_debugDrawNode->clear();
}
