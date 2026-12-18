#pragma once
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "graphics/vdp_layers.hpp"
#include "hud/hud_renderer.hpp"
#include "input/input_manager.hpp"
#include "ui/in_game_menu.hpp"

namespace algol::platform {

class Win32Window {
public:
    Win32Window() {
        Gdiplus::GdiplusStartupInput gsi{};
        Gdiplus::GdiplusStartup(&gdipToken_, &gsi, nullptr);
    }

    ~Win32Window() {
        destroy();
        if (cachedSidebarDc_) { DeleteDC(cachedSidebarDc_); cachedSidebarDc_ = nullptr; }
        if (cachedSidebarBmp_) { DeleteObject(cachedSidebarBmp_); cachedSidebarBmp_ = nullptr; }
        if (cachedHudDc_) { DeleteDC(cachedHudDc_); cachedHudDc_ = nullptr; }
        if (cachedHudBmp_) { DeleteObject(cachedHudBmp_); cachedHudBmp_ = nullptr; }
        for (auto& logo : producerLogos_) logo.reset();
        splashImg_.reset();
        menuBgImg_.reset();
        portraits_.clear();
        if (gdipToken_) {
            Gdiplus::GdiplusShutdown(gdipToken_);
            gdipToken_ = 0;
        }
    }

    bool create(const wchar_t* title, int32_t width, int32_t height) {
        HINSTANCE hInst = GetModuleHandleW(nullptr);
        const wchar_t* clsName = L"AlgolClassicWindowClass";

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = wndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        wc.lpszClassName = clsName;
        RegisterClassExW(&wc);

        RECT rc{ 0, 0, width, height };
        AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);

        hwnd_ = CreateWindowExW(
            0, clsName, title, WS_OVERLAPPEDWINDOW | WS_VISIBLE,
            CW_USEDEFAULT, CW_USEDEFAULT,
            rc.right - rc.left, rc.bottom - rc.top,
            nullptr, nullptr, hInst, this
        );
        if (!hwnd_) return false;
        width_ = width;
        height_ = height;
        running_ = true;

        createFonts();
        loadArtAssets();
        return true;
    }

    void destroy() {
        if (fontTitle_) { DeleteObject(fontTitle_); fontTitle_ = nullptr; }
        if (fontMenu_)  { DeleteObject(fontMenu_);  fontMenu_ = nullptr; }
        if (fontSmall_) { DeleteObject(fontSmall_); fontSmall_ = nullptr; }
        if (backDc_)    { DeleteDC(backDc_);        backDc_ = nullptr; }
        if (backBmp_)   { DeleteObject(backBmp_);   backBmp_ = nullptr; }
        if (hwnd_)      { DestroyWindow(hwnd_);     hwnd_ = nullptr; }
        running_ = false;
    }

    bool pumpMessages() {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running_ = false;
                return false;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return running_;
    }

    uint32_t pollInputMask() const noexcept {
        if (!hwnd_ || GetForegroundWindow() != hwnd_) return 0u;
        uint32_t mask = 0u;
        const auto down = [](int vk) -> bool { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
        if (down(VK_UP)    || down('W')) mask |= algol::input::Up;
        if (down(VK_DOWN)  || down('S')) mask |= algol::input::Down;
        if (down(VK_LEFT)  || down('A')) mask |= algol::input::Left;
        if (down(VK_RIGHT) || down('D')) mask |= algol::input::Right;
        if (down('Z') || down(VK_SPACE))  mask |= algol::input::ActionA;
        if (down(VK_RETURN))              mask |= algol::input::ActionA | algol::input::Start;
        if (down('X') || down(VK_BACK))   mask |= algol::input::ActionB;
        if (down('C'))                    mask |= algol::input::ActionC;
        if (down('P'))                    mask |= algol::input::Start;
        if (down('M'))                    mask |= algol::input::ToggleMap;
        if (down(VK_ESCAPE))              mask |= algol::input::OpenMenu;
        return mask;
    }

    void injectKeyJustPressed(int vk) noexcept {
        injectedKeys_[vk & 0xFF] = true;
    }

    bool consumeKeyJustPressed(int vk) noexcept {
        const int idx = vk & 0xFF;
        if (injectedKeys_[idx]) {
            injectedKeys_[idx] = false;
            return true;
        }
        const bool isDown = (hwnd_ && GetForegroundWindow() == hwnd_ && (GetAsyncKeyState(vk) & 0x8000) != 0);
        const bool prev = prevKeys_[idx];
        prevKeys_[idx] = isDown;
        return isDown && !prev;
    }

    void setTitle(const wchar_t* title) noexcept {
        if (hwnd_) SetWindowTextW(hwnd_, title);
    }

    // Producer Logos Splash Sequence (matching ../diguinho-run: Cirrastec -> Canal do Dudu -> Cirras Retro Games)
    void presentProducerLogo(int logoIdx, float progress01) {
        HDC hdc = beginBackbuffer();
        if (!hdc) return;

        RECT full{ 0, 0, width_, height_ };
        fillSolid(hdc, full, RGB(0, 0, 0));

        Gdiplus::Graphics g(hdc);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);

        Gdiplus::Image* img = (logoIdx >= 0 && logoIdx < 3) ? producerLogos_[static_cast<size_t>(logoIdx)].get() : nullptr;
        if (img && img->GetLastStatus() == Gdiplus::Ok) {
            const float iw = static_cast<float>(img->GetWidth());
            const float ih = static_cast<float>(img->GetHeight());
            const float maxW = static_cast<float>(width_) * 0.45f;
            const float maxH = static_cast<float>(height_) * 0.50f;
            const float scale = std::min(maxW / std::max(1.0f, iw), maxH / std::max(1.0f, ih));
            const int dw = static_cast<int>(iw * scale);
            const int dh = static_cast<int>(ih * scale);
            const int dx = (width_ - dw) / 2;
            const int dy = (height_ - dh) / 2;
            g.DrawImage(img, dx, dy, dw, dh);
        }

        // Smooth fade-in (0..0.22 = 1.0s), hold (0.22..0.78 = 2.5s), fade-out (0.78..1.0 = 1.0s)
        float darkness = 0.0f;
        if (progress01 < 0.22f) darkness = 1.0f - (progress01 / 0.22f);
        else if (progress01 > 0.78f) darkness = (progress01 - 0.78f) / 0.22f;

        if (darkness > 0.01f) {
            const BYTE alpha = static_cast<BYTE>(std::clamp(darkness, 0.0f, 1.0f) * 255.0f);
            Gdiplus::SolidBrush fadeBr(Gdiplus::Color(alpha, 0, 0, 0));
            g.FillRectangle(&fadeBr, 0, 0, width_, height_);
        }

        flushBackbuffer();
    }

    // Animated Splash Screen (inspired by diguinho-run startup splash)
    void presentSplash(float progress01) {
        HDC hdc = beginBackbuffer();
        if (!hdc) return;

        RECT full{ 0, 0, width_, height_ };
        fillSolid(hdc, full, RGB(0, 0, 0));

        Gdiplus::Graphics g(hdc);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);

        if (splashImg_ && splashImg_->GetLastStatus() == Gdiplus::Ok) {
            g.DrawImage(splashImg_.get(), 0, 0, width_, height_);
        } else {
            drawPsPanel(g, 160, 180, width_ - 320, height_ - 360, false);
            SelectObject(hdc, fontTitle_);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(251, 191, 36));
            RECT tr{ 0, height_ / 2 - 40, width_, height_ / 2 + 40 };
            DrawTextW(hdc, L"PHANTASY STAR ALGOL CLASSIC", -1, &tr, DT_CENTER | DT_SINGLELINE);
        }

        // Smooth fade-in (0..0.18) and fade-out (0.82..1.0)
        float darkness = 0.0f;
        if (progress01 < 0.18f) darkness = 1.0f - (progress01 / 0.18f);
        else if (progress01 > 0.82f) darkness = (progress01 - 0.82f) / 0.18f;

        if (darkness > 0.01f) {
            const BYTE alpha = static_cast<BYTE>(std::clamp(darkness, 0.0f, 1.0f) * 255.0f);
            Gdiplus::SolidBrush fadeBr(Gdiplus::Color(alpha, 0, 0, 0));
            g.FillRectangle(&fadeBr, 0, 0, width_, height_);
        }

        // Subtle skip prompt
        SelectObject(hdc, fontSmall_);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(203, 213, 225));
        RECT skipRc{ 0, height_ - 42, width_, height_ - 14 };
        DrawTextW(hdc, L"PRESS ENTER / START / A TO CONTINUE", -1, &skipRc, DT_CENTER | DT_SINGLELINE);

        flushBackbuffer();
    }

    // Authentic Phantasy Star-style Cobalt-Blue RPG Main Menu
    void presentMainMenu(
        const std::vector<std::wstring>& items,
        int cursor,
        const algol::core::UserSettings& settings,
        const std::wstring& statusBanner = L""
    ) {
        HDC hdc = beginBackbuffer();
        if (!hdc) return;

        Gdiplus::Graphics g(hdc);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        drawMenuBackdrop(hdc, g);

        // Top Title Header Banner
        drawPsPanel(g, 56, 32, width_ - 112, 92, false);
        SetBkMode(hdc, TRANSPARENT);
        SelectObject(hdc, fontTitle_);
        SetTextColor(hdc, RGB(251, 191, 36));
        RECT titleRc{ 82, 42, width_ - 82, 86 };
        DrawTextW(hdc, L"PHANTASY STAR  ALGOL CLASSIC", -1, &titleRc, DT_LEFT | DT_SINGLELINE);

        SelectObject(hdc, fontSmall_);
        SetTextColor(hdc, RGB(125, 211, 252));
        RECT subRc{ 84, 86, width_ - 82, 114 };
        DrawTextW(hdc, L"PC STATIC RECOMPILATION  •  PALMA  |  MOTAVIA  |  DEZORIS", -1, &subRc, DT_LEFT | DT_SINGLELINE);

        // Left Panel: Command Menu (Classic Phantasy Star window)
        const int leftX = 56;
        const int leftY = 148;
        const int leftW = std::min(540, width_ / 2 - 40);
        const int leftH = static_cast<int>(items.size()) * 62 + 44;
        drawPsPanel(g, leftX, leftY, leftW, leftH, false);

        SelectObject(hdc, fontMenu_);
        int itemY = leftY + 22;
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            const bool sel = (i == cursor);
            if (sel) {
                Gdiplus::LinearGradientBrush hl(
                    Gdiplus::Point(leftX + 16, itemY),
                    Gdiplus::Point(leftX + leftW - 16, itemY + 48),
                    Gdiplus::Color(220, 37, 99, 235),
                    Gdiplus::Color(180, 14, 165, 233)
                );
                g.FillRectangle(&hl, leftX + 16, itemY, leftW - 32, 48);
                Gdiplus::Pen hlPen(Gdiplus::Color(255, 251, 191, 36), 2.0f);
                g.DrawRectangle(&hlPen, leftX + 16, itemY, leftW - 32, 48);
            }

            SetTextColor(hdc, sel ? RGB(254, 240, 138) : RGB(226, 232, 240));
            std::wstring label = (sel ? L"▸  " : L"    ") + items[i];
            RECT tr{ leftX + 28, itemY + 11, leftX + leftW - 24, itemY + 44 };
            DrawTextW(hdc, label.c_str(), -1, &tr, DT_LEFT | DT_SINGLELINE);
            itemY += 62;
        }

        // Right Panel: Selected Mode Info & Active Configuration
        const int rightX = leftX + leftW + 28;
        const int rightW = width_ - rightX - 56;
        if (rightW >= 280) {
            drawPsPanel(g, rightX, leftY, rightW, leftH, false);
            SelectObject(hdc, fontMenu_);
            SetTextColor(hdc, RGB(251, 191, 36));
            RECT infoHdr{ rightX + 22, leftY + 20, rightX + rightW - 22, leftY + 52 };
            DrawTextW(hdc, L"DETALHES DA SAGA", -1, &infoHdr, DT_LEFT | DT_SINGLELINE);

            SelectObject(hdc, fontSmall_);
            SetTextColor(hdc, RGB(226, 232, 240));
            const wchar_t* desc =
                cursor == 0 ? L"Jogue a trilogia completa em sequência:\nPS1 → Transição 1 → PS2 → Transição 2 → PS4 → Epílogo.\nCom transições narrativas editáveis e progresso salvo." :
                cursor == 1 ? L"Phantasy Star I (Master System — Z80)\nA jornada original de Alis Landale em Palma, Motavia e Dezoris.\nRenderização Mode 4 + HUD lateral + 7 Estilos Gráficos." :
                cursor == 2 ? L"Phantasy Star II (Mega Drive — Motorola 68000)\n1.000 anos após Alis: Rolf e Nei enfrentam o colapso de Mother Brain." :
                cursor == 3 ? L"Phantasy Star IV (Mega Drive — Motorola 68000)\nO Fim do Milênio: Chaz e Alys diante da Profunda Escuridão." :
                cursor == 4 ? L"Configure Estilo Gráfico (Original até Classic HD-2D),\nScanlines, Sharpen, 4:3/16:9, Mapas, XP/Mesetas e Idioma." :
                              L"Encerrar Phantasy Star Algol Classic.";

            RECT descRc{ rightX + 22, leftY + 64, rightX + rightW - 22, leftY + 210 };
            DrawTextW(hdc, desc, -1, &descRc, DT_LEFT | DT_WORDBREAK);

            // Active Settings Summary inside Right Panel
            Gdiplus::Pen divPen(Gdiplus::Color(140, 56, 189, 248), 1.0f);
            g.DrawLine(&divPen, rightX + 22, leftY + 225, rightX + rightW - 22, leftY + 225);

            SetTextColor(hdc, RGB(125, 211, 252));
            std::wstring cfgTxt =
                std::wstring(L"Idioma: ") + algol::ui::InGameMenuSystem::langCodeLabel(settings.language) +
                L"\nEstilo Gráfico: " + algol::ui::InGameMenuSystem::styleLabel(settings.graphicStyle) +
                L"\nTela: " + (settings.aspectRatio == algol::core::AspectRatio::Ratio4x3 ? L"4:3" : L"16:9 (Full Screen)") +
                L"\nXP: " + algol::ui::InGameMenuSystem::multiplierLabel(settings.xpMultiplier) +
                L"   |   Mesetas: " + algol::ui::InGameMenuSystem::multiplierLabel(settings.mesetaMultiplier);
            RECT cfgRc{ rightX + 22, leftY + 240, rightX + rightW - 22, leftY + leftH - 20 };
            DrawTextW(hdc, cfgTxt.c_str(), -1, &cfgRc, DT_LEFT | DT_WORDBREAK);
        }

        if (!statusBanner.empty()) {
            drawPsPanel(g, 56, height_ - 110, width_ - 112, 52, true);
            SelectObject(hdc, fontSmall_);
            SetTextColor(hdc, RGB(253, 224, 71));
            RECT stRc{ 76, height_ - 98, width_ - 76, height_ - 66 };
            DrawTextW(hdc, statusBanner.c_str(), -1, &stRc, DT_CENTER | DT_SINGLELINE);
        }

        SelectObject(hdc, fontSmall_);
        SetTextColor(hdc, RGB(148, 163, 184));
        RECT footRc{ 56, height_ - 40, width_ - 56, height_ - 12 };
        DrawTextW(hdc, L"Setas / D-Pad: Navegar   •   Enter / Z / Botão A: Confirmar   •   ESC: Opções", -1, &footRc, DT_CENTER | DT_SINGLELINE);

        flushBackbuffer();
    }

    // Authentic Phantasy Star-style Cobalt-Blue Options / Pause Overlay
    void presentOptionsMenu(
        const std::vector<algol::ui::OptionRow>& rows,
        int cursor,
        bool isOverlay
    ) {
        HDC hdc = beginBackbuffer();
        if (!hdc) return;

        Gdiplus::Graphics g(hdc);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        drawMenuBackdrop(hdc, g);

        if (isOverlay) {
            Gdiplus::SolidBrush dim(Gdiplus::Color(150, 4, 8, 22));
            g.FillRectangle(&dim, 0, 0, width_, height_);
        }

        const int boxW = std::min(880, width_ - 96);
        const int boxX = (width_ - boxW) / 2;
        const int boxH = static_cast<int>(rows.size()) * 42 + 106;
        const int boxY = std::max(18, (height_ - boxH) / 2);

        drawPsPanel(g, boxX, boxY, boxW, boxH, false);

        SetBkMode(hdc, TRANSPARENT);
        SelectObject(hdc, fontTitle_);
        SetTextColor(hdc, RGB(251, 191, 36));
        RECT titleRc{ boxX + 20, boxY + 16, boxX + boxW - 20, boxY + 56 };
        DrawTextW(hdc, isOverlay ? L"OPÇÕES & PAUSE" : L"OPÇÕES DO SISTEMA ALGOL", -1, &titleRc, DT_CENTER | DT_SINGLELINE);

        SelectObject(hdc, fontSmall_);
        SetTextColor(hdc, RGB(125, 211, 252));
        RECT hintRc{ boxX + 20, boxY + 54, boxX + boxW - 20, boxY + 78 };
        DrawTextW(hdc, L"Cima/Baixo: Selecionar   •   Esquerda/Direita ou Enter/A: Alterar   •   ESC/B: Voltar", -1, &hintRc, DT_CENTER | DT_SINGLELINE);

        SelectObject(hdc, fontMenu_);
        int y = boxY + 90;
        for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
            const bool sel = (i == cursor);
            if (sel) {
                Gdiplus::LinearGradientBrush hl(
                    Gdiplus::Point(boxX + 18, y),
                    Gdiplus::Point(boxX + boxW - 18, y + 40),
                    Gdiplus::Color(220, 37, 99, 235),
                    Gdiplus::Color(170, 14, 165, 233)
                );
                g.FillRectangle(&hl, boxX + 18, y, boxW - 36, 40);
                Gdiplus::Pen hlPen(Gdiplus::Color(255, 251, 191, 36), 1.5f);
                g.DrawRectangle(&hlPen, boxX + 18, y, boxW - 36, 40);
            }

            SetTextColor(hdc, sel ? RGB(254, 240, 138) : RGB(226, 232, 240));
            RECT lr{ boxX + 32, y + 8, boxX + boxW / 2 + 20, y + 36 };
            const std::wstring lbl = (sel ? L"▸ " : L"  ") + rows[i].label;
            DrawTextW(hdc, lbl.c_str(), -1, &lr, DT_LEFT | DT_SINGLELINE);

            SetTextColor(hdc, sel ? RGB(110, 231, 183) : RGB(56, 189, 248));
            RECT vr{ boxX + boxW / 2, y + 8, boxX + boxW - 32, y + 36 };
            DrawTextW(hdc, rows[i].value.c_str(), -1, &vr, DT_RIGHT | DT_SINGLELINE);
            y += 42;
        }

        flushBackbuffer();
    }

    void presentChoiceMenu(
        const std::wstring& title,
        const std::wstring& subtitle,
        const std::vector<std::wstring>& items,
        int cursor,
        bool isOverlay
    ) {
        HDC hdc = beginBackbuffer();
        if (!hdc) return;

        Gdiplus::Graphics g(hdc);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        drawMenuBackdrop(hdc, g);
        if (isOverlay) {
            Gdiplus::SolidBrush dim(Gdiplus::Color(150, 4, 8, 22));
            g.FillRectangle(&dim, 0, 0, width_, height_);
        }

        const int boxW = std::min(680, width_ - 120);
        const int boxX = (width_ - boxW) / 2;
        const int boxH = static_cast<int>(items.size()) * 54 + 120;
        const int boxY = std::max(32, (height_ - boxH) / 2);
        drawPsPanel(g, boxX, boxY, boxW, boxH, false);

        SetBkMode(hdc, TRANSPARENT);
        SelectObject(hdc, fontTitle_);
        SetTextColor(hdc, RGB(251, 191, 36));
        RECT titleRc{ boxX + 20, boxY + 18, boxX + boxW - 20, boxY + 58 };
        DrawTextW(hdc, title.c_str(), -1, &titleRc, DT_CENTER | DT_SINGLELINE);

        SelectObject(hdc, fontSmall_);
        SetTextColor(hdc, RGB(125, 211, 252));
        RECT subRc{ boxX + 20, boxY + 58, boxX + boxW - 20, boxY + 84 };
        DrawTextW(hdc, subtitle.c_str(), -1, &subRc, DT_CENTER | DT_SINGLELINE);

        SelectObject(hdc, fontMenu_);
        int y = boxY + 98;
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            const bool sel = (i == cursor);
            if (sel) {
                Gdiplus::LinearGradientBrush hl(
                    Gdiplus::Point(boxX + 24, y),
                    Gdiplus::Point(boxX + boxW - 24, y + 44),
                    Gdiplus::Color(220, 37, 99, 235),
                    Gdiplus::Color(180, 14, 165, 233)
                );
                g.FillRectangle(&hl, boxX + 24, y, boxW - 48, 44);
                Gdiplus::Pen hlPen(Gdiplus::Color(255, 251, 191, 36), 1.5f);
                g.DrawRectangle(&hlPen, boxX + 24, y, boxW - 48, 44);
            }
            SetTextColor(hdc, sel ? RGB(254, 240, 138) : RGB(226, 232, 240));
            std::wstring lbl = (sel ? L"▸  " : L"    ") + items[i];
            RECT ir{ boxX + 38, y + 10, boxX + boxW - 38, y + 38 };
            DrawTextW(hdc, lbl.c_str(), -1, &ir, DT_LEFT | DT_SINGLELINE);
            y += 54;
        }

        flushBackbuffer();
    }

    void presentSaveSlotMenu(
        const std::wstring& title,
        const std::vector<std::wstring>& slotRows,
        int cursor,
        bool isOverlay
    ) {
        HDC hdc = beginBackbuffer();
        if (!hdc) return;

        Gdiplus::Graphics g(hdc);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        drawMenuBackdrop(hdc, g);
        if (isOverlay) {
            Gdiplus::SolidBrush dim(Gdiplus::Color(150, 4, 8, 22));
            g.FillRectangle(&dim, 0, 0, width_, height_);
        }

        constexpr int kVisible = 9;
        const int total = static_cast<int>(slotRows.size());
        const int topIdx = std::clamp(cursor - kVisible / 2, 0, std::max(0, total - kVisible));
        const int shown = std::min(kVisible, total - topIdx);

        const int boxW = std::min(840, width_ - 96);
        const int boxX = (width_ - boxW) / 2;
        const int boxH = kVisible * 48 + 126;
        const int boxY = std::max(24, (height_ - boxH) / 2);
        drawPsPanel(g, boxX, boxY, boxW, boxH, true);

        SetBkMode(hdc, TRANSPARENT);
        SelectObject(hdc, fontTitle_);
        SetTextColor(hdc, RGB(251, 191, 36));
        RECT titleRc{ boxX + 20, boxY + 16, boxX + boxW - 20, boxY + 54 };
        DrawTextW(hdc, title.c_str(), -1, &titleRc, DT_CENTER | DT_SINGLELINE);

        SelectObject(hdc, fontSmall_);
        SetTextColor(hdc, RGB(125, 211, 252));
        RECT hintRc{ boxX + 20, boxY + 54, boxX + boxW - 20, boxY + 78 };
        DrawTextW(hdc, L"Cima/Baixo: Escolher Slot   •   Enter / A: Confirmar   •   ESC / B: Voltar", -1, &hintRc, DT_CENTER | DT_SINGLELINE);

        SelectObject(hdc, fontMenu_);
        int y = boxY + 90;
        for (int i = 0; i < shown; ++i) {
            const int idx = topIdx + i;
            const bool sel = (idx == cursor);
            if (sel) {
                Gdiplus::LinearGradientBrush hl(
                    Gdiplus::Point(boxX + 20, y),
                    Gdiplus::Point(boxX + boxW - 20, y + 40),
                    Gdiplus::Color(220, 37, 99, 235),
                    Gdiplus::Color(180, 14, 165, 233)
                );
                g.FillRectangle(&hl, boxX + 20, y, boxW - 40, 40);
                Gdiplus::Pen hlPen(Gdiplus::Color(255, 251, 191, 36), 1.5f);
                g.DrawRectangle(&hlPen, boxX + 20, y, boxW - 40, 40);
            }
            SetTextColor(hdc, sel ? RGB(254, 240, 138) : RGB(226, 232, 240));
            std::wstring lbl = (sel ? L"▸ " : L"  ") + slotRows[idx];
            RECT sr{ boxX + 32, y + 8, boxX + boxW - 32, y + 36 };
            DrawTextW(hdc, lbl.c_str(), -1, &sr, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
            y += 48;
        }

        flushBackbuffer();
    }

    void presentGame(
        uint32_t srcW,
        uint32_t srcH,
        const std::vector<algol::graphics::Rgba8>& rgba,
        const algol::hud::HudDrawList& hud,
        const algol::core::UserSettings& settings
    ) {
        if (!hwnd_ || srcW == 0 || srcH == 0 || rgba.size() < static_cast<size_t>(srcW) * srcH) return;

        bgraScratch_.resize(rgba.size());
        const algol::graphics::Rgba8* srcPtr = rgba.data();
        uint32_t* dstPtr = bgraScratch_.data();
        const size_t total = rgba.size();
        for (size_t i = 0; i < total; ++i) {
            const auto p = srcPtr[i];
            dstPtr[i] = (0xFF000000u) | (static_cast<uint32_t>(p.r) << 16) |
                        (static_cast<uint32_t>(p.g) << 8) | static_cast<uint32_t>(p.b);
        }

        HDC hdc = beginBackbuffer();
        if (!hdc) return;

        const auto& vp = hud.layout.gameViewport;
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = static_cast<LONG>(srcW);
        bmi.bmiHeader.biHeight = -static_cast<LONG>(srcH);
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        SetStretchBltMode(hdc, COLORONCOLOR);
        StretchDIBits(
            hdc,
            vp.x, vp.y, vp.width, vp.height,
            0, 0, static_cast<int>(srcW), static_cast<int>(srcH),
            bgraScratch_.data(), &bmi, DIB_RGB_COLORS, SRCCOPY
        );

        if (hud.layout.sidebarVisible) {
            drawSegaAgesSidebar(hdc, hud, settings);
        } else if (hud.layout.automapVisible) {
            drawTranslucentAutomap(hdc, hud);
        }

        flushBackbuffer();
    }

    bool saveBackbufferPng(const std::wstring& path) const {
        if (!backBmp_) return false;
        std::unique_ptr<Gdiplus::Bitmap> bmp(Gdiplus::Bitmap::FromHBITMAP(backBmp_, nullptr));
        if (!bmp || bmp->GetLastStatus() != Gdiplus::Ok) return false;
        static constexpr CLSID kPngClsid = { 0x557CF406, 0x1A04, 0x11D3, { 0x9A, 0x73, 0x00, 0x00, 0xF8, 0x1E, 0xF3, 0x2E } };
        return bmp->Save(path.c_str(), &kPngClsid, nullptr) == Gdiplus::Ok;
    }

    int32_t width() const noexcept { return width_; }
    int32_t height() const noexcept { return height_; }
    bool isRunning() const noexcept { return running_; }

private:
    ULONG_PTR gdipToken_ = 0;
    std::array<std::unique_ptr<Gdiplus::Image>, 3> producerLogos_{};
    std::unique_ptr<Gdiplus::Image> splashImg_{};
    std::unique_ptr<Gdiplus::Image> menuBgImg_{};
    std::unordered_map<std::string, std::unique_ptr<Gdiplus::Image>> portraits_{};

    HDC cachedSidebarDc_ = nullptr;
    HBITMAP cachedSidebarBmp_ = nullptr;
    int32_t cachedSbW_ = 0;
    int32_t cachedSbH_ = 0;
    HDC cachedHudDc_ = nullptr;
    HBITMAP cachedHudBmp_ = nullptr;
    uint64_t cachedHudHash_ = 0;
    std::vector<uint32_t> terrainBgraScratch_{};

    HWND hwnd_ = nullptr;
    HDC backDc_ = nullptr;
    HBITMAP backBmp_ = nullptr;
    HFONT fontTitle_ = nullptr;
    HFONT fontMenu_ = nullptr;
    HFONT fontSmall_ = nullptr;
    int32_t backW_ = 0;
    int32_t backH_ = 0;
    int32_t width_ = 1280;
    int32_t height_ = 720;
    bool running_ = false;
    bool prevKeys_[256]{};
    bool injectedKeys_[256]{};
    std::vector<uint32_t> bgraScratch_{};

    void createFonts() {
        fontTitle_ = CreateFontW(30, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        fontMenu_  = CreateFontW(21, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        fontSmall_ = CreateFontW(16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    }

    static std::wstring findAssetPath(const wchar_t* rel) {
        namespace fs = std::filesystem;
        for (const auto& base : { fs::path(L"assets"), fs::path(L"../assets"), fs::path(L"../../assets") }) {
            const auto p = base / rel;
            if (fs::exists(p)) return p.wstring();
        }
        return L"";
    }

    static std::unique_ptr<Gdiplus::Image> loadScaledPortrait(const std::wstring& path, int size) {
        if (path.empty()) return nullptr;
        Gdiplus::Image src(path.c_str());
        if (src.GetLastStatus() != Gdiplus::Ok) return nullptr;
        auto dst = std::make_unique<Gdiplus::Bitmap>(size, size, PixelFormat32bppPARGB);
        Gdiplus::Graphics g(dst.get());
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.DrawImage(&src, 0, 0, size, size);
        return dst;
    }

    void loadArtAssets() {
        static constexpr const wchar_t* kLogoFiles[3] = {
            L"logos/cirrastec.png",
            L"logos/canaldodudu.png",
            L"logos/cirrasretrogames.png"
        };
        for (size_t i = 0; i < 3; ++i) {
            const auto lp = findAssetPath(kLogoFiles[i]);
            if (!lp.empty()) producerLogos_[i] = std::make_unique<Gdiplus::Image>(lp.c_str());
        }
        const auto sp = findAssetPath(L"splash_algol.jpg");
        if (!sp.empty()) splashImg_ = std::make_unique<Gdiplus::Image>(sp.c_str());
        const auto mb = findAssetPath(L"menu_bg_algol.jpg");
        if (!mb.empty()) menuBgImg_ = std::make_unique<Gdiplus::Image>(mb.c_str());
        static constexpr const char* kPortraitNames[] = {
            "alis", "myau", "odin", "noah",
            "rolf", "nei", "rudo", "amy", "hugh", "anna", "kain", "shir",
            "chaz", "alys", "hahn", "rune", "gryz", "rika", "demi", "wren", "raja", "kyra", "seth"
        };
        for (const char* nm : kPortraitNames) {
            std::wstring rel = L"portrait_";
            for (const char* p = nm; *p; ++p) rel.push_back(static_cast<wchar_t>(*p));
            rel += L".jpg";
            if (auto img = loadScaledPortrait(findAssetPath(rel.c_str()), 52)) {
                portraits_[nm] = std::move(img);
            }
        }
    }

    Gdiplus::Image* portraitFor(const std::string& name) const noexcept {
        std::string key;
        key.reserve(name.size());
        for (char c : name) {
            key.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c);
        }
        auto it = portraits_.find(key);
        return (it != portraits_.end()) ? it->second.get() : nullptr;
    }

    void drawMenuBackdrop(HDC hdc, Gdiplus::Graphics& g) {
        if (menuBgImg_ && menuBgImg_->GetLastStatus() == Gdiplus::Ok) {
            g.DrawImage(menuBgImg_.get(), 0, 0, width_, height_);
        } else {
            RECT full{ 0, 0, width_, height_ };
            fillSolid(hdc, full, RGB(7, 11, 28));
        }
    }

    // Draws an authentic Phantasy Star cobalt-blue RPG dialog panel with double border & drop shadow
    static void drawPsPanel(Gdiplus::Graphics& g, int x, int y, int w, int h, bool goldAccent) {
        Gdiplus::SolidBrush shadow(Gdiplus::Color(150, 0, 0, 0));
        g.FillRectangle(&shadow, x + 6, y + 6, w, h);

        Gdiplus::LinearGradientBrush bg(
            Gdiplus::Point(x, y),
            Gdiplus::Point(x, y + h),
            Gdiplus::Color(225, 16, 42, 118),
            Gdiplus::Color(238, 6, 13, 46)
        );
        g.FillRectangle(&bg, x, y, w, h);

        Gdiplus::Pen outerPen(
            goldAccent ? Gdiplus::Color(255, 251, 191, 36) : Gdiplus::Color(240, 224, 242, 254),
            2.5f
        );
        g.DrawRectangle(&outerPen, x, y, w, h);

        Gdiplus::Pen innerPen(Gdiplus::Color(200, 56, 189, 248), 1.5f);
        g.DrawRectangle(&innerPen, x + 4, y + 4, w - 8, h - 8);
    }

    HDC beginBackbuffer() {
        if (!hwnd_ || width_ <= 0 || height_ <= 0) return nullptr;
        if (!backDc_ || backW_ != width_ || backH_ != height_) {
            HDC winDc = GetDC(hwnd_);
            if (backDc_) DeleteDC(backDc_);
            if (backBmp_) DeleteObject(backBmp_);
            backDc_ = CreateCompatibleDC(winDc);
            backBmp_ = CreateCompatibleBitmap(winDc, width_, height_);
            SelectObject(backDc_, backBmp_);
            ReleaseDC(hwnd_, winDc);
            backW_ = width_;
            backH_ = height_;
        }
        return backDc_;
    }

    void flushBackbuffer() {
        if (!hwnd_ || !backDc_) return;
        HDC winDc = GetDC(hwnd_);
        BitBlt(winDc, 0, 0, width_, height_, backDc_, 0, 0, SRCCOPY);
        ReleaseDC(hwnd_, winDc);
    }

    static void fillSolid(HDC hdc, const RECT& r, COLORREF c) {
        HBRUSH br = CreateSolidBrush(c);
        FillRect(hdc, &r, br);
        DeleteObject(br);
    }

    static void frameRect(HDC hdc, const RECT& r, COLORREF c) {
        HBRUSH br = CreateSolidBrush(c);
        FrameRect(hdc, &r, br);
        DeleteObject(br);
    }

    static std::wstring toWide(const std::string& s) {
        return std::wstring(s.begin(), s.end());
    }

    static uint64_t computeHudHash(const algol::hud::HudDrawList& hud) noexcept {
        uint64_t h = 14695981039346656037ULL;
        auto mix = [&](uint64_t v) {
            h ^= v;
            h *= 1099511628211ULL;
        };
        const auto& sb = hud.layout.sidebarRect;
        mix(static_cast<uint64_t>(sb.width));
        mix(static_cast<uint64_t>(sb.height));
        mix(hud.mesetas);
        mix(hud.layout.automapVisible ? 1ULL : 0ULL);
        for (const auto& cmd : hud.commands) {
            if (cmd.kind == algol::hud::HudCommandKind::PartyMemberCard) {
                mix(cmd.meta);
                mix(cmd.member.level);
                mix(cmd.member.hp);
                mix(cmd.member.maxHp);
                mix(cmd.member.mp);
                mix(cmd.member.maxMp);
                mix(cmd.member.xp);
            }
        }
        const auto& am = hud.automap;
        mix(am.isDungeon ? 1ULL : 0ULL);
        mix(am.isTown ? 1ULL : 0ULL);
        mix(static_cast<uint64_t>(am.floor));
        mix(am.playerX);
        mix(am.playerY);
        mix(am.overworldX);
        mix(am.overworldY);
        mix(am.facing);
        for (char ch : am.planetName) mix(static_cast<uint8_t>(ch));
        for (char ch : am.areaName) mix(static_cast<uint8_t>(ch));
        for (auto c : am.cells) mix(static_cast<uint8_t>(c));
        for (auto t : am.terrainCells) mix(t);
        return h;
    }

    void drawSegaAgesSidebar(HDC hdc, const algol::hud::HudDrawList& hud, const algol::core::UserSettings& settings) {
        const auto& sb = hud.layout.sidebarRect;
        const uint64_t hudHash = computeHudHash(hud);
        if (cachedHudDc_ && cachedSbW_ == sb.width && cachedSbH_ == sb.height && cachedHudHash_ == hudHash) {
            BitBlt(hdc, sb.x, sb.y, sb.width, sb.height, cachedHudDc_, 0, 0, SRCCOPY);
            (void)settings;
            return;
        }

        // Cached cosmic background behind the HUD (pre-scaled once on resize -> 0.05ms BitBlt per frame)
        if (!cachedSidebarDc_ || cachedSbW_ != sb.width || cachedSbH_ != sb.height) {
            if (cachedSidebarDc_) DeleteDC(cachedSidebarDc_);
            if (cachedSidebarBmp_) DeleteObject(cachedSidebarBmp_);
            if (cachedHudDc_) DeleteDC(cachedHudDc_);
            if (cachedHudBmp_) DeleteObject(cachedHudBmp_);
            cachedSidebarDc_ = CreateCompatibleDC(hdc);
            cachedSidebarBmp_ = CreateCompatibleBitmap(hdc, sb.width, sb.height);
            SelectObject(cachedSidebarDc_, cachedSidebarBmp_);
            cachedHudDc_ = CreateCompatibleDC(hdc);
            cachedHudBmp_ = CreateCompatibleBitmap(hdc, sb.width, sb.height);
            SelectObject(cachedHudDc_, cachedHudBmp_);
            if (menuBgImg_ && menuBgImg_->GetLastStatus() == Gdiplus::Ok) {
                Gdiplus::Graphics bgG(cachedSidebarDc_);
                bgG.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                // Aspect-preserving cover crop (never squish the planet horizontally!)
                const int imgW = static_cast<int>(menuBgImg_->GetWidth());
                const int imgH = static_cast<int>(menuBgImg_->GetHeight());
                int srcW = imgW, srcH = imgH, srcX = 0, srcY = 0;
                if (imgW > 0 && imgH > 0 && sb.width > 0 && sb.height > 0) {
                    const double targetAspect = static_cast<double>(sb.width) / static_cast<double>(sb.height);
                    const double imgAspect = static_cast<double>(imgW) / static_cast<double>(imgH);
                    if (imgAspect > targetAspect) {
                        srcW = std::max(1, static_cast<int>(imgH * targetAspect));
                        srcX = std::max(0, imgW - srcW); // Anchor right where the planet sits, unstretched
                    } else {
                        srcH = std::max(1, static_cast<int>(imgW / targetAspect));
                        srcY = (imgH - srcH) / 2;
                    }
                }
                Gdiplus::Rect dstR(0, 0, sb.width, sb.height);
                bgG.DrawImage(menuBgImg_.get(), dstR, srcX, srcY, srcW, srcH, Gdiplus::UnitPixel);
                Gdiplus::SolidBrush tint(Gdiplus::Color(115, 4, 8, 24));
                bgG.FillRectangle(&tint, 0, 0, sb.width, sb.height);
            } else {
                RECT sbRect{ 0, 0, sb.width, sb.height };
                fillSolid(cachedSidebarDc_, sbRect, RGB(8, 14, 34));
            }
            cachedSbW_ = sb.width;
            cachedSbH_ = sb.height;
        }

        // Render HUD onto cachedHudDc_ (local origin 0,0) and then BitBlt to backbuffer
        BitBlt(cachedHudDc_, 0, 0, sb.width, sb.height, cachedSidebarDc_, 0, 0, SRCCOPY);
        const int offX = -sb.x;
        const int offY = -sb.y;

        Gdiplus::Graphics g(cachedHudDc_);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        auto drawHudCard = [&](int x, int y, int w, int h, bool goldAccent) {
            Gdiplus::SolidBrush sh(Gdiplus::Color(150, 0, 0, 0));
            g.FillRectangle(&sh, x + 4, y + 4, w, h);
            Gdiplus::LinearGradientBrush bg(
                Gdiplus::Point(x, y), Gdiplus::Point(x, y + h),
                Gdiplus::Color(235, 16, 36, 86),
                Gdiplus::Color(242, 7, 15, 42)
            );
            g.FillRectangle(&bg, x, y, w, h);
            Gdiplus::Pen outer(
                goldAccent ? Gdiplus::Color(230, 251, 191, 36) : Gdiplus::Color(200, 56, 189, 248),
                1.5f
            );
            g.DrawRectangle(&outer, x, y, w, h);
            Gdiplus::Pen inner(Gdiplus::Color(90, 147, 197, 253), 1.0f);
            g.DrawRectangle(&inner, x + 2, y + 2, w - 4, h - 4);
        };

        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font fName(&ff, 10.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
        Gdiplus::Font fStat(&ff, 9.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
        Gdiplus::Font fHdr(&ff, 10.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
        Gdiplus::Font fSmall(&ff, 8.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);

        Gdiplus::StringFormat fmtLeft;
        fmtLeft.SetAlignment(Gdiplus::StringAlignmentNear);
        fmtLeft.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        Gdiplus::StringFormat fmtRight;
        fmtRight.SetAlignment(Gdiplus::StringAlignmentFar);
        fmtRight.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        Gdiplus::StringFormat fmtCenter;
        fmtCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
        fmtCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        Gdiplus::SolidBrush brWhite(Gdiplus::Color(255, 241, 245, 249));
        Gdiplus::SolidBrush brGold(Gdiplus::Color(255, 251, 191, 36));
        Gdiplus::SolidBrush brCyan(Gdiplus::Color(255, 125, 211, 252));
        Gdiplus::SolidBrush brMuted(Gdiplus::Color(255, 148, 163, 184));

        // 1. Top-Right Party Status Cards with real Character Portraits & "Level X"
        int cardY = 12;
        const int cardX = 12;
        const int cardW = sb.width - 24;
        const int cardH = 64;

        for (const auto& cmd : hud.commands) {
            if (cmd.kind != algol::hud::HudCommandKind::PartyMemberCard) continue;
            const bool active = (cmd.meta != 0);
            if (!active) continue;

            const auto& m = cmd.member;
            drawHudCard(cardX, cardY, cardW, cardH, false);

            // Real Character Portrait Photo on the left
            const int portSize = cardH - 12;
            const int portX = cardX + 7;
            const int portY = cardY + 6;
            if (auto* img = portraitFor(m.name); img && img->GetLastStatus() == Gdiplus::Ok) {
                g.DrawImage(img, portX, portY, portSize, portSize);
            } else {
                Gdiplus::SolidBrush portFallback(Gdiplus::Color(255, 30, 58, 138));
                g.FillRectangle(&portFallback, portX, portY, portSize, portSize);
            }
            Gdiplus::Pen portBorder(Gdiplus::Color(255, 251, 191, 36), 1.5f);
            g.DrawRectangle(&portBorder, portX, portY, portSize, portSize);

            // Name + "Level X" header
            const float txtX = static_cast<float>(portX + portSize + 10);
            const float txtW = static_cast<float>(cardW - (portSize + 24));
            std::wstring wName = toWide(m.name);
            for (auto& ch : wName) ch = static_cast<wchar_t>(towupper(ch));
            std::wstring wLv = L"Level " + std::to_wstring(m.level);

            Gdiplus::RectF nameRc(txtX, static_cast<float>(cardY + 5), txtW * 0.55f, 18.0f);
            Gdiplus::RectF lvRc(txtX + txtW * 0.45f, static_cast<float>(cardY + 5), txtW * 0.55f, 18.0f);
            g.DrawString(wName.c_str(), -1, &fName, nameRc, &fmtLeft, &brWhite);
            g.DrawString(wLv.c_str(), -1, &fStat, lvRc, &fmtRight, &brGold);

            // HP Row + Bar
            const float hpRatio = m.maxHp > 0 ? std::clamp(static_cast<float>(m.hp) / m.maxHp, 0.0f, 1.0f) : 0.0f;
            std::wstring hpStr = L"HP  " + std::to_wstring(m.hp) + L" / " + std::to_wstring(m.maxHp);
            Gdiplus::RectF hpRc(txtX, static_cast<float>(cardY + 23), txtW, 14.0f);
            g.DrawString(hpStr.c_str(), -1, &fSmall, hpRc, &fmtLeft, &brCyan);

            Gdiplus::SolidBrush barBg(Gdiplus::Color(200, 15, 23, 42));
            g.FillRectangle(&barBg, static_cast<int>(txtX), cardY + 38, static_cast<int>(txtW), 4);
            Gdiplus::Color hpCol = hpRatio > 0.5f ? Gdiplus::Color(255, 16, 185, 129)
                                 : (hpRatio > 0.25f ? Gdiplus::Color(255, 245, 158, 11)
                                                    : Gdiplus::Color(255, 239, 68, 68));
            Gdiplus::SolidBrush hpFill(hpCol);
            g.FillRectangle(&hpFill, static_cast<int>(txtX), cardY + 38, static_cast<int>(txtW * hpRatio), 4);

            // MP Row + EXP + Bar
            const float mpRatio = m.maxMp > 0 ? std::clamp(static_cast<float>(m.mp) / m.maxMp, 0.0f, 1.0f) : 0.0f;
            std::wstring mpStr = L"MP  " + std::to_wstring(m.mp) + L" / " + std::to_wstring(m.maxMp);
            std::wstring xpStr = L"EXP " + std::to_wstring(m.xp);
            Gdiplus::RectF mpRc(txtX, static_cast<float>(cardY + 43), txtW * 0.55f, 14.0f);
            Gdiplus::RectF xpRc(txtX + txtW * 0.45f, static_cast<float>(cardY + 43), txtW * 0.55f, 14.0f);
            g.DrawString(mpStr.c_str(), -1, &fSmall, mpRc, &fmtLeft, &brMuted);
            g.DrawString(xpStr.c_str(), -1, &fSmall, xpRc, &fmtRight, &brGold);

            g.FillRectangle(&barBg, static_cast<int>(txtX), cardY + 57, static_cast<int>(txtW), 3);
            if (mpRatio > 0.0f) {
                Gdiplus::SolidBrush mpFill(Gdiplus::Color(255, 59, 130, 246));
                g.FillRectangle(&mpFill, static_cast<int>(txtX), cardY + 57, static_cast<int>(txtW * mpRatio), 3);
            }

            cardY += cardH + 8;
        }

        // 2. Meseta Badge above Map
        const int mapTop = std::max(cardY + 42, sb.height / 2 - 22);
        const int mesW = std::min(190, cardW);
        const int mesX = (sb.width - mesW) / 2;
        const int mesY = mapTop - 36;
        drawHudCard(mesX, mesY, mesW, 28, true);

        Gdiplus::SolidBrush coinBr(Gdiplus::Color(255, 251, 191, 36));
        g.FillEllipse(&coinBr, mesX + 12, mesY + 6, 16, 16);
        std::wstring mesTxt = L"MESETA  " + std::to_wstring(hud.mesetas);
        Gdiplus::RectF mesRc(static_cast<float>(mesX + 28), static_cast<float>(mesY), static_cast<float>(mesW - 36), 28.0f);
        g.DrawString(mesTxt.c_str(), -1, &fStat, mesRc, &fmtCenter, &brGold);

        // 3. Bottom-Right Map Panel (16x16 Dungeon Automap OR Zoomed Town/Overworld Terrain Map)
        if (hud.layout.automapVisible) {
            const int mapH = std::max(170, sb.height - mapTop - 14);
            drawHudCard(cardX, mapTop, cardW, mapH, false);

            const bool inDungeon = hud.automap.isDungeon;
            Gdiplus::RectF hdrRc(static_cast<float>(cardX + 8), static_cast<float>(mapTop + 6), static_cast<float>(cardW - 16), 22.0f);

            if (inDungeon) {
                std::wstring hdrTxt = L"DUNGEON  •  B" + std::to_wstring(hud.automap.floor) + L"F";
                g.DrawString(hdrTxt.c_str(), -1, &fHdr, hdrRc, &fmtCenter, &brGold);

                for (const auto& cmd : hud.commands) {
                    if (cmd.kind == algol::hud::HudCommandKind::AutomapCell) {
                        const int cx = cmd.rect.x + offX;
                        const int cy = mapTop + 34 + (cmd.rect.y - hud.layout.automapRect.y - 34);
                        const auto kind = static_cast<algol::hooks::MapCellKind>(cmd.meta);
                        drawDungeonCellIcon(g, cx, cy, cmd.rect.width, cmd.rect.height, kind);
                    } else if (cmd.kind == algol::hud::HudCommandKind::AutomapPlayerMarker) {
                        const int cx = cmd.rect.x + offX;
                        const int cy = mapTop + 34 + (cmd.rect.y - hud.layout.automapRect.y - 34);
                        drawDungeonPlayerIcon(g, cx, cy, cmd.rect.width, cmd.rect.height, cmd.meta);
                    }
                }

                // Clean 2-row visual icon legend at bottom of Dungeon panel
                struct LegendItem { algol::hooks::MapCellKind kind; const wchar_t* label; };
                static constexpr LegendItem kLeg[6] = {
                    { algol::hooks::MapCellKind::Door,        L"Porta" },
                    { algol::hooks::MapCellKind::SecretDoor,  L"Secreto" },
                    { algol::hooks::MapCellKind::ChestClosed, L"Baú" },
                    { algol::hooks::MapCellKind::StairsUp,    L"Escada" },
                    { algol::hooks::MapCellKind::Trap,        L"Armad." },
                    { algol::hooks::MapCellKind::Npc,         L"NPC" }
                };
                const int legTop = mapTop + mapH - 36;
                const int colW = (cardW - 16) / 3;
                for (int li = 0; li < 6; ++li) {
                    const int lx = cardX + 8 + (li % 3) * colW;
                    const int ly = legTop + (li / 3) * 16;
                    drawDungeonCellIcon(g, lx, ly + 1, 12, 12, kLeg[li].kind);
                    Gdiplus::RectF lRc(static_cast<float>(lx + 15), static_cast<float>(ly), static_cast<float>(colW - 16), 15.0f);
                    g.DrawString(kLeg[li].label, -1, &fSmall, lRc, &fmtLeft, &brCyan);
                }
            } else {
                std::wstring hdrTxt;
                if (hud.automap.isTown) {
                    std::wstring aName = toWide(hud.automap.areaName);
                    std::wstring pName = toWide(hud.automap.planetName);
                    for (auto& ch : aName) ch = static_cast<wchar_t>(towupper(ch));
                    for (auto& ch : pName) ch = static_cast<wchar_t>(towupper(ch));
                    hdrTxt = aName + L"  •  " + pName;
                } else {
                    std::wstring pName = toWide(hud.automap.planetName);
                    for (auto& ch : pName) ch = static_cast<wchar_t>(towupper(ch));
                    hdrTxt = pName + L"  —  OVERWORLD";
                }
                g.DrawString(hdrTxt.c_str(), -1, &fHdr, hdrRc, &fmtCenter, &brCyan);

                const int rx = cardX + 12;
                const int ry = mapTop + 32;
                const int rw = cardW - 24;
                const int rh = std::max(80, mapH - 64);
                drawLocalTerrainAndLandmarksMap(cachedHudDc_, g, rx, ry, rw, rh, hud.automap);

                std::string nearName = hud.automap.isTown ? hud.automap.areaName : hud.automap.planetName;
                if (!hud.automap.isTown) {
                    int bestDistSq = 999999;
                    for (const auto& lm : hud.automap.landmarks) {
                        const int dx = static_cast<int>(lm.x) - static_cast<int>(hud.automap.overworldX);
                        const int dy = static_cast<int>(lm.y) - static_cast<int>(hud.automap.overworldY);
                        const int d2 = dx * dx + dy * dy;
                        if (d2 <= 9 && d2 < bestDistSq) {
                            bestDistSq = d2;
                            nearName = lm.name;
                        }
                    }
                }
                std::wstring foot = toWide(nearName) + L"  (" + std::to_wstring(hud.automap.overworldX) +
                                    L", " + std::to_wstring(hud.automap.overworldY) + L")";
                Gdiplus::RectF footRc(static_cast<float>(cardX + 10), static_cast<float>(mapTop + mapH - 26), static_cast<float>(cardW - 20), 20.0f);
                g.DrawString(foot.c_str(), -1, &fSmall, footRc, &fmtCenter, &brGold);
            }
        }
        g.Flush(Gdiplus::FlushIntentionSync);
        cachedHudHash_ = hudHash;
        BitBlt(hdc, sb.x, sb.y, sb.width, sb.height, cachedHudDc_, 0, 0, SRCCOPY);
        (void)settings;
    }

    static void drawDungeonPlayerIcon(Gdiplus::Graphics& g, int cx, int cy, int cw, int ch, uint32_t facing) {
        Gdiplus::SolidBrush bgBr(Gdiplus::Color(255, 16, 185, 129));
        g.FillRectangle(&bgBr, cx, cy, cw, ch);
        Gdiplus::SolidBrush arrBr(Gdiplus::Color(255, 255, 255, 255));
        const float mx = cx + cw * 0.5f;
        const float my = cy + ch * 0.5f;
        const float r = std::max(2.5f, std::min(cw, ch) * 0.34f);
        Gdiplus::PointF pts[3];
        if (facing == 1u) { // East
            pts[0] = { mx + r, my }; pts[1] = { mx - r, my - r }; pts[2] = { mx - r, my + r };
        } else if (facing == 2u) { // South
            pts[0] = { mx, my + r }; pts[1] = { mx - r, my - r }; pts[2] = { mx + r, my - r };
        } else if (facing == 3u) { // West
            pts[0] = { mx - r, my }; pts[1] = { mx + r, my - r }; pts[2] = { mx + r, my + r };
        } else { // North
            pts[0] = { mx, my - r }; pts[1] = { mx - r, my + r }; pts[2] = { mx + r, my + r };
        }
        g.FillPolygon(&arrBr, pts, 3);
    }

    static void drawDungeonCellIcon(Gdiplus::Graphics& g, int cx, int cy, int cw, int ch, algol::hooks::MapCellKind kind) {
        using K = algol::hooks::MapCellKind;
        if (kind == K::Wall) {
            Gdiplus::SolidBrush wallBr(Gdiplus::Color(255, 100, 116, 139));
            g.FillRectangle(&wallBr, cx, cy, cw, ch);
            return;
        }
        // Floor base for all passable / POI cells
        Gdiplus::SolidBrush flrBr(Gdiplus::Color(255, 30, 41, 59));
        g.FillRectangle(&flrBr, cx, cy, cw, ch);
        if (kind == K::Floor) return;

        const float pad = std::max(1.0f, std::min(cw, ch) * 0.14f);
        const float ix = cx + pad;
        const float iy = cy + pad;
        const float iw = std::max(2.0f, cw - pad * 2.0f);
        const float ih = std::max(2.0f, ch - pad * 2.0f);

        if (kind == K::Door) {
            // Cyan doorway arch icon
            Gdiplus::SolidBrush dBg(Gdiplus::Color(255, 8, 145, 178));
            Gdiplus::Pen dPen(Gdiplus::Color(255, 165, 243, 252), 1.2f);
            g.FillRectangle(&dBg, ix, iy, iw, ih);
            g.DrawRectangle(&dPen, ix, iy, iw, ih);
            Gdiplus::SolidBrush knob(Gdiplus::Color(255, 254, 240, 138));
            g.FillEllipse(&knob, ix + iw * 0.62f, iy + ih * 0.44f, std::max(1.5f, iw * 0.22f), std::max(1.5f, ih * 0.22f));
        } else if (kind == K::SecretDoor) {
            // Purple secret wall with glowing diagonal shimmer
            Gdiplus::SolidBrush sBg(Gdiplus::Color(255, 126, 34, 206));
            g.FillRectangle(&sBg, cx, cy, cw, ch);
            Gdiplus::Pen sPen(Gdiplus::Color(255, 233, 213, 255), 1.3f);
            g.DrawLine(&sPen, ix, iy + ih, ix + iw, iy);
            g.DrawRectangle(&sPen, ix, iy, iw, ih);
        } else if (kind == K::ChestClosed) {
            // Golden treasure chest icon (box + lid band + bright clasp)
            Gdiplus::SolidBrush cBody(Gdiplus::Color(255, 217, 119, 6));
            Gdiplus::SolidBrush cLid(Gdiplus::Color(255, 250, 204, 21));
            Gdiplus::Pen cRim(Gdiplus::Color(255, 120, 53, 15), 1.0f);
            g.FillRectangle(&cBody, ix, iy + ih * 0.35f, iw, ih * 0.65f);
            g.FillRectangle(&cLid, ix, iy, iw, ih * 0.42f);
            g.DrawRectangle(&cRim, ix, iy, iw, ih);
            Gdiplus::SolidBrush clasp(Gdiplus::Color(255, 255, 255, 255));
            g.FillRectangle(&clasp, ix + iw * 0.38f, iy + ih * 0.32f, std::max(1.5f, iw * 0.24f), std::max(1.5f, ih * 0.28f));
        } else if (kind == K::ChestOpen) {
            Gdiplus::SolidBrush oBr(Gdiplus::Color(255, 71, 85, 105));
            Gdiplus::Pen oPen(Gdiplus::Color(255, 148, 163, 184), 1.0f);
            g.FillRectangle(&oBr, ix, iy + ih * 0.35f, iw, ih * 0.65f);
            g.DrawRectangle(&oPen, ix, iy + ih * 0.35f, iw, ih * 0.65f);
        } else if (kind == K::StairsUp || kind == K::StairsDown) {
            // 3-step staircase icon (sky-blue up / warm-orange down)
            Gdiplus::SolidBrush stBr(kind == K::StairsUp ? Gdiplus::Color(255, 56, 189, 248) : Gdiplus::Color(255, 249, 115, 22));
            for (int s = 0; s < 3; ++s) {
                const float stepH = ih * (0.33f * (s + 1));
                const float sx = (kind == K::StairsUp) ? (ix + iw * (s / 3.0f)) : (ix + iw * ((2 - s) / 3.0f));
                g.FillRectangle(&stBr, sx, iy + ih - stepH, iw / 3.0f + 0.5f, stepH);
            }
        } else if (kind == K::Trap) {
            // Magenta-red X hazard icon
            Gdiplus::Pen tPen(Gdiplus::Color(255, 244, 63, 94), 1.8f);
            g.DrawLine(&tPen, ix, iy, ix + iw, iy + ih);
            g.DrawLine(&tPen, ix + iw, iy, ix, iy + ih);
        } else if (kind == K::Npc) {
            // Cyan NPC circle + shoulders
            Gdiplus::SolidBrush nBr(Gdiplus::Color(255, 56, 189, 248));
            g.FillEllipse(&nBr, ix + iw * 0.25f, iy, iw * 0.5f, ih * 0.45f);
            g.FillRectangle(&nBr, ix + iw * 0.12f, iy + ih * 0.52f, iw * 0.76f, ih * 0.45f);
        } else if (kind == K::Boss) {
            // Crimson diamond emblem
            Gdiplus::SolidBrush bBr(Gdiplus::Color(255, 239, 68, 68));
            Gdiplus::PointF dPts[4] = {
                { ix + iw * 0.5f, iy },
                { ix + iw, iy + ih * 0.5f },
                { ix + iw * 0.5f, iy + ih },
                { ix, iy + ih * 0.5f }
            };
            g.FillPolygon(&bBr, dPts, 4);
        }
    }

    static Gdiplus::Color terrainTileColor(uint8_t tile, const std::string& planet, bool isTown) noexcept {
        if (isTown) {
            if (tile == 0u) return Gdiplus::Color(255, 29, 78, 216);      // Water/Moat
            if (tile <= 0x0Fu) return Gdiplus::Color(255, 51, 65, 85);    // Walkable street / grass
            return Gdiplus::Color(255, 100, 116, 139);                    // Building / wall / obstacle
        }
        // Overworld terrain colors per planet (matched to PS1 0xCC00..0xCFFF metatile IDs)
        if (tile == 0u) return Gdiplus::Color(255, 29, 78, 216);          // Deep ocean / water
        if (tile <= 4u) {
            if (planet == "Motavia") return Gdiplus::Color(255, 138, 92, 34);
            if (planet == "Dezoris") return Gdiplus::Color(255, 100, 138, 168);
            return Gdiplus::Color(255, 20, 83, 45);                       // Palma forest / trees
        }
        if (tile <= 19u) return Gdiplus::Color(255, 203, 213, 225);       // Paved road / bridge
        if (tile <= 27u) return Gdiplus::Color(255, 120, 113, 108);       // Cave / mountain / wall
        if (tile <= 39u) {
            if (planet == "Motavia") return Gdiplus::Color(255, 180, 128, 52); // Desert sand
            if (planet == "Dezoris") return Gdiplus::Color(255, 186, 214, 232); // Snowfield
            return Gdiplus::Color(255, 34, 139, 74);                      // Palma green grass
        }
        return Gdiplus::Color(255, 245, 158, 11);                         // Town / landmark
    }

    void drawLocalTerrainAndLandmarksMap(
        HDC hdc,
        Gdiplus::Graphics& g,
        int rx, int ry, int rw, int rh,
        const algol::hooks::AutomapSnapshot& map
    ) {
        Gdiplus::SolidBrush bgBr(Gdiplus::Color(255, 10, 20, 44));
        g.FillRectangle(&bgBr, rx, ry, rw, rh);

        // 1. Render live terrain grid from 0xCC00..0xCFFF in ONE fast GDI+ NearestNeighbor DrawImage call
        if (map.terrainWidth > 0 && map.terrainHeight > 0 &&
            map.terrainCells.size() == static_cast<size_t>(map.terrainWidth) * map.terrainHeight) {
            const size_t n = map.terrainCells.size();
            terrainBgraScratch_.resize(n);
            for (size_t i = 0; i < n; ++i) {
                const auto c = terrainTileColor(map.terrainCells[i], map.planetName, map.isTown);
                terrainBgraScratch_[i] = c.GetValue();
            }
            Gdiplus::Bitmap terrainBmp(
                static_cast<INT>(map.terrainWidth),
                static_cast<INT>(map.terrainHeight),
                static_cast<INT>(map.terrainWidth * 4),
                PixelFormat32bppARGB,
                reinterpret_cast<BYTE*>(terrainBgraScratch_.data())
            );
            const auto prevInterp = g.GetInterpolationMode();
            g.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
            g.DrawImage(&terrainBmp, rx, ry, rw, rh);
            g.SetInterpolationMode(prevInterp);
        }

        Gdiplus::Pen borderPen(Gdiplus::Color(200, 56, 189, 248), 1.5f);
        g.DrawRectangle(&borderPen, rx, ry, rw, rh);

        const int cx = rx + rw / 2;
        const int cy = ry + rh / 2;

        // 2. When on Overworld (not inside a Town), overlay nearby Towns & Dungeons within +-16 tiles
        if (!map.isTown) {
            constexpr float kRadiusX = 16.0f;
            constexpr float kRadiusY = 14.0f;
            const float px = static_cast<float>(map.overworldX);
            const float py = static_cast<float>(map.overworldY);

            Gdiplus::FontFamily ff(L"Segoe UI");
            Gdiplus::Font fLbl(&ff, 8.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
            Gdiplus::SolidBrush brLabel(Gdiplus::Color(255, 255, 255, 255));
            Gdiplus::SolidBrush brShadow(Gdiplus::Color(210, 2, 6, 23));

            for (const auto& lm : map.landmarks) {
                const float dx = static_cast<float>(lm.x) - px;
                const float dy = static_cast<float>(lm.y) - py;
                const float nx = dx / kRadiusX;
                const float ny = dy / kRadiusY;
                const bool inside = (std::abs(nx) <= 0.92f && std::abs(ny) <= 0.90f);

                const int mx = std::clamp(cx + static_cast<int>(nx * (rw * 0.46f)), rx + 5, rx + rw - 5);
                const int my = std::clamp(cy + static_cast<int>(ny * (rh * 0.44f)), ry + 5, ry + rh - 5);

                const Gdiplus::Color markerCol = lm.isDungeon
                    ? Gdiplus::Color(255, 239, 68, 68)
                    : Gdiplus::Color(255, 251, 191, 36);
                Gdiplus::SolidBrush mBr(markerCol);
                Gdiplus::Pen mPen(Gdiplus::Color(255, 15, 23, 42), 1.5f);

                if (inside) {
                    if (lm.isDungeon) {
                        Gdiplus::Point pts[4] = { {mx, my - 5}, {mx + 5, my}, {mx, my + 5}, {mx - 5, my} };
                        g.FillPolygon(&mBr, pts, 4);
                        g.DrawPolygon(&mPen, pts, 4);
                    } else {
                        g.FillRectangle(&mBr, mx - 4, my - 4, 8, 8);
                        g.DrawRectangle(&mPen, mx - 4, my - 4, 8, 8);
                    }

                    const std::wstring wName = toWide(lm.name);
                    const float lblX = static_cast<float>((mx > cx + rw / 6) ? std::max(rx + 2, mx - 76) : std::min(rx + rw - 72, mx + 7));
                    const float lblY = static_cast<float>(std::clamp(my - 8, ry + 2, ry + rh - 16));
                    g.FillRectangle(&brShadow, lblX - 2.0f, lblY, 72.0f, 14.0f);
                    Gdiplus::RectF lblRc(lblX, lblY, 72.0f, 14.0f);
                    g.DrawString(wName.c_str(), -1, &fLbl, lblRc, Gdiplus::StringFormat::GenericDefault(), &brLabel);
                } else {
                    g.FillEllipse(&mBr, mx - 3, my - 3, 6, 6);
                }
            }
        }

        // 3. Player Marker at center
        Gdiplus::SolidBrush pOuter(Gdiplus::Color(255, 16, 185, 129));
        Gdiplus::Pen pRim(Gdiplus::Color(255, 255, 255, 255), 1.5f);
        g.FillEllipse(&pOuter, cx - 6, cy - 6, 12, 12);
        g.DrawEllipse(&pRim, cx - 6, cy - 6, 12, 12);
        Gdiplus::SolidBrush pCore(Gdiplus::Color(255, 255, 255, 255));
        g.FillEllipse(&pCore, cx - 2, cy - 2, 4, 4);
        (void)hdc;
    }

    void drawTranslucentAutomap(HDC hdc, const algol::hud::HudDrawList& hud) {
        const auto& am = hud.layout.automapRect;
        HDC memDc = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, am.width, am.height);
        SelectObject(memDc, memBmp);

        RECT localRc{ 0, 0, am.width, am.height };
        fillSolid(memDc, localRc, RGB(8, 18, 42));
        frameRect(memDc, localRc, RGB(56, 189, 248));

        SelectObject(memDc, fontSmall_);
        SetBkMode(memDc, TRANSPARENT);
        SetTextColor(memDc, RGB(56, 189, 248));
        RECT hdr{ 8, 6, am.width - 8, 26 };

        if (hud.automap.isDungeon) {
            std::wstring hdrTxt = L"DUNGEON B" + std::to_wstring(hud.automap.floor) + L"F (16:9)";
            DrawTextW(memDc, hdrTxt.c_str(), -1, &hdr, DT_LEFT | DT_SINGLELINE);

            for (const auto& cmd : hud.commands) {
                if (cmd.kind == algol::hud::HudCommandKind::AutomapCell) {
                    RECT cRc{ cmd.rect.x - am.x, cmd.rect.y - am.y, cmd.rect.x - am.x + cmd.rect.width, cmd.rect.y - am.y + cmd.rect.height };
                    const auto kind = static_cast<algol::hooks::MapCellKind>(cmd.meta);
                    fillSolid(memDc, cRc, kind == algol::hooks::MapCellKind::Wall ? RGB(148, 163, 184) : RGB(30, 58, 138));
                } else if (cmd.kind == algol::hud::HudCommandKind::AutomapPlayerMarker) {
                    RECT pRc{ cmd.rect.x - am.x, cmd.rect.y - am.y, cmd.rect.x - am.x + cmd.rect.width, cmd.rect.y - am.y + cmd.rect.height };
                    fillSolid(memDc, pRc, RGB(52, 211, 153));
                }
            }
        } else {
            std::wstring pName = toWide(hud.automap.isTown ? hud.automap.areaName : hud.automap.planetName);
            for (auto& ch : pName) ch = static_cast<wchar_t>(towupper(ch));
            std::wstring hdrTxt = pName + L" (" + std::to_wstring(hud.automap.overworldX) +
                                  L", " + std::to_wstring(hud.automap.overworldY) + L")";
            DrawTextW(memDc, hdrTxt.c_str(), -1, &hdr, DT_LEFT | DT_SINGLELINE);

            Gdiplus::Graphics g(memDc);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
            drawLocalTerrainAndLandmarksMap(memDc, g, 8, 28, am.width - 16, std::max(48, am.height - 36), hud.automap);
        }

        BLENDFUNCTION bf{};
        bf.BlendOp = AC_SRC_OVER;
        bf.SourceConstantAlpha = static_cast<BYTE>(std::clamp(hud.layout.automapOpacity, 0.1f, 1.0f) * 255.0f);
        AlphaBlend(hdc, am.x, am.y, am.width, am.height, memDc, 0, 0, am.width, am.height, bf);

        DeleteObject(memBmp);
        DeleteDC(memDc);
    }

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        }
        auto* self = reinterpret_cast<Win32Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_SIZE && self) {
            self->width_ = LOWORD(lp);
            self->height_ = HIWORD(lp);
        } else if (msg == WM_DESTROY) {
            if (self) self->running_ = false;
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};

} // namespace algol::platform

#endif // _WIN32
