#pragma once
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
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
    PS1Remake,  // Sega Ages 2500 Generation:1 inspired
    PS2Remake,  // Sega Ages 2500 Generation:2 inspired
    Classic     // Modern HD-2D pixel-locked lighting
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

enum class SoundMode {
    Original,   // Default: native audio per game/ROM
    AlwaysPsg,  // Force SN76489 PSG
    AlwaysFm    // Force YM2413 / FM synthesis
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
    SoundMode soundMode = SoundMode::Original;
    bool autosaveEnabled = true;

    bool operator==(const UserSettings& o) const noexcept {
        return language == o.language &&
               graphicStyle == o.graphicStyle &&
               scanlines == o.scanlines &&
               sharpen == o.sharpen &&
               aspectRatio == o.aspectRatio &&
               showMaps == o.showMaps &&
               std::abs(fullscreenMapOpacity - o.fullscreenMapOpacity) < 1e-4f &&
               xpMultiplier == o.xpMultiplier &&
               mesetaMultiplier == o.mesetaMultiplier &&
               soundMode == o.soundMode &&
               autosaveEnabled == o.autosaveEnabled;
    }
    bool operator!=(const UserSettings& o) const noexcept { return !(*this == o); }
};

// Applies XP or Meseta multiplier with deterministic rounding and minimum-1 floor when base > 0.
uint32_t applyRewardMultiplier(uint32_t baseValue, double multiplier, uint32_t maxCap = 9999999u);
bool isAllowedMultiplier(double multiplier);

inline bool saveUserSettings(const UserSettings& s, const std::filesystem::path& path) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream ofs(path, std::ios::trunc);
    if (!ofs) return false;
    ofs << "{\n"
        << "  \"version\": 1,\n"
        << "  \"language\": " << static_cast<int>(s.language) << ",\n"
        << "  \"graphicStyle\": " << static_cast<int>(s.graphicStyle) << ",\n"
        << "  \"scanlines\": " << static_cast<int>(s.scanlines) << ",\n"
        << "  \"sharpen\": " << (s.sharpen ? "true" : "false") << ",\n"
        << "  \"aspectRatio\": " << static_cast<int>(s.aspectRatio) << ",\n"
        << "  \"showMaps\": " << (s.showMaps ? "true" : "false") << ",\n"
        << "  \"fullscreenMapOpacity\": " << s.fullscreenMapOpacity << ",\n"
        << "  \"xpMultiplier\": " << s.xpMultiplier << ",\n"
        << "  \"mesetaMultiplier\": " << s.mesetaMultiplier << ",\n"
        << "  \"soundMode\": " << static_cast<int>(s.soundMode) << ",\n"
        << "  \"autosaveEnabled\": " << (s.autosaveEnabled ? "true" : "false") << "\n"
        << "}\n";
    return ofs.good();
}

inline bool loadUserSettings(UserSettings& s, const std::filesystem::path& path) {
    std::ifstream ifs(path);
    if (!ifs) return false;
    std::stringstream ss;
    ss << ifs.rdbuf();
    const std::string text = ss.str();

    auto findVal = [&](const char* key) -> std::string {
        const std::string needle = std::string("\"") + key + "\"";
        const size_t kpos = text.find(needle);
        if (kpos == std::string::npos) return {};
        const size_t colon = text.find(':', kpos + needle.size());
        if (colon == std::string::npos) return {};
        size_t start = colon + 1;
        while (start < text.size() && (text[start] == ' ' || text[start] == '\t' || text[start] == '\r' || text[start] == '\n')) start++;
        size_t end = start;
        while (end < text.size() && text[end] != ',' && text[end] != '}' && text[end] != '\r' && text[end] != '\n') end++;
        return text.substr(start, end - start);
    };

    auto parseInt = [&](const char* key, int minV, int maxV, int& out) {
        const std::string v = findVal(key);
        if (v.empty()) return;
        try {
            const int n = std::stoi(v);
            if (n >= minV && n <= maxV) out = n;
        } catch (...) {}
    };
    auto parseBool = [&](const char* key, bool& out) {
        const std::string v = findVal(key);
        if (v == "true") out = true;
        else if (v == "false") out = false;
    };
    auto parseDouble = [&](const char* key, double& out) {
        const std::string v = findVal(key);
        if (v.empty()) return;
        try { out = std::stod(v); } catch (...) {}
    };

    int n = 0;
    n = static_cast<int>(s.language);     parseInt("language", 0, 2, n);     s.language = static_cast<Language>(n);
    n = static_cast<int>(s.graphicStyle); parseInt("graphicStyle", 0, 6, n); s.graphicStyle = static_cast<GraphicStyle>(n);
    n = static_cast<int>(s.scanlines);    parseInt("scanlines", 0, 3, n);    s.scanlines = static_cast<ScanlinePreset>(n);
    parseBool("sharpen", s.sharpen);
    n = static_cast<int>(s.aspectRatio);  parseInt("aspectRatio", 0, 1, n);  s.aspectRatio = static_cast<AspectRatio>(n);
    parseBool("showMaps", s.showMaps);
    double op = s.fullscreenMapOpacity;
    parseDouble("fullscreenMapOpacity", op);
    if (op >= 0.1 && op <= 1.0) s.fullscreenMapOpacity = static_cast<float>(op);
    double xm = s.xpMultiplier;
    parseDouble("xpMultiplier", xm);
    if (isAllowedMultiplier(xm)) s.xpMultiplier = xm;
    double mm = s.mesetaMultiplier;
    parseDouble("mesetaMultiplier", mm);
    if (isAllowedMultiplier(mm)) s.mesetaMultiplier = mm;
    n = static_cast<int>(s.soundMode);    parseInt("soundMode", 0, 2, n);    s.soundMode = static_cast<SoundMode>(n);
    parseBool("autosaveEnabled", s.autosaveEnabled);
    return true;
}

} // namespace algol::core
