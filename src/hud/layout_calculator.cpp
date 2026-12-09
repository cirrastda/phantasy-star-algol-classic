#include "hud/layout_calculator.hpp"
#include <algorithm>

namespace algol::hud {

ScreenLayout computeScreenLayout(
    int32_t windowWidth,
    int32_t windowHeight,
    algol::core::AspectRatio aspectRatio,
    bool showMaps,
    float fullscreenMapOpacity
) {
    ScreenLayout layout{};

    if (aspectRatio == algol::core::AspectRatio::Ratio4x3) {
        const int32_t idealGameWidth = std::min(windowWidth, (windowHeight * 4) / 3);
        const int32_t sidebarWidth = std::max(0, windowWidth - idealGameWidth);

        // Game anchored to the LEFT side of the screen
        layout.gameViewport = { 0, 0, idealGameWidth, windowHeight };

        // Right panel holds Party Status (top) + Automap (bottom, when enabled)
        layout.sidebarRect = { idealGameWidth, 0, sidebarWidth, windowHeight };
        layout.sidebarVisible = sidebarWidth > 0;

        if (layout.sidebarVisible) {
            const int32_t halfHeight = windowHeight / 2;
            layout.partyStatusRect = { idealGameWidth, 0, sidebarWidth, showMaps ? halfHeight : windowHeight };
            if (showMaps) {
                layout.automapRect = { idealGameWidth, halfHeight, sidebarWidth, windowHeight - halfHeight };
                layout.automapVisible = true;
                layout.automapTranslucent = false;
                layout.automapOpacity = 1.0f;
            }
        }
    } else {
        // 16:9 Full Screen
        layout.gameViewport = { 0, 0, windowWidth, windowHeight };
        layout.sidebarVisible = false;

        if (showMaps) {
            const int32_t margin = 24;
            const int32_t mapW = std::max(180, windowWidth / 5);
            const int32_t mapH = std::max(180, windowHeight / 3);
            layout.automapRect = { windowWidth - mapW - margin, margin, mapW, mapH };
            layout.automapVisible = true;
            layout.automapTranslucent = true;
            layout.automapOpacity = std::clamp(fullscreenMapOpacity, 0.1f, 1.0f);
        }
    }

    return layout;
}

} // namespace algol::hud
