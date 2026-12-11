#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "core/settings.hpp"
#include "ui/main_menu.hpp"

namespace algol::ui {

enum class AppScreenState : uint8_t {
    ProducerLogos,
    SplashScreen,
    MainMenu,
    OptionsMenu,
    GameStartMenu,
    TransitionScreen,
    PlayingGame,
    PauseMenu,
    PauseOptionsOverlay,
    SaveSlotMenu,
    ConfirmOverwriteSave
};

struct OptionRow {
    std::wstring label;
    std::wstring value;
};

class InGameMenuSystem {
public:
    int mainCursor = 0;
    int optCursor = 0;
    int startCursor = 0;
    int pauseCursor = 0;
    int slotCursor = 0;
    int pendingOverwriteSlot = -1;
    int confirmCursor = 1; // Default to "Não" for safety
    bool slotModeIsSave = false; // false = Load (0..20: Autosave + Slots 1..20), true = Save (1..20)
    bool slotOpenedFromMainMenu = false;
    bool returnToMainMenuRequested = false;

    static const wchar_t* langCodeLabel(algol::core::Language l) noexcept {
        switch (l) {
            case algol::core::Language::EnUS: return L"English (en-US)";
            case algol::core::Language::JaJP: return L"日本語 (ja-JP)";
            case algol::core::Language::PtBR:
            default:                          return L"Português (pt-BR)";
        }
    }

    static const wchar_t* styleLabel(algol::core::GraphicStyle s) noexcept {
        switch (s) {
            case algol::core::GraphicStyle::PS1:       return L"Phantasy Star I (8-bit)";
            case algol::core::GraphicStyle::PS2:       return L"Phantasy Star II (16-bit)";
            case algol::core::GraphicStyle::PS4:       return L"Phantasy Star IV (16-bit)";
            case algol::core::GraphicStyle::PS1Remake: return L"PS1 Remake (Generation:1)";
            case algol::core::GraphicStyle::PS2Remake: return L"PS2 Remake (Generation:2)";
            case algol::core::GraphicStyle::Classic:   return L"Classic (HD-2D)";
            case algol::core::GraphicStyle::Original:
            default:                                   return L"Original (Default)";
        }
    }

    static const wchar_t* scanlinesLabel(algol::core::ScanlinePreset s) noexcept {
        switch (s) {
            case algol::core::ScanlinePreset::Subtle:  return L"Sutil / Subtle";
            case algol::core::ScanlinePreset::Classic: return L"Clássico CRT";
            case algol::core::ScanlinePreset::Strong:  return L"Forte / Strong";
            case algol::core::ScanlinePreset::Off:
            default:                                   return L"Desligado / Off";
        }
    }

    static const wchar_t* soundModeLabel(algol::core::SoundMode m, algol::core::Language l) noexcept {
        const bool pt = (l == algol::core::Language::PtBR);
        const bool ja = (l == algol::core::Language::JaJP);
        switch (m) {
            case algol::core::SoundMode::AlwaysPsg:
                return ja ? L"常にPSG (SN76489)" : (pt ? L"Sempre PSG (SN76489)" : L"Always PSG (SN76489)");
            case algol::core::SoundMode::AlwaysFm:
                return ja ? L"常にFM (YM2413)" : (pt ? L"Sempre FM (YM2413)" : L"Always FM (YM2413)");
            case algol::core::SoundMode::Original:
            default:
                return ja ? L"オリジナル (自動)" : (pt ? L"Original do Jogo" : L"Original (Auto)");
        }
    }

    static std::wstring multiplierLabel(double m) {
        if (m == 0.5) return L"0.5x";
        if (m == 2.0) return L"2x";
        if (m == 4.0) return L"4x";
        return L"1x (Padrão)";
    }

    std::vector<OptionRow> buildOptionRows(const algol::core::UserSettings& s, bool inGameOverlay) const {
        const bool pt = (s.language == algol::core::Language::PtBR);
        const bool ja = (s.language == algol::core::Language::JaJP);

        const wchar_t* yes = ja ? L"はい" : (pt ? L"Sim" : L"Yes");
        const wchar_t* no  = ja ? L"いいえ" : (pt ? L"Não" : L"No");

        std::vector<OptionRow> rows = {
            { ja ? L"グラフィック表示" : (pt ? L"Estilo Gráfico" : L"Graphic Style"), styleLabel(s.graphicStyle) },
            { ja ? L"スキャンライン"   : L"Scanlines", scanlinesLabel(s.scanlines) },
            { ja ? L"シャープネス"     : L"Sharpen", s.sharpen ? yes : no },
            { ja ? L"獲得経験値倍率"   : (pt ? L"Multiplicador de XP" : L"XP Multiplier"), multiplierLabel(s.xpMultiplier) },
            { ja ? L"獲得メセタ倍率"   : (pt ? L"Multiplicador de Mesetas" : L"Meseta Multiplier"), multiplierLabel(s.mesetaMultiplier) },
            { ja ? L"画面比率"         : (pt ? L"Proporção de Tela" : L"Aspect Ratio"),
              s.aspectRatio == algol::core::AspectRatio::Ratio4x3 ? L"4:3" : L"16:9 (Full Screen)" },
            { ja ? L"マップ表示"       : (pt ? L"Exibir Mapas" : L"Show Maps"), s.showMaps ? yes : no },
            { ja ? L"サウンド"         : (pt ? L"Som" : L"Sound"), soundModeLabel(s.soundMode, s.language) },
            { ja ? L"オートセーブ"     : (pt ? L"Autosave" : L"Autosave"), s.autosaveEnabled ? yes : no },
            { ja ? L"言語"             : (pt ? L"Idioma" : L"Language"), langCodeLabel(s.language) },
        };

        if (inGameOverlay) {
            rows.push_back({ ja ? L"ゲームに戻る" : (pt ? L"Voltar ao Jogo" : L"Resume Game"), L"[ESC]" });
            rows.push_back({ ja ? L"メインメニューへ" : (pt ? L"Voltar ao Menu Principal" : L"Return to Main Menu"), L"[ENTER]" });
        } else {
            rows.push_back({ ja ? L"戻る" : (pt ? L"Voltar" : L"Back"), L"[ESC]" });
        }
        return rows;
    }

    void cycleOption(algol::core::UserSettings& s, int index, int dir) noexcept {
        auto wrap = [dir](int cur, int count) { return (cur + dir + count) % count; };
        switch (index) {
            case 0:
                s.graphicStyle = static_cast<algol::core::GraphicStyle>(wrap(static_cast<int>(s.graphicStyle), 7));
                break;
            case 1:
                s.scanlines = static_cast<algol::core::ScanlinePreset>(wrap(static_cast<int>(s.scanlines), 4));
                break;
            case 2:
                s.sharpen = !s.sharpen;
                break;
            case 3: {
                static constexpr double kMults[4] = { 0.5, 1.0, 2.0, 4.0 };
                int idx = 1;
                for (int i = 0; i < 4; ++i) if (s.xpMultiplier == kMults[i]) idx = i;
                s.xpMultiplier = kMults[wrap(idx, 4)];
                break;
            }
            case 4: {
                static constexpr double kMults[4] = { 0.5, 1.0, 2.0, 4.0 };
                int idx = 1;
                for (int i = 0; i < 4; ++i) if (s.mesetaMultiplier == kMults[i]) idx = i;
                s.mesetaMultiplier = kMults[wrap(idx, 4)];
                break;
            }
            case 5:
                s.aspectRatio = (s.aspectRatio == algol::core::AspectRatio::Ratio4x3)
                    ? algol::core::AspectRatio::Ratio16x9
                    : algol::core::AspectRatio::Ratio4x3;
                break;
            case 6:
                s.showMaps = !s.showMaps;
                break;
            case 7:
                s.soundMode = static_cast<algol::core::SoundMode>(wrap(static_cast<int>(s.soundMode), 3));
                break;
            case 8:
                s.autosaveEnabled = !s.autosaveEnabled;
                break;
            case 9:
                s.language = static_cast<algol::core::Language>(wrap(static_cast<int>(s.language), 3));
                break;
            default:
                break;
        }
    }
};

} // namespace algol::ui
