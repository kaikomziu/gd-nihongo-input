// リプレイの mp4 書き出し
//
// リプレイを再生しながら、画面と音を録って ffmpeg で mp4 にする。
//   画面: 表示する直前（CCEGLView::swapBuffers）の画面を、GPU で 1280x720 に縮めて読み取る。
//         経過時間に合わせて 60fps になるよう、足りなければ同じ画面を重ね、多すぎれば間引く。
//   音:   FMOD のマスター出力を DSP で写し取る（曲・効果音・リプレイの声がすべて入る）。
// ffmpeg は MOD のセーブフォルダの ffmpeg\ffmpeg.exe（なければ PATH）を使う。なければダウンロードする。
#include <Geode/Geode.hpp>
#include <Geode/modify/CCEGLView.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/web.hpp>

#include <Windows.h>
#include <fmt/xchar.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>

#include "Cfg.hpp"

using namespace geode::prelude;

namespace {

bool ja() { return jp::flag("translate"); }
char const* tr(char const* jaText, char const* enText) { return ja() ? jaText : enText; }

// 書き出しの大きさ・fps・画質（設定 mp4-res / mp4-fps / mp4-quality。書き出しを始めるときに決める）
int kW = 1280, kH = 720, kFps = 60, kCrf = 20;
int g_fboW = 0, g_fboH = 0; // 今ある縮小先の大きさ

void loadExportSettings() {
    int res = std::clamp(int(jp::integer("mp4-res")), 0, 2);
    int const sizes[3][2] = {{1280, 720}, {1920, 1080}, {854, 480}};
    kW = sizes[res][0];
    kH = sizes[res][1];
    kFps = jp::integer("mp4-fps") == 1 ? 30 : 60;
    int const crfs[3] = {20, 16, 26}; // ふつう・きれい・軽い
    kCrf = crfs[std::clamp(int(jp::integer("mp4-quality")), 0, 2)];
}

// 書き出しの速さ（1 / 2 / 4 倍）。倍速で再生して録り、最後に音を元の速さ・高さに戻す
int g_speed = 1;
double g_oldInterval = 0.0; // 書き出し前のフレームの間隔（戻す用）

// 使えるエンコーダー（GPU があればそれ。調べた結果を覚える）
std::string g_encoderName;
bool g_encoderChecked = false;

std::wstring encoderArgs(std::string const& enc, int crf) {
    if (enc == "h264_nvenc") return fmt::format(L"-c:v h264_nvenc -preset p2 -rc vbr -cq {} -b:v 0 -pix_fmt yuv420p", crf + 3);
    if (enc == "h264_amf") return fmt::format(L"-c:v h264_amf -quality speed -rc cqp -qp_i {} -qp_p {} -pix_fmt nv12", crf + 2, crf + 4);
    if (enc == "h264_qsv") return fmt::format(L"-c:v h264_qsv -preset veryfast -global_quality {} -pix_fmt nv12", crf + 3);
    return fmt::format(L"-c:v libx264 -preset ultrafast -crf {} -pix_fmt yuv420p", crf);
}
constexpr char const* kFfmpegZip = "https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip";

std::filesystem::path ffmpegDir() {
    return std::filesystem::path(Mod::get()->getSaveDir().native()) / "ffmpeg";
}

// 使える ffmpeg.exe（なければ空）
std::filesystem::path findFfmpeg() {
    std::error_code ec;
    auto mine = ffmpegDir() / "ffmpeg.exe";
    if (std::filesystem::exists(mine, ec)) return mine;
    wchar_t buf[MAX_PATH];
    if (SearchPathW(nullptr, L"ffmpeg.exe", nullptr, MAX_PATH, buf, nullptr)) return buf;
    return {};
}

// ---------- ffmpeg を動かす ----------
struct Proc {
    HANDLE proc = nullptr;
    HANDLE stdinWrite = nullptr;
};

std::wstring quote(std::filesystem::path const& p) { return L"\"" + p.wstring() + L"\""; }

bool runProc(std::wstring cmd, bool withStdin, Proc& out) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (withStdin) {
        if (!CreatePipe(&rd, &wr, &sa, 1 << 20)) return false;
        SetHandleInformation(wr, HANDLE_FLAG_INHERIT, 0);
    }
    HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = withStdin ? rd : nullptr;
    si.hStdOutput = nul;
    si.hStdError = nul;
    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    if (rd) CloseHandle(rd);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) {
        if (wr) CloseHandle(wr);
        return false;
    }
    CloseHandle(pi.hThread);
    out.proc = pi.hProcess;
    out.stdinWrite = wr;
    return true;
}

DWORD waitProc(Proc& p) {
    if (p.stdinWrite) {
        CloseHandle(p.stdinWrite);
        p.stdinWrite = nullptr;
    }
    DWORD code = 1;
    if (p.proc) {
        WaitForSingleObject(p.proc, INFINITE);
        GetExitCodeProcess(p.proc, &code);
        CloseHandle(p.proc);
        p.proc = nullptr;
    }
    return code;
}

// ---------- 書き出しの状態 ----------
enum class State { Idle, Armed, Recording, Finishing };
std::atomic<State> g_state = State::Idle;

std::filesystem::path g_out;      // できあがりの mp4
std::filesystem::path g_videoTmp; // 映像だけの一時ファイル
std::filesystem::path g_audioTmp; // 音だけの一時ファイル
Proc g_encoder;

// 映像を ffmpeg に送るスレッドと、その待ち行列（いっぱいならゲーム側が待つ＝時間がずれない）
struct Frame {
    std::shared_ptr<std::vector<uint8_t>> pixels;
    int copies;
};
std::mutex g_qMutex;
std::condition_variable g_qCv;
std::deque<Frame> g_queue;
bool g_qClosed = false;
std::atomic<bool> g_writerDone = true;
std::atomic<bool> g_writeFailed = false;

void writerLoop(HANDLE pipe) {
    while (true) {
        Frame f;
        {
            std::unique_lock lock(g_qMutex);
            g_qCv.wait(lock, [] { return !g_queue.empty() || g_qClosed; });
            if (g_queue.empty()) break;
            f = std::move(g_queue.front());
            g_queue.pop_front();
        }
        g_qCv.notify_all();
        for (int i = 0; i < f.copies && !g_writeFailed; ++i) {
            size_t done = 0;
            while (done < f.pixels->size()) {
                DWORD n = 0;
                if (!WriteFile(pipe, f.pixels->data() + done, DWORD(f.pixels->size() - done), &n, nullptr)) {
                    g_writeFailed = true;
                    break;
                }
                done += n;
            }
        }
    }
    g_writerDone = true;
}

void pushFrame(std::shared_ptr<std::vector<uint8_t>> px, int copies) {
    std::unique_lock lock(g_qMutex);
    g_qCv.wait(lock, [] { return g_queue.size() < 8 || g_writeFailed; });
    if (g_writeFailed) return;
    g_queue.push_back({std::move(px), copies});
    lock.unlock();
    g_qCv.notify_all();
}

// 経過時間と、送った枚数
std::chrono::steady_clock::time_point g_t0;
long long g_frames = 0;

// GPU で縮める先
GLuint g_fbo = 0, g_tex = 0;

// ---------- 音（FMOD のマスター出力を写す） ----------
FMOD::DSP* g_dsp = nullptr;
std::mutex g_aMutex;
std::vector<float> g_audio;
std::atomic<bool> g_audioOn = false;
std::atomic<int> g_audioCh = 2;

FMOD_RESULT F_CALL dspRead(FMOD_DSP_STATE*, float* in, float* out, unsigned int length, int inch, int* outch) {
    size_t n = size_t(length) * size_t(inch);
    std::memcpy(out, in, n * sizeof(float));
    *outch = inch;
    if (g_audioOn) {
        g_audioCh = inch;
        std::lock_guard lock(g_aMutex);
        g_audio.insert(g_audio.end(), in, in + n);
    }
    return FMOD_OK;
}

void attachDsp() {
    auto engine = FMODAudioEngine::sharedEngine();
    if (!engine || !engine->m_system || g_dsp) return;
    FMOD_DSP_DESCRIPTION desc{};
    std::strncpy(desc.name, "karuwaka-export", sizeof(desc.name) - 1);
    desc.numinputbuffers = 1;
    desc.numoutputbuffers = 1;
    desc.read = dspRead;
    if (engine->m_system->createDSP(&desc, &g_dsp) != FMOD_OK) {
        g_dsp = nullptr;
        return;
    }
    FMOD::ChannelGroup* master = nullptr;
    engine->m_system->getMasterChannelGroup(&master);
    if (master) master->addDSP(FMOD_CHANNELCONTROL_DSP_HEAD, g_dsp);
}

void detachDsp() {
    if (!g_dsp) return;
    auto engine = FMODAudioEngine::sharedEngine();
    FMOD::ChannelGroup* master = nullptr;
    if (engine && engine->m_system) engine->m_system->getMasterChannelGroup(&master);
    if (master) master->removeDSP(g_dsp);
    g_dsp->release();
    g_dsp = nullptr;
}

bool writeFloatWav(std::filesystem::path const& path, std::vector<float> const& data, int ch, int rate) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    auto put32 = [&](uint32_t v) { out.write(reinterpret_cast<char const*>(&v), 4); };
    auto put16 = [&](uint16_t v) { out.write(reinterpret_cast<char const*>(&v), 2); };
    uint32_t bytes = uint32_t(data.size() * sizeof(float));
    out.write("RIFF", 4); put32(36 + bytes); out.write("WAVE", 4);
    out.write("fmt ", 4); put32(16); put16(3); put16(uint16_t(ch)); put32(uint32_t(rate));
    put32(uint32_t(rate * ch * 4)); put16(uint16_t(ch * 4)); put16(32);
    out.write("data", 4); put32(bytes);
    out.write(reinterpret_cast<char const*>(data.data()), bytes);
    return out.good();
}

void notifyMain(std::string text, NotificationIcon icon, float time = 3.f) {
    Loader::get()->queueInMainThread([text = std::move(text), icon, time] {
        Notification::create(text, icon, time)->show();
    });
}

} // namespace

// ---------- 外から使う ----------

bool jpExportActive() { return g_state == State::Recording; }
bool jpExportArmed() { return g_state == State::Armed; }

// 次に始まるリプレイの再生を書き出す
void jpExportArm(std::filesystem::path const& out) {
    g_out = out;
    g_state = State::Armed;
}

void jpExportDisarm() {
    if (g_state == State::Armed) g_state = State::Idle;
}

// リプレイの最初のステップで呼ぶ: 録り始める
void jpExportStart() {
    if (g_state != State::Armed) return;
    auto ffmpeg = findFfmpeg();
    if (ffmpeg.empty()) {
        g_state = State::Idle;
        return;
    }
    loadExportSettings();
    g_speed = jp::integer("mp4-speed") == 0 ? 1 : jp::integer("mp4-speed") == 2 ? 4 : 2;
    g_videoTmp = std::filesystem::path(g_out).replace_extension(".video.mp4");
    g_audioTmp = std::filesystem::path(g_out).replace_extension(".audio.wav");
    std::string enc = jp::flag("mp4-hw") ? g_encoderName : std::string();
    auto cmd = fmt::format(L"{} -y -loglevel error -f rawvideo -pix_fmt rgba -s {}x{} -r {} -i - -vf vflip {} {}",
        quote(ffmpeg), kW, kH, kFps, encoderArgs(enc, kCrf), quote(g_videoTmp));
    if (!runProc(cmd, true, g_encoder)) {
        g_state = State::Idle;
        notifyMain(tr("ffmpeg を起動できませんでした", "Couldn't start ffmpeg"), NotificationIcon::Error);
        return;
    }
    {
        std::lock_guard lock(g_qMutex);
        g_queue.clear();
        g_qClosed = false;
    }
    g_writeFailed = false;
    g_writerDone = false;
    std::thread(writerLoop, g_encoder.stdinWrite).detach();

    {
        std::lock_guard lock(g_aMutex);
        g_audio.clear();
    }
    attachDsp();
    g_audioOn = true;
    g_t0 = std::chrono::steady_clock::now();
    g_frames = 0;
    // 倍速のときは、1 秒あたりの描画も増やす（足りないと同じ画面が続いてカクつく）
    auto director = CCDirector::sharedDirector();
    g_oldInterval = director->getAnimationInterval();
    if (g_speed > 1) director->setAnimationInterval(1.0 / double(kFps * g_speed + 10));
    g_state = State::Recording;
    Notification::create(g_speed > 1
            ? (ja() ? fmt::format("mp4 に書き出し中...（{} 倍速で録っています）", g_speed) : fmt::format("Exporting to mp4... ({}x speed)", g_speed))
            : std::string(tr("mp4 に書き出し中...（終わるまでそのまま見ていてください）", "Exporting to mp4... (keep watching until it ends)")),
        NotificationIcon::Loading, 2.5f)->show();
}

// 録り終えて mp4 にする（クリア後・リプレイがずれて死んだとき・やめたとき）
void jpExportFinish(bool completed) {
    if (g_state == State::Armed) {
        g_state = State::Idle;
        return;
    }
    if (g_state != State::Recording) return;
    g_state = State::Finishing;
    g_audioOn = false;
    if (g_speed > 1 && g_oldInterval > 0.0) CCDirector::sharedDirector()->setAnimationInterval(g_oldInterval);
    int speed = g_speed;
    g_speed = 1;
    std::vector<float> audio;
    {
        std::lock_guard lock(g_aMutex);
        audio.swap(g_audio);
    }
    int ch = g_audioCh;
    int rate = 48000;
    if (auto engine = FMODAudioEngine::sharedEngine(); engine && engine->m_system) {
        engine->m_system->getSoftwareFormat(&rate, nullptr, nullptr);
    }
    detachDsp();
    {
        std::lock_guard lock(g_qMutex);
        g_qClosed = true;
    }
    g_qCv.notify_all();

    Notification::create(tr("mp4 を作っています...", "Making the mp4..."), NotificationIcon::Loading, 2.5f)->show();
    auto out = g_out, videoTmp = g_videoTmp, audioTmp = g_audioTmp;
    auto ffmpeg = findFfmpeg();
    std::thread([=, audio = std::move(audio)]() mutable {
        // 映像を送り終わるのを待って、ffmpeg を閉じる
        for (int i = 0; i < 3000 && !g_writerDone; ++i) Sleep(10);
        bool videoOk = waitProc(g_encoder) == 0 && !g_writeFailed;
        bool audioOk = writeFloatWav(audioTmp, audio, ch, rate);
        audio.clear();
        audio.shrink_to_fit();

        bool ok = false;
        std::error_code ec;
        if (videoOk) {
            if (audioOk) {
                Proc mux;
                // 倍速で録った音は、サンプルの間隔を広げて元の速さ・高さに戻す
                std::wstring af = speed > 1 ? fmt::format(L"-af asetrate={},aresample={}", rate / speed, rate) : L"";
                auto cmd = fmt::format(L"{} -y -loglevel error -i {} -i {} -c:v copy {} -c:a aac -b:a 192k -shortest {}",
                    quote(ffmpeg), quote(videoTmp), quote(audioTmp), af, quote(out));
                ok = runProc(cmd, false, mux) && waitProc(mux) == 0;
            }
            if (!ok) {
                // 音を混ぜられなかったときは映像だけでも残す
                std::filesystem::rename(videoTmp, out, ec);
                ok = !ec;
            }
        }
        std::filesystem::remove(videoTmp, ec);
        std::filesystem::remove(audioTmp, ec);
        g_state = State::Idle;

        Loader::get()->queueInMainThread([ok, completed, out] {
            if (!ok) {
                Notification::create(tr("mp4 を作れませんでした", "Couldn't make the mp4"), NotificationIcon::Error, 3.f)->show();
                return;
            }
            auto text = completed
                ? (ja() ? fmt::format("mp4 を保存しました。\n{}", out.filename().string()) : fmt::format("Saved the mp4.\n{}", out.filename().string()))
                : (ja() ? fmt::format("途中までの mp4 を保存しました（リプレイがずれたか、やめたため）。\n{}", out.filename().string())
                        : fmt::format("Saved a partial mp4 (the replay desynced or was stopped).\n{}", out.filename().string()));
            createQuickPopup("mp4", text, tr("閉じる", "Close"), tr("フォルダを開く", "Open folder"),
                [out](FLAlertLayer*, bool open) {
                    if (open) utils::file::openFolder(out.parent_path().string());
                });
        });
    }).detach();
}

// ffmpeg があるか。なければ聞いてからダウンロードし、終わったら then を呼ぶ
// GPU のエンコーダーが使えるか、短い動画を作って調べる（最初の 1 回だけ）。終わったら then
void checkEncoder(std::function<void()> then) {
    if (g_encoderChecked) {
        then();
        return;
    }
    auto ffmpeg = findFfmpeg();
    std::thread([ffmpeg, then = std::move(then)]() mutable {
        std::string found;
        for (char const* enc : {"h264_nvenc", "h264_amf", "h264_qsv"}) {
            Proc p;
            auto cmd = fmt::format(L"{} -hide_banner -loglevel error -f lavfi -i color=c=black:s=320x180:d=0.2 {} -f null -",
                quote(ffmpeg), encoderArgs(enc, 23));
            if (runProc(cmd, false, p) && waitProc(p) == 0) {
                found = enc;
                break;
            }
        }
        Loader::get()->queueInMainThread([found, then = std::move(then)] {
            g_encoderName = found;
            g_encoderChecked = true;
            log::info("mp4 のエンコーダー: {}", found.empty() ? "libx264（CPU）" : found);
            then();
        });
    }).detach();
}

// 書き出し中の速さ（スピードハックの処理で、ゲームと音の速さに掛ける）
float jpExportSpeed() { return g_state == State::Recording ? float(g_speed) : 1.f; }

void jpExportEnsureFfmpeg(std::function<void()> then) {
    if (!findFfmpeg().empty()) {
        checkEncoder(std::move(then));
        return;
    }
    createQuickPopup(tr("ffmpeg が必要です", "ffmpeg needed"),
        tr("mp4 を作るには ffmpeg（動画を作るソフト）が要ります。\nGitHub の公開ビルド（BtbN/FFmpeg-Builds）から\nダウンロードしますか？（約 200MB・最初の 1 回だけ）",
           "Making an mp4 needs ffmpeg.\nDownload it from the public builds on GitHub (BtbN/FFmpeg-Builds)?\n(about 200 MB, only once)"),
        tr("やめる", "Cancel"), tr("ダウンロード", "Download"),
        [then = std::move(then)](FLAlertLayer*, bool yes) mutable {
            if (!yes) return;
            auto note = Notification::create(tr("ffmpeg をダウンロード中... 0%", "Downloading ffmpeg... 0%"), NotificationIcon::Loading, 0.f);
            note->show();
            Ref<Notification> noteRef = note;
            web::WebRequest req;
            req.userAgent("karuwaka-super-mod");
            req.followRedirects(true);
            req.timeout(asp::Duration::fromSecs(900));
            req.onProgress([noteRef](web::WebProgress const& p) {
                if (auto pr = p.downloadProgress()) {
                    int pct = int(*pr);
                    Loader::get()->queueInMainThread([noteRef, pct] {
                        noteRef->setString(ja() ? fmt::format("ffmpeg をダウンロード中... {}%", pct) : fmt::format("Downloading ffmpeg... {}%", pct));
                    });
                }
            });
            async::spawn(req.get(kFfmpegZip), [noteRef, then = std::move(then)](web::WebResponse res) mutable {
                if (!res.ok() || res.data().size() < 1024 * 1024) {
                    noteRef->hide();
                    Notification::create(tr("ffmpeg をダウンロードできませんでした", "Couldn't download ffmpeg"), NotificationIcon::Error, 3.f)->show();
                    return;
                }
                noteRef->setString(tr("ffmpeg を展開中...", "Extracting ffmpeg..."));
                auto data = std::make_shared<ByteVector>(res.data());
                std::thread([data, noteRef, then = std::move(then)]() mutable {
                    bool ok = false;
                    if (auto unzip = file::Unzip::create(ByteSpan(*data))) {
                        auto& z = unzip.unwrap();
                        for (auto const& entry : z.getEntries()) {
                            auto name = entry.string();
                            if (name.ends_with("bin/ffmpeg.exe")) {
                                if (auto bytes = z.extract(entry)) {
                                    std::error_code ec;
                                    std::filesystem::create_directories(ffmpegDir(), ec);
                                    auto dest = ffmpegDir() / "ffmpeg.exe";
                                    std::ofstream out(dest, std::ios::binary);
                                    auto const& b = bytes.unwrap();
                                    out.write(reinterpret_cast<char const*>(b.data()), std::streamsize(b.size()));
                                    ok = out.good();
                                }
                                break;
                            }
                        }
                    }
                    data.reset();
                    Loader::get()->queueInMainThread([ok, noteRef, then = std::move(then)] {
                        noteRef->hide();
                        if (!ok) {
                            Notification::create(tr("ffmpeg を展開できませんでした", "Couldn't extract ffmpeg"), NotificationIcon::Error, 3.f)->show();
                            return;
                        }
                        Notification::create(tr("ffmpeg を用意しました", "ffmpeg is ready"), NotificationIcon::Success, 2.f)->show();
                        checkEncoder(std::move(then));
                    });
                }).detach();
            });
        });
}

// 画面を読み取る（表示する直前）
class $modify(ExportEGLView, CCEGLView) {
    void swapBuffers() {
        if (g_state == State::Recording) this->captureFrame();
        CCEGLView::swapBuffers();
    }

    void captureFrame() {
        using namespace std::chrono;
        double el = duration<double>(steady_clock::now() - g_t0).count();
        long long target = (long long)(el * kFps * g_speed); // 倍速なら、そのぶんゲームの時間が進んでいる
        if (target <= g_frames) return; // 60fps より速いぶんは間引く
        int copies = int(std::min<long long>(target - g_frames, 10));
        g_frames += copies;

        if (g_fbo && (g_fboW != kW || g_fboH != kH)) {
            // 大きさが変わったら作り直す
            glDeleteFramebuffers(1, &g_fbo);
            glDeleteTextures(1, &g_tex);
            g_fbo = g_tex = 0;
        }
        if (!g_fbo) {
            g_fboW = kW;
            g_fboH = kH;
            glGenTextures(1, &g_tex);
            glBindTexture(GL_TEXTURE_2D, g_tex);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glBindTexture(GL_TEXTURE_2D, 0);
            glGenFramebuffers(1, &g_fbo);
            glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_tex, 0);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        }
        auto size = this->getFrameSize();
        GLint prev = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_fbo);
        glBlitFramebuffer(0, 0, GLint(size.width), GLint(size.height), 0, 0, kW, kH, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, g_fbo);
        auto px = std::make_shared<std::vector<uint8_t>>(size_t(kW) * kH * 4);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px->data());
        glBindFramebuffer(GL_FRAMEBUFFER, GLuint(prev));
        pushFrame(std::move(px), copies);
    }
};
