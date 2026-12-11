#pragma once
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#include <cstdint>
#include "input/input_manager.hpp"

namespace algol::input {

// Unified Windows Joystick / Gamepad Poller:
// 1. XInput (Xbox 360 / One / Series / 8BitDo X-Input) via dynamic DLL load
// 2. WinMM joyGetPosEx (DualSense / DualShock 4 / Switch Pro / Generic USB HID / D-Input)
class Win32JoystickPoller {
public:
    Win32JoystickPoller() {
        loadXInput();
    }

    ~Win32JoystickPoller() {
        if (xinputDll_) {
            FreeLibrary(xinputDll_);
            xinputDll_ = nullptr;
        }
    }

    uint32_t pollMask() const noexcept {
        uint32_t mask = 0u;
        mask |= pollXInput();
        mask |= pollWinMmJoysticks();
        return mask;
    }

private:
    struct XInputGamepad {
        uint16_t wButtons;
        uint8_t bLeftTrigger;
        uint8_t bRightTrigger;
        int16_t sThumbLX;
        int16_t sThumbLY;
        int16_t sThumbRX;
        int16_t sThumbRY;
    };
    struct XInputState {
        uint32_t dwPacketNumber;
        XInputGamepad Gamepad;
    };
    using FnXInputGetState = uint32_t (WINAPI*)(uint32_t, XInputState*);

    HMODULE xinputDll_ = nullptr;
    FnXInputGetState fnXInputGetState_ = nullptr;

    void loadXInput() noexcept {
        for (const wchar_t* dll : { L"xinput1_4.dll", L"xinput9_1_0.dll", L"xinput1_3.dll" }) {
            xinputDll_ = LoadLibraryW(dll);
            if (xinputDll_) {
                fnXInputGetState_ = reinterpret_cast<FnXInputGetState>(
                    GetProcAddress(xinputDll_, "XInputGetState")
                );
                if (fnXInputGetState_) return;
                FreeLibrary(xinputDll_);
                xinputDll_ = nullptr;
            }
        }
    }

    uint32_t pollXInput() const noexcept {
        if (!fnXInputGetState_) return 0u;
        uint32_t mask = 0u;
        constexpr int16_t kDeadzone = 8000;

        for (uint32_t i = 0; i < 4u; ++i) {
            XInputState st{};
            if (fnXInputGetState_(i, &st) != ERROR_SUCCESS) continue;

            const uint16_t b = st.Gamepad.wButtons;
            if ((b & 0x0001u) || st.Gamepad.sThumbLY >  kDeadzone) mask |= Up;
            if ((b & 0x0002u) || st.Gamepad.sThumbLY < -kDeadzone) mask |= Down;
            if ((b & 0x0004u) || st.Gamepad.sThumbLX < -kDeadzone) mask |= Left;
            if ((b & 0x0008u) || st.Gamepad.sThumbLX >  kDeadzone) mask |= Right;

            if (b & 0x1000u) mask |= ActionA;   // Xbox A
            if (b & 0x2000u) mask |= ActionB;   // Xbox B
            if (b & 0x4000u) mask |= ActionC;   // Xbox X
            if (b & 0x0010u) mask |= Start;     // Start / Options (MD Start or SMS PAUSE)
            if (b & 0x0020u) mask |= OpenMenu;  // Back / Select / Share (equivalent to ESC -> Algol Menu)
            if (b & 0x0300u) mask |= ToggleMap; // LB / RB -> Automap toggle
        }
        return mask;
    }

    uint32_t pollWinMmJoysticks() const noexcept {
        uint32_t mask = 0u;
        const UINT numDevs = joyGetNumDevs();
        const UINT limit = numDevs < 4u ? numDevs : 4u;

        for (UINT id = 0; id < limit; ++id) {
            JOYINFOEX ji{};
            ji.dwSize = sizeof(JOYINFOEX);
            ji.dwFlags = JOY_RETURNX | JOY_RETURNY | JOY_RETURNPOV | JOY_RETURNBUTTONS;
            if (joyGetPosEx(id, &ji) != JOYERR_NOERROR) continue;

            // Analog stick (0..65535, center ~32767, 25% deadzone)
            if (ji.dwYpos < 20000u) mask |= Up;
            if (ji.dwYpos > 45535u) mask |= Down;
            if (ji.dwXpos < 20000u) mask |= Left;
            if (ji.dwXpos > 45535u) mask |= Right;

            // POV Hat (in hundredths of a degree: 0=Up, 9000=Right, 18000=Down, 27000=Left)
            if (ji.dwPOV != JOY_POVCENTERED) {
                const DWORD pov = ji.dwPOV;
                if (pov >= 31500u || pov <= 4500u)  mask |= Up;
                if (pov >= 4500u  && pov <= 13500u) mask |= Right;
                if (pov >= 13500u && pov <= 22500u) mask |= Down;
                if (pov >= 22500u && pov <= 31500u) mask |= Left;
            }

            // Standard Gamepad button indices (0=A, 1=B, 2=X, 4/5=L1/R1, 8=Select/Share, 9=Start/Options)
            if (ji.dwButtons & (1u << 0)) mask |= ActionA;
            if (ji.dwButtons & (1u << 1)) mask |= ActionB;
            if (ji.dwButtons & (1u << 2)) mask |= ActionC;
            if (ji.dwButtons & ((1u << 4) | (1u << 5))) mask |= ToggleMap;
            if (ji.dwButtons & (1u << 8)) mask |= OpenMenu; // Select / Share -> Algol Pause/Options Menu (ESC)
            if (ji.dwButtons & (1u << 9)) mask |= Start;    // Start / Options -> MD Start / SMS PAUSE
        }
        return mask;
    }
};

} // namespace algol::input

#endif // _WIN32
