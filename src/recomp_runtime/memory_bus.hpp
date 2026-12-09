#pragma once
#include <array>
#include <cstdint>
#include <vector>
#include "recomp_runtime/cpu_contexts.hpp"

namespace algol::runtime {

// Sega Master System Memory Bus (Sega Mapper 16 KiB banks + 8 KiB System RAM + VDP/PSG I/O)
class SmsBus {
public:
    std::vector<uint8_t> rom{};
    std::array<uint8_t, 8192> ram{};
    uint64_t fallbackSteps = 0;

    uint8_t read8(const Z80Context& ctx, uint16_t addr) const noexcept {
        if (addr < 0x0400u) {
            return addr < rom.size() ? rom[addr] : 0xFFu;
        }
        if (addr < 0x4000u) {
            const size_t idx = static_cast<size_t>(ctx.bankSlot0) * 0x4000u + addr;
            return idx < rom.size() ? rom[idx] : 0xFFu;
        }
        if (addr < 0x8000u) {
            const size_t idx = static_cast<size_t>(ctx.bankSlot1) * 0x4000u + (addr - 0x4000u);
            return idx < rom.size() ? rom[idx] : 0xFFu;
        }
        if (addr < 0xC000u) {
            const size_t idx = static_cast<size_t>(ctx.bankSlot2) * 0x4000u + (addr - 0x8000u);
            return idx < rom.size() ? rom[idx] : 0xFFu;
        }
        return ram[addr & 0x1FFFu];
    }

    void write8(Z80Context& ctx, uint16_t addr, uint8_t value) noexcept {
        if (addr >= 0xC000u) {
            ram[addr & 0x1FFFu] = value;
            if (addr == 0xFFFDu) ctx.bankSlot0 = value;
            else if (addr == 0xFFFEu) ctx.bankSlot1 = value;
            else if (addr == 0xFFFFu) ctx.bankSlot2 = value;
        }
    }

    void push16(Z80Context& ctx, uint16_t value) noexcept {
        ctx.sp = static_cast<uint16_t>(ctx.sp - 1u);
        write8(ctx, ctx.sp, static_cast<uint8_t>((value >> 8) & 0xFFu));
        ctx.sp = static_cast<uint16_t>(ctx.sp - 1u);
        write8(ctx, ctx.sp, static_cast<uint8_t>(value & 0xFFu));
    }

    uint16_t pop16(Z80Context& ctx) noexcept {
        const uint8_t lo = read8(ctx, ctx.sp);
        ctx.sp = static_cast<uint16_t>(ctx.sp + 1u);
        const uint8_t hi = read8(ctx, ctx.sp);
        ctx.sp = static_cast<uint16_t>(ctx.sp + 1u);
        return static_cast<uint16_t>((static_cast<uint16_t>(hi) << 8) | lo);
    }

    uint8_t ioRead(uint8_t /*port*/) const noexcept { return 0x00u; }
    void ioWrite(uint8_t /*port*/, uint8_t /*value*/) noexcept {}

    void fallbackStepZ80(Z80Context& ctx) noexcept {
        fallbackSteps++;
        ctx.cycles += 4;
    }
};

// Sega Mega Drive / Genesis Memory Bus (24-bit Big-Endian ROM + 64 KiB Work RAM + TMSS/VDP)
class MegaDriveBus {
public:
    std::vector<uint8_t> rom{};
    std::array<uint8_t, 65536> wram{};
    uint32_t tmssRegister = 0;
    uint64_t fallbackSteps = 0;

    uint8_t read8(uint32_t addr) const noexcept {
        const uint32_t a = addr & 0x00FFFFFFu;
        if (a < 0x00400000u) {
            return a < rom.size() ? rom[a] : 0xFFu;
        }
        if (a >= 0x00E00000u) {
            return wram[a & 0xFFFFu];
        }
        return 0x00u;
    }

    uint16_t read16(uint32_t addr) const noexcept {
        return static_cast<uint16_t>(
            (static_cast<uint16_t>(read8(addr)) << 8) | static_cast<uint16_t>(read8(addr + 1u))
        );
    }

    uint32_t read32(uint32_t addr) const noexcept {
        return (static_cast<uint32_t>(read16(addr)) << 16) | static_cast<uint32_t>(read16(addr + 2u));
    }

    void write8(uint32_t addr, uint8_t value) noexcept {
        const uint32_t a = addr & 0x00FFFFFFu;
        if (a >= 0x00E00000u) {
            wram[a & 0xFFFFu] = value;
        }
    }

    void write16(uint32_t addr, uint16_t value) noexcept {
        write8(addr, static_cast<uint8_t>((value >> 8) & 0xFFu));
        write8(addr + 1u, static_cast<uint8_t>(value & 0xFFu));
    }

    void write32(uint32_t addr, uint32_t value) noexcept {
        if ((addr & 0x00FFFFFFu) == 0x00A14000u) {
            tmssRegister = value;
            return;
        }
        write16(addr, static_cast<uint16_t>((value >> 16) & 0xFFFFu));
        write16(addr + 2u, static_cast<uint16_t>(value & 0xFFFFu));
    }

    void push16(M68kContext& ctx, uint16_t value) noexcept {
        ctx.a[7] -= 2u;
        write16(ctx.a[7], value);
    }

    uint16_t pop16(M68kContext& ctx) noexcept {
        const uint16_t v = read16(ctx.a[7]);
        ctx.a[7] += 2u;
        return v;
    }

    void push32(M68kContext& ctx, uint32_t value) noexcept {
        ctx.a[7] -= 4u;
        write32(ctx.a[7], value);
    }

    uint32_t pop32(M68kContext& ctx) noexcept {
        const uint32_t v = read32(ctx.a[7]);
        ctx.a[7] += 4u;
        return v;
    }

    void fallbackStepM68k(M68kContext& ctx) noexcept {
        fallbackSteps++;
        ctx.cycles += 4;
    }
};

} // namespace algol::runtime
