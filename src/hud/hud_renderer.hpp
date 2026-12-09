#pragma once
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
    uint8_t meta = 0; // MapCellKind or facing direction
};

struct HudDrawList {
    ScreenLayout layout{};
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
                0
            });

            const int32_t rowHeight = 72;
            int32_t yOffset = out.layout.partyStatusRect.y + 36;
            for (const auto& m : party.members) {
                if (!m.active) continue;
                out.commands.push_back(HudDrawCommand{
                    HudCommandKind::PartyMemberCard,
                    Rect{ out.layout.partyStatusRect.x + 12, yOffset, out.layout.partyStatusRect.width - 24, rowHeight - 8 },
                    1.0f,
                    m.name + " LV" + std::to_string(m.level) + " HP:" + std::to_string(m.hp) + "/" + std::to_string(m.maxHp),
                    static_cast<uint8_t>(m.ailment)
                });
                yOffset += rowHeight;
            }
        }

        // Automap rendering:
        // - In 4:3 (if showMaps): opaque cutout in the bottom-right sidebar
        // - In 16:9 (if showMaps): floating translucent overlay in top-right corner
        if (out.layout.automapVisible) {
            const float alpha = out.layout.automapTranslucent ? out.layout.automapOpacity : 1.0f;
            out.commands.push_back(HudDrawCommand{
                HudCommandKind::AutomapPanel,
                out.layout.automapRect,
                alpha,
                map.planetName + " - " + map.areaName,
                static_cast<uint8_t>(map.isDungeon ? 1 : 0)
            });

            if (map.width > 0 && map.height > 0 && map.cells.size() == static_cast<size_t>(map.width) * map.height) {
                const int32_t cellW = std::max(4, (out.layout.automapRect.width - 24) / map.width);
                const int32_t cellH = std::max(4, (out.layout.automapRect.height - 48) / map.height);
                const int32_t baseX = out.layout.automapRect.x + 12;
                const int32_t baseY = out.layout.automapRect.y + 32;

                for (uint8_t y = 0; y < map.height; ++y) {
                    for (uint8_t x = 0; x < map.width; ++x) {
                        const auto cell = map.cells[static_cast<size_t>(y) * map.width + x];
                        if (cell == algol::hooks::MapCellKind::Unexplored) continue;
                        out.commands.push_back(HudDrawCommand{
                            HudCommandKind::AutomapCell,
                            Rect{ baseX + x * cellW, baseY + y * cellH, cellW, cellH },
                            alpha,
                            "",
                            static_cast<uint8_t>(cell)
                        });
                    }
                }

                out.commands.push_back(HudDrawCommand{
                    HudCommandKind::AutomapPlayerMarker,
                    Rect{ baseX + map.playerX * cellW, baseY + map.playerY * cellH, cellW, cellH },
                    alpha,
                    "PLAYER",
                    map.facing
                });
            }
        }

        return out;
    }
};

} // namespace algol::hud
