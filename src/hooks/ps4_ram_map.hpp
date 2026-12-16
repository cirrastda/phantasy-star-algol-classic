#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "hooks/game_ram_hooks.hpp"

namespace algol::hooks::ps4 {

// Phantasy Star IV (Mega Drive / Genesis) ROM-verified 64 KiB Work RAM (0xFF0000..0xFFFFFF) addresses
namespace addr {
    constexpr uint16_t kPartySlots     = 0xF40Au; // 5 active party member indices (0..10, 0xFF = empty)
    constexpr uint16_t kMesetas        = 0xF438u; // uint32 BE Meseta counter (starts at 500)

    constexpr uint16_t kPartyBase      = 0xF500u; // 11 characters x 0x80 bytes (Chaz, Alys, Hahn, Rune, Gryz, Rika, Demi, Wren, Raja, Kyra, Seth)
    constexpr uint16_t kPartyStride    = 0x0080u;
    constexpr uint16_t kOffCharId      = 0x0007u; // uint8 (low byte of uint16 BE at +0x06)
    constexpr uint16_t kOffLevel       = 0x0009u; // uint8 (low byte of uint16 BE at +0x08)
    constexpr uint16_t kOffXp          = 0x000Au; // uint32 BE
    constexpr uint16_t kOffHp          = 0x000Eu; // uint16 BE
    constexpr uint16_t kOffMaxHp       = 0x0010u; // uint16 BE
    constexpr uint16_t kOffTp          = 0x0012u; // uint16 BE
    constexpr uint16_t kOffMaxTp       = 0x0014u; // uint16 BE

    constexpr uint16_t kMapId          = 0xF420u; // Active map/planet ID
    constexpr uint16_t kPlayerX        = 0xF424u; // uint16 BE pixel/tile X
    constexpr uint16_t kPlayerY        = 0xF426u; // uint16 BE pixel/tile Y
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
        case 2: return "Rykros";
        case 0:
        default: return "Motavia";
    }
}

inline uint8_t planetForMapId(uint8_t mapId) noexcept {
    if (mapId >= 0x40u && mapId < 0x70u) return 1u; // Dezoris
    if (mapId >= 0x70u) return 2u;                  // Rykros
    return 0u;                                      // Motavia
}

inline std::vector<PlanetLandmark> landmarksForPlanet(uint8_t planetId) {
    if (planetId == 1u) {
        return {
            { 40, 64, "Ryuon", false },
            { 64, 48, "Tyler", false },
            { 88, 56, "Jut", false },
            { 96, 24, "Esper Mansion", true },
        };
    }
    if (planetId == 2u) {
        return {
            { 48, 48, "Silence Temple", true },
            { 80, 32, "Courage Tower", true },
            { 32, 80, "Strength Tower", true },
        };
    }
    return {
        { 56, 40, "Piata", false },
        { 40, 48, "Mile", false },
        { 72, 56, "Zema", false },
        { 32, 72, "Aiedo", false },
        { 96, 64, "Krup", false },
        { 80, 44, "Birth Valley", true },
        { 64, 88, "Nurvus", true },
    };
}

inline PartyStatusSnapshot readPartyFromMdRam(const std::array<uint8_t, 65536>& ram) {
    static const char* kNames[11] = {
        "Chaz", "Alys", "Hahn", "Rune", "Gryz", "Rika", "Demi", "Wren", "Raja", "Kyra", "Seth"
    };
    PartyStatusSnapshot state{};
    state.gameId = algol::core::GameId::PS4;
    state.mesetas = readBe32(ram, addr::kMesetas);
    if (state.mesetas > 9999999u) state.mesetas = 0u;

    bool foundActive = false;
    for (int slot = 0; slot < 5; ++slot) {
        const uint8_t charIdx = ram[static_cast<uint16_t>(addr::kPartySlots + slot)];
        if (charIdx >= 11u) continue;
        const uint16_t base = static_cast<uint16_t>(addr::kPartyBase + charIdx * addr::kPartyStride);
        const uint8_t lv = ram[static_cast<uint16_t>(base + addr::kOffLevel)];
        const uint32_t xp = readBe32(ram, static_cast<uint16_t>(base + addr::kOffXp));
        const uint16_t hp = readBe16(ram, static_cast<uint16_t>(base + addr::kOffHp));
        const uint16_t maxHp = readBe16(ram, static_cast<uint16_t>(base + addr::kOffMaxHp));
        const uint16_t tp = readBe16(ram, static_cast<uint16_t>(base + addr::kOffTp));
        const uint16_t maxTp = readBe16(ram, static_cast<uint16_t>(base + addr::kOffMaxTp));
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
        PartyMemberStatus chaz{};
        chaz.name = "Chaz";
        chaz.active = true;
        chaz.level = 1;
        chaz.hp = 42;
        chaz.maxHp = 42;
        chaz.mp = 12;
        chaz.maxMp = 12;
        chaz.xp = 0;
        state.members.push_back(chaz);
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

class Ps4LiveRewardScaler {
public:
    void reset(const std::array<uint8_t, 65536>& ram) noexcept {
        prevMesetas_ = readBe32(ram, addr::kMesetas);
        for (int i = 0; i < 11; ++i) {
            const uint16_t base = static_cast<uint16_t>(addr::kPartyBase + i * addr::kPartyStride);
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
        const uint16_t leadMaxHp = readBe16(ram, static_cast<uint16_t>(addr::kPartyBase + addr::kOffMaxHp));
        const uint8_t leadLv = ram[static_cast<uint16_t>(addr::kPartyBase + addr::kOffLevel)];
        const bool gameplayActive = (leadMaxHp > 0u && leadMaxHp <= 9999u && leadLv > 0u && leadLv <= 99u);
        if (!gameplayActive) {
            wasGameplayActive_ = false;
            activeFrames_ = 0;
        } else {
            if (!wasGameplayActive_) {
                prevMesetas_ = readBe32(ram, addr::kMesetas);
                for (int i = 0; i < 11; ++i) {
                    const uint16_t base = static_cast<uint16_t>(addr::kPartyBase + i * addr::kPartyStride);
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

        for (int i = 0; i < 11; ++i) {
            const uint16_t base = static_cast<uint16_t>(addr::kPartyBase + i * addr::kPartyStride);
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
    std::array<uint32_t, 11> prevXp_{};
};

} // namespace algol::hooks::ps4
