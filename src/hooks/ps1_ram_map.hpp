#pragma once
#include <array>
#include <cstdint>
#include <string>
#include "hooks/game_ram_hooks.hpp"

namespace algol::hooks::ps1 {

// Phantasy Star I (Master System) RAM addresses (mapped into 8 KiB SMS RAM at 0xC000..0xDFFF)
namespace addr {
    constexpr uint16_t kPartyBase        = 0xC400u; // 4 party members x 0x10 bytes each
    constexpr uint16_t kPartyStride      = 0x0010u;
    constexpr uint16_t kOffActive        = 0x0000u;
    constexpr uint16_t kOffHp            = 0x0001u;
    constexpr uint16_t kOffMp            = 0x0002u;
    constexpr uint16_t kOffXpLow         = 0x0003u; // 16-bit LE
    constexpr uint16_t kOffLevel         = 0x0005u;
    constexpr uint16_t kOffMaxHp         = 0x0006u;
    constexpr uint16_t kOffMaxMp         = 0x0007u;

    constexpr uint16_t kMesetasLow       = 0xC4E0u; // 16-bit LE Meseta counter
    constexpr uint16_t kCurrentPlanet    = 0xC204u; // 0=Palma, 1=Motavia, 2=Dezoris
    constexpr uint16_t kDungeonActive    = 0xC205u;
    constexpr uint16_t kPlayerX          = 0xC206u;
    constexpr uint16_t kPlayerY          = 0xC207u;
    constexpr uint16_t kPlayerFacing     = 0xC208u; // 0=N, 1=E, 2=S, 3=W
    constexpr uint16_t kDungeonFloor     = 0xC209u;
}

inline std::string planetName(uint8_t id) {
    switch (id) {
        case 1: return "Motavia";
        case 2: return "Dezoris";
        case 0:
        default: return "Palma";
    }
}

inline PartyStatusSnapshot readPartyFromSmsRam(const std::array<uint8_t, 8192>& ram) {
    static constexpr const char* kNames[4] = { "Alis", "Myau", "Odin", "Noah" };
    PartyStatusSnapshot snap{};
    snap.gameId = algol::core::GameId::PS1;

    const auto r8 = [&](uint16_t a) -> uint8_t { return ram[a & 0x1FFFu]; };
    snap.mesetas = static_cast<uint32_t>(r8(addr::kMesetasLow) | (static_cast<uint16_t>(r8(addr::kMesetasLow + 1u)) << 8));

    for (uint8_t i = 0; i < 4u; ++i) {
        const uint16_t base = static_cast<uint16_t>(addr::kPartyBase + i * addr::kPartyStride);
        const bool active = r8(base + addr::kOffActive) != 0u;
        const uint8_t hp = r8(base + addr::kOffHp);
        const uint8_t maxHp = r8(base + addr::kOffMaxHp);
        const uint8_t mp = r8(base + addr::kOffMp);
        const uint8_t maxMp = r8(base + addr::kOffMaxMp);
        const uint8_t lv = r8(base + addr::kOffLevel);

        snap.members.push_back(PartyMemberStatus{
            kNames[i],
            lv == 0u ? static_cast<uint8_t>(1u) : lv,
            hp,
            maxHp,
            mp,
            maxMp,
            (active && hp == 0u) ? StatusAilment::Dead : StatusAilment::Ok,
            active
        });
    }
    return snap;
}

inline void updateAutomapFromSmsRam(const std::array<uint8_t, 8192>& ram, AutomapTracker& tracker) {
    const auto r8 = [&](uint16_t a) -> uint8_t { return ram[a & 0x1FFFu]; };
    const uint8_t x = r8(addr::kPlayerX) & 0x0Fu;
    const uint8_t y = r8(addr::kPlayerY) & 0x0Fu;
    tracker.markVisited(x, y, MapCellKind::Floor);
}

} // namespace algol::hooks::ps1
