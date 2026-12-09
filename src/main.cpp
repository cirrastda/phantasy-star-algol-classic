#include <iostream>
#include "core/settings.hpp"
#include "core/classic_mode.hpp"
#include "hud/layout_calculator.hpp"

int main() {
    algol::core::UserSettings settings{};
    const auto layout = algol::hud::computeScreenLayout(
        1920, 1080, settings.aspectRatio, settings.showMaps, settings.fullscreenMapOpacity
    );

    std::cout << "Phantasy Star Algol Classic — Native Windows Recomp Runtime (Bootstrap)\n";
    std::cout << "4:3 Left Viewport: " << layout.gameViewport.width << "x" << layout.gameViewport.height
              << " | Right Sidebar: " << layout.sidebarRect.width << "x" << layout.sidebarRect.height << "\n";
    return 0;
}
