#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <vector>
#include "graphics/vdp_layers.hpp"

namespace algol::graphics {

// Sega Mega Drive / Genesis YM7101 VDP State (64 KiB VRAM, 64-entry CRAM, 40-entry VSRAM, 24 regs, DMA)
struct MdVdp {
    static constexpr uint32_t kH40Width = 320u;
    static constexpr uint32_t kH32Width = 256u;
    static constexpr uint32_t kHeight   = 224u;
    static constexpr uint32_t kWideH40Width = 398u; // True unstretched 16:9 (224 * 16 / 9 = 398.2)
    static constexpr uint32_t kWideH32Width = 398u;

    std::array<uint8_t, 65536> vram{};
    std::array<uint16_t, 64> cram{};
    std::array<uint16_t, 40> vsram{};
    std::array<uint8_t, 24> regs{};

    uint8_t codeReg = 0;
    uint16_t addrReg = 0;
    bool pendingControl = false;
    uint16_t firstControlWord = 0;
    bool dmaFillPending = false;
    bool vblankFlag = false;
    bool hblankFlag = false;
    bool vintPending = false;
    bool hintPending = false;
    uint16_t scanline = 0;

    void reset() noexcept {
        vram.fill(0);
        cram.fill(0);
        vsram.fill(0);
        regs.fill(0);
        regs[15] = 2; // Typical word auto-increment
        codeReg = 0;
        addrReg = 0;
        pendingControl = false;
        firstControlWord = 0;
        dmaFillPending = false;
        vblankFlag = false;
        hblankFlag = false;
        vintPending = false;
        hintPending = false;
        scanline = 0;
    }

    static Rgba8 decodeMdColor(uint16_t word) noexcept {
        static constexpr uint8_t kLut[8] = { 0, 36, 73, 109, 146, 182, 219, 255 };
        const uint8_t r = kLut[(word >> 1) & 0x07u];
        const uint8_t g = kLut[(word >> 5) & 0x07u];
        const uint8_t b = kLut[(word >> 9) & 0x07u];
        return Rgba8{ r, g, b, 255 };
    }

    uint16_t readStatus() noexcept {
        pendingControl = false;
        uint16_t st = 0x3400u; // FIFO empty (0x0200) + fixed bits
        if (vblankFlag) st |= 0x0008u;
        if (hblankFlag) st |= 0x0004u;
        if (vintPending) st |= 0x0080u;
        return st;
    }

    uint16_t readHvCounter() const noexcept {
        const uint8_t v = static_cast<uint8_t>(scanline <= 0xEAu ? scanline : (scanline - 6u));
        const uint8_t h = hblankFlag ? 0xD0u : 0x40u;
        return static_cast<uint16_t>((static_cast<uint16_t>(v) << 8) | h);
    }

    bool isH40() const noexcept { return (regs[12] & 0x81u) != 0u; }
    bool isDisplayEnabled() const noexcept { return (regs[1] & 0x40u) != 0u; }
    bool isVIntEnabled() const noexcept { return (regs[1] & 0x20u) != 0u; }
    bool isHIntEnabled() const noexcept { return (regs[0] & 0x10u) != 0u; }
    bool isDmaEnabled() const noexcept { return (regs[1] & 0x10u) != 0u; }

    template <typename BusRead16>
    void writeControl16(uint16_t val, BusRead16&& busRead16) noexcept {
        if (!pendingControl) {
            if ((val & 0xC000u) == 0x8000u) {
                const uint8_t reg = static_cast<uint8_t>((val >> 8) & 0x1Fu);
                if (reg < 24u) regs[reg] = static_cast<uint8_t>(val & 0xFFu);
                codeReg = 0;
                addrReg = 0;
                return;
            }
            firstControlWord = val;
            pendingControl = true;
            addrReg = static_cast<uint16_t>((addrReg & 0xC000u) | (val & 0x3FFFu));
            codeReg = static_cast<uint8_t>((codeReg & 0x3Cu) | ((val >> 14) & 0x03u));
        } else {
            pendingControl = false;
            addrReg = static_cast<uint16_t>((addrReg & 0x3FFFu) | ((val & 0x0003u) << 14));
            codeReg = static_cast<uint8_t>((codeReg & 0x03u) | ((val >> 2) & 0x3Cu));
            if ((codeReg & 0x20u) != 0u && isDmaEnabled()) {
                executeDma(std::forward<BusRead16>(busRead16));
            }
        }
    }

    template <typename BusRead16>
    void executeDma(BusRead16&& busRead16) noexcept {
        const uint8_t dmaMode = static_cast<uint8_t>((regs[23] >> 6) & 0x03u);
        uint32_t len = static_cast<uint32_t>(regs[19]) | (static_cast<uint32_t>(regs[20]) << 8);
        if (len == 0u) len = 0x10000u;

        if (dmaMode == 2u) {
            // VRAM Fill: triggered by the next writeData16()
            dmaFillPending = true;
            return;
        }
        if (dmaMode == 3u) {
            // VRAM Copy
            uint16_t src = static_cast<uint16_t>(regs[21] | (regs[22] << 8));
            const uint8_t inc = regs[15];
            for (uint32_t i = 0; i < len; ++i) {
                vram[addrReg & 0xFFFFu] = vram[src & 0xFFFFu];
                src = static_cast<uint16_t>(src + 1u);
                addrReg = static_cast<uint16_t>(addrReg + inc);
            }
            regs[19] = 0;
            regs[20] = 0;
            return;
        }
        // 68k Memory -> VRAM / CRAM / VSRAM DMA
        uint32_t srcAddr = (static_cast<uint32_t>(regs[21]) << 1)
                         | (static_cast<uint32_t>(regs[22]) << 9)
                         | (static_cast<uint32_t>(regs[23] & 0x7Fu) << 17);
        const uint32_t srcHi = srcAddr & 0xFE0000u;
        uint32_t srcLo = srcAddr & 0x01FFFFu;
        const uint8_t inc = regs[15];
        const uint8_t target = codeReg & 0x0Fu;

        for (uint32_t i = 0; i < len; ++i) {
            const uint16_t w = busRead16(srcHi | srcLo);
            srcLo = (srcLo + 2u) & 0x01FFFFu;
            writeTargetWord(target, w);
            addrReg = static_cast<uint16_t>(addrReg + inc);
        }
        regs[19] = 0;
        regs[20] = 0;
        regs[21] = static_cast<uint8_t>((srcLo >> 1) & 0xFFu);
        regs[22] = static_cast<uint8_t>((srcLo >> 9) & 0xFFu);
    }

    void writeTargetWord(uint8_t target, uint16_t val) noexcept {
        if (target == 0x01u) {
            // VRAM write (big-endian word, byte-swapped if addrReg is odd)
            const uint16_t a = addrReg & 0xFFFEu;
            if (addrReg & 1u) {
                vram[a] = static_cast<uint8_t>(val & 0xFFu);
                vram[(a + 1u) & 0xFFFFu] = static_cast<uint8_t>(val >> 8);
            } else {
                vram[a] = static_cast<uint8_t>(val >> 8);
                vram[(a + 1u) & 0xFFFFu] = static_cast<uint8_t>(val & 0xFFu);
            }
        } else if (target == 0x03u) {
            cram[(addrReg >> 1) & 0x3Fu] = val & 0x0EEEu;
        } else if (target == 0x05u) {
            const uint32_t idx = (addrReg >> 1) & 0x3Fu;
            if (idx < 40u) vsram[idx] = val & 0x07FFu;
        }
    }

    void writeData16(uint16_t val) noexcept {
        pendingControl = false;
        const uint8_t inc = regs[15];
        if (dmaFillPending) {
            dmaFillPending = false;
            // Write initial word, then fill high byte for DMA length
            vram[addrReg & 0xFFFFu] = static_cast<uint8_t>(val & 0xFFu);
            const uint8_t fillByte = static_cast<uint8_t>(val >> 8);
            uint32_t len = static_cast<uint32_t>(regs[19]) | (static_cast<uint32_t>(regs[20]) << 8);
            if (len == 0u) len = 0x10000u;
            for (uint32_t i = 0; i < len; ++i) {
                addrReg = static_cast<uint16_t>(addrReg + inc);
                vram[(addrReg ^ 1u) & 0xFFFFu] = fillByte;
            }
            regs[19] = 0;
            regs[20] = 0;
            return;
        }
        writeTargetWord(codeReg & 0x0Fu, val);
        addrReg = static_cast<uint16_t>(addrReg + inc);
    }

    uint16_t readData16() noexcept {
        pendingControl = false;
        uint16_t val = 0;
        const uint8_t target = codeReg & 0x0Fu;
        if (target == 0x00u) {
            const uint16_t a = addrReg & 0xFFFEu;
            val = static_cast<uint16_t>((static_cast<uint16_t>(vram[a]) << 8) | vram[(a + 1u) & 0xFFFFu]);
        } else if (target == 0x08u) {
            val = cram[(addrReg >> 1) & 0x3Fu];
        } else if (target == 0x04u) {
            const uint32_t idx = (addrReg >> 1) & 0x3Fu;
            val = (idx < 40u) ? vsram[idx] : 0u;
        }
        addrReg = static_cast<uint16_t>(addrReg + regs[15]);
        return val;
    }
};

// Complete Sega Mega Drive YM7101 Renderer (4:3 320x224/256x224 + True Unstretched 16:9 398x224)
class MdVdpRenderer {
public:
    static void render(const MdVdp& vdp, VdpFrameLayers& out, bool widescreen16x9 = false) {
        const uint32_t baseW = vdp.isH40() ? MdVdp::kH40Width : MdVdp::kH32Width;
        const uint32_t h = MdVdp::kHeight;
        const uint32_t outW = widescreen16x9 ? MdVdp::kWideH40Width : baseW;
        const int32_t sidePad = widescreen16x9 ? static_cast<int32_t>((outW - baseW) / 2u) : 0;

        if (out.width != outW || out.height != h) {
            out.resize(outW, h);
        }

        Rgba8 pal[64];
        for (int i = 0; i < 64; ++i) pal[i] = MdVdp::decodeMdColor(vdp.cram[i]);
        const uint8_t bgIdx = static_cast<uint8_t>(((vdp.regs[7] >> 4) & 0x03u) * 16u + (vdp.regs[7] & 0x0Fu));
        const Rgba8 bg = pal[bgIdx & 0x3Fu];

        std::fill(out.backdrop.begin(), out.backdrop.end(), bg);
        std::fill(out.planeA.begin(), out.planeA.end(), Rgba8{0, 0, 0, 0});
        std::fill(out.planeB.begin(), out.planeB.end(), Rgba8{0, 0, 0, 0});
        std::fill(out.sprites.begin(), out.sprites.end(), Rgba8{0, 0, 0, 0});
        std::fill(out.composited.begin(), out.composited.end(), bg);

        if (!vdp.isDisplayEnabled()) return;

        auto planeDim = [](uint8_t bits) noexcept -> uint32_t {
            if (bits == 1u) return 64u;
            if (bits == 3u) return 128u;
            return 32u;
        };
        const uint32_t planeW = planeDim(vdp.regs[16] & 0x03u);
        const uint32_t planeH = planeDim((vdp.regs[16] >> 4) & 0x03u);
        const uint32_t planeWMask = planeW - 1u;
        const uint32_t planeHMask = planeH - 1u;

        const uint32_t ntBaseA = static_cast<uint32_t>(vdp.regs[2] & 0x38u) << 10;
        const uint32_t ntBaseB = static_cast<uint32_t>(vdp.regs[4] & 0x07u) << 13;
        const uint32_t ntBaseW = static_cast<uint32_t>(vdp.regs[3] & (vdp.isH40() ? 0x3Cu : 0x3Eu)) << 10;
        const uint32_t hScrollBase = static_cast<uint32_t>(vdp.regs[13] & 0x3Fu) << 10;
        const uint8_t hScrollMode = vdp.regs[11] & 0x03u;
        const bool vScrollPer2Cell = (vdp.regs[11] & 0x04u) != 0u;

        const bool winRight = (vdp.regs[17] & 0x80u) != 0u;
        const uint32_t winHCells = static_cast<uint32_t>(vdp.regs[17] & 0x1Fu) * 16u;
        const bool winDown = (vdp.regs[18] & 0x80u) != 0u;
        const uint32_t winVLines = static_cast<uint32_t>(vdp.regs[18] & 0x1Fu) * 8u;
        const uint32_t winWidthTiles = vdp.isH40() ? 64u : 32u;

        auto readVram16 = [&](uint32_t addr) noexcept -> uint16_t {
            const uint32_t a = addr & 0xFFFEu;
            return static_cast<uint16_t>((static_cast<uint16_t>(vdp.vram[a]) << 8) | vdp.vram[(a + 1u) & 0xFFFFu]);
        };

        auto samplePlane = [&](uint32_t ntBase, uint32_t wTiles, uint32_t wMask, uint32_t hMask,
                               uint32_t sx, uint32_t sy, uint8_t& outCi, uint8_t& outPal, bool& outPrio) noexcept {
            const uint32_t tx = (sx >> 3) & wMask;
            const uint32_t ty = (sy >> 3) & hMask;
            const uint16_t entry = readVram16(ntBase + (ty * wTiles + tx) * 2u);
            const uint16_t tid = entry & 0x07FFu;
            const bool hFlip = (entry & 0x0800u) != 0u;
            const bool vFlip = (entry & 0x1000u) != 0u;
            outPal = static_cast<uint8_t>((entry >> 13) & 0x03u);
            outPrio = (entry & 0x8000u) != 0u;
            const uint32_t fx = hFlip ? (7u - (sx & 7u)) : (sx & 7u);
            const uint32_t fy = vFlip ? (7u - (sy & 7u)) : (sy & 7u);
            const uint8_t byte = vdp.vram[(tid * 32u + fy * 4u + (fx >> 1)) & 0xFFFFu];
            outCi = (fx & 1u) ? (byte & 0x0Fu) : static_cast<uint8_t>(byte >> 4);
        };

        // Pre-parse active sprites from SAT (max 80 in H40, 64 in H32)
        struct SpriteEntry {
            int32_t x, y;
            uint32_t wPx, hPx;
            uint16_t tileBase;
            uint8_t pal;
            bool hFlip, vFlip, prio;
        };
        std::vector<SpriteEntry> sprites;
        sprites.reserve(80);
        const uint32_t satBase = static_cast<uint32_t>(vdp.regs[5] & (vdp.isH40() ? 0x7Eu : 0x7Fu)) << 9;
        const uint32_t maxSprites = vdp.isH40() ? 80u : 64u;
        uint32_t link = 0u;
        for (uint32_t count = 0; count < maxSprites; ++count) {
            const uint32_t sa = satBase + link * 8u;
            const uint16_t w0 = readVram16(sa);
            const uint16_t w1 = readVram16(sa + 2u);
            const uint16_t w2 = readVram16(sa + 4u);
            const uint16_t w3 = readVram16(sa + 6u);
            SpriteEntry se{};
            se.y = static_cast<int32_t>(w0 & 0x03FFu) - 128;
            se.wPx = (static_cast<uint32_t>((w1 >> 10) & 0x03u) + 1u) * 8u;
            se.hPx = (static_cast<uint32_t>((w1 >> 8) & 0x03u) + 1u) * 8u;
            se.tileBase = w2 & 0x07FFu;
            se.hFlip = (w2 & 0x0800u) != 0u;
            se.vFlip = (w2 & 0x1000u) != 0u;
            se.pal = static_cast<uint8_t>((w2 >> 13) & 0x03u);
            se.prio = (w2 & 0x8000u) != 0u;
            se.x = static_cast<int32_t>(w3 & 0x01FFu) - 128;
            sprites.push_back(se);
            link = w1 & 0x7Fu;
            if (link == 0u || link >= maxSprites) break;
        }

        // Render scanline by scanline
        std::vector<uint8_t> sprCi(outW, 0u);
        std::vector<uint8_t> sprPal(outW, 0u);
        std::vector<uint8_t> sprPrio(outW, 0u);

        for (uint32_t y = 0; y < h; ++y) {
            const uint32_t hsIdx = (hScrollMode == 0u) ? 0u : ((hScrollMode == 2u) ? (y & ~7u) : y);
            const uint16_t hsA = readVram16(hScrollBase + hsIdx * 4u) & 0x03FFu;
            const uint16_t hsB = readVram16(hScrollBase + hsIdx * 4u + 2u) & 0x03FFu;

            // Rasterize sprites on this scanline
            std::fill(sprCi.begin(), sprCi.end(), 0u);
            uint32_t lineSprites = 0u;
            for (const auto& sp : sprites) {
                if (static_cast<int32_t>(y) < sp.y || static_cast<int32_t>(y) >= sp.y + static_cast<int32_t>(sp.hPx)) continue;
                if (++lineSprites > 20u) break;
                const uint32_t rawSy = static_cast<uint32_t>(static_cast<int32_t>(y) - sp.y);
                const uint32_t sy = sp.vFlip ? (sp.hPx - 1u - rawSy) : rawSy;
                const uint32_t tileRow = sy >> 3;
                const uint32_t fineY = sy & 7u;
                const uint32_t hTiles = sp.hPx >> 3;
                for (uint32_t rawSx = 0; rawSx < sp.wPx; ++rawSx) {
                    const int32_t dstX = sp.x + sidePad + static_cast<int32_t>(rawSx);
                    if (dstX < 0 || dstX >= static_cast<int32_t>(outW)) continue;
                    if (sprCi[static_cast<size_t>(dstX)] != 0u) continue; // Earlier sprite wins
                    const uint32_t sx = sp.hFlip ? (sp.wPx - 1u - rawSx) : rawSx;
                    const uint32_t tileCol = sx >> 3;
                    const uint32_t fineX = sx & 7u;
                    const uint16_t tid = static_cast<uint16_t>((sp.tileBase + tileCol * hTiles + tileRow) & 0x07FFu);
                    const uint8_t byte = vdp.vram[(tid * 32u + fineY * 4u + (fineX >> 1)) & 0xFFFFu];
                    const uint8_t ci = (fineX & 1u) ? (byte & 0x0Fu) : static_cast<uint8_t>(byte >> 4);
                    if (ci != 0u) {
                        sprCi[static_cast<size_t>(dstX)] = ci;
                        sprPal[static_cast<size_t>(dstX)] = sp.pal;
                        sprPrio[static_cast<size_t>(dstX)] = sp.prio ? 1u : 0u;
                    }
                }
            }

            const size_t rowBase = static_cast<size_t>(y) * outW;
            const bool inWinY = winDown ? (y >= winVLines) : (y < winVLines);

            for (uint32_t ox = 0; ox < outW; ++ox) {
                const int32_t wx = static_cast<int32_t>(ox) - sidePad;
                const bool inCenter = (wx >= 0 && wx < static_cast<int32_t>(baseW));
                const uint32_t col2 = inCenter ? static_cast<uint32_t>(wx >> 4) : 0u;
                const uint16_t vsA = vScrollPer2Cell ? vdp.vsram[(col2 * 2u) % 40u] : vdp.vsram[0];
                const uint16_t vsB = vScrollPer2Cell ? vdp.vsram[(col2 * 2u + 1u) % 40u] : vdp.vsram[1];

                // Sample Plane B
                const uint32_t sxB = static_cast<uint32_t>(wx - static_cast<int32_t>(hsB)) & (planeW * 8u - 1u);
                const uint32_t syB = (y + vsB) & (planeH * 8u - 1u);
                uint8_t bCi = 0, bPal = 0;
                bool bPrio = false;
                samplePlane(ntBaseB, planeW, planeWMask, planeHMask, sxB, syB, bCi, bPal, bPrio);

                // Sample Plane A or Window
                uint8_t aCi = 0, aPal = 0;
                bool aPrio = false;
                const bool inWinX = inCenter && (winRight ? (static_cast<uint32_t>(wx) >= winHCells) : (static_cast<uint32_t>(wx) < winHCells));
                if (inCenter && (inWinY || inWinX)) {
                    samplePlane(ntBaseW, winWidthTiles, winWidthTiles - 1u, 31u, static_cast<uint32_t>(wx), y, aCi, aPal, aPrio);
                } else {
                    const uint32_t sxA = static_cast<uint32_t>(wx - static_cast<int32_t>(hsA)) & (planeW * 8u - 1u);
                    const uint32_t syA = (y + vsA) & (planeH * 8u - 1u);
                    samplePlane(ntBaseA, planeW, planeWMask, planeHMask, sxA, syA, aCi, aPal, aPrio);
                }

                const uint8_t sCi = sprCi[ox];
                const uint8_t sPal = sprPal[ox];
                const bool sPrio = sprPrio[ox] != 0u;

                const size_t idx = rowBase + ox;
                if (bCi != 0u) out.planeB[idx] = pal[(bPal << 4) | bCi];
                if (aCi != 0u) out.planeA[idx] = pal[(aPal << 4) | aCi];
                if (sCi != 0u) out.sprites[idx] = pal[(sPal << 4) | sCi];

                // Exact Mega Drive priority compositing
                Rgba8 finalC = bg;
                if (sCi != 0u && sPrio) finalC = pal[(sPal << 4) | sCi];
                else if (aCi != 0u && aPrio) finalC = pal[(aPal << 4) | aCi];
                else if (bCi != 0u && bPrio) finalC = pal[(bPal << 4) | bCi];
                else if (sCi != 0u) finalC = pal[(sPal << 4) | sCi];
                else if (aCi != 0u) finalC = pal[(aPal << 4) | aCi];
                else if (bCi != 0u) finalC = pal[(bPal << 4) | bCi];

                out.composited[idx] = finalC;
            }
        }
    }
};

} // namespace algol::graphics
