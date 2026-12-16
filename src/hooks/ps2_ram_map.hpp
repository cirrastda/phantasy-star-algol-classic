#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "hooks/game_ram_hooks.hpp"

namespace algol::hooks::ps2 {

// Phantasy Star II (Mega Drive / Genesis) ROM-verified 64 KiB Work RAM (0xFF0000..0xFFFFFF) addresses
namespace addr {
    constexpr uint16_t kCharBase       = 0xC000u; // 8 characters x 0x40 bytes (Rolf, Nei, Rudo, Amy, Hugh, Anna, Kain, Shir)
    constexpr uint16_t kCharStride     = 0x0040u;
    constexpr uint16_t kOffHp          = 0x0002u; // uint16 BE (Rolf starts 19/19)
    constexpr uint16_t kOffMaxHp       = 0x0004u; // uint16 BE
    constexpr uint16_t kOffTp          = 0x0006u; // uint16 BE (Rolf starts 15/15)
    constexpr uint16_t kOffMaxTp       = 0x0008u; // uint16 BE
    constexpr uint16_t kOffLevel       = 0x000Bu; // uint8 (low byte of uint16 BE at +0x0A)
    constexpr uint16_t kOffXp          = 0x000Cu; // uint32 BE

    constexpr uint16_t kPartyCountMinus1 = 0xC601u; // Active party size minus 1 (0..3 -> 1..4 members)
    constexpr uint16_t kPartySlots       = 0xC608u; // 4 x uint16 BE active party member indices (0..7)
    constexpr uint16_t kMesetas          = 0xC620u; // uint32 BE Meseta counter (starts at 200)
    constexpr uint16_t kMapId          = 0xE020u; // Active map/planet ID
    constexpr uint16_t kPlayerX        = 0xE810u; // uint16 BE player pixel X
    constexpr uint16_t kPlayerY        = 0xE812u; // uint16 BE player pixel Y
} // namespace addr

inline uint16_t readBe16(const std::array<uint8_t, 65536>& ram, uint16_t a) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(ram[a]) << 8) | ram[static_cast<uint16_t>(a + 1u)]);
}

inline uint32_t readBe32(const std::array<uint8_t, 65536>& ram, uint16_t a) noexcept {
    return (static_cast<uint32_t>(readBe16(ram, a)) << 16) | readBe16(ram, static_cast<uint16_t>(a + 2u));
}

inline void writeBe32(std::array<uint8_t, 65536>& ram, uint16_t a, uint32_t v) noexcept {
    ram[a] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    ram[static_cast<uint16_t>(a + 1u)] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    ram[static_cast<uint16_t>(a + 2u)] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    ram[static_cast<uint16_t>(a + 3u)] = static_cast<uint8_t>(v & 0xFFu);
}

inline std::string planetName(uint8_t planetId) {
    switch (planetId) {
        case 1: return "Dezoris";
        case 2: return "Noah";
        case 0:
        default: return "Motavia";
    }
}

inline uint8_t planetForMapId(uint8_t mapId) noexcept {
    if (mapId >= 0x20u && mapId < 0x38u) return 1u; // Dezoris
    if (mapId >= 0x38u) return 2u;                  // Noah
    return 0u;                                      // Motavia
}

inline std::vector<PlanetLandmark> landmarksForPlanet(uint8_t planetId) {
    if (planetId == 1u) {
        return {
            { 32, 48, "Aukba", false },
            { 64, 40, "Zosa", false },
            { 88, 72, "Ryuon", false },
            { 96, 24, "Esper Mansion", true },
        };
    }
    return {
        { 48, 56, "Paseo", false },
        { 72, 48, "Arima", false },
        { 88, 64, "Oputa", false },
        { 24, 80, "Zema", false },
        { 104, 32, "Piata", false },
        { 64, 24, "Shure", true },
        { 80, 88, "Biosystems Lab", true },
    };
}

inline PartyStatusSnapshot readPartyFromMdRam(const std::array<uint8_t, 65536>& ram) {
    static const char* kNames[8] = { "Rolf", "Nei", "Rudo", "Amy", "Hugh", "Anna", "Kain", "Shir" };
    PartyStatusSnapshot state{};
    state.gameId = algol::core::GameId::PS2;
    state.mesetas = readBe32(ram, addr::kMesetas);
    if (state.mesetas > 9999999u) state.mesetas = 0u;

    bool foundActive = false;
    const uint8_t rawCount = ram[addr::kPartyCountMinus1];
    const uint8_t slotsToRead = (rawCount < 4u) ? static_cast<uint8_t>(rawCount + 1u) : 1u;
    for (uint8_t slot = 0; slot < slotsToRead; ++slot) {
        const uint16_t charIdx = readBe16(ram, static_cast<uint16_t>(addr::kPartySlots + slot * 2u));
        if (charIdx >= 8u) continue;
        const uint16_t base = static_cast<uint16_t>(addr::kCharBase + charIdx * addr::kCharStride);
        const uint16_t hp = readBe16(ram, static_cast<uint16_t>(base + addr::kOffHp));
        const uint16_t maxHp = readBe16(ram, static_cast<uint16_t>(base + addr::kOffMaxHp));
        const uint16_t tp = readBe16(ram, static_cast<uint16_t>(base + addr::kOffTp));
        const uint16_t maxTp = readBe16(ram, static_cast<uint16_t>(base + addr::kOffMaxTp));
        const uint8_t lv = ram[static_cast<uint16_t>(base + addr::kOffLevel)];
        const uint32_t xp = readBe32(ram, static_cast<uint16_t>(base + addr::kOffXp));
        if (maxHp == 0u || maxHp > 9999u || lv == 0u || lv > 99u) continue;
        PartyMemberStatus m{};
        m.name = kNames[charIdx];
        m.active = true;
        m.level = lv;
        m.hp = hp;
        m.maxHp = maxHp;
        m.mp = tp;
        m.maxMp = maxTp;
        m.xp = xp;
        state.members.push_back(m);
        foundActive = true;
    }

    if (!foundActive) {
        // Fallback summary while booting / on title screen
        PartyMemberStatus rolf{};
        rolf.name = "Rolf";
        rolf.active = true;
        rolf.level = 1;
        rolf.hp = 38;
        rolf.maxHp = 38;
        rolf.mp = 10;
        rolf.maxMp = 10;
        rolf.xp = 0;
        state.members.push_back(rolf);
    }
    return state;
}

inline void updateAutomapFromMdRam(const std::array<uint8_t, 65536>& ram, AutomapTracker& tracker) {
    const uint16_t px = readBe16(ram, addr::kPlayerX);
    const uint16_t py = readBe16(ram, addr::kPlayerY);
    const uint8_t tx = static_cast<uint8_t>((px >> 4) & 0x7Fu);
    const uint8_t ty = static_cast<uint8_t>((py >> 4) & 0x7Fu);
    tracker.setOverworldPos(tx, ty);
    tracker.markVisited(static_cast<uint8_t>(tx & 0x0Fu), static_cast<uint8_t>(ty & 0x0Fu));
}

class Ps2LiveRewardScaler {
public:
    void reset(const std::array<uint8_t, 65536>& ram) noexcept {
        prevMesetas_ = readBe32(ram, addr::kMesetas);
        for (int i = 0; i < 8; ++i) {
            const uint16_t base = static_cast<uint16_t>(addr::kCharBase + i * addr::kCharStride);
            prevXp_[i] = readBe32(ram, static_cast<uint16_t>(base + addr::kOffXp));
        }
        wasGameplayActive_ = false;
        activeFrames_ = 0;
        initialized_ = true;
    }

    void update(
        std::array<uint8_t, 65536>& ram,
        const algol::core::UserSettings& settings,
        bool xpAlreadyScaled = false
    ) noexcept {
        if (!initialized_) {
            reset(ram);
            return;
        }
        // Guard: only scale when Rolf (char 0) has valid active gameplay stats AND has been active > 60 frames
        // (prevents multiplying New Game initial 200 Mesetas or Save Load values!)
        const uint16_t rolfMaxHp = readBe16(ram, static_cast<uint16_t>(addr::kCharBase + addr::kOffMaxHp));
        const uint8_t rolfLv = ram[static_cast<uint16_t>(addr::kCharBase + addr::kOffLevel)];
        const bool gameplayActive = (rolfMaxHp > 0u && rolfMaxHp <= 9999u && rolfLv > 0u && rolfLv <= 99u);
        if (!gameplayActive) {
            wasGameplayActive_ = false;
            activeFrames_ = 0;
        } else {
            if (!wasGameplayActive_) {
                prevMesetas_ = readBe32(ram, addr::kMesetas);
                for (int i = 0; i < 8; ++i) {
                    const uint16_t base = static_cast<uint16_t>(addr::kCharBase + i * addr::kCharStride);
                    prevXp_[i] = readBe32(ram, static_cast<uint16_t>(base + addr::kOffXp));
                }
                wasGameplayActive_ = true;
                activeFrames_ = 0;
                return;
            }
            if (activeFrames_ < 1000u) activeFrames_++;
        }
        const bool canScale = gameplayActive && activeFrames_ > 60u;

        const uint32_t curMesetas = readBe32(ram, addr::kMesetas);
        if (canScale && settings.mesetaMultiplier != 1.0 && curMesetas > prevMesetas_) {
            const uint32_t delta = curMesetas - prevMesetas_;
            if (delta < 50000u) {
                const uint32_t scaled = algol::core::applyRewardMultiplier(delta, settings.mesetaMultiplier, 9999999u);
                const uint32_t next = std::min<uint32_t>(9999999u, prevMesetas_ + scaled);
                writeBe32(ram, addr::kMesetas, next);
                prevMesetas_ = next;
            } else {
                prevMesetas_ = curMesetas;
            }
        } else {
            prevMesetas_ = curMesetas;
        }

        for (int i = 0; i < 8; ++i) {
            const uint16_t base = static_cast<uint16_t>(addr::kCharBase + i * addr::kCharStride);
            const uint32_t curXp = readBe32(ram, static_cast<uint16_t>(base + addr::kOffXp));
            if (!xpAlreadyScaled && canScale && settings.xpMultiplier != 1.0 && curXp > prevXp_[i]) {
                const uint32_t delta = curXp - prevXp_[i];
                if (delta < 50000u) {
                    const uint32_t scaled = algol::core::applyRewardMultiplier(delta, settings.xpMultiplier, 9999999u);
                    const uint32_t next = std::min<uint32_t>(9999999u, prevXp_[i] + scaled);
                    writeBe32(ram, static_cast<uint16_t>(base + addr::kOffXp), next);
                    prevXp_[i] = next;
                } else {
                    prevXp_[i] = curXp;
                }
            } else {
                prevXp_[i] = curXp;
            }
        }
    }

    void forceWarmupForTest() noexcept { wasGameplayActive_ = true; activeFrames_ = 100u; }

private:
    bool initialized_ = false;
    bool wasGameplayActive_ = false;
    uint32_t activeFrames_ = 0;
    uint32_t prevMesetas_ = 0;
    std::array<uint32_t, 8> prevXp_{};
};

} // namespace algol::hooks::ps2
