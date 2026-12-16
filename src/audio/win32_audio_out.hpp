#pragma once
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace algol::audio {

// Low-latency Win32 waveOut stereo PCM ring buffer (48 kHz, 16-bit, 800 samples/frame @ 60 FPS)
class Win32AudioOut {
public:
    static constexpr size_t kNumBuffers = 6;
    static constexpr size_t kSamplesPerFrame = 800; // 48000 / 60

    Win32AudioOut() = default;
    ~Win32AudioOut() { shutdown(); }

    bool init(uint32_t sampleRate = 48000u) {
        if (hWaveOut_) return true;

        WAVEFORMATEX wf{};
        wf.wFormatTag = WAVE_FORMAT_PCM;
        wf.nChannels = 2;
        wf.nSamplesPerSec = sampleRate;
        wf.wBitsPerSample = 16;
        wf.nBlockAlign = 4;
        wf.nAvgBytesPerSec = sampleRate * wf.nBlockAlign;

        if (waveOutOpen(&hWaveOut_, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
            hWaveOut_ = nullptr;
            return false;
        }

        for (size_t i = 0; i < kNumBuffers; ++i) {
            buffers_[i].assign(kSamplesPerFrame * 2u, 0);
            headers_[i] = {};
            headers_[i].lpData = reinterpret_cast<LPSTR>(buffers_[i].data());
            headers_[i].dwBufferLength = static_cast<DWORD>(buffers_[i].size() * sizeof(int16_t));
            waveOutPrepareHeader(hWaveOut_, &headers_[i], sizeof(WAVEHDR));
            headers_[i].dwFlags |= WHDR_DONE; // waveOutPrepareHeader clears WHDR_DONE; mark ready for first write
        }
        nextIdx_ = 0;
        return true;
    }

    void submitFrame(const std::vector<int16_t>& stereoPcm) {
        if (!hWaveOut_ || stereoPcm.empty()) return;

        // Find the next finished buffer (or skip if all 6 are still queued to prevent lag buildup)
        for (size_t attempt = 0; attempt < kNumBuffers; ++attempt) {
            const size_t idx = (nextIdx_ + attempt) % kNumBuffers;
            if ((headers_[idx].dwFlags & WHDR_DONE) != 0) {
                const size_t copySamples = std::min(stereoPcm.size(), buffers_[idx].size());
                std::memcpy(buffers_[idx].data(), stereoPcm.data(), copySamples * sizeof(int16_t));
                if (copySamples < buffers_[idx].size()) {
                    std::fill(buffers_[idx].begin() + copySamples, buffers_[idx].end(), static_cast<int16_t>(0));
                }
                headers_[idx].dwBufferLength = static_cast<DWORD>(copySamples * sizeof(int16_t));
                if (waveOutWrite(hWaveOut_, &headers_[idx], sizeof(WAVEHDR)) == MMSYSERR_NOERROR) {
                    submittedCount_++;
                }
                nextIdx_ = (idx + 1) % kNumBuffers;
                return;
            }
        }
    }

    void shutdown() {
        if (!hWaveOut_) return;
        waveOutReset(hWaveOut_);
        for (size_t i = 0; i < kNumBuffers; ++i) {
            if (headers_[i].lpData) {
                waveOutUnprepareHeader(hWaveOut_, &headers_[i], sizeof(WAVEHDR));
                headers_[i].lpData = nullptr;
            }
        }
        waveOutClose(hWaveOut_);
        hWaveOut_ = nullptr;
    }

    uint64_t submittedCount() const noexcept { return submittedCount_; }

private:
    HWAVEOUT hWaveOut_ = nullptr;
    std::array<std::vector<int16_t>, kNumBuffers> buffers_{};
    std::array<WAVEHDR, kNumBuffers> headers_{};
    size_t nextIdx_ = 0;
    uint64_t submittedCount_ = 0;
};

// Win32 MCI background music player for Title / Main Menu / Selection screens (MP3 looping)
class Win32MenuBgmPlayer {
public:
    static constexpr const char* kDefaultTrackRelPath = "assets/musics/storming_the_glass_fortress.mp3";

    Win32MenuBgmPlayer() = default;
    ~Win32MenuBgmPlayer() { stop(); }

    static std::filesystem::path resolveTrackPath(const std::string& relPath = kDefaultTrackRelPath) {
        std::error_code ec;
        std::filesystem::path p(relPath);
        if (std::filesystem::exists(p, ec)) {
            return std::filesystem::absolute(p, ec);
        }
        wchar_t exeBuf[MAX_PATH]{};
        if (GetModuleFileNameW(nullptr, exeBuf, MAX_PATH) > 0) {
            auto exeDir = std::filesystem::path(exeBuf).parent_path();
            for (int up = 0; up < 4; ++up) {
                auto cand = exeDir / relPath;
                if (std::filesystem::exists(cand, ec)) {
                    return std::filesystem::absolute(cand, ec);
                }
                if (!exeDir.has_parent_path()) break;
                exeDir = exeDir.parent_path();
            }
        }
        return {};
    }

    void setTrack(const std::filesystem::path& absPath) {
        if (trackPath_ == absPath) return;
        stop();
        trackPath_ = absPath;
    }

    bool verifyOpenable() const {
        if (trackPath_.empty()) return false;
        std::error_code ec;
        if (!std::filesystem::exists(trackPath_, ec)) return false;
        const std::wstring openCmd = L"open \"" + trackPath_.wstring() + L"\" type mpegvideo alias algol_menu_bgm_probe";
        if (mciSendStringW(openCmd.c_str(), nullptr, 0, nullptr) != 0) {
            return false;
        }
        mciSendStringW(L"close algol_menu_bgm_probe", nullptr, 0, nullptr);
        return true;
    }

    void update(bool wantPlaying, bool silentTestMode = false) {
        if (wantPlaying == playing_) return;
        if (wantPlaying) {
            if (trackPath_.empty()) return;
            if (silentTestMode) {
                playing_ = true;
                return;
            }
            const std::wstring openCmd = L"open \"" + trackPath_.wstring() + L"\" type mpegvideo alias algol_menu_bgm";
            if (mciSendStringW(openCmd.c_str(), nullptr, 0, nullptr) == 0) {
                mciSendStringW(L"setaudio algol_menu_bgm volume to 850", nullptr, 0, nullptr);
                if (mciSendStringW(L"play algol_menu_bgm repeat", nullptr, 0, nullptr) == 0) {
                    opened_ = true;
                    playing_ = true;
                } else {
                    mciSendStringW(L"close algol_menu_bgm", nullptr, 0, nullptr);
                }
            }
        } else {
            stop();
        }
    }

    void stop() {
        if (opened_) {
            mciSendStringW(L"stop algol_menu_bgm", nullptr, 0, nullptr);
            mciSendStringW(L"close algol_menu_bgm", nullptr, 0, nullptr);
            opened_ = false;
        }
        playing_ = false;
    }

    bool isPlaying() const noexcept { return playing_; }
    const std::filesystem::path& trackPath() const noexcept { return trackPath_; }

private:
    std::filesystem::path trackPath_{};
    bool opened_ = false;
    bool playing_ = false;
};

} // namespace algol::audio

#endif // _WIN32
