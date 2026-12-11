#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <unordered_map>
#include "graphics/style_pack.hpp"
#include "graphics/vdp_layers.hpp"

namespace algol::graphics {

struct MetatileWidescreenEntry {
    uint16_t entries[4]{}; // TL, TR, BL, BR VDP name-table entries
    bool valid = false;
};

struct MetatileWidescreenCache {
    uint8_t lastPlanetOrMap = 0xFFu;
    std::array<MetatileWidescreenEntry, 256> tiles{};

    void clear() noexcept {
        for (auto& t : tiles) t.valid = false;
    }
};
// Properly handles:
// Complete Sega Master System Mode 4 Tile & Sprite Renderer (256x192, 4bpp planar)
// Properly handles:
// - Background Priority Bit (entry & 0x1000): priority tiles draw IN FRONT of sprites (fixes text boxes/HUD over NPCs!)
// - Reg 0 Bit 5 (0x20): Mask leftmost 8 pixels (column 0) with backdrop color
// - Reg 0 Bit 6 (0x40): Horizontal scroll lock for top 2 tile rows (py < 16)
// - Reg 0 Bit 7 (0x80): Vertical scroll lock for rightmost 8 tile columns (px >= 192)
// - Transparent background color 0 (backdrop shows behind sprites)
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

        // Pre-decode all 32 CRAM colors once per frame
        Rgba8 palette[32];
        for (int i = 0; i < 32; ++i) {
            palette[i] = SmsVdp::decodeSmsColor(vdp.cram[i]);
        }

        const uint16_t nameTableBase = static_cast<uint16_t>((vdp.regs[2] & 0x0Eu) << 10);
        const uint8_t scrollX = vdp.regs[8];
        const uint8_t scrollY = vdp.regs[9];
        const bool maskCol0 = (vdp.regs[0] & 0x20u) != 0u;
        const bool lockTopRows = (vdp.regs[0] & 0x40u) != 0u;
        const bool lockRightCols = (vdp.regs[0] & 0x80u) != 0u;

        // Track per-pixel priority & colorIdx for accurate sprite compositing
        uint8_t bgColorIdx[SmsVdp::kWidth * SmsVdp::kHeight];
        uint8_t bgPriority[SmsVdp::kWidth * SmsVdp::kHeight];

        for (uint32_t py = 0; py < SmsVdp::kHeight; ++py) {
            const uint32_t effScrollX = (lockTopRows && py < 16u) ? 0u : scrollX;
            const size_t rowOffset = static_cast<size_t>(py) * SmsVdp::kWidth;

            for (uint32_t px = 0; px < SmsVdp::kWidth; ++px) {
                if (maskCol0 && px < 8u) {
                    bgColorIdx[rowOffset + px] = 0u;
                    bgPriority[rowOffset + px] = 0u;
                    out.planeA[rowOffset + px] = bg;
                    out.composited[rowOffset + px] = bg;
                    continue;
                }

                const uint32_t effScrollY = (lockRightCols && px >= 192u) ? 0u : scrollY;
                const uint32_t sy = (py + effScrollY) % 224u;
                const uint32_t sx = (px - effScrollX) & 0xFFu;

                const uint32_t ty = sy >> 3;
                const uint32_t fineY = sy & 7u;
                const uint32_t tx = sx >> 3;
                const uint32_t fineX = sx & 7u;

                const uint16_t entryAddr = static_cast<uint16_t>((nameTableBase + (ty * 32u + tx) * 2u) & 0x3FFFu);
                const uint16_t entry = static_cast<uint16_t>(vdp.vram[entryAddr] | (vdp.vram[(entryAddr + 1u) & 0x3FFFu] << 8));

                const uint16_t tileIdx = entry & 0x01FFu;
                const bool hFlip = (entry & 0x0200u) != 0u;
                const bool vFlip = (entry & 0x0400u) != 0u;
                const uint8_t palBank = (entry & 0x0800u) ? 16u : 0u;
                const bool prio = (entry & 0x1000u) != 0u;

                const uint32_t row = vFlip ? (7u - fineY) : fineY;
                const uint32_t col = hFlip ? fineX : (7u - fineX);
                const uint16_t tileAddr = static_cast<uint16_t>((tileIdx * 32u + row * 4u) & 0x3FFFu);

                const uint8_t colorIdx = static_cast<uint8_t>(
                    ((vdp.vram[tileAddr] >> col) & 1u) |
                    (((vdp.vram[(tileAddr + 1u) & 0x3FFFu] >> col) & 1u) << 1) |
                    (((vdp.vram[(tileAddr + 2u) & 0x3FFFu] >> col) & 1u) << 2) |
                    (((vdp.vram[(tileAddr + 3u) & 0x3FFFu] >> col) & 1u) << 3)
                );

                const Rgba8 c = palette[(palBank + colorIdx) & 0x1Fu];
                bgColorIdx[rowOffset + px] = colorIdx;
                bgPriority[rowOffset + px] = prio ? 1u : 0u;
                out.planeA[rowOffset + px] = c;
                out.composited[rowOffset + px] = c;
            }
        }

        // Sprites (SAT at reg[5]), respecting SMS per-scanline 8-sprite limit & BG priority bit
        const uint16_t satBase = static_cast<uint16_t>((vdp.regs[5] & 0x7Eu) << 7);
        const uint16_t sprPatternBase = (vdp.regs[6] & 0x04u) ? 256u : 0u;
        const uint32_t sprHeight = (vdp.regs[1] & 0x02u) ? 16u : 8u;
        const bool shiftX = (vdp.regs[0] & 0x08u) != 0u;

        // Track already-drawn sprite pixels so earlier sprites have priority over later ones
        uint8_t sprDrawn[SmsVdp::kWidth * SmsVdp::kHeight]{};
        uint8_t spritesOnLine[SmsVdp::kHeight]{};

        for (uint32_t s = 0; s < 64u; ++s) {
            const uint8_t syRaw = vdp.vram[(satBase + s) & 0x3FFFu];
            if (syRaw == 0xD0u) break;
            const uint32_t yPos = (syRaw + 1u) & 0xFFu;
            int32_t xPos = static_cast<int32_t>(vdp.vram[(satBase + 128u + s * 2u) & 0x3FFFu]);
            if (shiftX) xPos -= 8;

            uint16_t tile = static_cast<uint16_t>(sprPatternBase + vdp.vram[(satBase + 128u + s * 2u + 1u) & 0x3FFFu]);
            if (sprHeight == 16u) tile &= static_cast<uint16_t>(~1u);

            for (uint32_t ry = 0; ry < sprHeight; ++ry) {
                const uint32_t py = (yPos + ry) & 0xFFu;
                if (py >= SmsVdp::kHeight) continue;
                if (spritesOnLine[py] >= 8u) continue;
                spritesOnLine[py]++;

                const uint16_t rowTile = static_cast<uint16_t>(tile + (ry >= 8u ? 1u : 0u));
                const uint16_t tileAddr = static_cast<uint16_t>((rowTile * 32u + (ry & 7u) * 4u) & 0x3FFFu);
                const size_t rowOffset = static_cast<size_t>(py) * SmsVdp::kWidth;

                for (uint32_t rx = 0; rx < 8u; ++rx) {
                    const int32_t px = xPos + static_cast<int32_t>(rx);
                    if (px < 0 || px >= static_cast<int32_t>(SmsVdp::kWidth)) continue;
                    if (maskCol0 && px < 8) continue;

                    const uint32_t bit = 7u - rx;
                    const uint8_t colorIdx = static_cast<uint8_t>(
                        ((vdp.vram[tileAddr] >> bit) & 1u) |
                        (((vdp.vram[(tileAddr + 1u) & 0x3FFFu] >> bit) & 1u) << 1) |
                        (((vdp.vram[(tileAddr + 2u) & 0x3FFFu] >> bit) & 1u) << 2) |
                        (((vdp.vram[(tileAddr + 3u) & 0x3FFFu] >> bit) & 1u) << 3)
                    );
                    if (colorIdx == 0u) continue;

                    const size_t idx = rowOffset + static_cast<size_t>(px);
                    if (sprDrawn[idx]) continue;
                    sprDrawn[idx] = 1u;

                    const Rgba8 c = palette[16u + colorIdx];
                    out.sprites[idx] = c;

                    // Only composite sprite over background if BG tile does NOT have priority (or BG pixel is color 0)
                    if (!(bgPriority[idx] && bgColorIdx[idx] != 0u)) {
                        out.composited[idx] = c;
                    }
                }
            }
        }
    }

    struct WideEntry { uint16_t entry = 0xFFFFu; uint8_t subX = 0; uint8_t subY = 0; };
    static std::vector<WideEntry>& wideEntriesBuf() {
        static thread_local std::vector<WideEntry> buf;
        return buf;
    }

    // True 16:9 Widescreen Mode 4 Renderer (342x192: 43px left + 256px center + 43px right, ZERO stretching).
    // Uses the 32x24 metatile buffer (0xCC00..0xCFFF) to draw real off-screen Overworld/Town terrain on the sides,
    // and extends 3D dungeon walls or backdrop cleanly for non-tilemap scenes.
    static void renderWidescreen(
        const SmsVdp& vdp,
        const std::array<uint8_t, 8192>& ram,
        MetatileWidescreenCache& cache,
        VdpFrameLayers& out
    ) {
        static constexpr uint32_t kWideW = 342u;
        static constexpr uint32_t kSidePad = 43u;
        static constexpr uint32_t kH = SmsVdp::kHeight;

        // First render the canonical 256x192 frame into a temporary layer struct
        thread_local VdpFrameLayers center{};
        render(vdp, center);

        if (out.width != kWideW || out.height != kH) {
            out.resize(kWideW, kH);
        }
        auto& weBuf = wideEntriesBuf();
        weBuf.assign(kWideW * kH, WideEntry{});

        const bool displayOn = (vdp.regs[1] & 0x40u) != 0u;
        const Rgba8 bg = SmsVdp::decodeSmsColor(vdp.cram[(16u + (vdp.regs[7] & 0x0Fu)) & 0x1Fu]);
        std::fill(out.backdrop.begin(), out.backdrop.end(), bg);
        std::fill(out.sprites.begin(), out.sprites.end(), Rgba8{ 0, 0, 0, 0 });
        if (!displayOn) {
            std::fill(out.planeA.begin(), out.planeA.end(), bg);
            std::fill(out.composited.begin(), out.composited.end(), bg);
            return;
        }

        // Copy center 256x192 into [kSidePad .. kSidePad + 255]
        for (uint32_t y = 0; y < kH; ++y) {
            const size_t srcRow = static_cast<size_t>(y) * SmsVdp::kWidth;
            const size_t dstRow = static_cast<size_t>(y) * kWideW + kSidePad;
            std::copy_n(&center.planeA[srcRow], SmsVdp::kWidth, &out.planeA[dstRow]);
            std::copy_n(&center.sprites[srcRow], SmsVdp::kWidth, &out.sprites[dstRow]);
            std::copy_n(&center.composited[srcRow], SmsVdp::kWidth, &out.composited[dstRow]);
        }

        const uint8_t gameMode = ram[0xC202u & 0x1FFFu];
        const uint8_t savedMode = ram[0xC316u & 0x1FFFu];
        const uint8_t mapId = ram[0xC308u & 0x1FFFu];
        if (cache.lastPlanetOrMap != mapId) {
            cache.clear();
            cache.lastPlanetOrMap = mapId;
        }

        const bool isBattleOverlay = (gameMode == 0x0Cu || gameMode == 0x0Eu) ||
            ((vdp.regs[0] & 0x20u) == 0u) ||
            (savedMode != 0u && vdp.regs[8] == 0u && vdp.regs[9] == 0u);
        const bool isTilemap2D = !isBattleOverlay && (gameMode == 0x08u || gameMode == 0x09u || gameMode == 0x0Du);
        const bool isDungeon3D = !isBattleOverlay && (gameMode == 0x0Au || gameMode == 0x0Bu);

        if (isTilemap2D) {
            Rgba8 palette[32];
            for (int i = 0; i < 32; ++i) {
                palette[i] = SmsVdp::decodeSmsColor(vdp.cram[i]);
            }

            const uint16_t nameTableBase = static_cast<uint16_t>((vdp.regs[2] & 0x0Eu) << 10);
            const uint8_t scrollX = vdp.regs[8];
            const uint8_t scrollY = vdp.regs[9];
            const bool maskCol0 = (vdp.regs[0] & 0x20u) != 0u;
            const bool lockTopRows = (vdp.regs[0] & 0x40u) != 0u;
            const bool lockRightCols = (vdp.regs[0] & 0x80u) != 0u;

            const uint16_t px16 = static_cast<uint16_t>(ram[0xC301u & 0x1FFFu] | (static_cast<uint16_t>(ram[0xC302u & 0x1FFFu]) << 8));
            const uint16_t py16 = static_cast<uint16_t>(ram[0xC305u & 0x1FFFu] | (static_cast<uint16_t>(ram[0xC306u & 0x1FFFu]) << 8));
            // Phase-lock fine sub-tile offset directly to live VDP scroll registers so side margins never jitter while walking
            const int32_t finePx = static_cast<int32_t>((256u - scrollX) & 15u);
            const int32_t finePy = static_cast<int32_t>(scrollY & 15u);
            const int32_t topLeftCol = static_cast<int32_t>((px16 & 0xFFu) >> 4);
            const int32_t topLeftRow = ((py16 & 0xFFu) >= 0xC0u) ? 0 : static_cast<int32_t>((py16 & 0xFFu) >> 4);

            const bool isTownMap = (mapId >= 0x04u && mapId <= 0x14u);
            const int32_t maxCols = isTownMap ? 24 : 32;
            auto readMetatile = [&](int32_t col, int32_t row, bool* outOfBounds = nullptr) -> uint8_t {
                if (col < 0 || col >= maxCols || row < 0 || row >= 24) {
                    if (outOfBounds) *outOfBounds = true;
                    return 0xFFu;
                }
                if (outOfBounds) *outOfBounds = false;
                const int32_t chunkIdx = ((row >= 12) ? 2 : 0) + ((col >= 16) ? 1 : 0);
                const int32_t subX = col & 15;
                const int32_t subY = (row >= 12) ? (row - 12) : row;
                return ram[(0xCC00u + chunkIdx * 256 + subY * 16 + subX) & 0x1FFFu];
            };

            auto readNtEntry = [&](uint32_t tx, uint32_t ty) -> uint16_t {
                const uint16_t entryAddr = static_cast<uint16_t>((nameTableBase + ((ty % 28u) * 32u + (tx & 31u)) * 2u) & 0x3FFFu);
                return static_cast<uint16_t>(vdp.vram[entryAddr] | (vdp.vram[(entryAddr + 1u) & 0x3FFFu] << 8));
            };

            // Learn metatile -> 2x2 VRAM name table entries from ALL visible 256x192 tiles
            uint8_t fallbackMetatile = 0;
            bool hasFallback = false;
            for (int32_t my = 0; my < 12; ++my) {
                for (int32_t mx = 0; mx < 16; ++mx) {
                    const int32_t scrX = mx * 16 - finePx + 8;
                    const int32_t scrY = my * 16 - finePy + 8;
                    if (scrX < 8 || scrX >= 248 || scrY < 8 || scrY >= 184) continue;
                    const uint32_t effSX = (lockTopRows && scrY < 16) ? 0u : scrollX;
                    const uint32_t effSY = (lockRightCols && scrX >= 192) ? 0u : scrollY;
                    const uint32_t tx0 = ((static_cast<uint32_t>(scrX - 8) - effSX) & 0xFFu) >> 3;
                    const uint32_t ty0 = ((static_cast<uint32_t>(scrY - 8) + effSY) % 224u) >> 3;
                    const uint8_t mId = readMetatile(topLeftCol + mx, topLeftRow + my);
                    auto& ce = cache.tiles[mId];
                    ce.entries[0] = readNtEntry(tx0, ty0);
                    ce.entries[1] = readNtEntry((tx0 + 1u) & 31u, ty0);
                    ce.entries[2] = readNtEntry(tx0, (ty0 + 1u) % 28u);
                    ce.entries[3] = readNtEntry((tx0 + 1u) & 31u, (ty0 + 1u) % 28u);
                    ce.valid = true;
                    if (!hasFallback) {
                        fallbackMetatile = mId;
                        hasFallback = true;
                    }
                }
            }

            // Sample a single pixel from a cached 8x8 tile entry
            auto sampleTilePixel = [&](uint16_t entry, uint32_t fineX, uint32_t fineY) -> Rgba8 {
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
                return palette[(palBank + colorIdx) & 0x1Fu];
            };

            // Fill left 43px (worldX = -43..-1) and right 43px (worldX = 256..298), plus unmask col0 if masked
            const int32_t startWX = -static_cast<int32_t>(kSidePad);
            const int32_t endWX = static_cast<int32_t>(SmsVdp::kWidth + kSidePad);
            for (uint32_t y = 0; y < kH; ++y) {
                const size_t dstRow = static_cast<size_t>(y) * kWideW;
                const int32_t worldY = static_cast<int32_t>(y) + finePy;
                const int32_t mRow = topLeftRow + (worldY >> 4);
                const uint32_t subY = static_cast<uint32_t>(worldY) & 15u;

                for (int32_t wx = startWX; wx < endWX; ++wx) {
                    const bool inLeft = (wx < (maskCol0 ? 8 : 0));
                    const bool inRight = (wx >= static_cast<int32_t>(SmsVdp::kWidth));
                    if (!inLeft && !inRight) continue;

                    const int32_t worldX = wx + finePx;
                    const int32_t mCol = topLeftCol + (worldX >> 4);
                    const uint32_t subX = static_cast<uint32_t>(worldX & 15);
                    bool oob = false;
                    const uint8_t mId = (isTownMap && topLeftCol <= 3 && mCol >= 17)
                        ? ((oob = true), 0xFFu)
                        : readMetatile(mCol, mRow, &oob);
                    const bool validMeta = !oob && (mId != 0xADu) && cache.tiles[mId].valid;
                    const auto* ce = validMeta
                        ? &cache.tiles[mId]
                        : (!oob && hasFallback && cache.tiles[fallbackMetatile].valid ? &cache.tiles[fallbackMetatile] : nullptr);

                    Rgba8 c = bg;
                    const size_t dstIdx = dstRow + static_cast<size_t>(wx + static_cast<int32_t>(kSidePad));
                    if (ce) {
                        const uint32_t qIdx = ((subY >= 8u) ? 2u : 0u) + ((subX >= 8u) ? 1u : 0u);
                        const uint16_t ent = ce->entries[qIdx];
                        c = sampleTilePixel(ent, subX & 7u, subY & 7u);
                        weBuf[dstIdx] = WideEntry{ ent, static_cast<uint8_t>(subX & 7u), static_cast<uint8_t>(subY & 7u) };
                    }
                    out.planeA[dstIdx] = c;
                    out.composited[dstIdx] = c;
                }
            }
        } else if (isDungeon3D) {
            // Extend 3D dungeon outer wall/floor/ceiling columns cleanly with subtle edge vignette
            const uint32_t leftSampleX = (vdp.regs[0] & 0x20u) ? 8u : 0u;
            for (uint32_t y = 0; y < kH; ++y) {
                const size_t srcRow = static_cast<size_t>(y) * SmsVdp::kWidth;
                const size_t dstRow = static_cast<size_t>(y) * kWideW;
                const Rgba8 lCol = center.composited[srcRow + leftSampleX];
                const Rgba8 rCol = center.composited[srcRow + SmsVdp::kWidth - 1u];
                for (uint32_t x = 0; x < kSidePad; ++x) {
                    const uint32_t mulL = 180u + (x * 75u) / kSidePad;
                    const uint32_t mulR = 255u - (x * 75u) / kSidePad;
                    out.composited[dstRow + x] = {
                        static_cast<uint8_t>((lCol.r * mulL) >> 8),
                        static_cast<uint8_t>((lCol.g * mulL) >> 8),
                        static_cast<uint8_t>((lCol.b * mulL) >> 8),
                        255
                    };
                    out.composited[dstRow + kSidePad + SmsVdp::kWidth + x] = {
                        static_cast<uint8_t>((rCol.r * mulR) >> 8),
                        static_cast<uint8_t>((rCol.g * mulR) >> 8),
                        static_cast<uint8_t>((rCol.b * mulR) >> 8),
                        255
                    };
                }
            }
        } else {
            // Menus / Title / Battle: keep 4:3 frame crisp and unstretched with clean backdrop pillar fill
            for (uint32_t y = 0; y < kH; ++y) {
                const size_t dstRow = static_cast<size_t>(y) * kWideW;
                std::fill_n(&out.planeA[dstRow], kSidePad, bg);
                std::fill_n(&out.composited[dstRow], kSidePad, bg);
                std::fill_n(&out.planeA[dstRow + kSidePad + SmsVdp::kWidth], kSidePad, bg);
                std::fill_n(&out.composited[dstRow + kSidePad + SmsVdp::kWidth], kSidePad, bg);
            }
        }
    }

    // Synthesizes a true 24-bit 16x16 style-native TileAsset16 on-demand for any live VRAM tile (pal1-aware!)
    static TileAsset16 synthesizeDynamicTile16(
        const uint8_t* td,
        const uint8_t* cram,
        algol::core::GraphicStyle style,
        bool isSprite,
        bool pal1,
        bool forceGeneric = false,
        bool isTownScene = true,
        bool allowUiText = true
    ) noexcept {
        TileAsset16 out{};
        out.flags = isSprite ? 0x02u : 0x01u; // Full 24-bit RGBA8
        uint8_t idx8[64]{};
        for (int y = 0; y < 8; ++y) {
            const uint8_t b0 = td[y * 4 + 0], b1 = td[y * 4 + 1], b2 = td[y * 4 + 2], b3 = td[y * 4 + 3];
            for (int x = 0; x < 8; ++x) {
                const int bit = 7 - x;
                idx8[y * 8 + x] = static_cast<uint8_t>(
                    ((b0 >> bit) & 1u) | (((b1 >> bit) & 1u) << 1) |
                    (((b2 >> bit) & 1u) << 2) | (((b3 >> bit) & 1u) << 3));
            }
        }
        // Classify tile material from its 64 pixels using active CRAM (BG pal0/pal1 or Sprite pal1)
        int cntGreen = 0, cntPureNeonG = 0, cntGray = 0, cntWhite = 0, cntBlue = 0, cntWarm = 0, cntDark = 0;
        int cntPerIdx[16]{};
        uint16_t colorMask = 0;
        const uint8_t palBase = (isSprite || pal1) ? 16u : 0u;
        for (int i = 0; i < 64; ++i) {
            const uint8_t ci = idx8[i];
            if (isSprite && ci == 0u) continue;
            cntPerIdx[ci & 0x0Fu]++;
            colorMask |= static_cast<uint16_t>(1u << (ci & 0x0Fu));
            const Rgba8 c = SmsVdp::decodeSmsColor(cram[palBase + ci] & 0x3Fu);
            if (c.r < 32 && c.g < 32 && c.b < 32) cntDark++;
            else if (c.g > c.r + 35 && c.g > c.b + 35) {
                cntGreen++;
                if (c.r == 0 && c.g == 255 && c.b == 0) cntPureNeonG++;
            }
            else if (c.r >= 70 && c.g >= 70 && c.b >= 70 && std::abs(int(c.r) - int(c.b)) <= 95 && std::abs(int(c.r) - int(c.g)) <= 45) {
                cntGray++;
                if (c.r >= 220 && c.g >= 220 && c.b >= 220) cntWhite++;
            }
            else if (c.b > c.r + 40 && c.b > c.g + 20) cntBlue++;
            else if (c.r > c.b + 40) cntWarm++;
        }
        int distinctColors = 0, maxColorCount = 0;
        for (int b = 0; b < 16; ++b) {
            if (colorMask & (1u << b)) distinctColors++;
            if (cntPerIdx[b] > maxColorCount) maxColorCount = cntPerIdx[b];
        }
        bool hasVertDetail = false;
        for (int y = 0; y < 8 && !hasVertDetail; ++y) {
            for (int x = 1; x < 8; ++x) {
                if (idx8[y * 8 + x] != idx8[y * 8]) { hasVertDetail = true; break; }
            }
        }

        enum class Mat { Generic, UiText, Grass, Foliage, Masonry, CityWall, Water, WarmBuilding, Sprite };
        Mat mat = Mat::Generic;
        if (isSprite) mat = Mat::Sprite;
        else if (allowUiText && cntGreen == 0 && cntWarm == 0 && cntBlue == 0 &&
                 ((cntDark >= 48 && cntWhite >= 2) ||
                  (distinctColors <= 3 && cntDark >= 24 && cntWhite >= 4))) mat = Mat::UiText;
        else if (forceGeneric) mat = Mat::Generic;
        else if (distinctColors <= 2 && cntGreen >= 62 && cntDark == 0 && cntWarm == 0 && cntGray == 0 && maxColorCount >= 52) mat = Mat::Grass;
        else if (cntGreen >= 16 && cntWarm <= 18 && cntBlue <= 4) mat = Mat::Foliage;
        else if (hasVertDetail && cntGray >= 55 && cntDark <= 8 && cntGreen == 0 && cntWarm == 0 && cntBlue == 0) mat = Mat::Masonry;
        else if (cntGray >= 16 && cntBlue >= 6 && cntWarm <= 4 && cntDark <= 24 && cntGreen == 0) mat = Mat::CityWall;
        else if (cntBlue >= 24 && cntWarm == 0 && !isTownScene) mat = Mat::Water;
        else if (cntWarm >= 4) mat = Mat::WarmBuilding;

        if (mat == Mat::UiText) {
            // Crisp, noise-free RPG window: classic PS2/PS4 royal blue background + pure white font & borders
            // Flag 0x03u: unique from normal BG (0x01u), and bit 0x04u is 0 so resolveAssetPixel outputs direct RGBA!
            out.flags = 0x03u;
            const Rgba8 winBg = Rgba8{18, 52, 156, 255};
            for (int y = 0; y < 8; ++y) {
                for (int x = 0; x < 8; ++x) {
                    const uint8_t ci = idx8[y * 8 + x];
                    const Rgba8 c = SmsVdp::decodeSmsColor(cram[palBase + ci] & 0x3Fu);
                    Rgba8 uc = (c.r < 32 && c.g < 32 && c.b < 32)
                        ? winBg
                        : ((c.r >= 120 || c.g >= 120 || c.b >= 120) ? Rgba8{255, 255, 255, 255} : Rgba8{216, 232, 252, 255});
                    out.pixels[(y * 2) * 16 + (x * 2)] = uc;
                    out.pixels[(y * 2) * 16 + (x * 2 + 1)] = uc;
                    out.pixels[(y * 2 + 1) * 16 + (x * 2)] = uc;
                    out.pixels[(y * 2 + 1) * 16 + (x * 2 + 1)] = uc;
                }
            }
            return out;
        }
        if (mat == Mat::Masonry) {
            out.flags |= 0x20u; // Street masonry tag (MUST precede isDome so stone roads never spawn domes!)
        } else if (isTownScene && cntGray >= 10 && cntWarm <= 18 && cntGreen <= 46) {
            out.flags |= 0x40u; // Gray dome / facility tag (including curved outer corners on grass)
        } else if (isTownScene && cntGray >= 6 && cntBlue >= 12 && cntDark >= 4 && cntGreen == 0) {
            out.flags |= 0x40u; // Gray dome doorway interior tag
        } else if (isTownScene && mat == Mat::WarmBuilding && cntBlue == 0) {
            out.flags |= 0x10u; // Architectural house footprint tag (Towns only — never Overworld beach sand!)
        } else if (mat == Mat::Grass) {
            out.flags |= 0x08u; // Seamless 64x64 world-space turf texture tag
        } else if (mat == Mat::Foliage && (cntWarm >= 2 || cntDark >= 4)) {
            out.flags |= 0x80u; // Tree base (trunk/shadow) tag
        }

        uint8_t idx16[256]{};
        auto at = [&](int x, int y) noexcept -> uint8_t {
            return idx8[std::clamp(y, 0, 7) * 8 + std::clamp(x, 0, 7)];
        };
        for (int y = 0; y < 8; ++y) {
            for (int x = 0; x < 8; ++x) {
                const uint8_t P = at(x, y), A = at(x, y - 1), B = at(x + 1, y), C = at(x - 1, y), D = at(x, y + 1);
                uint8_t p0 = P, p1 = P, p2 = P, p3 = P;
                if (C == A && C != D && A != B) p0 = A;
                if (A == B && A != C && B != D) p1 = B;
                if (D == C && D != B && C != A) p2 = C;
                if (B == D && B != A && D != C) p3 = D;
                idx16[(y * 2) * 16 + (x * 2)] = p0;
                idx16[(y * 2) * 16 + (x * 2 + 1)] = p1;
                idx16[(y * 2 + 1) * 16 + (x * 2)] = p2;
                idx16[(y * 2 + 1) * 16 + (x * 2 + 1)] = p3;
            }
        }

        auto lerpC = [](Rgba8 a, Rgba8 b, int num, int den) noexcept -> Rgba8 {
            return Rgba8{
                static_cast<uint8_t>(a.r + (static_cast<int>(b.r) - a.r) * num / den),
                static_cast<uint8_t>(a.g + (static_cast<int>(b.g) - a.g) * num / den),
                static_cast<uint8_t>(a.b + (static_cast<int>(b.b) - a.b) * num / den),
                255
            };
        };

        for (int y = 0; y < 16; ++y) {
            for (int x = 0; x < 16; ++x) {
                const uint8_t ci = idx16[y * 16 + x];
                if (isSprite && ci == 0u) {
                    out.pixels[y * 16 + x] = Rgba8{0, 0, 0, 0};
                    continue;
                }
                const Rgba8 orig = SmsVdp::decodeSmsColor(cram[palBase + ci] & 0x3Fu);
                const uint32_t n = static_cast<uint32_t>((x * 73856093u) ^ (y * 19349663u)) & 0xFFu;
                Rgba8 col = orig;

                if (mat == Mat::Grass) {
                    const uint32_t h1 = static_cast<uint32_t>(((x * 1973u) ^ (y * 9277u) ^ ((x + y) * 26699u))) & 0xFFu;
                    if (style == algol::core::GraphicStyle::PS2) {
                        // PS2 deep dark emerald 16-bit turf (Paseo / Motavia reference)
                        col = (h1 < 22u) ? Rgba8{36, 118, 36, 255} : ((h1 > 205u) ? Rgba8{10, 44, 14, 255} : Rgba8{20, 80, 24, 255});
                    } else if (style == algol::core::GraphicStyle::PS4) {
                        // PS4 warm Motavian meadow turf
                        col = (h1 < 26u) ? Rgba8{66, 148, 42, 255} : ((h1 > 218u) ? Rgba8{24, 82, 20, 255} : Rgba8{40, 118, 30, 255});
                    } else if (style == algol::core::GraphicStyle::PS1Remake || style == algol::core::GraphicStyle::PS2Remake) {
                        // Generation:1/2 smooth 24-bit painterly grass
                        col = lerpC(Rgba8{62, 154, 66, 255}, Rgba8{44, 122, 50, 255}, x + y, 30);
                    } else if (style == algol::core::GraphicStyle::Classic) {
                        // Classic HD-2D sunlit emerald-teal turf
                        col = lerpC(Rgba8{44, 148, 82, 255}, Rgba8{20, 90, 56, 255}, y * 2 + x, 45);
                    }
                } else if (mat == Mat::Masonry) {
                    if (style == algol::core::GraphicStyle::PS2) {
                        // PS2 Motavia interlocking gray-blue blocks with bright cyan seams
                        const bool seam = (x == 0 || y == 0 || (x == 8 && y < 8) || (y == 8 && x >= 8));
                        const bool bevel = (x == 1 || y == 1 || (x == 9 && y < 8) || (y == 9 && x >= 8));
                        col = seam ? Rgba8{44, 156, 182, 255} : (bevel ? Rgba8{212, 224, 236, 255} : Rgba8{166, 178, 192, 255});
                    } else if (style == algol::core::GraphicStyle::PS4) {
                        // PS4 natural pebbled cobblestone (Aiedo / Motavia reference)
                        const int cx = (x % 5) - 2, cy = ((y + (x / 5) * 2) % 5) - 2;
                        const bool mortar = (cx * cx + cy * cy >= 5);
                        const bool hi = (cx + cy < 0) && !mortar;
                        const bool warmPebble = (((x / 5) + (y / 5)) & 1) == 0;
                        col = mortar ? Rgba8{64, 52, 44, 255} : (hi ? Rgba8{184, 166, 150, 255} : (warmPebble ? Rgba8{148, 128, 114, 255} : Rgba8{122, 108, 102, 255}));
                    } else if (style == algol::core::GraphicStyle::PS1Remake || style == algol::core::GraphicStyle::PS2Remake) {
                        // Generation:1/2 smooth airbrushed futuristic gray plaza (no inner grid lines!)
                        col = lerpC(Rgba8{154, 164, 170, 255}, Rgba8{134, 144, 152, 255}, x + y, 30);
                    } else if (style == algol::core::GraphicStyle::Classic) {
                        // Classic HD-2D sunlit stone/earth pathway
                        const int row = y / 8;
                        const int bx = (x + row * 4) % 8;
                        const bool seam = (y % 8 == 0) || (bx == 0);
                        const bool hi = (y % 8 == 1) || (bx == 1);
                        col = seam ? Rgba8{58, 44, 38, 255} : (hi ? Rgba8{192, 150, 106, 255} : Rgba8{152, 114, 78, 255});
                    }
                } else if (mat == Mat::Foliage || mat == Mat::WarmBuilding || mat == Mat::Water || mat == Mat::CityWall || mat == Mat::Sprite || mat == Mat::Generic) {
                    const bool isGreen = (orig.g > orig.r + 35 && orig.g > orig.b + 35);
                    const bool isWarm = (orig.r > orig.b + 40 && orig.r > 80);
                    const bool isBlue = (orig.b > orig.r + 35 && orig.b > 80);
                    const bool isGray = (orig.r >= 70 && orig.g >= 70 && orig.b >= 70 && std::abs(int(orig.r) - int(orig.b)) <= 95 && std::abs(int(orig.r) - int(orig.g)) <= 45);
                    const bool edgeT = (y > 0) && (idx16[(y - 1) * 16 + x] != ci);
                    const bool edgeL = (x > 0) && (idx16[y * 16 + (x - 1)] != ci);
                    const bool edgeB = (y < 15) && (idx16[(y + 1) * 16 + x] != ci);
                    const bool edgeR = (x < 15) && (idx16[y * 16 + (x + 1)] != ci);

                    if (isGreen) {
                        // In Foliage (trees/bushes), (0,255,0) is the sunlit crown; in caves/buildings/other, (0,255,0) is background grass (alpha=128 sentinel -> sampleGrass64!)
                        const bool isPureBgGrass = (mat != Mat::Foliage) && (orig.r == 0 && orig.g == 255 && orig.b == 0);
                        if (isPureBgGrass) {
                            col = Rgba8{24, 84, 38, 128};
                        } else {
                            const bool isDarkG = (orig.g < 140);
                            const bool isBrightG = (orig.g >= 220 || orig.r >= 60);
                            if (style == algol::core::GraphicStyle::PS2) {
                                col = isDarkG ? Rgba8{12, 46, 22, 255} : (isBrightG ? Rgba8{46, 128, 62, 255} : Rgba8{24, 84, 38, 255});
                            } else if (style == algol::core::GraphicStyle::PS4) {
                                col = isDarkG ? Rgba8{18, 56, 22, 255} : (isBrightG ? Rgba8{72, 138, 52, 255} : Rgba8{38, 96, 36, 255});
                            } else if (style == algol::core::GraphicStyle::PS1Remake || style == algol::core::GraphicStyle::PS2Remake) {
                                col = isDarkG ? Rgba8{22, 68, 34, 255} : (isBrightG ? Rgba8{82, 152, 74, 255} : Rgba8{44, 108, 50, 255});
                            } else if (style == algol::core::GraphicStyle::Classic) {
                                col = isDarkG ? Rgba8{18, 54, 32, 255} : (isBrightG ? Rgba8{74, 138, 56, 255} : Rgba8{36, 92, 44, 255});
                            }
                        }
                    } else if (mat == Mat::Foliage && !isGreen && (isWarm || (orig.r >= 140 && orig.g >= 70 && orig.b <= 180 && orig.r > orig.b + 35))) {
                        // Tree trunk / wood bark inside Foliage tiles (never recolor as building!)
                        col = (orig.g >= 140) ? Rgba8{148, 98, 52, 255} : Rgba8{96, 56, 26, 255};
                    } else if (isWarm && !isSprite) {
                        const bool isHi = (orig.g >= 170);
                        if (!isTownScene) {
                            // Overworld / Caves / Beaches: ALWAYS keep natural warm sand, earth & cave rock (never cyan!)
                            const bool isYellowSand = (orig.r >= 200 && orig.g >= 150);
                            if (style == algol::core::GraphicStyle::PS2) {
                                col = isYellowSand ? Rgba8{212, 146, 66, 255} : (isHi ? Rgba8{176, 102, 42, 255} : Rgba8{116, 62, 26, 255});
                            } else if (style == algol::core::GraphicStyle::PS4) {
                                col = isYellowSand ? Rgba8{222, 198, 148, 255} : (isHi ? Rgba8{182, 142, 92, 255} : Rgba8{118, 84, 52, 255});
                            } else if (style == algol::core::GraphicStyle::PS1Remake || style == algol::core::GraphicStyle::PS2Remake) {
                                col = isYellowSand ? Rgba8{216, 186, 124, 255} : (isHi ? Rgba8{168, 128, 82, 255} : Rgba8{108, 78, 48, 255});
                            } else {
                                col = isYellowSand ? Rgba8{232, 192, 118, 255} : (isHi ? Rgba8{184, 124, 68, 255} : Rgba8{118, 72, 40, 255});
                            }
                        } else if (style == algol::core::GraphicStyle::PS2) {
                            // PS2 smooth metallic cyan-teal sci-fi domes with vertical specular sheen
                            const bool sheen = (x >= 4 && x <= 7) || isHi;
                            col = sheen ? Rgba8{118, 232, 244, 255} : lerpC(Rgba8{44, 178, 204, 255}, Rgba8{18, 114, 144, 255}, y, 15);
                        } else if (style == algol::core::GraphicStyle::PS4) {
                            // PS4 warm Motavian sandstone/limestone domes with subtle staggered seams
                            const int row = y / 6;
                            const int bx = (x + (row & 1) * 4) % 8;
                            const bool mortar = (y % 6 == 0) || (bx == 0);
                            col = mortar ? Rgba8{148, 118, 82, 255} : (isHi ? Rgba8{236, 214, 170, 255} : Rgba8{204, 174, 126, 255});
                        } else if (style == algol::core::GraphicStyle::PS1Remake) {
                            // Generation:1 smooth 24-bit airbrushed mint-teal & silver sci-fi domes
                            col = lerpC(Rgba8{192, 246, 214, 255}, Rgba8{68, 166, 126, 255}, (x + y * 2) + (isHi ? 0 : 12), 56);
                        } else if (style == algol::core::GraphicStyle::PS2Remake) {
                            // Generation:2 smooth 24-bit airbrushed cool-azure & silver sci-fi domes
                            col = lerpC(Rgba8{200, 230, 252, 255}, Rgba8{66, 128, 196, 255}, (x + y * 2) + (isHi ? 0 : 12), 56);
                        } else if (style == algol::core::GraphicStyle::Classic) {
                            col = lerpC(Rgba8{246, 192, 98, 255}, Rgba8{192, 94, 44, 255}, (y * 2 + x) + (isHi ? 0 : 12), 56);
                        }
                    } else if (isBlue && !isSprite) {
                        if (mat != Mat::Water && cntGray >= 12) {
                            // Blue-gray shadow on domes/walls/guard trim: render as cool dark stone/metal shadow, not bright water blue
                            if (style == algol::core::GraphicStyle::PS2) col = Rgba8{28, 72, 92, 255};
                            else if (style == algol::core::GraphicStyle::PS4) col = Rgba8{96, 82, 68, 255};
                            else if (style == algol::core::GraphicStyle::PS1Remake) col = Rgba8{62, 102, 94, 255};
                            else if (style == algol::core::GraphicStyle::PS2Remake) col = Rgba8{58, 90, 128, 255};
                            else if (style == algol::core::GraphicStyle::Classic) col = Rgba8{88, 66, 52, 255};
                        } else {
                            if (style == algol::core::GraphicStyle::PS2) col = Rgba8{32, 112, 196, 255};
                            else if (style == algol::core::GraphicStyle::PS4) col = Rgba8{40, 116, 176, 255};
                            else if (style == algol::core::GraphicStyle::PS1Remake || style == algol::core::GraphicStyle::PS2Remake) col = Rgba8{56, 164, 228, 255};
                            else if (style == algol::core::GraphicStyle::Classic) col = Rgba8{28, 132, 156, 255};
                        }
                    } else if (isGray && !isSprite) {
                        const bool isHi = (orig.r >= 220);
                        const bool isMid = (orig.r >= 130);
                        if (style == algol::core::GraphicStyle::PS2) {
                            col = isHi ? Rgba8{192, 232, 242, 255} : (isMid ? Rgba8{116, 172, 194, 255} : Rgba8{62, 108, 132, 255});
                        } else if (style == algol::core::GraphicStyle::PS4) {
                            col = isHi ? Rgba8{226, 206, 172, 255} : (isMid ? Rgba8{180, 156, 120, 255} : Rgba8{126, 104, 78, 255});
                        } else if (style == algol::core::GraphicStyle::PS1Remake) {
                            col = isHi ? Rgba8{198, 232, 214, 255} : (isMid ? Rgba8{136, 184, 166, 255} : Rgba8{88, 132, 120, 255});
                        } else if (style == algol::core::GraphicStyle::PS2Remake) {
                            col = isHi ? Rgba8{204, 226, 246, 255} : (isMid ? Rgba8{132, 168, 204, 255} : Rgba8{84, 116, 152, 255});
                        } else if (style == algol::core::GraphicStyle::Classic) {
                            col = isHi ? Rgba8{236, 204, 158, 255} : (isMid ? Rgba8{184, 140, 96, 255} : Rgba8{124, 90, 62, 255});
                        }
                    } else if (isSprite) {
                        const bool isOutline = (orig.r < 24 && orig.g < 24 && orig.b < 24);
                        const bool isMagenta = (orig.r >= 180 && orig.b >= 180 && orig.g < 100);
                        if (isOutline) {
                            if (style == algol::core::GraphicStyle::PS2) col = Rgba8{20, 26, 48, 255};
                            else if (style == algol::core::GraphicStyle::PS4) col = Rgba8{44, 30, 24, 255};
                            else if (style == algol::core::GraphicStyle::PS1Remake || style == algol::core::GraphicStyle::PS2Remake) col = Rgba8{36, 42, 64, 255};
                            else if (style == algol::core::GraphicStyle::Classic) col = Rgba8{42, 28, 24, 255};
                        } else if (isMagenta) {
                            // Soften 8-bit neon magenta dress/armor into 16-bit/24-bit rose-coral or periwinkle
                            if (style == algol::core::GraphicStyle::PS2) col = Rgba8{204, 88, 152, 255};
                            else if (style == algol::core::GraphicStyle::PS4) col = Rgba8{216, 108, 118, 255};
                            else if (style == algol::core::GraphicStyle::PS1Remake || style == algol::core::GraphicStyle::PS2Remake) col = Rgba8{218, 118, 158, 255};
                            else if (style == algol::core::GraphicStyle::Classic) col = Rgba8{224, 116, 128, 255};
                        } else if (style == algol::core::GraphicStyle::PS2) {
                            col = Rgba8{
                                static_cast<uint8_t>(std::clamp(static_cast<int>(orig.r) * 82 / 100 + 22, 0, 255)),
                                static_cast<uint8_t>(std::clamp(static_cast<int>(orig.g) * 84 / 100 + 24, 0, 255)),
                                static_cast<uint8_t>(std::clamp(static_cast<int>(orig.b) * 96 / 100 + 28, 0, 255)),
                                255
                            };
                        } else if (style == algol::core::GraphicStyle::PS4) {
                            col = Rgba8{
                                static_cast<uint8_t>(std::clamp(static_cast<int>(orig.r) * 92 / 100 + 24, 0, 255)),
                                static_cast<uint8_t>(std::clamp(static_cast<int>(orig.g) * 86 / 100 + 20, 0, 255)),
                                static_cast<uint8_t>(std::clamp(static_cast<int>(orig.b) * 80 / 100 + 16, 0, 255)),
                                255
                            };
                        } else if (style == algol::core::GraphicStyle::PS1Remake || style == algol::core::GraphicStyle::PS2Remake) {
                            col = Rgba8{
                                static_cast<uint8_t>(std::clamp(static_cast<int>(orig.r) * 88 / 100 + 30, 0, 255)),
                                static_cast<uint8_t>(std::clamp(static_cast<int>(orig.g) * 90 / 100 + 30, 0, 255)),
                                static_cast<uint8_t>(std::clamp(static_cast<int>(orig.b) * 94 / 100 + 32, 0, 255)),
                                255
                            };
                        } else if (style == algol::core::GraphicStyle::Classic) {
                            col = Rgba8{
                                static_cast<uint8_t>(std::clamp(static_cast<int>(orig.r) * 94 / 100 + 20, 0, 255)),
                                static_cast<uint8_t>(std::clamp(static_cast<int>(orig.g) * 88 / 100 + 16, 0, 255)),
                                static_cast<uint8_t>(std::clamp(static_cast<int>(orig.b) * 82 / 100 + 14, 0, 255)),
                                255
                            };
                        }
                    }

                    if (!isGreen && (mat == Mat::WarmBuilding || mat == Mat::CityWall || isSprite) && (edgeT || edgeL)) {
                        col.r = static_cast<uint8_t>(std::min(255, static_cast<int>(col.r) + (isSprite ? 30 : 22)));
                        col.g = static_cast<uint8_t>(std::min(255, static_cast<int>(col.g) + (isSprite ? 28 : 20)));
                        col.b = static_cast<uint8_t>(std::min(255, static_cast<int>(col.b) + (isSprite ? 22 : 16)));
                    } else if (!isGreen && (mat == Mat::WarmBuilding || mat == Mat::CityWall || isSprite) && (edgeB || edgeR)) {
                        col.r = static_cast<uint8_t>(std::max(0, static_cast<int>(col.r) - (isSprite ? 32 : 24)));
                        col.g = static_cast<uint8_t>(std::max(0, static_cast<int>(col.g) - (isSprite ? 30 : 22)));
                        col.b = static_cast<uint8_t>(std::max(0, static_cast<int>(col.b) - (isSprite ? 22 : 16)));
                    }
                }
                out.pixels[y * 16 + x] = col;
            }
        }
        return out;
    }

    enum class SceneKind : uint8_t { Town = 0, Overworld = 1, Dungeon3D = 2, Battle = 3, TitleOrMenu = 4 };

    // Applies 16x16 (2x HD) tile & sprite asset replacements from TileAssetPack + dynamic VRAM cache over a 2x StyledFrame
    static void applyTileAssetOverrides(
        const SmsVdp& vdp,
        const StylePack& pack,
        algol::core::GraphicStyle style,
        uint32_t hdW,
        uint32_t hdH,
        std::vector<Rgba8>& pixels,
        SceneKind scene = SceneKind::Town
    ) noexcept {
        const TileAssetPack& assets = pack.tileAssets;
        if (style == algol::core::GraphicStyle::Original || style == algol::core::GraphicStyle::PS1) return;
        if (scene == SceneKind::TitleOrMenu) return; // Keep Title Screen & full-screen menus 100% clean
        if (hdH != SmsVdp::kHeight * 2u || hdW < SmsVdp::kWidth * 2u) return;
        const bool displayOn = (vdp.regs[1] & 0x40u) != 0u;
        if (!displayOn) return;

        // Compute live CRAM brightness (0..255) so screen fade-ins and fade-outs stay smooth
        int maxCramLum = 0;
        for (int ci = 0; ci < 32; ++ci) {
            const Rgba8 c = SmsVdp::decodeSmsColor(vdp.cram[ci] & 0x3Fu);
            const int lum = (static_cast<int>(c.r) + static_cast<int>(c.g) + static_cast<int>(c.b)) / 3;
            if (lum > maxCramLum) maxCramLum = lum;
        }
        if (maxCramLum <= 16) return; // Faded to black
        const int fade256 = std::min(256, (maxCramLum * 256) / 170);

        auto resolveAssetPixel = [&](const TileAsset16* ov, const Rgba8& tex, bool isSprite, bool pal1) noexcept -> Rgba8 {
            if (tex.a == 0u) return Rgba8{0, 0, 0, 0};
            if ((ov->flags & 0x04u) == 0u) {
                if (fade256 >= 255) return tex;
                return Rgba8{
                    static_cast<uint8_t>((static_cast<int>(tex.r) * fade256) >> 8),
                    static_cast<uint8_t>((static_cast<int>(tex.g) * fade256) >> 8),
                    static_cast<uint8_t>((static_cast<int>(tex.b) * fade256) >> 8),
                    tex.a
                };
            }
            const uint8_t ci = tex.r & 0x0Fu;
            if (isSprite && ci == 0u) return Rgba8{0, 0, 0, 0};
            const uint8_t smsColor = vdp.cram[(isSprite || pal1 ? 16u : 0u) + ci] & 0x3Fu;
            Rgba8 base = pack.loaded
                ? (isSprite ? pack.sprLut[smsColor] : pack.bgLut[smsColor])
                : SmsVdp::decodeSmsColor(smsColor);
            if (smsColor != 0u) {
                const int shade = static_cast<int>(tex.g) - 128;
                const int warm = static_cast<int>(tex.b) - 128;
                base.r = static_cast<uint8_t>(std::clamp(static_cast<int>(base.r) + shade + warm, 0, 255));
                base.g = static_cast<uint8_t>(std::clamp(static_cast<int>(base.g) + shade + (warm / 2), 0, 255));
                base.b = static_cast<uint8_t>(std::clamp(static_cast<int>(base.b) + shade - (warm / 2), 0, 255));
            }
            base.a = 255;
            return base;
        };

        uint64_t cramHash = 14695981039346656037ULL;
        for (uint32_t ci = 0; ci < 32u; ++ci) {
            cramHash ^= static_cast<uint64_t>(vdp.cram[ci] & 0x3Fu);
            cramHash *= 1099511628211ULL;
        }
        static std::array<std::unordered_map<uint64_t, TileAsset16>, 7> dynamicCache{};
        static std::array<uint64_t, 7> dynamicCacheCram{};
        const size_t cacheStyleIdx = std::min<size_t>(static_cast<size_t>(style), 6u);
        auto& styleCache = dynamicCache[cacheStyleIdx];
        if (dynamicCacheCram[cacheStyleIdx] != cramHash) {
            styleCache.clear();
            dynamicCacheCram[cacheStyleIdx] = cramHash;
        }

        const bool isTownScene = (scene == SceneKind::Town);
        const TileAsset16* tileMapBg0[512]{};
        const TileAsset16* tileMapBg1[512]{};
        const TileAsset16* tileMapSpr[512]{};
        bool anyOverride = false;
        for (uint32_t t = 0; t < 512u; ++t) {
            const uint8_t* td = &vdp.vram[(t * 32u) & 0x3FFFu];
            const uint64_t h = TileAssetPack::hashSmsTile32(td);
            const bool tileAllowUi = (scene != SceneKind::Town) || (t < 112u);
            auto getOrSynth = [&](bool isSpr, bool pal1) -> const TileAsset16* {
                const uint64_t key = h ^ (isSpr ? 0x9E3779B97F4A7C15ULL : (pal1 ? 0x517CC1B727220A95ULL : 0ULL))
                                       ^ (isTownScene ? 0xA5A5A5A5A5A5A5A5ULL : 0ULL)
                                       ^ (tileAllowUi ? 0x3C3C3C3C3C3C3C3CULL : 0ULL);
                auto it = styleCache.find(key);
                if (it == styleCache.end()) {
                    it = styleCache.emplace(key, synthesizeDynamicTile16(td, vdp.cram.data(), style, isSpr, pal1, false, isTownScene, tileAllowUi)).first;
                }
                return (it->second.flags == 0x04u) ? nullptr : &it->second;
            };
            tileMapBg0[t] = getOrSynth(false, false);
            tileMapBg1[t] = getOrSynth(false, true);
            tileMapSpr[t] = getOrSynth(true, true);
            anyOverride = true;
        }
        (void)assets;
        if (!anyOverride) return;

        const uint32_t sidePad = (hdW - SmsVdp::kWidth * 2u) / 2u;
        const uint16_t nameTableBase = static_cast<uint16_t>((vdp.regs[2] & 0x0Eu) << 10);
        const uint8_t scrollX = vdp.regs[8];
        const uint8_t scrollY = vdp.regs[9];
        const bool maskCol0 = (vdp.regs[0] & 0x20u) != 0u;
        const bool lockTopRows = (vdp.regs[0] & 0x40u) != 0u;
        const bool lockRightCols = (vdp.regs[0] & 0x80u) != 0u;

        // Cached RGBA8 style sprites from assets/style_buildings/<style>_{house,dome,tree,shop,church}.rgba
        static std::array<std::vector<Rgba8>, 7> bldgSprites{}, domeSprites{}, treeSprites{}, shopSprites{}, churchSprites{};
        static std::array<bool, 7> bldgLoaded{};
        const size_t stIdx = std::min<size_t>(static_cast<size_t>(style), 6u);
        if (!bldgLoaded[stIdx]) {
            bldgLoaded[stIdx] = true;
            const char* slug = nullptr;
            if (style == algol::core::GraphicStyle::PS2) slug = "ps2";
            else if (style == algol::core::GraphicStyle::PS4) slug = "ps4";
            else if (style == algol::core::GraphicStyle::PS1Remake) slug = "ps1_remake";
            else if (style == algol::core::GraphicStyle::PS2Remake) slug = "ps2_remake";
            else if (style == algol::core::GraphicStyle::Classic) slug = "classic";
            auto loadRgbaFile = [&](const std::string& fname, size_t dim, std::vector<Rgba8>& dst, bool stripGreenHalo) {
                for (const auto& baseDir : { std::filesystem::path("assets/style_buildings"), std::filesystem::path("../assets/style_buildings"), std::filesystem::path("../../assets/style_buildings") }) {
                    const auto p = baseDir / fname;
                    if (std::filesystem::exists(p)) {
                        std::ifstream f(p, std::ios::binary);
                        std::vector<uint8_t> raw(dim * dim * 4u);
                        if (f.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()))) {
                            dst.resize(dim * dim);
                            for (size_t i = 0; i < dim * dim; ++i) {
                                dst[i] = Rgba8{raw[i * 4 + 0], raw[i * 4 + 1], raw[i * 4 + 2], raw[i * 4 + 3]};
                            }
                            if (stripGreenHalo) {
                                // Only strip green chroma-key halo connected to transparent/outer edges (never interior dome/house shading!)
                                auto isHaloGreen = [](const Rgba8& px) noexcept -> bool {
                                    return px.a == 0u || (px.g > px.r + 12u && px.g > px.b + 12u);
                                };
                                std::vector<uint8_t> visited(dim * dim, 0u);
                                std::vector<size_t> q;
                                q.reserve(dim * dim);
                                for (size_t y = 0; y < dim; ++y) {
                                    for (size_t x = 0; x < dim; ++x) {
                                        const size_t idx = y * dim + x;
                                        const bool onEdge = (x == 0u || y == 0u || x + 1u == dim || y + 1u == dim);
                                        if ((dst[idx].a == 0u || onEdge) && isHaloGreen(dst[idx])) {
                                            visited[idx] = 1u;
                                            q.push_back(idx);
                                        }
                                    }
                                }
                                for (size_t qi = 0; qi < q.size(); ++qi) {
                                    const size_t cur = q[qi];
                                    dst[cur].a = 0u;
                                    const size_t cx = cur % dim, cy = cur / dim;
                                    const size_t nbrs[4] = {
                                        (cx > 0u) ? cur - 1u : cur,
                                        (cx + 1u < dim) ? cur + 1u : cur,
                                        (cy > 0u) ? cur - dim : cur,
                                        (cy + 1u < dim) ? cur + dim : cur
                                    };
                                    for (size_t nb : nbrs) {
                                        if (!visited[nb] && isHaloGreen(dst[nb])) {
                                            visited[nb] = 1u;
                                            q.push_back(nb);
                                        }
                                    }
                                }
                                // Tight-crop to opaque bounding box and anchor flush to bottom edge (zero floating gap!)
                                size_t minX = dim, maxX = 0, minY = dim, maxY = 0;
                                for (size_t y = 0; y < dim; ++y) {
                                    for (size_t x = 0; x < dim; ++x) {
                                        if (dst[y * dim + x].a > 20u) {
                                            if (x < minX) minX = x;
                                            if (x > maxX) maxX = x;
                                            if (y < minY) minY = y;
                                            if (y > maxY) maxY = y;
                                        }
                                    }
                                }
                                if (minX < maxX && minY < maxY && (minX > 0 || maxX + 1 < dim || minY > 0 || maxY + 1 < dim)) {
                                    const size_t bw = maxX - minX + 1u;
                                    const size_t bh = maxY - minY + 1u;
                                    std::vector<Rgba8> cropped(dim * dim, Rgba8{0, 0, 0, 0});
                                    for (size_t y = 0; y < dim; ++y) {
                                        const size_t sy = minY + (y * bh) / dim;
                                        for (size_t x = 0; x < dim; ++x) {
                                            const size_t sx = minX + (x * bw) / dim;
                                            cropped[y * dim + x] = dst[sy * dim + sx];
                                        }
                                    }
                                    dst.swap(cropped);
                                }
                            }
                        }
                        break;
                    }
                }
            };
            if (slug) {
                loadRgbaFile(std::string(slug) + "_house.rgba", 64u, bldgSprites[stIdx], true);
                loadRgbaFile(std::string(slug) + "_dome.rgba", 64u, domeSprites[stIdx], true);
                loadRgbaFile(std::string(slug) + "_tree.rgba", 32u, treeSprites[stIdx], false);
                loadRgbaFile(std::string(slug) + "_shop.rgba", 64u, shopSprites[stIdx], true);
                loadRgbaFile(std::string(slug) + "_church.rgba", 64u, churchSprites[stIdx], true);
            }
        }
        const auto& houseSprite64 = bldgSprites[stIdx];
        const auto& domeSprite64 = domeSprites[stIdx];
        const auto& treeSprite32 = treeSprites[stIdx];
        const auto& shopSprite64 = shopSprites[stIdx];
        const auto& churchSprite64 = churchSprites[stIdx];

        // Scan 32x28 nametable for:
        // 1) Masonry neighbor validation (preserves EXIT/arch outlines without cobblestone leaks)
        // 2) Full 4x4 house (type=1), 4x4 gray dome (type=2), and 2x2 tree (type=3) footprints
        uint8_t isMasonry[28][32]{};
        uint8_t masonryValid[28][32]{};
        uint8_t isBldg[28][32]{}, isDome[28][32]{}, isTreeBase[28][32]{};
        uint8_t isBlueFac[28][32]{}, isShopSign[28][32]{};
        uint8_t isUiTile[28][32]{}, inUiBox[28][32]{};
        uint8_t bldgType[28][32]{}, bldgLx[28][32]{}, bldgLy[28][32]{}, bldgW[28][32]{}, bldgH[28][32]{};
        uint32_t uiTileCount = 0u;
        for (uint32_t ty = 0; ty < 28u; ++ty) {
            for (uint32_t tx = 0; tx < 32u; ++tx) {
                const uint16_t ea = static_cast<uint16_t>((nameTableBase + (ty * 32u + tx) * 2u) & 0x3FFFu);
                const uint16_t e = static_cast<uint16_t>(vdp.vram[ea] | (vdp.vram[(ea + 1u) & 0x3FFFu] << 8));
                const bool p1 = (e & 0x0800u) != 0u;
                const TileAsset16* ov = p1 ? tileMapBg1[e & 0x01FFu] : tileMapBg0[e & 0x01FFu];
                if (!ov) continue;
                if (ov->flags == 0x03u) { isUiTile[ty][tx] = 1u; uiTileCount++; }
                if ((ov->flags & 0x10u) != 0u) isBldg[ty][tx] = 1u;
                if ((ov->flags & 0x20u) != 0u) isMasonry[ty][tx] = 1u;
                if ((ov->flags & 0x40u) != 0u) isDome[ty][tx] = 1u;
                if ((ov->flags & 0x80u) != 0u) isTreeBase[ty][tx] = 1u;
                if (isTownScene && (ov->flags & (0x08u | 0x20u)) == 0u) {
                    // Inspect live VRAM tile for blue-accented SHOP / Church facilities (never masonry or grass)
                    const uint8_t* td = &vdp.vram[((e & 0x01FFu) * 32u) & 0x3FFFu];
                    int cb = 0, cw = 0, cg = 0;
                    const uint8_t pb = p1 ? 16u : 0u;
                    for (int row = 0; row < 8; ++row) {
                        const uint8_t b0 = td[row * 4], b1 = td[row * 4 + 1], b2 = td[row * 4 + 2], b3 = td[row * 4 + 3];
                        for (int col = 0; col < 8; ++col) {
                            const int bit = 7 - col;
                            const uint8_t ci = static_cast<uint8_t>(((b0 >> bit) & 1u) | (((b1 >> bit) & 1u) << 1) | (((b2 >> bit) & 1u) << 2) | (((b3 >> bit) & 1u) << 3));
                            const Rgba8 c = SmsVdp::decodeSmsColor(vdp.cram[pb + ci] & 0x3Fu);
                            if (c.b > c.r + 35 && c.b > 80) cb++;
                            else if (c.r >= 210 && c.g >= 210 && c.b >= 210) cw++;
                            else if (c.g > c.r + 35 && c.g > c.b + 35) cg++;
                        }
                    }
                    if (cb >= 6 && cg <= 46) isBlueFac[ty][tx] = 1u;
                    if (cw >= 8 && cb >= 2 && cg <= 20) isShopSign[ty][tx] = 1u;
                }
            }
        }
        const bool isBattleOrMenu = (scene == SceneKind::Battle) || (scene == SceneKind::TitleOrMenu) || (uiTileCount >= 18u);
        if (isBattleOrMenu) {
            for (uint32_t ty = 0; ty < 28u; ++ty) {
                for (uint32_t tx = 0; tx < 32u; ++tx) {
                    if (isUiTile[ty][tx]) { inUiBox[ty][tx] = 1u; continue; }
                    bool hasL = false, hasR = false, hasT = false, hasB = false;
                    for (int d = 1; d <= 12; ++d) {
                        if (static_cast<int>(tx) - d >= 0 && isUiTile[ty][tx - d]) hasL = true;
                        if (static_cast<int>(tx) + d < 32 && isUiTile[ty][tx + d]) hasR = true;
                        if (static_cast<int>(ty) - d >= 0 && isUiTile[ty - d][tx]) hasT = true;
                        if (static_cast<int>(ty) + d < 28 && isUiTile[ty + d][tx]) hasB = true;
                    }
                    if (hasL && hasR && hasT && hasB) inUiBox[ty][tx] = 1u;
                }
            }
        }
        for (uint32_t ty = 0; ty < 28u; ++ty) {
            for (uint32_t tx = 0; tx < 32u; ++tx) {
                if (!isMasonry[ty][tx]) continue;
                const uint32_t n = isMasonry[ty][(tx + 1u) & 31u] + isMasonry[ty][(tx + 31u) & 31u] +
                                   isMasonry[(ty + 1u) % 28u][tx] + isMasonry[(ty + 27u) % 28u][tx];
                masonryValid[ty][tx] = (n >= 2u) ? 1u : 0u;
            }
        }
        const bool allowBuildings = (scene == SceneKind::Town) && !isBattleOrMenu;
        const bool allowTrees = (scene == SceneKind::Town || scene == SceneKind::Overworld) && !isBattleOrMenu;
        const bool allowMasonry = (scene == SceneKind::Town) && !isBattleOrMenu;
        if (allowBuildings && !houseSprite64.empty()) {
            for (uint32_t ty = 0; ty < 28u; ++ty) {
                for (uint32_t tx = 0; tx < 32u; ++tx) {
                    if (!isBldg[ty][tx] || bldgW[ty][tx] != 0u) continue;
                    const uint32_t prevX = (tx + 31u) & 31u;
                    const uint32_t prevY = (ty + 27u) % 28u;
                    if (isBldg[ty][prevX] || isBldg[prevY][tx]) continue;
                    uint32_t w = 1u;
                    while (w < 4u && isBldg[ty][(tx + w) & 31u]) w++;
                    uint32_t h = 1u;
                    while (h < 4u && isBldg[(ty + h) % 28u][tx]) h++;
                    if (w >= 3u && h >= 3u) {
                        uint32_t startY = ty;
                        if (h == 3u && (isBldg[prevY][(tx + 1u) & 31u] || isBldg[prevY][(tx + 2u) & 31u])) {
                            startY = prevY;
                            h = 4u;
                        }
                        for (uint32_t dy = 0; dy < h; ++dy) {
                            for (uint32_t dx = 0; dx < w; ++dx) {
                                const uint32_t ny = (startY + dy) % 28u;
                                const uint32_t nx = (tx + dx) & 31u;
                                bldgType[ny][nx] = 1u;
                                bldgLx[ny][nx] = static_cast<uint8_t>(dx);
                                bldgLy[ny][nx] = static_cast<uint8_t>(dy);
                                bldgW[ny][nx] = static_cast<uint8_t>(w);
                                bldgH[ny][nx] = static_cast<uint8_t>(h);
                            }
                        }
                    }
                }
            }
        }
        if (allowBuildings && !domeSprite64.empty()) {
            for (uint32_t ty = 0; ty < 28u; ++ty) {
                for (uint32_t tx = 0; tx < 32u; ++tx) {
                    auto domeOrCenter = [&](uint32_t y, uint32_t x) noexcept -> bool {
                        return isDome[y][x] != 0u || (isMasonry[y][x] != 0u && masonryValid[y][x] == 0u);
                    };
                    if (bldgW[ty][tx] != 0u) continue;
                    const uint32_t prevX = (tx + 31u) & 31u;
                    const uint32_t prevY = (ty + 27u) % 28u;
                    const bool isTopLeftCorner = !isDome[ty][tx] && isDome[ty][(tx + 1u) & 31u] && isDome[(ty + 1u) % 28u][tx];
                    if (!isDome[ty][tx] && !isTopLeftCorner) continue;
                    if (isDome[ty][prevX] || isDome[prevY][tx]) continue;
                    uint32_t w = 1u;
                    while (w < 4u && domeOrCenter(ty, (tx + w) & 31u)) w++;
                    uint32_t h = 1u;
                    while (h < 4u && domeOrCenter((ty + h) % 28u, tx)) h++;
                    if (isTopLeftCorner) {
                        uint32_t w2 = 1u;
                        while (w2 < 4u && domeOrCenter((ty + 1u) % 28u, (tx + w2) & 31u)) w2++;
                        uint32_t h2 = 1u;
                        while (h2 < 4u && domeOrCenter((ty + h2) % 28u, (tx + 1u) & 31u)) h2++;
                        w = std::max(w, w2);
                        h = std::max(h, h2);
                    }
                    if (w < 3u || h < 3u) continue;
                    uint32_t startY = ty;
                    if (h == 3u && (domeOrCenter(prevY, (tx + 1u) & 31u) || domeOrCenter(prevY, (tx + 2u) & 31u))) {
                        startY = prevY;
                        h = 4u;
                    }
                    for (uint32_t dy = 0; dy < h; ++dy) {
                        for (uint32_t dx = 0; dx < w; ++dx) {
                            const uint32_t ny = (startY + dy) % 28u;
                            const uint32_t nx = (tx + dx) & 31u;
                            bldgType[ny][nx] = 2u;
                            bldgLx[ny][nx] = static_cast<uint8_t>(dx);
                            bldgLy[ny][nx] = static_cast<uint8_t>(dy);
                            bldgW[ny][nx] = static_cast<uint8_t>(w);
                            bldgH[ny][nx] = static_cast<uint8_t>(h);
                        }
                    }
                }
            }
        }
        if (allowBuildings && (!shopSprite64.empty() || !churchSprite64.empty())) {
            for (uint32_t ty = 0; ty < 28u; ++ty) {
                for (uint32_t tx = 0; tx < 32u; ++tx) {
                    if (bldgW[ty][tx] != 0u) continue;
                    const uint32_t prevX = (tx + 31u) & 31u;
                    const uint32_t prevY = (ty + 27u) % 28u;
                    const bool isTopLeftCorner = !isBlueFac[ty][tx] && isBlueFac[ty][(tx + 1u) & 31u] && isBlueFac[(ty + 1u) % 28u][tx];
                    if (!isBlueFac[ty][tx] && !isTopLeftCorner) continue;
                    if (isBlueFac[ty][prevX] || isBlueFac[prevY][tx]) continue;
                    // Never match the blue doorway underneath an EXIT arch (EXIT has warm arch tiles directly above!)
                    if (isBldg[prevY][tx] || isBldg[prevY][(tx + 1u) & 31u] || isBldg[prevY][(tx + 2u) & 31u] ||
                        isBldg[ty][tx] || isBldg[ty][(tx + 1u) & 31u] || isBldg[ty][(tx + 2u) & 31u]) continue;
                    uint32_t topBlue = 0u, totalBlue = 0u, signCnt = 0u;
                    bool overlap = false;
                    uint32_t fullBlueRows = 0u;
                    for (uint32_t dy = 0; dy < 4u && !overlap; ++dy) {
                        uint32_t rowBlue = 0u;
                        for (uint32_t dx = 0; dx < 4u; ++dx) {
                            const uint32_t ny = (ty + dy) % 28u;
                            const uint32_t nx = (tx + dx) & 31u;
                            if (bldgW[ny][nx] != 0u || isMasonry[ny][nx] != 0u) { overlap = true; break; }
                            if (isBlueFac[ny][nx]) { totalBlue++; rowBlue++; if (dy < 2u) topBlue++; }
                            if (isShopSign[ny][nx]) signCnt++;
                        }
                        if (rowBlue >= 2u) fullBlueRows++;
                    }
                    // SHOP & Church span all 4 rows with blue tiles (EXIT only has 2 doorway rows and never wraps onto the top city wall!)
                    if (overlap || topBlue < 4u || totalBlue < 10u || fullBlueRows < 4u) continue;
                    const uint8_t fType = (signCnt >= 2u && !shopSprite64.empty()) ? 4u : (!churchSprite64.empty() ? 5u : 4u);
                    for (uint32_t dy = 0; dy < 4u; ++dy) {
                        for (uint32_t dx = 0; dx < 4u; ++dx) {
                            const uint32_t ny = (ty + dy) % 28u;
                            const uint32_t nx = (tx + dx) & 31u;
                            bldgType[ny][nx] = fType;
                            bldgLx[ny][nx] = static_cast<uint8_t>(dx);
                            bldgLy[ny][nx] = static_cast<uint8_t>(dy);
                            bldgW[ny][nx] = 4u;
                            bldgH[ny][nx] = 4u;
                        }
                    }
                }
            }
        }
        if (allowTrees && !treeSprite32.empty()) {
            for (uint32_t ty = 1; ty < 28u; ++ty) {
                for (uint32_t tx = 0; tx < 32u; ++tx) {
                    const uint32_t nx1 = (tx + 1u) & 31u;
                    if (!isTreeBase[ty][tx] || !isTreeBase[ty][nx1]) continue;
                    if (bldgW[ty][tx] != 0u || bldgW[ty][nx1] != 0u) continue;
                    if (bldgW[ty - 1u][tx] != 0u || bldgW[ty - 1u][nx1] != 0u) continue;
                    for (uint32_t dy = 0; dy < 2u; ++dy) {
                        for (uint32_t dx = 0; dx < 2u; ++dx) {
                            const uint32_t ny = ty - 1u + dy;
                            const uint32_t nx = (tx + dx) & 31u;
                            bldgType[ny][nx] = 3u;
                            bldgLx[ny][nx] = static_cast<uint8_t>(dx);
                            bldgLy[ny][nx] = static_cast<uint8_t>(dy);
                            bldgW[ny][nx] = 2u;
                            bldgH[ny][nx] = 2u;
                        }
                    }
                    tx++; // Advance by 2 so adjacent trees pair cleanly without stranding
                }
            }
        }

        auto sampleGrass64 = [&](uint32_t gx, uint32_t gy) noexcept -> Rgba8 {
            const uint32_t wx = gx & 63u;
            const uint32_t wy = gy & 63u;
            const uint32_t h = static_cast<uint32_t>(((wx * 2654435761u) ^ (wy * 2246822519u) ^ ((wx >> 1) * 3266489917u))) & 0xFFu;
            Rgba8 gc{};
            if (style == algol::core::GraphicStyle::PS2) {
                const bool cluster = (((wx + wy * 2u) % 7u) < 2u) && (((wx ^ wy) & 1u) == 0u);
                const bool darkSoil = (h > 195u) || (((wx * 3u + wy) % 11u == 0u) && ((wy & 1u) == 0u));
                gc = darkSoil ? Rgba8{8, 34, 10, 255} : (cluster ? Rgba8{40, 128, 38, 255} : Rgba8{18, 76, 22, 255});
            } else if (style == algol::core::GraphicStyle::PS4) {
                const uint32_t cell = ((wx / 4u) * 7u + (wy / 4u) * 13u) & 7u;
                const uint32_t lx = wx & 3u, ly = wy & 3u;
                const bool bladeHi = (cell < 3u && lx == ly && ly < 3u);
                const bool bladeShad = (cell >= 5u && lx + ly == 3u);
                gc = bladeHi ? Rgba8{78, 166, 46, 255} : (bladeShad ? Rgba8{20, 74, 18, 255} : ((h < 40u) ? Rgba8{54, 138, 36, 255} : Rgba8{36, 112, 26, 255}));
            } else if (style == algol::core::GraphicStyle::PS1Remake || style == algol::core::GraphicStyle::PS2Remake) {
                const int wave = static_cast<int>(((wx * 3u + wy * 5u) & 31u)) - 16;
                const int patch = (h < 96u) ? 6 : ((h > 190u) ? -6 : 0);
                const int delta = wave / 3 + patch;
                gc = Rgba8{
                    static_cast<uint8_t>(std::clamp(52 + delta, 0, 255)),
                    static_cast<uint8_t>(std::clamp(138 + delta, 0, 255)),
                    static_cast<uint8_t>(std::clamp(56 + delta / 2, 0, 255)),
                    255
                };
            } else {
                const bool bladeTip = ((wx + wy * 2u) % 9u == 0u) && (h < 140u);
                const bool trough = ((wx * 2u + wy) % 13u == 0u) && (h > 120u);
                gc = bladeTip ? Rgba8{64, 172, 92, 255} : (trough ? Rgba8{16, 74, 48, 255} : Rgba8{32, 122, 68, 255});
            }
            if (fade256 < 255) {
                gc.r = static_cast<uint8_t>((gc.r * fade256) >> 8);
                gc.g = static_cast<uint8_t>((gc.g * fade256) >> 8);
                gc.b = static_cast<uint8_t>((gc.b * fade256) >> 8);
            }
            return gc;
        };

        // 1. Background 16x16 (2x) tile overrides (including clean maskCol0 left border)
        const uint8_t bdColor = vdp.cram[(16u + (vdp.regs[7] & 0x0Fu)) & 0x1Fu] & 0x3Fu;
        const Rgba8 bdMapped = pack.loaded ? pack.bgLut[bdColor] : SmsVdp::decodeSmsColor(bdColor);
        const Rgba8 bdFinal = (bdColor == 0u || fade256 >= 255) ? bdMapped : Rgba8{
            static_cast<uint8_t>((static_cast<int>(bdMapped.r) * fade256) >> 8),
            static_cast<uint8_t>((static_cast<int>(bdMapped.g) * fade256) >> 8),
            static_cast<uint8_t>((static_cast<int>(bdMapped.b) * fade256) >> 8),
            255
        };
        for (uint32_t py = 0; py < SmsVdp::kHeight; ++py) {
            const uint32_t effScrollX = (lockTopRows && py < 16u) ? 0u : scrollX;
            const size_t dstRow0 = static_cast<size_t>(py * 2u) * hdW;
            const size_t dstRow1 = static_cast<size_t>(py * 2u + 1u) * hdW;
            for (uint32_t px = 0; px < SmsVdp::kWidth; ++px) {
                // Only mask col 0 in 4:3; in 16:9 (sidePad > 0), never draw a bright-green bar down the screen!
                if (maskCol0 && sidePad == 0u && px < 8u) {
                    const size_t dx = sidePad + static_cast<size_t>(px) * 2u;
                    const bool isGreenBd = !isBattleOrMenu && (bdFinal.g >= bdFinal.r) && (bdFinal.g >= bdFinal.b) && (bdFinal.g > 40u);
                    if (isGreenBd && static_cast<uint8_t>(style) >= 2u) {
                        const uint32_t gx = px * 2u;
                        const uint32_t gy = py * 2u;
                        pixels[dstRow0 + dx] = sampleGrass64(gx, gy);
                        pixels[dstRow0 + dx + 1u] = sampleGrass64(gx + 1u, gy);
                        pixels[dstRow1 + dx] = sampleGrass64(gx, gy + 1u);
                        pixels[dstRow1 + dx + 1u] = sampleGrass64(gx + 1u, gy + 1u);
                    } else {
                        pixels[dstRow0 + dx] = bdFinal;
                        pixels[dstRow0 + dx + 1u] = bdFinal;
                        pixels[dstRow1 + dx] = bdFinal;
                        pixels[dstRow1 + dx + 1u] = bdFinal;
                    }
                    continue;
                }
                const uint32_t effScrollY = (lockRightCols && px >= 192u) ? 0u : scrollY;
                const uint32_t sy = (py + effScrollY) % 224u;
                const uint32_t sx = (px - effScrollX) & 0xFFu;
                const uint32_t ntY = sy >> 3;
                const uint32_t ntX = sx >> 3;
                const uint16_t entryAddr = static_cast<uint16_t>((nameTableBase + (ntY * 32u + ntX) * 2u) & 0x3FFFu);
                const uint16_t entry = static_cast<uint16_t>(vdp.vram[entryAddr] | (vdp.vram[(entryAddr + 1u) & 0x3FFFu] << 8));
                const bool pal1 = (entry & 0x0800u) != 0u;
                const TileAsset16* ov = pal1 ? tileMapBg1[entry & 0x01FFu] : tileMapBg0[entry & 0x01FFu];
                if (!ov) continue;

                const bool hFlip = (entry & 0x0200u) != 0u;
                const bool vFlip = (entry & 0x0400u) != 0u;
                const uint32_t fy = vFlip ? (7u - (sy & 7u)) : (sy & 7u);
                const uint32_t fx = hFlip ? (7u - (sx & 7u)) : (sx & 7u);
                const uint32_t oy0 = fy * 2u;
                const uint32_t ox0 = fx * 2u;
                const size_t dx = sidePad + static_cast<size_t>(px) * 2u;
                if (isBattleOrMenu && ov->flags != 0x03u) {
                    // Cohesive, sober per-style color grading for Battle / Overworld-Menu backdrops (never photo-negative!)
                    const uint16_t tid = entry & 0x01FFu;
                    const uint16_t ta = static_cast<uint16_t>((tid * 32u + fy * 4u) & 0x3FFFu);
                    const uint32_t bit = 7u - fx;
                    const uint8_t ci = static_cast<uint8_t>(
                        ((vdp.vram[ta] >> bit) & 1u) | (((vdp.vram[(ta + 1u) & 0x3FFFu] >> bit) & 1u) << 1) |
                        (((vdp.vram[(ta + 2u) & 0x3FFFu] >> bit) & 1u) << 2) | (((vdp.vram[(ta + 3u) & 0x3FFFu] >> bit) & 1u) << 3));
                    Rgba8 rawC = SmsVdp::decodeSmsColor(vdp.cram[(pal1 ? 16u : 0u) + ci] & 0x3Fu);
                    if (rawC.r < 24 && rawC.g < 24 && rawC.b < 24 && inUiBox[ntY][ntX]) {
                        rawC = Rgba8{18, 52, 156, 255};
                    } else if (rawC.r + rawC.g + rawC.b > 24) {
                        const bool isSky = (rawC.b > rawC.r + 40 && rawC.b > rawC.g + 20);
                        const bool isMeadow = (rawC.g > rawC.r + 25 && rawC.g > rawC.b + 25);
                        if (style == algol::core::GraphicStyle::PS2) {
                            if (isSky) rawC = Rgba8{24, 52, 138, 255};
                            else if (isMeadow) rawC = Rgba8{static_cast<uint8_t>(rawC.r * 2 / 5), static_cast<uint8_t>(std::clamp(int(rawC.g) * 65 / 100, 18, 128)), static_cast<uint8_t>(rawC.b * 2 / 5 + 10), 255};
                            else rawC = Rgba8{static_cast<uint8_t>(rawC.r * 72 / 100), static_cast<uint8_t>(rawC.g * 68 / 100), static_cast<uint8_t>(std::min(255, int(rawC.b) * 75 / 100 + 12)), 255};
                        } else if (style == algol::core::GraphicStyle::PS4) {
                            if (isSky) rawC = Rgba8{44, 96, 172, 255};
                            else if (isMeadow) rawC = Rgba8{static_cast<uint8_t>(rawC.r * 55 / 100), static_cast<uint8_t>(std::clamp(int(rawC.g) * 75 / 100, 24, 154)), static_cast<uint8_t>(rawC.b * 45 / 100 + 8), 255};
                            else rawC = Rgba8{static_cast<uint8_t>(rawC.r * 84 / 100), static_cast<uint8_t>(rawC.g * 78 / 100), static_cast<uint8_t>(rawC.b * 72 / 100), 255};
                        } else if (style == algol::core::GraphicStyle::PS1Remake || style == algol::core::GraphicStyle::PS2Remake) {
                            if (isSky) rawC = Rgba8{62, 124, 196, 255};
                            else if (isMeadow) rawC = Rgba8{static_cast<uint8_t>(rawC.r * 55 / 100 + 12), static_cast<uint8_t>(std::clamp(int(rawC.g) * 78 / 100, 28, 152)), static_cast<uint8_t>(rawC.b * 55 / 100 + 18), 255};
                            else rawC = Rgba8{static_cast<uint8_t>(rawC.r * 86 / 100), static_cast<uint8_t>(rawC.g * 82 / 100), static_cast<uint8_t>(rawC.b * 78 / 100), 255};
                        } else if (style == algol::core::GraphicStyle::Classic) {
                            if (isSky) rawC = Rgba8{32, 82, 158, 255};
                            else if (isMeadow) rawC = Rgba8{static_cast<uint8_t>(rawC.r * 45 / 100), static_cast<uint8_t>(std::clamp(int(rawC.g) * 76 / 100, 22, 150)), static_cast<uint8_t>(rawC.b * 55 / 100 + 20), 255};
                            else rawC = Rgba8{static_cast<uint8_t>(rawC.r * 82 / 100), static_cast<uint8_t>(rawC.g * 78 / 100), static_cast<uint8_t>(rawC.b * 74 / 100), 255};
                        }
                    }
                    pixels[dstRow0 + dx] = rawC;
                    pixels[dstRow0 + dx + 1u] = rawC;
                    pixels[dstRow1 + dx] = rawC;
                    pixels[dstRow1 + dx + 1u] = rawC;
                    continue;
                }
                Rgba8 c00 = resolveAssetPixel(ov, ov->pixels[oy0 * 16u + ox0], false, pal1);
                Rgba8 c10 = resolveAssetPixel(ov, ov->pixels[oy0 * 16u + ox0 + (hFlip ? 0u : 1u)], false, pal1);
                Rgba8 c01 = resolveAssetPixel(ov, ov->pixels[(oy0 + (vFlip ? 0u : 1u)) * 16u + ox0], false, pal1);
                Rgba8 c11 = resolveAssetPixel(ov, ov->pixels[(oy0 + (vFlip ? 0u : 1u)) * 16u + ox0 + (hFlip ? 0u : 1u)], false, pal1);
                // Replace pure background-grass sentinel (a == 128) on caves/landmarks with seamless world-space turf!
                if (!isBattleOrMenu) {
                    const uint32_t gx0 = ntX * 16u + (sx & 7u) * 2u;
                    const uint32_t gy0 = ntY * 16u + (sy & 7u) * 2u;
                    if (c00.a == 128u) c00 = sampleGrass64(gx0, gy0);
                    if (c10.a == 128u) c10 = sampleGrass64(gx0 + 1u, gy0);
                    if (c01.a == 128u) c01 = sampleGrass64(gx0, gy0 + 1u);
                    if (c11.a == 128u) c11 = sampleGrass64(gx0 + 1u, gy0 + 1u);
                }
                // Seamless 64x64 world-space style-native turf texture (eliminates 16x16 repetition & flat grass)
                if (!isBattleOrMenu && (ov->flags & 0x08u) != 0u) {
                    const uint32_t gx0 = ntX * 16u + (sx & 7u) * 2u;
                    const uint32_t gy0 = ntY * 16u + (sy & 7u) * 2u;
                    c00 = sampleGrass64(gx0, gy0);
                    c10 = sampleGrass64(gx0 + 1u, gy0);
                    c01 = sampleGrass64(gx0, gy0 + 1u);
                    c11 = sampleGrass64(gx0 + 1u, gy0 + 1u);
                } else if (!isBattleOrMenu && scene == SceneKind::Overworld && bldgType[ntY][ntX] == 0u && (ov->flags & (0x04u | 0x08u | 0x10u | 0x20u | 0x40u | 0x80u)) == 0u) {
                    // Seamless 64x64 world-space Water & Sand textures (matching PS2/PS4/Gen1/Gen2/Classic references)
                    const uint32_t gx0 = ntX * 16u + (sx & 7u) * 2u;
                    const uint32_t gy0 = ntY * 16u + (sy & 7u) * 2u;
                    auto applyWaterOrSand = [&](uint32_t gx, uint32_t gy, Rgba8& dst) noexcept {
                        const uint32_t wx = gx & 63u, wy = gy & 63u;
                        const uint32_t h = static_cast<uint32_t>(((wx * 2654435761u) ^ (wy * 2246822519u))) & 0xFFu;
                        const bool isWaterPx = (dst.r < 75 && dst.b > dst.r + 40 && dst.b > dst.g + 20);
                        const bool isSandPx = (scene == SceneKind::Overworld) && (dst.r > dst.b + 35 && dst.g >= 65 && dst.g <= 215);
                        if (isWaterPx) {
                            Rgba8 wc = dst;
                            if (style == algol::core::GraphicStyle::PS2) {
                                const bool caustic = (((wx / 3u + wy / 2u) % 5u == 0u) && ((wx + wy) & 1u) == 0u) || (h < 28u);
                                wc = caustic ? Rgba8{40, 68, 200, 255} : ((h > 180u) ? Rgba8{8, 12, 92, 255} : Rgba8{20, 36, 148, 255});
                            } else if (style == algol::core::GraphicStyle::PS4) {
                                const bool ripple = ((wx + wy * 2u) % 6u == 0u) || (h < 32u);
                                wc = ripple ? Rgba8{116, 140, 178, 255} : ((h > 175u) ? Rgba8{24, 40, 80, 255} : Rgba8{52, 76, 124, 255});
                            } else if (style == algol::core::GraphicStyle::PS1Remake || style == algol::core::GraphicStyle::PS2Remake) {
                                const int wave = static_cast<int>(((wx * 2u + wy * 4u) & 31u)) - 16;
                                wc = Rgba8{
                                    static_cast<uint8_t>(std::clamp(38 + wave / 2, 0, 255)),
                                    static_cast<uint8_t>(std::clamp(108 + wave, 0, 255)),
                                    static_cast<uint8_t>(std::clamp(104 + wave, 0, 255)),
                                    255
                                };
                            } else if (style == algol::core::GraphicStyle::Classic) {
                                const bool glint = ((wx + wy * 3u) % 11u == 0u) && (h < 90u);
                                wc = glint ? Rgba8{88, 192, 212, 255} : ((h > 185u) ? Rgba8{16, 62, 108, 255} : Rgba8{26, 98, 148, 255});
                            }
                            dst = (fade256 >= 255) ? wc : Rgba8{
                                static_cast<uint8_t>((wc.r * fade256) >> 8),
                                static_cast<uint8_t>((wc.g * fade256) >> 8),
                                static_cast<uint8_t>((wc.b * fade256) >> 8), 255
                            };
                        } else if (isSandPx) {
                            Rgba8 sc = dst;
                            if (style == algol::core::GraphicStyle::PS2) {
                                const bool ripple = ((wx + wy * 2u) % 9u == 0u) && (h < 130u);
                                sc = ripple ? Rgba8{218, 178, 112, 255} : ((h > 205u) ? Rgba8{162, 118, 62, 255} : Rgba8{196, 152, 86, 255});
                            } else if (style == algol::core::GraphicStyle::PS4) {
                                sc = (h < 42u) ? Rgba8{220, 196, 150, 255} : ((h > 200u) ? Rgba8{124, 92, 58, 255} : Rgba8{180, 148, 100, 255});
                            } else if (style == algol::core::GraphicStyle::PS1Remake || style == algol::core::GraphicStyle::PS2Remake) {
                                const int dune = static_cast<int>(((wx * 3u + wy * 2u) & 31u)) - 16;
                                sc = Rgba8{
                                    static_cast<uint8_t>(std::clamp(206 + dune / 2, 0, 255)),
                                    static_cast<uint8_t>(std::clamp(174 + dune / 2, 0, 255)),
                                    static_cast<uint8_t>(std::clamp(110 + dune / 3, 0, 255)),
                                    255
                                };
                            } else if (style == algol::core::GraphicStyle::Classic) {
                                const bool ripple = ((wx + wy * 2u) % 8u == 0u);
                                sc = ripple ? Rgba8{228, 188, 114, 255} : Rgba8{192, 148, 84, 255};
                            }
                            dst = (fade256 >= 255) ? sc : Rgba8{
                                static_cast<uint8_t>((sc.r * fade256) >> 8),
                                static_cast<uint8_t>((sc.g * fade256) >> 8),
                                static_cast<uint8_t>((sc.b * fade256) >> 8), 255
                            };
                        }
                    };
                    applyWaterOrSand(gx0, gy0, c00);
                    applyWaterOrSand(gx0 + 1u, gy0, c10);
                    applyWaterOrSand(gx0, gy0 + 1u, c01);
                    applyWaterOrSand(gx0 + 1u, gy0 + 1u, c11);
                }
                // Prevent isolated 1-tile masonry leaks (or all masonry outside Town scenes) while preserving black outlines!
                if ((ov->flags & 0x20u) != 0u && (!allowMasonry || !masonryValid[ntY][ntX])) {
                    const uint16_t tid = entry & 0x01FFu;
                    const uint8_t* td = &vdp.vram[(tid * 32u) & 0x3FFFu];
                    const TileAsset16 gen = synthesizeDynamicTile16(td, vdp.cram.data(), style, false, pal1, true);
                    c00 = resolveAssetPixel(&gen, gen.pixels[oy0 * 16u + ox0], false, pal1);
                    c10 = resolveAssetPixel(&gen, gen.pixels[oy0 * 16u + ox0 + (hFlip ? 0u : 1u)], false, pal1);
                    c01 = resolveAssetPixel(&gen, gen.pixels[(oy0 + (vFlip ? 0u : 1u)) * 16u + ox0], false, pal1);
                    c11 = resolveAssetPixel(&gen, gen.pixels[(oy0 + (vFlip ? 0u : 1u)) * 16u + ox0 + (hFlip ? 0u : 1u)], false, pal1);
                }
                // Composite true style sprites: House (1), Gray Dome (2), Tree (3), Shop (4), Church (5)
                if (bldgType[ntY][ntX] != 0u) {
                    const uint8_t bt = bldgType[ntY][ntX];
                    const auto& spr = (bt == 1u) ? houseSprite64
                                    : ((bt == 2u) ? domeSprite64
                                    : ((bt == 4u) ? shopSprite64
                                    : ((bt == 5u) ? churchSprite64 : treeSprite32)));
                    const int sDim = (bt == 3u) ? 32 : 64;
                    if (!spr.empty()) {
                        const int bw = static_cast<int>(bldgW[ntY][ntX]) * 16;
                        const int bh = static_cast<int>(bldgH[ntY][ntX]) * 16;
                        const int u0 = static_cast<int>(bldgLx[ntY][ntX]) * 16 + static_cast<int>((sx & 7u) * 2u);
                        const int v0 = static_cast<int>(bldgLy[ntY][ntX]) * 16 + static_cast<int>((sy & 7u) * 2u);
                        const uint32_t gx0 = ntX * 16u + (sx & 7u) * 2u;
                        const uint32_t gy0 = ntY * 16u + (sy & 7u) * 2u;
                        auto blendFootprint = [&](int u, int v, uint32_t gx, uint32_t gy, Rgba8& dst) noexcept {
                            // Erase old 8-bit building/tree pixels completely and lay seamless underlying terrain underneath
                            // (uses grass in Palma/green towns; preserves Motavia sand or Dezoris ice when backdrop is non-green)
                            const bool greenTerrain = (bdFinal.g >= bdFinal.r && bdFinal.g >= bdFinal.b && bdFinal.g > 40u) ||
                                                      (dst.g > dst.r + 20 && dst.g > dst.b + 20);
                            if (greenTerrain) {
                                dst = sampleGrass64(gx, gy);
                            } else if (bt != 3u) {
                                dst = bdFinal;
                            }
                            const int su = std::clamp((u * sDim) / bw, 0, sDim - 1);
                            const int sv = std::clamp((v * sDim) / bh, 0, sDim - 1);
                            const Rgba8& sp = spr[static_cast<size_t>(sv) * static_cast<size_t>(sDim) + static_cast<size_t>(su)];
                            if (sp.a > 20u) {
                                const int a = sp.a;
                                const int ia = 255 - a;
                                Rgba8 blended{
                                    static_cast<uint8_t>((sp.r * a + dst.r * ia) / 255),
                                    static_cast<uint8_t>((sp.g * a + dst.g * ia) / 255),
                                    static_cast<uint8_t>((sp.b * a + dst.b * ia) / 255),
                                    255
                                };
                                if (fade256 < 255) {
                                    blended.r = static_cast<uint8_t>((blended.r * fade256) >> 8);
                                    blended.g = static_cast<uint8_t>((blended.g * fade256) >> 8);
                                    blended.b = static_cast<uint8_t>((blended.b * fade256) >> 8);
                                }
                                dst = blended;
                            }
                        };
                        blendFootprint(u0, v0, gx0, gy0, c00);
                        blendFootprint(u0 + 1, v0, gx0 + 1u, gy0, c10);
                        blendFootprint(u0, v0 + 1, gx0, gy0 + 1u, c01);
                        blendFootprint(u0 + 1, v0 + 1, gx0 + 1u, gy0 + 1u, c11);
                    }
                }
                if (c00.a > 0u) pixels[dstRow0 + dx] = c00;
                if (c10.a > 0u) pixels[dstRow0 + dx + 1u] = c10;
                if (c01.a > 0u) pixels[dstRow1 + dx] = c01;
                if (c11.a > 0u) pixels[dstRow1 + dx + 1u] = c11;
            }
        }

        // 1b. Style 16:9 widescreen side margins (outside center 512px) using exact tileMapBg + sampleGrass64 from wideEntriesBuf()
        const auto& weBuf = wideEntriesBuf();
        if (sidePad > 0u && !isBattleOrMenu && weBuf.size() == 342u * SmsVdp::kHeight) {
            for (uint32_t wy = 0; wy < SmsVdp::kHeight; ++wy) {
                const size_t dstRow0 = static_cast<size_t>(wy * 2u) * hdW;
                const size_t dstRow1 = static_cast<size_t>(wy * 2u + 1u) * hdW;
                for (uint32_t wx = 0; wx < 342u; ++wx) {
                    if (wx >= 43u && wx < 43u + SmsVdp::kWidth) continue;
                    const size_t dx = static_cast<size_t>(wx) * 2u;
                    const WideEntry& w = weBuf[static_cast<size_t>(wy) * 342u + wx];
                    if (w.entry == 0xFFFFu) {
                        const uint32_t gx0 = wx * 2u, gy0 = wy * 2u;
                        pixels[dstRow0 + dx] = sampleGrass64(gx0, gy0);
                        pixels[dstRow0 + dx + 1u] = sampleGrass64(gx0 + 1u, gy0);
                        pixels[dstRow1 + dx] = sampleGrass64(gx0, gy0 + 1u);
                        pixels[dstRow1 + dx + 1u] = sampleGrass64(gx0 + 1u, gy0 + 1u);
                        continue;
                    }
                    const bool pal1 = (w.entry & 0x0800u) != 0u;
                    const TileAsset16* ov = pal1 ? tileMapBg1[w.entry & 0x01FFu] : tileMapBg0[w.entry & 0x01FFu];
                    if (!ov) continue;
                    const bool hFlip = (w.entry & 0x0200u) != 0u;
                    const bool vFlip = (w.entry & 0x0400u) != 0u;
                    const uint32_t fy = vFlip ? (7u - w.subY) : w.subY;
                    const uint32_t fx = hFlip ? (7u - w.subX) : w.subX;
                    const uint32_t oy0 = fy * 2u;
                    const uint32_t ox0 = fx * 2u;
                    Rgba8 c00 = resolveAssetPixel(ov, ov->pixels[oy0 * 16u + ox0], false, pal1);
                    Rgba8 c10 = resolveAssetPixel(ov, ov->pixels[oy0 * 16u + ox0 + (hFlip ? 0u : 1u)], false, pal1);
                    Rgba8 c01 = resolveAssetPixel(ov, ov->pixels[(oy0 + (vFlip ? 0u : 1u)) * 16u + ox0], false, pal1);
                    Rgba8 c11 = resolveAssetPixel(ov, ov->pixels[(oy0 + (vFlip ? 0u : 1u)) * 16u + ox0 + (hFlip ? 0u : 1u)], false, pal1);
                    if ((ov->flags & 0x08u) != 0u) {
                        const uint32_t gx0 = wx * 2u, gy0 = wy * 2u;
                        c00 = sampleGrass64(gx0, gy0);
                        c10 = sampleGrass64(gx0 + 1u, gy0);
                        c01 = sampleGrass64(gx0, gy0 + 1u);
                        c11 = sampleGrass64(gx0 + 1u, gy0 + 1u);
                    }
                    if (c00.a > 0u) pixels[dstRow0 + dx] = c00;
                    if (c10.a > 0u) pixels[dstRow0 + dx + 1u] = c10;
                    if (c01.a > 0u) pixels[dstRow1 + dx] = c01;
                    if (c11.a > 0u) pixels[dstRow1 + dx + 1u] = c11;
                }
            }
        }

        // 2. Sprite 16x16 (2x) overrides
        const uint16_t satBase = static_cast<uint16_t>((vdp.regs[5] & 0x7Eu) << 7);
        const uint16_t sprPatternBase = (vdp.regs[6] & 0x04u) ? 256u : 0u;
        const uint32_t sprHeight = (vdp.regs[1] & 0x02u) ? 16u : 8u;
        const bool shiftX = (vdp.regs[0] & 0x08u) != 0u;

        for (uint32_t s = 0; s < 64u; ++s) {
            const uint8_t syRaw = vdp.vram[(satBase + s) & 0x3FFFu];
            if (syRaw == 0xD0u) break;
            const uint32_t yPos = (syRaw + 1u) & 0xFFu;
            int32_t xPos = static_cast<int32_t>(vdp.vram[(satBase + 128u + s * 2u) & 0x3FFFu]);
            if (shiftX) xPos -= 8;
            uint16_t tile = static_cast<uint16_t>(sprPatternBase + vdp.vram[(satBase + 128u + s * 2u + 1u) & 0x3FFFu]);
            if (sprHeight == 16u) tile &= static_cast<uint16_t>(~1u);

            for (uint32_t ry = 0; ry < sprHeight; ++ry) {
                const uint32_t py = (yPos + ry) & 0xFFu;
                if (py >= SmsVdp::kHeight) continue;
                const uint16_t rowTile = static_cast<uint16_t>(tile + (ry >= 8u ? 1u : 0u));
                const TileAsset16* ov = tileMapSpr[rowTile & 0x01FFu];
                if (!ov) continue;

                const uint32_t oy0 = (ry & 7u) * 2u;
                const size_t dstRow0 = static_cast<size_t>(py * 2u) * hdW;
                const size_t dstRow1 = static_cast<size_t>(py * 2u + 1u) * hdW;
                for (uint32_t rx = 0; rx < 8u; ++rx) {
                    const int32_t px = xPos + static_cast<int32_t>(rx);
                    if (px < 0 || px >= static_cast<int32_t>(SmsVdp::kWidth)) continue;
                    if (maskCol0 && px < 8) continue;
                    const uint32_t ox0 = rx * 2u;
                    const size_t dx = sidePad + static_cast<size_t>(px) * 2u;
                    const Rgba8 c00 = resolveAssetPixel(ov, ov->pixels[oy0 * 16u + ox0], true, true);
                    const Rgba8 c10 = resolveAssetPixel(ov, ov->pixels[oy0 * 16u + ox0 + 1u], true, true);
                    const Rgba8 c01 = resolveAssetPixel(ov, ov->pixels[(oy0 + 1u) * 16u + ox0], true, true);
                    const Rgba8 c11 = resolveAssetPixel(ov, ov->pixels[(oy0 + 1u) * 16u + ox0 + 1u], true, true);
                    if (c00.a > 0u) pixels[dstRow0 + dx] = c00;
                    if (c10.a > 0u) pixels[dstRow0 + dx + 1u] = c10;
                    if (c01.a > 0u) pixels[dstRow1 + dx] = c01;
                    if (c11.a > 0u) pixels[dstRow1 + dx + 1u] = c11;
                }
            }
        }
    }
};

} // namespace algol::graphics
