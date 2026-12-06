// クリアのリプレイ（記録・保存・再生・書き出し）
//
// 記録: ノーマルモードで 0% から遊んでいるあいだ、ボタンを押した・離したステップ（m_currentProgress）を覚える。
//   クリアしたら、その挑戦の入力を MOD のセーブフォルダの replays に .kpr ファイルとして保存する。
// 再生: レベル画面の「リプレイ」から選ぶと、同じステップで同じ入力を入れてクリアを再現する。
//   再生中は自分の入力は無視し、記録にも残らない（練習クリア扱い）。
// 書き出し: replays フォルダの .kpr を友だちに送り、相手の replays に置けば再生できる。
// マイク: 設定 replay-mic が ON なら、記録中の挑戦のマイクの音も録り、同じ名前の .wav に保存する。
//   再生するときに .wav があれば、入力と一緒に声も流す。
#include <Geode/Geode.hpp>

#include "Cfg.hpp"
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/NineSlice.hpp>

#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace geode::prelude;

// MicRecorder.cpp
bool jpMicStart();
void jpMicClear();
void jpMicTick();
void jpMicStop();
bool jpMicRecording();
bool jpMicSaveWav(std::filesystem::path const& path);

// VideoExport.cpp
bool jpExportActive();
bool jpExportArmed();
void jpExportArm(std::filesystem::path const& out);
void jpExportDisarm();
void jpExportStart();
void jpExportFinish(bool completed);
void jpExportEnsureFfmpeg(std::function<void()> then);

namespace {

bool ja() { return jp::flag("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

struct Input {
    unsigned tick;
    bool down;
    int button;
    bool p1;
    double time = -1.0; // 押した・離した時刻（挑戦の始めからの秒。古いリプレイにはない）
};

struct ReplayFile {
    int levelId = 0;
    std::string levelName;
    std::string date;
    std::vector<Input> inputs;
    std::filesystem::path path;
    std::filesystem::path wav; // マイクの音（なければ空）
    bool main = false;         // 公式レベルのリプレイか（ID がオンラインのレベルとぶつからないように）
    double totalTime = -1.0;   // クリアまでの時間（秒。古いリプレイにはない）
};

bool isMainLevel(GJGameLevel* level) { return level && level->m_levelType == GJLevelType::Main; }

std::filesystem::path replayDir() {
    auto dir = std::filesystem::path(Mod::get()->getSaveDir().native()) / "replays";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

// 記録中の入力と、再生中のリプレイ
std::vector<Input> g_recording;
bool g_recordValid = false;      // この挑戦は 0% からのノーマルモードか
std::vector<Input> g_playback;   // 再生する入力
size_t g_playIndex = 0;
bool g_playing = false;          // 再生中か
bool g_injecting = false;        // 自分で入力を入れているところ
std::vector<Input> g_pending;    // 次にレベルを始めたら再生する入力
std::filesystem::path g_pendingWav; // 次に再生する声
double g_pendingTotal = -1.0;       // 次に再生するリプレイの全体の時間
double g_playTotal = -1.0;          // 再生中のリプレイの全体の時間
std::filesystem::path g_playWav;    // 再生中のリプレイの声

// 再生中の声（FMOD）
FMOD::Sound* g_voice = nullptr;
FMOD::Channel* g_voiceCh = nullptr;
bool g_voiceStarted = false;     // この挑戦で声を流し始めたか
bool g_micWarned = false;        // マイクが使えないと知らせたか
bool g_exportCompleted = false;  // 書き出し中のリプレイがクリアまで行ったか

void stopVoice(bool release) {
    if (g_voiceCh) {
        g_voiceCh->stop();
        g_voiceCh = nullptr;
    }
    g_voiceStarted = false;
    if (release && g_voice) {
        g_voice->release();
        g_voice = nullptr;
    }
}

void startVoice() {
    g_voiceStarted = true;
    if (g_playWav.empty()) return;
    auto engine = FMODAudioEngine::sharedEngine();
    if (!engine || !engine->m_system) return;
    if (!g_voice) {
        auto u8 = g_playWav.u8string();
        std::string path(reinterpret_cast<char const*>(u8.data()), u8.size());
        if (engine->m_system->createSound(path.c_str(), FMOD_DEFAULT | FMOD_CREATESAMPLE, nullptr, &g_voice) != FMOD_OK) {
            g_voice = nullptr;
            return;
        }
    }
    // GD の音と同じグループで鳴らす（スピードハックや mp4 の倍速の速さ・高さに合わせる）
    engine->m_system->playSound(g_voice, engine->m_globalChannel, false, &g_voiceCh);
    if (g_voiceCh) g_voiceCh->setVolume(float(std::clamp(jp::num("replay-mic-volume"), 0.0, 2.0)));
}

bool saveReplay(GJGameLevel* level, std::vector<Input> const& inputs, double totalTime, std::filesystem::path* saved = nullptr) {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    auto date = fmt::format("{:04}-{:02}-{:02} {:02}:{:02}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
    std::string safe = level->m_levelName;
    for (auto& c : safe) if (std::string_view("\\/:*?\"<>| ").find(c) != std::string_view::npos) c = '_';
    auto file = replayDir() / fmt::format("{}_{}_{:04}{:02}{:02}-{:02}{:02}{:02}.kpr", level->m_levelID.value(), safe,
        tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    if (saved) *saved = file;
    std::ofstream out(file, std::ios::binary);
    if (!out) return false;
    out << "karuwaka-replay 1\n";
    out << "level " << level->m_levelID.value() << "\n";
    if (isMainLevel(level)) out << "main 1\n";
    out << "name " << std::string(level->m_levelName) << "\n";
    out << "date " << date << "\n";
    out << fmt::format("time {:.3f}\n", totalTime);
    for (auto const& in : inputs) out << fmt::format("{} {} {} {} {:.4f}\n", in.tick, in.down ? 1 : 0, in.button, in.p1 ? 1 : 0, in.time);
    return out.good();
}

std::optional<ReplayFile> loadReplay(std::filesystem::path const& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::string line;
    if (!std::getline(in, line) || !line.starts_with("karuwaka-replay")) return std::nullopt;
    ReplayFile r;
    r.path = path;
    std::error_code ec;
    if (auto wav = std::filesystem::path(path).replace_extension(".wav"); std::filesystem::exists(wav, ec)) r.wav = wav;
    while (std::getline(in, line)) {
        if (line.starts_with("level ")) r.levelId = std::atoi(line.c_str() + 6);
        else if (line.starts_with("name ")) r.levelName = line.substr(5);
        else if (line.starts_with("date ")) r.date = line.substr(5);
        else if (line.starts_with("main ")) r.main = true;
        else if (line.starts_with("time ")) r.totalTime = std::atof(line.c_str() + 5);
        else {
            std::istringstream ls(line);
            unsigned tick;
            int down, button, p1;
            if (ls >> tick >> down >> button >> p1) {
                double time = -1.0;
                if (!(ls >> time)) time = -1.0;
                r.inputs.push_back({tick, down != 0, button, p1 != 0, time});
            }
        }
    }
    return r;
}

std::vector<ReplayFile> replaysFor(GJGameLevel* level) {
    std::vector<ReplayFile> out;
    std::error_code ec;
    for (auto const& e : std::filesystem::directory_iterator(replayDir(), ec)) {
        if (e.path().extension() != ".kpr") continue;
        auto r = loadReplay(e.path());
        if (!r) continue;
        bool match = level->m_levelID.value() > 0 ? (r->levelId == level->m_levelID.value() && (r->main == isMainLevel(level) || r->levelName == std::string(level->m_levelName)))
                                                  : r->levelName == std::string(level->m_levelName);
        if (match) out.push_back(std::move(*r));
    }
    std::sort(out.begin(), out.end(), [](auto const& a, auto const& b) { return a.date > b.date; });
    return out;
}

// ---------- リプレイの一覧 ----------
class ReplayPopup : public Popup {
    Ref<GJGameLevel> m_level;
    std::vector<ReplayFile> m_list;

    bool init(GJGameLevel* level) {
        if (!Popup::init(360.f, 240.f, "GJ_square05.png")) return false;
        m_level = level;
        m_list = replaysFor(level);
        auto size = m_mainLayer->getContentSize();
        auto title = CCLabelBMFont::create(tr("クリアのリプレイ", "Clear replays"), "goldFont.fnt");
        title->setScale(0.65f);
        title->setPosition({size.width / 2, size.height - 20.f});
        m_mainLayer->addChild(title);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu, 2);

        if (m_list.empty()) {
            auto l = CCLabelBMFont::create(tr("まだリプレイがありません。\nノーマルモードで 0% からクリアすると保存されます。",
                                              "No replays yet.\nBeat the level in normal mode from 0% to save one."), "chatFont.fnt");
            l->setScale(0.6f);
            l->setAlignment(kCCTextAlignmentCenter);
            l->setPosition({size.width / 2, size.height / 2 + 6.f});
            m_mainLayer->addChild(l);
        }
        float y = size.height - 50.f;
        for (size_t i = 0; i < m_list.size() && i < 6; ++i) {
            auto plate = NineSlice::create("square02b_001.png");
            plate->setContentSize({size.width - 24.f, 24.f});
            plate->setColor({0, 0, 0});
            plate->setOpacity(90);
            plate->setAnchorPoint({0.f, 0.5f});
            plate->setPosition({12.f, y});
            m_mainLayer->addChild(plate);
            auto l = CCLabelBMFont::create(fmt::format("{}   {} {}{}", m_list[i].date, m_list[i].inputs.size(),
                ja() ? "回の入力" : "inputs", m_list[i].wav.empty() ? "" : (ja() ? "   ＋声" : "   + voice")).c_str(), "chatFont.fnt");
            l->setScale(0.55f);
            l->setAnchorPoint({0.f, 0.5f});
            l->setPosition({20.f, y});
            m_mainLayer->addChild(l);
            auto spr = ButtonSprite::create(tr("再生", "Play"), "bigFont.fnt", "GJ_button_01.png", 0.6f);
            spr->setScale(0.4f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(ReplayPopup::onPlay));
            btn->setTag(int(i));
            btn->setPosition({size.width - 40.f, y});
            menu->addChild(btn);
            // mp4 に書き出す（再生しながら録る）
            auto mp4Spr = ButtonSprite::create("mp4", "bigFont.fnt", "GJ_button_02.png", 0.6f);
            mp4Spr->setScale(0.4f);
            auto mp4Btn = CCMenuItemSpriteExtra::create(mp4Spr, this, menu_selector(ReplayPopup::onExport));
            mp4Btn->setTag(int(i));
            mp4Btn->setPosition({size.width - 88.f, y});
            menu->addChild(mp4Btn);
            y -= 28.f;
        }

        // 下: フォルダを開く（書き出し・読み込み用）
        auto folderSpr = ButtonSprite::create(tr("フォルダを開く（書き出し・読み込み）", "Open folder (export / import)"), "goldFont.fnt", "GJ_button_04.png", 0.8f);
        folderSpr->setScale(0.5f);
        auto folderBtn = CCMenuItemSpriteExtra::create(folderSpr, this, menu_selector(ReplayPopup::onFolder));
        folderBtn->setPosition({size.width / 2, 24.f});
        menu->addChild(folderBtn);
        handleTouchPriority(this);
        return true;
    }

    void onPlay(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        if (i < 0 || size_t(i) >= m_list.size()) return;
        g_pending = m_list[i].inputs;
        g_pendingWav = m_list[i].wav;
        g_pendingTotal = m_list[i].totalTime;
        Ref<GJGameLevel> level = m_level;
        this->onClose(nullptr);
        CCDirector::sharedDirector()->replaceScene(CCTransitionFade::create(0.5f, PlayLayer::scene(level, false)));
    }

    void onExport(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        if (i < 0 || size_t(i) >= m_list.size()) return;
        auto replay = m_list[i];
        Ref<GJGameLevel> level = m_level;
        Ref<ReplayPopup> self = this;
        jpExportEnsureFfmpeg([replay, level, self] {
            auto out = std::filesystem::path(replay.path).replace_extension(".mp4");
            jpExportArm(out);
            g_pending = replay.inputs;
            g_pendingWav = replay.wav;
            g_pendingTotal = replay.totalTime;
            self->onClose(nullptr);
            CCDirector::sharedDirector()->replaceScene(CCTransitionFade::create(0.5f, PlayLayer::scene(level, false)));
        });
    }

    void onFolder(CCObject*) { utils::file::openFolder(replayDir().string()); }

public:
    static ReplayPopup* create(GJGameLevel* level) {
        auto ret = new ReplayPopup();
        if (ret->init(level)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

} // namespace

// 手本にするリプレイ（そのレベルのいちばん新しいもの）の、P1 がジャンプを押したステップの一覧
std::vector<unsigned> jpReferencePresses(GJGameLevel* level) {
    std::vector<unsigned> out;
    if (!level) return out;
    auto list = replaysFor(level);
    if (list.empty()) return out;
    for (auto const& in : list.front().inputs) {
        if (in.down && in.button == 1 && in.p1) out.push_back(in.tick);
    }
    return out;
}

// 手本のリプレイの、P1 がジャンプを押した時刻（秒）。時刻のない古いリプレイなら空
std::vector<double> jpReferencePressTimes(GJGameLevel* level) {
    std::vector<double> out;
    if (!level) return out;
    auto list = replaysFor(level);
    if (list.empty()) return out;
    for (auto const& in : list.front().inputs) {
        if (!(in.down && in.button == 1 && in.p1)) continue;
        if (in.time < 0) return {};
        out.push_back(in.time);
    }
    return out;
}

// 再生中のリプレイの全体の時間（秒。わからなければ -1）
double jpReplayTotalTime() { return g_playTotal; }

// 再生中のリプレイで、ある時刻（秒）に当たるステップ。時刻のない古いリプレイなら -1
// 入力の時刻のあいだはまっすぐつなぎ、最後の入力のあとは同じ割合でのばす
long long jpReplayTickForTime(double t) {
    Input const* prev = nullptr;
    for (auto const& in : g_playback) {
        if (in.time < 0) return -1;
        if (in.time >= t) {
            if (!prev || in.time - prev->time < 1e-6) return in.tick;
            double f = (t - prev->time) / (in.time - prev->time);
            return (long long)(prev->tick + f * (double(in.tick) - prev->tick));
        }
        prev = &in;
    }
    if (!prev) return t <= 0 ? 0 : -1;
    double rate = prev->time > 0.01 ? double(prev->tick) / prev->time : 240.0;
    return (long long)(prev->tick + (t - prev->time) * rate);
}

// 再生中のリプレイの最後の入力のステップ（再生バーの長さに使う）
unsigned jpReplayLastTick() { return g_playback.empty() ? 0 : g_playback.back().tick; }

// リプレイを再生中か（記録しない判定・表示で使う）
bool jpReplayPlaying() { return g_playing; }

void jpOpenReplays(GJGameLevel* level) {
    if (!level) return;
    if (auto p = ReplayPopup::create(level)) p->show();
}

class $modify(RPBaseLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        auto pl = PlayLayer::get();
        if (g_playing && !g_injecting && pl == static_cast<GJBaseGameLayer*>(this)) return; // 再生中は自分の入力を無視
        if (pl == static_cast<GJBaseGameLayer*>(this) && !g_playing && g_recordValid) {
            g_recording.push_back({m_gameState.m_currentProgress, down, button, isPlayer1, pl->m_attemptTime});
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (PlayLayer::get() == static_cast<GJBaseGameLayer*>(this)) {
            if (g_recordValid) jpMicTick();
            // 声は挑戦の最初のステップから流す（録音も最初のステップから始まる）
            if (g_playing && !g_voiceStarted) {
                // mp4 の書き出しも、声と同じ最初のステップから録る
                if (jpExportArmed()) {
                    g_exportCompleted = false;
                    jpExportStart();
                }
                startVoice();
            }
        }
        if (g_playing && PlayLayer::get() == static_cast<GJBaseGameLayer*>(this)) {
            unsigned now = m_gameState.m_currentProgress;
            while (g_playIndex < g_playback.size() && g_playback[g_playIndex].tick <= now) {
                auto const& in = g_playback[g_playIndex++];
                g_injecting = true;
                this->handleButton(in.down, in.button, in.p1);
                g_injecting = false;
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

class $modify(RPPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        g_playing = !g_pending.empty();
        g_playback = std::move(g_pending);
        g_pending.clear();
        stopVoice(true);
        g_playWav = g_playing ? std::move(g_pendingWav) : std::filesystem::path();
        g_pendingWav.clear();
        g_playTotal = g_playing ? g_pendingTotal : -1.0;
        g_pendingTotal = -1.0;
        g_playIndex = 0;
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        g_recording.clear();
        g_recordValid = !m_isPracticeMode && !m_isTestMode && !g_playing;
        // マイクを録る（記録する挑戦のときだけ）
        if (jp::flag("replay-mic") && jp::flag("save-replays") && !g_playing) {
            if (!jpMicStart() && !g_micWarned) {
                g_micWarned = true;
                Notification::create(tr("マイクを使えませんでした（Windows の設定でマイクへのアクセスを確認してください）",
                                        "Couldn't use the microphone (check microphone access in Windows settings)"), NotificationIcon::Warning, 4.f)->show();
            }
        }
        else jpMicStop();
        if (!g_playing) jpExportDisarm();
        if (g_playing && !jpExportArmed()) { // 書き出すときは「リプレイ再生中」を映さない
            auto label = CCLabelBMFont::create(ja() ? "リプレイ再生中" : "Replay", "bigFont.fnt");
            label->setScale(0.35f);
            label->setColor({120, 200, 255});
            auto win = CCDirector::sharedDirector()->getWinSize();
            label->setPosition({win.width / 2, win.height - 46.f});
            this->addChild(label, 1002);
        }
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        // 記録は「ノーマルモードで 0% から」の挑戦だけ
        g_recording.clear();
        g_recordValid = !m_isPracticeMode && !m_isTestMode && !g_playing;
        g_playIndex = 0; // 再生中なら最初から入れ直す
        jpMicClear();    // 録音もこの挑戦の最初から
        // 書き出し中に死んだ（リプレイがずれた）ら、そこまでで mp4 にする
        if (jpExportActive()) jpExportFinish(false);
        stopVoice(false); // 声も最初から流し直す
    }

    void togglePracticeMode(bool practice) {
        PlayLayer::togglePracticeMode(practice);
        if (practice) g_recordValid = false;
    }

    void levelComplete() {
        bool save = g_recordValid && !g_playing && !m_isPracticeMode && !m_isTestMode && !g_recording.empty()
            && jp::flag("save-replays");
        auto inputs = g_recording;
        double total = m_attemptTime;
        PlayLayer::levelComplete();
        if (jpExportActive()) {
            // クリアの演出を少し映してから終える
            g_exportCompleted = true;
            this->runAction(CCSequence::create(CCDelayTime::create(2.5f), CallFuncExt::create([] { jpExportFinish(true); }), nullptr));
        }
        // Noclip などで練習クリア扱いになったものは保存しない
        if (save && !m_isPracticeMode && m_level) {
            std::filesystem::path file;
            bool ok = saveReplay(m_level, inputs, total, &file);
            bool voice = ok && jpMicRecording() && jpMicSaveWav(std::filesystem::path(file).replace_extension(".wav"));
            Notification::create(ok ? (voice ? tr("クリアのリプレイを声つきで保存しました", "Saved a replay of your clear with voice")
                                             : tr("クリアのリプレイを保存しました", "Saved a replay of your clear"))
                                    : tr("リプレイを保存できませんでした", "Could not save the replay"),
                ok ? NotificationIcon::Success : NotificationIcon::Error)->show();
        }
        g_recordValid = false;
    }

    void pauseGame(bool unfocused) {
        PlayLayer::pauseGame(unfocused);
        if (g_voiceCh) g_voiceCh->setPaused(true);
    }

    void resume() {
        PlayLayer::resume();
        if (g_voiceCh) g_voiceCh->setPaused(false);
    }

    void onQuit() {
        g_playing = false;
        g_playback.clear();
        g_recordValid = false;
        if (jpExportActive()) jpExportFinish(g_exportCompleted);
        jpExportDisarm();
        stopVoice(true);
        g_playWav.clear();
        jpMicStop();
        PlayLayer::onQuit();
    }
};
