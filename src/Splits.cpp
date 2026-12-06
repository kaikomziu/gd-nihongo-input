// プラットフォーマーの区間タイムと理論値
//
// ノーマルモード（練習・開始位置なし）でチェックポイントを通るたびに、そこまでのタイムと自己ベストとの差を出す。
// 区間（前のチェックポイントから今のチェックポイントまで）ごとのベストも残し、その合計を「理論値」とする。
// チェックポイントは位置（x,y）で見分ける。保存は saved value「splits:<レベル>」（JSON）。
//   cum   … チェックポイントごとの、そこまでのベストのタイム
//   seg   … チェックポイントごとの、区間のベスト（最後の区間は "finish"）
//   route … いちばん速くクリアしたときに通ったチェックポイントの順
//   best  … クリアのベストタイム
#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include "Cfg.hpp"

using namespace geode::prelude;

namespace {

bool ja() { return jp::flag("translate"); }

std::string levelKey(GJGameLevel* level) {
    int id = level->m_levelID.value();
    if (level->m_levelType == GJLevelType::Main) return fmt::format("splits:main:{}", id);
    if (id > 0) return fmt::format("splits:{}", id);
    return "splits:local:" + std::string(level->m_levelName);
}

std::string cpKey(GameObject* obj) {
    auto p = obj->getPosition();
    return fmt::format("{},{}", int(std::round(p.x)), int(std::round(p.y)));
}

// 「1:23.45」
std::string fmtTime(double t) {
    int m = int(t) / 60;
    double s = t - m * 60;
    return m > 0 ? fmt::format("{}:{:05.2f}", m, s) : fmt::format("{:.2f}", s);
}

std::string fmtDiff(double d) { return fmt::format("{}{:.2f}", d < 0 ? "-" : "+", std::abs(d)); }

// この挑戦の様子
bool g_active = false;
double g_lastTime = 0.0;   // 前に見たタイム（タイムが戻ったら新しい挑戦）
double g_lastCpTime = 0.0; // 前のチェックポイントを通ったときのタイム
std::vector<std::string> g_route;

matjson::Value loadData(GJGameLevel* level) {
    auto v = Mod::get()->getSavedValue<matjson::Value>(levelKey(level), matjson::makeObject({}));
    if (!v.isObject()) v = matjson::makeObject({});
    if (!v["cum"].isObject()) v["cum"] = matjson::makeObject({});
    if (!v["seg"].isObject()) v["seg"] = matjson::makeObject({});
    return v;
}

// 理論値（ベストのときの道順で、区間のベストを足したもの）。わからなければ 0
double theoretical(matjson::Value const& data) {
    auto route = data["route"].asArray();
    if (!route) return 0.0;
    double sum = 0.0;
    for (auto const& k : route.unwrap()) {
        auto key = k.asString().unwrapOr("");
        auto seg = data["seg"][key].asDouble();
        if (!seg) return 0.0;
        sum += seg.unwrap();
    }
    auto fin = data["seg"]["finish"].asDouble();
    if (!fin) return 0.0;
    return sum + fin.unwrap();
}

class SplitLabel : public CCNode {
    CCLabelBMFont* m_main = nullptr;
    CCLabelBMFont* m_sub = nullptr;

public:
    static SplitLabel* create() {
        auto ret = new SplitLabel();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool init() override {
        if (!CCNode::init()) return false;
        this->setID("splits"_spr);
        auto win = CCDirector::sharedDirector()->getWinSize();
        m_main = CCLabelBMFont::create("", "bigFont.fnt");
        m_main->setScale(0.42f);
        m_main->setPosition({win.width / 2, win.height - 52.f});
        this->addChild(m_main);
        m_sub = CCLabelBMFont::create("", "chatFont.fnt");
        m_sub->setScale(0.55f);
        m_sub->setPosition({win.width / 2, win.height - 68.f});
        this->addChild(m_sub);
        return true;
    }

    // diff: ベストとの差（ベストがなければ NaN）
    void show(std::string const& main, double diff, std::string const& sub, float hold = 2.5f) {
        m_main->setString(main.c_str());
        m_main->setColor(std::isnan(diff) ? ccColor3B{255, 255, 255} : diff <= 0 ? ccColor3B{120, 230, 140} : ccColor3B{255, 130, 120});
        m_sub->setString(sub.c_str());
        for (auto l : {m_main, m_sub}) {
            l->stopAllActions();
            l->setOpacity(255);
            l->runAction(CCSequence::create(CCDelayTime::create(hold), CCFadeOut::create(0.4f), nullptr));
        }
    }
};

SplitLabel* labelOf(PlayLayer* pl) { return typeinfo_cast<SplitLabel*>(pl->getChildByID("splits"_spr)); }

// 新しい挑戦か（タイムが戻った）を確かめて、必要なら初期化
void checkNewRun(PlayLayer* pl) {
    double t = pl->m_attemptTime;
    if (t + 0.01 < g_lastTime || t < 0.05) {
        g_route.clear();
        g_lastCpTime = 0.0;
    }
    g_lastTime = t;
}

} // namespace

class $modify(SPLPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        g_active = m_isPlatformer && jp::flag("plat-splits");
        g_route.clear();
        g_lastTime = g_lastCpTime = 0.0;
        if (g_active) {
            if (auto l = SplitLabel::create()) this->addChild(l, 1001);
        }
        return true;
    }

    bool countable() { return g_active && !m_isPracticeMode && !m_isTestMode && !m_startPosObject; }

    void checkpointActivated(CheckpointGameObject* obj) {
        PlayLayer::checkpointActivated(obj);
        if (!countable() || !obj) return;
        checkNewRun(this);
        auto key = cpKey(obj);
        if (std::find(g_route.begin(), g_route.end(), key) != g_route.end()) return; // 同じチェックポイントの 2 回目
        double t = m_attemptTime;
        double seg = t - g_lastCpTime;
        g_lastCpTime = t;
        g_route.push_back(key);

        auto data = loadData(m_level);
        double diff = std::nan("");
        if (auto best = data["cum"][key].asDouble()) diff = t - best.unwrap();
        if (std::isnan(diff) || diff < 0) data["cum"][key] = t;
        double segDiff = std::nan("");
        if (auto bs = data["seg"][key].asDouble()) segDiff = seg - bs.unwrap();
        if (std::isnan(segDiff) || segDiff < 0) data["seg"][key] = seg;
        Mod::get()->setSavedValue(levelKey(m_level), data);

        auto main = fmt::format("CP {}   {}{}", g_route.size(), fmtTime(t), std::isnan(diff) ? "" : "   " + fmtDiff(diff));
        auto sub = std::isnan(segDiff)
            ? (ja() ? fmt::format("区間 {}", fmtTime(seg)) : fmt::format("Segment {}", fmtTime(seg)))
            : (ja() ? fmt::format("区間 {}（ベストと {}）", fmtTime(seg), fmtDiff(segDiff)) : fmt::format("Segment {} ({} vs best)", fmtTime(seg), fmtDiff(segDiff)));
        if (auto l = labelOf(this)) l->show(main, diff, sub);
    }

    void levelComplete() {
        bool count = countable();
        double t = m_attemptTime;
        PlayLayer::levelComplete();
        if (!count || m_isPracticeMode) return;
        checkNewRun(this);
        double seg = t - g_lastCpTime;
        auto data = loadData(m_level);
        double diff = std::nan("");
        if (auto best = data["best"].asDouble()) diff = t - best.unwrap();
        if (std::isnan(diff) || diff < 0) {
            data["best"] = t;
            auto route = matjson::Value::array();
            for (auto const& k : g_route) route.push(k);
            data["route"] = route;
        }
        if (auto bs = data["seg"]["finish"].asDouble(); !bs || seg < bs.unwrap()) data["seg"]["finish"] = seg;
        Mod::get()->setSavedValue(levelKey(m_level), data);

        double theo = theoretical(data);
        double best = data["best"].asDouble().unwrapOr(t);
        auto main = ja() ? fmt::format("クリア {}{}", fmtTime(t), std::isnan(diff) ? "" : "   " + fmtDiff(diff))
                         : fmt::format("Clear {}{}", fmtTime(t), std::isnan(diff) ? "" : "   " + fmtDiff(diff));
        auto sub = theo > 0
            ? (ja() ? fmt::format("ベスト {}   理論値 {}（あと {:.2f} 秒縮められる）", fmtTime(best), fmtTime(theo), std::max(0.0, best - theo))
                    : fmt::format("Best {}   Sum of best {} ({:.2f}s to gain)", fmtTime(best), fmtTime(theo), std::max(0.0, best - theo)))
            : (ja() ? fmt::format("ベスト {}", fmtTime(best)) : fmt::format("Best {}", fmtTime(best)));
        if (auto l = labelOf(this)) l->show(main, diff, sub, 6.f);
    }
};

// メニュー・K++ ツール用: そのレベルのベストと理論値（なければ 0）
std::pair<double, double> jpSplitsBest(GJGameLevel* level) {
    if (!level) return {0.0, 0.0};
    auto data = loadData(level);
    return {data["best"].asDouble().unwrapOr(0.0), theoretical(data)};
}
