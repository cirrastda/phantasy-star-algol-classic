#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>
#include "core/settings.hpp"
#include "hud/layout_calculator.hpp"
#include "hooks/game_ram_hooks.hpp"

namespace algol::hud {

enum class HudCommandKind : uint8_t {
    PanelBackground,
    PartyMemberCard,
    AutomapPanel,
    AutomapCell,
    AutomapPlayerMarker
};

struct HudDrawCommand {
    HudCommandKind kind = HudCommandKind::PanelBackground;
    Rect rect{};
    float opacity = 1.0f;
    std::string label{};
    uint8_t meta = 0; // MapCellKind, facing direction, or member active flag
    algol::hooks::PartyMemberStatus member{};
};

struct HudDrawList {
    ScreenLayout layout{};
    uint32_t mesetas = 0;
    algol::hooks::AutomapSnapshot automap{};
    std::vector<HudDrawCommand> commands{};
};

class SegaAgesHudRenderer {
public:
    static HudDrawList buildFrame(
        int32_t windowWidth,
        int32_t windowHeight,
        const algol::core::UserSettings& settings,
        const algol::hooks::PartyStatusSnapshot& party,
        const algol::hooks::AutomapSnapshot& map
    ) {
        HudDrawList out{};
        out.mesetas = party.mesetas;
        out.automap = map;
        out.layout = computeScreenLayout(
            windowWidth,
            windowHeight,
            settings.aspectRatio,
            settings.showMaps,
            settings.fullscreenMapOpacity
        );

        // In 4:3 mode, anchor game LEFT and render Party Status on the RIGHT sidebar
        if (out.layout.sidebarVisible) {
            out.commands.push_back(HudDrawCommand{
                HudCommandKind::PanelBackground,
                out.layout.partyStatusRect,
                1.0f,
                "PARTY_STATUS",
                0,
                {}
            });

            const int32_t availH = std::max(120, out.layout.partyStatusRect.height - 56);
            const int32_t rowHeight = std::min(78, availH / 4);
            int32_t yOffset = out.layout.partyStatusRect.y + 44;

            for (size_t i = 0; i < party.members.size() && i < 4; ++i) {
                const auto& m = party.members[i];
                out.commands.push_back(HudDrawCommand{
                    HudCommandKind::PartyMemberCard,
                    Rect{ out.layout.partyStatusRect.x + 12, yOffset, out.layout.partyStatusRect.width - 24, rowHeight - 6 },
                    1.0f,
                    m.active
                        ? (m.name + " LV " + std::to_string(m.level) + "  HP " + std::to_string(m.hp) + "/" + std::to_string(m.maxHp) +
                           "  MP " + std::to_string(m.mp) + "/" + std::to_string(m.maxMp))
                        : (m.name + "  ---"),
                    m.active ? static_cast<uint8_t>(1) : static_cast<uint8_t>(0),
                    m
                });
                yOffset += rowHeight;
            }
        }

        // Automap rendering:
        // - In 4:3 (if showMaps): opaque cutout in the bottom-right sidebar
        // - In 16:9 (if showMaps): floating translucent overlay in top-right corner
        if (out.layout.automapVisible) {
            const float alpha = out.layout.automapTranslucent ? out.layout.automapOpacity : 1.0f;
            const std::string mapTitle = map.planetName + " - " + map.areaName +
                (map.isDungeon ? (" B" + std::to_string(map.floor) + "F") : " (Overworld)");

            out.commands.push_back(HudDrawCommand{
                HudCommandKind::AutomapPanel,
                out.layout.automapRect,
                alpha,
                mapTitle,
                static_cast<uint8_t>(map.isDungeon ? 1 : 0),
                {}
            });

            if (map.width > 0 && map.height > 0 && map.cells.size() == static_cast<size_t>(map.width) * map.height) {
                const int32_t padX = 16;
                const int32_t padTop = 34;
                const int32_t cellSize = std::max(
                    4,
                    std::min((out.layout.automapRect.width - padX * 2) / map.width,
                             (out.layout.automapRect.height - padTop - 16) / map.height)
                );
                const int32_t gridW = cellSize * map.width;
                const int32_t baseX = out.layout.automapRect.x + (out.layout.automapRect.width - gridW) / 2;
                const int32_t baseY = out.layout.automapRect.y + padTop;

                for (uint8_t y = 0; y < map.height; ++y) {
                    for (uint8_t x = 0; x < map.width; ++x) {
                        const auto cell = map.cells[static_cast<size_t>(y) * map.width + x];
                        if (cell == algol::hooks::MapCellKind::Unexplored) continue;
                        out.commands.push_back(HudDrawCommand{
                            HudCommandKind::AutomapCell,
                            Rect{ baseX + x * cellSize, baseY + y * cellSize, cellSize - 1, cellSize - 1 },
                            alpha,
                            "",
                            static_cast<uint8_t>(cell),
                            {}
                        });
                    }
                }

                out.commands.push_back(HudDrawCommand{
                    HudCommandKind::AutomapPlayerMarker,
                    Rect{ baseX + map.playerX * cellSize, baseY + map.playerY * cellSize, cellSize - 1, cellSize - 1 },
                    alpha,
                    "PLAYER",
                    map.facing,
                    {}
                });
            }
        }

        return out;
    }
};

} // namespace algol::hud
