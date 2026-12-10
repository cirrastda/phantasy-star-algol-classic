#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "core/settings.hpp"

namespace algol::hooks {

enum class StatusAilment : uint8_t {
    Ok = 0,
    Poison = 1,
    Paralyzed = 2,
    Asleep = 3,
    Dead = 4
};

struct PartyMemberStatus {
    std::string name{};
    uint8_t level = 1;
    uint16_t hp = 0;
    uint16_t maxHp = 0;
    uint16_t mp = 0;
    uint16_t maxMp = 0;
    uint32_t xp = 0;
    StatusAilment ailment = StatusAilment::Ok;
    bool active = false;
};

struct PartyStatusSnapshot {
    algol::core::GameId gameId = algol::core::GameId::PS1;
    std::vector<PartyMemberStatus> members{};
    uint32_t mesetas = 0;
};

enum class MapCellKind : uint8_t {
    Unexplored = 0,
    Floor = 1,
    Wall = 2,
    StairsUp = 3,
    StairsDown = 4,
    ChestClosed = 5,
    ChestOpen = 6,
    SecretDoor = 7,
    Door = 8,
    Trap = 9,
    Npc = 10,
    Boss = 11
};

struct PlanetLandmark {
    uint8_t x = 0;
    uint8_t y = 0;
    std::string name{};
    bool isDungeon = false;
};

struct AutomapSnapshot {
    std::string planetName{};
    std::string areaName{};
    int32_t floor = 1;
    bool isDungeon = false;
    bool isTown = false;
    uint8_t width = 16;
    uint8_t height = 16;
    uint8_t playerX = 0;
    uint8_t playerY = 0;
    uint8_t overworldX = 0;
    uint8_t overworldY = 0;
    uint8_t facing = 0; // 0=N, 1=E, 2=S, 3=W
    std::vector<MapCellKind> cells{};
    std::vector<PlanetLandmark> landmarks{};
    uint8_t terrainWidth = 0;
    uint8_t terrainHeight = 0;
    std::vector<uint8_t> terrainCells{};
};

// Fog-of-war Automap tracker inspired by SEGA AGES Phantasy Star
class AutomapTracker {
public:
    AutomapTracker(uint8_t w = 16, uint8_t h = 16) : width_(w), height_(h), cells_(w * h, MapCellKind::Unexplored) {}

    void markVisited(uint8_t x, uint8_t y, MapCellKind kind = MapCellKind::Floor) {
        if (x < width_ && y < height_) {
            cells_[static_cast<size_t>(y) * width_ + x] = kind;
            playerX_ = x;
            playerY_ = y;
        }
    }

    void setOverworldPos(uint8_t x, uint8_t y) noexcept {
        overworldX_ = x;
        overworldY_ = y;
    }

    void setLocalTerrain(uint8_t w, uint8_t h, std::vector<uint8_t> terrain) {
        terrainWidth_ = w;
        terrainHeight_ = h;
        terrainCells_ = std::move(terrain);
    }

    void markPoi(uint8_t x, uint8_t y, MapCellKind poi) {
        if (x < width_ && y < height_) {
            cells_[static_cast<size_t>(y) * width_ + x] = poi;
        }
    }

    AutomapSnapshot snapshot(
        std::string planet,
        std::string area,
        int32_t floor,
        bool dungeon,
        uint8_t facing,
        std::vector<PlanetLandmark> landmarks = {},
        bool town = false
    ) const {
        return AutomapSnapshot{
            std::move(planet), std::move(area), floor, dungeon, town,
            width_, height_, playerX_, playerY_, overworldX_, overworldY_, facing, cells_, std::move(landmarks),
            terrainWidth_, terrainHeight_, terrainCells_
        };
    }

    size_t exploredCount() const noexcept {
        size_t n = 0;
        for (auto c : cells_) if (c != MapCellKind::Unexplored) n++;
        return n;
    }

private:
    uint8_t width_;
    uint8_t height_;
    uint8_t playerX_ = 0;
    uint8_t playerY_ = 0;
    uint8_t overworldX_ = 0;
    uint8_t overworldY_ = 0;
    uint8_t terrainWidth_ = 0;
    uint8_t terrainHeight_ = 0;
    std::vector<MapCellKind> cells_;
    std::vector<uint8_t> terrainCells_;
};

struct BattleRewardResult {
    uint32_t xp = 0;
    uint32_t mesetas = 0;
};

// Post-battle reward hook applying deterministic 0.5x / 1x / 2x / 4x multipliers with native game caps
class RewardHooks {
public:
    static uint32_t nativeCapForGame(algol::core::GameId game) noexcept {
        return (game == algol::core::GameId::PS1) ? 65535u : 9999999u;
    }

    static BattleRewardResult applyBattleRewards(
        algol::core::GameId game,
        uint32_t baseXp,
        uint32_t baseMesetas,
        const algol::core::UserSettings& settings
    ) noexcept {
        const uint32_t cap = nativeCapForGame(game);
        return BattleRewardResult{
            algol::core::applyRewardMultiplier(baseXp, settings.xpMultiplier, cap),
            algol::core::applyRewardMultiplier(baseMesetas, settings.mesetaMultiplier, cap)
        };
    }
};

} // namespace algol::hooks
