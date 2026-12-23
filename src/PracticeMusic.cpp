// 練習モードでも本来の曲を流す
//
// GD は PlayLayer::toggleMusicInPractice で「練習中に本来の曲を流すか」(m_practiceMusicSync) を決める。
// 本来は Music Unlocker を持っていて、オプションの「Practice Music Sync」が ON のときだけ true になる。
// この設定が ON なら、その結果を true に上書きする。
#include <Geode/Geode.hpp>

#include "Cfg.hpp"
#include <Geode/modify/PlayLayer.hpp>

using namespace geode::prelude;

// クラス名は MOD 全体で重ならないようにする（重なると片方のフックが消える。CMakeLists.txt で検査している）
class $modify(PracticeMusicPlayLayer, PlayLayer) {
    void toggleMusicInPractice() {
        PlayLayer::toggleMusicInPractice();
        if (jp::flag("practice-music")) {
            m_practiceMusicSync = true;
        }
    }
};

// メニューで切り替えたとき、遊んでいる最中のレベルにもすぐ反映する
void jpApplyPracticeMusic() {
    if (auto pl = PlayLayer::get()) pl->toggleMusicInPractice();
}
