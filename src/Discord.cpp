// Discord のステータスに、いま遊んでいるレベルを出す（Rich Presence）
//
// PC で動いている Discord と、名前付きパイプ（\\.\pipe\discord-ipc-N）で直接やりとりする。
// Discord の「アプリケーション ID」（Discord Developer Portal で作る）が必要。設定「discord-client-id」に入れる。
// やりとりは別のスレッドで行い、ゲームが止まらないようにする。
#include <Geode/Geode.hpp>

#include "Cfg.hpp"
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <ctime>
#include <mutex>
#include <thread>

using namespace geode::prelude;

bool jpGlobedActive(); // ModLinks.cpp

namespace {

bool ja() { return jp::flag("translate"); }

std::string jsonEscape(std::string const& s) {
    std::string out;
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
        else if (c < 0x20) out += fmt::format("\\u{:04x}", int(c));
        else out += char(c);
    }
    return out;
}

class DiscordIpc {
    std::mutex m_mutex;
    std::string m_activity; // 送りたい内容（JSON の activity 部分）
    bool m_dirty = false;
    std::string m_clientId;
    std::thread m_thread;
    HANDLE m_pipe = INVALID_HANDLE_VALUE;
    int m_nonce = 0;

    bool writeFrame(int op, std::string const& json) {
        std::string buf(8 + json.size(), '\0');
        uint32_t len = uint32_t(json.size());
        std::memcpy(buf.data(), &op, 4);
        std::memcpy(buf.data() + 4, &len, 4);
        std::memcpy(buf.data() + 8, json.data(), json.size());
        DWORD written = 0;
        return WriteFile(m_pipe, buf.data(), DWORD(buf.size()), &written, nullptr) && written == buf.size();
    }

    bool readFrame() {
        uint32_t header[2];
        DWORD read = 0;
        if (!ReadFile(m_pipe, header, 8, &read, nullptr) || read != 8) return false;
        std::string body(header[1], '\0');
        DWORD total = 0;
        while (total < header[1]) {
            if (!ReadFile(m_pipe, body.data() + total, header[1] - total, &read, nullptr) || read == 0) return false;
            total += read;
        }
        return true;
    }

    void disconnect() {
        if (m_pipe != INVALID_HANDLE_VALUE) CloseHandle(m_pipe);
        m_pipe = INVALID_HANDLE_VALUE;
    }

    bool connect(std::string const& clientId) {
        for (int i = 0; i < 10; ++i) {
            auto name = fmt::format("\\\\.\\pipe\\discord-ipc-{}", i);
            HANDLE h = CreateFileA(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (h == INVALID_HANDLE_VALUE) continue;
            m_pipe = h;
            if (writeFrame(0, fmt::format("{{\"v\":1,\"client_id\":\"{}\"}}", jsonEscape(clientId))) && readFrame()) {
                return true;
            }
            disconnect();
        }
        return false;
    }

    void run() {
        auto lastTry = std::chrono::steady_clock::now() - std::chrono::seconds(60);
        auto lastSend = std::chrono::steady_clock::now() - std::chrono::seconds(60);
        while (true) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            std::string activity, clientId;
            bool dirty;
            {
                std::lock_guard lock(m_mutex);
                activity = m_activity;
                clientId = m_clientId;
                dirty = m_dirty;
            }
            if (clientId.empty()) {
                disconnect();
                continue;
            }
            auto now = std::chrono::steady_clock::now();
            if (m_pipe == INVALID_HANDLE_VALUE) {
                if (now - lastTry < std::chrono::seconds(15)) continue; // つながらないときは 15 秒おきに試す
                lastTry = now;
                if (!connect(clientId)) continue;
                dirty = true;
            }
            // Discord の制限に合わせて、送るのは 5 秒に 1 回まで
            if (!dirty || now - lastSend < std::chrono::seconds(5)) continue;
            lastSend = now;
            auto payload = fmt::format("{{\"cmd\":\"SET_ACTIVITY\",\"args\":{{\"pid\":{},\"activity\":{}}},\"nonce\":\"{}\"}}",
                GetCurrentProcessId(), activity.empty() ? "null" : activity, ++m_nonce);
            if (!writeFrame(1, payload) || !readFrame()) {
                disconnect();
                continue;
            }
            std::lock_guard lock(m_mutex);
            if (m_activity == activity) m_dirty = false;
        }
    }

public:
    void set(std::string clientId, std::string activity) {
        std::lock_guard lock(m_mutex);
        if (m_clientId == clientId && m_activity == activity) return;
        m_clientId = std::move(clientId);
        m_activity = std::move(activity);
        m_dirty = true;
        if (!m_thread.joinable()) {
            m_thread = std::thread([this] { this->run(); });
            m_thread.detach();
        }
    }
};

DiscordIpc& ipc() {
    static DiscordIpc* s = new DiscordIpc(); // 終了時に壊さない（別スレッドが使っているため）
    return *s;
}

int64_t g_startTime = 0;

// 状態を Discord に送る（設定が OFF・ID が空なら消す）
void setPresence(std::string const& details, std::string const& state, bool resetTimer) {
    auto mod = Mod::get();
    auto id = jp::text("discord-client-id");
    if (!jp::flag("discord-status") || id.empty()) {
        if (!id.empty()) ipc().set(id, "");
        return;
    }
    if (resetTimer || g_startTime == 0) g_startTime = int64_t(std::time(nullptr));
    auto activity = fmt::format("{{\"details\":\"{}\",\"state\":\"{}\",\"timestamps\":{{\"start\":{}}}}}",
        jsonEscape(details), jsonEscape(state), g_startTime);
    ipc().set(id, activity);
}

// プレイ中の進み具合を、ときどき送り直すノード
class PresenceTicker : public CCNode {
    float m_acc = 0.f;
public:
    static PresenceTicker* create() {
        auto ret = new PresenceTicker();
        ret->init();
        ret->autorelease();
        return ret;
    }
    bool init() override {
        if (!CCNode::init()) return false;
        this->scheduleUpdate();
        return true;
    }
    void update(float dt) override;
};

std::string levelDetails(GJGameLevel* l) {
    return fmt::format("{} by {}", std::string(l->m_levelName), std::string(l->m_creatorName));
}

void PresenceTicker::update(float dt) {
    m_acc += dt;
    if (m_acc < 15.f) return;
    m_acc = 0.f;
    auto pl = PlayLayer::get();
    if (!pl || !pl->m_level) return;
    std::string state;
    if (pl->m_isPlatformer) state = ja() ? "プレイ中（プラットフォーマー）" : "Playing (platformer)";
    else state = fmt::format("{}{}%", pl->m_isPracticeMode ? (ja() ? "練習 " : "Practice ") : "", int(pl->getCurrentPercent()));
    // Globed でオンラインのときは書き添える
    if (jp::flag("globed-discord") && jpGlobedActive()) state += ja() ? "  ・Globed でオンライン" : "  - online (Globed)";
    setPresence(levelDetails(pl->m_level), state, false);
}

} // namespace

class $modify(DSPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        if (level) setPresence(levelDetails(level), ja() ? "プレイ中" : "Playing", true);
        this->addChild(PresenceTicker::create());
        return true;
    }
};

class $modify(DSMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        setPresence(ja() ? "メニュー" : "In menus", "", true);
        return true;
    }
};

class $modify(DSEditorLayer, LevelEditorLayer) {
    bool init(GJGameLevel* level, bool noUI) {
        if (!LevelEditorLayer::init(level, noUI)) return false;
        if (level) setPresence(fmt::format("{}: {}", ja() ? "エディター" : "Editing", std::string(level->m_levelName)), "", true);
        return true;
    }
};

// 設定を変えたとき、すぐに反映する（メニューから呼ぶ）
void jpRefreshDiscord() {
    if (auto pl = PlayLayer::get(); pl && pl->m_level) setPresence(levelDetails(pl->m_level), ja() ? "プレイ中" : "Playing", false);
    else setPresence(ja() ? "メニュー" : "In menus", "", false);
}
