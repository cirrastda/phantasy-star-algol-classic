#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace algol::graphics {

enum class GraphicsBackend {
    Auto,
    Direct3D11,
    Vulkan,
    OpenGL45
};

inline const char* backendName(GraphicsBackend b) noexcept {
    switch (b) {
        case GraphicsBackend::Direct3D11: return "Direct3D 11";
        case GraphicsBackend::Vulkan:     return "Vulkan";
        case GraphicsBackend::OpenGL45:   return "OpenGL 4.5";
        case GraphicsBackend::Auto:
        default:                          return "Auto (Direct3D 11 / Vulkan)";
    }
}

struct Rgba8 {
    uint8_t r = 0, g = 0, b = 0, a = 255;
};

// Decomposed VDP layers exposed to the Graphic Style pipeline (including Classic / Sea of Stars)
struct VdpFrameLayers {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<Rgba8> backdrop{};
    std::vector<Rgba8> planeB{};
    std::vector<Rgba8> planeA{};
    std::vector<Rgba8> sprites{};
    std::vector<Rgba8> emissiveMask{};
    std::vector<Rgba8> composited{};

    void resize(uint32_t w, uint32_t h) {
        width = w;
        height = h;
        const size_t n = static_cast<size_t>(w) * h;
        backdrop.assign(n, Rgba8{0, 0, 0, 255});
        planeB.assign(n, Rgba8{0, 0, 0, 0});
        planeA.assign(n, Rgba8{0, 0, 0, 0});
        sprites.assign(n, Rgba8{0, 0, 0, 0});
        emissiveMask.assign(n, Rgba8{0, 0, 0, 0});
        composited.assign(n, Rgba8{0, 0, 0, 255});
    }
};

// Sega Master System VDP (TMS9918 / Mode 4 — 256x192, 16 KiB VRAM, 32-byte CRAM RGB222)
class SmsVdp {
public:
    static constexpr uint32_t kWidth = 256;
    static constexpr uint32_t kHeight = 192;

    std::array<uint8_t, 16384> vram{};
    std::array<uint8_t, 32> cram{};
    std::array<uint8_t, 11> regs{};
    uint8_t status = 0x00;
    uint16_t addrReg = 0x0000;
    uint8_t codeReg = 0;
    bool controlLatch = false;
    uint8_t controlLowByte = 0;
    uint64_t frameCount = 0;

    void writeControl(uint8_t value) noexcept {
        if (!controlLatch) {
            controlLowByte = value;
            controlLatch = true;
            return;
        }
        controlLatch = false;
        codeReg = static_cast<uint8_t>((value >> 6) & 0x03u);
        addrReg = static_cast<uint16_t>(controlLowByte | ((static_cast<uint16_t>(value) & 0x3Fu) << 8));
        if (codeReg == 2u) {
            const uint8_t regIdx = static_cast<uint8_t>(value & 0x0Fu);
            if (regIdx < regs.size()) {
                regs[regIdx] = controlLowByte;
            }
        }
    }

    void writeData(uint8_t value) noexcept {
        controlLatch = false;
        if (codeReg == 3u) {
            cram[addrReg & 0x1Fu] = value;
        } else {
            vram[addrReg & 0x3FFFu] = value;
        }
        addrReg = static_cast<uint16_t>((addrReg + 1u) & 0x3FFFu);
    }

    uint8_t readStatus() noexcept {
        controlLatch = false;
        const uint8_t s = status;
        status &= static_cast<uint8_t>(~0x80u); // Clear VBlank flag on read
        return s;
    }

    static Rgba8 decodeSmsColor(uint8_t rgb222) noexcept {
        const auto expand = [](uint8_t v) -> uint8_t { return static_cast<uint8_t>(v * 85u); };
        return Rgba8{
            expand(rgb222 & 0x03u),
            expand((rgb222 >> 2) & 0x03u),
            expand((rgb222 >> 4) & 0x03u),
            255u
        };
    }

    void beginVBlank(VdpFrameLayers& out) {
        status |= 0x80u;
        frameCount++;
        if (out.width != kWidth || out.height != kHeight) {
            out.resize(kWidth, kHeight);
        }
        const uint8_t bgIndex = static_cast<uint8_t>(16u + (regs[7] & 0x0Fu));
        const Rgba8 bg = decodeSmsColor(cram[bgIndex & 0x1Fu]);
        std::fill(out.backdrop.begin(), out.backdrop.end(), bg);
        std::fill(out.composited.begin(), out.composited.end(), bg);
    }
};

// Sega Mega Drive VDP (YM7101 — 320x224, 64 KiB VRAM, 64-entry CRAM RGB333, Plane A/B/Window/Sprites)
class MegaDriveVdp {
public:
    static constexpr uint32_t kWidth = 320;
    static constexpr uint32_t kHeight = 224;

    std::array<uint8_t, 65536> vram{};
    std::array<uint16_t, 64> cram{};
    std::array<uint16_t, 40> vsram{};
    std::array<uint8_t, 24> regs{};
    uint16_t status = 0x3400u; // FIFO empty + NTSC
    uint64_t frameCount = 0;

    void writeControl16(uint16_t value) noexcept {
        if ((value & 0xC000u) == 0x8000u) {
            const uint8_t regIdx = static_cast<uint8_t>((value >> 8) & 0x1Fu);
            if (regIdx < regs.size()) {
                regs[regIdx] = static_cast<uint8_t>(value & 0xFFu);
            }
        }
    }

    uint16_t readStatus16() const noexcept {
        return status;
    }

    static Rgba8 decodeMdColor(uint16_t bgr333) noexcept {
        const auto expand = [](uint16_t v) -> uint8_t { return static_cast<uint8_t>((v * 255u) / 7u); };
        return Rgba8{
            expand((bgr333 >> 1) & 0x07u),
            expand((bgr333 >> 5) & 0x07u),
            expand((bgr333 >> 9) & 0x07u),
            255u
        };
    }

    void beginVBlank(VdpFrameLayers& out) {
        status |= 0x0008u; // VBlank active
        frameCount++;
        if (out.width != kWidth || out.height != kHeight) {
            out.resize(kWidth, kHeight);
        }
        const uint8_t bgIdx = static_cast<uint8_t>(regs[7] & 0x3Fu);
        const Rgba8 bg = decodeMdColor(cram[bgIdx]);
        std::fill(out.backdrop.begin(), out.backdrop.end(), bg);
        std::fill(out.composited.begin(), out.composited.end(), bg);
    }
};

} // namespace algol::graphics
