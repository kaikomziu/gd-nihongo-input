// Level Thumbnails（cdc.level_thumbnails）との連携
//
//   1. Level Thumbnails でサムネイルを撮る瞬間だけ、この MOD の表示（FPS・キー表示・死んだ位置の × など）を隠す
//   2. プレイ中にキー（標準は F9）でサムネイルを撮る（ポーズ画面の撮影ボタンを押すのと同じ）
//   3. まだサムネイルがなさそうなレベルをクリアしたら、撮れることを知らせる
//   （4. Level Thumbnails の設定を karuwaka menu から変える部分は Menu.cpp）
//
// Level Thumbnails のコードは使わない。入っていないときは何もしない。
#include <Geode/Geode.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/Keyboard.hpp>

#include <algorithm>
#include <filesystem>
#include <unordered_set>

#include "Cfg.hpp"
#include "Menu.hpp"

using namespace geode::prelude;

bool jpKeyNameIs(std::string const& name, enumKeyCodes key); // Menu.cpp

namespace {

constexpr char const* kLtId = "cdc.level_thumbnails";
constexpr char const* kShotButtonId = "cdc.level_thumbnails/take-screenshot";
constexpr int kDeathMarkTag = 0x4b2b2b; // Overlay.cpp の死んだ位置の × と同じ値

bool ja() { return jp::flag("translate"); }

Mod* ltMod() { return Loader::get()->getLoadedMod(kLtId); }

bool ltTakingEnabled(Mod* lt) {
    return lt && lt->getSettingValue<bool>("enable-thumbnail-taking");
}

// オンラインのレベル（公式レベル・自作レベル以外）だけ撮れる
bool isOnlineLevel(PlayLayer* pl) {
    return pl && pl->m_level && pl->m_level->m_levelID.value() > 0 && pl->m_level->m_levelType != GJLevelType::Main;
}

std::string shotKeyName() {
    auto name = jp::text("lt-shot-key");
    return name.empty() ? std::string("F9") : name;
}

// ---------- 1. 撮る瞬間だけ隠す ----------

// 隠したものを、終わったら元に戻す
class HideScope {
    std::vector<std::pair<Ref<CCNode>, bool>> m_nodes;

    void hide(CCNode* node) {
        if (!node || !node->isVisible()) return;
        m_nodes.emplace_back(node, true);
        node->setVisible(false);
    }

public:
    HideScope() {
        auto pl = PlayLayer::get();
        if (!pl) return;
        std::string_view prefix = "karuwaka.nihongo-input/";
        for (auto child : pl->getChildrenExt()) {
            if (child->getID().starts_with(prefix)) this->hide(child);
            // リプレイ再生中の表示（ID なしのラベル）
            else if (auto label = typeinfo_cast<CCLabelBMFont*>(child); label && child->getZOrder() == 1002) this->hide(child);
        }
        if (pl->m_objectLayer) {
            for (auto child : pl->m_objectLayer->getChildrenExt()) {
                if (child->getTag() == kDeathMarkTag) this->hide(child);
            }
        }
    }

    ~HideScope() {
        for (auto& [node, _] : m_nodes) node->setVisible(true);
    }
};

// 撮影ボタンの押した処理を包む: 隠す → Level Thumbnails の処理（ここで撮影される） → 戻す
class ShotProxy : public CCObject {
public:
    Ref<CCObject> m_target;
    SEL_MenuHandler m_selector = nullptr;

    static ShotProxy* create(CCObject* target, SEL_MenuHandler sel) {
        auto ret = new ShotProxy();
        ret->m_target = target;
        ret->m_selector = sel;
        ret->autorelease();
        return ret;
    }

    void onShot(CCObject* sender) {
        if (!m_target || !m_selector) return;
        if (jp::flag("lt-hide-overlay")) {
            HideScope hide;
            (m_target.data()->*m_selector)(sender);
        }
        else {
            (m_target.data()->*m_selector)(sender);
        }
    }
};

CCMenuItem* findShotButton(CCNode* pause) {
    if (!pause) return nullptr;
    return typeinfo_cast<CCMenuItem*>(pause->getChildByIDRecursive(kShotButtonId));
}

// ---------- 3. サムネイルがあるかの目安 ----------

// レベル画面で Level Thumbnails の背景が出たレベル
std::unordered_set<int> g_seenThumb;

// Level Thumbnails の保存フォルダに、そのレベルの画像があるか
bool hasCachedThumb(Mod* lt, int levelID) {
    std::error_code ec;
    auto dir = std::filesystem::path(lt->getSaveDir().native()) / "cache";
    auto prefix = fmt::format("{}-", levelID);
    for (auto const& sub : std::filesystem::directory_iterator(dir, ec)) {
        if (!sub.is_directory(ec)) continue;
        for (auto const& f : std::filesystem::directory_iterator(sub.path(), ec)) {
            if (f.path().filename().string().starts_with(prefix)) return true;
        }
    }
    return false;
}

bool alreadySuggested(int levelID) {
    auto list = Mod::get()->getSavedValue<std::vector<int>>("lt-suggested", {});
    return std::find(list.begin(), list.end(), levelID) != list.end();
}

void markSuggested(int levelID) {
    auto list = Mod::get()->getSavedValue<std::vector<int>>("lt-suggested", {});
    list.push_back(levelID);
    if (list.size() > 500) list.erase(list.begin(), list.begin() + (list.size() - 500));
    Mod::get()->setSavedValue("lt-suggested", list);
}

} // namespace

// ---------- 2. キーで撮る ----------

// いまのレベルで撮れない理由（撮れるなら空）。Level Thumbnails が撮影ボタンを押したときに確かめることと同じ
std::string jpLtShotProblem() {
    auto lt = ltMod();
    if (!lt) return ja() ? "Level Thumbnails が入っていません" : "Level Thumbnails is not installed";
    auto pl = PlayLayer::get();
    if (!pl) return ja() ? "レベルを遊んでいるときに使えます" : "Use this while playing a level";
    if (!ltTakingEnabled(lt))
        return ja() ? "「ゲーム内でサムネイル撮影」が OFF です（下の Level Thumbnails の設定で ON に）"
                    : "In-game thumbnail taking is off (turn it on below)";
    if (!isOnlineLevel(pl))
        return ja() ? "このレベルは撮れません。ダウンロードしたオンラインのレベルだけ撮れます"
                    : "Only downloaded online levels can have thumbnails";
    if (CCDirector::get()->getContentScaleFactor() < 4.f)
        return ja() ? "グラフィックが High ではありません（GD の設定で画質を High に）"
                    : "Graphics quality is not High (set it to High in GD settings)";
    if (GameManager::get()->m_performanceMode)
        return ja() ? "低画質モード（LDM）が ON です" : "Low Detail Mode is on";
    if (GameManager::get()->getGameVariable(GameVar::ExtraLDM))
        return ja() ? "Extra LDM が ON です（設定 > オプション > パフォーマンス）" : "Extra LDM is on";
    return "";
}

// karuwaka menu からも使う: いま撮れるなら撮る
void jpTakeLevelThumbnail() {
    auto lt = ltMod();
    if (!lt) return;
    auto pl = PlayLayer::get();
    if (!pl) return;
    if (!ltTakingEnabled(lt)) {
        Notification::create(ja() ? "Level Thumbnails の撮影が OFF です（karuwaka menu の「レベル」で ON にできます）"
                                  : "Thumbnail taking is off in Level Thumbnails (turn it on in karuwaka menu > Levels)",
            NotificationIcon::Warning, 3.f)->show();
        return;
    }
    if (!isOnlineLevel(pl)) {
        Notification::create(ja() ? "サムネイルはオンラインのレベルだけ撮れます" : "Thumbnails can only be taken for online levels",
            NotificationIcon::Warning, 2.5f)->show();
        return;
    }
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    if (!scene) return;
    auto pause = scene->getChildByType<PauseLayer>(0);
    static bool s_reopening = false; // 開き直しは 1 回だけ（くり返さない）
    if (pause && !findShotButton(pause) && !s_reopening) {
        // 撮影を ON にする前に開いたポーズ画面にはボタンがないので、閉じて開き直す
        s_reopening = true;
        pause->onResume(nullptr);
        Loader::get()->queueInMainThread([] {
            jpTakeLevelThumbnail();
            s_reopening = false;
        });
        return;
    }
    if (!pause) {
        // ポーズ画面を出すと Level Thumbnails の撮影ボタンができる
        pl->pauseGame(false);
        pause = scene->getChildByType<PauseLayer>(0);
    }
    if (auto btn = findShotButton(pause)) {
        btn->activate();
    }
    else {
        Notification::create(ja() ? "Level Thumbnails の撮影ボタンが見つかりません" : "Couldn't find the Level Thumbnails button",
            NotificationIcon::Error, 2.5f)->show();
    }
}

$on_mod(Loaded) {
    KeyboardInputEvent().listen([](KeyboardInputData& data) {
        if (data.action != KeyboardInputData::Action::Press) return ListenerResult::Propagate;
        if (!PlayLayer::get() || !ltMod()) return ListenerResult::Propagate;
        if (!jpKeyNameIs(shotKeyName(), data.key)) return ListenerResult::Propagate;
        jpTakeLevelThumbnail();
        return ListenerResult::Stop;
    });
}

// 撮影ボタンに「隠す」処理を挟む。Level Thumbnails がボタンを置いたあとに動くよう、いちばん外側で包む
class $modify(LtPauseLayer, PauseLayer) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("PauseLayer::customSetup", Priority::First);
    }

    void customSetup() {
        PauseLayer::customSetup();
        if (!ltMod()) return;
        auto btn = findShotButton(this);
        if (!btn || !btn->m_pListener || !btn->m_pfnSelector) return;
        if (btn->getUserObject("karuwaka-proxy"_spr)) return;
        auto proxy = ShotProxy::create(btn->m_pListener, btn->m_pfnSelector);
        btn->setUserObject("karuwaka-proxy"_spr, proxy); // ボタンが持っている間は消えない
        btn->setTarget(proxy, menu_selector(ShotProxy::onShot));
    }
};

// レベル画面で Level Thumbnails の背景が出たかを覚える（読み込みは非同期なので少し待って確かめる）
class $modify(LtLevelInfoLayer, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;
        if (!ltMod() || !level) return true;
        int id = level->m_levelID.value();
        for (float delay : {2.f, 6.f}) {
            this->runAction(CCSequence::create(
                CCDelayTime::create(delay),
                CallFuncExt::create([this, id] {
                    if (this->getChildByIDRecursive("cdc.level_thumbnails/level-bg")) g_seenThumb.insert(id);
                }),
                nullptr
            ));
        }
        return true;
    }
};

// クリアしたとき、サムネイルがなさそうなら撮れることを知らせる（1 レベル 1 回だけ）
class $modify(LtPlayLayer, PlayLayer) {
    void levelComplete() {
        PlayLayer::levelComplete();
        auto lt = ltMod();
        if (!lt || !jp::flag("lt-suggest") || m_isPracticeMode || !isOnlineLevel(this)) return;
        int id = m_level->m_levelID.value();
        if (g_seenThumb.contains(id) || alreadySuggested(id) || hasCachedThumb(lt, id)) return;
        markSuggested(id);

        std::string text;
        if (ltTakingEnabled(lt)) {
            text = ja() ? fmt::format("このレベルはまだサムネイルがないかも。次のプレイでいい場面に来たら {} で撮れます", shotKeyName())
                        : fmt::format("This level may have no thumbnail yet. Press {} at a nice spot next time to take one", shotKeyName());
        }
        else {
            text = ja() ? "このレベルはまだサムネイルがないかも。karuwaka menu の「レベル」で撮影を ON にすると撮れます"
                        : "This level may have no thumbnail yet. Turn on thumbnail taking in karuwaka menu > Levels";
        }
        Notification::create(text, NotificationIcon::Info, 5.f)->show();
    }
};
