// レベルの成長日記
//
// ノーマルモードで 0% から遊んだ挑戦の結果（死んだ％・クリアは 100%）を、レベルごと・日ごとに
// 「その日のベスト」と「挑戦回数」で残す。レベル画面の K++ ツールの「成長日記」でグラフにする。
// 保存は saved value「diary:<レベル>」に「YYYY-MM-DD,ベスト,回数」の一覧（最大 120 日）。
#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>

#include "Cfg.hpp"

using namespace geode::prelude;

namespace {

bool ja() { return jp::flag("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

struct Day {
    std::string date; // YYYY-MM-DD
    int best = 0;
    int attempts = 0;
};

std::string levelKey(GJGameLevel* level) {
    int id = level->m_levelID.value();
    if (level->m_levelType == GJLevelType::Main) return fmt::format("diary:main:{}", id);
    if (id > 0) return fmt::format("diary:{}", id);
    return "diary:local:" + std::string(level->m_levelName);
}

std::string today() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    return fmt::format("{:04}-{:02}-{:02}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}

std::vector<Day> loadDays(GJGameLevel* level) {
    std::vector<Day> out;
    for (auto const& line : Mod::get()->getSavedValue<std::vector<std::string>>(levelKey(level), {})) {
        auto a = line.find(','), b = line.find(',', a + 1);
        if (a == std::string::npos || b == std::string::npos) continue;
        out.push_back({line.substr(0, a), std::atoi(line.substr(a + 1, b - a - 1).c_str()), std::atoi(line.substr(b + 1).c_str())});
    }
    return out;
}

void saveDays(GJGameLevel* level, std::vector<Day> const& days) {
    std::vector<std::string> lines;
    size_t start = days.size() > 120 ? days.size() - 120 : 0;
    for (size_t i = start; i < days.size(); ++i) lines.push_back(fmt::format("{},{},{}", days[i].date, days[i].best, days[i].attempts));
    Mod::get()->setSavedValue(levelKey(level), lines);
}

// 1 回の挑戦の結果を書く
void record(GJGameLevel* level, int percent) {
    if (!level) return;
    auto days = loadDays(level);
    auto d = today();
    if (days.empty() || days.back().date != d) days.push_back({d, 0, 0});
    days.back().best = std::max(days.back().best, std::clamp(percent, 0, 100));
    days.back().attempts += 1;
    saveDays(level, days);
}

// ---------- Death Tracker（elohmrow.death_tracker）の記録 ----------
// Death Tracker の levels\<レベルID>\general.dt にある {"deaths": {"％": 回数}} を読む（オンラインのレベルだけ）
std::map<int, int> deathTrackerDeaths(GJGameLevel* level) {
    std::map<int, int> out;
    auto dt = Loader::get()->getLoadedMod("elohmrow.death_tracker");
    if (!dt || !level || level->m_levelID.value() <= 0 || level->m_levelType == GJLevelType::Main) return out;
    auto file = std::filesystem::path(dt->getSaveDir().native()) / "levels" / std::to_string(level->m_levelID.value()) / "general.dt";
    std::ifstream in(file, std::ios::binary);
    if (!in) return out;
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto json = matjson::parse(text);
    if (!json) return out;
    auto deaths = json.unwrap()["deaths"];
    if (!deaths.isObject()) return out;
    for (auto const& [k, v] : deaths) {
        int pct = std::atoi(k.c_str());
        int n = int(v.asInt().unwrapOr(0));
        if (pct >= 0 && pct <= 100 && n > 0) out[pct] += n;
    }
    return out;
}

class DeathTrackerPopup : public Popup {
    bool init(GJGameLevel* level, std::map<int, int> const& deaths) {
        if (!Popup::init(400.f, 230.f, "GJ_square05.png")) return false;
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(tr("Death Tracker の記録", "Death Tracker data"), "goldFont.fnt");
        title->setScale(0.6f);
        title->setPosition({size.width / 2, size.height - 18.f});
        m_mainLayer->addChild(title);
        int maxN = 1, total = 0, worst = 0, worstN = 0;
        for (auto const& [p, n] : deaths) {
            maxN = std::max(maxN, n);
            total += n;
            if (n > worstN) { worstN = n; worst = p; }
        }
        // ％ごとの棒（0〜100%）
        float gx = 20.f, gy = 44.f, gw = size.width - 40.f, gh = size.height - 100.f;
        auto draw = CCDrawNode::create();
        m_mainLayer->addChild(draw);
        draw->drawSegment({gx, gy}, {gx + gw, gy}, 0.5f, {1, 1, 1, 0.35f});
        float bw = gw / 101.f;
        for (auto const& [p, n] : deaths) {
            float x = gx + bw * p;
            float h = gh * float(n) / float(maxN);
            CCPoint verts[4] = {{x, gy}, {x + bw * 0.8f, gy}, {x + bw * 0.8f, gy + h}, {x, gy + h}};
            bool isWorst = p == worst;
            ccColor4F c = isWorst ? ccColor4F{1.f, 0.4f, 0.4f, 1.f} : ccColor4F{1.f, 0.47f, 0.67f, 0.9f};
            draw->drawPolygon(verts, 4, c, 0.f, c);
        }
        for (int p = 0; p <= 100; p += 25) {
            auto l = CCLabelBMFont::create(fmt::format("{}%", p).c_str(), "chatFont.fnt");
            l->setScale(0.4f);
            l->setColor({170, 170, 185});
            l->setPosition({gx + bw * p, gy - 9.f});
            m_mainLayer->addChild(l);
        }
        auto summary = ja() ? fmt::format("合計 {} 回  ／  いちばん多いのは {}%（{} 回）", total, worst, worstN)
                            : fmt::format("{} deaths  /  most at {}% ({})", total, worst, worstN);
        auto sl = CCLabelBMFont::create(summary.c_str(), "chatFont.fnt");
        sl->setScale(0.5f);
        sl->setPosition({size.width / 2, 18.f});
        m_mainLayer->addChild(sl);
        return true;
    }

public:
    static DeathTrackerPopup* create(GJGameLevel* level, std::map<int, int> const& deaths) {
        auto ret = new DeathTrackerPopup();
        if (ret->init(level, deaths)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

bool g_countThis = false; // この挑戦を日記に数えるか（0% からのノーマルモード）

// ---------- グラフ ----------
class DiaryPopup : public Popup {
    Ref<GJGameLevel> m_level;

    bool init(GJGameLevel* level) {
        if (!Popup::init(400.f, 250.f, "GJ_square05.png")) return false;
        m_level = level;
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(tr("成長日記", "Progress diary"), "goldFont.fnt");
        title->setScale(0.62f);
        title->setPosition({size.width / 2, size.height - 18.f});
        m_mainLayer->addChild(title);
        auto sub = CCLabelBMFont::create(std::string(level->m_levelName).c_str(), "chatFont.fnt");
        sub->setScale(0.5f);
        sub->setColor({170, 170, 185});
        sub->setPosition({size.width / 2, size.height - 34.f});
        m_mainLayer->addChild(sub);

        // Death Tracker が入っていて記録があれば、そのグラフを開くボタン（右上）
        if (!deathTrackerDeaths(level).empty()) {
            auto menu = CCMenu::create();
            menu->setPosition({0, 0});
            m_mainLayer->addChild(menu, 5);
            auto spr = ButtonSprite::create("Death Tracker", "bigFont.fnt", "GJ_button_04.png", 0.6f);
            spr->setScale(0.38f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(DiaryPopup::onDeathTracker));
            btn->setPosition({size.width - 56.f, size.height - 18.f});
            menu->addChild(btn);
        }

        auto days = loadDays(level);
        if (days.empty()) {
            auto l = CCLabelBMFont::create(tr("まだ記録がありません。\nノーマルモードで 0% から遊ぶと、日ごとのベストが残ります。",
                                              "No records yet.\nPlay in normal mode from 0% to record your daily best."), "chatFont.fnt");
            l->setScale(0.55f);
            l->setAlignment(kCCTextAlignmentCenter);
            l->setPosition({size.width / 2, size.height / 2});
            m_mainLayer->addChild(l);
            return true;
        }
        // 直近 14 日分
        size_t start = days.size() > 14 ? days.size() - 14 : 0;
        std::vector<Day> shown(days.begin() + long(start), days.end());

        float gx = 44.f, gy = 46.f, gw = size.width - 70.f, gh = size.height - 104.f;
        auto draw = CCDrawNode::create();
        m_mainLayer->addChild(draw);
        // 目盛り（0・25・50・75・100%）
        for (int p = 0; p <= 100; p += 25) {
            float y = gy + gh * p / 100.f;
            draw->drawSegment({gx, y}, {gx + gw, y}, 0.4f, {1, 1, 1, p == 0 ? 0.35f : 0.12f});
            auto l = CCLabelBMFont::create(fmt::format("{}%", p).c_str(), "chatFont.fnt");
            l->setScale(0.4f);
            l->setAnchorPoint({1.f, 0.5f});
            l->setColor({170, 170, 185});
            l->setPosition({gx - 4.f, y});
            m_mainLayer->addChild(l);
        }
        int n = int(shown.size());
        float step = n > 1 ? gw / float(n - 1) : 0.f;
        CCPoint prev{};
        int overall = 0;
        for (int i = 0; i < n; ++i) {
            float x = n > 1 ? gx + step * i : gx + gw / 2;
            float y = gy + gh * shown[i].best / 100.f;
            CCPoint pt{x, y};
            if (i > 0) draw->drawSegment(prev, pt, 1.2f, {1.f, 0.47f, 0.67f, 1.f});
            bool record = shown[i].best > overall;
            overall = std::max(overall, shown[i].best);
            draw->drawDot(pt, record ? 3.2f : 2.4f, record ? ccColor4F{1.f, 0.84f, 0.27f, 1.f} : ccColor4F{1.f, 0.47f, 0.67f, 1.f});
            prev = pt;
            // 日付と、その日のベスト
            auto date = CCLabelBMFont::create(shown[i].date.substr(5).c_str(), "chatFont.fnt");
            date->setScale(0.36f);
            date->setColor({170, 170, 185});
            date->setPosition({x, gy - 9.f});
            m_mainLayer->addChild(date);
            auto val = CCLabelBMFont::create(fmt::format("{}", shown[i].best).c_str(), "chatFont.fnt");
            val->setScale(0.38f);
            val->setPosition({x, y + 8.f});
            m_mainLayer->addChild(val);
        }
        // まとめ: はじめの日 → 今日、合計の挑戦回数
        int totalAttempts = 0;
        for (auto const& d : days) totalAttempts += d.attempts;
        auto summary = ja()
            ? fmt::format("{} は {}%  →  {} は {}%   ／   {} 日・{} 回", days.front().date.substr(5), days.front().best, days.back().date.substr(5), days.back().best, days.size(), totalAttempts)
            : fmt::format("{}: {}%  ->  {}: {}%   /   {} days, {} attempts", days.front().date.substr(5), days.front().best, days.back().date.substr(5), days.back().best, days.size(), totalAttempts);
        auto sl = CCLabelBMFont::create(summary.c_str(), "chatFont.fnt");
        sl->setScale(0.48f);
        sl->setPosition({size.width / 2, 18.f});
        m_mainLayer->addChild(sl);
        return true;
    }

    void onDeathTracker(CCObject*) {
        auto deaths = deathTrackerDeaths(m_level);
        if (deaths.empty()) return;
        if (auto p = DeathTrackerPopup::create(m_level, deaths)) p->show();
    }

public:
    static DiaryPopup* create(GJGameLevel* level) {
        auto ret = new DiaryPopup();
        if (ret->init(level)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

} // namespace

void jpOpenDiary(GJGameLevel* level) {
    if (!level) return;
    if (auto p = DiaryPopup::create(level)) p->show();
}

class $modify(DYPlayLayer, PlayLayer) {
    void resetLevel() {
        PlayLayer::resetLevel();
        g_countThis = !m_isPracticeMode && !m_isTestMode && !m_startPosObject;
    }

    void togglePracticeMode(bool practice) {
        PlayLayer::togglePracticeMode(practice);
        if (practice) g_countThis = false;
    }

    void destroyPlayer(PlayerObject* player, GameObject* obj) {
        bool wasDead = m_playerDied;
        PlayLayer::destroyPlayer(player, obj);
        if (wasDead || !m_playerDied || !g_countThis) return; // Noclip などで死ななかった
        g_countThis = false;
        record(m_level, this->getCurrentPercentInt());
    }

    void levelComplete() {
        bool count = g_countThis && !m_isPracticeMode;
        PlayLayer::levelComplete();
        g_countThis = false;
        if (count && !m_isPracticeMode) record(m_level, 100);
    }
};
