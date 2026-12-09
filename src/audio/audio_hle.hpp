#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace algol::audio {

// Texas Instruments SN76489 PSG (Master System & Mega Drive)
class Sn76489Psg {
public:
    std::array<uint16_t, 4> toneRegs{};
    std::array<uint8_t, 4> attenuation{0x0F, 0x0F, 0x0F, 0x0F}; // 0x0F = silence
    uint8_t latchedChannel = 0;
    bool latchedVolume = false;
    uint64_t writeCount = 0;

    void write(uint8_t data) noexcept {
        writeCount++;
        if (data & 0x80u) {
            latchedChannel = static_cast<uint8_t>((data >> 5) & 0x03u);
            latchedVolume = (data & 0x10u) != 0;
            if (latchedVolume) {
                attenuation[latchedChannel] = static_cast<uint8_t>(data & 0x0Fu);
            } else {
                toneRegs[latchedChannel] = static_cast<uint16_t>((toneRegs[latchedChannel] & 0x03F0u) | (data & 0x0Fu));
            }
        } else {
            if (latchedVolume) {
                attenuation[latchedChannel] = static_cast<uint8_t>(data & 0x0Fu);
            } else {
                toneRegs[latchedChannel] = static_cast<uint16_t>((toneRegs[latchedChannel] & 0x000Fu) | ((data & 0x3Fu) << 4));
            }
        }
    }
};

// Yamaha YM2413 OPLL FM (Master System Japan — Phantasy Star I FM soundtrack)
class Ym2413Fm {
public:
    bool enabled = false;
    uint8_t addressLatch = 0;
    std::array<uint8_t, 64> regs{};
    uint64_t writeCount = 0;

    void writeAddress(uint8_t addr) noexcept { addressLatch = static_cast<uint8_t>(addr & 0x3Fu); }
    void writeData(uint8_t data) noexcept {
        regs[addressLatch] = data;
        writeCount++;
    }
};

// Yamaha YM2612 OPN2 FM (Mega Drive — Phantasy Star II & IV)
class Ym2612Fm {
public:
    uint8_t addrPart0 = 0;
    uint8_t addrPart1 = 0;
    std::array<uint8_t, 256> part0Regs{};
    std::array<uint8_t, 256> part1Regs{};
    uint64_t writeCount = 0;

    void writePort(uint8_t port, uint8_t value) noexcept {
        switch (port & 0x03u) {
            case 0: addrPart0 = value; break;
            case 1: part0Regs[addrPart0] = value; writeCount++; break;
            case 2: addrPart1 = value; break;
            case 3: part1Regs[addrPart1] = value; writeCount++; break;
        }
    }
};

struct AudioEngine {
    static constexpr uint32_t kSampleRate = 48000u;
    Sn76489Psg psg{};
    Ym2413Fm ym2413{};
    Ym2612Fm ym2612{};
    float masterVolume = 1.0f;

    // Generates 1 frame (800 stereo samples @ 48kHz / 60fps) of deterministic PCM output
    void mixFrame(std::vector<int16_t>& stereoOut) const {
        constexpr size_t kSamplesPerFrame = kSampleRate / 60u;
        stereoOut.assign(kSamplesPerFrame * 2u, 0);
        // Subtle deterministic tone activity indicator when PSG channels are unmuted
        int32_t activeChannels = 0;
        for (uint8_t att : psg.attenuation) {
            if (att < 0x0Fu) activeChannels++;
        }
        if (activeChannels > 0) {
            const int16_t amp = static_cast<int16_t>(activeChannels * 512 * masterVolume);
            for (size_t i = 0; i < kSamplesPerFrame; ++i) {
                const int16_t s = ((i / 16u) % 2u == 0u) ? amp : static_cast<int16_t>(-amp);
                stereoOut[i * 2u] = s;
                stereoOut[i * 2u + 1u] = s;
            }
        }
    }
};

} // namespace algol::audio
