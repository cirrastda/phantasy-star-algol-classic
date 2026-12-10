#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>
#include "core/settings.hpp"
#include "graphics/style_pack.hpp"
#include "graphics/vdp_layers.hpp"

namespace algol::graphics {

enum class AlgolPlanet : uint8_t {
    Palma = 0,   // Warm emerald/golden sunlight
    Motavia = 1, // Arid amber/cyan sci-fi light
    Dezoris = 2  // Glacial blue directional light
};

struct PlanetaryLightingPreset {
    int32_t sunX, sunY, sunZ; // Fixed-point (256 = 1.0)
    int32_t ambR, ambG, ambB; // Fixed-point (256 = 1.0)
    int32_t sunR, sunG, sunB; // Fixed-point (256 = 1.0)
    int32_t bloomShift;
};

inline PlanetaryLightingPreset getPlanetPreset(AlgolPlanet planet) noexcept {
    switch (planet) {
        case AlgolPlanet::Motavia:
            return { 115, 140, 180, 96, 86, 82, 276, 236, 188, 1 };
        case AlgolPlanet::Dezoris:
            return { -90, 154, 184, 72, 96, 138, 200, 236, 290, 1 };
        case AlgolPlanet::Palma:
        default:
            return { 102, 154, 180, 76, 98, 112, 268, 246, 210, 1 };
    }
}

inline int32_t scanlineMul256(algol::core::ScanlinePreset preset) noexcept {
    switch (preset) {
        case algol::core::ScanlinePreset::Subtle:  return 216; // ~15% darken
        case algol::core::ScanlinePreset::Classic: return 172; // ~33% darken
        case algol::core::ScanlinePreset::Strong:  return 128; // ~50% darken
        case algol::core::ScanlinePreset::Off:
        default:                                   return 256;
    }
}

struct StyledFrame {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<Rgba8> pixels{};
};

// Fast 60-FPS CPU implementation of all 6 Graphic Styles + Scanlines + Sharpen
// Uses pure integer arithmetic and minimal allocations in the hot path.
class StylePipeline {
public:
    static inline uint8_t clampByte(int32_t v) noexcept {
        return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
    }

    static StyledFrame renderFrameHd(
        const VdpFrameLayers& layers,
        const algol::core::UserSettings& settings,
        AlgolPlanet planet = AlgolPlanet::Palma
    ) {
        const uint32_t w = layers.width;
        const uint32_t h = layers.height;
        if (w == 0 || h == 0 || layers.composited.size() != static_cast<size_t>(w) * h) {
            return { w, h, layers.composited };
        }

        const bool use2x = (
            settings.graphicStyle == algol::core::GraphicStyle::PS2 ||
            settings.graphicStyle == algol::core::GraphicStyle::PS4 ||
            settings.graphicStyle == algol::core::GraphicStyle::PS1Remake ||
            settings.graphicStyle == algol::core::GraphicStyle::PS2Remake ||
            settings.graphicStyle == algol::core::GraphicStyle::Classic
        );

        if (!use2x) {
            return { w, h, renderFrame(layers, settings, planet) };
        }

        // First compute 1x style-mapped base (zero blur)
        std::vector<Rgba8> base = layers.composited;
        const StylePack* pack = StylePackRegistry::instance().packFor(settings.graphicStyle);
        const bool hasLayers = (layers.planeA.size() == base.size() && layers.sprites.size() == base.size());

        switch (settings.graphicStyle) {
            case algol::core::GraphicStyle::PS2:
                applyPs2Style(base, layers, pack, hasLayers);
                break;
            case algol::core::GraphicStyle::PS4:
                applyPs4Style(base, w, h, layers, pack, hasLayers);
                break;
            case algol::core::GraphicStyle::PS1Remake:
            case algol::core::GraphicStyle::PS2Remake:
                applyPs2RemakeStyle(base, w, h, layers, pack, hasLayers);
                break;
            case algol::core::GraphicStyle::Classic:
                applyClassicSeaOfStars(layers, base, getPlanetPreset(planet));
                break;
            default:
                break;
        }

        // Crisp 2x edge-preserving Scale2x (EPX) upscale -> 512x384 (zero blur!)
        const uint32_t outW = w * 2u;
        const uint32_t outH = h * 2u;
        StyledFrame res{};
        res.width = outW;
        res.height = outH;
        res.pixels.resize(static_cast<size_t>(outW) * outH);
        upscaleScale2x(base, w, h, res.pixels, settings.graphicStyle, layers, hasLayers);

        if (settings.sharpen) {
            applySharpen(res.pixels, outW, outH);
        }
        const int32_t scanMul = scanlineMul256(settings.scanlines);
        if (scanMul < 256) {
            applyScanlines(res.pixels, outW, outH, scanMul);
        }
        return res;
    }

    static std::vector<Rgba8> renderFrame(
        const VdpFrameLayers& layers,
        const algol::core::UserSettings& settings,
        AlgolPlanet planet = AlgolPlanet::Palma
    ) {
        const uint32_t w = layers.width;
        const uint32_t h = layers.height;
        if (settings.graphicStyle == algol::core::GraphicStyle::Original &&
            !settings.sharpen &&
            settings.scanlines == algol::core::ScanlinePreset::Off) {
            return layers.composited;
        }

        std::vector<Rgba8> out = layers.composited;
        if (w == 0 || h == 0 || out.size() != static_cast<size_t>(w) * h) {
            return out;
        }

        // Pass 1: Layer-aware Style Pack + Graphic Style Transform (60-FPS integer pipeline)
        const StylePack* pack = StylePackRegistry::instance().packFor(settings.graphicStyle);
        const bool hasLayers = (layers.planeA.size() == out.size() && layers.sprites.size() == out.size());
        switch (settings.graphicStyle) {
            case algol::core::GraphicStyle::PS1:
                applyPs1Style(out, layers, pack, hasLayers);
                break;
            case algol::core::GraphicStyle::PS2:
                applyPs2Style(out, layers, pack, hasLayers);
                break;
            case algol::core::GraphicStyle::PS4:
                applyPs4Style(out, w, h, layers, pack, hasLayers);
                break;
            case algol::core::GraphicStyle::PS1Remake:
            case algol::core::GraphicStyle::PS2Remake:
                applyPs2RemakeStyle(out, w, h, layers, pack, hasLayers);
                break;
            case algol::core::GraphicStyle::Classic:
                applyClassicSeaOfStars(layers, out, getPlanetPreset(planet));
                break;
            case algol::core::GraphicStyle::Original:
            default:
                break;
        }

        // Pass 2: Independent Sharpen filter
        if (settings.sharpen) {
            applySharpen(out, w, h);
        }

        // Pass 3: Independent Scanlines filter
        const int32_t scanMul = scanlineMul256(settings.scanlines);
        if (scanMul < 256) {
            applyScanlines(out, w, h, scanMul);
        }

        return out;
    }

private:
    static inline uint8_t quantizeRgb222(int32_t v) noexcept {
        // Snap 0..255 to 0, 85, 170, 255
        if (v < 43) return 0;
        if (v < 128) return 85;
        if (v < 213) return 170;
        return 255;
    }

    static inline uint8_t quantizeRgb333(int32_t v) noexcept {
        // Snap 0..255 to 8 levels (Mega Drive 9-bit color)
        const int32_t q = std::clamp((v * 7 + 127) / 255, 0, 7);
        return static_cast<uint8_t>((q * 255) / 7);
    }

    static inline bool isSpritePixel(const VdpFrameLayers& layers, size_t idx) noexcept {
        const auto& sp = layers.sprites[idx];
        if (sp.a == 0u) return false;
        const auto& cp = layers.composited[idx];
        return cp.r == sp.r && cp.g == sp.g && cp.b == sp.b;
    }

    // 1. PS1 (8-bit Master System): Punchy high-contrast RGB222 palette
    static void applyPs1Style(
        std::vector<Rgba8>& pixels,
        const VdpFrameLayers& layers,
        const StylePack* pack,
        bool hasLayers
    ) noexcept {
        for (size_t i = 0; i < pixels.size(); ++i) {
            auto& p = pixels[i];
            if (pack && hasLayers) {
                p = isSpritePixel(layers, i) ? pack->mapSprite(p) : pack->mapBg(p);
                continue;
            }
            const int32_t luma = (p.r * 77 + p.g * 150 + p.b * 29) >> 8;
            const int32_t r = luma + (((static_cast<int32_t>(p.r) - luma) * 310) >> 8);
            const int32_t g = luma + (((static_cast<int32_t>(p.g) - luma) * 310) >> 8);
            const int32_t b = luma + (((static_cast<int32_t>(p.b) - luma) * 310) >> 8);
            p.r = quantizeRgb222(r);
            p.g = quantizeRgb222(g);
            p.b = quantizeRgb222(b);
        }
    }

    // 2. PS2 (Early 16-bit Mega Drive): Layer-aware cool steel-blue cities + crisp 16-bit sprites
    static void applyPs2Style(
        std::vector<Rgba8>& pixels,
        const VdpFrameLayers& layers,
        const StylePack* pack,
        bool hasLayers
    ) noexcept {
        for (size_t i = 0; i < pixels.size(); ++i) {
            auto& p = pixels[i];
            if (pack && hasLayers) {
                p = isSpritePixel(layers, i) ? pack->mapSprite(p) : pack->mapBg(p);
                continue;
            }
            const int32_t luma = (p.r * 77 + p.g * 150 + p.b * 29) >> 8;
            int32_t r = ((static_cast<int32_t>(p.r) * 168) >> 8) + ((luma * 20) >> 8) - 10;
            int32_t g = ((static_cast<int32_t>(p.g) * 212) >> 8) + ((luma * 24) >> 8);
            int32_t b = ((static_cast<int32_t>(p.b) * 256) >> 8) + ((luma * 44) >> 8) + 28;
            if (luma < 80) { r -= 16; g -= 8; b += 12; }
            p.r = quantizeRgb333(r);
            p.g = quantizeRgb333(g);
            p.b = quantizeRgb333(b);
        }
    }

    // 3. PS4 (Late 16-bit Mega Drive): Layer-aware warm sandstone/emerald cities + vibrant outlined sprites
    static void applyPs4Style(
        std::vector<Rgba8>& pixels,
        uint32_t w,
        uint32_t h,
        const VdpFrameLayers& layers,
        const StylePack* pack,
        bool hasLayers
    ) noexcept {
        thread_local std::vector<Rgba8> src;
        src = pixels;
        for (uint32_t y = 0; y < h; ++y) {
            const uint32_t yD = (y + 1 < h) ? (y + 1) : y;
            const size_t row = static_cast<size_t>(y) * w;
            const size_t rowD = static_cast<size_t>(yD) * w;
            for (uint32_t x = 0; x < w; ++x) {
                const uint32_t xR = (x + 1 < w) ? (x + 1) : x;
                const size_t idx = row + x;
                const auto& c = src[idx];
                const auto& cR = src[row + xR];
                const auto& cD = src[rowD + x];
                const int32_t luma = (c.r * 77 + c.g * 150 + c.b * 29) >> 8;
                const int32_t lR = (cR.r * 77 + cR.g * 150 + cR.b * 29) >> 8;
                const int32_t lD = (cD.r * 77 + cD.g * 150 + cD.b * 29) >> 8;
                const int32_t edge = std::abs(luma - lR) + std::abs(luma - lD);

                Rgba8 mapped = c;
                if (pack && hasLayers) {
                    mapped = isSpritePixel(layers, idx) ? pack->mapSprite(c) : pack->mapBg(c);
                } else {
                    const int32_t r = ((static_cast<int32_t>(c.r) * 288) >> 8) + 18;
                    const int32_t g = ((static_cast<int32_t>(c.g) * 244) >> 8) + 6;
                    const int32_t b = ((static_cast<int32_t>(c.b) * 204) >> 8) - 8;
                    mapped = { quantizeRgb333(r), quantizeRgb333(g), quantizeRgb333(b), 255 };
                }
                if (edge > 70) {
                    mapped.r = static_cast<uint8_t>((mapped.r * 3) >> 2);
                    mapped.g = static_cast<uint8_t>((mapped.g * 3) >> 2);
                    mapped.b = static_cast<uint8_t>((mapped.b * 3) >> 2);
                }
                pixels[idx] = mapped;
            }
        }
    }

    // 4. PS2 Remake (Sega Ages 2500 Generation:1/2): Crisp Generation:1/2 palette + cel-shaded sprite contrast (ZERO blur)
    static void applyPs2RemakeStyle(
        std::vector<Rgba8>& pixels,
        uint32_t w,
        uint32_t h,
        const VdpFrameLayers& layers,
        const StylePack* pack,
        bool hasLayers
    ) noexcept {
        for (uint32_t y = 0; y < h; ++y) {
            const size_t row = static_cast<size_t>(y) * w;
            for (uint32_t x = 0; x < w; ++x) {
                const size_t i = row + x;
                const auto& c = pixels[i];
                if (hasLayers && isSpritePixel(layers, i)) {
                    pixels[i] = pack ? pack->mapSprite(c) : c;
                    continue;
                }
                if (pack) {
                    pixels[i] = pack->mapBg(c);
                } else {
                    const int32_t mr = ((static_cast<int32_t>(c.r) * 218) >> 8) + 26;
                    const int32_t mg = ((static_cast<int32_t>(c.g) * 234) >> 8) + 28;
                    const int32_t mb = ((static_cast<int32_t>(c.b) * 256) >> 8) + 34;
                    pixels[i] = { clampByte(mr), clampByte(mg), clampByte(mb), 255 };
                }
            }
        }
    }

    static inline bool sameRgb(const Rgba8& a, const Rgba8& b) noexcept {
        return a.r == b.r && a.g == b.g && a.b == b.b;
    }

    // Crisp 2x edge-preserving Scale2x (EPX) upscaler + per-style 2x micro-detail (no blur)
    static void upscaleScale2x(
        const std::vector<Rgba8>& src,
        uint32_t w,
        uint32_t h,
        std::vector<Rgba8>& dst,
        algol::core::GraphicStyle style,
        const VdpFrameLayers& layers,
        bool hasLayers
    ) noexcept {
        const uint32_t outW = w * 2u;
        const bool isRemake = (style == algol::core::GraphicStyle::PS1Remake || style == algol::core::GraphicStyle::PS2Remake);
        const bool isMdStyle = (style == algol::core::GraphicStyle::PS2 || style == algol::core::GraphicStyle::PS4);

        for (uint32_t y = 0; y < h; ++y) {
            const uint32_t yU = (y > 0) ? (y - 1) : y;
            const uint32_t yD = (y + 1 < h) ? (y + 1) : y;
            const size_t row = static_cast<size_t>(y) * w;
            const size_t rowU = static_cast<size_t>(yU) * w;
            const size_t rowD = static_cast<size_t>(yD) * w;
            const size_t dstRow0 = static_cast<size_t>(y * 2u) * outW;
            const size_t dstRow1 = static_cast<size_t>(y * 2u + 1u) * outW;

            for (uint32_t x = 0; x < w; ++x) {
                const uint32_t xL = (x > 0) ? (x - 1) : x;
                const uint32_t xR = (x + 1 < w) ? (x + 1) : x;
                const size_t idx = row + x;

                const Rgba8 P = src[idx];
                const Rgba8 A = src[rowU + x];
                const Rgba8 B = src[row + xR];
                const Rgba8 C = src[row + xL];
                const Rgba8 D = src[rowD + x];

                Rgba8 e0 = P, e1 = P, e2 = P, e3 = P;
                if (!sameRgb(C, B) && !sameRgb(A, D)) {
                    e0 = sameRgb(C, A) ? C : P;
                    e1 = sameRgb(A, B) ? B : P;
                    e2 = sameRgb(C, D) ? C : P;
                    e3 = sameRgb(D, B) ? B : P;
                }

                // Crisp 16-bit / cel-shaded beveling on sprite silhouettes and tile edges at 2x (zero blur)
                if ((isRemake || isMdStyle) && hasLayers && isSpritePixel(layers, idx)) {
                    const bool sprL = isSpritePixel(layers, row + xL);
                    const bool sprU = isSpritePixel(layers, rowU + x);
                    const bool sprR = isSpritePixel(layers, row + xR);
                    const bool sprD = isSpritePixel(layers, rowD + x);
                    auto darken = [](Rgba8 c, int shift) noexcept {
                        c.r = static_cast<uint8_t>((c.r * shift) >> 3);
                        c.g = static_cast<uint8_t>((c.g * shift) >> 3);
                        c.b = static_cast<uint8_t>((c.b * shift) >> 3);
                        return c;
                    };
                    if (!sprL || !sprU) e0 = darken(e0, 5);
                    if (!sprR || !sprU) e1 = darken(e1, 5);
                    if (!sprL || !sprD) e2 = darken(e2, 5);
                    if (!sprR || !sprD) e3 = darken(e3, 5);
                    if (sprL && sprU && sprR && sprD && isRemake) {
                        e0.r = clampByte(static_cast<int32_t>(e0.r) + 10);
                        e0.g = clampByte(static_cast<int32_t>(e0.g) + 10);
                        e0.b = clampByte(static_cast<int32_t>(e0.b) + 10);
                    }
                } else {
                    if (!sameRgb(P, A)) {
                        e0.r = clampByte(static_cast<int32_t>(e0.r) + 10);
                        e0.g = clampByte(static_cast<int32_t>(e0.g) + 10);
                        e0.b = clampByte(static_cast<int32_t>(e0.b) + 10);
                        e1.r = clampByte(static_cast<int32_t>(e1.r) + 8);
                        e1.g = clampByte(static_cast<int32_t>(e1.g) + 8);
                    }
                    if (!sameRgb(P, D)) {
                        e2.r = clampByte(static_cast<int32_t>(e2.r) - 12);
                        e2.g = clampByte(static_cast<int32_t>(e2.g) - 12);
                        e2.b = clampByte(static_cast<int32_t>(e2.b) - 10);
                        e3.r = clampByte(static_cast<int32_t>(e3.r) - 14);
                        e3.g = clampByte(static_cast<int32_t>(e3.g) - 14);
                        e3.b = clampByte(static_cast<int32_t>(e3.b) - 12);
                    }
                    if ((isMdStyle || isRemake) && sameRgb(A, B) && sameRgb(C, D) && sameRgb(A, C)) {
                        e1.r = clampByte(static_cast<int32_t>(e1.r) + 5);
                        e1.g = clampByte(static_cast<int32_t>(e1.g) + 5);
                        e2.r = clampByte(static_cast<int32_t>(e2.r) - 4);
                        e2.b = clampByte(static_cast<int32_t>(e2.b) - 4);
                    }
                }

                const size_t dx = static_cast<size_t>(x) * 2u;
                dst[dstRow0 + dx]      = e0;
                dst[dstRow0 + dx + 1u] = e1;
                dst[dstRow1 + dx]      = e2;
                dst[dstRow1 + dx + 1u] = e3;
            }
        }
    }

    // 5. Classic (Sea of Stars HD-2D): Dramatic pixel-locked directional sunlight + deep teal shadows + bloom
    static void applyClassicSeaOfStars(
        const VdpFrameLayers& layers,
        std::vector<Rgba8>& out,
        const PlanetaryLightingPreset& preset
    ) noexcept {
        const uint32_t w = layers.width;
        const uint32_t h = layers.height;
        const auto& src = layers.composited;
        const auto& em = layers.emissiveMask;

        for (uint32_t y = 0; y < h; ++y) {
            const uint32_t yU = (y > 0) ? (y - 1) : y;
            const uint32_t yD = (y + 1 < h) ? (y + 1) : y;
            const size_t row = static_cast<size_t>(y) * w;
            const size_t rowU = static_cast<size_t>(yU) * w;
            const size_t rowD = static_cast<size_t>(yD) * w;

            for (uint32_t x = 0; x < w; ++x) {
                const uint32_t xL = (x > 0) ? (x - 1) : x;
                const uint32_t xR = (x + 1 < w) ? (x + 1) : x;
                const size_t idx = row + x;

                const auto& pL = src[row + xL];
                const auto& pR = src[row + xR];
                const auto& pU = src[rowU + x];
                const auto& pD = src[rowD + x];

                const int32_t cL = (pL.r * 77 + pL.g * 150 + pL.b * 29) >> 8;
                const int32_t cR = (pR.r * 77 + pR.g * 150 + pR.b * 29) >> 8;
                const int32_t cU = (pU.r * 77 + pU.g * 150 + pU.b * 29) >> 8;
                const int32_t cD = (pD.r * 77 + pD.g * 150 + pD.b * 29) >> 8;

                // Strong directional relief lighting
                const int32_t nx = (cL - cR) * 2;
                const int32_t ny = (cD - cU) * 2;
                const int32_t dot = (nx * preset.sunX + ny * preset.sunY + 128 * preset.sunZ) >> 8;
                const int32_t factor = std::clamp(88 + ((dot * 3) >> 2), 48, 300);

                // Warm rim & emissive bloom + deep teal shadow tint
                const int32_t emR = (idx < em.size()) ? (em[idx].r >> preset.bloomShift) : 0;
                const int32_t emG = (idx < em.size()) ? (em[idx].g >> preset.bloomShift) : 0;
                const int32_t emB = (idx < em.size()) ? (em[idx].b >> preset.bloomShift) : 0;

                const auto& c = src[idx];
                const int32_t mulR = preset.ambR + ((preset.sunR * factor) >> 8);
                const int32_t mulG = preset.ambG + ((preset.sunG * factor) >> 8);
                const int32_t mulB = preset.ambB + ((preset.sunB * factor) >> 8);

                int32_t r = ((static_cast<int32_t>(c.r) * mulR) >> 8) + emR;
                int32_t g = ((static_cast<int32_t>(c.g) * mulG) >> 8) + emG;
                int32_t b = ((static_cast<int32_t>(c.b) * mulB) >> 8) + emB;
                if (factor < 120) { r -= 12; g += 8; b += 22; } // Rich Sea of Stars teal shadows
                else if (factor > 200) { r += 18; g += 12; }   // Warm golden sunlit edge

                out[idx].r = clampByte(r);
                out[idx].g = clampByte(g);
                out[idx].b = clampByte(b);
            }
        }
    }

    static void applySharpen(std::vector<Rgba8>& pixels, uint32_t w, uint32_t h) {
        thread_local std::vector<Rgba8> copy;
        copy = pixels;
        for (uint32_t y = 1; y + 1 < h; ++y) {
            const size_t row = static_cast<size_t>(y) * w;
            for (uint32_t x = 1; x + 1 < w; ++x) {
                const size_t i = row + x;
                const auto& c = copy[i];
                const auto& n = copy[i - w];
                const auto& s = copy[i + w];
                const auto& l = copy[i - 1];
                const auto& r = copy[i + 1];

                const int32_t avgR = (n.r + s.r + l.r + r.r) >> 2;
                const int32_t avgG = (n.g + s.g + l.g + r.g) >> 2;
                const int32_t avgB = (n.b + s.b + l.b + r.b) >> 2;

                pixels[i].r = clampByte(c.r + ((static_cast<int32_t>(c.r) - avgR) >> 1));
                pixels[i].g = clampByte(c.g + ((static_cast<int32_t>(c.g) - avgG) >> 1));
                pixels[i].b = clampByte(c.b + ((static_cast<int32_t>(c.b) - avgB) >> 1));
            }
        }
    }

    static void applyScanlines(std::vector<Rgba8>& pixels, uint32_t w, uint32_t h, int32_t mul256) noexcept {
        for (uint32_t y = 1; y < h; y += 2) {
            const size_t row = static_cast<size_t>(y) * w;
            for (uint32_t x = 0; x < w; ++x) {
                auto& p = pixels[row + x];
                p.r = static_cast<uint8_t>((static_cast<int32_t>(p.r) * mul256) >> 8);
                p.g = static_cast<uint8_t>((static_cast<int32_t>(p.g) * mul256) >> 8);
                p.b = static_cast<uint8_t>((static_cast<int32_t>(p.b) * mul256) >> 8);
            }
        }
    }
};

} // namespace algol::graphics