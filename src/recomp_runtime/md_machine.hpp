#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>
#include "audio/audio_hle.hpp"
#include "graphics/md_vdp_renderer.hpp"
#include "graphics/vdp_layers.hpp"
#include "input/input_manager.hpp"

namespace algol::runtime {

// Complete Motorola 68000 + Sega Mega Drive / Genesis Machine for Phantasy Star II & IV
// Features: Full M68K ISA, 64 KiB WRAM, 64 KiB SRAM, YM7101 VDP (4:3 + 16:9), 3-button Joypad, YM2612 + PSG Audio, Save States
class MdMachine {
public:
    static constexpr uint16_t kFlagC = 0x0001u;
    static constexpr uint16_t kFlagV = 0x0002u;
    static constexpr uint16_t kFlagZ = 0x0004u;
    static constexpr uint16_t kFlagN = 0x0008u;
    static constexpr uint16_t kFlagX = 0x0010u;
    static constexpr uint16_t kFlagS = 0x2000u;

    std::vector<uint8_t> rom{};
    std::array<uint8_t, 65536> ram{};
    std::array<uint8_t, 65536> sram{};
    std::array<uint8_t, 8192> z80Ram{};
    algol::graphics::MdVdp vdp{};
    algol::audio::AudioEngine audio{};
    algol::input::InputState input{};

    // Motorola 68000 registers
    std::array<uint32_t, 8> d{};
    std::array<uint32_t, 8> a{};
    uint32_t usp = 0;
    uint32_t ssp = 0;
    uint32_t pc = 0;
    uint16_t sr = 0x2700u;
    bool stopped = false;
    uint64_t cycles = 0;
    uint64_t frames = 0;
    double xpMultiplier = 1.0;
    bool preScaledXpThisFrame = false;
    uint32_t lastScaledXpBase = 0;
    uint32_t lastScaledXpValue = 0;

    // Mega Drive I/O & Bus state
    uint8_t ioData1 = 0x40u;
    uint8_t ioCtrl1 = 0x40u;
    uint8_t ioData2 = 0x40u;
    uint8_t ioCtrl2 = 0x40u;
    bool z80BusReq = false;
    bool z80Reset = false;
    uint8_t sramReg = 0x00u;
    bool widescreen16x9 = false;
    uint8_t regionVersion = 0xA0u; // Overseas NTSC

    void loadRom(std::vector<uint8_t> romBytes) {
        rom = std::move(romBytes);
        reset();
    }

    void reset() {
        d.fill(0);
        a.fill(0);
        ram.fill(0);
        z80Ram.fill(0);
        vdp.reset();
        sr = 0x2700u;
        stopped = false;
        cycles = 0;
        frames = 0;
        ioData1 = 0x40u;
        ioCtrl1 = 0x40u;
        ioData2 = 0x40u;
        ioCtrl2 = 0x40u;
        z80BusReq = false;
        z80Reset = false;
        sramReg = 0x00u;
        ssp = read32(0x000000u);
        pc = read32(0x000004u);
        a[7] = ssp;
        usp = 0;
        audio.ym2612.enabled = true;
        preScaledXpThisFrame = false;
        lastScaledXpBase = 0;
        lastScaledXpValue = 0;
    }

    void applySoundMode(algol::core::SoundMode mode) noexcept {
        audio.soundMode = mode;
    }

    bool ps2XpHookAvailable() const noexcept {
        return rom.size() > 0x0F2EBu &&
               rom[0x00F2BE] == 0x20u && rom[0x00F2BF] == 0x38u &&
               rom[0x00F2C0] == 0xCBu && rom[0x00F2C1] == 0x30u &&
               rom[0x00F2CC] == 0x21u && rom[0x00F2CD] == 0xC0u &&
               rom[0x00F2CE] == 0xDEu && rom[0x00F2CF] == 0x6Au &&
               rom[0x00F2E8] == 0xD1u && rom[0x00F2E9] == 0xAAu &&
               rom[0x00F2EA] == 0x00u && rom[0x00F2EB] == 0x0Cu;
    }

    bool ps4XpHookAvailable() const noexcept {
        return rom.size() > 0x003067u &&
               rom[0x00303C] == 0x02u && rom[0x00303D] == 0x81u &&
               rom[0x003042] == 0x43u && rom[0x003043] == 0xF8u &&
               rom[0x003044] == 0xF4u && rom[0x003045] == 0x0Au &&
               rom[0x003062] == 0xD3u && rom[0x003063] == 0xA8u;
    }

    bool xpHookAvailable() const noexcept {
        return ps2XpHookAvailable() || ps4XpHookAvailable();
    }

    void scaleBattleXpBeforeInstruction() noexcept {
        if (xpMultiplier == 1.0) return;
        if (pc == 0x0000F2CCu && ps2XpHookAvailable()) {
            const uint32_t base = d[0];
            if (base > 0u) {
                d[0] = algol::core::applyRewardMultiplier(base, xpMultiplier, 9999999u);
                lastScaledXpBase = base;
                lastScaledXpValue = d[0];
                preScaledXpThisFrame = true;
            }
        } else if (pc == 0x00003042u && ps4XpHookAvailable()) {
            const uint32_t base = d[1];
            if (base > 0u) {
                d[1] = algol::core::applyRewardMultiplier(base, xpMultiplier, 9999999u);
                lastScaledXpBase = base;
                lastScaledXpValue = d[1];
                preScaledXpThisFrame = true;
            }
        }
    }

    // ---- Big-Endian 24-bit Mega Drive Memory Bus ----
    bool isSramMapped() const noexcept {
        return (rom.size() <= 0x200000u) || ((sramReg & 0x01u) != 0u);
    }

    uint8_t read8(uint32_t addr) noexcept {
        addr &= 0x00FFFFFFu;
        if (addr < 0x400000u) {
            if (isSramMapped() && addr >= 0x200000u && addr < 0x220000u) {
                return sram[(addr >> 1) & 0xFFFFu];
            }
            return (addr < rom.size()) ? rom[addr] : 0xFFu;
        }
        if (addr >= 0xE00000u) {
            return ram[addr & 0xFFFFu];
        }
        if (addr >= 0xA00000u && addr < 0xA10000u) {
            const uint32_t za = addr & 0xFFFFu;
            if (za < 0x4000u) return z80Ram[za & 0x1FFFu];
            if (za >= 0x4000u && za <= 0x4003u) return 0x00u; // YM2612 status: not busy
            return 0xFFu;
        }
        if (addr >= 0xA10000u && addr < 0xA10020u) {
            const uint32_t reg = addr & 0x1Fu;
            if (reg == 0x00u || reg == 0x01u) return regionVersion;
            if (reg == 0x02u || reg == 0x03u) {
                const bool thHigh = (ioData1 & 0x40u) != 0u;
                return static_cast<uint8_t>((ioData1 & 0x80u) | input.toMegaDriveData(thHigh));
            }
            if (reg == 0x04u || reg == 0x05u) return 0x7Fu;
            if (reg == 0x08u || reg == 0x09u) return ioCtrl1;
            if (reg == 0x0Au || reg == 0x0Bu) return ioCtrl2;
            return 0x00u;
        }
        if (addr == 0xA11100u) return (z80BusReq && z80Reset) ? 0x00u : 0x01u;
        if (addr == 0xA11101u) return 0x00u;
        if (addr >= 0xC00000u && addr < 0xC00020u) {
            const uint32_t r = addr & 0x1Eu;
            uint16_t w = 0;
            if (r == 0x00u || r == 0x02u) w = vdp.readData16();
            else if (r == 0x04u || r == 0x06u) w = vdp.readStatus();
            else if (r >= 0x08u && r <= 0x0Eu) w = vdp.readHvCounter();
            return (addr & 1u) ? static_cast<uint8_t>(w & 0xFFu) : static_cast<uint8_t>(w >> 8);
        }
        return 0xFFu;
    }

    uint16_t read16(uint32_t addr) noexcept {
        addr &= 0x00FFFFFEu;
        if (addr < 0x400000u) {
            if (isSramMapped() && addr >= 0x200000u && addr < 0x220000u) {
                const uint8_t lo = sram[(addr >> 1) & 0xFFFFu];
                return static_cast<uint16_t>(0xFF00u | lo);
            }
            if (addr + 1u < rom.size()) {
                return static_cast<uint16_t>((static_cast<uint16_t>(rom[addr]) << 8) | rom[addr + 1u]);
            }
            return 0xFFFFu;
        }
        if (addr >= 0xE00000u) {
            const uint32_t a0 = addr & 0xFFFFu;
            return static_cast<uint16_t>((static_cast<uint16_t>(ram[a0]) << 8) | ram[(a0 + 1u) & 0xFFFFu]);
        }
        if (addr >= 0xC00000u && addr < 0xC00020u) {
            const uint32_t r = addr & 0x1Eu;
            if (r == 0x00u || r == 0x02u) return vdp.readData16();
            if (r == 0x04u || r == 0x06u) return vdp.readStatus();
            if (r >= 0x08u && r <= 0x0Eu) return vdp.readHvCounter();
            return 0x0000u;
        }
        if (addr == 0xA11100u) return (z80BusReq && z80Reset) ? 0x0000u : 0x0100u;
        return static_cast<uint16_t>((static_cast<uint16_t>(read8(addr)) << 8) | read8(addr + 1u));
    }

    uint32_t read32(uint32_t addr) noexcept {
        return (static_cast<uint32_t>(read16(addr)) << 16) | read16(addr + 2u);
    }

    void write8(uint32_t addr, uint8_t val) noexcept {
        addr &= 0x00FFFFFFu;
        if (addr >= 0xE00000u) {
            ram[addr & 0xFFFFu] = val;
            return;
        }
        if (isSramMapped() && addr >= 0x200000u && addr < 0x220000u) {
            sram[(addr >> 1) & 0xFFFFu] = val;
            return;
        }
        if (addr >= 0xA00000u && addr < 0xA10000u) {
            const uint32_t za = addr & 0xFFFFu;
            if (za < 0x4000u) z80Ram[za & 0x1FFFu] = val;
            else if (za >= 0x4000u && za <= 0x4003u) audio.ym2612.writePort(static_cast<uint8_t>(za & 3u), val);
            else if (za == 0x7F11u) audio.psg.write(val);
            return;
        }
        if (addr >= 0xA10000u && addr < 0xA10020u) {
            const uint32_t reg = addr & 0x1Fu;
            if (reg == 0x02u || reg == 0x03u) ioData1 = val;
            else if (reg == 0x04u || reg == 0x05u) ioData2 = val;
            else if (reg == 0x08u || reg == 0x09u) ioCtrl1 = val;
            else if (reg == 0x0Au || reg == 0x0Bu) ioCtrl2 = val;
            return;
        }
        if (addr == 0xA11100u) { z80BusReq = (val & 0x01u) != 0u; return; }
        if (addr == 0xA11200u) { z80Reset = (val & 0x01u) != 0u; return; }
        if (addr == 0xA130F1u) { sramReg = val; return; }
        if (addr >= 0xC00000u && addr < 0xC00020u) {
            const uint32_t r = addr & 0x1Fu;
            if (r == 0x11u || r == 0x13u || r == 0x15u || r == 0x17u) {
                audio.psg.write(val);
            } else {
                const uint16_t dup = static_cast<uint16_t>((static_cast<uint16_t>(val) << 8) | val);
                if (r < 4u) vdp.writeData16(dup);
                else if (r < 8u) vdp.writeControl16(dup, [&](uint32_t a16) { return read16(a16); });
            }
        }
    }

    void write16(uint32_t addr, uint16_t val) noexcept {
        addr &= 0x00FFFFFEu;
        if (addr >= 0xE00000u) {
            const uint32_t a0 = addr & 0xFFFFu;
            ram[a0] = static_cast<uint8_t>(val >> 8);
            ram[(a0 + 1u) & 0xFFFFu] = static_cast<uint8_t>(val & 0xFFu);
            return;
        }
        if (isSramMapped() && addr >= 0x200000u && addr < 0x220000u) {
            sram[(addr >> 1) & 0xFFFFu] = static_cast<uint8_t>(val & 0xFFu);
            return;
        }
        if (addr >= 0xC00000u && addr < 0xC00020u) {
            const uint32_t r = addr & 0x1Eu;
            if (r == 0x00u || r == 0x02u) vdp.writeData16(val);
            else if (r == 0x04u || r == 0x06u) vdp.writeControl16(val, [&](uint32_t a16) { return read16(a16); });
            else if (r >= 0x10u && r <= 0x16u) audio.psg.write(static_cast<uint8_t>(val & 0xFFu));
            return;
        }
        if (addr == 0xA11100u) { z80BusReq = (val & 0x0100u) != 0u; return; }
        if (addr == 0xA11200u) { z80Reset = (val & 0x0100u) != 0u; return; }
        if (addr == 0xA130F0u) { sramReg = static_cast<uint8_t>(val & 0xFFu); return; }
        if (addr >= 0xA14000u && addr < 0xA14004u) return; // TMSS
        write8(addr, static_cast<uint8_t>(val >> 8));
        write8(addr + 1u, static_cast<uint8_t>(val & 0xFFu));
    }

    void write32(uint32_t addr, uint32_t val) noexcept {
        write16(addr, static_cast<uint16_t>(val >> 16));
        write16(addr + 2u, static_cast<uint16_t>(val & 0xFFFFu));
    }

    // ---- Run 1 NTSC Frame (262 scanlines @ 7.67 MHz) ----
    void runFrame(algol::graphics::VdpFrameLayers& outFrame) {
        if (rom.empty()) return;
        preScaledXpThisFrame = false;
        constexpr int kCyclesPerLine = 488;
        int hIntCounter = static_cast<int>(vdp.regs[10]);

        for (uint16_t line = 0; line < 262u; ++line) {
            vdp.scanline = line;
            vdp.vblankFlag = (line >= 224u);
            vdp.hblankFlag = false;

            if (line == 224u) {
                vdp.vintPending = true;
                if (vdp.isVIntEnabled()) {
                    tryTakeInterrupt(6u);
                }
            }

            runCycles(kCyclesPerLine - 100);
            vdp.hblankFlag = true;

            if (line < 224u) {
                if (--hIntCounter < 0) {
                    hIntCounter = static_cast<int>(vdp.regs[10]);
                    vdp.hintPending = true;
                    if (vdp.isHIntEnabled()) {
                        tryTakeInterrupt(4u);
                    }
                }
            } else {
                hIntCounter = static_cast<int>(vdp.regs[10]);
            }

            runCycles(100);
        }

        algol::graphics::MdVdpRenderer::render(vdp, outFrame, widescreen16x9);
        frames++;
    }

    // ---- Save State Serialization ----
    std::vector<uint8_t> saveState() const {
        std::vector<uint8_t> buf;
        auto push = [&](const void* p, size_t n) {
            const auto* b = static_cast<const uint8_t*>(p);
            buf.insert(buf.end(), b, b + n);
        };
        const uint32_t magic = 0x4D445331u; // "MDS1"
        push(&magic, sizeof(magic));
        push(d.data(), sizeof(d));
        push(a.data(), sizeof(a));
        push(&usp, sizeof(usp));
        push(&ssp, sizeof(ssp));
        push(&pc, sizeof(pc));
        push(&sr, sizeof(sr));
        push(&stopped, sizeof(stopped));
        push(&cycles, sizeof(cycles));
        push(&frames, sizeof(frames));
        push(&ioData1, sizeof(ioData1));
        push(&ioCtrl1, sizeof(ioCtrl1));
        push(&ioData2, sizeof(ioData2));
        push(&ioCtrl2, sizeof(ioCtrl2));
        push(&z80BusReq, sizeof(z80BusReq));
        push(&z80Reset, sizeof(z80Reset));
        push(&sramReg, sizeof(sramReg));
        push(ram.data(), ram.size());
        push(sram.data(), sram.size());
        push(z80Ram.data(), z80Ram.size());
        push(vdp.vram.data(), vdp.vram.size());
        push(vdp.cram.data(), sizeof(vdp.cram));
        push(vdp.vsram.data(), sizeof(vdp.vsram));
        push(vdp.regs.data(), vdp.regs.size());
        push(&vdp.codeReg, sizeof(vdp.codeReg));
        push(&vdp.addrReg, sizeof(vdp.addrReg));
        push(&vdp.pendingControl, sizeof(vdp.pendingControl));
        return buf;
    }

    bool loadState(const std::vector<uint8_t>& buf) {
        size_t pos = 0;
        auto pop = [&](void* p, size_t n) -> bool {
            if (pos + n > buf.size()) return false;
            std::memcpy(p, buf.data() + pos, n);
            pos += n;
            return true;
        };
        uint32_t magic = 0;
        if (!pop(&magic, sizeof(magic)) || magic != 0x4D445331u) return false;
        if (!pop(d.data(), sizeof(d))) return false;
        if (!pop(a.data(), sizeof(a))) return false;
        if (!pop(&usp, sizeof(usp))) return false;
        if (!pop(&ssp, sizeof(ssp))) return false;
        if (!pop(&pc, sizeof(pc))) return false;
        if (!pop(&sr, sizeof(sr))) return false;
        if (!pop(&stopped, sizeof(stopped))) return false;
        if (!pop(&cycles, sizeof(cycles))) return false;
        if (!pop(&frames, sizeof(frames))) return false;
        if (!pop(&ioData1, sizeof(ioData1))) return false;
        if (!pop(&ioCtrl1, sizeof(ioCtrl1))) return false;
        if (!pop(&ioData2, sizeof(ioData2))) return false;
        if (!pop(&ioCtrl2, sizeof(ioCtrl2))) return false;
        if (!pop(&z80BusReq, sizeof(z80BusReq))) return false;
        if (!pop(&z80Reset, sizeof(z80Reset))) return false;
        if (!pop(&sramReg, sizeof(sramReg))) return false;
        if (!pop(ram.data(), ram.size())) return false;
        if (!pop(sram.data(), sram.size())) return false;
        if (!pop(z80Ram.data(), z80Ram.size())) return false;
        if (!pop(vdp.vram.data(), vdp.vram.size())) return false;
        if (!pop(vdp.cram.data(), sizeof(vdp.cram))) return false;
        if (!pop(vdp.vsram.data(), sizeof(vdp.vsram))) return false;
        if (!pop(vdp.regs.data(), vdp.regs.size())) return false;
        if (!pop(&vdp.codeReg, sizeof(vdp.codeReg))) return false;
        if (!pop(&vdp.addrReg, sizeof(vdp.addrReg))) return false;
        if (!pop(&vdp.pendingControl, sizeof(vdp.pendingControl))) return false;
        preScaledXpThisFrame = false;
        lastScaledXpBase = 0;
        lastScaledXpValue = 0;
        return true;
    }

private:
    uint16_t fetch16() noexcept {
        const uint16_t w = read16(pc);
        pc = (pc + 2u) & 0x00FFFFFFu;
        return w;
    }

    uint32_t fetch32() noexcept {
        const uint32_t hi = fetch16();
        const uint32_t lo = fetch16();
        return (hi << 16) | lo;
    }

    void setSr(uint16_t newSr) noexcept {
        const bool oldS = (sr & kFlagS) != 0u;
        const bool newS = (newSr & kFlagS) != 0u;
        if (oldS != newS) {
            if (oldS) { ssp = a[7]; a[7] = usp; }
            else      { usp = a[7]; a[7] = ssp; }
        }
        sr = newSr & 0xA71Fu;
    }

    void push16(uint16_t v) noexcept { a[7] -= 2u; write16(a[7], v); }
    void push32(uint32_t v) noexcept { a[7] -= 4u; write32(a[7], v); }
    uint16_t pop16() noexcept { const uint16_t v = read16(a[7]); a[7] += 2u; return v; }
    uint32_t pop32() noexcept { const uint32_t v = read32(a[7]); a[7] += 4u; return v; }

    void takeException(uint8_t vector, int newIpl = -1) noexcept {
        stopped = false;
        const uint16_t oldSr = sr;
        setSr(static_cast<uint16_t>((sr | kFlagS) & ~0x8000u));
        if (newIpl >= 0) sr = static_cast<uint16_t>((sr & ~0x0700u) | ((newIpl & 7) << 8));
        push32(pc);
        push16(oldSr);
        pc = read32(static_cast<uint32_t>(vector) * 4u) & 0x00FFFFFFu;
        cycles += 44u;
    }

    void tryTakeInterrupt(uint8_t level) noexcept {
        const uint8_t mask = static_cast<uint8_t>((sr >> 8) & 0x07u);
        if (level > mask || level == 7u) {
            if (level == 6u) vdp.vintPending = false;
            if (level == 4u) vdp.hintPending = false;
            takeException(static_cast<uint8_t>(24u + level), level);
        }
    }

    bool evalCond(uint8_t cc) const noexcept {
        const bool C = (sr & kFlagC) != 0u;
        const bool V = (sr & kFlagV) != 0u;
        const bool Z = (sr & kFlagZ) != 0u;
        const bool N = (sr & kFlagN) != 0u;
        switch (cc & 0x0Fu) {
            case 0x0: return true;
            case 0x1: return false;
            case 0x2: return !C && !Z;
            case 0x3: return C || Z;
            case 0x4: return !C;
            case 0x5: return C;
            case 0x6: return !Z;
            case 0x7: return Z;
            case 0x8: return !V;
            case 0x9: return V;
            case 0xA: return !N;
            case 0xB: return N;
            case 0xC: return N == V;
            case 0xD: return N != V;
            case 0xE: return !Z && (N == V);
            case 0xF: return Z || (N != V);
            default:  return false;
        }
    }

    static uint32_t maskSz(int sz) noexcept { return (sz == 1) ? 0xFFu : ((sz == 2) ? 0xFFFFu : 0xFFFFFFFFu); }
    static uint32_t msbSz(int sz) noexcept  { return (sz == 1) ? 0x80u : ((sz == 2) ? 0x8000u : 0x80000000u); }
    static int32_t sext(uint32_t v, int sz) noexcept {
        if (sz == 1) return static_cast<int8_t>(v & 0xFFu);
        if (sz == 2) return static_cast<int16_t>(v & 0xFFFFu);
        return static_cast<int32_t>(v);
    }

    void setNZ(uint32_t res, int sz) noexcept {
        const uint32_t m = maskSz(sz);
        const uint32_t r = res & m;
        sr &= static_cast<uint16_t>(~(kFlagN | kFlagZ | kFlagV | kFlagC));
        if (r == 0u) sr |= kFlagZ;
        if (r & msbSz(sz)) sr |= kFlagN;
    }

    struct EaLoc {
        uint8_t mode = 0; // 0=Dn, 1=An, 2=Mem, 3=Imm
        uint8_t reg = 0;
        uint32_t addr = 0;
        uint32_t imm = 0;
    };

    uint32_t readIndexExt(uint32_t baseAddr) noexcept {
        const uint16_t ext = fetch16();
        const int reg = (ext >> 12) & 7;
        const bool isA = (ext & 0x8000u) != 0u;
        const bool isL = (ext & 0x0800u) != 0u;
        const int32_t disp = static_cast<int8_t>(ext & 0xFFu);
        const uint32_t rawIdx = isA ? a[reg] : d[reg];
        const int32_t idx = isL ? static_cast<int32_t>(rawIdx) : static_cast<int16_t>(rawIdx & 0xFFFFu);
        return static_cast<uint32_t>(static_cast<int32_t>(baseAddr) + disp + idx);
    }

    EaLoc resolveEa(uint8_t mode, uint8_t reg, int sz) noexcept {
        EaLoc e{};
        const uint32_t step = (sz == 1 && reg == 7u) ? 2u : static_cast<uint32_t>(sz);
        switch (mode & 7u) {
            case 0: e.mode = 0; e.reg = reg; break;
            case 1: e.mode = 1; e.reg = reg; break;
            case 2: e.mode = 2; e.addr = a[reg]; break;
            case 3: e.mode = 2; e.addr = a[reg]; a[reg] += step; break;
            case 4: a[reg] -= step; e.mode = 2; e.addr = a[reg]; break;
            case 5: {
                const int16_t disp = static_cast<int16_t>(fetch16());
                e.mode = 2;
                e.addr = static_cast<uint32_t>(static_cast<int32_t>(a[reg]) + disp);
                break;
            }
            case 6: e.mode = 2; e.addr = readIndexExt(a[reg]); break;
            case 7:
                switch (reg & 7u) {
                    case 0: e.mode = 2; e.addr = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(fetch16()))); break;
                    case 1: e.mode = 2; e.addr = fetch32(); break;
                    case 2: {
                        const uint32_t basePc = pc;
                        const int16_t disp = static_cast<int16_t>(fetch16());
                        e.mode = 2;
                        e.addr = static_cast<uint32_t>(static_cast<int32_t>(basePc) + disp);
                        break;
                    }
                    case 3: {
                        const uint32_t basePc = pc;
                        e.mode = 2;
                        e.addr = readIndexExt(basePc);
                        break;
                    }
                    case 4:
                        e.mode = 3;
                        if (sz == 1) e.imm = fetch16() & 0xFFu;
                        else if (sz == 2) e.imm = fetch16();
                        else e.imm = fetch32();
                        break;
                    default: break;
                }
                break;
        }
        return e;
    }

    uint32_t readEa(const EaLoc& e, int sz) noexcept {
        if (e.mode == 0) return d[e.reg] & maskSz(sz);
        if (e.mode == 1) return a[e.reg] & maskSz(sz);
        if (e.mode == 3) return e.imm & maskSz(sz);
        if (sz == 1) return read8(e.addr);
        if (sz == 2) return read16(e.addr);
        return read32(e.addr);
    }

    void writeEa(const EaLoc& e, uint32_t val, int sz) noexcept {
        if (e.mode == 0) {
            if (sz == 1) d[e.reg] = (d[e.reg] & 0xFFFFFF00u) | (val & 0xFFu);
            else if (sz == 2) d[e.reg] = (d[e.reg] & 0xFFFF0000u) | (val & 0xFFFFu);
            else d[e.reg] = val;
        } else if (e.mode == 1) {
            a[e.reg] = (sz == 2) ? static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(val & 0xFFFFu))) : val;
        } else if (e.mode == 2) {
            if (sz == 1) write8(e.addr, static_cast<uint8_t>(val & 0xFFu));
            else if (sz == 2) write16(e.addr, static_cast<uint16_t>(val & 0xFFFFu));
            else write32(e.addr, val);
        }
    }

    uint32_t addWithFlags(uint32_t dst, uint32_t src, int sz, bool withX, bool setX) noexcept {
        const uint32_t m = maskSz(sz);
        const uint32_t msb = msbSz(sz);
        const uint64_t x = withX ? ((sr & kFlagX) ? 1u : 0u) : 0u;
        const uint64_t a0 = dst & m;
        const uint64_t b0 = src & m;
        const uint64_t r = a0 + b0 + x;
        const uint32_t res = static_cast<uint32_t>(r & m);
        const bool carry = (r > m);
        const bool ovf = (((a0 ^ res) & (b0 ^ res) & msb) != 0u);
        sr &= static_cast<uint16_t>(~(kFlagN | kFlagV | kFlagC | (setX ? kFlagX : 0u) | (withX ? 0u : kFlagZ)));
        if (res & msb) sr |= kFlagN;
        if (withX) { if (res != 0u) sr &= static_cast<uint16_t>(~kFlagZ); }
        else       { if (res == 0u) sr |= kFlagZ; }
        if (ovf) sr |= kFlagV;
        if (carry) { sr |= kFlagC; if (setX) sr |= kFlagX; }
        return res;
    }

    uint32_t subWithFlags(uint32_t dst, uint32_t src, int sz, bool withX, bool setX) noexcept {
        const uint32_t m = maskSz(sz);
        const uint32_t msb = msbSz(sz);
        const uint64_t x = withX ? ((sr & kFlagX) ? 1u : 0u) : 0u;
        const uint64_t a0 = dst & m;
        const uint64_t b0 = src & m;
        const uint64_t r = a0 - b0 - x;
        const uint32_t res = static_cast<uint32_t>(r & m);
        const bool borrow = (b0 + x > a0);
        const bool ovf = (((a0 ^ b0) & (a0 ^ res) & msb) != 0u);
        sr &= static_cast<uint16_t>(~(kFlagN | kFlagV | kFlagC | (setX ? kFlagX : 0u) | (withX ? 0u : kFlagZ)));
        if (res & msb) sr |= kFlagN;
        if (withX) { if (res != 0u) sr &= static_cast<uint16_t>(~kFlagZ); }
        else       { if (res == 0u) sr |= kFlagZ; }
        if (ovf) sr |= kFlagV;
        if (borrow) { sr |= kFlagC; if (setX) sr |= kFlagX; }
        return res;
    }

    void runCycles(int budget) noexcept {
        const uint64_t target = cycles + static_cast<uint64_t>(budget);
        while (cycles < target) {
            if (stopped) {
                cycles = target;
                break;
            }
            stepInstruction();
        }
    }

    void stepInstruction() noexcept {
        scaleBattleXpBeforeInstruction();
        const uint16_t op = fetch16();
        const uint8_t grp = static_cast<uint8_t>(op >> 12);
        cycles += 8u;

        switch (grp) {
            case 0x0: execGroup0(op); break;
            case 0x1: execMove(op, 1); break;
            case 0x2: execMove(op, 4); break;
            case 0x3: execMove(op, 2); break;
            case 0x4: execGroup4(op); break;
            case 0x5: execGroup5(op); break;
            case 0x6: execGroup6(op); break;
            case 0x7: { // MOVEQ
                const int rx = (op >> 9) & 7;
                const uint32_t v = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(op & 0xFFu)));
                d[rx] = v;
                setNZ(v, 4);
                break;
            }
            case 0x8: execGroup8(op); break;
            case 0x9: execAddSub(op, true); break;
            case 0xB: execGroupB(op); break;
            case 0xC: execGroupC(op); break;
            case 0xD: execAddSub(op, false); break;
            case 0xE: execShift(op); break;
            default: break; // A-line / F-line ignored
        }
    }

    void execMove(uint16_t op, int sz) noexcept {
        const uint8_t srcMode = (op >> 3) & 7u;
        const uint8_t srcReg  = op & 7u;
        const uint8_t dstMode = (op >> 6) & 7u;
        const uint8_t dstReg  = (op >> 9) & 7u;
        const EaLoc src = resolveEa(srcMode, srcReg, sz);
        const uint32_t val = readEa(src, sz);
        if (dstMode == 1u) {
            // MOVEA: no flags affected, sign-extended if word
            a[dstReg] = (sz == 2) ? static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(val & 0xFFFFu))) : val;
        } else {
            const EaLoc dst = resolveEa(dstMode, dstReg, sz);
            writeEa(dst, val, sz);
            setNZ(val, sz);
        }
    }

    void execBitOp(uint8_t btype, uint32_t bitNum, uint8_t mode, uint8_t reg) noexcept {
        const int sz = (mode == 0u) ? 4 : 1;
        const uint32_t b = bitNum & ((sz == 4) ? 31u : 7u);
        const EaLoc ea = resolveEa(mode, reg, sz);
        uint32_t v = readEa(ea, sz);
        const uint32_t mask = 1u << b;
        if ((v & mask) == 0u) sr |= kFlagZ; else sr &= static_cast<uint16_t>(~kFlagZ);
        if (btype == 1u) { v ^= mask; writeEa(ea, v, sz); }
        else if (btype == 2u) { v &= ~mask; writeEa(ea, v, sz); }
        else if (btype == 3u) { v |= mask; writeEa(ea, v, sz); }
    }

    void execGroup0(uint16_t op) noexcept {
        const uint8_t mode = (op >> 3) & 7u;
        const uint8_t reg  = op & 7u;
        if ((op & 0x0100u) != 0u) {
            if (mode == 1u) {
                // MOVEP
                const int dn = (op >> 9) & 7;
                const uint8_t om = (op >> 6) & 7u;
                const int16_t disp = static_cast<int16_t>(fetch16());
                uint32_t addr = static_cast<uint32_t>(static_cast<int32_t>(a[reg]) + disp);
                if (om == 4u) {
                    const uint16_t v = static_cast<uint16_t>((static_cast<uint16_t>(read8(addr)) << 8) | read8(addr + 2u));
                    d[dn] = (d[dn] & 0xFFFF0000u) | v;
                } else if (om == 5u) {
                    d[dn] = (static_cast<uint32_t>(read8(addr)) << 24) | (static_cast<uint32_t>(read8(addr + 2u)) << 16)
                          | (static_cast<uint32_t>(read8(addr + 4u)) << 8) | read8(addr + 6u);
                } else if (om == 6u) {
                    write8(addr, static_cast<uint8_t>((d[dn] >> 8) & 0xFFu));
                    write8(addr + 2u, static_cast<uint8_t>(d[dn] & 0xFFu));
                } else if (om == 7u) {
                    write8(addr, static_cast<uint8_t>((d[dn] >> 24) & 0xFFu));
                    write8(addr + 2u, static_cast<uint8_t>((d[dn] >> 16) & 0xFFu));
                    write8(addr + 4u, static_cast<uint8_t>((d[dn] >> 8) & 0xFFu));
                    write8(addr + 6u, static_cast<uint8_t>(d[dn] & 0xFFu));
                }
                return;
            }
            // Dynamic bit op: BTST/BCHG/BCLR/BSET Dn, <ea>
            execBitOp((op >> 6) & 3u, d[(op >> 9) & 7], mode, reg);
            return;
        }
        const uint8_t sub = (op >> 9) & 7u;
        if (sub == 4u) {
            // Static bit op: BTST/BCHG/BCLR/BSET #imm, <ea>
            const uint32_t bitNum = fetch16() & 0xFFu;
            execBitOp((op >> 6) & 3u, bitNum, mode, reg);
            return;
        }
        const uint8_t szCode = (op >> 6) & 3u;
        const int sz = (szCode == 0u) ? 1 : ((szCode == 1u) ? 2 : 4);
        const uint32_t imm = (sz == 1) ? (fetch16() & 0xFFu) : ((sz == 2) ? fetch16() : fetch32());
        // ORI/ANDI/EORI to CCR / SR
        if (mode == 7u && reg == 4u) {
            uint16_t cur = (sz == 1) ? (sr & 0x1Fu) : sr;
            if (sub == 0u) cur |= static_cast<uint16_t>(imm);
            else if (sub == 1u) cur &= static_cast<uint16_t>(imm);
            else if (sub == 5u) cur ^= static_cast<uint16_t>(imm);
            if (sz == 1) sr = static_cast<uint16_t>((sr & 0xFFE0u) | (cur & 0x1Fu));
            else setSr(cur);
            return;
        }
        const EaLoc ea = resolveEa(mode, reg, sz);
        const uint32_t v = readEa(ea, sz);
        if (sub == 0u)      { const uint32_t r = v | imm; writeEa(ea, r, sz); setNZ(r, sz); }
        else if (sub == 1u) { const uint32_t r = v & imm; writeEa(ea, r, sz); setNZ(r, sz); }
        else if (sub == 2u) { const uint32_t r = subWithFlags(v, imm, sz, false, true); writeEa(ea, r, sz); }
        else if (sub == 3u) { const uint32_t r = addWithFlags(v, imm, sz, false, true); writeEa(ea, r, sz); }
        else if (sub == 5u) { const uint32_t r = v ^ imm; writeEa(ea, r, sz); setNZ(r, sz); }
        else if (sub == 6u) { subWithFlags(v, imm, sz, false, false); } // CMPI
    }

    void execGroup4(uint16_t op) noexcept {
        if ((op & 0x01C0u) == 0x01C0u) { // LEA
            const EaLoc ea = resolveEa((op >> 3) & 7u, op & 7u, 4);
            a[(op >> 9) & 7] = ea.addr;
            return;
        }
        if ((op & 0x01C0u) == 0x0180u) { // CHK
            const EaLoc ea = resolveEa((op >> 3) & 7u, op & 7u, 2);
            const int16_t bound = static_cast<int16_t>(readEa(ea, 2));
            const int16_t val = static_cast<int16_t>(d[(op >> 9) & 7] & 0xFFFFu);
            if (val < 0) { sr |= kFlagN; takeException(6u); }
            else if (val > bound) { sr &= static_cast<uint16_t>(~kFlagN); takeException(6u); }
            return;
        }
        if ((op & 0xFF00u) == 0x4000u || (op & 0xFF00u) == 0x4200u || (op & 0xFF00u) == 0x4400u || (op & 0xFF00u) == 0x4600u) {
            const uint8_t szCode = (op >> 6) & 3u;
            const uint8_t hi = static_cast<uint8_t>((op >> 8) & 0x0Fu);
            if (szCode == 3u) {
                const EaLoc ea = resolveEa((op >> 3) & 7u, op & 7u, 2);
                if (hi == 0u) writeEa(ea, sr, 2); // MOVE from SR
                else if (hi == 4u) sr = static_cast<uint16_t>((sr & 0xFFE0u) | (readEa(ea, 2) & 0x1Fu)); // MOVE to CCR
                else if (hi == 6u) setSr(static_cast<uint16_t>(readEa(ea, 2))); // MOVE to SR
                return;
            }
            const int sz = (szCode == 0u) ? 1 : ((szCode == 1u) ? 2 : 4);
            const EaLoc ea = resolveEa((op >> 3) & 7u, op & 7u, sz);
            if (hi == 0u) { const uint32_t v = readEa(ea, sz); writeEa(ea, subWithFlags(0u, v, sz, true, true), sz); } // NEGX
            else if (hi == 2u) { writeEa(ea, 0u, sz); setNZ(0u, sz); } // CLR
            else if (hi == 4u) { const uint32_t v = readEa(ea, sz); writeEa(ea, subWithFlags(0u, v, sz, false, true), sz); } // NEG
            else if (hi == 6u) { const uint32_t r = (~readEa(ea, sz)) & maskSz(sz); writeEa(ea, r, sz); setNZ(r, sz); } // NOT
            return;
        }
        if ((op & 0xFFB8u) == 0x4880u || (op & 0xFFB8u) == 0x48C0u) { // EXT.W / EXT.L
            const int reg = op & 7;
            if ((op & 0x0040u) == 0u) {
                const uint16_t v = static_cast<uint16_t>(static_cast<int16_t>(static_cast<int8_t>(d[reg] & 0xFFu)));
                d[reg] = (d[reg] & 0xFFFF0000u) | v;
                setNZ(v, 2);
            } else {
                const uint32_t v = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(d[reg] & 0xFFFFu)));
                d[reg] = v;
                setNZ(v, 4);
            }
            return;
        }
        if ((op & 0xFFF8u) == 0x4840u) { // SWAP
            const int reg = op & 7;
            d[reg] = (d[reg] >> 16) | (d[reg] << 16);
            setNZ(d[reg], 4);
            return;
        }
        if ((op & 0xFFC0u) == 0x4840u) { // PEA
            const EaLoc ea = resolveEa((op >> 3) & 7u, op & 7u, 4);
            push32(ea.addr);
            return;
        }
        if ((op & 0xFB80u) == 0x4880u) { // MOVEM
            const bool memToReg = (op & 0x0400u) != 0u;
            const int sz = (op & 0x0040u) ? 4 : 2;
            const uint8_t mode = (op >> 3) & 7u;
            const uint8_t reg  = op & 7u;
            const uint16_t mask = fetch16();
            if (!memToReg) {
                if (mode == 4u) { // -(An) pre-decrement: bit 0 = A7, bit 15 = D0
                    uint32_t addr = a[reg];
                    for (int i = 0; i < 16; ++i) {
                        if (mask & (1u << i)) {
                            const int r = 15 - i;
                            const uint32_t v = (r >= 8) ? a[r - 8] : d[r];
                            addr -= static_cast<uint32_t>(sz);
                            if (sz == 2) write16(addr, static_cast<uint16_t>(v));
                            else write32(addr, v);
                        }
                    }
                    a[reg] = addr;
                } else {
                    const EaLoc ea = resolveEa(mode, reg, sz);
                    uint32_t addr = ea.addr;
                    for (int i = 0; i < 16; ++i) {
                        if (mask & (1u << i)) {
                            const uint32_t v = (i >= 8) ? a[i - 8] : d[i];
                            if (sz == 2) write16(addr, static_cast<uint16_t>(v));
                            else write32(addr, v);
                            addr += static_cast<uint32_t>(sz);
                        }
                    }
                }
            } else {
                uint32_t addr = (mode == 3u) ? a[reg] : resolveEa(mode, reg, sz).addr;
                for (int i = 0; i < 16; ++i) {
                    if (mask & (1u << i)) {
                        const uint32_t v = (sz == 2) ? static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(read16(addr)))) : read32(addr);
                        if (i >= 8) a[i - 8] = v; else d[i] = v;
                        addr += static_cast<uint32_t>(sz);
                    }
                }
                if (mode == 3u) a[reg] = addr;
            }
            return;
        }
        if ((op & 0xFF00u) == 0x4A00u) {
            const uint8_t szCode = (op >> 6) & 3u;
            if (szCode == 3u) { // TAS
                const EaLoc ea = resolveEa((op >> 3) & 7u, op & 7u, 1);
                const uint8_t v = static_cast<uint8_t>(readEa(ea, 1));
                setNZ(v, 1);
                if (ea.mode == 0u) writeEa(ea, v | 0x80u, 1);
                return;
            }
            const int sz = (szCode == 0u) ? 1 : ((szCode == 1u) ? 2 : 4);
            const EaLoc ea = resolveEa((op >> 3) & 7u, op & 7u, sz);
            setNZ(readEa(ea, sz), sz);
            return;
        }
        if ((op & 0xFFF0u) == 0x4E40u) { takeException(static_cast<uint8_t>(32u + (op & 0x0Fu))); return; } // TRAP
        if ((op & 0xFFF8u) == 0x4E50u) { // LINK
            const int r = op & 7;
            const int16_t disp = static_cast<int16_t>(fetch16());
            push32(a[r]);
            a[r] = a[7];
            a[7] = static_cast<uint32_t>(static_cast<int32_t>(a[7]) + disp);
            return;
        }
        if ((op & 0xFFF8u) == 0x4E58u) { // UNLK
            const int r = op & 7;
            a[7] = a[r];
            a[r] = pop32();
            return;
        }
        if ((op & 0xFFF0u) == 0x4E60u) { // MOVE USP
            const int r = op & 7;
            if (op & 8u) a[r] = usp; else usp = a[r];
            return;
        }
        if (op == 0x4E71u || op == 0x4E70u) return; // NOP / RESET
        if (op == 0x4E72u) { setSr(fetch16()); stopped = true; return; } // STOP
        if (op == 0x4E73u) { const uint16_t nsr = pop16(); pc = pop32() & 0x00FFFFFFu; setSr(nsr); return; } // RTE
        if (op == 0x4E75u) { pc = pop32() & 0x00FFFFFFu; return; } // RTS
        if (op == 0x4E76u) { if (sr & kFlagV) takeException(7u); return; } // TRAPV
        if (op == 0x4E77u) { sr = static_cast<uint16_t>((sr & 0xFFE0u) | (pop16() & 0x1Fu)); pc = pop32() & 0x00FFFFFFu; return; } // RTR
        if ((op & 0xFFC0u) == 0x4E80u) { const EaLoc ea = resolveEa((op >> 3) & 7u, op & 7u, 4); push32(pc); pc = ea.addr & 0x00FFFFFFu; return; } // JSR
        if ((op & 0xFFC0u) == 0x4EC0u) { const EaLoc ea = resolveEa((op >> 3) & 7u, op & 7u, 4); pc = ea.addr & 0x00FFFFFFu; return; } // JMP
    }

    void execGroup5(uint16_t op) noexcept {
        const uint8_t szCode = (op >> 6) & 3u;
        const uint8_t mode = (op >> 3) & 7u;
        const uint8_t reg  = op & 7u;
        if (szCode == 3u) {
            const uint8_t cc = (op >> 8) & 0x0Fu;
            if (mode == 1u) { // DBcc
                const uint32_t basePc = pc;
                const int16_t disp = static_cast<int16_t>(fetch16());
                if (!evalCond(cc)) {
                    const uint16_t next = static_cast<uint16_t>((d[reg] & 0xFFFFu) - 1u);
                    d[reg] = (d[reg] & 0xFFFF0000u) | next;
                    if (next != 0xFFFFu) pc = static_cast<uint32_t>(static_cast<int32_t>(basePc) + disp) & 0x00FFFFFFu;
                }
            } else { // Scc
                const EaLoc ea = resolveEa(mode, reg, 1);
                writeEa(ea, evalCond(cc) ? 0xFFu : 0x00u, 1);
            }
            return;
        }
        // ADDQ / SUBQ
        const int sz = (szCode == 0u) ? 1 : ((szCode == 1u) ? 2 : 4);
        uint32_t imm = (op >> 9) & 7u;
        if (imm == 0u) imm = 8u;
        const bool isSub = (op & 0x0100u) != 0u;
        if (mode == 1u) { // An: always 32-bit, no flags
            a[reg] = isSub ? (a[reg] - imm) : (a[reg] + imm);
        } else {
            const EaLoc ea = resolveEa(mode, reg, sz);
            const uint32_t v = readEa(ea, sz);
            const uint32_t r = isSub ? subWithFlags(v, imm, sz, false, true) : addWithFlags(v, imm, sz, false, true);
            writeEa(ea, r, sz);
        }
    }

    void execGroup6(uint16_t op) noexcept {
        const uint8_t cc = (op >> 8) & 0x0Fu;
        const uint32_t basePc = pc;
        int32_t disp = static_cast<int8_t>(op & 0xFFu);
        if (disp == 0) disp = static_cast<int16_t>(fetch16());
        if (cc == 0x0u) { pc = static_cast<uint32_t>(static_cast<int32_t>(basePc) + disp) & 0x00FFFFFFu; } // BRA
        else if (cc == 0x1u) { push32(pc); pc = static_cast<uint32_t>(static_cast<int32_t>(basePc) + disp) & 0x00FFFFFFu; } // BSR
        else if (evalCond(cc)) { pc = static_cast<uint32_t>(static_cast<int32_t>(basePc) + disp) & 0x00FFFFFFu; }
    }

    void execGroup8(uint16_t op) noexcept {
        const uint8_t om = (op >> 6) & 7u;
        const int rx = (op >> 9) & 7;
        const uint8_t mode = (op >> 3) & 7u;
        const uint8_t reg  = op & 7u;
        if (om == 3u) { // DIVU
            const uint16_t dv = static_cast<uint16_t>(readEa(resolveEa(mode, reg, 2), 2));
            if (dv == 0u) { takeException(5u); return; }
            const uint32_t q = d[rx] / dv;
            const uint32_t r = d[rx] % dv;
            sr &= static_cast<uint16_t>(~(kFlagC | kFlagV));
            if (q > 0xFFFFu) { sr |= kFlagV; return; }
            d[rx] = (r << 16) | (q & 0xFFFFu);
            setNZ(q, 2);
            return;
        }
        if (om == 7u) { // DIVS
            const int16_t dv = static_cast<int16_t>(readEa(resolveEa(mode, reg, 2), 2));
            if (dv == 0) { takeException(5u); return; }
            const int32_t num = static_cast<int32_t>(d[rx]);
            const int32_t q = num / dv;
            const int32_t r = num % dv;
            sr &= static_cast<uint16_t>(~(kFlagC | kFlagV));
            if (q < -32768 || q > 32767) { sr |= kFlagV; return; }
            d[rx] = (static_cast<uint32_t>(static_cast<uint16_t>(r)) << 16) | static_cast<uint16_t>(q);
            setNZ(static_cast<uint32_t>(q), 2);
            return;
        }
        if (om == 4u && (mode == 0u || mode == 1u)) { // SBCD
            const uint8_t s = (mode == 0u) ? static_cast<uint8_t>(d[reg] & 0xFFu) : read8(--a[reg]);
            const uint8_t dst = (mode == 0u) ? static_cast<uint8_t>(d[rx] & 0xFFu) : read8(--a[rx]);
            const int x = (sr & kFlagX) ? 1 : 0;
            int lo = (dst & 0x0F) - (s & 0x0F) - x;
            int borrow = 0;
            if (lo < 0) { lo += 10; borrow = 1; }
            int hi = ((dst >> 4) & 0x0F) - ((s >> 4) & 0x0F) - borrow;
            bool carry = false;
            if (hi < 0) { hi += 10; carry = true; }
            const uint8_t res = static_cast<uint8_t>(((hi & 0x0F) << 4) | (lo & 0x0F));
            if (mode == 0u) d[rx] = (d[rx] & 0xFFFFFF00u) | res; else write8(a[rx], res);
            sr &= static_cast<uint16_t>(~(kFlagC | kFlagX));
            if (carry) sr |= (kFlagC | kFlagX);
            if (res != 0u) sr &= static_cast<uint16_t>(~kFlagZ);
            return;
        }
        // OR
        const int sz = ((om & 3u) == 0u) ? 1 : (((om & 3u) == 1u) ? 2 : 4);
        const EaLoc ea = resolveEa(mode, reg, sz);
        const uint32_t r = (d[rx] | readEa(ea, sz)) & maskSz(sz);
        if (om < 4u) writeEa(EaLoc{0, static_cast<uint8_t>(rx), 0, 0}, r, sz);
        else writeEa(ea, r, sz);
        setNZ(r, sz);
    }

    void execAddSub(uint16_t op, bool isSub) noexcept {
        const uint8_t om = (op >> 6) & 7u;
        const int rx = (op >> 9) & 7;
        const uint8_t mode = (op >> 3) & 7u;
        const uint8_t reg  = op & 7u;
        if (om == 3u || om == 7u) { // ADDA / SUBA
            const int sz = (om == 3u) ? 2 : 4;
            const uint32_t v = readEa(resolveEa(mode, reg, sz), sz);
            const uint32_t s = (sz == 2) ? static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v))) : v;
            a[rx] = isSub ? (a[rx] - s) : (a[rx] + s);
            return;
        }
        const int sz = ((om & 3u) == 0u) ? 1 : (((om & 3u) == 1u) ? 2 : 4);
        if (om >= 4u && (mode == 0u || mode == 1u)) { // ADDX / SUBX
            const EaLoc src = (mode == 0u) ? EaLoc{0, reg, 0, 0} : resolveEa(4u, reg, sz);
            const EaLoc dst = (mode == 0u) ? EaLoc{0, static_cast<uint8_t>(rx), 0, 0} : resolveEa(4u, static_cast<uint8_t>(rx), sz);
            const uint32_t sv = readEa(src, sz);
            const uint32_t dv = readEa(dst, sz);
            const uint32_t r = isSub ? subWithFlags(dv, sv, sz, true, true) : addWithFlags(dv, sv, sz, true, true);
            writeEa(dst, r, sz);
            return;
        }
        const EaLoc ea = resolveEa(mode, reg, sz);
        const uint32_t ev = readEa(ea, sz);
        if (om < 4u) {
            const uint32_t r = isSub ? subWithFlags(d[rx], ev, sz, false, true) : addWithFlags(d[rx], ev, sz, false, true);
            writeEa(EaLoc{0, static_cast<uint8_t>(rx), 0, 0}, r, sz);
        } else {
            const uint32_t r = isSub ? subWithFlags(ev, d[rx], sz, false, true) : addWithFlags(ev, d[rx], sz, false, true);
            writeEa(ea, r, sz);
        }
    }

    void execGroupB(uint16_t op) noexcept {
        const uint8_t om = (op >> 6) & 7u;
        const int rx = (op >> 9) & 7;
        const uint8_t mode = (op >> 3) & 7u;
        const uint8_t reg  = op & 7u;
        if (om == 3u || om == 7u) { // CMPA
            const int sz = (om == 3u) ? 2 : 4;
            const uint32_t v = readEa(resolveEa(mode, reg, sz), sz);
            const uint32_t s = (sz == 2) ? static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v))) : v;
            subWithFlags(a[rx], s, 4, false, false);
            return;
        }
        const int sz = ((om & 3u) == 0u) ? 1 : (((om & 3u) == 1u) ? 2 : 4);
        if (om < 4u) { // CMP
            const uint32_t v = readEa(resolveEa(mode, reg, sz), sz);
            subWithFlags(d[rx], v, sz, false, false);
        } else if (mode == 1u) { // CMPM
            const uint32_t sv = readEa(resolveEa(3u, reg, sz), sz);
            const uint32_t dv = readEa(resolveEa(3u, static_cast<uint8_t>(rx), sz), sz);
            subWithFlags(dv, sv, sz, false, false);
        } else { // EOR
            const EaLoc ea = resolveEa(mode, reg, sz);
            const uint32_t r = (readEa(ea, sz) ^ d[rx]) & maskSz(sz);
            writeEa(ea, r, sz);
            setNZ(r, sz);
        }
    }

    void execGroupC(uint16_t op) noexcept {
        const uint8_t om = (op >> 6) & 7u;
        const int rx = (op >> 9) & 7;
        const uint8_t mode = (op >> 3) & 7u;
        const uint8_t reg  = op & 7u;
        if (om == 3u) { // MULU
            const uint16_t s = static_cast<uint16_t>(readEa(resolveEa(mode, reg, 2), 2));
            d[rx] = static_cast<uint32_t>(d[rx] & 0xFFFFu) * static_cast<uint32_t>(s);
            setNZ(d[rx], 4);
            return;
        }
        if (om == 7u) { // MULS
            const int16_t s = static_cast<int16_t>(readEa(resolveEa(mode, reg, 2), 2));
            d[rx] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(d[rx] & 0xFFFFu)) * static_cast<int32_t>(s));
            setNZ(d[rx], 4);
            return;
        }
        if ((op & 0x01F8u) == 0x0140u) { std::swap(d[rx], d[reg]); return; } // EXG Dx, Dy
        if ((op & 0x01F8u) == 0x0148u) { std::swap(a[rx], a[reg]); return; } // EXG Ax, Ay
        if ((op & 0x01F8u) == 0x0188u) { std::swap(d[rx], a[reg]); return; } // EXG Dx, Ay
        if (om == 4u && (mode == 0u || mode == 1u)) { // ABCD
            const uint8_t s = (mode == 0u) ? static_cast<uint8_t>(d[reg] & 0xFFu) : read8(--a[reg]);
            const uint8_t dst = (mode == 0u) ? static_cast<uint8_t>(d[rx] & 0xFFu) : read8(--a[rx]);
            const int x = (sr & kFlagX) ? 1 : 0;
            int lo = (dst & 0x0F) + (s & 0x0F) + x;
            int carryLo = 0;
            if (lo >= 10) { lo -= 10; carryLo = 1; }
            int hi = ((dst >> 4) & 0x0F) + ((s >> 4) & 0x0F) + carryLo;
            bool carry = false;
            if (hi >= 10) { hi -= 10; carry = true; }
            const uint8_t res = static_cast<uint8_t>(((hi & 0x0F) << 4) | (lo & 0x0F));
            if (mode == 0u) d[rx] = (d[rx] & 0xFFFFFF00u) | res; else write8(a[rx], res);
            sr &= static_cast<uint16_t>(~(kFlagC | kFlagX));
            if (carry) sr |= (kFlagC | kFlagX);
            if (res != 0u) sr &= static_cast<uint16_t>(~kFlagZ);
            return;
        }
        // AND
        const int sz = ((om & 3u) == 0u) ? 1 : (((om & 3u) == 1u) ? 2 : 4);
        const EaLoc ea = resolveEa(mode, reg, sz);
        const uint32_t r = (d[rx] & readEa(ea, sz)) & maskSz(sz);
        if (om < 4u) writeEa(EaLoc{0, static_cast<uint8_t>(rx), 0, 0}, r, sz);
        else writeEa(ea, r, sz);
        setNZ(r, sz);
    }

    void execShift(uint16_t op) noexcept {
        const uint8_t szCode = (op >> 6) & 3u;
        const bool left = (op & 0x0100u) != 0u;
        int sz = 2;
        uint8_t kind = 0;
        uint32_t count = 1u;
        EaLoc ea{};
        if (szCode == 3u) { // Memory shift (1 bit, word)
            kind = (op >> 9) & 3u;
            ea = resolveEa((op >> 3) & 7u, op & 7u, 2);
        } else {
            sz = (szCode == 0u) ? 1 : ((szCode == 1u) ? 2 : 4);
            kind = (op >> 3) & 3u;
            const bool regCount = (op & 0x0020u) != 0u;
            count = regCount ? (d[(op >> 9) & 7] & 63u) : (((op >> 9) & 7u) ? ((op >> 9) & 7u) : 8u);
            ea = EaLoc{0, static_cast<uint8_t>(op & 7u), 0, 0};
        }

        uint32_t v = readEa(ea, sz);
        const uint32_t m = maskSz(sz);
        const uint32_t msb = msbSz(sz);
        bool carry = false;
        bool ovf = false;
        bool xFlag = (sr & kFlagX) != 0u;

        if (count == 0u) {
            setNZ(v, sz);
            if (kind == 2u && xFlag) sr |= kFlagC;
            return;
        }
        for (uint32_t i = 0; i < count; ++i) {
            if (kind == 0u) { // ASL / ASR
                if (left) {
                    const uint32_t oldMsb = v & msb;
                    carry = oldMsb != 0u;
                    v = (v << 1) & m;
                    if ((v & msb) != oldMsb) ovf = true;
                } else {
                    carry = (v & 1u) != 0u;
                    v = (v >> 1) | (v & msb);
                }
                xFlag = carry;
            } else if (kind == 1u) { // LSL / LSR
                if (left) { carry = (v & msb) != 0u; v = (v << 1) & m; }
                else      { carry = (v & 1u) != 0u; v >>= 1; }
                xFlag = carry;
            } else if (kind == 2u) { // ROXL / ROXR
                const bool oldX = xFlag;
                if (left) { carry = (v & msb) != 0u; v = ((v << 1) | (oldX ? 1u : 0u)) & m; }
                else      { carry = (v & 1u) != 0u; v = (v >> 1) | (oldX ? msb : 0u); }
                xFlag = carry;
            } else { // ROL / ROR
                if (left) { carry = (v & msb) != 0u; v = ((v << 1) | (carry ? 1u : 0u)) & m; }
                else      { carry = (v & 1u) != 0u; v = (v >> 1) | (carry ? msb : 0u); }
            }
        }
        writeEa(ea, v, sz);
        setNZ(v, sz);
        if (ovf) sr |= kFlagV;
        if (carry) sr |= kFlagC;
        if (kind != 3u) {
            if (xFlag) sr |= kFlagX; else sr &= static_cast<uint16_t>(~kFlagX);
        }
    }
};

} // namespace algol::runtime
