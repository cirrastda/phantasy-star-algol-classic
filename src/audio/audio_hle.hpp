#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include "core/settings.hpp"

namespace algol::audio {

// Texas Instruments SN76489 PSG (Master System & Mega Drive)
class Sn76489Psg {
public:
    std::array<uint16_t, 4> toneRegs{ 1, 1, 1, 0 };
    std::array<uint8_t, 4> attenuation{ 0x0F, 0x0F, 0x0F, 0x0F }; // 0x0F = silence
    uint8_t latchedChannel = 0;
    bool latchedVolume = false;
    uint64_t writeCount = 0;

    // Synthesis state
    std::array<double, 4> phase{};
    std::array<int8_t, 4> polarity{ 1, 1, 1, 1 };
    uint16_t lfsr = 0x8000u;

    void write(uint8_t data) noexcept {
        writeCount++;
        if (data & 0x80u) {
            latchedChannel = static_cast<uint8_t>((data >> 5) & 0x03u);
            latchedVolume = (data & 0x10u) != 0;
            if (latchedVolume) {
                attenuation[latchedChannel] = static_cast<uint8_t>(data & 0x0Fu);
            } else if (latchedChannel == 3u) {
                toneRegs[3] = static_cast<uint16_t>(data & 0x07u);
                lfsr = 0x8000u;
            } else {
                toneRegs[latchedChannel] = static_cast<uint16_t>((toneRegs[latchedChannel] & 0x03F0u) | (data & 0x0Fu));
            }
        } else {
            if (latchedVolume) {
                attenuation[latchedChannel] = static_cast<uint8_t>(data & 0x0Fu);
            } else if (latchedChannel == 3u) {
                toneRegs[3] = static_cast<uint16_t>(data & 0x07u);
                lfsr = 0x8000u;
            } else {
                toneRegs[latchedChannel] = static_cast<uint16_t>((toneRegs[latchedChannel] & 0x000Fu) | ((data & 0x3Fu) << 4));
            }
        }
    }

    int32_t stepSample(uint32_t sampleRate) noexcept {
        // 2 dB per attenuation step (0..14), 15 = silence
        static constexpr int32_t kVolTable[16] = {
            3276, 2602, 2067, 1642, 1304, 1036, 823, 654,
            519, 412, 327, 260, 206, 164, 130, 0
        };
        constexpr double kClock = 3579545.0;
        int32_t sum = 0;

        for (int ch = 0; ch < 3; ++ch) {
            const uint8_t att = attenuation[ch] & 0x0Fu;
            if (att >= 15u) continue;
            const uint16_t reg = toneRegs[ch] & 0x03FFu;
            if (reg <= 1u) {
                sum += kVolTable[att];
                continue;
            }
            const double halfPeriodSamples = (static_cast<double>(sampleRate) * 16.0 * reg) / kClock;
            phase[ch] += 1.0;
            if (phase[ch] >= halfPeriodSamples) {
                phase[ch] -= halfPeriodSamples;
                polarity[ch] = static_cast<int8_t>(-polarity[ch]);
            }
            sum += polarity[ch] * kVolTable[att];
        }

        const uint8_t noiseAtt = attenuation[3] & 0x0Fu;
        if (noiseAtt < 15u) {
            const uint8_t nf = static_cast<uint8_t>(toneRegs[3] & 0x03u);
            const bool white = (toneRegs[3] & 0x04u) != 0;
            double shiftPeriod = 16.0;
            if (nf == 0u) shiftPeriod = (sampleRate * 512.0) / kClock;
            else if (nf == 1u) shiftPeriod = (sampleRate * 1024.0) / kClock;
            else if (nf == 2u) shiftPeriod = (sampleRate * 2048.0) / kClock;
            else {
                const uint16_t r2 = std::max<uint16_t>(1u, toneRegs[2] & 0x03FFu);
                shiftPeriod = (sampleRate * 16.0 * r2) / kClock;
            }
            phase[3] += 1.0;
            if (phase[3] >= std::max(1.0, shiftPeriod)) {
                phase[3] -= std::max(1.0, shiftPeriod);
                const uint16_t bit0 = lfsr & 1u;
                const uint16_t tapped = white ? (((lfsr & 1u) ^ ((lfsr >> 3) & 1u)) & 1u) : bit0;
                lfsr = static_cast<uint16_t>((lfsr >> 1) | (tapped << 15));
                polarity[3] = (lfsr & 1u) ? 1 : -1;
            }
            sum += polarity[3] * (kVolTable[noiseAtt] / 2);
        }

        return sum;
    }
};

// Yamaha YM2413 OPLL FM (Master System Japan — Phantasy Star I FM soundtrack)
class Ym2413Fm {
public:
    bool enabled = false;
    uint8_t addressLatch = 0;
    std::array<uint8_t, 64> regs{};
    uint64_t writeCount = 0;
    std::array<double, 9> phases{};

    void writeAddress(uint8_t addr) noexcept { addressLatch = static_cast<uint8_t>(addr & 0x3Fu); }
    void writeData(uint8_t data) noexcept {
        regs[addressLatch] = data;
        writeCount++;
    }

    int32_t stepSample(uint32_t sampleRate) noexcept {
        if (!enabled || writeCount == 0) return 0;
        constexpr double kTwoPi = 6.283185307179586;
        int32_t sum = 0;
        for (int ch = 0; ch < 9; ++ch) {
            const uint8_t hi = regs[0x20 + ch];
            if ((hi & 0x10u) == 0u) continue; // Key-off
            const uint8_t lo = regs[0x10 + ch];
            const uint16_t fnum = static_cast<uint16_t>(lo | ((hi & 0x01u) << 8));
            const uint8_t block = static_cast<uint8_t>((hi >> 1) & 0x07u);
            const uint8_t vol = static_cast<uint8_t>(regs[0x30 + ch] & 0x0Fu);
            if (vol >= 15u || fnum == 0u) continue;

            // OPLL frequency = fnum * 49716 * 2^(block - 19)
            const double freq = static_cast<double>(fnum) * 49716.0 * std::ldexp(1.0, static_cast<int>(block) - 19);
            phases[ch] += (kTwoPi * freq) / static_cast<double>(sampleRate);
            if (phases[ch] >= kTwoPi) phases[ch] -= kTwoPi;

            // 2-operator FM voice approximation
            const double mod = 0.85 * std::sin(phases[ch] * 2.0);
            const double car = std::sin(phases[ch] + mod);
            const double amp = 2200.0 * (15.0 - vol) / 15.0;
            sum += static_cast<int32_t>(car * amp);
        }
        return sum;
    }
};

// Yamaha YM2612 OPN2 FM (Mega Drive — Phantasy Star II & IV)
class Ym2612Fm {
public:
    bool enabled = false;
    uint8_t addrPart0 = 0;
    uint8_t addrPart1 = 0;
    std::array<uint8_t, 256> part0Regs{};
    std::array<uint8_t, 256> part1Regs{};
    std::array<bool, 6> keyOn{};
    std::array<double, 6> phases{};
    uint8_t dacSample = 0x80u;
    bool dacEnabled = false;
    uint64_t writeCount = 0;

    void writePort(uint8_t port, uint8_t value) noexcept {
        enabled = true;
        switch (port & 0x03u) {
            case 0: addrPart0 = value; break;
            case 1:
                part0Regs[addrPart0] = value;
                writeCount++;
                if (addrPart0 == 0x2Au) {
                    dacSample = value;
                } else if (addrPart0 == 0x2Bu) {
                    dacEnabled = (value & 0x80u) != 0u;
                } else if (addrPart0 == 0x28u) {
                    const uint8_t rawCh = value & 0x07u;
                    int ch = -1;
                    if (rawCh <= 2u) ch = rawCh;
                    else if (rawCh >= 4u && rawCh <= 6u) ch = rawCh - 1;
                    if (ch >= 0 && ch < 6) {
                        keyOn[static_cast<size_t>(ch)] = (value & 0xF0u) != 0u;
                    }
                }
                break;
            case 2: addrPart1 = value; break;
            case 3:
                part1Regs[addrPart1] = value;
                writeCount++;
                break;
        }
    }

    int32_t stepSample(uint32_t sampleRate) noexcept {
        if (!enabled || writeCount == 0) return 0;
        constexpr double kTwoPi = 6.283185307179586;
        int32_t sum = 0;
        for (int ch = 0; ch < 6; ++ch) {
            if (ch == 5 && dacEnabled) {
                sum += (static_cast<int32_t>(dacSample) - 128) * 28;
                continue;
            }
            if (!keyOn[static_cast<size_t>(ch)]) continue;
            const auto& regs = (ch < 3) ? part0Regs : part1Regs;
            const int localCh = ch % 3;
            const uint8_t lo = regs[0xA0 + localCh];
            const uint8_t hi = regs[0xA4 + localCh];
            const uint16_t fnum = static_cast<uint16_t>(lo | ((hi & 0x07u) << 8));
            const uint8_t block = static_cast<uint8_t>((hi >> 3) & 0x07u);
            if (fnum == 0u) continue;
            // OPN2 frequency = fnum * 53267 * 2^(block - 20)
            const double freq = static_cast<double>(fnum) * 53267.0 * std::ldexp(1.0, static_cast<int>(block) - 20);
            if (freq < 20.0 || freq > 18000.0) continue;
            phases[static_cast<size_t>(ch)] += (kTwoPi * freq) / static_cast<double>(sampleRate);
            if (phases[static_cast<size_t>(ch)] >= kTwoPi) phases[static_cast<size_t>(ch)] -= kTwoPi;
            // Read operator 4 total level (0x4C + localCh) for approximate channel volume
            const uint8_t tl = regs[0x4C + localCh] & 0x7Fu;
            const double amp = (tl >= 96u) ? 0.0 : (2400.0 * std::pow(2.0, -static_cast<double>(tl) / 16.0));
            const double mod = 0.75 * std::sin(phases[static_cast<size_t>(ch)] * 2.0);
            const double car = std::sin(phases[static_cast<size_t>(ch)] + mod);
            sum += static_cast<int32_t>(car * amp);
        }
        return sum;
    }
};

struct AudioEngine {
    static constexpr uint32_t kSampleRate = 48000u;
    Sn76489Psg psg{};
    Ym2413Fm ym2413{};
    Ym2612Fm ym2612{};
    algol::core::SoundMode soundMode = algol::core::SoundMode::Original;
    float masterVolume = 0.85f;

    // Generates 1 frame (800 stereo samples @ 48kHz / 60fps) of real synthesized PCM output
    void mixFrame(std::vector<int16_t>& stereoOut) {
        constexpr size_t kSamplesPerFrame = kSampleRate / 60u;
        stereoOut.resize(kSamplesPerFrame * 2u);

        const bool allowPsg = (soundMode != algol::core::SoundMode::AlwaysFm) || (!ym2413.enabled && !ym2612.enabled) || (ym2413.writeCount == 0 && ym2612.writeCount == 0);
        const bool allowFm2413 = (soundMode != algol::core::SoundMode::AlwaysPsg) && ym2413.enabled;
        const bool allowFm2612 = (soundMode != algol::core::SoundMode::AlwaysPsg) && ym2612.enabled;

        for (size_t i = 0; i < kSamplesPerFrame; ++i) {
            int32_t sample = 0;
            if (allowPsg) sample += psg.stepSample(kSampleRate);
            if (allowFm2413) sample += ym2413.stepSample(kSampleRate);
            if (allowFm2612) sample += ym2612.stepSample(kSampleRate);
            sample = static_cast<int32_t>(sample * masterVolume);
            const int16_t clamped = static_cast<int16_t>(std::clamp(sample, -32767, 32767));
            stereoOut[i * 2u] = clamped;
            stereoOut[i * 2u + 1u] = clamped;
        }
    }
};

} // namespace algol::audio
