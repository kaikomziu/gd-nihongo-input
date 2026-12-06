// 設定の値のキャッシュ（Cfg.hpp）
#include <Geode/Geode.hpp>
#include <Geode/loader/SettingV3.hpp>

#include <unordered_map>
#include <variant>

#include "Cfg.hpp"

using namespace geode::prelude;

namespace {

struct StrHash {
    using is_transparent = void;
    size_t operator()(std::string_view s) const noexcept { return std::hash<std::string_view>{}(s); }
};

using Value = std::variant<bool, double, int64_t, std::string>;
std::unordered_map<std::string, Value, StrHash, std::equal_to<>> g_cache;

template <class T>
T const& cached(std::string_view key) {
    auto it = g_cache.find(key);
    if (it != g_cache.end()) {
        if (auto v = std::get_if<T>(&it->second)) return *v;
    }
    auto value = Mod::get()->getSettingValue<T>(key);
    auto [pos, _] = g_cache.insert_or_assign(std::string(key), Value{std::move(value)});
    return std::get<T>(pos->second);
}

} // namespace

bool jpOtherModHas(std::string_view key); // ModConflicts.cpp
bool jpGlobedActive();                    // ModLinks.cpp

namespace jp {

bool rawFlag(std::string_view key) { return cached<bool>(key); }

bool flag(std::string_view key) {
    bool v = cached<bool>(key);
    if (v && key != "defer-other-mods" && cached<bool>("defer-other-mods") && jpOtherModHas(key)) return false;
    // Globed で遊んでいるあいだは、チート系を止める
    if (v && (key == "noclip" || key == "speedhack") && cached<bool>("globed-no-cheats") && jpGlobedActive()) return false;
    return v;
}
double num(std::string_view key) { return cached<double>(key); }
int64_t integer(std::string_view key) { return cached<int64_t>(key); }
std::string const& text(std::string_view key) { return cached<std::string>(key); }

void invalidateSettings() { g_cache.clear(); }

} // namespace jp

// どの設定が変わっても、覚えている値を捨てる
$on_mod(Loaded) {
    for (auto const& key : Mod::get()->getSettingKeys()) {
        SettingChangedEventV3(Mod::get(), key).listen([](std::shared_ptr<SettingV3>) {
            jp::invalidateSettings();
            return false; // ほかの受け取り手にも流す
        }).leak();
    }
}
