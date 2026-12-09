#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "core/settings.hpp"
#include "graphics/vdp_layers.hpp"

namespace algol::graphics {

enum class AlgolPlanet : uint8_t {
    Palma = 0,   // Warm emerald/golden sunlight
    Motavia = 1, // Arid amber/cyan sci-fi light
    Dezoris = 2  // Glacial blue directional light
};

struct PlanetaryLightingPreset {
    float sunX, sunY, sunZ;
    float ambR, ambG, ambB;
    float sunR, sunG, sunB;
    float bloomStrength;
};

inline PlanetaryLightingPreset getPlanetPreset(AlgolPlanet planet) noexcept {
    switch (planet) {
        case AlgolPlanet::Motavia:
            return { 0.45f, 0.55f, 0.70f, 0.42f, 0.38f, 0.34f, 1.05f, 0.94f, 0.80f, 0.65f };
        case AlgolPlanet::Dezoris:
            return { -0.35f, 0.60f, 0.72f, 0.32f, 0.40f, 0.52f, 0.82f, 0.94f, 1.12f, 0.75f };
        case AlgolPlanet::Palma:
        default:
            return { 0.40f, 0.60f, 0.70f, 0.36f, 0.40f, 0.42f, 1.00f, 0.98f, 0.92f, 0.60f };
    }
}

inline float scanlineStrength(algol::core::ScanlinePreset preset) noexcept {
    switch (preset) {
        case algol::core::ScanlinePreset::Subtle:  return 0.15f;
        case algol::core::ScanlinePreset::Classic: return 0.30f;
        case algol::core::ScanlinePreset::Strong:  return 0.45f;
        case algol::core::ScanlinePreset::Off:
        default:                                   return 0.0f;
    }
}

// Reference CPU/Shader-parity implementation of all 6 Graphic Styles + Scanlines + Sharpen
// Used by GPU uniform builders and C++ golden-frame visual regression tests.
class StylePipeline {
public:
    static uint8_t clampU8(float v) noexcept {
        return static_cast<uint8_t>(std::clamp(std::round(v * 255.0f), 0.0f, 255.0f));
    }

    static std::vector<Rgba8> renderFrame(
        const VdpFrameLayers& layers,
        const algol::core::UserSettings& settings,
        AlgolPlanet planet = AlgolPlanet::Palma
    ) {
        const uint32_t w = layers.width;
        const uint32_t h = layers.height;
        std::vector<Rgba8> out = layers.composited;
        if (w == 0 || h == 0 || out.size() != static_cast<size_t>(w) * h) {
            return out;
        }

        // Pass 1: Graphic Style Transform
        if (settings.graphicStyle == algol::core::GraphicStyle::Classic) {
            applyClassicSeaOfStars(layers, out, getPlanetPreset(planet));
        } else if (settings.graphicStyle != algol::core::GraphicStyle::Original) {
            applyPaletteStyle(out, settings.graphicStyle);
        }

        // Pass 2: Independent Sharpen filter (CAS-inspired edge enhancement)
        if (settings.sharpen) {
            applySharpen(out, w, h, 0.35f);
        }

        // Pass 3: Independent Scanlines filter
        const float scan = scanlineStrength(settings.scanlines);
        if (scan > 0.001f) {
            applyScanlines(out, w, h, scan);
        }

        return out;
    }

private:
    static void applyPaletteStyle(std::vector<Rgba8>& pixels, algol::core::GraphicStyle style) {
        for (auto& p : pixels) {
            float r = p.r / 255.0f, g = p.g / 255.0f, b = p.b / 255.0f;
            if (style == algol::core::GraphicStyle::PS1) {
                // Master System RGB222 (64 colors)
                r = std::floor(r * 3.0f + 0.5f) / 3.0f;
                g = std::floor(g * 3.0f + 0.5f) / 3.0f;
                b = std::floor(b * 3.0f + 0.5f) / 3.0f;
            } else if (style == algol::core::GraphicStyle::PS2) {
                r = std::floor(std::clamp(r * 0.94f, 0.0f, 1.0f) * 7.0f + 0.5f) / 7.0f;
                g = std::floor(std::clamp(g * 0.98f, 0.0f, 1.0f) * 7.0f + 0.5f) / 7.0f;
                b = std::floor(std::clamp(b * 1.06f, 0.0f, 1.0f) * 7.0f + 0.5f) / 7.0f;
            } else if (style == algol::core::GraphicStyle::PS4) {
                r = std::floor(std::clamp(std::pow(r, 0.95f) * 1.04f, 0.0f, 1.0f) * 7.0f + 0.5f) / 7.0f;
                g = std::floor(std::clamp(std::pow(g, 0.95f) * 1.02f, 0.0f, 1.0f) * 7.0f + 0.5f) / 7.0f;
                b = std::floor(std::clamp(std::pow(b, 0.95f) * 0.98f, 0.0f, 1.0f) * 7.0f + 0.5f) / 7.0f;
            } else if (style == algol::core::GraphicStyle::PS2Remake) {
                const float luma = 0.299f * r + 0.587f * g + 0.114f * b;
                r = std::clamp(luma + (r - luma) * 1.15f, 0.0f, 1.0f);
                g = std::clamp(luma + (g - luma) * 1.15f, 0.0f, 1.0f);
                b = std::clamp(luma + (b - luma) * 1.15f, 0.0f, 1.0f);
            }
            p.r = clampU8(r); p.g = clampU8(g); p.b = clampU8(b);
        }
    }

    static float luma(const Rgba8& p) noexcept {
        return (0.299f * p.r + 0.587f * p.g + 0.114f * p.b) / 255.0f;
    }

    static void applyClassicSeaOfStars(
        const VdpFrameLayers& layers,
        std::vector<Rgba8>& out,
        const PlanetaryLightingPreset& preset
    ) {
        const uint32_t w = layers.width;
        const uint32_t h = layers.height;
        const auto& src = layers.composited;
        const auto& em = layers.emissiveMask;

        for (uint32_t y = 0; y < h; ++y) {
            for (uint32_t x = 0; x < w; ++x) {
                const size_t idx = static_cast<size_t>(y) * w + x;
                const float cL = luma(src[static_cast<size_t>(y) * w + (x > 0 ? x - 1 : x)]);
                const float cR = luma(src[static_cast<size_t>(y) * w + (x + 1 < w ? x + 1 : x)]);
                const float cU = luma(src[static_cast<size_t>(y > 0 ? y - 1 : y) * w + x]);
                const float cD = luma(src[static_cast<size_t>(y + 1 < h ? y + 1 : y) * w + x]);

                float nx = (cL - cR) * 1.75f;
                float ny = (cD - cU) * 1.75f;
                float nz = 1.0f;
                const float invLen = 1.0f / std::sqrt(nx * nx + ny * ny + nz * nz);
                nx *= invLen; ny *= invLen; nz *= invLen;

                const float ndotl = std::clamp(nx * preset.sunX + ny * preset.sunY + nz * preset.sunZ, 0.0f, 1.0f);
                const float rim = std::pow(1.0f - std::clamp(nz, 0.0f, 1.0f), 2.0f) * 0.22f;
                const float factor = 0.35f + 0.65f * ndotl;

                const float emR = (idx < em.size() ? em[idx].r : 0) / 255.0f * preset.bloomStrength;
                const float emG = (idx < em.size() ? em[idx].g : 0) / 255.0f * preset.bloomStrength;
                const float emB = (idx < em.size() ? em[idx].b : 0) / 255.0f * preset.bloomStrength;

                const float r = (src[idx].r / 255.0f) * (preset.ambR + preset.sunR * factor) + preset.sunR * rim + emR;
                const float g = (src[idx].g / 255.0f) * (preset.ambG + preset.sunG * factor) + preset.sunG * rim + emG;
                const float b = (src[idx].b / 255.0f) * (preset.ambB + preset.sunB * factor) + preset.sunB * rim + emB;

                out[idx].r = clampU8(r);
                out[idx].g = clampU8(g);
                out[idx].b = clampU8(b);
            }
        }
    }

    static void applySharpen(std::vector<Rgba8>& pixels, uint32_t w, uint32_t h, float strength) {
        const auto copy = pixels;
        for (uint32_t y = 1; y + 1 < h; ++y) {
            for (uint32_t x = 1; x + 1 < w; ++x) {
                const size_t i = static_cast<size_t>(y) * w + x;
                const auto& c = copy[i];
                const auto& n = copy[i - w];
                const auto& s = copy[i + w];
                const auto& l = copy[i - 1];
                const auto& r = copy[i + 1];
                auto sharp = [&](uint8_t cv, uint8_t nv, uint8_t sv, uint8_t lv, uint8_t rv) {
                    const float avg = 0.25f * (nv + sv + lv + rv) / 255.0f;
                    const float cf = cv / 255.0f;
                    return clampU8(cf + (cf - avg) * strength);
                };
                pixels[i].r = sharp(c.r, n.r, s.r, l.r, r.r);
                pixels[i].g = sharp(c.g, n.g, s.g, l.g, r.g);
                pixels[i].b = sharp(c.b, n.b, s.b, l.b, r.b);
            }
        }
    }

    static void applyScanlines(std::vector<Rgba8>& pixels, uint32_t w, uint32_t h, float intensity) {
        const float boost = 1.0f + intensity * 0.25f;
        for (uint32_t y = 0; y < h; ++y) {
            const float mask = (y % 2u == 1u) ? (1.0f - intensity) : 1.0f;
            const float mul = mask * boost;
            for (uint32_t x = 0; x < w; ++x) {
                auto& p = pixels[static_cast<size_t>(y) * w + x];
                p.r = clampU8((p.r / 255.0f) * mul);
                p.g = clampU8((p.g / 255.0f) * mul);
                p.b = clampU8((p.b / 255.0f) * mul);
            }
        }
    }
};

} // namespace algol::graphics
