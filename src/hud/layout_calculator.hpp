#pragma once
#include <cstdint>
#include "core/settings.hpp"

namespace algol::hud {

struct Rect {
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;
};

struct ScreenLayout {
    Rect gameViewport{};
    Rect sidebarRect{};
    Rect partyStatusRect{};
    Rect automapRect{};
    bool sidebarVisible = false;
    bool automapVisible = false;
    bool automapTranslucent = false;
    float automapOpacity = 1.0f;
};

// Computes Sega Ages-inspired 4:3 left-anchored layout + right HUD/map sidebar,
// or 16:9 full-screen layout with optional floating translucent automap.
ScreenLayout computeScreenLayout(
    int32_t windowWidth,
    int32_t windowHeight,
    algol::core::AspectRatio aspectRatio,
    bool showMaps,
    float fullscreenMapOpacity = 0.65f
);

} // namespace algol::hud
