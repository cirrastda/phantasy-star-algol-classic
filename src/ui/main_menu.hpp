#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace algol::ui {

enum class MainMenuAction : uint8_t {
    StartClassicMode,
    StartPS1,
    StartPS2,
    StartPS4,
    OpenOptions,
    ExitGame
};

struct MainMenuItem {
    MainMenuAction action;
    std::string localeKey;
    bool enabled;
};

struct RomAvailability {
    bool ps1Ready = false;
    bool ps2Ready = false;
    bool ps4Ready = false;
    bool trilogyReady() const noexcept { return ps1Ready && ps2Ready && ps4Ready; }
};

class MainMenuController {
public:
    static std::vector<MainMenuItem> buildItems(const RomAvailability& avail) {
        return {
            { MainMenuAction::StartClassicMode, "menu.classic_mode", avail.trilogyReady() },
            { MainMenuAction::StartPS1,         "menu.play_ps1",     avail.ps1Ready },
            { MainMenuAction::StartPS2,         "menu.play_ps2",     avail.ps2Ready },
            { MainMenuAction::StartPS4,         "menu.play_ps4",     avail.ps4Ready },
            { MainMenuAction::OpenOptions,      "menu.options",      true },
            { MainMenuAction::ExitGame,         "menu.exit",         true },
        };
    }
};

} // namespace algol::ui
