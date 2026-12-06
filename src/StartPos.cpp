// 開始位置のかんたん切り替えと、チェックポイントの押しっぱなしリセット
//
// 開始位置: プレイ中に Q（前）/ E（次）で、レベル内の開始位置を順に切り替える。
//   一番前の次は「レベルの最初」。切り替えると画面の下に「開始位置 2 / 5」と出る。
// チェックポイント: 練習モードでチェックポイントから再開したとき、
//   ボタンを押していないのに「押しっぱなし」の状態で始まる（シップが上に行き続けて詰む）のを防ぐ。
#include <Geode/Geode.hpp>

#include "Cfg.hpp"
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/utils/Keyboard.hpp>

#include <algorithm>
#include <vector>

using namespace geode::prelude;

// 押しているジャンプボタン（Overlay.cpp で覚えている）
bool jpIsJumpHeld(bool player1);

namespace {

bool setting(char const* key) { return jp::flag(key); }
bool ja() { return jp::flag("translate"); }

constexpr int kLabelTag = 0x4B5350; // 「開始位置 2 / 5」の表示

// 開始位置を x の順に並べて返す
std::vector<StartPosObject*> sortedStartPositions(PlayLayer* pl) {
    std::vector<StartPosObject*> list;
    if (pl->m_startPosObjects) {
        for (auto obj : CCArrayExt<CCObject*>(pl->m_startPosObjects)) {
            if (auto sp = typeinfo_cast<StartPosObject*>(obj)) list.push_back(sp);
        }
    }
    // 一覧が空なら、全オブジェクトから開始位置（ID 31）を探す
    if (list.empty() && pl->m_objects) {
        for (auto obj : CCArrayExt<GameObject*>(pl->m_objects)) {
            if (obj && obj->m_objectID == 31) {
                if (auto sp = typeinfo_cast<StartPosObject*>(obj)) list.push_back(sp);
            }
        }
    }
    std::stable_sort(list.begin(), list.end(), [](auto a, auto b) { return a->m_positionX < b->m_positionX; });
    return list;
}

void showLabel(PlayLayer* pl, int index, int count) {
    auto text = index < 0
        ? std::string(ja() ? "開始位置: レベルの最初" : "Start: level start")
        : fmt::format("{} {} / {}", ja() ? "開始位置" : "Start pos", index + 1, count);
    auto label = static_cast<CCLabelBMFont*>(pl->getChildByTag(kLabelTag));
    if (!label) {
        label = CCLabelBMFont::create("", "bigFont.fnt");
        label->setTag(kLabelTag);
        label->setScale(0.4f);
        auto win = CCDirector::sharedDirector()->getWinSize();
        label->setPosition({win.width / 2, 40.f});
        pl->addChild(label, 1001);
    }
    label->setString(text.c_str());
    label->stopAllActions();
    label->setOpacity(255);
    label->runAction(CCSequence::create(CCDelayTime::create(1.2f), CCFadeOut::create(0.4f), nullptr));
}

// index 番目の開始位置にする（-1 はレベルの最初）
void pickStartPos(PlayLayer* pl, int dir) {
    auto list = sortedStartPositions(pl);
    if (list.empty()) return;
    int count = int(list.size());

    int cur = -1;
    for (int i = 0; i < count; ++i) {
        if (list[i] == pl->m_startPosObject) cur = i;
    }
    int next = cur + dir;
    if (next >= count) next = -1;
    if (next < -1) next = count - 1;

    StartPosObject* sp = next >= 0 ? list[next] : nullptr;
    if (sp != pl->m_startPosObject) {
        CC_SAFE_RETAIN(sp);
        CC_SAFE_RELEASE(pl->m_startPosObject);
        pl->m_startPosObject = sp;
    }

    if (pl->m_isPracticeMode) pl->removeAllCheckpoints();
    pl->resetLevel();
    pl->startMusic();
    showLabel(pl, next, count);
}

// ポーズ画面やポップアップが出ていないか
bool playingNow(PlayLayer* pl) {
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    if (!scene || pl->getParent() != scene) return false;
    for (auto child : CCArrayExt<CCNode*>(scene->getChildren())) {
        if (typeinfo_cast<FLAlertLayer*>(child) || typeinfo_cast<PauseLayer*>(child)) return false;
    }
    return true;
}

} // namespace

bool jpKeyNameIs(std::string const& name, enumKeyCodes key); // Menu.cpp

$on_mod(Loaded) {
    KeyboardInputEvent().listen([](KeyboardInputData& data) {
        if (data.action != KeyboardInputData::Action::Press) return ListenerResult::Propagate;
        auto prevName = jp::text("startpos-prev-key").empty() ? std::string("Q") : jp::text("startpos-prev-key");
        auto nextName = jp::text("startpos-next-key").empty() ? std::string("E") : jp::text("startpos-next-key");
        bool isPrev = jpKeyNameIs(prevName, data.key), isNext = jpKeyNameIs(nextName, data.key);
        if (!isPrev && !isNext) return ListenerResult::Propagate;
        auto pl = PlayLayer::get();
        if (!pl || !setting("startpos-switcher") || !playingNow(pl)) return ListenerResult::Propagate;
        if (sortedStartPositions(pl).empty()) return ListenerResult::Propagate;
        pickStartPos(pl, isNext ? 1 : -1);
        return ListenerResult::Stop;
    }).leak();
}

class $modify(SPPlayLayer, PlayLayer) {
    void loadFromCheckpoint(CheckpointObject* cp) {
        PlayLayer::loadFromCheckpoint(cp);
        if (!setting("checkpoint-input-fix")) return;
        // 実際には押していないのに、押しっぱなしの状態で再開しないようにする
        if (m_player1 && !jpIsJumpHeld(true)) m_player1->releaseButton(PlayerButton::Jump);
        if (m_player2 && !jpIsJumpHeld(false)) m_player2->releaseButton(PlayerButton::Jump);
    }
};
