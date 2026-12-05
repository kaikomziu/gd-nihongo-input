// 挑戦回数・プレイ時間の記録と、クリア時の自動スクリーンショット
//
// 記録: レベルごとの挑戦回数とプレイ時間（ポーズ中は数えない）と、今日の合計を保存する。
//   保存はこの MOD のセーブデータ（"stats"）に、1 行 1 レベルのテキストで入れる。
// スクショ: クリアした瞬間の画面を、MOD のセーブフォルダの screenshots に PNG で保存する。
#include <Geode/Geode.hpp>

#include "Cfg.hpp"
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Notification.hpp>

#include <ctime>
#include <filesystem>
#include <map>
#include <sstream>

using namespace geode::prelude;

namespace {

bool ja() { return jp::flag("translate"); }

std::string todayStr() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    return fmt::format("{:04}-{:02}-{:02}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}

struct LevelStat {
    std::string name;
    int attempts = 0;
    double seconds = 0.0;
};

struct Stats {
    bool loaded = false;
    std::map<std::string, LevelStat> levels;
    std::string day;
    int dayAttempts = 0;
    double daySeconds = 0.0;
};

Stats& stats() {
    static Stats s;
    if (!s.loaded) {
        s.loaded = true;
        // 1 行目: 日付 \t 今日の挑戦回数 \t 今日の秒数。2 行目から: キー \t 回数 \t 秒数 \t 名前
        std::istringstream in(Mod::get()->getSavedValue<std::string>("stats", ""));
        std::string line;
        bool first = true;
        while (std::getline(in, line)) {
            std::vector<std::string> f;
            std::istringstream ls(line);
            std::string part;
            while (std::getline(ls, part, '\t')) f.push_back(part);
            if (first) {
                first = false;
                if (f.size() >= 3) {
                    s.day = f[0];
                    s.dayAttempts = std::atoi(f[1].c_str());
                    s.daySeconds = std::atof(f[2].c_str());
                }
                continue;
            }
            if (f.size() < 4) continue;
            s.levels[f[0]] = {f[3], std::atoi(f[1].c_str()), std::atof(f[2].c_str())};
        }
    }
    // 日付が変わったら「今日」をリセット
    auto today = todayStr();
    if (s.day != today) {
        s.day = today;
        s.dayAttempts = 0;
        s.daySeconds = 0.0;
    }
    return s;
}

void saveStats() {
    auto& s = stats();
    std::string out = fmt::format("{}\t{}\t{:.1f}\n", s.day, s.dayAttempts, s.daySeconds);
    for (auto const& [key, st] : s.levels) {
        std::string name = st.name;
        for (auto& c : name) if (c == '\t' || c == '\n') c = ' ';
        out += fmt::format("{}\t{}\t{:.1f}\t{}\n", key, st.attempts, st.seconds, name);
    }
    Mod::get()->setSavedValue("stats", out);
}

std::string levelKey(GJGameLevel* l) {
    int id = l->m_levelID.value();
    if (id > 0) return fmt::format("{}", id);
    return "local:" + std::string(l->m_levelName);
}

std::string formatTime(double sec) {
    int s = int(sec);
    if (s >= 3600) return ja() ? fmt::format("{}時間{}分", s / 3600, (s / 60) % 60) : fmt::format("{}h {}m", s / 3600, (s / 60) % 60);
    if (s >= 60) return ja() ? fmt::format("{}分{}秒", s / 60, s % 60) : fmt::format("{}m {}s", s / 60, s % 60);
    return ja() ? fmt::format("{}秒", s) : fmt::format("{}s", s);
}

std::filesystem::path screenshotDir() {
    auto dir = std::filesystem::path(Mod::get()->getSaveDir().native()) / "screenshots";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

// 今の画面を PNG で保存する
void takeScreenshot(std::string const& levelName) {
    auto director = CCDirector::sharedDirector();
    auto scene = director->getRunningScene();
    if (!scene) return;
    auto size = director->getWinSize();
    auto rt = CCRenderTexture::create(int(size.width), int(size.height), kCCTexture2DPixelFormat_RGBA8888);
    if (!rt) return;
    rt->begin();
    scene->visit();
    rt->end();
    auto img = rt->newCCImage(true);
    if (!img) return;

    std::string safe = levelName;
    for (auto& c : safe) {
        if (std::string_view("\\/:*?\"<>|").find(c) != std::string_view::npos) c = '_';
    }
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    auto file = screenshotDir() / fmt::format("{}_{:04}{:02}{:02}-{:02}{:02}{:02}.png", safe,
        tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    bool ok = img->saveToFile(file.string().c_str(), false);
    img->release();
    Notification::create(ok ? (ja() ? "クリアのスクリーンショットを保存しました" : "Saved a screenshot")
                            : (ja() ? "スクリーンショットを保存できませんでした" : "Could not save screenshot"),
        ok ? NotificationIcon::Success : NotificationIcon::Error)->show();
}

// 遊んでいる時間を数えるノード（ポーズ中は数えない）
class PlayTimer : public CCNode {
public:
    std::string key;
    double unsaved = 0.0;

    static PlayTimer* create(std::string key) {
        auto ret = new PlayTimer();
        ret->key = std::move(key);
        ret->init();
        ret->autorelease();
        return ret;
    }

    bool init() override {
        if (!CCNode::init()) return false;
        this->scheduleUpdate();
        return true;
    }

    bool m_paused = false;
    float m_checkAcc = 1.f;

    void update(float dt) override {
        // ポーズ中かどうかの確認は 0.25 秒ごと（毎フレーム画面の部品を調べない）
        m_checkAcc += dt;
        if (m_checkAcc >= 0.25f) {
            m_checkAcc = 0.f;
            m_paused = false;
            if (auto scene = CCDirector::sharedDirector()->getRunningScene()) {
                for (auto child : CCArrayExt<CCNode*>(scene->getChildren())) {
                    if (typeinfo_cast<PauseLayer*>(child)) m_paused = true;
                }
            }
        }
        if (m_paused || dt <= 0.f || dt > 1.f) return;
        auto& s = stats();
        s.levels[key].seconds += dt;
        s.daySeconds += dt;
        unsaved += dt;
        if (unsaved >= 60.0) { // 1 分ごとに保存
            unsaved = 0.0;
            saveStats();
        }
    }
};

} // namespace

class $modify(STPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        if (level) {
            auto key = levelKey(level);
            stats().levels[key].name = level->m_levelName;
            this->addChild(PlayTimer::create(key));
        }
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        if (!m_level) return;
        auto& s = stats();
        s.levels[levelKey(m_level)].attempts += 1;
        s.dayAttempts += 1;
    }

    void levelComplete() {
        PlayLayer::levelComplete();
        saveStats();
        if (jp::flag("auto-screenshot") && m_level) {
            // クリアの文字が出るころに撮る
            std::string name = m_level->m_levelName;
            this->runAction(CCSequence::create(
                CCDelayTime::create(0.6f),
                CallFuncExt::create([name] { takeScreenshot(name); }),
                nullptr
            ));
        }
    }

    void onQuit() {
        saveStats();
        PlayLayer::onQuit();
    }
};

// メニューに出す記録のまとめ
std::string jpStatsSummary() {
    auto& s = stats();
    std::string out = ja()
        ? fmt::format("今日: 挑戦 {} 回 ／ プレイ {}", s.dayAttempts, formatTime(s.daySeconds))
        : fmt::format("Today: {} attempts / {} played", s.dayAttempts, formatTime(s.daySeconds));
    int total = 0;
    double totalSec = 0.0;
    for (auto const& [k, st] : s.levels) {
        total += st.attempts;
        totalSec += st.seconds;
    }
    out += ja() ? fmt::format("\n合計: 挑戦 {} 回 ／ プレイ {}（{} レベル）", total, formatTime(totalSec), s.levels.size())
                : fmt::format("\nTotal: {} attempts / {} played ({} levels)", total, formatTime(totalSec), s.levels.size());

    // よく遊んだレベル（時間順に 5 つ）
    std::vector<std::pair<std::string, LevelStat>> list(s.levels.begin(), s.levels.end());
    std::sort(list.begin(), list.end(), [](auto const& a, auto const& b) { return a.second.seconds > b.second.seconds; });
    if (!list.empty()) out += ja() ? "\nよく遊んだレベル:" : "\nMost played:";
    for (size_t i = 0; i < list.size() && i < 5; ++i) {
        auto const& st = list[i].second;
        out += fmt::format("\n  {}. {}  {} / {}", i + 1, st.name.empty() ? list[i].first : st.name,
            ja() ? fmt::format("{} 回", st.attempts) : fmt::format("{} att.", st.attempts), formatTime(st.seconds));
    }
    return out;
}

// レベル 1 つぶんの記録（詳細ポップアップ用）
std::string jpLevelStatsLine(GJGameLevel* level) {
    auto& s = stats();
    auto it = s.levels.find(levelKey(level));
    if (it == s.levels.end() || it->second.attempts == 0) return "";
    return ja() ? fmt::format("あなたの記録: 挑戦 {} 回 ／ プレイ {}", it->second.attempts, formatTime(it->second.seconds))
                : fmt::format("Your stats: {} attempts / {} played", it->second.attempts, formatTime(it->second.seconds));
}

void jpOpenScreenshotFolder() {
    auto dir = screenshotDir();
    utils::file::openFolder(dir.string());
}
