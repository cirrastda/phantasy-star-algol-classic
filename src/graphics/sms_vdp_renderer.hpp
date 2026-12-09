#pragma once
#include <cstdint>
#include "graphics/vdp_layers.hpp"

namespace algol::graphics {

// Complete Sega Master System Mode 4 Tile & Sprite Renderer (256x192, 4bpp planar)
// Populates decomposed VdpFrameLayers (backdrop, planeA, sprites, composited) for all 6 Graphic Styles.
class SmsMode4Renderer {
public:
    static void render(const SmsVdp& vdp, VdpFrameLayers& out) {
        if (out.width != SmsVdp::kWidth || out.height != SmsVdp::kHeight) {
            out.resize(SmsVdp::kWidth, SmsVdp::kHeight);
        }

        const bool displayOn = (vdp.regs[1] & 0x40u) != 0u;
        const Rgba8 bg = SmsVdp::decodeSmsColor(vdp.cram[(16u + (vdp.regs[7] & 0x0Fu)) & 0x1Fu]);
        std::fill(out.backdrop.begin(), out.backdrop.end(), bg);
        std::fill(out.composited.begin(), out.composited.end(), bg);
        if (!displayOn) return;

        const uint16_t nameTableBase = static_cast<uint16_t>((vdp.regs[2] & 0x0Eu) << 10);
        const uint8_t scrollX = vdp.regs[8];
        const uint8_t scrollY = vdp.regs[9];

        for (uint32_t py = 0; py < SmsVdp::kHeight; ++py) {
            const uint32_t ty = ((py + scrollY) % 224u) >> 3;
            const uint32_t fineY = (py + scrollY) & 7u;
            for (uint32_t px = 0; px < SmsVdp::kWidth; ++px) {
                const uint32_t sx = (px - scrollX) & 0xFFu;
                const uint32_t tx = sx >> 3;
                const uint32_t fineX = sx & 7u;
                const uint16_t entryAddr = static_cast<uint16_t>((nameTableBase + (ty * 32u + tx) * 2u) & 0x3FFFu);
                const uint16_t entry = static_cast<uint16_t>(vdp.vram[entryAddr] | (vdp.vram[(entryAddr + 1u) & 0x3FFFu] << 8));

                const uint16_t tileIdx = entry & 0x01FFu;
                const bool hFlip = (entry & 0x0200u) != 0u;
                const bool vFlip = (entry & 0x0400u) != 0u;
                const uint8_t palBank = (entry & 0x0800u) ? 16u : 0u;

                const uint32_t row = vFlip ? (7u - fineY) : fineY;
                const uint32_t col = hFlip ? fineX : (7u - fineX);
                const uint16_t tileAddr = static_cast<uint16_t>((tileIdx * 32u + row * 4u) & 0x3FFFu);

                const uint8_t colorIdx = static_cast<uint8_t>(
                    ((vdp.vram[tileAddr] >> col) & 1u) |
                    (((vdp.vram[(tileAddr + 1u) & 0x3FFFu] >> col) & 1u) << 1) |
                    (((vdp.vram[(tileAddr + 2u) & 0x3FFFu] >> col) & 1u) << 2) |
                    (((vdp.vram[(tileAddr + 3u) & 0x3FFFu] >> col) & 1u) << 3)
                );

                const Rgba8 c = SmsVdp::decodeSmsColor(vdp.cram[(palBank + colorIdx) & 0x1Fu]);
                const size_t idx = static_cast<size_t>(py) * SmsVdp::kWidth + px;
                out.planeA[idx] = c;
                out.composited[idx] = c;
            }
        }

        const uint16_t satBase = static_cast<uint16_t>((vdp.regs[5] & 0x7Eu) << 7);
        const uint16_t sprPatternBase = (vdp.regs[6] & 0x04u) ? 256u : 0u;
        const uint32_t sprHeight = (vdp.regs[1] & 0x02u) ? 16u : 8u;

        for (uint32_t s = 0; s < 64u; ++s) {
            const uint8_t sy = vdp.vram[(satBase + s) & 0x3FFFu];
            if (sy == 0xD0u) break;
            const uint32_t yPos = (sy + 1u) & 0xFFu;
            const uint32_t xPos = vdp.vram[(satBase + 128u + s * 2u) & 0x3FFFu];
            uint16_t tile = static_cast<uint16_t>(sprPatternBase + vdp.vram[(satBase + 128u + s * 2u + 1u) & 0x3FFFu]);
            if (sprHeight == 16u) tile &= static_cast<uint16_t>(~1u);

            for (uint32_t ry = 0; ry < sprHeight; ++ry) {
                const uint32_t py = yPos + ry;
                if (py >= SmsVdp::kHeight) continue;
                const uint16_t rowTile = static_cast<uint16_t>(tile + (ry >= 8u ? 1u : 0u));
                const uint16_t tileAddr = static_cast<uint16_t>((rowTile * 32u + (ry & 7u) * 4u) & 0x3FFFu);
                for (uint32_t rx = 0; rx < 8u; ++rx) {
                    const uint32_t px = xPos + rx;
                    if (px >= SmsVdp::kWidth) continue;
                    const uint32_t bit = 7u - rx;
                    const uint8_t colorIdx = static_cast<uint8_t>(
                        ((vdp.vram[tileAddr] >> bit) & 1u) |
                        (((vdp.vram[(tileAddr + 1u) & 0x3FFFu] >> bit) & 1u) << 1) |
                        (((vdp.vram[(tileAddr + 2u) & 0x3FFFu] >> bit) & 1u) << 2) |
                        (((vdp.vram[(tileAddr + 3u) & 0x3FFFu] >> bit) & 1u) << 3)
                    );
                    if (colorIdx == 0u) continue;
                    const Rgba8 c = SmsVdp::decodeSmsColor(vdp.cram[(16u + colorIdx) & 0x1Fu]);
                    const size_t idx = static_cast<size_t>(py) * SmsVdp::kWidth + px;
                    out.sprites[idx] = c;
                    out.composited[idx] = c;
                }
            }
        }
    }
};

} // namespace algol::graphics
