#pragma once
#include <cstdint>
#include <string>

namespace algol::core {

enum class GameId {
    PS1,
    PS2,
    PS4
};

enum class PlayMode {
    Individual,
    ClassicTrilogy
};

enum class GraphicStyle {
    Original,   // Default: native style per game
    PS1,        // Master System 8-bit
    PS2,        // Early Mega Drive 16-bit
    PS4,        // Late Mega Drive 16-bit
    PS2Remake,  // Sega Ages 2500 Generation:2 inspired
    Classic     // Modern HD-2D / Sea of Stars inspired pixel-locked lighting
};

enum class ScanlinePreset {
    Off,
    Subtle,
    Classic,
    Strong
};

enum class AspectRatio {
    Ratio4x3,   // Game anchored LEFT + Right sidebar (Party Status + Automap)
    Ratio16x9   // Fullscreen widescreen + Floating translucent Automap (if enabled)
};

enum class Language {
    PtBR,
    EnUS,
    JaJP
};

struct UserSettings {
    Language language = Language::PtBR;
    GraphicStyle graphicStyle = GraphicStyle::Original;
    ScanlinePreset scanlines = ScanlinePreset::Off;
    bool sharpen = false;
    AspectRatio aspectRatio = AspectRatio::Ratio4x3;
    bool showMaps = true;
    float fullscreenMapOpacity = 0.65f;
    double xpMultiplier = 1.0;      // Allowed: 0.5, 1.0, 2.0, 4.0
    double mesetaMultiplier = 1.0;  // Allowed: 0.5, 1.0, 2.0, 4.0
};

// Applies XP or Meseta multiplier with deterministic rounding and minimum-1 floor when base > 0.
uint32_t applyRewardMultiplier(uint32_t baseValue, double multiplier, uint32_t maxCap = 9999999u);
bool isAllowedMultiplier(double multiplier);

} // namespace algol::core
