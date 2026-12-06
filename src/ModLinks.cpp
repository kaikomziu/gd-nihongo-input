// ほかの MOD との連携（Eclipse のラベル・Globed・GDDL Integration）
//
//   Eclipse:  ラベルの変数（RIFT）に karuwaka の値を渡す。Eclipse のラベルに {karuwaka_cps} などと書くと出る
//   Globed:   Globed で遊んでいるあいだは、Noclip・スピードハックを止める（jp::flag で判定）
//   GDDL:     GDDL Integration が保存している Tier の一覧を読む（記念カードに入れる）
#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <eclipse.eclipse-menu/events.hpp>
#include <eclipse.eclipse-menu/labels.hpp>

#include <Windows.h>

#include <filesystem>
#include <fstream>
#include <unordered_map>

#include "Cfg.hpp"

using namespace geode::prelude;

int jpCps();                     // Overlay.cpp
int jpClicksAttempt();           // Overlay.cpp
std::string jpModeText();        // Overlay.cpp
double jpTimingAvg(int& count);  // Timing.cpp

namespace {

constexpr char const* kEclipse = "eclipse.eclipse-menu";
constexpr char const* kGlobed = "dankmeme.globed2";
constexpr char const* kGddl = "b1rtek.gddlintegration";

// ---------- Eclipse のラベル ----------
class EclipseVars : public CCNode {
public:
    static EclipseVars* create() {
        auto ret = new EclipseVars();
        if (ret->init()) {
            ret->autorelease();
            ret->setID("eclipse-vars"_spr);
            ret->schedule(schedule_selector(EclipseVars::tick), 0.2f);
            return ret;
        }
        delete ret;
        return nullptr;
    }

    void tick(float) {
        if (!jp::flag("eclipse-labels")) return;
        int count = 0;
        double avg = jpTimingAvg(count);
        eclipse::label::setVariable<int64_t>("karuwaka_cps", jpCps());
        eclipse::label::setVariable<int64_t>("karuwaka_clicks", jpClicksAttempt());
        eclipse::label::setVariable<std::string>("karuwaka_mode", jpModeText());
        eclipse::label::setVariable<double>("karuwaka_timing", std::round(avg * 10.0) / 10.0);
        eclipse::label::setVariable<int64_t>("karuwaka_timing_count", count);
    }
};

// ---------- Globed ----------
ULONGLONG g_globedAt = 0;
bool g_globedOn = false;

// ---------- GDDL ----------
std::unordered_map<int, int> g_gddl;
std::filesystem::file_time_type g_gddlTime{};

} // namespace

// Globed のオンラインのレベルで遊んでいるか（0.5 秒ごとに確かめる）
bool jpGlobedActive() {
    auto now = GetTickCount64();
    if (now - g_globedAt < 500) return g_globedOn;
    g_globedAt = now;
    auto pl = PlayLayer::get();
    g_globedOn = pl && Loader::get()->getLoadedMod(kGlobed) && pl->getChildByIDRecursive("dankmeme.globed2/game-overlay");
    return g_globedOn;
}

// GDDL の Tier（なければ 0）。GDDL Integration の gddlcache.json を読む（ファイルが変わったら読み直す）
int jpGddlTier(int levelID) {
    auto gddl = Loader::get()->getLoadedMod(kGddl);
    if (!gddl || levelID <= 0) return 0;
    auto file = std::filesystem::path(gddl->getSaveDir().native()) / "gddlcache.json";
    std::error_code ec;
    auto t = std::filesystem::last_write_time(file, ec);
    if (ec) return 0;
    if (t != g_gddlTime) {
        g_gddlTime = t;
        g_gddl.clear();
        std::ifstream in(file, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        {
            if (auto json = matjson::parse(text)) {
                if (auto list = json.unwrap()["list"].asArray()) {
                    for (auto const& item : list.unwrap()) {
                        int id = int(item["ID"].asInt().unwrapOr(0));
                        int rating = int(item["Rating"].asInt().unwrapOr(0));
                        if (id > 0 && rating > 0) g_gddl[id] = rating;
                    }
                }
            }
        }
    }
    auto it = g_gddl.find(levelID);
    return it == g_gddl.end() ? 0 : it->second;
}

class $modify(MLPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        if (Loader::get()->getLoadedMod(kEclipse)) {
            if (auto v = EclipseVars::create()) this->addChild(v);
        }
        return true;
    }
};
