// ほかの MOD（Eclipse・QOLMod）とかぶる機能
//
// 設定 defer-other-mods が ON のとき、同じ機能をほかの MOD で ON にしていたら、この MOD の側は動かさない
// （二重にかかっておかしくなるのを防ぐ）。判定は jp::flag の中で行うので、すべての機能に効く。
//   Eclipse: 公開 API（eclipse::config::get）で今の値を読む
//   QOLMod:  QOLMod が保存している「<名前>_enabled」の値を読む（コードは使っていない）
#include <Geode/Geode.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>

#include <eclipse.eclipse-menu/config.hpp>

#include <Windows.h>

#include <unordered_map>

#include "Cfg.hpp"
#include "Menu.hpp"

using namespace geode::prelude;

void jpApplyEditorPatches(); // Editor.cpp

namespace {

constexpr char const* kEclipse = "eclipse.eclipse-menu";
constexpr char const* kQol = "thesillydoggo.qolmod";

struct Overlap {
    char const* key;     // この MOD の設定名
    char const* eclipse; // Eclipse の設定名（なければ nullptr）
    char const* qol;     // QOLMod の機能名（なければ nullptr）
    char const* toasty = nullptr; // ToastyReplay の保存値の名前（なければ nullptr）
};

Overlap const kOverlaps[] = {
    {"noclip", "player.noclip", "noclip", "noclip"},
    {"speedhack", "global.speedhack.toggle", "speedhack/enabled", "speedhack"},
    {"show-hitboxes", "level.showhitboxes", "show-hitboxes"},
    {"accurate-percent", "level.accuratepercentage", "accurate-percentage"},
    {"instant-respawn", "player.respawndelay.toggle", "custom-respawn-time"},
    {"no-death-effect", "player.nodeatheffect", "no-death"},
    {"always-trail", "player.alwaystrail", "trail-on"},
    {"icon-hack", "bypass.unlockicons", "icon-bypass"},
    {"smart-startpos", "level.smartstartpos", "smart-startpos"},
    {"startpos-switcher", "level.startpos_switcher", "startpos-switcher"},
    {"practice-music", "bypass.practicemusic", nullptr},
    {"practice-complete", nullptr, "practice-complete"},
    {"no-slider-limit", "creator.sliderlimit", "slider-limit"},
    {"editor-zoom-unlimited", nullptr, "no-editor-zoom-limit"},
    {"auto-song-download", "level.autosongdownload", "auto-song"},
    {"auto-ldm", "level.autoldm", nullptr},
};

Overlap const* findOverlap(std::string_view key) {
    for (auto const& o : kOverlaps) if (key == o.key) return &o;
    return nullptr;
}

// -1: その MOD がない・その機能がない / 0: OFF / 1: ON
int eclipseState(Overlap const& o) {
    if (!o.eclipse || !Loader::get()->getLoadedMod(kEclipse)) return -1;
    return eclipse::config::get<bool>(o.eclipse, false) ? 1 : 0;
}

constexpr char const* kToasty = "toastexgd.toastyreplay-lite";

int toastyState(Overlap const& o) {
    if (!o.toasty) return -1;
    auto t = Loader::get()->getLoadedMod(kToasty);
    if (!t) return -1;
    return t->getSavedValue<bool>(o.toasty, false) ? 1 : 0;
}

int qolState(Overlap const& o) {
    if (!o.qol) return -1;
    auto qol = Loader::get()->getLoadedMod(kQol);
    if (!qol) return -1;
    return qol->getSavedValue<bool>(std::string(o.qol) + "_enabled", false) ? 1 : 0;
}

// 毎フレーム読むと重いので、0.5 秒ごとに読み直す
struct Cached {
    ULONGLONG at = 0;
    bool on = false;
};
std::unordered_map<std::string_view, Cached> g_cache;

} // namespace

// ほかの MOD でこの機能が ON か
bool jpOtherModHas(std::string_view key) {
    auto o = findOverlap(key);
    if (!o) return false;
    auto now = GetTickCount64();
    auto& c = g_cache[o->key];
    if (c.at == 0 || now - c.at > 500) {
        c.at = now;
        c.on = eclipseState(*o) == 1 || qolState(*o) == 1 || toastyState(*o) == 1;
    }
    return c.on;
}

// メニューの表示用: かぶる機能ごとの状態
std::vector<JpOverlapRow> jpOverlapRows() {
    std::vector<JpOverlapRow> rows;
    for (auto const& o : kOverlaps) rows.push_back({o.key, eclipseState(o), qolState(o), toastyState(o)});
    return rows;
}

// エディターのパッチは設定を変えたときに当てるので、エディターに入るたびに当て直す
// （ほかの MOD の設定が変わっていても合うように）
class $modify(MCLevelEditorLayer, LevelEditorLayer) {
    bool init(GJGameLevel* level, bool noUI) {
        jpApplyEditorPatches();
        return LevelEditorLayer::init(level, noUI);
    }
};
