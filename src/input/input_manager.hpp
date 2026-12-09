#pragma once
#include <cstdint>

namespace algol::input {

enum ButtonMask : uint32_t {
    None       = 0,
    Up         = 1u << 0,
    Down       = 1u << 1,
    Left       = 1u << 2,
    Right      = 1u << 3,
    ActionA    = 1u << 4,  // SMS Button 1 / MD A
    ActionB    = 1u << 5,  // SMS Button 2 / MD B
    ActionC    = 1u << 6,  // MD C
    Start      = 1u << 7,  // SMS Pause (NMI) / MD Start
    ToggleMap  = 1u << 8,  // Algol shortcut: Exibir Mapas Sim/Não
    OpenMenu   = 1u << 9,  // Algol shortcut: In-game Options Menu
    QuickSave  = 1u << 10,
    QuickLoad  = 1u << 11
};

class InputState {
public:
    uint32_t current = 0;
    uint32_t previous = 0;

    void setMask(uint32_t mask) noexcept {
        previous = current;
        current = mask;
    }

    bool isHeld(ButtonMask btn) const noexcept { return (current & btn) != 0u; }
    bool isJustPressed(ButtonMask btn) const noexcept { return ((current & btn) != 0u) && ((previous & btn) == 0u); }

    // Encodes active-low Sega Master System Port 0xDC (Up, Down, Left, Right, B1, B2)
    uint8_t toSmsPortDC() const noexcept {
        uint8_t port = 0xFFu;
        if (isHeld(Up))      port &= static_cast<uint8_t>(~(1u << 0));
        if (isHeld(Down))    port &= static_cast<uint8_t>(~(1u << 1));
        if (isHeld(Left))    port &= static_cast<uint8_t>(~(1u << 2));
        if (isHeld(Right))   port &= static_cast<uint8_t>(~(1u << 3));
        if (isHeld(ActionA)) port &= static_cast<uint8_t>(~(1u << 4));
        if (isHeld(ActionB)) port &= static_cast<uint8_t>(~(1u << 5));
        return port;
    }

    // Encodes active-low Mega Drive 3-button state (TH=1: 01CBRLDU, TH=0: 00SA00DU)
    uint8_t toMegaDriveData(bool thHigh) const noexcept {
        uint8_t v = 0x3Fu;
        if (isHeld(Up))   v &= static_cast<uint8_t>(~(1u << 0));
        if (isHeld(Down)) v &= static_cast<uint8_t>(~(1u << 1));
        if (thHigh) {
            if (isHeld(Left))    v &= static_cast<uint8_t>(~(1u << 2));
            if (isHeld(Right))   v &= static_cast<uint8_t>(~(1u << 3));
            if (isHeld(ActionB)) v &= static_cast<uint8_t>(~(1u << 4));
            if (isHeld(ActionC)) v &= static_cast<uint8_t>(~(1u << 5));
            return static_cast<uint8_t>(0x40u | v);
        } else {
            v &= static_cast<uint8_t>(~0x0Cu); // Bits 2 and 3 low when TH=0
            if (isHeld(ActionA)) v &= static_cast<uint8_t>(~(1u << 4));
            if (isHeld(Start))   v &= static_cast<uint8_t>(~(1u << 5));
            return v;
        }
    }
};

} // namespace algol::input
