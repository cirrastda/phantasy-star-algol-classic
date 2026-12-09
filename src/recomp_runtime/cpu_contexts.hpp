#pragma once
#include <array>
#include <cstdint>

namespace algol::runtime {

// Zilog Z80 CPU context for Phantasy Star I (Sega Master System)
struct Z80Context {
    uint8_t a = 0, f = 0;
    uint8_t b = 0, c = 0;
    uint8_t d = 0, e = 0;
    uint8_t h = 0, l = 0;
    uint16_t ix = 0, iy = 0;
    uint16_t sp = 0xDFF0u;
    uint16_t pc = 0x0000u;
    uint8_t im = 1;
    uint8_t bankSlot0 = 0;
    uint8_t bankSlot1 = 1;
    uint8_t bankSlot2 = 2;
    bool iff1 = false;
    bool iff2 = false;
    bool halted = false;
    uint64_t cycles = 0;

    uint16_t af() const noexcept { return static_cast<uint16_t>((static_cast<uint16_t>(a) << 8) | f); }
    void setAf(uint16_t v) noexcept {
        a = static_cast<uint8_t>((v >> 8) & 0xFFu);
        f = static_cast<uint8_t>(v & 0xFFu);
    }
    uint16_t bc() const noexcept { return static_cast<uint16_t>((static_cast<uint16_t>(b) << 8) | c); }
    uint16_t de() const noexcept { return static_cast<uint16_t>((static_cast<uint16_t>(d) << 8) | e); }
    uint16_t hl() const noexcept { return static_cast<uint16_t>((static_cast<uint16_t>(h) << 8) | l); }
};

// Motorola 68000 CPU context for Phantasy Star II & IV (Sega Mega Drive / Genesis)
struct M68kContext {
    std::array<uint32_t, 8> d{};
    std::array<uint32_t, 8> a{};
    uint32_t pc = 0x00000000u;
    uint16_t sr = 0x2700u;
    bool stopped = false;
    uint64_t cycles = 0;
};

} // namespace algol::runtime
