// マイクの録音（リプレイに声を入れる）
//
// Windows の waveIn で 16kHz・モノラル・16bit を録る。別スレッドでバッファを受け取り、
// ゲームが進んでいるあいだ（jpMicTick が最近呼ばれているあいだ）だけ音をためる。ポーズ中はためない。
#include <Geode/Geode.hpp>

#include <Windows.h>
#include <mmsystem.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

using namespace geode::prelude;

namespace {

constexpr DWORD kRate = 16000;
constexpr int kBufMs = 50;
constexpr int kBufSamples = kRate * kBufMs / 1000;
constexpr int kBufCount = 6;
constexpr size_t kMaxSamples = size_t(kRate) * 60 * 15; // 15 分まで（約 29MB）

HWAVEIN g_in = nullptr;
HANDLE g_event = nullptr;
std::atomic<bool> g_running = false;
std::atomic<bool> g_loopDone = true; // 受け取りスレッドが終わったか
std::atomic<ULONGLONG> g_lastTick = 0; // ゲームが最後に進んだ時刻
std::mutex g_mutex;
std::vector<int16_t> g_samples;
WAVEHDR g_hdr[kBufCount] = {};
std::vector<int16_t> g_bufs[kBufCount];

void loop() {
    while (g_running) {
        if (WaitForSingleObject(g_event, 200) != WAIT_OBJECT_0) continue;
        for (int i = 0; i < kBufCount; ++i) {
            auto& h = g_hdr[i];
            if (!(h.dwFlags & WHDR_DONE)) continue;
            // ゲームが進んでいるときだけためる（ポーズ・ロード中の音は入れない）
            bool active = GetTickCount64() - g_lastTick.load() < 150;
            if (active && h.dwBytesRecorded > 0) {
                std::lock_guard lock(g_mutex);
                auto n = h.dwBytesRecorded / sizeof(int16_t);
                if (g_samples.size() + n <= kMaxSamples) {
                    auto p = reinterpret_cast<int16_t*>(h.lpData);
                    g_samples.insert(g_samples.end(), p, p + n);
                }
            }
            h.dwFlags &= ~WHDR_DONE;
            h.dwBytesRecorded = 0;
            if (g_running) waveInAddBuffer(g_in, &h, sizeof(WAVEHDR));
        }
    }
    g_loopDone = true;
}

} // namespace

// 録音を始める（もう動いていたら、ためた音を消すだけ）。マイクが使えなければ false
bool jpMicStart() {
    {
        std::lock_guard lock(g_mutex);
        g_samples.clear();
    }
    if (g_running) return true;

    WAVEFORMATEX fmt{};
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = 1;
    fmt.nSamplesPerSec = kRate;
    fmt.wBitsPerSample = 16;
    fmt.nBlockAlign = 2;
    fmt.nAvgBytesPerSec = kRate * 2;

    g_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (waveInOpen(&g_in, WAVE_MAPPER, &fmt, DWORD_PTR(g_event), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        CloseHandle(g_event);
        g_event = nullptr;
        g_in = nullptr;
        log::warn("マイクを開けませんでした");
        return false;
    }
    for (int i = 0; i < kBufCount; ++i) {
        g_bufs[i].assign(kBufSamples, 0);
        g_hdr[i] = {};
        g_hdr[i].lpData = reinterpret_cast<LPSTR>(g_bufs[i].data());
        g_hdr[i].dwBufferLength = DWORD(kBufSamples * sizeof(int16_t));
        waveInPrepareHeader(g_in, &g_hdr[i], sizeof(WAVEHDR));
        waveInAddBuffer(g_in, &g_hdr[i], sizeof(WAVEHDR));
    }
    g_running = true;
    g_loopDone = false;
    // ゲーム終了時に待たずに済むよう切り離して動かす（止めるときは g_loopDone を待つ）
    std::thread(loop).detach();
    waveInStart(g_in);
    return true;
}

// ためた音を消す（挑戦をやり直したとき）
void jpMicClear() {
    std::lock_guard lock(g_mutex);
    g_samples.clear();
}

// ゲームが 1 ステップ進んだ（この間だけ音をためる）
void jpMicTick() {
    if (g_running) g_lastTick = GetTickCount64();
}

// 録音を止める
void jpMicStop() {
    if (!g_running) return;
    g_running = false;
    SetEvent(g_event);
    for (int i = 0; i < 50 && !g_loopDone; ++i) Sleep(10);
    waveInStop(g_in);
    waveInReset(g_in);
    for (auto& h : g_hdr) waveInUnprepareHeader(g_in, &h, sizeof(WAVEHDR));
    waveInClose(g_in);
    g_in = nullptr;
    CloseHandle(g_event);
    g_event = nullptr;
}

bool jpMicRecording() { return g_running; }

// ためた音を WAV で保存する。音がほとんどなければ保存しない
bool jpMicSaveWav(std::filesystem::path const& path) {
    std::vector<int16_t> data;
    {
        std::lock_guard lock(g_mutex);
        data = g_samples;
    }
    if (data.size() < kRate / 2) return false;
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    auto put32 = [&](uint32_t v) { out.write(reinterpret_cast<char const*>(&v), 4); };
    auto put16 = [&](uint16_t v) { out.write(reinterpret_cast<char const*>(&v), 2); };
    uint32_t bytes = uint32_t(data.size() * 2);
    out.write("RIFF", 4); put32(36 + bytes); out.write("WAVE", 4);
    out.write("fmt ", 4); put32(16); put16(1); put16(1); put32(kRate); put32(kRate * 2); put16(2); put16(16);
    out.write("data", 4); put32(bytes);
    out.write(reinterpret_cast<char const*>(data.data()), bytes);
    return out.good();
}
