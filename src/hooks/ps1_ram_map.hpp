#pragma once
#include <array>
#include <cstdint>
#include <string>
#include "hooks/game_ram_hooks.hpp"

namespace algol::hooks::ps1 {

// Phantasy Star I (Master System) ROM-verified RAM addresses (mapped into 8 KiB SMS RAM at 0xC000..0xDFFF)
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

    // Verified from Z80 disassembly (Bank 0 0x0067, 0x0619, 0x3F65 & Bank 1 0x723D, 0x7871):
    constexpr uint16_t kGameMode         = 0xC202u; // 0x08/0x09=Overworld, 0x0A/0x0B=3D Dungeon, 0x0C/0x0D=Town/Interior
    constexpr uint16_t kTownId           = 0xC29Eu; // Active town/interior ID
    constexpr uint16_t kOverworldScrollX = 0xC301u; // 16-bit LE active 2D map pixel X
    constexpr uint16_t kOverworldScrollY = 0xC305u; // 16-bit LE active 2D map pixel Y (base-12 page * 16)
    constexpr uint16_t kCurrentPlanet    = 0xC308u; // 0=Palma, 1=Motavia, 2=Dezoris (tileset/planet index)
    constexpr uint16_t kLocationId       = 0xC309u; // True location/map ID (0..42)
    constexpr uint16_t kDungeonFacing    = 0xC30Au; // & 0x03: 0=North, 1=East, 2=South, 3=West
    constexpr uint16_t kDungeonPosYX     = 0xC30Cu; // High nibble = Y (0..15), Low nibble = X (0..15)
    constexpr uint16_t kDungeonFloor     = 0xC30Du; // Dungeon floor index
    constexpr uint16_t kSavedOverworldY  = 0xC311u; // 16-bit LE saved Overworld pixel Y (used while in Town/Dungeon)
    constexpr uint16_t kSavedOverworldX  = 0xC313u; // 16-bit LE saved Overworld pixel X (used while in Town/Dungeon)
    constexpr uint16_t kSavedGameMode    = 0xC316u; // Saved mode during battle/menu (0x0B=Dungeon, 0x0D=Town)
    constexpr uint16_t kDungeonMapBuffer = 0xCB00u; // 256-byte (16x16) active 3D dungeon floor grid in RAM
    constexpr uint16_t kMapChunkBase     = 0xCC00u; // 4x 256-byte (16x16) active Overworld/Town chunks (0xCC00..0xCFFF)
}

inline uint8_t planetForMapId(uint8_t mapId) noexcept {
    const uint8_t id = mapId & 0x7Fu;
    if (id == 1u || id == 0x07u || (id >= 0x0Eu && id <= 0x12u)) return 1u; // Motavia
    if (id == 2u || id == 0x08u || (id >= 0x13u && id <= 0x18u)) return 2u; // Dezoris
    return 0u; // Palma
}

inline bool isDungeonActive(const std::array<uint8_t, 8192>& ram) noexcept {
    const uint8_t mode = ram[addr::kGameMode & 0x1FFFu];
    const uint8_t saved = ram[addr::kSavedGameMode & 0x1FFFu];
    return mode == 0x0Au || mode == 0x0Bu || ((mode == 0x0Eu || mode == 0x04u) && saved == 0x0Bu);
}

inline uint8_t planetForRam(const std::array<uint8_t, 8192>& ram) noexcept {
    const uint8_t locId = ram[addr::kLocationId & 0x1FFFu] & 0x7Fu;
    if (isDungeonActive(ram)) {
        // Verified from ROM 0xE935 dungeon entrance table: Palma < 0x1E, Motavia 0x1E..0x2E, Dezoris >= 0x2F
        if (locId >= 0x2Fu) return 2u;
        if (locId >= 0x1Eu) return 1u;
        return 0u;
    }
    // Verified from ROM 0x0DC1 (locId -> tileset) and 0xE935 (Overworld/Town portals):
    if (locId == 0x01u || (locId >= 0x0Eu && locId <= 0x12u)) return 1u; // Motavia
    if (locId == 0x02u || (locId >= 0x13u && locId <= 0x14u)) return 2u; // Dezoris
    if (locId == 0x00u || (locId >= 0x04u && locId <= 0x0Du)) return 0u; // Palma
    return planetForMapId(ram[addr::kCurrentPlanet & 0x1FFFu]);
}

inline bool isTownActive(const std::array<uint8_t, 8192>& ram) noexcept {
    if (isDungeonActive(ram)) return false;
    const uint8_t mode = ram[addr::kGameMode & 0x1FFFu];
    const uint8_t mapId = ram[addr::kCurrentPlanet & 0x1FFFu];
    return (mode == 0x08u || mode == 0x09u || mode == 0x0Cu || mode == 0x0Du || mode == 0x0Eu) && mapId >= 0x04u;
}

inline void townOverworldPos(uint8_t locId, uint8_t& outX, uint8_t& outY) noexcept {
    switch (locId) {
        case 0x04:
        case 0x05: outX =  82; outY = 44; break; // Camineet
        case 0x06: outX =  70; outY = 55; break; // Parolit
        case 0x07: outX =  54; outY = 54; break; // Spaceport (Palma)
        case 0x08: outX =  85; outY = 76; break; // Eppi
        case 0x09: outX =  67; outY = 28; break; // Gothic
        case 0x0A: outX =  14; outY = 14; break; // Loar
        case 0x0B: outX =  24; outY = 48; break; // Abion
        case 0x0C: outX = 118; outY = 77; break; // Bortevo
        case 0x0D: outX = 103; outY = 43; break; // Scion
        case 0x0E: outX = 100; outY = 32; break; // Paseo (Motavia)
        case 0x0F: outX = 113; outY = 62; break; // Uzo
        case 0x10: outX = 100; outY = 32; break; // Spaceport (Motavia / Paseo)
        case 0x11: outX =  88; outY = 84; break; // Casba
        case 0x12: outX =  39; outY = 29; break; // Sopia
        case 0x13: outX =  42; outY = 70; break; // Aukba (Dezoris)
        case 0x14: outX =  72; outY = 42; break; // Skure (Dezoris)
        default:   outX =  82; outY = 44; break;
    }
}

inline std::string townName(uint8_t locId) {
    switch (locId) {
        case 0x04:
        case 0x05: return "Camineet";
        case 0x06: return "Parolit";
        case 0x07: return "Spaceport";
        case 0x08: return "Eppi";
        case 0x09: return "Gothic";
        case 0x0A: return "Loar";
        case 0x0B: return "Abion";
        case 0x0C: return "Bortevo";
        case 0x0D: return "Scion";
        case 0x0E: return "Paseo";
        case 0x0F: return "Uzo";
        case 0x10: return "Spaceport";
        case 0x11: return "Casba";
        case 0x12: return "Sopia";
        case 0x13: return "Aukba";
        case 0x14: return "Skure";
        default:   return "Town";
    }
}

inline void decodeScrollToTilePos(uint16_t px, uint16_t py, uint8_t& outX, uint8_t& outY) noexcept {
    outX = static_cast<uint8_t>(((px >> 4) + 8u) & 0x7Fu);

    const uint16_t sum = (py & 0xFFu) + 0x60u;
    uint8_t hi = static_cast<uint8_t>((py >> 8) & 0x07u);
    uint8_t lo = static_cast<uint8_t>(sum & 0xFFu);
    if (sum >= 0x100u || lo >= 0xC0u) {
        lo = static_cast<uint8_t>(lo + 0x40u);
        hi = static_cast<uint8_t>((hi + 1u) & 0x07u);
    }
    const uint8_t rawY = static_cast<uint8_t>((((static_cast<uint16_t>(hi) << 8) | lo) >> 4) & 0xFFu);
    outY = static_cast<uint8_t>((rawY >> 4) * 12u + (rawY & 0x0Fu));
}

inline std::vector<PlanetLandmark> landmarksForPlanet(uint8_t planetId);

inline std::string townNameForRam(const std::array<uint8_t, 8192>& ram) {
    // Primary source of truth: kLocationId (0xC309) matches ROM 0x0DC1 / 0xE935 exactly,
    // even right after flying between planets via Spaceport before kSavedOverworldX/Y updates.
    const uint8_t locId = ram[addr::kLocationId & 0x1FFFu] & 0x7Fu;
    if (locId >= 0x04u && locId <= 0x14u) {
        return townName(locId);
    }

    const auto r16 = [&](uint16_t a) -> uint16_t {
        return static_cast<uint16_t>(ram[a & 0x1FFFu] | (static_cast<uint16_t>(ram[(a + 1u) & 0x1FFFu]) << 8));
    };
    const uint16_t sx = r16(addr::kSavedOverworldX);
    const uint16_t sy = r16(addr::kSavedOverworldY);
    const uint8_t planetId = planetForRam(ram);

    if (sx != 0u || sy != 0u) {
        uint8_t tx = 0, ty = 0;
        decodeScrollToTilePos(sx, sy, tx, ty);
        const auto lms = landmarksForPlanet(planetId);
        int bestDist = 999999;
        std::string bestName;
        for (const auto& lm : lms) {
            if (lm.isDungeon) continue;
            const int dx = static_cast<int>(lm.x) - static_cast<int>(tx);
            const int dy = static_cast<int>(lm.y) - static_cast<int>(ty);
            const int d2 = dx * dx + dy * dy;
            if (d2 < bestDist) {
                bestDist = d2;
                bestName = lm.name;
            }
        }
        if (bestDist <= 36 && !bestName.empty()) {
            return bestName;
        }
    }

    return townName(ram[addr::kCurrentPlanet & 0x1FFFu]);
}

inline void readOverworldTilePos(const std::array<uint8_t, 8192>& ram, uint8_t& outX, uint8_t& outY) noexcept {
    const auto r16 = [&](uint16_t a) -> uint16_t {
        return static_cast<uint16_t>(ram[a & 0x1FFFu] | (static_cast<uint16_t>(ram[(a + 1u) & 0x1FFFu]) << 8));
    };
    if (isTownActive(ram)) {
        const uint8_t locId = ram[addr::kLocationId & 0x1FFFu] & 0x7Fu;
        if (locId >= 0x04u && locId <= 0x14u) {
            townOverworldPos(locId, outX, outY);
            return;
        }
        const uint16_t sx = r16(addr::kSavedOverworldX);
        const uint16_t sy = r16(addr::kSavedOverworldY);
        if (sx != 0u || sy != 0u) {
            decodeScrollToTilePos(sx, sy, outX, outY);
            return;
        }
        townOverworldPos(ram[addr::kCurrentPlanet & 0x1FFFu], outX, outY);
        return;
    }
    const bool useSaved = isDungeonActive(ram);
    const uint16_t px = r16(useSaved ? addr::kSavedOverworldX : addr::kOverworldScrollX);
    const uint16_t py = r16(useSaved ? addr::kSavedOverworldY : addr::kOverworldScrollY);
    decodeScrollToTilePos(px, py, outX, outY);
}

inline std::vector<PlanetLandmark> landmarksForPlanet(uint8_t planetId) {
    switch (planetId) {
        case 1: // Motavia
            return {
                { 100, 32, "Paseo",      false },
                { 113, 62, "Uzo",        false },
                {  88, 84, "Casba",      false },
                {  39, 29, "Sopia",      false },
                {  54,  8, "Naharu",     true  },
                {  42, 70, "Casba Cave", true  },
                {  92, 91, "Tajima",     true  },
                {  78,100, "Governor",   true  },
                {  52, 10, "Oasis Cave", true  }
            };
        case 2: // Dezoris
            return {
                {  72, 42, "Skure",      false },
                {  42, 70, "Aukba",      false },
                {  10, 32, "Ice Cave W", true  },
                {  96, 34, "Ice Cave E", true  },
                {  66, 42, "Skure Pass", true  },
                {  44, 46, "Prism Cave", true  },
                {  14, 56, "Guaron",     true  },
                {  22, 76, "Laconia C.", true  },
                {  54, 88, "Aukba Pass", true  },
                {  70, 82, "Corona Twr", true  }
            };
        case 0: // Palma
        default:
            return {
                {  82, 44, "Camineet",   false },
                {  70, 55, "Parolit",    false },
                { 103, 43, "Scion",      false },
                {  54, 54, "Spaceport",  false },
                {  85, 76, "Eppi",       false },
                {  67, 28, "Gothic",     false },
                {  14, 14, "Loar",       false },
                {  24, 48, "Abion",      false },
                { 118, 77, "Bortevo",    false },
                {  76, 63, "Odin Cave",  true  },
                {  22, 35, "Medusa Twr", true  },
                {  25, 45, "Medusa Cv",  true  },
                { 114,  6, "Naula Cave", true  },
                {  98,  9, "North Cave", true  },
                { 104, 18, "Baya Malay", true  },
                { 104, 32, "Iala Cave",  true  },
                { 118, 54, "Bortevo Cv", true  },
                {  50, 80, "Eppi Cave",  true  },
                {  32, 76, "Triada",     true  }
            };
    }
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
        const uint16_t xp = static_cast<uint16_t>(r8(base + addr::kOffXpLow) | (static_cast<uint16_t>(r8(base + addr::kOffXpLow + 1u)) << 8));
        const uint8_t lv = r8(base + addr::kOffLevel);

        snap.members.push_back(PartyMemberStatus{
            kNames[i],
            lv == 0u ? static_cast<uint8_t>(1u) : lv,
            hp,
            maxHp,
            mp,
            maxMp,
            xp,
            (active && hp == 0u) ? StatusAilment::Dead : StatusAilment::Ok,
            active
        });
    }
    return snap;
}

inline void updateAutomapFromSmsRam(
    const std::array<uint8_t, 8192>& ram,
    AutomapTracker& tracker,
    const std::vector<uint8_t>* rom = nullptr
) {
    const auto r8 = [&](uint16_t a) -> uint8_t { return ram[a & 0x1FFFu]; };
    uint8_t ox = 0;
    uint8_t oy = 0;
    readOverworldTilePos(ram, ox, oy);
    tracker.setOverworldPos(ox, oy);

    const bool inDungeon = isDungeonActive(ram);
    const uint8_t posYX = r8(addr::kDungeonPosYX);
    const uint8_t x = static_cast<uint8_t>(posYX & 0x0Fu);
    const uint8_t y = static_cast<uint8_t>((posYX >> 4) & 0x0Fu);

    if (inDungeon) {
        // Phantasy Star I 3D dungeon buffer (0xCB00..0xCBFF, verified from ROM 0x66F1 / 0x680A / 0x684C / 0x6BCA):
        //   bits 0..2 (raw & 0x07): 0=Floor, 1=Solid Wall, 2..6=Doors, 7=Fake/Secret Wall
        //   bit  3    (raw & 0x08): Special Event / POI cell (resolved via Bank 3 tables 0xAF5C & 0xB473 when ROM is provided)
        //   bit  7    (raw & 0x80): Opened / Triggered flag
        const uint8_t floorId = r8(addr::kDungeonFloor);
        const bool hasRomPoiTables = rom != nullptr && rom->size() > 0xF800u &&
            (*rom)[0x685A] == 0x21u && (*rom)[0x685B] == 0x5Cu && (*rom)[0x685C] == 0xAFu &&
            (*rom)[0x68CE] == 0x21u && (*rom)[0x68CF] == 0x73u && (*rom)[0x68D0] == 0xB4u;

        auto lookupRomPoi = [&](uint8_t cellPosYX, bool fallbackOpened) -> MapCellKind {
            if (hasRomPoiTables) {
                // 1) Bank 3 0xAF5C (file offset 0xEF5C, stride 7): [floor, posYX, flagLo, flagHi, kind, argLo, argHi]
                //    kind 0..2 = Chest (flag in RAM tells opened vs closed), kind >= 3 = NPC / Special Event (e.g. Odin)
                constexpr size_t kOffChestNpc = 0xC000u + (0xAF5Cu - 0x8000u);
                for (size_t a = kOffChestNpc; a + 7u <= rom->size() && (*rom)[a] != 0xFFu; a += 7u) {
                    if ((*rom)[a] == floorId && (*rom)[a + 1u] == cellPosYX) {
                        const uint16_t flagAddr = static_cast<uint16_t>((*rom)[a + 2u] | (static_cast<uint16_t>((*rom)[a + 3u]) << 8));
                        const uint8_t evKind = (*rom)[a + 4u];
                        if (evKind >= 3u) return MapCellKind::Npc;
                        const bool looted = (flagAddr >= 0xC000u && flagAddr < 0xE000u) ? (r8(flagAddr) != 0u) : fallbackOpened;
                        return looted ? MapCellKind::ChestOpen : MapCellKind::ChestClosed;
                    }
                }
                // 2) Bank 3 0xB473 (file offset 0xF473, stride 5): [floor, posYX, destType, ...]
                //    destType 0xFF = Exit to Overworld (StairsUp), 0x00 = Pitfall/Trap, else Stairs Up/Down
                constexpr size_t kOffStairsTrap = 0xC000u + (0xB473u - 0x8000u);
                for (size_t a = kOffStairsTrap; a + 5u <= rom->size() && (*rom)[a] != 0xFFu; a += 5u) {
                    if ((*rom)[a] == floorId && (*rom)[a + 1u] == cellPosYX) {
                        const uint8_t dest = (*rom)[a + 2u];
                        if (dest == 0xFFu) return MapCellKind::StairsUp;
                        if (dest == 0x00u) return MapCellKind::Trap;
                        return (dest > floorId) ? MapCellKind::StairsDown : MapCellKind::StairsUp;
                    }
                }
            }
            return fallbackOpened ? MapCellKind::ChestOpen : MapCellKind::Npc;
        };

        // Flood-fill (BFS) from the player's position (x, y) hides unreachable walled-off ROM padding corridors.
        std::array<bool, 256> reachable{};
        std::array<uint8_t, 256> q{};
        size_t qHead = 0, qTail = 0;
        const uint8_t startIdx = static_cast<uint8_t>((y << 4) | x);
        reachable[startIdx] = true;
        q[qTail++] = startIdx;
        while (qHead < qTail) {
            const uint8_t cur = q[qHead++];
            const int curX = cur & 0x0F;
            const int curY = (cur >> 4) & 0x0F;
            static constexpr int kDx[4] = { 0, 1, 0, -1 };
            static constexpr int kDy[4] = { -1, 0, 1, 0 };
            for (int d = 0; d < 4; ++d) {
                const int nx = curX + kDx[d];
                const int ny = curY + kDy[d];
                if (nx < 0 || nx >= 16 || ny < 0 || ny >= 16) continue;
                const uint8_t nIdx = static_cast<uint8_t>((ny << 4) | nx);
                if (reachable[nIdx]) continue;
                const uint8_t nRaw = r8(static_cast<uint16_t>(addr::kDungeonMapBuffer + nIdx));
                const uint8_t nGeom = static_cast<uint8_t>(nRaw & 0x07u);
                if (nGeom == 1u) continue; // Solid wall blocks reachability
                reachable[nIdx] = true;
                q[qTail++] = nIdx;
            }
        }

        for (uint8_t cy = 0; cy < 16u; ++cy) {
            for (uint8_t cx = 0; cx < 16u; ++cx) {
                const uint8_t idx = static_cast<uint8_t>((cy << 4) | cx);
                const uint8_t raw = r8(static_cast<uint16_t>(addr::kDungeonMapBuffer + idx));
                const uint8_t geom = static_cast<uint8_t>(raw & 0x07u);
                const bool hasEvent = (raw & 0x08u) != 0u;
                const bool opened = (raw & 0x80u) != 0u;

                MapCellKind kind = MapCellKind::Floor;
                if (geom == 1u || !reachable[idx]) {
                    kind = MapCellKind::Wall;
                } else if (geom == 7u) {
                    kind = MapCellKind::SecretDoor;
                } else if (geom >= 2u && geom <= 6u) {
                    kind = hasEvent ? lookupRomPoi(idx, opened) : MapCellKind::Door;
                } else if (hasEvent) {
                    kind = lookupRomPoi(idx, opened);
                }
                tracker.markPoi(cx, cy, kind);
            }
        }
        tracker.markVisited(x, y, MapCellKind::Floor);
    } else {
        // Sample a 21x17 local terrain grid around the player from 0xCC00..0xCFFF
        const uint16_t px = static_cast<uint16_t>(r8(addr::kOverworldScrollX) | (static_cast<uint16_t>(r8(addr::kOverworldScrollX + 1u)) << 8));
        const uint16_t py = static_cast<uint16_t>(r8(addr::kOverworldScrollY) | (static_cast<uint16_t>(r8(addr::kOverworldScrollY + 1u)) << 8));
        const int centerCol = static_cast<int>((px & 0xFFu) >> 4) + 8; // 8..23 within 32-wide 2-chunk strip
        int centerRow = static_cast<int>((py & 0xFFu) >> 4) + 6;       // 6..17 within 24-tall 2-chunk strip
        if ((py & 0xFFu) >= 0xC0u) centerRow = 6;

        constexpr int kW = 21;
        constexpr int kH = 17;
        std::vector<uint8_t> terrain(kW * kH, 0u);
        for (int dy = 0; dy < kH; ++dy) {
            for (int dx = 0; dx < kW; ++dx) {
                const int lx = std::clamp(centerCol + (dx - kW / 2), 0, 31);
                const int ly = std::clamp(centerRow + (dy - kH / 2), 0, 23);
                const int chunkIdx = ((ly >= 12) ? 2 : 0) + ((lx >= 16) ? 1 : 0);
                const int subX = lx & 15;
                const int subY = (ly >= 12) ? (ly - 12) : ly;
                const uint16_t addrChunk = static_cast<uint16_t>(addr::kMapChunkBase + chunkIdx * 256 + subY * 16 + subX);
                terrain[static_cast<size_t>(dy) * kW + dx] = r8(addrChunk);
            }
        }
        tracker.setLocalTerrain(kW, kH, std::move(terrain));
    }
}

// Live XP & Meseta multiplier tracker: detects positive reward deltas in SMS RAM and scales them
class Ps1LiveRewardScaler {
public:
    void reset(const std::array<uint8_t, 8192>& ram) noexcept {
        lastMesetas_ = read16(ram, addr::kMesetasLow);
        for (uint8_t i = 0; i < 4u; ++i) {
            lastXp_[i] = read16(ram, static_cast<uint16_t>(addr::kPartyBase + i * addr::kPartyStride + addr::kOffXpLow));
        }
        initialized_ = true;
    }

    void update(
        std::array<uint8_t, 8192>& ram,
        const algol::core::UserSettings& settings,
        bool mesetasAlreadyScaled = false,
        bool xpAlreadyScaled = false // true when the Z80 battle-XP hook (0x170D/0x1770) handles XP before the game uses it
    ) noexcept {
        if (!initialized_) { reset(ram); return; }

        const uint8_t curMode = ram[addr::kGameMode & 0x1FFFu];
        const uint8_t savedMode = ram[addr::kSavedGameMode & 0x1FFFu];
        // Battle/menu modes can be < 0x08 (e.g. 0x04) but then kSavedGameMode holds the real gameplay mode (>= 0x08).
        if (curMode < 0x08u && savedMode < 0x08u) {
            // Do not scale New Game / Title Screen / intro (modes 0x00..0x07) initialization values
            reset(ram);
            return;
        }

        const uint16_t curMesetas = read16(ram, addr::kMesetasLow);
        if (!mesetasAlreadyScaled && curMesetas > lastMesetas_ && (curMesetas - lastMesetas_) < 10000u && settings.mesetaMultiplier != 1.0) {
            const uint32_t baseGain = curMesetas - lastMesetas_;
            const uint32_t scaledGain = algol::core::applyRewardMultiplier(baseGain, settings.mesetaMultiplier, 65535u);
            const uint16_t nextMesetas = static_cast<uint16_t>(std::min<uint32_t>(65535u, lastMesetas_ + scaledGain));
            write16(ram, addr::kMesetasLow, nextMesetas);
            lastMesetas_ = nextMesetas;
        } else {
            lastMesetas_ = curMesetas;
        }

        for (uint8_t i = 0; i < 4u; ++i) {
            const uint16_t xpAddr = static_cast<uint16_t>(addr::kPartyBase + i * addr::kPartyStride + addr::kOffXpLow);
            const uint16_t curXp = read16(ram, xpAddr);
            if (!xpAlreadyScaled && curXp > lastXp_[i] && (curXp - lastXp_[i]) < 10000u && settings.xpMultiplier != 1.0) {
                const uint32_t baseGain = curXp - lastXp_[i];
                const uint32_t scaledGain = algol::core::applyRewardMultiplier(baseGain, settings.xpMultiplier, 65535u);
                const uint16_t nextXp = static_cast<uint16_t>(std::min<uint32_t>(65535u, lastXp_[i] + scaledGain));
                write16(ram, xpAddr, nextXp);
                lastXp_[i] = nextXp;
            } else {
                lastXp_[i] = curXp;
            }
        }
    }

private:
    bool initialized_ = false;
    uint16_t lastMesetas_ = 0;
    std::array<uint16_t, 4> lastXp_{};

    static uint16_t read16(const std::array<uint8_t, 8192>& ram, uint16_t a) noexcept {
        return static_cast<uint16_t>(ram[a & 0x1FFFu] | (static_cast<uint16_t>(ram[(a + 1u) & 0x1FFFu]) << 8));
    }
    static void write16(std::array<uint8_t, 8192>& ram, uint16_t a, uint16_t v) noexcept {
        ram[a & 0x1FFFu] = static_cast<uint8_t>(v & 0xFFu);
        ram[(a + 1u) & 0x1FFFu] = static_cast<uint8_t>(v >> 8);
    }
};

} // namespace algol::hooks::ps1
