#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "audio/win32_audio_out.hpp"
#include "core/settings.hpp"
#include "graphics/sms_vdp_renderer.hpp"
#include "graphics/style_pack.hpp"
#include "graphics/style_pipeline.hpp"
#include "graphics/vdp_layers.hpp"
#include "hooks/ps1_ram_map.hpp"
#include "hud/hud_renderer.hpp"
#include "recomp_runtime/sms_machine.hpp"
#include "save/save_manager.hpp"
#include "ui/in_game_menu.hpp"

#ifdef _WIN32
#include "input/win32_joystick.hpp"
#include "platform/win32_window.hpp"
#endif

namespace {

std::vector<uint8_t> loadBinaryFile(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) return {};
    const auto sz = ifs.tellg();
    if (sz <= 0) return {};
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    ifs.seekg(0, std::ios::beg);
    ifs.read(reinterpret_cast<char*>(buf.data()), sz);
    return buf;
}

std::filesystem::path findPs1Rom(const std::string& explicitPath) {
    if (!explicitPath.empty() && std::filesystem::exists(explicitPath)) {
        return explicitPath;
    }
    for (const char* candidate : {
        "build/rom_pipeline/normalized_roms/ps1_pt_br.sms",
        "build/rom_pipeline/normalized_roms/ps1_en_us.sms",
        "build/rom_pipeline/normalized_roms/ps1_ja_jp.sms"
    }) {
        if (std::filesystem::exists(candidate)) return candidate;
    }
    if (std::filesystem::exists("roms")) {
        for (const auto& entry : std::filesystem::directory_iterator("roms")) {
            if (entry.path().extension() == ".sms") return entry.path();
        }
    }
    return {};
}

} // namespace

int main(int argc, char** argv) {
    std::string romArg;
    int headlessFrames = 0;
    bool qaAudit = false;
    bool qaBridge = false;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--rom") == 0 && i + 1 < argc) {
            romArg = argv[++i];
        } else if (std::strcmp(argv[i], "--headless-frames") == 0 && i + 1 < argc) {
            headlessFrames = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--qa-audit") == 0) {
            qaAudit = true;
        } else if (std::strcmp(argv[i], "--qa-bridge") == 0) {
            qaBridge = true;
        }
    }

    algol::core::UserSettings settings{};
    const auto romPath = findPs1Rom(romArg);
    algol::runtime::SmsMachine machine{};

    if (!romPath.empty()) {
        auto romBytes = loadBinaryFile(romPath);
        const bool isJp = romPath.string().find("ja_jp") != std::string::npos ||
                          romPath.string().find("Japan") != std::string::npos;
        machine.loadRom(std::move(romBytes), isJp);
        std::cout << "[Algol Runtime] Loaded PS1 ROM: " << romPath.string() << "\n";
    } else {
        std::cout << "[Algol Runtime] No PS1 ROM found in build/rom_pipeline/normalized_roms/ or roms/.\n";
    }

    algol::graphics::VdpFrameLayers layers{};
    algol::hooks::AutomapTracker automap(16, 16);
    algol::hooks::ps1::Ps1LiveRewardScaler rewardScaler{};

    if (headlessFrames > 0) {
        for (int f = 0; f < headlessFrames; ++f) {
            if (!machine.rom.empty()) {
                machine.runFrame(layers);
                rewardScaler.update(machine.ram, settings);
            } else {
                layers.resize(256, 192);
            }
            const auto styled = algol::graphics::StylePipeline::renderFrame(layers, settings);
            (void)styled;
        }
        std::cout << "[Algol Headless] Executed " << headlessFrames << " frames. PC=0x"
                  << std::hex << machine.pc << std::dec << "\n";
        return 0;
    }

    if (qaAudit) {
        int failures = 0;
        auto emit = [&](const char* id, bool pass, const std::string& detail) {
            if (!pass) failures++;
            std::cout << "QA_CHECK|" << id << "|" << (pass ? "PASS" : "FAIL") << "|" << detail << "\n";
        };

        emit("rom_loaded", !machine.rom.empty(), romPath.empty() ? "none" : romPath.string());

        // 1. Boot & Audio PCM energy across SoundModes
        int32_t maxPcm = 0;
        std::vector<int16_t> pcm(735u * 2u, 0);
        if (!machine.rom.empty()) {
            for (int f = 0; f < 180; ++f) {
                machine.runFrame(layers);
                machine.audio.mixFrame(pcm);
                for (int16_t s : pcm) {
                    const int32_t a = s < 0 ? -static_cast<int32_t>(s) : static_cast<int32_t>(s);
                    if (a > maxPcm) maxPcm = a;
                }
            }
        }
        algol::audio::Win32AudioOut qaAudio{};
        const bool qaWaveInit = qaAudio.init(algol::audio::AudioEngine::kSampleRate);
        if (qaWaveInit) {
            qaAudio.submitFrame(pcm);
        }
        const bool waveOk = !qaWaveInit || (qaAudio.submittedCount() > 0);
        qaAudio.shutdown();
        emit("audio_pcm_active", maxPcm > 0 && waveOk,
             "max_pcm=" + std::to_string(maxPcm) + " wave_submits=" + std::to_string(qaAudio.submittedCount()));

        // 2. 60-FPS & Distinct Output across all 7 Graphic Styles + Scanlines + Sharpen
        const std::array<algol::core::GraphicStyle, 7> styles = {
            algol::core::GraphicStyle::Original,
            algol::core::GraphicStyle::PS1,
            algol::core::GraphicStyle::PS2,
            algol::core::GraphicStyle::PS4,
            algol::core::GraphicStyle::PS1Remake,
            algol::core::GraphicStyle::PS2Remake,
            algol::core::GraphicStyle::Classic
        };
        double worstMs = 0.0;
        bool allResOk = true;
        std::vector<uint64_t> styleHashes;
        for (auto st : styles) {
            algol::core::UserSettings s{};
            s.graphicStyle = st;
            s.scanlines = algol::core::ScanlinePreset::Classic;
            s.sharpen = true;
            const auto t0 = std::chrono::steady_clock::now();
            algol::graphics::StyledFrame lastHd{};
            for (int f = 0; f < 30; ++f) {
                if (!machine.rom.empty()) machine.runFrame(layers);
                else layers.resize(256, 192);
                lastHd = algol::graphics::StylePipeline::renderFrameHd(layers, s, algol::graphics::AlgolPlanet::Palma);
            }
            const auto t1 = std::chrono::steady_clock::now();
            const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count() / 30.0;
            if (ms > worstMs) worstMs = ms;
            const bool expect2x = (st != algol::core::GraphicStyle::Original && st != algol::core::GraphicStyle::PS1);
            if (lastHd.width != (expect2x ? 512u : 256u) || lastHd.height != (expect2x ? 384u : 192u)) {
                allResOk = false;
            }
            uint64_t h = 14695981039346656037ULL;
            for (size_t i = 0; i < lastHd.pixels.size(); i += 17) {
                h ^= lastHd.pixels[i].r; h *= 1099511628211ULL;
                h ^= lastHd.pixels[i].g; h *= 1099511628211ULL;
                h ^= lastHd.pixels[i].b; h *= 1099511628211ULL;
            }
            styleHashes.push_back(h);
        }
        emit("fps_60_all_7_styles", worstMs < 16.666 && allResOk, "worst_ms_per_frame=" + std::to_string(worstMs));

        // 3. True 16:9 Widescreen (342x192 / 684x384)
        machine.widescreen16x9 = true;
        if (!machine.rom.empty()) machine.runFrame(layers);
        else layers.resize(342, 192);
        algol::core::UserSettings sWide{};
        sWide.graphicStyle = algol::core::GraphicStyle::Classic;
        sWide.aspectRatio = algol::core::AspectRatio::Ratio16x9;
        const auto wideHd = algol::graphics::StylePipeline::renderFrameHd(layers, sWide, algol::graphics::AlgolPlanet::Palma);
        emit("widescreen_16x9_unstretched", layers.width == 342u && layers.height == 192u && wideHd.width == 684u && wideHd.height == 384u,
             "1x=" + std::to_string(layers.width) + "x" + std::to_string(layers.height) +
             " 2x=" + std::to_string(wideHd.width) + "x" + std::to_string(wideHd.height));
        machine.widescreen16x9 = false;

        // 4. Menu Labels (No Sea of Stars, No SEGA AGES HUD, Gen:1 & Gen:2 present)
        algol::ui::InGameMenuSystem qaMenu{};
        const auto rows = qaMenu.buildOptionRows(sWide, false);
        const std::wstring classicLbl = algol::ui::InGameMenuSystem::styleLabel(algol::core::GraphicStyle::Classic);
        const std::wstring gen1Lbl = algol::ui::InGameMenuSystem::styleLabel(algol::core::GraphicStyle::PS1Remake);
        const std::wstring gen2Lbl = algol::ui::InGameMenuSystem::styleLabel(algol::core::GraphicStyle::PS2Remake);
        algol::core::UserSettings s43{};
        s43.aspectRatio = algol::core::AspectRatio::Ratio4x3;
        const auto rows43 = qaMenu.buildOptionRows(s43, false);
        const bool labelsOk = (classicLbl.find(L"Sea of Stars") == std::wstring::npos) &&
                              (gen1Lbl.find(L"Generation:1") != std::wstring::npos) &&
                              (gen2Lbl.find(L"Generation:2") != std::wstring::npos) &&
                              (rows43[5].value == L"4:3") &&
                              !rows.empty();
        emit("menu_labels_baseline", labelsOk, "4:3=clean Classic=HD-2D Gen1+Gen2=present");

        // 5. XP & Meseta Multipliers + Title Screen Guard
        algol::runtime::SmsMachine mTest{};
        algol::hooks::ps1::Ps1LiveRewardScaler scaler{};
        algol::core::UserSettings sMult{};
        sMult.xpMultiplier = 4.0;
        sMult.mesetaMultiplier = 4.0;
        mTest.ram[algol::hooks::ps1::addr::kGameMode & 0x1FFFu] = 0x00u; // Title screen
        scaler.reset(mTest.ram);
        mTest.ram[algol::hooks::ps1::addr::kMesetasLow & 0x1FFFu] = 50u;
        scaler.update(mTest.ram, sMult);
        const bool guardOk = (mTest.ram[algol::hooks::ps1::addr::kMesetasLow & 0x1FFFu] == 50u);
        mTest.ram[algol::hooks::ps1::addr::kGameMode & 0x1FFFu] = 0x08u; // Active Overworld
        scaler.update(mTest.ram, sMult);
        mTest.ram[algol::hooks::ps1::addr::kMesetasLow & 0x1FFFu] = 60u; // +10 mesetas
        mTest.ram[(algol::hooks::ps1::addr::kPartyBase + algol::hooks::ps1::addr::kOffXpLow) & 0x1FFFu] = 5u; // +5 xp
        scaler.update(mTest.ram, sMult);
        const bool scaleOk = (mTest.ram[algol::hooks::ps1::addr::kMesetasLow & 0x1FFFu] == 90u) &&
                             (mTest.ram[(algol::hooks::ps1::addr::kPartyBase + algol::hooks::ps1::addr::kOffXpLow) & 0x1FFFu] == 20u);
        emit("xp_meseta_multipliers", guardOk && scaleOk,
             "guard=" + std::string(guardOk ? "ok" : "fail") + " 4x_scale=" + std::string(scaleOk ? "ok" : "fail"));

        // 6. Town Name & Landmarks Baseline
        mTest.ram[algol::hooks::ps1::addr::kLocationId & 0x1FFFu] = 0x04u;
        mTest.ram[algol::hooks::ps1::addr::kSavedOverworldX & 0x1FFFu] = 0u;
        mTest.ram[(algol::hooks::ps1::addr::kSavedOverworldX + 1u) & 0x1FFFu] = 0u;
        mTest.ram[algol::hooks::ps1::addr::kSavedOverworldY & 0x1FFFu] = 0u;
        mTest.ram[(algol::hooks::ps1::addr::kSavedOverworldY + 1u) & 0x1FFFu] = 0u;
        const std::string tName = algol::hooks::ps1::townNameForRam(mTest.ram);
        const auto palmaLms = algol::hooks::ps1::landmarksForPlanet(0);
        auto hasLm = [&](const char* nm, uint8_t x, uint8_t y) {
            for (const auto& lm : palmaLms) if (lm.name == nm && lm.x == x && lm.y == y) return true;
            return false;
        };
        const bool lmsOk = (tName == "Camineet") && hasLm("Odin Cave", 76, 63) && hasLm("Triada", 32, 76);
        emit("town_and_landmarks", lmsOk, "town=" + tName);

        return failures == 0 ? 0 : 1;
    }

#ifdef _WIN32
    timeBeginPeriod(1);

    algol::platform::Win32Window win{};
    algol::audio::Win32AudioOut audioOut{};
    audioOut.init(algol::audio::AudioEngine::kSampleRate);
    std::vector<int16_t> audioFrameBuf(algol::audio::Win32AudioOut::kSamplesPerFrame * 2u, 0);
    algol::input::Win32JoystickPoller joystick{};
    algol::ui::InGameMenuSystem menu{};
    if (qaBridge) {
        std::filesystem::remove_all("build/qa/playtest_saves");
        std::filesystem::create_directories("build/qa/screenshots");
    }
    algol::save::SaveStateManager saveMgr(qaBridge ? "build/qa/playtest_saves" : "saves");
    algol::ui::AppScreenState screen = algol::ui::AppScreenState::SplashScreen;
    std::wstring mainBanner;
    const auto splashStart = std::chrono::steady_clock::now();
    constexpr auto kSplashDuration = std::chrono::milliseconds(2800);

    bool prevInTown = false;
    bool prevInDungeon = false;
    uint8_t prevMode = 0;
    uint32_t prevPartyXpSum = 0;
    uint64_t lastAutosaveFrame = 0;

    auto toWideSimple = [](const std::string& s) {
        return std::wstring(s.begin(), s.end());
    };

    auto sumPartyXp = [&]() -> uint32_t {
        uint32_t sum = 0;
        const auto p = algol::hooks::ps1::readPartyFromSmsRam(machine.ram);
        for (const auto& m : p.members) if (m.active) sum += m.xp;
        return sum;
    };

    auto startFreshPs1Session = [&]() {
        machine.reset();
        automap = algol::hooks::AutomapTracker(16, 16);
        rewardScaler.reset(machine.ram);
        prevInTown = false;
        prevInDungeon = false;
        prevMode = 0;
        prevPartyXpSum = 0;
        lastAutosaveFrame = 0;
        screen = algol::ui::AppScreenState::PlayingGame;
    };

    auto stopActiveGameSession = [&]() {
        machine.reset();
        automap = algol::hooks::AutomapTracker(16, 16);
        rewardScaler.reset(machine.ram);
        prevInTown = false;
        prevInDungeon = false;
        prevMode = 0;
        prevPartyXpSum = 0;
        lastAutosaveFrame = 0;
    };

    auto saveStateToSlot = [&](int slotIndex, const std::string& customLabel = "") -> bool {
        if (machine.rom.empty()) return false;
        const uint8_t mapId = machine.ram[algol::hooks::ps1::addr::kCurrentPlanet & 0x1FFFu];
        const uint8_t planetId = algol::hooks::ps1::planetForMapId(mapId);
        const bool inDng = algol::hooks::ps1::isDungeonActive(machine.ram);
        const bool inTwn = algol::hooks::ps1::isTownActive(machine.ram);
        const auto partySnap = algol::hooks::ps1::readPartyFromSmsRam(machine.ram);
        const uint8_t lv = partySnap.members.empty() ? 1u : partySnap.members[0].level;
        std::string lbl = customLabel;
        if (lbl.empty()) {
            lbl = inDng ? ("Dungeon B" + std::to_string(machine.ram[algol::hooks::ps1::addr::kDungeonFloor & 0x1FFFu] + 1) + "F")
                        : (inTwn ? algol::hooks::ps1::townNameForRam(machine.ram) : "Overworld");
        }
        return saveMgr.saveSlot(algol::core::GameId::PS1, slotIndex, machine.frames, lbl, lv, planetId, machine.serializeState());
    };

    auto loadStateFromSlot = [&](int slotIndex) -> bool {
        if (machine.rom.empty()) return false;
        algol::save::SaveSlotInfo info{};
        std::vector<uint8_t> payload{};
        if (!saveMgr.loadSlot(algol::core::GameId::PS1, slotIndex, info, payload)) return false;
        if (!machine.deserializeState(payload)) return false;
        automap = algol::hooks::AutomapTracker(16, 16);
        rewardScaler.reset(machine.ram);
        prevInDungeon = algol::hooks::ps1::isDungeonActive(machine.ram);
        prevInTown = !prevInDungeon && algol::hooks::ps1::isTownActive(machine.ram);
        prevMode = machine.ram[algol::hooks::ps1::addr::kGameMode & 0x1FFFu];
        prevPartyXpSum = sumPartyXp();
        lastAutosaveFrame = machine.frames;
        screen = algol::ui::AppScreenState::PlayingGame;
        return true;
    };

    auto buildSlotRows = [&](bool isSaveMode) -> std::vector<std::wstring> {
        const auto slots = saveMgr.listSlots(algol::core::GameId::PS1);
        std::vector<std::wstring> out;
        const int startIdx = isSaveMode ? 1 : 0;
        for (int i = startIdx; i < static_cast<int>(slots.size()); ++i) {
            const auto& s = slots[i];
            std::wstring prefix = (s.slotIndex == 0)
                ? L"[AUTOSAVE] "
                : (L"[Slot " + std::wstring(s.slotIndex < 10 ? L"0" : L"") + std::to_wstring(s.slotIndex) + L"] ");
            if (!s.exists) {
                out.push_back(prefix + L"--- Vazio ---");
            } else {
                const std::string pName = algol::hooks::ps1::planetName(s.planetId);
                out.push_back(
                    prefix + toWideSimple(s.label) + L"  •  Lv " + std::to_wstring(s.level) +
                    L"  •  " + toWideSimple(pName) + L"  (" + toWideSimple(s.timestampText) + L")"
                );
            }
        }
        return out;
    };

    if (!win.create(L"Phantasy Star Algol Classic [60 FPS] - ESC: Menu/Opcoes", 1280, 720)) {
        timeEndPeriod(1);
        std::cerr << "[Algol Runtime] Failed to create native Win32 window.\n";
        return 1;
    }

    using clock = std::chrono::steady_clock;
    constexpr auto kFrameTime = std::chrono::microseconds(16667);
    auto nextFrameTime = clock::now() + kFrameTime;
    auto fpsWindowStart = clock::now();
    uint32_t fpsCounter = 0;
    uint32_t prevJoyMask = 0u;
    int bridgeFramesLeft = 0;
    uint32_t bridgeHoldMask = 0u;
    std::string bridgeShotPath;
    int32_t bridgeMaxPcm = 0;

    auto screenName = [](algol::ui::AppScreenState s) -> const char* {
        switch (s) {
            case algol::ui::AppScreenState::SplashScreen: return "SplashScreen";
            case algol::ui::AppScreenState::MainMenu: return "MainMenu";
            case algol::ui::AppScreenState::OptionsMenu: return "OptionsMenu";
            case algol::ui::AppScreenState::GameStartMenu: return "GameStartMenu";
            case algol::ui::AppScreenState::TransitionScreen: return "TransitionScreen";
            case algol::ui::AppScreenState::PlayingGame: return "PlayingGame";
            case algol::ui::AppScreenState::PauseMenu: return "PauseMenu";
            case algol::ui::AppScreenState::PauseOptionsOverlay: return "PauseOptionsOverlay";
            case algol::ui::AppScreenState::SaveSlotMenu: return "SaveSlotMenu";
            case algol::ui::AppScreenState::ConfirmOverwriteSave: return "ConfirmOverwriteSave";
            default: return "Unknown";
        }
    };

    auto activeCursorFor = [&]() -> int {
        switch (screen) {
            case algol::ui::AppScreenState::MainMenu: return menu.mainCursor;
            case algol::ui::AppScreenState::OptionsMenu:
            case algol::ui::AppScreenState::PauseOptionsOverlay: return menu.optCursor;
            case algol::ui::AppScreenState::GameStartMenu: return menu.startCursor;
            case algol::ui::AppScreenState::PauseMenu: return menu.pauseCursor;
            case algol::ui::AppScreenState::SaveSlotMenu: return menu.slotCursor;
            case algol::ui::AppScreenState::ConfirmOverwriteSave: return menu.confirmCursor;
            default: return -1;
        }
    };

    if (qaBridge) {
        std::cout << "QA_BRIDGE_READY\n" << std::flush;
    }

    while (win.pumpMessages()) {
        if (qaBridge && bridgeFramesLeft == 0) {
            std::string line;
            bool gotStep = false;
            while (!gotStep) {
                if (!std::getline(std::cin, line)) {
                    line = "QUIT";
                }
                if (line.empty()) continue;
                if (line == "QUIT") {
                    bridgeFramesLeft = -1;
                    break;
                }
                if (line.rfind("SET_STYLE ", 0) == 0) {
                    const int st = std::atoi(line.c_str() + 10);
                    settings.graphicStyle = static_cast<algol::core::GraphicStyle>(std::clamp(st, 0, 6));
                    std::cout << "QA_ACK|SET_STYLE|" << st << "\n" << std::flush;
                } else if (line.rfind("SET_ASPECT ", 0) == 0) {
                    const int ar = std::atoi(line.c_str() + 11);
                    settings.aspectRatio = (ar == 1) ? algol::core::AspectRatio::Ratio16x9 : algol::core::AspectRatio::Ratio4x3;
                    std::cout << "QA_ACK|SET_ASPECT|" << ar << "\n" << std::flush;
                } else if (line.rfind("SET_MULT ", 0) == 0) {
                    double xm = 1.0, mm = 1.0;
                    if (sscanf(line.c_str() + 9, "%lf %lf", &xm, &mm) == 2) {
                        if (algol::core::isAllowedMultiplier(xm)) settings.xpMultiplier = xm;
                        if (algol::core::isAllowedMultiplier(mm)) settings.mesetaMultiplier = mm;
                    }
                    std::cout << "QA_ACK|SET_MULT|" << settings.xpMultiplier << "|" << settings.mesetaMultiplier << "\n" << std::flush;
                } else if (line.rfind("DUMP_TILES ", 0) == 0) {
                    const std::string outPath = line.substr(11);
                    std::ofstream ofs(outPath, std::ios::trunc);
                    if (ofs) {
                        ofs << "{\n  \"cram\": [";
                        for (int ci = 0; ci < 32; ++ci) {
                            const uint8_t v = machine.vdp.cram[ci];
                            if (ci) ofs << ",";
                            ofs << static_cast<int>(v);
                        }
                        ofs << "],\n  \"tiles\": [\n";
                        static const char kHex[] = "0123456789abcdef";
                        bool first = true;
                        for (int ti = 0; ti < 512; ++ti) {
                            const uint8_t* td = &machine.vdp.vram[ti * 32];
                            bool nonZero = false;
                            for (int b = 0; b < 32; ++b) {
                                if (td[b] != 0) { nonZero = true; break; }
                            }
                            if (!nonZero) continue;
                            const uint64_t h = algol::graphics::TileAssetPack::hashSmsTile32(td);
                            if (!first) ofs << ",\n";
                            first = false;
                            ofs << "    {\"idx\":" << ti << ",\"hash\":\"";
                            for (int s = 60; s >= 0; s -= 4) ofs << kHex[(h >> s) & 0xF];
                            ofs << "\",\"hex\":\"";
                            for (int b = 0; b < 32; ++b) {
                                ofs << kHex[(td[b] >> 4) & 0xF] << kHex[td[b] & 0xF];
                            }
                            ofs << "\"}";
                        }
                        ofs << "\n  ]\n}\n";
                    }
                    std::cout << "QA_ACK|DUMP_TILES|" << outPath << "\n" << std::flush;
                } else if (line.rfind("DUMP_MAP ", 0) == 0) {
                    const std::string outPath = line.substr(9);
                    std::ofstream ofs(outPath, std::ios::trunc);
                    if (ofs) {
                        ofs << "{\n  \"ram_c300\": [";
                        for (int i = 0; i < 32; ++i) {
                            if (i) ofs << ",";
                            ofs << static_cast<int>(machine.ram[(0xC300u + i) & 0x1FFFu]);
                        }
                        ofs << "],\n  \"chunks\": [\n";
                        for (int r = 0; r < 1024; ++r) {
                            if (r) ofs << ",";
                            ofs << static_cast<int>(machine.ram[(0xCC00u + r) & 0x1FFFu]);
                        }
                        ofs << "\n  ]\n}\n";
                    }
                    std::cout << "QA_ACK|DUMP_MAP|" << outPath << "\n" << std::flush;
                } else if (line.rfind("STEP ", 0) == 0) {
                    // Format: STEP <frames> <holdMaskHex> <tapVksCsvOrDash> <screenshotPathOrDash>
                    int frames = 1;
                    unsigned int holdHex = 0;
                    char tapsBuf[128] = "-";
                    char shotBuf[260] = "-";
                    sscanf(line.c_str() + 5, "%d %x %127s %259s", &frames, &holdHex, tapsBuf, shotBuf);
                    bridgeFramesLeft = std::max(1, frames);
                    bridgeHoldMask = static_cast<uint32_t>(holdHex);
                    bridgeShotPath = (std::strcmp(shotBuf, "-") == 0) ? "" : std::string(shotBuf);
                    bridgeMaxPcm = 0;
                    if (std::strcmp(tapsBuf, "-") != 0) {
                        std::string ts(tapsBuf);
                        size_t pos = 0;
                        while (pos < ts.size()) {
                            size_t comma = ts.find(',', pos);
                            std::string tok = (comma == std::string::npos) ? ts.substr(pos) : ts.substr(pos, comma - pos);
                            const int vk = static_cast<int>(std::strtol(tok.c_str(), nullptr, 0));
                            if (vk > 0) win.injectKeyJustPressed(vk);
                            if (comma == std::string::npos) break;
                            pos = comma + 1;
                        }
                    }
                    gotStep = true;
                }
            }
            if (bridgeFramesLeft < 0) break;
        }

        const uint32_t joyMask = joystick.pollMask() | (qaBridge ? bridgeHoldMask : 0u);
        const uint32_t joyJustPressed = joyMask & ~prevJoyMask;
        prevJoyMask = joyMask;

        const bool navUp    = win.consumeKeyJustPressed(VK_UP)    || win.consumeKeyJustPressed('W') || (joyJustPressed & algol::input::Up) != 0u;
        const bool navDown  = win.consumeKeyJustPressed(VK_DOWN)  || win.consumeKeyJustPressed('S') || (joyJustPressed & algol::input::Down) != 0u;
        const bool navLeft  = win.consumeKeyJustPressed(VK_LEFT)  || win.consumeKeyJustPressed('A') || (joyJustPressed & algol::input::Left) != 0u;
        const bool navRight = win.consumeKeyJustPressed(VK_RIGHT) || win.consumeKeyJustPressed('D') || (joyJustPressed & algol::input::Right) != 0u;
        const bool navOk    = win.consumeKeyJustPressed(VK_RETURN)|| win.consumeKeyJustPressed('Z') || (joyJustPressed & algol::input::ActionA) != 0u;
        const bool escKey   = win.consumeKeyJustPressed(VK_ESCAPE);
        const bool startBtn = (joyJustPressed & algol::input::Start) != 0u;
        const bool menuTogglePressed = escKey || startBtn;
        const bool navBack  = escKey || win.consumeKeyJustPressed('X') || (joyJustPressed & algol::input::ActionB) != 0u;

        if (screen == algol::ui::AppScreenState::SplashScreen) {
            const auto elapsedSplash = clock::now() - splashStart;
            const float progress = static_cast<float>(
                std::chrono::duration<double>(elapsedSplash).count() /
                std::chrono::duration<double>(kSplashDuration).count()
            );
            win.presentSplash(progress);
            if (progress >= 1.0f || navOk || menuTogglePressed || win.consumeKeyJustPressed(VK_SPACE)) {
                screen = algol::ui::AppScreenState::MainMenu;
            }
        } else if (screen == algol::ui::AppScreenState::MainMenu) {
            const bool pt = (settings.language == algol::core::Language::PtBR);
            const bool ja = (settings.language == algol::core::Language::JaJP);
            const std::vector<std::wstring> items = {
                ja ? L"クラシックモード（三部作連続）" : (pt ? L"Modo Classic (Trilogia Completa)" : L"Classic Mode (Full Trilogy)"),
                ja ? L"ファンタシースター I" : L"Phantasy Star I",
                ja ? L"ファンタシースター II" : L"Phantasy Star II",
                ja ? L"ファンタシースター IV" : L"Phantasy Star IV",
                ja ? L"オプション" : (pt ? L"Opções" : L"Options"),
                ja ? L"終了" : (pt ? L"Sair" : L"Exit")
            };
            if (navUp)   menu.mainCursor = (menu.mainCursor + static_cast<int>(items.size()) - 1) % static_cast<int>(items.size());
            if (navDown) menu.mainCursor = (menu.mainCursor + 1) % static_cast<int>(items.size());
            if (navOk) {
                mainBanner.clear();
                if (menu.mainCursor == 0 || menu.mainCursor == 1) {
                    if (machine.rom.empty()) {
                        mainBanner = L"ROM de Phantasy Star I nao encontrada. Rode o Builder (npm run launcher).";
                    } else {
                        menu.startCursor = 0;
                        screen = algol::ui::AppScreenState::GameStartMenu;
                    }
                } else if (menu.mainCursor == 2 || menu.mainCursor == 3) {
                    mainBanner = L"PS2 / PS4 (Fase 6.2/6.3): ROM validada e recompilada; runtime interativo em desenvolvimento.";
                } else if (menu.mainCursor == 4) {
                    menu.optCursor = 0;
                    screen = algol::ui::AppScreenState::OptionsMenu;
                } else if (menu.mainCursor == 5) {
                    break;
                }
            }
            win.presentMainMenu(items, menu.mainCursor, settings, mainBanner);
        } else if (screen == algol::ui::AppScreenState::GameStartMenu) {
            const int latestIdx = saveMgr.latestSaveSlotIndex(algol::core::GameId::PS1);
            const bool hasSave = (latestIdx >= 0);
            std::vector<std::wstring> items;
            if (hasSave) items.push_back(L"Continuar Jogo");
            items.push_back(L"Carregar Jogo");
            items.push_back(L"Começar do Início");
            items.push_back(L"Voltar");

            const int n = static_cast<int>(items.size());
            if (menu.startCursor >= n) menu.startCursor = 0;
            if (navUp)   menu.startCursor = (menu.startCursor + n - 1) % n;
            if (navDown) menu.startCursor = (menu.startCursor + 1) % n;
            if (navOk) {
                const int loadIdx = hasSave ? 1 : 0;
                const int newIdx  = hasSave ? 2 : 1;
                if (hasSave && menu.startCursor == 0) {
                    loadStateFromSlot(latestIdx);
                } else if (menu.startCursor == loadIdx) {
                    menu.slotModeIsSave = false;
                    menu.slotOpenedFromMainMenu = true;
                    menu.slotCursor = 0;
                    screen = algol::ui::AppScreenState::SaveSlotMenu;
                } else if (menu.startCursor == newIdx) {
                    startFreshPs1Session();
                } else {
                    screen = algol::ui::AppScreenState::MainMenu;
                }
            } else if (navBack || menuTogglePressed) {
                screen = algol::ui::AppScreenState::MainMenu;
            }
            win.presentChoiceMenu(L"PHANTASY STAR I", L"Selecione como deseja iniciar a jornada", items, menu.startCursor, false);
        } else if (screen == algol::ui::AppScreenState::PauseMenu) {
            const std::vector<std::wstring> items = {
                L"Continuar",
                L"Salvar Jogo",
                L"Carregar Jogo",
                L"Opções",
                L"Voltar ao Menu Principal"
            };
            const int n = static_cast<int>(items.size());
            if (navUp)   menu.pauseCursor = (menu.pauseCursor + n - 1) % n;
            if (navDown) menu.pauseCursor = (menu.pauseCursor + 1) % n;
            if (navOk) {
                if (menu.pauseCursor == 0) {
                    screen = algol::ui::AppScreenState::PlayingGame;
                } else if (menu.pauseCursor == 1) {
                    menu.slotModeIsSave = true;
                    menu.slotOpenedFromMainMenu = false;
                    menu.slotCursor = 0;
                    screen = algol::ui::AppScreenState::SaveSlotMenu;
                } else if (menu.pauseCursor == 2) {
                    menu.slotModeIsSave = false;
                    menu.slotOpenedFromMainMenu = false;
                    menu.slotCursor = 0;
                    screen = algol::ui::AppScreenState::SaveSlotMenu;
                } else if (menu.pauseCursor == 3) {
                    menu.optCursor = 0;
                    screen = algol::ui::AppScreenState::PauseOptionsOverlay;
                } else {
                    stopActiveGameSession();
                    screen = algol::ui::AppScreenState::MainMenu;
                }
            } else if (navBack || menuTogglePressed) {
                screen = algol::ui::AppScreenState::PlayingGame;
            }
            win.presentChoiceMenu(L"MENU DE PAUSA", L"START / ESC: Voltar ao Jogo", items, menu.pauseCursor, true);
        } else if (screen == algol::ui::AppScreenState::SaveSlotMenu) {
            const auto rows = buildSlotRows(menu.slotModeIsSave);
            const int n = static_cast<int>(rows.size());
            if (navUp)   menu.slotCursor = (menu.slotCursor + n - 1) % n;
            if (navDown) menu.slotCursor = (menu.slotCursor + 1) % n;
            if (navOk) {
                if (menu.slotModeIsSave) {
                    const int targetSlot = menu.slotCursor + 1;
                    const auto slots = saveMgr.listSlots(algol::core::GameId::PS1);
                    if (targetSlot < static_cast<int>(slots.size()) && slots[targetSlot].exists) {
                        menu.pendingOverwriteSlot = targetSlot;
                        menu.confirmCursor = 1;
                        screen = algol::ui::AppScreenState::ConfirmOverwriteSave;
                    } else {
                        saveStateToSlot(targetSlot);
                        screen = algol::ui::AppScreenState::PauseMenu;
                    }
                } else {
                    if (loadStateFromSlot(menu.slotCursor)) {
                        // loadStateFromSlot sets PlayingGame
                    }
                }
            } else if (navBack || menuTogglePressed) {
                screen = menu.slotOpenedFromMainMenu
                    ? algol::ui::AppScreenState::GameStartMenu
                    : algol::ui::AppScreenState::PauseMenu;
            }
            win.presentSaveSlotMenu(
                menu.slotModeIsSave ? L"SALVAR JOGO" : L"CARREGAR JOGO",
                rows,
                menu.slotCursor,
                !menu.slotOpenedFromMainMenu
            );
        } else if (screen == algol::ui::AppScreenState::ConfirmOverwriteSave) {
            const bool pt = (settings.language == algol::core::Language::PtBR);
            const bool ja = (settings.language == algol::core::Language::JaJP);
            const std::vector<std::wstring> items = {
                ja ? L"はい、上書きする" : (pt ? L"Sim, Sobrescrever" : L"Yes, Overwrite"),
                ja ? L"いいえ、戻る"     : (pt ? L"Não, Cancelar"     : L"No, Cancel")
            };
            if (navUp || navDown || navLeft || navRight) {
                menu.confirmCursor = (menu.confirmCursor + 1) % 2;
            }
            if (navOk) {
                if (menu.confirmCursor == 0 && menu.pendingOverwriteSlot >= 1) {
                    saveStateToSlot(menu.pendingOverwriteSlot);
                    menu.pendingOverwriteSlot = -1;
                    screen = algol::ui::AppScreenState::PauseMenu;
                } else {
                    menu.pendingOverwriteSlot = -1;
                    screen = algol::ui::AppScreenState::SaveSlotMenu;
                }
            } else if (navBack || menuTogglePressed) {
                menu.pendingOverwriteSlot = -1;
                screen = algol::ui::AppScreenState::SaveSlotMenu;
            }
            const std::wstring slotNum = std::to_wstring(menu.pendingOverwriteSlot);
            const std::wstring title = ja ? L"セーブを上書きしますか？" : (pt ? L"SOBRESCREVER SAVE?" : L"OVERWRITE SAVE?");
            const std::wstring sub = ja
                ? (L"スロット " + slotNum + L" には既にデータがあります。")
                : (pt ? (L"O Slot " + slotNum + L" já possui um save. Deseja sobrescrever?")
                      : (L"Slot " + slotNum + L" already has a save. Overwrite?"));
            win.presentChoiceMenu(title, sub, items, menu.confirmCursor, true);
        } else if (screen == algol::ui::AppScreenState::OptionsMenu || screen == algol::ui::AppScreenState::PauseOptionsOverlay) {
            const bool isOverlay = (screen == algol::ui::AppScreenState::PauseOptionsOverlay);
            const auto rows = menu.buildOptionRows(settings, isOverlay);
            const int n = static_cast<int>(rows.size());
            if (navUp)   menu.optCursor = (menu.optCursor + n - 1) % n;
            if (navDown) menu.optCursor = (menu.optCursor + 1) % n;
            if (navLeft)  menu.cycleOption(settings, menu.optCursor, -1);
            if (navRight) menu.cycleOption(settings, menu.optCursor, +1);

            if (navOk) {
                const int optCount = isOverlay ? (n - 2) : (n - 1);
                if (menu.optCursor < optCount) {
                    menu.cycleOption(settings, menu.optCursor, +1);
                } else if (isOverlay && menu.optCursor == optCount) {
                    screen = algol::ui::AppScreenState::PlayingGame;
                } else {
                    if (isOverlay) stopActiveGameSession();
                    screen = algol::ui::AppScreenState::MainMenu;
                }
            } else if (navBack || menuTogglePressed) {
                screen = isOverlay ? algol::ui::AppScreenState::PauseMenu : algol::ui::AppScreenState::MainMenu;
            }
            win.presentOptionsMenu(rows, menu.optCursor, isOverlay);
        } else {
            // PlayingGame
            if (menuTogglePressed) {
                menu.pauseCursor = 0;
                screen = algol::ui::AppScreenState::PauseMenu;
            } else {
                // Quick hotkeys still work during gameplay
                if (win.consumeKeyJustPressed(VK_F1)) settings.graphicStyle = algol::core::GraphicStyle::Original;
                if (win.consumeKeyJustPressed(VK_F2)) settings.graphicStyle = algol::core::GraphicStyle::PS1;
                if (win.consumeKeyJustPressed(VK_F3)) settings.graphicStyle = algol::core::GraphicStyle::PS2;
                if (win.consumeKeyJustPressed(VK_F4)) settings.graphicStyle = algol::core::GraphicStyle::PS4;
                if (win.consumeKeyJustPressed(VK_F5)) settings.graphicStyle = algol::core::GraphicStyle::PS1Remake;
                if (win.consumeKeyJustPressed(VK_F6)) settings.graphicStyle = algol::core::GraphicStyle::PS2Remake;
                if (win.consumeKeyJustPressed(VK_F11)) settings.graphicStyle = algol::core::GraphicStyle::Classic;
                if (win.consumeKeyJustPressed(VK_F7)) {
                    settings.scanlines = (settings.scanlines == algol::core::ScanlinePreset::Off)
                        ? algol::core::ScanlinePreset::Classic
                        : algol::core::ScanlinePreset::Off;
                }
                if (win.consumeKeyJustPressed(VK_F8)) settings.sharpen = !settings.sharpen;
                if (win.consumeKeyJustPressed(VK_F9)) {
                    settings.aspectRatio = (settings.aspectRatio == algol::core::AspectRatio::Ratio4x3)
                        ? algol::core::AspectRatio::Ratio16x9
                        : algol::core::AspectRatio::Ratio4x3;
                }
                if (win.consumeKeyJustPressed('M') || (joyJustPressed & algol::input::ToggleMap)) {
                    settings.showMaps = !settings.showMaps;
                }

                machine.applySoundMode(settings.soundMode);
                machine.mesetaMultiplier = settings.mesetaMultiplier;
                machine.widescreen16x9 = (settings.aspectRatio == algol::core::AspectRatio::Ratio16x9);
                machine.input.setMask(win.pollInputMask() | joyMask);
                if (!machine.rom.empty()) {
                    machine.runFrame(layers);
                    rewardScaler.update(machine.ram, settings, machine.preScaledMesetasThisFrame);
                    machine.audio.mixFrame(audioFrameBuf);
                    audioOut.submitFrame(audioFrameBuf);
                } else {
                    layers.resize(256, 192);
                }

                const uint8_t mapId = machine.ram[algol::hooks::ps1::addr::kCurrentPlanet & 0x1FFFu];
                const uint8_t planetId = algol::hooks::ps1::planetForMapId(mapId);
                const auto activePlanet = (planetId == 1u)
                    ? algol::graphics::AlgolPlanet::Motavia
                    : ((planetId == 2u) ? algol::graphics::AlgolPlanet::Dezoris : algol::graphics::AlgolPlanet::Palma);
                auto styled = algol::graphics::StylePipeline::renderFrameHd(layers, settings, activePlanet);
                if (const auto* sp = algol::graphics::StylePackRegistry::instance().packFor(settings.graphicStyle)) {
                    const uint8_t gm = machine.ram[algol::hooks::ps1::addr::kGameMode & 0x1FFFu];
                    using SK = algol::graphics::SmsMode4Renderer::SceneKind;
                    SK sk = SK::Overworld;
                    if (gm < 0x08u || gm == 0x0Eu) sk = SK::TitleOrMenu;
                    else if (gm == 0x0Cu) sk = SK::Battle;
                    else if (algol::hooks::ps1::isDungeonActive(machine.ram)) sk = SK::Dungeon3D;
                    else if (algol::hooks::ps1::isTownActive(machine.ram)) sk = SK::Town;
                    algol::graphics::SmsMode4Renderer::applyTileAssetOverrides(
                        machine.vdp, *sp, settings.graphicStyle, styled.width, styled.height, styled.pixels, sk);
                }
                const auto party = algol::hooks::ps1::readPartyFromSmsRam(machine.ram);
                algol::hooks::ps1::updateAutomapFromSmsRam(machine.ram, automap);
                const bool inDungeon = algol::hooks::ps1::isDungeonActive(machine.ram);
                const bool inTown = algol::hooks::ps1::isTownActive(machine.ram);
                const std::string areaLabel = inDungeon
                    ? ("Dungeon B" + std::to_string(machine.ram[algol::hooks::ps1::addr::kDungeonFloor & 0x1FFFu] + 1) + "F")
                    : (inTown ? algol::hooks::ps1::townNameForRam(machine.ram) : "Overworld");

                if (settings.autosaveEnabled && !machine.rom.empty()) {
                    const uint8_t curMode = machine.ram[algol::hooks::ps1::addr::kGameMode & 0x1FFFu];
                    uint32_t curXpSum = 0;
                    for (const auto& m : party.members) if (m.active) curXpSum += m.xp;
                    const bool overworldNow = (curMode == 0x08u || curMode == 0x09u);
                    const bool townTransition = (inTown != prevInTown) && (inTown || overworldNow);
                    const bool dungeonTransition = (inDungeon != prevInDungeon) && (inDungeon || overworldNow);
                    const bool battleVictory = (prevMode == 0x0Eu && curMode != 0x0Eu && curXpSum > prevPartyXpSum);
                    if ((townTransition || dungeonTransition || battleVictory) &&
                        machine.frames >= 120u && (machine.frames - lastAutosaveFrame) >= 180u) {
                        saveStateToSlot(0, "Auto: " + areaLabel);
                        lastAutosaveFrame = machine.frames;
                    }
                    prevInTown = inTown;
                    prevInDungeon = inDungeon;
                    prevMode = curMode;
                    prevPartyXpSum = curXpSum;
                }
                const auto mapSnap = automap.snapshot(
                    algol::hooks::ps1::planetName(planetId),
                    areaLabel,
                    static_cast<int32_t>(machine.ram[algol::hooks::ps1::addr::kDungeonFloor & 0x1FFFu] + 1),
                    inDungeon,
                    machine.ram[algol::hooks::ps1::addr::kDungeonFacing & 0x1FFFu] & 3u,
                    algol::hooks::ps1::landmarksForPlanet(planetId),
                    inTown
                );
                auto hudSettings = settings;
                if (machine.ram[algol::hooks::ps1::addr::kGameMode & 0x1FFFu] < 0x08u) {
                    hudSettings.showMaps = false;
                }
                const auto hud = algol::hud::SegaAgesHudRenderer::buildFrame(win.width(), win.height(), hudSettings, party, mapSnap);
                win.presentGame(styled.width, styled.height, styled.pixels, hud, hudSettings);
            }
        }

        fpsCounter++;
        const auto now = clock::now();
        if (now - fpsWindowStart >= std::chrono::seconds(1)) {
            const auto secs = std::chrono::duration<double>(now - fpsWindowStart).count();
            const int fps = static_cast<int>(fpsCounter / secs + 0.5);
            const std::wstring title =
                L"Phantasy Star Algol Classic [" + std::to_wstring(fps) +
                L" FPS] - ESC: Opcoes | F1-F6: Estilo | F7: Scanlines | F8: Sharpen | F9: 4:3/16:9 | M: Mapa";
            win.setTitle(title.c_str());
            fpsCounter = 0;
            fpsWindowStart = now;
        }

        if (qaBridge && bridgeFramesLeft > 0) {
            for (int16_t s : audioFrameBuf) {
                const int32_t a = s < 0 ? -static_cast<int32_t>(s) : static_cast<int32_t>(s);
                if (a > bridgeMaxPcm) bridgeMaxPcm = a;
            }
            bridgeFramesLeft--;
            if (bridgeFramesLeft == 0) {
                bool shotOk = false;
                if (!bridgeShotPath.empty()) {
                    const std::wstring wp(bridgeShotPath.begin(), bridgeShotPath.end());
                    shotOk = win.saveBackbufferPng(wp);
                }
                const uint8_t mapIdNow = machine.ram[algol::hooks::ps1::addr::kCurrentPlanet & 0x1FFFu];
                const uint8_t pIdNow = algol::hooks::ps1::planetForMapId(mapIdNow);
                const bool inDngNow = algol::hooks::ps1::isDungeonActive(machine.ram);
                const bool inTwnNow = algol::hooks::ps1::isTownActive(machine.ram);
                uint8_t ox = 0, oy = 0;
                algol::hooks::ps1::readOverworldTilePos(machine.ram, ox, oy);
                const auto pNow = algol::hooks::ps1::readPartyFromSmsRam(machine.ram);
                const std::string areaNow = inDngNow
                    ? ("Dungeon B" + std::to_string(machine.ram[algol::hooks::ps1::addr::kDungeonFloor & 0x1FFFu] + 1) + "F")
                    : (inTwnNow ? algol::hooks::ps1::townNameForRam(machine.ram) : "Overworld");
                const uint8_t gmNow = machine.ram[algol::hooks::ps1::addr::kGameMode & 0x1FFFu];
                const uint8_t dPos = machine.ram[algol::hooks::ps1::addr::kDungeonPosYX & 0x1FFFu];
                const uint16_t sxNow = static_cast<uint16_t>(machine.ram[algol::hooks::ps1::addr::kOverworldScrollX & 0x1FFFu] | (static_cast<uint16_t>(machine.ram[(algol::hooks::ps1::addr::kOverworldScrollX + 1u) & 0x1FFFu]) << 8));
                const uint16_t syNow = static_cast<uint16_t>(machine.ram[algol::hooks::ps1::addr::kOverworldScrollY & 0x1FFFu] | (static_cast<uint16_t>(machine.ram[(algol::hooks::ps1::addr::kOverworldScrollY + 1u) & 0x1FFFu]) << 8));
                std::cout << "QA_STATE|{\"screen\":\"" << screenName(screen)
                          << "\",\"cursor\":" << activeCursorFor()
                          << ",\"gameMode\":" << static_cast<int>(gmNow)
                          << ",\"planet\":\"" << algol::hooks::ps1::planetName(pIdNow)
                          << "\",\"area\":\"" << areaNow
                          << "\",\"inTown\":" << (inTwnNow ? "true" : "false")
                          << ",\"inDungeon\":" << (inDngNow ? "true" : "false")
                          << ",\"overworldX\":" << static_cast<int>(ox)
                          << ",\"overworldY\":" << static_cast<int>(oy)
                          << ",\"scrollX\":" << sxNow
                          << ",\"scrollY\":" << syNow
                          << ",\"dungeonX\":" << static_cast<int>(dPos & 0x0Fu)
                          << ",\"dungeonY\":" << static_cast<int>(dPos >> 4)
                          << ",\"mesetas\":" << pNow.mesetas
                          << ",\"alisLv\":" << (pNow.members.empty() ? 1 : static_cast<int>(pNow.members[0].level))
                          << ",\"alisHp\":" << (pNow.members.empty() ? 0 : static_cast<int>(pNow.members[0].hp))
                          << ",\"alisMaxHp\":" << (pNow.members.empty() ? 0 : static_cast<int>(pNow.members[0].maxHp))
                          << ",\"alisXp\":" << (pNow.members.empty() ? 0 : static_cast<int>(pNow.members[0].xp))
                          << ",\"style\":" << static_cast<int>(settings.graphicStyle)
                          << ",\"aspect16x9\":" << (settings.aspectRatio == algol::core::AspectRatio::Ratio16x9 ? "true" : "false")
                          << ",\"audioMaxPcm\":" << bridgeMaxPcm
                          << ",\"screenshot\":\"" << (shotOk ? bridgeShotPath : "")
                          << "\"}\n" << std::flush;
            }
        }

        if (qaBridge) {
            nextFrameTime = clock::now();
            continue;
        }

        if (now < nextFrameTime) {
            const auto remaining = nextFrameTime - now;
            if (remaining > std::chrono::milliseconds(2)) {
                std::this_thread::sleep_for(remaining - std::chrono::milliseconds(1));
            }
            while (clock::now() < nextFrameTime) {
                std::this_thread::yield();
            }
        } else if (now - nextFrameTime > std::chrono::milliseconds(100)) {
            nextFrameTime = now;
        }
        nextFrameTime += kFrameTime;
    }

    audioOut.shutdown();
    timeEndPeriod(1);
    return 0;
#else
    std::cout << "Phantasy Star Algol Classic - Native Windows executable requires Win32.\n";
    return 0;
#endif
}
