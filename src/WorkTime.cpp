// エディターの作業時間
//
// エディターを開いていて、GD のウィンドウが前（ほかのアプリを見ていない）のあいだだけ、
// レベルごとに秒を数える。エディターのポーズ画面に「作業時間 3 時間 12 分（今回 25 分）」を出し、
// karuwaka menu のエディタータブに長い順の一覧を出す。保存は saved value「worktime:<レベル>」。
#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/modify/EditorPauseLayer.hpp>

#include <Windows.h>

#include "Cfg.hpp"

using namespace geode::prelude;

namespace {

bool ja() { return jp::flag("translate"); }

std::string workKey(GJGameLevel* level) {
    int id = level->m_levelID.value();
    if (id > 0) return fmt::format("worktime:{}", id);
    return "worktime:local:" + std::string(level->m_levelName);
}

int64_t g_session = 0; // 今回エディターを開いてからの秒

// GD のウィンドウが前にあるか
bool gameFocused() {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

std::string formatTime(int64_t secs) {
    int64_t h = secs / 3600, m = (secs % 3600) / 60;
    if (ja()) return h > 0 ? fmt::format("{} 時間 {} 分", h, m) : fmt::format("{} 分", m);
    return h > 0 ? fmt::format("{}h {}m", h, m) : fmt::format("{}m", m);
}

class WorkCounter : public CCNode {
public:
    static WorkCounter* create() {
        auto ret = new WorkCounter();
        if (ret->init()) {
            ret->autorelease();
            ret->setID("work-time"_spr);
            ret->schedule(schedule_selector(WorkCounter::tick), 1.f);
            return ret;
        }
        delete ret;
        return nullptr;
    }

    void tick(float) {
        if (!jp::flag("editor-worktime") || !gameFocused()) return;
        auto lel = LevelEditorLayer::get();
        if (!lel || !lel->m_level) return;
        ++g_session;
        auto key = workKey(lel->m_level);
        auto total = Mod::get()->getSavedValue<int64_t>(key, 0) + 1;
        Mod::get()->setSavedValue<int64_t>(key, total);
        // 一覧用に、レベルの名前も覚えておく
        if (total % 60 == 1) Mod::get()->setSavedValue<std::string>(key + ":name", std::string(lel->m_level->m_levelName));
    }
};

} // namespace

// エディタータブの一覧用: 作業時間の長いレベル（名前と秒）
std::vector<std::pair<std::string, int64_t>> jpWorkTimeTop(size_t count) {
    std::vector<std::pair<std::string, int64_t>> out;
    auto& data = Mod::get()->getSaveContainer();
    for (auto const& [key, value] : data) {
        if (!key.starts_with("worktime:") || key.ends_with(":name")) continue;
        auto secs = value.asInt().unwrapOr(0);
        if (secs < 60) continue;
        auto name = Mod::get()->getSavedValue<std::string>(key + ":name", key.substr(9));
        out.push_back({name, secs});
    }
    std::sort(out.begin(), out.end(), [](auto const& a, auto const& b) { return a.second > b.second; });
    if (out.size() > count) out.resize(count);
    return out;
}

std::string jpFormatWorkTime(int64_t secs) { return formatTime(secs); }

class $modify(WTEditorUI, EditorUI) {
    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;
        g_session = 0;
        if (auto c = WorkCounter::create()) this->addChild(c);
        return true;
    }
};

// ポーズ画面に作業時間を出す
class $modify(WTPauseLayer, EditorPauseLayer) {
    void customSetup() {
        EditorPauseLayer::customSetup();
        if (!jp::flag("editor-worktime")) return;
        auto lel = LevelEditorLayer::get();
        if (!lel || !lel->m_level) return;
        auto total = Mod::get()->getSavedValue<int64_t>(workKey(lel->m_level), 0);
        auto text = ja() ? fmt::format("作業時間 {}（今回 {}）", formatTime(total), formatTime(g_session))
                         : fmt::format("Time spent: {} (this session {})", formatTime(total), formatTime(g_session));
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto l = CCLabelBMFont::create(text.c_str(), "chatFont.fnt");
        l->setScale(0.6f);
        l->setOpacity(220);
        l->setPosition({win.width / 2, win.height - 12.f});
        l->setID("work-time-label"_spr);
        this->addChild(l, 10);
    }
};
