#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "core/settings.hpp"
#include "graphics/vdp_layers.hpp"

namespace algol::graphics {

struct TileAsset16 {
    uint64_t patternHash = 0;
    uint8_t flags = 0;
    std::array<Rgba8, 256> pixels{}; // 16x16 RGBA8 (2x HD tile or sprite)
};

struct TileAssetPack {
    bool loaded = false;
    std::vector<TileAsset16> entries{}; // Sorted by patternHash

    static inline uint64_t hashSmsTile32(const uint8_t* tile32) noexcept {
        uint64_t h = 14695981039346656037ULL;
        for (int i = 0; i < 32; ++i) {
            h ^= tile32[i];
            h *= 1099511628211ULL;
        }
        return h;
    }

    const TileAsset16* find(uint64_t h) const noexcept {
        if (!loaded || entries.empty()) return nullptr;
        auto it = std::lower_bound(entries.begin(), entries.end(), h,
            [](const TileAsset16& e, uint64_t key) { return e.patternHash < key; });
        if (it != entries.end() && it->patternHash == h) return &(*it);
        return nullptr;
    }
};

struct StylePack {
    bool loaded = false;
    uint32_t styleId = 0;
    uint32_t flags = 0;
    std::array<Rgba8, 64> bgLut{};
    std::array<Rgba8, 64> sprLut{};
    TileAssetPack tileAssets{};

    static inline uint8_t rgbToSmsIndex(const Rgba8& c) noexcept {
        const uint8_t r2 = static_cast<uint8_t>((static_cast<uint16_t>(c.r) * 3u + 127u) / 255u) & 3u;
        const uint8_t g2 = static_cast<uint8_t>((static_cast<uint16_t>(c.g) * 3u + 127u) / 255u) & 3u;
        const uint8_t b2 = static_cast<uint8_t>((static_cast<uint16_t>(c.b) * 3u + 127u) / 255u) & 3u;
        return static_cast<uint8_t>(r2 | (g2 << 2) | (b2 << 4));
    }

    inline Rgba8 mapBg(const Rgba8& c) const noexcept {
        return loaded ? bgLut[rgbToSmsIndex(c)] : c;
    }

    inline Rgba8 mapSprite(const Rgba8& c) const noexcept {
        return loaded ? sprLut[rgbToSmsIndex(c)] : c;
    }
};

class StylePackRegistry {
public:
    static const StylePackRegistry& instance() {
        static StylePackRegistry reg;
        return reg;
    }

    const StylePack* packFor(algol::core::GraphicStyle style) const noexcept {
        switch (style) {
            case algol::core::GraphicStyle::PS1:       return ps1_.loaded ? &ps1_ : nullptr;
            case algol::core::GraphicStyle::PS2:       return ps2_.loaded ? &ps2_ : nullptr;
            case algol::core::GraphicStyle::PS4:       return ps4_.loaded ? &ps4_ : nullptr;
            case algol::core::GraphicStyle::PS1Remake: return ps1Remake_.loaded ? &ps1Remake_ : nullptr;
            case algol::core::GraphicStyle::PS2Remake: return ps2Remake_.loaded ? &ps2Remake_ : nullptr;
            case algol::core::GraphicStyle::Classic:   return classic_.loaded ? &classic_ : nullptr;
            default:                                   return nullptr;
        }
    }

private:
    StylePack ps1_{};
    StylePack ps2_{};
    StylePack ps4_{};
    StylePack ps1Remake_{};
    StylePack ps2Remake_{};
    StylePack classic_{};

    StylePackRegistry() {
        ps1_ = loadPack("ps1");
        ps2_ = loadPack("ps2");
        ps4_ = loadPack("ps4");
        ps1Remake_ = loadPack("ps1_remake");
        ps2Remake_ = loadPack("ps2_remake");
        classic_ = loadPack("classic");
    }

    static TileAssetPack loadTileAssets(const std::filesystem::path& dir) {
        TileAssetPack tp{};
        const auto p = dir / "tiles.bin";
        if (!std::filesystem::exists(p)) return tp;
        std::ifstream in(p, std::ios::binary);
        uint8_t hdr[12]{};
        in.read(reinterpret_cast<char*>(hdr), 12);
        if (in.gcount() != 12) return tp;
        if (hdr[0] != 'A' || hdr[1] != 'L' || hdr[2] != 'T' || hdr[3] != 'X') return tp;
        const uint32_t count = static_cast<uint32_t>(hdr[8] | (hdr[9] << 8) | (hdr[10] << 16) | (hdr[11] << 24));
        if (count == 0u || count > 8192u) return tp;
        tp.entries.resize(count);
        for (uint32_t i = 0; i < count; ++i) {
            uint8_t rec[12 + 1024]{};
            in.read(reinterpret_cast<char*>(rec), sizeof(rec));
            if (in.gcount() != static_cast<std::streamsize>(sizeof(rec))) {
                tp.entries.clear();
                return tp;
            }
            uint64_t h = 0;
            for (int b = 0; b < 8; ++b) h |= (static_cast<uint64_t>(rec[b]) << (b * 8));
            tp.entries[i].patternHash = h;
            tp.entries[i].flags = rec[8];
            for (size_t px = 0; px < 256; ++px) {
                const size_t o = 12 + px * 4;
                tp.entries[i].pixels[px] = { rec[o], rec[o + 1], rec[o + 2], rec[o + 3] };
            }
        }
        std::sort(tp.entries.begin(), tp.entries.end(),
            [](const TileAsset16& a, const TileAsset16& b) { return a.patternHash < b.patternHash; });
        tp.loaded = true;
        return tp;
    }

    static StylePack loadPack(const std::string& id) {
        namespace fs = std::filesystem;
        for (const auto& root : { fs::path("build/style_packs"), fs::path("../build/style_packs"), fs::path("../../build/style_packs") }) {
            const auto p = root / id / "pack.bin";
            if (!fs::exists(p)) continue;
            std::ifstream in(p, std::ios::binary);
            std::array<uint8_t, 528> buf{};
            in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
            if (in.gcount() != 528) continue;
            if (buf[0] != 'A' || buf[1] != 'L' || buf[2] != 'P' || buf[3] != 'K') continue;

            StylePack pk{};
            pk.loaded = true;
            pk.styleId = static_cast<uint32_t>(buf[8] | (buf[9] << 8) | (buf[10] << 16) | (buf[11] << 24));
            pk.flags   = static_cast<uint32_t>(buf[12] | (buf[13] << 8) | (buf[14] << 16) | (buf[15] << 24));
            for (size_t i = 0; i < 64; ++i) {
                const size_t bo = 16 + i * 4;
                const size_t so = 16 + 256 + i * 4;
                pk.bgLut[i]  = { buf[bo], buf[bo + 1], buf[bo + 2], 255 };
                pk.sprLut[i] = { buf[so], buf[so + 1], buf[so + 2], 255 };
            }
            pk.tileAssets = loadTileAssets(root / id);
            return pk;
        }
        return {};
    }
};

} // namespace algol::graphics
