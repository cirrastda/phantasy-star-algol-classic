#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>
#include "audio/audio_hle.hpp"
#include "graphics/vdp_layers.hpp"
#include "graphics/sms_vdp_renderer.hpp"
#include "input/input_manager.hpp"

namespace algol::runtime {

// Complete Zilog Z80 + Sega Master System Machine (Sega Mapper 32 banks, 32 KiB SRAM, Mode 4 VDP, PSG/FM, Input)
class SmsMachine {
public:
    static constexpr uint8_t kFlagC  = 0x01u;
    static constexpr uint8_t kFlagN  = 0x02u;
    static constexpr uint8_t kFlagPV = 0x04u;
    static constexpr uint8_t kFlagH  = 0x10u;
    static constexpr uint8_t kFlagZ  = 0x40u;
    static constexpr uint8_t kFlagS  = 0x80u;

    std::vector<uint8_t> rom{};
    std::array<uint8_t, 8192> ram{};
    std::array<uint8_t, 32768> sram{};
    algol::graphics::SmsVdp vdp{};
    algol::audio::AudioEngine audio{};
    algol::input::InputState input{};

    // Z80 registers
    uint8_t a = 0, f = 0, b = 0, c = 0, d = 0, e = 0, h = 0, l = 0;
    uint8_t a2 = 0, f2 = 0, b2 = 0, c2 = 0, d2 = 0, e2 = 0, h2 = 0, l2 = 0;
    uint16_t ix = 0, iy = 0, sp = 0xDFF0u, pc = 0x0000u;
    uint8_t iReg = 0, rReg = 0, im = 0;
    bool iff1 = false, iff2 = false, halted = false;
    uint64_t cycles = 0;
    uint64_t frames = 0;

    std::array<uint8_t, 3> bankSlot{ 0, 1, 2 };
    uint8_t sramControl = 0;
    uint8_t vCounter = 0;
    uint8_t vdpReadBuffer = 0;
    uint8_t portDD = 0xFFu;
    uint8_t portF2 = 0x00u; // SMS FM Audio Control latch (required for JP ROM 0x03AE..0x03BF FM detection)
    std::vector<uint8_t> pendingSoundCmds{}; // Mirrors writes to PS1 0xC004 for optional JP YM2413 FM co-processor

    bool defaultFmEnabled_ = false;
    double mesetaMultiplier = 1.0;
    double xpMultiplier = 1.0;
    bool preScaledMesetasThisFrame = false;
    // Battle XP reward (RAM 0xC2D0, loaded from the enemy record at PC 0x60D3) is scaled BEFORE the game
    // reads it for the victory message (PC 0x170D) and for AddXp + level-up (PC 0x1770).
    bool xpRewardScaled_ = false;
    uint16_t xpRewardScaledValue_ = 0;
    uint32_t lastScaledXpBase = 0;
    uint32_t lastScaledXpValue = 0;

    // True when the ROM contains the known PS1 XP reward routines (hook can fully replace the RAM poller for XP).
    bool xpHookAvailable() const noexcept {
        return rom.size() > 0x60D5u &&
               rom[0x170D] == 0x2Au && rom[0x170E] == 0xD0u && rom[0x170F] == 0xC2u &&
               rom[0x1710] == 0x22u && rom[0x1711] == 0xC5u && rom[0x1712] == 0xC2u &&
               rom[0x1770] == 0x2Au && rom[0x1771] == 0xD0u && rom[0x1772] == 0xC2u && rom[0x1773] == 0x19u &&
               rom[0x60D3] == 0x22u && rom[0x60D4] == 0xD0u && rom[0x60D5] == 0xC2u;
    }

    void scaleBattleXpReward() noexcept {
        const uint16_t cur = static_cast<uint16_t>(ram[0x02D0u] | (static_cast<uint16_t>(ram[0x02D1u]) << 8));
        if (cur == 0u) return;
        if (xpRewardScaled_ && cur == xpRewardScaledValue_) return; // already scaled for this battle
        const uint32_t scaled = algol::core::applyRewardMultiplier(cur, xpMultiplier, 65535u);
        ram[0x02D0u] = static_cast<uint8_t>(scaled & 0xFFu);
        ram[0x02D1u] = static_cast<uint8_t>((scaled >> 8) & 0xFFu);
        xpRewardScaled_ = true;
        xpRewardScaledValue_ = static_cast<uint16_t>(scaled);
        lastScaledXpBase = cur;
        lastScaledXpValue = scaled;
    }
    bool widescreen16x9 = false;
    algol::graphics::MetatileWidescreenCache widescreenCache{};

    void loadRom(std::vector<uint8_t> romBytes, bool enableFm = false) {
        rom = std::move(romBytes);
        defaultFmEnabled_ = enableFm;
        audio.ym2413.enabled = enableFm;
        reset();
    }

    void applySoundMode(algol::core::SoundMode mode) noexcept {
        audio.soundMode = mode;
        switch (mode) {
            case algol::core::SoundMode::AlwaysPsg:
                audio.ym2413.enabled = false;
                break;
            case algol::core::SoundMode::AlwaysFm:
                audio.ym2413.enabled = true;
                break;
            case algol::core::SoundMode::Original:
            default:
                audio.ym2413.enabled = defaultFmEnabled_;
                break;
        }
    }

    void reset() {
        a = f = b = c = d = e = h = l = 0;
        a2 = f2 = b2 = c2 = d2 = e2 = h2 = l2 = 0;
        ix = iy = 0;
        sp = 0xDFF0u;
        pc = 0x0000u;
        iReg = rReg = im = 0;
        iff1 = iff2 = halted = false;
        cycles = 0;
        frames = 0;
        bankSlot = { 0, 1, 2 };
        sramControl = 0;
        portF2 = 0x00u;
        pendingSoundCmds.clear();
        ram.fill(0);
        vdp = algol::graphics::SmsVdp{};
        audio.ym2413.regs.fill(0);
        audio.ym2413.writeCount = 0;
        preScaledMesetasThisFrame = false;
        xpRewardScaled_ = false;
        xpRewardScaledValue_ = 0;
        lastScaledXpBase = 0;
        lastScaledXpValue = 0;
    }

    uint16_t bc() const noexcept { return static_cast<uint16_t>((b << 8) | c); }
    void setBC(uint16_t v) noexcept { b = static_cast<uint8_t>(v >> 8); c = static_cast<uint8_t>(v & 0xFFu); }
    uint16_t de() const noexcept { return static_cast<uint16_t>((d << 8) | e); }
    void setDE(uint16_t v) noexcept { d = static_cast<uint8_t>(v >> 8); e = static_cast<uint8_t>(v & 0xFFu); }
    uint16_t hl() const noexcept { return static_cast<uint16_t>((h << 8) | l); }
    void setHL(uint16_t v) noexcept { h = static_cast<uint8_t>(v >> 8); l = static_cast<uint8_t>(v & 0xFFu); }
    uint16_t af() const noexcept { return static_cast<uint16_t>((a << 8) | f); }
    void setAF(uint16_t v) noexcept { a = static_cast<uint8_t>(v >> 8); f = static_cast<uint8_t>(v & 0xFFu); }

    uint8_t read8(uint16_t addr) const noexcept {
        const size_t numBanks = std::max<size_t>(1, rom.size() / 16384u);
        if (addr < 0x0400u) return addr < rom.size() ? rom[addr] : 0xFFu;
        if (addr < 0x4000u) {
            const size_t idx = (bankSlot[0] % numBanks) * 0x4000u + addr;
            return idx < rom.size() ? rom[idx] : 0xFFu;
        }
        if (addr < 0x8000u) {
            const size_t idx = (bankSlot[1] % numBanks) * 0x4000u + (addr - 0x4000u);
            return idx < rom.size() ? rom[idx] : 0xFFu;
        }
        if (addr < 0xC000u) {
            if (sramControl & 0x08u) {
                const size_t sramBank = (sramControl & 0x04u) ? 0x4000u : 0x0000u;
                return sram[sramBank + (addr - 0x8000u)];
            }
            const size_t idx = (bankSlot[2] % numBanks) * 0x4000u + (addr - 0x8000u);
            return idx < rom.size() ? rom[idx] : 0xFFu;
        }
        return ram[addr & 0x1FFFu];
    }

    void write8(uint16_t addr, uint8_t val) noexcept {
        if (addr >= 0x8000u && addr < 0xC000u) {
            if (sramControl & 0x08u) {
                const size_t sramBank = (sramControl & 0x04u) ? 0x4000u : 0x0000u;
                sram[sramBank + (addr - 0x8000u)] = val;
            }
            return;
        }
        if (addr >= 0xC000u) {
            ram[addr & 0x1FFFu] = val;
            if (addr == 0xC004u && val >= 0x81u) {
                pendingSoundCmds.push_back(val);
            }
            if (addr == 0xFFFCu) sramControl = val;
            else if (addr == 0xFFFDu) bankSlot[0] = val;
            else if (addr == 0xFFFEu) bankSlot[1] = val;
            else if (addr == 0xFFFFu) bankSlot[2] = val;
        }
    }

    uint16_t read16(uint16_t addr) const noexcept {
        return static_cast<uint16_t>(read8(addr) | (static_cast<uint16_t>(read8(static_cast<uint16_t>(addr + 1u))) << 8));
    }

    void write16(uint16_t addr, uint16_t val) noexcept {
        write8(addr, static_cast<uint8_t>(val & 0xFFu));
        write8(static_cast<uint16_t>(addr + 1u), static_cast<uint8_t>(val >> 8));
    }

    uint8_t fetch8() noexcept { return read8(pc++); }
    uint16_t fetch16() noexcept {
        const uint8_t lo = fetch8();
        const uint8_t hi = fetch8();
        return static_cast<uint16_t>(lo | (hi << 8));
    }

    void push16(uint16_t v) noexcept {
        write8(--sp, static_cast<uint8_t>(v >> 8));
        write8(--sp, static_cast<uint8_t>(v & 0xFFu));
    }

    uint16_t pop16() noexcept {
        const uint8_t lo = read8(sp++);
        const uint8_t hi = read8(sp++);
        return static_cast<uint16_t>(lo | (hi << 8));
    }

    uint8_t ioRead(uint8_t port) noexcept {
        if (port < 0x40u) return 0xFFu;
        if (port < 0x80u) return (port & 1u) == 0u ? vCounter : 0x00u;
        if (port < 0xC0u) {
            if ((port & 1u) == 0u) {
                vdp.controlLatch = false;
                const uint8_t val = vdpReadBuffer;
                vdpReadBuffer = vdp.vram[vdp.addrReg & 0x3FFFu];
                vdp.addrReg = static_cast<uint16_t>((vdp.addrReg + 1u) & 0x3FFFu);
                return val;
            }
            return vdp.readStatus();
        }
        if (port == 0xF2u) return audio.ym2413.enabled ? static_cast<uint8_t>(portF2 & 0x07u) : 0xFFu;
        return (port & 1u) == 0u ? input.toSmsPortDC() : portDD;
    }

    void ioWrite(uint8_t port, uint8_t val) noexcept {
        if (port >= 0x40u && port < 0x80u) {
            audio.psg.write(val);
        } else if (port >= 0x80u && port < 0xC0u) {
            if ((port & 1u) == 0u) {
                vdpReadBuffer = val;
                vdp.writeData(val);
            } else {
                vdp.writeControl(val);
                if (vdp.codeReg == 0u) {
                    vdpReadBuffer = vdp.vram[vdp.addrReg & 0x3FFFu];
                    vdp.addrReg = static_cast<uint16_t>((vdp.addrReg + 1u) & 0x3FFFu);
                }
            }
        } else if (port == 0xF0u && audio.ym2413.enabled) {
            audio.ym2413.writeAddress(val);
        } else if (port == 0xF1u && audio.ym2413.enabled) {
            audio.ym2413.writeData(val);
        } else if (port == 0xF2u && audio.ym2413.enabled) {
            portF2 = static_cast<uint8_t>(val & 0x07u);
        }
    }

    // True when this ROM contains the Japanese PS1 YM2413 FM sound driver in Bank 0x0C
    bool hasJpFmSoundDriver() const noexcept {
        return rom.size() > 0x30470u &&
               rom[0x03B1] == 0xD3u && rom[0x03B2] == 0xF2u &&
               rom[0x30052] == 0x3Au && rom[0x30053] == 0x00u && rom[0x30054] == 0xC0u &&
               rom[0x30466] == 0x3Au && rom[0x30467] == 0x04u && rom[0x30468] == 0xC0u;
    }

    // Executes a standalone Z80 sound driver subroutine (e.g. JP Bank 0x0C 0x8000 init / 0x8052 update) until RET
    void runSoundDriverCall(uint16_t entryAddr, uint32_t maxCycles = 35000u) noexcept {
        constexpr uint16_t kSentinelPc = 0xDFFCu;
        sp = 0xDFFAu;
        ram[0x1FFAu] = static_cast<uint8_t>(kSentinelPc & 0xFFu);
        ram[0x1FFBu] = static_cast<uint8_t>(kSentinelPc >> 8);
        pc = entryAddr;
        halted = false;
        uint32_t spent = 0;
        while (spent < maxCycles && pc != kSentinelPc && !halted) {
            spent += step();
        }
    }

    static uint8_t parityFlag(uint8_t v) noexcept {
        int bits = 0;
        for (int i = 0; i < 8; ++i) if (v & (1u << i)) bits++;
        return (bits & 1) == 0 ? kFlagPV : 0u;
    }

    uint8_t szp(uint8_t v) const noexcept {
        return ((v & 0x80u) ? kFlagS : 0u) | (v == 0u ? kFlagZ : 0u) | parityFlag(v);
    }

    void add8(uint8_t v, uint8_t carry = 0) noexcept {
        const uint16_t res = static_cast<uint16_t>(a) + v + carry;
        const uint8_t r8 = static_cast<uint8_t>(res & 0xFFu);
        const uint8_t hFlag = ((a & 0x0Fu) + (v & 0x0Fu) + carry) > 0x0Fu ? kFlagH : 0u;
        const uint8_t ov = (~(a ^ v) & (a ^ r8) & 0x80u) ? kFlagPV : 0u;
        a = r8;
        f = ((r8 & 0x80u) ? kFlagS : 0u) | (r8 == 0u ? kFlagZ : 0u) | hFlag | ov | (res > 0xFFu ? kFlagC : 0u);
    }

    void sub8(uint8_t v, uint8_t carry = 0, bool writeA = true) noexcept {
        const int32_t res = static_cast<int32_t>(a) - v - carry;
        const uint8_t r8 = static_cast<uint8_t>(res & 0xFF);
        const uint8_t hFlag = (static_cast<int32_t>(a & 0x0Fu) - (v & 0x0Fu) - carry) < 0 ? kFlagH : 0u;
        const uint8_t ov = ((a ^ v) & (a ^ r8) & 0x80u) ? kFlagPV : 0u;
        if (writeA) a = r8;
        f = ((r8 & 0x80u) ? kFlagS : 0u) | (r8 == 0u ? kFlagZ : 0u) | hFlag | ov | kFlagN | (res < 0 ? kFlagC : 0u);
    }

    uint8_t inc8(uint8_t v) noexcept {
        const uint8_t r = static_cast<uint8_t>(v + 1u);
        f = (f & kFlagC) | ((r & 0x80u) ? kFlagS : 0u) | (r == 0u ? kFlagZ : 0u) |
            ((v & 0x0Fu) == 0x0Fu ? kFlagH : 0u) | (v == 0x7Fu ? kFlagPV : 0u);
        return r;
    }

    uint8_t dec8(uint8_t v) noexcept {
        const uint8_t r = static_cast<uint8_t>(v - 1u);
        f = (f & kFlagC) | kFlagN | ((r & 0x80u) ? kFlagS : 0u) | (r == 0u ? kFlagZ : 0u) |
            ((v & 0x0Fu) == 0x00u ? kFlagH : 0u) | (v == 0x80u ? kFlagPV : 0u);
        return r;
    }

    void aluOp(uint8_t y, uint8_t v) noexcept {
        switch (y & 7u) {
            case 0: add8(v, 0); break;
            case 1: add8(v, f & kFlagC); break;
            case 2: sub8(v, 0, true); break;
            case 3: sub8(v, f & kFlagC, true); break;
            case 4: a &= v; f = szp(a) | kFlagH; break;
            case 5: a ^= v; f = szp(a); break;
            case 6: a |= v; f = szp(a); break;
            case 7: sub8(v, 0, false); break;
        }
    }

    bool cond(uint8_t cc) const noexcept {
        switch (cc & 7u) {
            case 0: return (f & kFlagZ) == 0u;
            case 1: return (f & kFlagZ) != 0u;
            case 2: return (f & kFlagC) == 0u;
            case 3: return (f & kFlagC) != 0u;
            case 4: return (f & kFlagPV) == 0u;
            case 5: return (f & kFlagPV) != 0u;
            case 6: return (f & kFlagS) == 0u;
            case 7: return (f & kFlagS) != 0u;
        }
        return false;
    }

    uint8_t getReg8(uint8_t idx, bool useOverride = false, uint16_t addrOverride = 0) const noexcept {
        switch (idx & 7u) {
            case 0: return b; case 1: return c; case 2: return d; case 3: return e;
            case 4: return h; case 5: return l;
            case 6: return read8(useOverride ? addrOverride : hl());
            case 7: return a;
        }
        return 0;
    }

    void setReg8(uint8_t idx, uint8_t val, bool useOverride = false, uint16_t addrOverride = 0) noexcept {
        switch (idx & 7u) {
            case 0: b = val; break; case 1: c = val; break; case 2: d = val; break; case 3: e = val; break;
            case 4: h = val; break; case 5: l = val; break;
            case 6: write8(useOverride ? addrOverride : hl(), val); break;
            case 7: a = val; break;
        }
    }

    uint16_t getRP(uint8_t p, int idxMode = 0) const noexcept {
        if (p == 0) return bc();
        if (p == 1) return de();
        if (p == 2) return idxMode == 1 ? ix : idxMode == 2 ? iy : hl();
        return sp;
    }

    void setRP(uint8_t p, uint16_t v, int idxMode = 0) noexcept {
        if (p == 0) setBC(v);
        else if (p == 1) setDE(v);
        else if (p == 2) {
            if (idxMode == 1) ix = v;
            else if (idxMode == 2) iy = v;
            else setHL(v);
        } else sp = v;
    }

    uint16_t getRP2(uint8_t p, int idxMode = 0) const noexcept {
        return p == 3 ? af() : getRP(p, idxMode);
    }

    void setRP2(uint8_t p, uint16_t v, int idxMode = 0) noexcept {
        if (p == 3) setAF(v); else setRP(p, v, idxMode);
    }

    uint32_t execCB(uint8_t op, bool useOverride = false, uint16_t addrOverride = 0) noexcept {
        const uint8_t x = (op >> 6) & 3u, y = (op >> 3) & 7u, z = op & 7u;
        const uint8_t val = useOverride ? read8(addrOverride) : getReg8(z);
        if (x == 0) {
            uint8_t r = val, cy = 0;
            switch (y) {
                case 0: cy = (val >> 7) & 1u; r = static_cast<uint8_t>((val << 1) | cy); break;
                case 1: cy = val & 1u; r = static_cast<uint8_t>((val >> 1) | (cy << 7)); break;
                case 2: cy = (val >> 7) & 1u; r = static_cast<uint8_t>((val << 1) | (f & kFlagC)); break;
                case 3: cy = val & 1u; r = static_cast<uint8_t>((val >> 1) | ((f & kFlagC) << 7)); break;
                case 4: cy = (val >> 7) & 1u; r = static_cast<uint8_t>(val << 1); break;
                case 5: cy = val & 1u; r = static_cast<uint8_t>((val >> 1) | (val & 0x80u)); break;
                case 6: cy = (val >> 7) & 1u; r = static_cast<uint8_t>((val << 1) | 1u); break;
                case 7: cy = val & 1u; r = static_cast<uint8_t>(val >> 1); break;
            }
            f = szp(r) | cy;
            if (useOverride) write8(addrOverride, r); else setReg8(z, r);
        } else if (x == 1) {
            const bool bitSet = (val & (1u << y)) != 0u;
            f = (f & kFlagC) | kFlagH | (bitSet ? 0u : (kFlagZ | kFlagPV)) | ((y == 7u && bitSet) ? kFlagS : 0u);
        } else if (x == 2) {
            const uint8_t r = static_cast<uint8_t>(val & ~(1u << y));
            if (useOverride) write8(addrOverride, r); else setReg8(z, r);
        } else {
            const uint8_t r = static_cast<uint8_t>(val | (1u << y));
            if (useOverride) write8(addrOverride, r); else setReg8(z, r);
        }
        return 8u;
    }

    uint32_t execED(uint8_t op) noexcept {
        const uint8_t x = (op >> 6) & 3u, y = (op >> 3) & 7u, z = op & 7u;
        const uint8_t p = y >> 1, q = y & 1u;
        if (x == 1) {
            if (z == 0) { const uint8_t v = ioRead(c); if (y != 6) setReg8(y, v); f = (f & kFlagC) | szp(v); return 12u; }
            if (z == 1) { ioWrite(c, y == 6 ? 0u : getReg8(y)); return 12u; }
            if (z == 2) {
                const uint16_t hlv = hl(), rp = getRP(p); const uint8_t cy = f & kFlagC;
                if (q == 0) {
                    const int32_t res = static_cast<int32_t>(hlv) - rp - cy;
                    const uint16_t r16 = static_cast<uint16_t>(res & 0xFFFF);
                    setHL(r16);
                    f = kFlagN | ((r16 & 0x8000u) ? kFlagS : 0u) | (r16 == 0u ? kFlagZ : 0u) | (res < 0 ? kFlagC : 0u);
                } else {
                    const uint32_t res = static_cast<uint32_t>(hlv) + rp + cy;
                    const uint16_t r16 = static_cast<uint16_t>(res & 0xFFFFu);
                    setHL(r16);
                    f = ((r16 & 0x8000u) ? kFlagS : 0u) | (r16 == 0u ? kFlagZ : 0u) | (res > 0xFFFFu ? kFlagC : 0u);
                }
                return 15u;
            }
            if (z == 3) {
                const uint16_t nn = fetch16();
                if (q == 0) write16(nn, getRP(p)); else setRP(p, read16(nn));
                return 20u;
            }
            if (z == 4) { const uint8_t oldA = a; a = 0; sub8(oldA, 0, true); return 8u; }
            if (z == 5) { iff1 = iff2; pc = pop16(); return 14u; }
            if (z == 6) { static constexpr uint8_t modes[8] = {0,0,1,2,0,0,1,2}; im = modes[y]; return 8u; }
            if (z == 7) {
                if (y == 0) iReg = a;
                else if (y == 1) rReg = a;
                else if (y == 2) { a = iReg; f = (f & kFlagC) | ((a & 0x80u) ? kFlagS : 0u) | (a == 0u ? kFlagZ : 0u) | (iff2 ? kFlagPV : 0u); }
                else if (y == 3) { a = rReg; f = (f & kFlagC) | ((a & 0x80u) ? kFlagS : 0u) | (a == 0u ? kFlagZ : 0u) | (iff2 ? kFlagPV : 0u); }
                else if (y == 4) {
                    const uint16_t addr = hl(); const uint8_t m = read8(addr);
                    write8(addr, static_cast<uint8_t>(((a & 0x0Fu) << 4) | (m >> 4)));
                    a = static_cast<uint8_t>((a & 0xF0u) | (m & 0x0Fu));
                    f = (f & kFlagC) | szp(a);
                } else if (y == 5) {
                    const uint16_t addr = hl(); const uint8_t m = read8(addr);
                    write8(addr, static_cast<uint8_t>(((m & 0x0Fu) << 4) | (a & 0x0Fu)));
                    a = static_cast<uint8_t>((a & 0xF0u) | (m >> 4));
                    f = (f & kFlagC) | szp(a);
                }
                return 9u;
            }
        }
        if (x == 2 && y >= 4 && z <= 3) {
            const int16_t dir = (y & 1u) == 0u ? 1 : -1;
            const bool repeat = y >= 6;
            if (z == 0) {
                write8(de(), read8(hl()));
                setHL(static_cast<uint16_t>(hl() + dir));
                setDE(static_cast<uint16_t>(de() + dir));
                const uint16_t bcv = static_cast<uint16_t>(bc() - 1u);
                setBC(bcv);
                f = (f & (kFlagS | kFlagZ | kFlagC)) | (bcv != 0u ? kFlagPV : 0u);
                if (repeat && bcv != 0u) { pc = static_cast<uint16_t>(pc - 2u); return 21u; }
                return 16u;
            }
            if (z == 1) {
                const uint8_t res = static_cast<uint8_t>(a - read8(hl()));
                setHL(static_cast<uint16_t>(hl() + dir));
                const uint16_t bcv = static_cast<uint16_t>(bc() - 1u);
                setBC(bcv);
                f = (f & kFlagC) | kFlagN | ((res & 0x80u) ? kFlagS : 0u) | (res == 0u ? kFlagZ : 0u) | (bcv != 0u ? kFlagPV : 0u);
                if (repeat && bcv != 0u && res != 0u) { pc = static_cast<uint16_t>(pc - 2u); return 21u; }
                return 16u;
            }
            if (z == 2) {
                write8(hl(), ioRead(c));
                setHL(static_cast<uint16_t>(hl() + dir));
                b = static_cast<uint8_t>(b - 1u);
                f = (b == 0u ? kFlagZ : 0u) | kFlagN;
                if (repeat && b != 0u) { pc = static_cast<uint16_t>(pc - 2u); return 21u; }
                return 16u;
            }
            if (z == 3) {
                b = static_cast<uint8_t>(b - 1u);
                ioWrite(c, read8(hl()));
                setHL(static_cast<uint16_t>(hl() + dir));
                f = (b == 0u ? kFlagZ : 0u) | kFlagN;
                if (repeat && b != 0u) { pc = static_cast<uint16_t>(pc - 2u); return 21u; }
                return 16u;
            }
        }
        return 8u;
    }

    uint32_t step() noexcept {
        if (halted) { cycles += 4; return 4u; }

        int idxMode = 0;
        uint8_t op = fetch8();
        while (op == 0xDDu || op == 0xFDu) {
            idxMode = (op == 0xDDu) ? 1 : 2;
            op = fetch8();
        }

        if (op == 0xCBu) {
            if (idxMode != 0) {
                const int8_t disp = static_cast<int8_t>(fetch8());
                const uint16_t addr = static_cast<uint16_t>((idxMode == 1 ? ix : iy) + disp);
                const uint32_t cy = execCB(fetch8(), true, addr) + 12u;
                cycles += cy;
                return cy;
            }
            const uint32_t cy = execCB(fetch8());
            cycles += cy;
            return cy;
        }
        if (op == 0xEDu) {
            const uint32_t cy = execED(fetch8());
            cycles += cy;
            return cy;
        }

        const uint8_t x = (op >> 6) & 3u, y = (op >> 3) & 7u, z = op & 7u;
        const uint8_t p = y >> 1, q = y & 1u;

        auto getIdxAddr = [&]() noexcept -> uint16_t {
            if (idxMode == 0) return hl();
            const int8_t disp = static_cast<int8_t>(fetch8());
            return static_cast<uint16_t>((idxMode == 1 ? ix : iy) + disp);
        };

        uint32_t cy = 4u;
        if (x == 0) {
            if (z == 0) {
                if (y == 0) { cy = 4u; }
                else if (y == 1) { std::swap(a, a2); std::swap(f, f2); cy = 4u; }
                else if (y == 2) { const int8_t d0 = static_cast<int8_t>(fetch8()); if (--b != 0u) { pc = static_cast<uint16_t>(pc + d0); cy = 13u; } else cy = 8u; }
                else if (y == 3) { const int8_t d0 = static_cast<int8_t>(fetch8()); pc = static_cast<uint16_t>(pc + d0); cy = 12u; }
                else { const int8_t d0 = static_cast<int8_t>(fetch8()); if (cond(y - 4u)) { pc = static_cast<uint16_t>(pc + d0); cy = 12u; } else cy = 7u; }
            } else if (z == 1) {
                if (q == 0) { setRP(p, fetch16(), idxMode); cy = 10u; }
                else {
                    const uint32_t res = static_cast<uint32_t>(getRP(2, idxMode)) + getRP(p, idxMode);
                    setRP(2, static_cast<uint16_t>(res & 0xFFFFu), idxMode);
                    f = (f & (kFlagS | kFlagZ | kFlagPV)) | (res > 0xFFFFu ? kFlagC : 0u);
                    cy = 11u;
                }
            } else if (z == 2) {
                if (p == 0) { if (q == 0) write8(bc(), a); else a = read8(bc()); cy = 7u; }
                else if (p == 1) { if (q == 0) write8(de(), a); else a = read8(de()); cy = 7u; }
                else if (p == 2) { const uint16_t nn = fetch16(); if (q == 0) write16(nn, getRP(2, idxMode)); else setRP(2, read16(nn), idxMode); cy = 16u; }
                else { const uint16_t nn = fetch16(); if (q == 0) write8(nn, a); else a = read8(nn); cy = 13u; }
            } else if (z == 3) {
                setRP(p, static_cast<uint16_t>(getRP(p, idxMode) + (q == 0 ? 1 : -1)), idxMode); cy = 6u;
            } else if (z == 4) {
                const bool ov = (y == 6 && idxMode != 0); const uint16_t ad = ov ? getIdxAddr() : 0u;
                setReg8(y, inc8(getReg8(y, ov, ad)), ov, ad); cy = (y == 6 ? 11u : 4u);
            } else if (z == 5) {
                const bool ov = (y == 6 && idxMode != 0); const uint16_t ad = ov ? getIdxAddr() : 0u;
                setReg8(y, dec8(getReg8(y, ov, ad)), ov, ad); cy = (y == 6 ? 11u : 4u);
            } else if (z == 6) {
                const bool ov = (y == 6 && idxMode != 0); const uint16_t ad = ov ? getIdxAddr() : 0u;
                setReg8(y, fetch8(), ov, ad); cy = (y == 6 ? 10u : 7u);
            } else {
                if (y == 0) { const uint8_t cy0 = (a >> 7) & 1u; a = static_cast<uint8_t>((a << 1) | cy0); f = (f & (kFlagS | kFlagZ | kFlagPV)) | cy0; }
                else if (y == 1) { const uint8_t cy0 = a & 1u; a = static_cast<uint8_t>((a >> 1) | (cy0 << 7)); f = (f & (kFlagS | kFlagZ | kFlagPV)) | cy0; }
                else if (y == 2) { const uint8_t cy0 = (a >> 7) & 1u; a = static_cast<uint8_t>((a << 1) | (f & kFlagC)); f = (f & (kFlagS | kFlagZ | kFlagPV)) | cy0; }
                else if (y == 3) { const uint8_t cy0 = a & 1u; a = static_cast<uint8_t>((a >> 1) | ((f & kFlagC) << 7)); f = (f & (kFlagS | kFlagZ | kFlagPV)) | cy0; }
                else if (y == 4) {
                    uint8_t corr = 0, cy0 = f & kFlagC;
                    if ((f & kFlagH) || (a & 0x0Fu) > 9u) corr |= 0x06u;
                    if (cy0 || a > 0x99u) { corr |= 0x60u; cy0 = kFlagC; }
                    a = (f & kFlagN) ? static_cast<uint8_t>(a - corr) : static_cast<uint8_t>(a + corr);
                    f = (f & kFlagN) | szp(a) | cy0;
                } else if (y == 5) { a ^= 0xFFu; f |= kFlagH | kFlagN; }
                else if (y == 6) { f = (f & (kFlagS | kFlagZ | kFlagPV)) | kFlagC; }
                else { const uint8_t prev = f & kFlagC; f = (f & (kFlagS | kFlagZ | kFlagPV)) | (prev ? kFlagH : kFlagC); }
                cy = 4u;
            }
        } else if (x == 1) {
            if (y == 6 && z == 6) { halted = true; cy = 4u; }
            else {
                const bool ov = ((y == 6 || z == 6) && idxMode != 0);
                const uint16_t ad = ov ? getIdxAddr() : 0u;
                setReg8(y, getReg8(z, ov, ad), ov, ad);
                cy = ov ? 7u : 4u;
            }
        } else if (x == 2) {
            const bool ov = (z == 6 && idxMode != 0);
            const uint16_t ad = ov ? getIdxAddr() : 0u;
            aluOp(y, getReg8(z, ov, ad));
            cy = (z == 6 ? 7u : 4u);
        } else {
            if (z == 0) { if (cond(y)) { pc = pop16(); cy = 11u; } else cy = 5u; }
            else if (z == 1) {
                if (q == 0) { setRP2(p, pop16(), idxMode); cy = 10u; }
                else if (p == 0) { pc = pop16(); cy = 10u; }
                else if (p == 1) { std::swap(b, b2); std::swap(c, c2); std::swap(d, d2); std::swap(e, e2); std::swap(h, h2); std::swap(l, l2); cy = 4u; }
                else if (p == 2) { pc = getRP(2, idxMode); cy = 4u; }
                else { sp = getRP(2, idxMode); cy = 6u; }
            } else if (z == 2) { const uint16_t nn = fetch16(); if (cond(y)) pc = nn; cy = 10u; }
            else if (z == 3) {
                if (y == 0) { pc = fetch16(); cy = 10u; }
                else if (y == 2) { ioWrite(fetch8(), a); cy = 11u; }
                else if (y == 3) { a = ioRead(fetch8()); cy = 11u; }
                else if (y == 4) { const uint16_t v = read16(sp); write16(sp, getRP(2, idxMode)); setRP(2, v, idxMode); cy = 19u; }
                else if (y == 5) { const uint16_t d0 = de(); setDE(hl()); setHL(d0); cy = 4u; }
                else if (y == 6) { iff1 = iff2 = false; cy = 4u; }
                else { iff1 = iff2 = true; cy = 4u; }
            } else if (z == 4) { const uint16_t nn = fetch16(); if (cond(y)) { push16(pc); pc = nn; cy = 17u; } else cy = 10u; }
            else if (z == 5) {
                if (q == 0) { push16(getRP2(p, idxMode)); cy = 11u; }
                else if (p == 0) { const uint16_t nn = fetch16(); push16(pc); pc = nn; cy = 17u; }
            } else if (z == 6) { aluOp(y, fetch8()); cy = 7u; }
            else { push16(pc); pc = static_cast<uint16_t>(y * 8u); cy = 11u; }
        }
        cycles += cy;
        return cy;
    }

    // Master System console PAUSE button triggers Z80 NMI at 0x0066
    void triggerPauseNmi() noexcept {
        if (rom.empty()) return;
        halted = false;
        iff2 = iff1;
        iff1 = false;
        push16(pc);
        pc = 0x0066u;
    }

    void runFrame(algol::graphics::VdpFrameLayers& outLayers) {
        constexpr uint32_t kCyclesPerLine = 228u;
        preScaledMesetasThisFrame = false;
        int32_t lineCounter = vdp.regs[10];
        for (uint32_t line = 0; line < 262u; ++line) {
            vCounter = static_cast<uint8_t>(line <= 0xDAu ? line : ((line - 6u) & 0xFFu));
            uint32_t lineCycles = 0;
            while (lineCycles < kCyclesPerLine) {
                if (pc == 0x2925u && mesetaMultiplier != 1.0 && rom.size() > 0x292Du &&
                    rom[0x2925] == 0x2Au && rom[0x2926] == 0xDDu && rom[0x2927] == 0xC2u &&
                    rom[0x292B] == 0xCDu && rom[0x292C] == 0x7Au && rom[0x292D] == 0x29u) {
                    const uint16_t baseM = static_cast<uint16_t>(ram[0x02DDu] | (static_cast<uint16_t>(ram[0x02DEu]) << 8));
                    if (baseM > 0u) {
                        const uint32_t scaled = algol::core::applyRewardMultiplier(baseM, mesetaMultiplier, 65535u);
                        ram[0x02DDu] = static_cast<uint8_t>(scaled & 0xFFu);
                        ram[0x02DEu] = static_cast<uint8_t>((scaled >> 8) & 0xFFu);
                        preScaledMesetasThisFrame = true;
                    }
                }
                if (pc == 0x60D3u && bankSlot[1] == 1u && xpHookAvailable()) {
                    xpRewardScaled_ = false; // new enemy reward is about to be loaded
                    xpRewardScaledValue_ = 0;
                } else if (xpMultiplier != 1.0 && (pc == 0x170Du || pc == 0x1770u) && xpHookAvailable()) {
                    scaleBattleXpReward();
                }
                lineCycles += step();
            }
            if (line <= 192u) {
                if (lineCounter == 0) {
                    lineCounter = vdp.regs[10];
                    if ((vdp.regs[0] & 0x10u) && iff1) {
                        halted = false;
                        iff1 = false;
                        push16(pc);
                        pc = 0x0038u;
                    }
                } else {
                    lineCounter--;
                }
            } else {
                lineCounter = vdp.regs[10];
            }
            if (line == 192u) {
                vdp.status |= 0x80u;
                if ((vdp.regs[1] & 0x20u) && iff1) {
                    halted = false;
                    iff1 = false;
                    push16(pc);
                    pc = 0x0038u;
                }
            }
        }
        if (widescreen16x9) {
            algol::graphics::SmsMode4Renderer::renderWidescreen(vdp, ram, widescreenCache, outLayers);
        } else {
            algol::graphics::SmsMode4Renderer::render(vdp, outLayers);
        }
        frames++;
    }

    std::vector<uint8_t> serializeState() const {
        std::vector<uint8_t> out;
        out.reserve(60000);
        auto wVal = [&](const auto& v) {
            const auto* p = reinterpret_cast<const uint8_t*>(&v);
            out.insert(out.end(), p, p + sizeof(v));
        };
        wVal(a); wVal(f); wVal(b); wVal(c); wVal(d); wVal(e); wVal(h); wVal(l);
        wVal(a2); wVal(f2); wVal(b2); wVal(c2); wVal(d2); wVal(e2); wVal(h2); wVal(l2);
        wVal(ix); wVal(iy); wVal(sp); wVal(pc);
        wVal(iReg); wVal(rReg); wVal(im); wVal(iff1); wVal(iff2); wVal(halted);
        wVal(cycles); wVal(frames);
        wVal(bankSlot); wVal(sramControl); wVal(vCounter); wVal(vdpReadBuffer); wVal(portDD);
        wVal(ram); wVal(sram);
        wVal(vdp.vram); wVal(vdp.cram); wVal(vdp.regs);
        wVal(vdp.status); wVal(vdp.addrReg); wVal(vdp.codeReg); wVal(vdp.controlLatch);
        wVal(vdp.controlLowByte); wVal(vdp.frameCount);
        wVal(audio.psg.toneRegs); wVal(audio.psg.attenuation);
        wVal(audio.psg.latchedChannel); wVal(audio.psg.latchedVolume);
        wVal(audio.ym2413.addressLatch); wVal(audio.ym2413.regs);
        return out;
    }

    bool deserializeState(const std::vector<uint8_t>& data) noexcept {
        size_t pos = 0;
        auto rVal = [&](auto& v) -> bool {
            if (pos + sizeof(v) > data.size()) return false;
            std::memcpy(&v, data.data() + pos, sizeof(v));
            pos += sizeof(v);
            return true;
        };
        if (!rVal(a) || !rVal(f) || !rVal(b) || !rVal(c) || !rVal(d) || !rVal(e) || !rVal(h) || !rVal(l)) return false;
        if (!rVal(a2) || !rVal(f2) || !rVal(b2) || !rVal(c2) || !rVal(d2) || !rVal(e2) || !rVal(h2) || !rVal(l2)) return false;
        if (!rVal(ix) || !rVal(iy) || !rVal(sp) || !rVal(pc)) return false;
        if (!rVal(iReg) || !rVal(rReg) || !rVal(im) || !rVal(iff1) || !rVal(iff2) || !rVal(halted)) return false;
        if (!rVal(cycles) || !rVal(frames)) return false;
        if (!rVal(bankSlot) || !rVal(sramControl) || !rVal(vCounter) || !rVal(vdpReadBuffer) || !rVal(portDD)) return false;
        if (!rVal(ram) || !rVal(sram)) return false;
        if (!rVal(vdp.vram) || !rVal(vdp.cram) || !rVal(vdp.regs)) return false;
        if (!rVal(vdp.status) || !rVal(vdp.addrReg) || !rVal(vdp.codeReg) || !rVal(vdp.controlLatch)) return false;
        if (!rVal(vdp.controlLowByte) || !rVal(vdp.frameCount)) return false;
        if (!rVal(audio.psg.toneRegs) || !rVal(audio.psg.attenuation)) return false;
        if (!rVal(audio.psg.latchedChannel) || !rVal(audio.psg.latchedVolume)) return false;
        if (!rVal(audio.ym2413.addressLatch) || !rVal(audio.ym2413.regs)) return false;
        preScaledMesetasThisFrame = false;
        xpRewardScaled_ = false;
        xpRewardScaledValue_ = 0;
        lastScaledXpBase = 0;
        lastScaledXpValue = 0;
        return pos == data.size();
    }
};

} // namespace algol::runtime
