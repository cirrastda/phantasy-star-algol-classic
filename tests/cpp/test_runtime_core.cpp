#include <cassert>
#include <chrono>
#include <iostream>
#include <memory>
#include "core/settings.hpp"
#include "core/classic_mode.hpp"
#include "hud/layout_calculator.hpp"
#include "recomp_runtime/memory_bus.hpp"
#include "graphics/vdp_layers.hpp"
#include "audio/audio_hle.hpp"
#include "input/input_manager.hpp"
#include "save/save_manager.hpp"
#include "hooks/game_ram_hooks.hpp"
#include "hud/hud_renderer.hpp"
#include "i18n/translation_overlay.hpp"
#include "graphics/style_pipeline.hpp"
#include "ui/transition_player.hpp"
#include "ui/main_menu.hpp"
#include "ui/in_game_menu.hpp"
#include "recomp_runtime/sms_machine.hpp"
#include "recomp_runtime/md_machine.hpp"
#include "hooks/ps1_ram_map.hpp"
#include "hooks/ps2_ram_map.hpp"
#include "hooks/ps4_ram_map.hpp"
#include "hooks/game_ram_hooks.hpp"
#include "hud/hud_renderer.hpp"
#include "i18n/translation_overlay.hpp"
#include "graphics/style_pipeline.hpp"
#include "ui/transition_player.hpp"
#include "ui/main_menu.hpp"
#include "ui/in_game_menu.hpp"
#include "recomp_runtime/sms_machine.hpp"
#include "recomp_runtime/md_machine.hpp"
#include "hooks/ps1_ram_map.hpp"
#include "hooks/ps2_ram_map.hpp"
#include "hooks/ps4_ram_map.hpp"

int main() {
    using namespace algol::core;
    using namespace algol::hud;

    // 1. Multipliers & rounding
    assert(isAllowedMultiplier(0.5));
    assert(isAllowedMultiplier(1.0));
    assert(isAllowedMultiplier(2.0));
    assert(isAllowedMultiplier(4.0));
    assert(!isAllowedMultiplier(3.0));

    assert(applyRewardMultiplier(0, 4.0) == 0);
    assert(applyRewardMultiplier(1, 0.5) == 1);
    assert(applyRewardMultiplier(3, 0.5) == 2);
    assert(applyRewardMultiplier(100, 2.0) == 200);
    assert(applyRewardMultiplier(100, 4.0) == 400);

    // 2. 4:3 Left-anchored + Right Sidebar (Sega Ages style)
    const auto l43 = computeScreenLayout(1920, 1080, AspectRatio::Ratio4x3, true, 0.65f);
    assert(l43.gameViewport.x == 0 && l43.gameViewport.width == 1440 && l43.gameViewport.height == 1080);
    assert(l43.sidebarVisible && l43.sidebarRect.x == 1440 && l43.sidebarRect.width == 480);
    assert(l43.automapVisible && !l43.automapTranslucent);

    // 3. 16:9 Fullscreen + Floating Translucent Automap
    const auto l169 = computeScreenLayout(1920, 1080, AspectRatio::Ratio16x9, true, 0.65f);
    assert(l169.gameViewport.width == 1920 && !l169.sidebarVisible);
    assert(l169.automapVisible && l169.automapTranslucent);

    // 4. Classic Mode sequence
    ClassicModeController classic{};
    assert(classic.currentStage() == ClassicStage::IntroTransition);
    assert(classic.currentTransitionFile() == "transitions/00_intro_algol.json");
    classic.advance();
    assert(classic.currentGame() == GameId::PS1);
    classic.advance();
    assert(classic.currentTransitionFile() == "transitions/01_ps1_to_ps2.json");
    classic.advance();
    assert(classic.currentGame() == GameId::PS2);
    classic.advance();
    assert(classic.currentTransitionFile() == "transitions/02_ps2_to_ps4.json");
    classic.advance();
    assert(classic.currentGame() == GameId::PS4);
    classic.advance();
    assert(classic.currentTransitionFile() == "transitions/03_epilogue_algol.json");
    classic.advance();
    assert(classic.currentStage() == ClassicStage::Completed);

    // 5. Phase 1 SMS & Mega Drive Bus checks
    algol::runtime::Z80Context z80{};
    algol::runtime::SmsBus smsBus{};
    smsBus.write8(z80, 0xFFFFu, 5u);
    assert(z80.bankSlot2 == 5u);
    smsBus.push16(z80, 0x1234u);
    assert(smsBus.pop16(z80) == 0x1234u);

    algol::runtime::M68kContext m68k{};
    m68k.a[7] = 0x00FFFE00u;
    algol::runtime::MegaDriveBus mdBus{};
    mdBus.write32(0x00A14000u, 0x53454741u); // 'SEGA' TMSS
    assert(mdBus.tmssRegister == 0x53454741u);
    mdBus.push32(m68k, 0x00000206u);
    assert(mdBus.pop32(m68k) == 0x00000206u);

    // 6. Phase 2 VDP, Audio HLE, Input & Save tests
    algol::graphics::VdpFrameLayers layers{};
    algol::graphics::SmsVdp smsVdp{};
    smsVdp.beginVBlank(layers);
    assert(layers.width == 256u && layers.height == 192u);

    algol::graphics::MegaDriveVdp mdVdp{};
    mdVdp.beginVBlank(layers);
    assert(layers.width == 320u && layers.height == 224u);

    algol::audio::AudioEngine audio{};
    audio.psg.write(0x90u); // Unmute channel 0
    std::vector<int16_t> pcm{};
    audio.mixFrame(pcm);
    assert(pcm.size() == (algol::audio::AudioEngine::kSampleRate / 60u) * 2u);

    algol::input::InputState inp{};
    inp.setMask(algol::input::Up | algol::input::ActionA);
    assert((inp.toSmsPortDC() & 0x11u) == 0u); // Up & ActionA active-low

    algol::save::SaveSlotBuffer slot{};
    slot.seal(GameId::PS1, 60u, {1, 2, 3, 4});
    assert(slot.verify());

    // 7. Phase 3 RAM Hooks, Sega Ages HUD Renderer & Translation Overlay tests
    UserSettings s3{};
    s3.xpMultiplier = 2.0;
    s3.mesetaMultiplier = 4.0;
    const auto rew = algol::hooks::RewardHooks::applyBattleRewards(GameId::PS1, 25u, 30u, s3);
    assert(rew.xp == 50u && rew.mesetas == 120u);

    algol::hooks::AutomapTracker tracker(16, 16);
    tracker.markVisited(2, 3);
    tracker.markPoi(4, 3, algol::hooks::MapCellKind::ChestClosed);
    assert(tracker.exploredCount() == 2u);

    algol::hooks::PartyStatusSnapshot party{};
    party.members.push_back({"Alis", 14, 112, 120, 38, 45, 500u, algol::hooks::StatusAilment::Ok, true});
    const auto draw43 = algol::hud::SegaAgesHudRenderer::buildFrame(
        1920, 1080, s3, party, tracker.snapshot("Palma", "Medusa Tower", 2, true, 0)
    );
    assert(draw43.layout.sidebarVisible && draw43.layout.automapVisible && !draw43.commands.empty());

    algol::i18n::TranslationOverlayEngine i18n{};
    i18n.setLanguage(Language::PtBR);
    i18n.registerEntry(0x0020u, "Atacar");
    assert(i18n.resolve(0x0020u, "Attack") == "Atacar");
    assert(i18n.resolve(0x9999u, "Fallback") == "Fallback");

    // 8. Phase 4 Style Pipeline (Classic Sea of Stars + Scanlines + Sharpen)
    algol::graphics::VdpFrameLayers vf{};
    vf.resize(8, 8);
    vf.composited[18] = { 120, 180, 240, 255 };
    vf.emissiveMask[18] = { 0, 200, 255, 255 };
    UserSettings s4{};
    s4.graphicStyle = GraphicStyle::Classic;
    s4.scanlines = ScanlinePreset::Classic;
    s4.sharpen = true;
    const auto rendered = algol::graphics::StylePipeline::renderFrame(vf, s4, algol::graphics::AlgolPlanet::Motavia);
    assert(rendered.size() == 64u);

    // 9. Phase 5 Transition Player & Main Menu progressive unlock
    algol::ui::TransitionPlayer tp{};
    tp.load({ { "s1", algol::ui::TextEffectIn::Typewriter, algol::ui::TextEffectOut::FadeOut, 2000, 50, "Algol" } }, true);
    tp.tick(150);
    assert(tp.evaluate().visibleText == "Alg");
    assert(tp.skip() && tp.isFinished());

    const auto menuPartial = algol::ui::MainMenuController::buildItems({ true, false, false });
    assert(!menuPartial[0].enabled && menuPartial[1].enabled && !menuPartial[2].enabled);

    // 10. Phase 6.1 C++20 SmsMachine (Z80 + Mode 4 VDP) test
    std::vector<uint8_t> synthSms(32768, 0);
    synthSms[0] = 0x3Eu; synthSms[1] = 0x55u; // LD A, 0x55
    synthSms[2] = 0x32u; synthSms[3] = 0x00u; synthSms[4] = 0xC0u; // LD (0xC000), A
    synthSms[5] = 0x76u; // HALT
    algol::runtime::SmsMachine sms{};
    sms.loadRom(synthSms);
    algol::graphics::VdpFrameLayers smsLayers{};
    sms.runFrame(smsLayers);
    assert(sms.halted && sms.ram[0] == 0x55u && smsLayers.width == 256u && smsLayers.height == 192u);

    // 11. SMS Mode 4 VDP Background Priority (0x1000) draws text box in front of sprites
    algol::graphics::SmsVdp prioVdp{};
    prioVdp.regs[1] = 0x40u; // Display ON
    prioVdp.regs[2] = 0x0Eu; // Name table at 0x3800
    prioVdp.regs[5] = 0x7Eu; // SAT at 0x3F00
    prioVdp.cram[1] = 0x03u; // BG color 1 = bright red
    prioVdp.cram[17] = 0x30u; // Sprite color 1 = bright blue
    // Tile 1, row 0, plane 0 = 0xFF (all color 1)
    prioVdp.vram[1u * 32u] = 0xFFu;
    // Name table (0,0) -> tile 1 with priority bit 0x1000
    prioVdp.vram[0x3800u] = 0x01u;
    prioVdp.vram[0x3801u] = 0x10u;
    // Sprite 0 at y=0 (sy=0xFF), x=0, tile 1
    prioVdp.vram[0x3F00u] = 0xFFu;
    prioVdp.vram[0x3F01u] = 0xD0u;
    prioVdp.vram[0x3F80u] = 0x00u;
    prioVdp.vram[0x3F81u] = 0x01u;
    algol::graphics::VdpFrameLayers prioLayers{};
    algol::graphics::SmsMode4Renderer::render(prioVdp, prioLayers);
    // Pixel (0,0) must be BG red (255,0,0), NOT sprite blue (0,0,255)
    assert(prioLayers.composited[0].r == 255u && prioLayers.composited[0].b == 0u);

    // 12. In-Game Menu & Options coverage (including Sound Mode & Autosave)
    algol::ui::InGameMenuSystem menuSys{};
    const auto optRows = menuSys.buildOptionRows(s4, true);
    assert(optRows.size() == 12u); // 10 options + Resume + Return to Main Menu
    assert(s4.soundMode == SoundMode::Original);
    menuSys.cycleOption(s4, 7, +1);
    assert(s4.soundMode == SoundMode::AlwaysPsg);
    menuSys.cycleOption(s4, 7, +1);
    assert(s4.soundMode == SoundMode::AlwaysFm);
    menuSys.cycleOption(s4, 7, +1);
    assert(s4.soundMode == SoundMode::Original);
    assert(s4.autosaveEnabled);
    menuSys.cycleOption(s4, 8, +1);
    assert(!s4.autosaveEnabled);
    menuSys.cycleOption(s4, 8, +1);
    assert(s4.autosaveEnabled);

    sms.applySoundMode(SoundMode::AlwaysFm);
    assert(sms.ioRead(0xF2u) == 0x01u);
    sms.applySoundMode(SoundMode::AlwaysPsg);
    assert(sms.ioRead(0xF2u) == 0xFFu);

    // 13. PS1 ROM-verified Dungeon RAM Automap (0xC202 == 0x0A, 0xC30C YX, 0xC30A Facing, 0xCB00 16x16)
    std::array<uint8_t, 8192> ps1Ram{};
    ps1Ram[algol::hooks::ps1::addr::kGameMode & 0x1FFFu] = 0x0Au; // Dungeon active
    ps1Ram[algol::hooks::ps1::addr::kDungeonPosYX & 0x1FFFu] = 0x35u; // Y=3, X=5
    ps1Ram[algol::hooks::ps1::addr::kDungeonFacing & 0x1FFFu] = 0x01u; // East
    ps1Ram[(algol::hooks::ps1::addr::kDungeonMapBuffer + 0u) & 0x1FFFu] = 0x01u; // Wall at (0,0)
    ps1Ram[(algol::hooks::ps1::addr::kDungeonMapBuffer + 1u) & 0x1FFFu] = 0x02u; // Door at (1,0)
    ps1Ram[(algol::hooks::ps1::addr::kDungeonMapBuffer + 2u) & 0x1FFFu] = 0x06u; // Trap at (2,0)
    ps1Ram[(algol::hooks::ps1::addr::kDungeonMapBuffer + 3u) & 0x1FFFu] = 0x07u; // SecretDoor at (3,0)
    ps1Ram[(algol::hooks::ps1::addr::kDungeonMapBuffer + 4u) & 0x1FFFu] = 0x0Au; // Chest at (4,0)
    ps1Ram[(algol::hooks::ps1::addr::kDungeonMapBuffer + 5u) & 0x1FFFu] = 0x0Bu; // NPC at (5,0)
    ps1Ram[(algol::hooks::ps1::addr::kDungeonMapBuffer + 6u) & 0x1FFFu] = 0x0Cu; // Boss at (6,0)
    ps1Ram[(algol::hooks::ps1::addr::kDungeonMapBuffer + 3u * 16u + 5u) & 0x1FFFu] = 0x00u; // Open floor at (5,3)
    algol::hooks::AutomapTracker ps1Map(16, 16);
    algol::hooks::ps1::updateAutomapFromSmsRam(ps1Ram, ps1Map);
    const auto ps1MapSnap = ps1Map.snapshot("Palma", "Dungeon", 1, true, 1);
    assert(ps1MapSnap.playerX == 5u && ps1MapSnap.playerY == 3u && ps1MapSnap.isDungeon);
    assert(ps1MapSnap.cells[0] == algol::hooks::MapCellKind::Wall);
    assert(ps1MapSnap.cells[1] == algol::hooks::MapCellKind::Door);
    assert(ps1MapSnap.cells[2] == algol::hooks::MapCellKind::Trap);
    assert(ps1MapSnap.cells[3] == algol::hooks::MapCellKind::SecretDoor);
    assert(ps1MapSnap.cells[4] == algol::hooks::MapCellKind::ChestClosed);
    assert(ps1MapSnap.cells[5] == algol::hooks::MapCellKind::Npc);
    assert(ps1MapSnap.cells[6] == algol::hooks::MapCellKind::Boss);
    assert(ps1MapSnap.cells[3u * 16u + 5u] == algol::hooks::MapCellKind::Floor);

    // 14. PS1 Overworld / Town / Dungeon (0x0A & 0x0B) detection & terrain sampling
    ps1Ram[algol::hooks::ps1::addr::kGameMode & 0x1FFFu] = 0x0Bu; // Active 3D dungeon loop
    assert(algol::hooks::ps1::isDungeonActive(ps1Ram));

    ps1Ram[algol::hooks::ps1::addr::kGameMode & 0x1FFFu] = 0x08u; // 2D map loop in Camineet
    ps1Ram[algol::hooks::ps1::addr::kCurrentPlanet & 0x1FFFu] = 0x04u; // Camineet mapId
    // Local town scroll shouldn't overwrite Camineet's overworld position (82, 44)
    ps1Ram[algol::hooks::ps1::addr::kOverworldScrollX & 0x1FFFu] = 0x10u;
    ps1Ram[(algol::hooks::ps1::addr::kOverworldScrollX + 1u) & 0x1FFFu] = 0x06u;
    assert(algol::hooks::ps1::isTownActive(ps1Ram));
    assert(algol::hooks::ps1::planetForMapId(0x04u) == 0u);
    assert(algol::hooks::ps1::townName(0x04u) == "Camineet");

    algol::hooks::ps1::updateAutomapFromSmsRam(ps1Ram, ps1Map);
    const auto townSnap = ps1Map.snapshot("Palma", "Camineet", 1, false, 0, algol::hooks::ps1::landmarksForPlanet(0), true);
    assert(!townSnap.isDungeon && townSnap.isTown && townSnap.overworldX == 82u && townSnap.overworldY == 44u);
    assert(townSnap.terrainWidth == 21u && townSnap.terrainHeight == 17u && townSnap.terrainCells.size() == 357u);

    ps1Ram[algol::hooks::ps1::addr::kGameMode & 0x1FFFu] = 0x08u; // Overworld
    ps1Ram[algol::hooks::ps1::addr::kCurrentPlanet & 0x1FFFu] = 0x00u; // Palma Overworld mapId
    ps1Ram[algol::hooks::ps1::addr::kOverworldScrollX & 0x1FFFu] = 0xD0u;
    ps1Ram[(algol::hooks::ps1::addr::kOverworldScrollX + 1u) & 0x1FFFu] = 0x04u; // 85
    ps1Ram[algol::hooks::ps1::addr::kOverworldScrollY & 0x1FFFu] = 0x30u;
    ps1Ram[(algol::hooks::ps1::addr::kOverworldScrollY + 1u) & 0x1FFFu] = 0x03u; // 45
    algol::hooks::ps1::updateAutomapFromSmsRam(ps1Ram, ps1Map);
    const auto owSnap = ps1Map.snapshot("Palma", "Overworld", 1, false, 0, algol::hooks::ps1::landmarksForPlanet(0), false);
    assert(!owSnap.isDungeon && !owSnap.isTown && owSnap.overworldX == 85u && owSnap.overworldY == 45u);
    assert(!owSnap.landmarks.empty());
    assert(!algol::hooks::ps1::landmarksForPlanet(1).empty());
    assert(!algol::hooks::ps1::landmarksForPlanet(2).empty());

    // Edge-wrap check for Y=5 (0x07B0)
    ps1Ram[algol::hooks::ps1::addr::kOverworldScrollY & 0x1FFFu] = 0xB0u;
    ps1Ram[(algol::hooks::ps1::addr::kOverworldScrollY + 1u) & 0x1FFFu] = 0x07u;
    uint8_t wrapX = 0, wrapY = 0;
    algol::hooks::ps1::readOverworldTilePos(ps1Ram, wrapX, wrapY);
    assert(wrapX == 85u && wrapY == 5u);

    // 15. Mandatory 60-FPS CPU performance check across ALL 6 Graphic Styles + SmsMachine::runFrame
    algol::graphics::VdpFrameLayers perfLayers{};
    perfLayers.resize(256, 192);
    for (size_t i = 0; i < perfLayers.composited.size(); ++i) {
        const algol::graphics::Rgba8 c{ static_cast<uint8_t>(i & 255), static_cast<uint8_t>((i * 3) & 255), 170, 255 };
        perfLayers.composited[i] = c;
        perfLayers.planeA[i] = c;
    }
    const GraphicStyle allStyles[7] = {
        GraphicStyle::Original, GraphicStyle::PS1, GraphicStyle::PS2,
        GraphicStyle::PS4, GraphicStyle::PS1Remake, GraphicStyle::PS2Remake, GraphicStyle::Classic
    };
    for (auto st : allStyles) {
        UserSettings perfSet = s4;
        perfSet.graphicStyle = st;
        const auto t0 = std::chrono::steady_clock::now();
        for (int f = 0; f < 60; ++f) {
            sms.runFrame(perfLayers);
            auto out = algol::graphics::StylePipeline::renderFrame(perfLayers, perfSet, algol::graphics::AlgolPlanet::Palma);
            assert(out.size() == 256u * 192u);
            auto outHd = algol::graphics::StylePipeline::renderFrameHd(perfLayers, perfSet, algol::graphics::AlgolPlanet::Palma);
            const bool expect2x = (st == GraphicStyle::PS2 || st == GraphicStyle::PS4 ||
                                   st == GraphicStyle::PS1Remake || st == GraphicStyle::PS2Remake ||
                                   st == GraphicStyle::Classic);
            assert(outHd.width == (expect2x ? 512u : 256u));
            assert(outHd.height == (expect2x ? 384u : 192u));
            assert(outHd.pixels.size() == static_cast<size_t>(outHd.width) * outHd.height);
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double msPerFrame = std::chrono::duration<double, std::milli>(t1 - t0).count() / 60.0;
        std::cout << "[C++ Perf] Style=" << static_cast<int>(st) << " Sms+Style+HD+Scan+Sharp: " << msPerFrame << " ms/frame\n";
        assert(msPerFrame < 16.666); // Hard 60-FPS enforcement
    }

    // 15b. True 16:9 Widescreen (342x192 unstretched) verification
    sms.widescreen16x9 = true;
    sms.runFrame(perfLayers);
    assert(perfLayers.width == 342u && perfLayers.height == 192u);
    auto wideHd = algol::graphics::StylePipeline::renderFrameHd(perfLayers, s4, algol::graphics::AlgolPlanet::Palma);
    assert(wideHd.width == 684u && wideHd.height == 384u);
    sms.widescreen16x9 = false;

    // 16. SaveStateManager (Autosave slot 0 + 20 manual slots) & SmsMachine serialize/deserialize
    sms.ram[0x0100] = 0x42u;
    sms.a = 0x7Au;
    const auto savedBlob = sms.serializeState();
    sms.ram[0x0100] = 0x00u;
    sms.a = 0x00u;

    const auto tmpSaveRoot = std::filesystem::temp_directory_path() / "algol_save_test";
    std::filesystem::remove_all(tmpSaveRoot);
    algol::save::SaveStateManager mgr(tmpSaveRoot);
    assert(mgr.saveSlot(GameId::PS1, 0, sms.frames, "Auto: Camineet", 3, 0, savedBlob));
    assert(mgr.saveSlot(GameId::PS1, 20, sms.frames, "Manual Slot 20", 5, 1, savedBlob));
    const auto allSlots = mgr.listSlots(GameId::PS1);
    assert(allSlots.size() == 21u);
    assert(allSlots[0].exists && allSlots[0].label == "Auto: Camineet" && allSlots[0].level == 3u);
    assert(allSlots[20].exists && allSlots[20].label == "Manual Slot 20" && allSlots[20].level == 5u);
    assert(mgr.latestSaveSlotIndex(GameId::PS1) >= 0);

    algol::save::SaveSlotInfo loadedInfo{};
    std::vector<uint8_t> loadedBlob{};
    assert(mgr.loadSlot(GameId::PS1, 20, loadedInfo, loadedBlob));
    assert(sms.deserializeState(loadedBlob));
    assert(sms.ram[0x0100] == 0x42u && sms.a == 0x7Au);
    std::filesystem::remove_all(tmpSaveRoot);

    // 17. Real SN76489 PSG & YM2413 FM PCM synthesis tests
    algol::audio::AudioEngine aud{};
    std::vector<int16_t> pcmOut;
    aud.mixFrame(pcmOut);
    assert(pcmOut.size() == 1600u); // 800 stereo samples
    for (int16_t s : pcmOut) assert(s == 0); // Muted by default

    // Unmute PSG tone channel 0 (A4 = 440Hz -> period ~ 254)
    aud.psg.write(0x8Eu); // Ch0 low nibble
    aud.psg.write(0x0Fu); // Ch0 high 6 bits
    aud.psg.write(0x90u); // Ch0 attenuation = 0 (max volume)
    aud.mixFrame(pcmOut);
    int16_t minS = 0, maxS = 0;
    for (int16_t s : pcmOut) { minS = std::min(minS, s); maxS = std::max(maxS, s); }
    assert(minS < -500 && maxS > 500);

    // Silence PSG, enable YM2413 FM key-on channel 0
    aud.psg.write(0x9Fu);
    aud.ym2413.enabled = true;
    aud.ym2413.writeAddress(0x10u); aud.ym2413.writeData(0x80u);
    aud.ym2413.writeAddress(0x20u); aud.ym2413.writeData(0x18u); // Key-on + block 4
    aud.ym2413.writeAddress(0x30u); aud.ym2413.writeData(0x00u); // Max volume
    aud.soundMode = SoundMode::AlwaysFm;
    aud.mixFrame(pcmOut);
    minS = 0; maxS = 0;
    for (int16_t s : pcmOut) { minS = std::min(minS, s); maxS = std::max(maxS, s); }
    assert(minS < -500 && maxS > 500);

    // AlwaysPsg must silence FM
    aud.soundMode = SoundMode::AlwaysPsg;
    aud.mixFrame(pcmOut);
    for (int16_t s : pcmOut) assert(s == 0);

    // 18. Mega Drive (PS2/PS4) YM2612 FM, MdVdpRenderer (4:3 & 16:9), MdMachine M68K & Save/Load, PS2/PS4 Reward Scalers
    {
        algol::audio::AudioEngine mdAud{};
        mdAud.ym2612.enabled = true;
        mdAud.ym2612.writePort(0, 0xA4u); mdAud.ym2612.writePort(1, 0x22u); // Block 4 + Fnum hi
        mdAud.ym2612.writePort(0, 0xA0u); mdAud.ym2612.writePort(1, 0x69u); // Fnum lo
        mdAud.ym2612.writePort(0, 0x28u); mdAud.ym2612.writePort(1, 0xF0u); // Key-on ch0 all ops
        mdAud.mixFrame(pcmOut);
        int16_t mdMin = 0, mdMax = 0;
        for (int16_t s : pcmOut) { mdMin = std::min(mdMin, s); mdMax = std::max(mdMax, s); }
        assert(mdMin < -200 && mdMax > 200);

        // Synthetic 68000 ROM: SSP=0x00FFFE00, PC=0x00000200 -> MOVEQ #$42, D0; MOVE.B D0, ($FFFF0000).L; STOP #$2700
        std::vector<uint8_t> synthMd(1024u, 0u);
        synthMd[0] = 0x00; synthMd[1] = 0xFF; synthMd[2] = 0xFE; synthMd[3] = 0x00;
        synthMd[4] = 0x00; synthMd[5] = 0x00; synthMd[6] = 0x02; synthMd[7] = 0x00;
        synthMd[0x200] = 0x70; synthMd[0x201] = 0x42;
        synthMd[0x202] = 0x13; synthMd[0x203] = 0xC0;
        synthMd[0x204] = 0x00; synthMd[0x205] = 0xFF; synthMd[0x206] = 0x00; synthMd[0x207] = 0x00;
        synthMd[0x208] = 0x4E; synthMd[0x209] = 0x72; synthMd[0x20A] = 0x27; synthMd[0x20B] = 0x00;

        algol::runtime::MdMachine md{};
        md.loadRom(synthMd);
        algol::graphics::VdpFrameLayers mdLayers{};
        md.runFrame(mdLayers);
        assert(md.ram[0] == 0x42u && mdLayers.width == 320u && mdLayers.height == 224u);

        // 16:9 widescreen unstretched (398x224)
        md.widescreen16x9 = true;
        md.runFrame(mdLayers);
        assert(mdLayers.width == 398u && mdLayers.height == 224u);

        // Save/Load state roundtrip
        const auto saved = md.saveState();
        md.ram[0] = 0x00u;
        assert(md.loadState(saved) && md.ram[0] == 0x42u);

        // PS2 & PS4 Reward Scalers (4x)
        std::array<uint8_t, 65536> ps2Ram{};
        ps2Ram[algol::hooks::ps2::addr::kCharBase + algol::hooks::ps2::addr::kOffMaxHp + 1u] = 38u;
        ps2Ram[algol::hooks::ps2::addr::kCharBase + algol::hooks::ps2::addr::kOffLevel] = 1u;
        algol::hooks::ps2::writeBe32(ps2Ram, algol::hooks::ps2::addr::kMesetas, 100u);
        algol::hooks::ps2::Ps2LiveRewardScaler ps2Sc{};
        UserSettings mdMult{};
        mdMult.xpMultiplier = 4.0;
        mdMult.mesetaMultiplier = 4.0;
        ps2Sc.reset(ps2Ram);
        ps2Sc.forceWarmupForTest();
        algol::hooks::ps2::writeBe32(ps2Ram, algol::hooks::ps2::addr::kMesetas, 120u);
        algol::hooks::ps2::writeBe32(ps2Ram, algol::hooks::ps2::addr::kCharBase + algol::hooks::ps2::addr::kOffXp, 10u);
        ps2Sc.update(ps2Ram, mdMult);
        assert(algol::hooks::ps2::readBe32(ps2Ram, algol::hooks::ps2::addr::kMesetas) == 180u);
        assert(algol::hooks::ps2::readBe32(ps2Ram, algol::hooks::ps2::addr::kCharBase + algol::hooks::ps2::addr::kOffXp) == 40u);

        std::array<uint8_t, 65536> ps4Ram{};
        ps4Ram[algol::hooks::ps4::addr::kPartyBase + algol::hooks::ps4::addr::kOffMaxHp + 1u] = 42u;
        ps4Ram[algol::hooks::ps4::addr::kPartyBase + algol::hooks::ps4::addr::kOffLevel] = 1u;
        algol::hooks::ps4::writeBe32(ps4Ram, algol::hooks::ps4::addr::kMesetas, 50u);
        algol::hooks::ps4::Ps4LiveRewardScaler ps4Sc{};
        ps4Sc.reset(ps4Ram);
        ps4Sc.forceWarmupForTest();
        algol::hooks::ps4::writeBe32(ps4Ram, algol::hooks::ps4::addr::kMesetas, 60u);
        algol::hooks::ps4::writeBe32(ps4Ram, algol::hooks::ps4::addr::kPartyBase + algol::hooks::ps4::addr::kOffXp, 25u);
        ps4Sc.update(ps4Ram, mdMult);
        assert(algol::hooks::ps4::readBe32(ps4Ram, algol::hooks::ps4::addr::kMesetas) == 90u);
        assert(algol::hooks::ps4::readBe32(ps4Ram, algol::hooks::ps4::addr::kPartyBase + algol::hooks::ps4::addr::kOffXp) == 100u);
    }

    // ---- QA hardening: XP/Meseta multiplier matrix across PS1 / PS2 / PS4 live scalers ----
    {
        const double kMults[4] = {0.5, 1.0, 2.0, 4.0};
        auto expectedGain = [](uint32_t base, double m) -> uint32_t {
            return m == 1.0 ? base : algol::core::applyRewardMultiplier(base, m);
        };

        // PS1 scaler (SMS RAM, 16-bit LE)
        namespace p1 = algol::hooks::ps1;
        auto rd16 = [](const std::array<uint8_t, 8192>& r, uint16_t a) {
            return static_cast<uint16_t>(r[a & 0x1FFFu] | (r[(a + 1u) & 0x1FFFu] << 8));
        };
        auto wr16 = [](std::array<uint8_t, 8192>& r, uint16_t a, uint16_t v) {
            r[a & 0x1FFFu] = static_cast<uint8_t>(v & 0xFFu);
            r[(a + 1u) & 0x1FFFu] = static_cast<uint8_t>(v >> 8);
        };
        const uint16_t xp0Addr = static_cast<uint16_t>(p1::addr::kPartyBase + p1::addr::kOffXpLow);
        for (double m : kMults) {
            std::array<uint8_t, 8192> ram{};
            p1::Ps1LiveRewardScaler sc{};
            UserSettings s{};
            s.xpMultiplier = m;
            s.mesetaMultiplier = m;
            ram[p1::addr::kGameMode & 0x1FFFu] = 0x08u;
            wr16(ram, p1::addr::kMesetasLow, 200u);
            wr16(ram, xp0Addr, 100u);
            sc.reset(ram);
            sc.update(ram, s); // no change -> nothing scaled
            assert(rd16(ram, p1::addr::kMesetasLow) == 200u && rd16(ram, xp0Addr) == 100u);
            wr16(ram, p1::addr::kMesetasLow, 210u); // +10
            wr16(ram, xp0Addr, 105u);               // +5
            sc.update(ram, s);
            assert(rd16(ram, p1::addr::kMesetasLow) == 200u + expectedGain(10u, m));
            assert(rd16(ram, xp0Addr) == 100u + expectedGain(5u, m));
        }
        // PS1 guard: init/title/intro modes 0x00..0x07 (saved mode < 0x08) must never be scaled
        for (uint8_t mode = 0; mode < 0x08u; ++mode) {
            std::array<uint8_t, 8192> ram{};
            p1::Ps1LiveRewardScaler sc{};
            UserSettings s{};
            s.xpMultiplier = 4.0;
            s.mesetaMultiplier = 4.0;
            ram[p1::addr::kGameMode & 0x1FFFu] = mode;
            sc.reset(ram);
            wr16(ram, p1::addr::kMesetasLow, 50u);
            wr16(ram, xp0Addr, 7u);
            sc.update(ram, s);
            assert(rd16(ram, p1::addr::kMesetasLow) == 50u && rd16(ram, xp0Addr) == 7u);
        }
        // PS1 battle (mode < 0x08 but saved gameplay mode >= 0x08) must still scale
        {
            std::array<uint8_t, 8192> ram{};
            p1::Ps1LiveRewardScaler sc{};
            UserSettings s{};
            s.xpMultiplier = 4.0;
            s.mesetaMultiplier = 4.0;
            ram[p1::addr::kGameMode & 0x1FFFu] = 0x04u;
            ram[p1::addr::kSavedGameMode & 0x1FFFu] = 0x0Bu;
            sc.reset(ram);
            wr16(ram, p1::addr::kMesetasLow, 10u);
            wr16(ram, xp0Addr, 5u);
            sc.update(ram, s);
            assert(rd16(ram, p1::addr::kMesetasLow) == 40u && rd16(ram, xp0Addr) == 20u);
        }
        // PS1 no double-multiplication when the 0x2925 hook already scaled Mesetas this frame
        {
            std::array<uint8_t, 8192> ram{};
            p1::Ps1LiveRewardScaler sc{};
            UserSettings s{};
            s.xpMultiplier = 4.0;
            s.mesetaMultiplier = 4.0;
            ram[p1::addr::kGameMode & 0x1FFFu] = 0x08u;
            sc.reset(ram);
            wr16(ram, p1::addr::kMesetasLow, 40u); // already scaled by hook
            wr16(ram, xp0Addr, 5u);
            sc.update(ram, s, true);
            assert(rd16(ram, p1::addr::kMesetasLow) == 40u && rd16(ram, xp0Addr) == 20u);
        }

        // PS2 / PS4 scalers (big-endian 32-bit): full multiplier matrix + warmup guard
        for (double m : kMults) {
            UserSettings s{};
            s.xpMultiplier = m;
            s.mesetaMultiplier = m;
            {
                std::array<uint8_t, 65536> ram{};
                namespace p2 = algol::hooks::ps2;
                ram[p2::addr::kCharBase + p2::addr::kOffMaxHp + 1u] = 38u;
                ram[p2::addr::kCharBase + p2::addr::kOffLevel] = 1u;
                p2::writeBe32(ram, p2::addr::kMesetas, 200u);
                p2::Ps2LiveRewardScaler sc{};
                sc.reset(ram);
                // Warmup guard: first frames after activation must never scale (New Game / load)
                sc.update(ram, s);
                p2::writeBe32(ram, p2::addr::kMesetas, 300u);
                sc.update(ram, s);
                assert(p2::readBe32(ram, p2::addr::kMesetas) == 300u);
                sc.forceWarmupForTest();
                p2::writeBe32(ram, p2::addr::kMesetas, 310u);
                p2::writeBe32(ram, p2::addr::kCharBase + p2::addr::kOffXp, 7u);
                sc.update(ram, s);
                assert(p2::readBe32(ram, p2::addr::kMesetas) == 300u + expectedGain(10u, m));
                assert(p2::readBe32(ram, p2::addr::kCharBase + p2::addr::kOffXp) == expectedGain(7u, m));
            }
            {
                std::array<uint8_t, 65536> ram{};
                namespace p4 = algol::hooks::ps4;
                ram[p4::addr::kPartyBase + p4::addr::kOffMaxHp + 1u] = 42u;
                ram[p4::addr::kPartyBase + p4::addr::kOffLevel] = 1u;
                p4::writeBe32(ram, p4::addr::kMesetas, 500u);
                p4::writeBe32(ram, p4::addr::kPartyBase + p4::addr::kOffXp, 2457u);
                p4::Ps4LiveRewardScaler sc{};
                sc.reset(ram);
                sc.update(ram, s); // activation baseline: starting 500 / 2457 must stay untouched
                assert(p4::readBe32(ram, p4::addr::kMesetas) == 500u);
                assert(p4::readBe32(ram, p4::addr::kPartyBase + p4::addr::kOffXp) == 2457u);
                sc.forceWarmupForTest();
                p4::writeBe32(ram, p4::addr::kMesetas, 516u);
                p4::writeBe32(ram, p4::addr::kPartyBase + p4::addr::kOffXp, 2477u);
                sc.update(ram, s);
                assert(p4::readBe32(ram, p4::addr::kMesetas) == 500u + expectedGain(16u, m));
                assert(p4::readBe32(ram, p4::addr::kPartyBase + p4::addr::kOffXp) == 2457u + expectedGain(20u, m));
            }
        }
    }

    // The Mega Drive hooks must transform the source reward register before the ROM uses it
    // (post-division per-character XP: PS2 0x00F2CC D0, PS4 0x003042 D1).
    // A post-frame RAM delta is deliberately skipped by the pollers for this path.
    {
        std::vector<uint8_t> ps2Rom(0x0F2ECu, 0u);
        ps2Rom[0x00F2BE] = 0x20u; ps2Rom[0x00F2BF] = 0x38u;
        ps2Rom[0x00F2C0] = 0xCBu; ps2Rom[0x00F2C1] = 0x30u;
        ps2Rom[0x00F2CC] = 0x21u; ps2Rom[0x00F2CD] = 0xC0u;
        ps2Rom[0x00F2CE] = 0xDEu; ps2Rom[0x00F2CF] = 0x6Au;
        ps2Rom[0x00F2E8] = 0xD1u; ps2Rom[0x00F2E9] = 0xAAu;
        ps2Rom[0x00F2EA] = 0x00u; ps2Rom[0x00F2EB] = 0x0Cu;
        auto ps2Hook = std::make_unique<algol::runtime::MdMachine>();
        ps2Hook->rom = std::move(ps2Rom);
        ps2Hook->pc = 0x00F2CCu;
        ps2Hook->d[0] = 5u;
        ps2Hook->xpMultiplier = 4.0;
        ps2Hook->scaleBattleXpBeforeInstruction();
        assert(ps2Hook->ps2XpHookAvailable() && ps2Hook->d[0] == 20u);
        assert(ps2Hook->lastScaledXpBase == 5u && ps2Hook->lastScaledXpValue == 20u);
        assert(ps2Hook->preScaledXpThisFrame);
        // Verify large late-game boss rewards (e.g. 25000 base * 4 = 100000) never suffer 16-bit DIVU overflow
        ps2Hook->d[0] = 25000u;
        ps2Hook->scaleBattleXpBeforeInstruction();
        assert(ps2Hook->d[0] == 100000u);

        std::vector<uint8_t> ps4Rom(0x003068u, 0u);
        ps4Rom[0x00303C] = 0x02u; ps4Rom[0x00303D] = 0x81u;
        ps4Rom[0x003042] = 0x43u; ps4Rom[0x003043] = 0xF8u;
        ps4Rom[0x003044] = 0xF4u; ps4Rom[0x003045] = 0x0Au;
        ps4Rom[0x003062] = 0xD3u; ps4Rom[0x003063] = 0xA8u;
        auto ps4Hook = std::make_unique<algol::runtime::MdMachine>();
        ps4Hook->rom = std::move(ps4Rom);
        ps4Hook->pc = 0x003042u;
        ps4Hook->d[1] = 6u;
        ps4Hook->xpMultiplier = 4.0;
        ps4Hook->scaleBattleXpBeforeInstruction();
        assert(ps4Hook->ps4XpHookAvailable() && ps4Hook->d[1] == 24u);
        assert(ps4Hook->lastScaledXpBase == 6u && ps4Hook->lastScaledXpValue == 24u);
        assert(ps4Hook->preScaledXpThisFrame);
    }

    // PS1 Planet & Town/Spaceport detection (Palma vs Motavia vs Dezoris, ROM 0x0DC1 / 0xE935)
    {
        namespace p1 = algol::hooks::ps1;
        std::array<uint8_t, 8192> ram{};
        ram[p1::addr::kGameMode & 0x1FFFu] = 0x09u;
        // Stale Palma saved overworld coordinates (e.g. right after flying to Motavia via Spaceport)
        ram[p1::addr::kSavedOverworldX & 0x1FFFu] = 0x60u;
        ram[(p1::addr::kSavedOverworldX + 1u) & 0x1FFFu] = 0x01u;
        ram[p1::addr::kSavedOverworldY & 0x1FFFu] = 0x40u;
        ram[(p1::addr::kSavedOverworldY + 1u) & 0x1FFFu] = 0x04u;

        // Motavia Spaceport: locId=0x10, tileset=0x07 -> MUST report Motavia + Spaceport (100, 32), NEVER Eppi/Palma
        ram[p1::addr::kCurrentPlanet & 0x1FFFu] = 0x07u;
        ram[p1::addr::kLocationId & 0x1FFFu] = 0x10u;
        assert(p1::planetForRam(ram) == 1u);
        assert(p1::planetName(p1::planetForRam(ram)) == "Motavia");
        assert(p1::townNameForRam(ram) == "Spaceport");
        uint8_t ox = 0, oy = 0;
        p1::readOverworldTilePos(ram, ox, oy);
        assert(ox == 100u && oy == 32u);

        // Paseo (Motavia): locId=0x0E, tileset=0x07
        ram[p1::addr::kLocationId & 0x1FFFu] = 0x0Eu;
        assert(p1::planetForRam(ram) == 1u);
        assert(p1::townNameForRam(ram) == "Paseo");

        // Eppi (Palma): locId=0x08, tileset=0x05
        ram[p1::addr::kCurrentPlanet & 0x1FFFu] = 0x05u;
        ram[p1::addr::kLocationId & 0x1FFFu] = 0x08u;
        assert(p1::planetForRam(ram) == 0u);
        assert(p1::townNameForRam(ram) == "Eppi");

        // Skure (Dezoris): locId=0x14, tileset=0x08
        ram[p1::addr::kCurrentPlanet & 0x1FFFu] = 0x08u;
        ram[p1::addr::kLocationId & 0x1FFFu] = 0x14u;
        assert(p1::planetForRam(ram) == 2u);
        assert(p1::townNameForRam(ram) == "Skure");

        // PS1 3D Dungeon Automap: bit-accurate 0xCB00 decoding + reachability BFS hiding inaccessible pockets
        std::array<uint8_t, 8192> dRam{};
        dRam[p1::addr::kGameMode & 0x1FFFu] = 0x0Au; // 3D Dungeon
        dRam[p1::addr::kDungeonPosYX & 0x1FFFu] = 0x11u; // Player at (1, 1)
        for (uint16_t i = 0; i < 256u; ++i) dRam[(p1::addr::kDungeonMapBuffer + i) & 0x1FFFu] = 0x01u; // all walls
        dRam[(p1::addr::kDungeonMapBuffer + 0x11u) & 0x1FFFu] = 0x00u; // (1,1) Floor
        dRam[(p1::addr::kDungeonMapBuffer + 0x12u) & 0x1FFFu] = 0x04u; // (2,1) Normal Door
        dRam[(p1::addr::kDungeonMapBuffer + 0x13u) & 0x1FFFu] = 0x07u; // (3,1) Secret/Fake Wall
        dRam[(p1::addr::kDungeonMapBuffer + 0x14u) & 0x1FFFu] = 0x08u; // (4,1) Reachable Floor Event
        dRam[(p1::addr::kDungeonMapBuffer + 0xEEu) & 0x1FFFu] = 0x00u; // (14,14) Unreachable isolated corridor!
        algol::hooks::AutomapTracker dMap(16, 16);
        p1::updateAutomapFromSmsRam(dRam, dMap);
        assert(dMap.cellAt(1, 1) == algol::hooks::MapCellKind::Floor);
        assert(dMap.cellAt(2, 1) == algol::hooks::MapCellKind::Door);
        assert(dMap.cellAt(3, 1) == algol::hooks::MapCellKind::SecretDoor);
        assert(dMap.cellAt(4, 1) == algol::hooks::MapCellKind::Npc);
        assert(dMap.cellAt(14, 14) == algol::hooks::MapCellKind::Wall); // unreachable corridor hidden!

        // Synthetic Bank 3 POI table check: Odin (kind=3) -> Npc, Chest (kind=1) -> ChestClosed, Exit (dest=0xFF) -> StairsUp
        std::vector<uint8_t> dRom(0xFA00u, 0xFFu);
        dRom[0x685A] = 0x21u; dRom[0x685B] = 0x5Cu; dRom[0x685C] = 0xAFu;
        dRom[0x68CE] = 0x21u; dRom[0x68CF] = 0x73u; dRom[0x68D0] = 0xB4u;
        // 0xEF5C: floor 0, pos 0x14 -> kind 3 (NPC like Odin); floor 0, pos 0x15 -> kind 1 (Chest)
        dRom[0xEF5C] = 0x00u; dRom[0xEF5D] = 0x14u; dRom[0xEF5E] = 0x0Au; dRom[0xEF5F] = 0xC5u; dRom[0xEF60] = 0x03u;
        dRom[0xEF63] = 0x00u; dRom[0xEF64] = 0x15u; dRom[0xEF65] = 0x01u; dRom[0xEF66] = 0xC6u; dRom[0xEF67] = 0x01u;
        // 0xF473: floor 0, pos 0x16 -> dest 0xFF (Exit / StairsUp)
        dRom[0xF473] = 0x00u; dRom[0xF474] = 0x16u; dRom[0xF475] = 0xFFu;
        dRam[(p1::addr::kDungeonMapBuffer + 0x15u) & 0x1FFFu] = 0x08u;
        dRam[(p1::addr::kDungeonMapBuffer + 0x16u) & 0x1FFFu] = 0x0Cu;
        p1::updateAutomapFromSmsRam(dRam, dMap, &dRom);
        assert(dMap.cellAt(4, 1) == algol::hooks::MapCellKind::Npc);
        assert(dMap.cellAt(5, 1) == algol::hooks::MapCellKind::ChestClosed);
        assert(dMap.cellAt(6, 1) == algol::hooks::MapCellKind::StairsUp);
    }

    // SMS YM2413 FM detection latch (port 0xF2) and AlwaysFm vs AlwaysPsg distinct PCM synthesis
    {
        algol::runtime::SmsMachine smsFm{};
        smsFm.audio.ym2413.enabled = true;
        for (int b = 7; b >= 1; --b) {
            const uint8_t bit = static_cast<uint8_t>(b & 1);
            smsFm.ioWrite(0xF2u, bit);
            assert((smsFm.ioRead(0xF2u) & 0x07u) == bit);
        }
        smsFm.audio.ym2413.enabled = false;
        assert(smsFm.ioRead(0xF2u) == 0xFFu);

        // Verify AlwaysFm produces distinct non-zero PCM from AlwaysPsg even on a PSG-only ROM (fallback FM voice)
        algol::audio::AudioEngine engPsg{}, engFm{};
        engPsg.soundMode = algol::core::SoundMode::AlwaysPsg;
        engFm.soundMode = algol::core::SoundMode::AlwaysFm;
        engPsg.psg.write(0x8Au); engPsg.psg.write(0x0Cu); engPsg.psg.write(0x90u);
        engFm.psg.write(0x8Au);  engFm.psg.write(0x0Cu);  engFm.psg.write(0x90u);
        std::vector<int16_t> bufPsg, bufFm;
        engPsg.mixFrame(bufPsg);
        engFm.mixFrame(bufFm);
        bool diff = false;
        int32_t maxFm = 0;
        for (size_t i = 0; i < bufPsg.size(); ++i) {
            if (bufPsg[i] != bufFm[i]) diff = true;
            maxFm = std::max(maxFm, std::abs(static_cast<int32_t>(bufFm[i])));
        }
        assert(diff && maxFm > 100);

        // Mega Drive (PS2/PS4): AlwaysFm keeps full FM+PSG (same as Original), while AlwaysPsg
        // renders the full YM2612 soundtrack in 8-bit square-wave PSG demake mode (non-zero & distinct).
        algol::audio::AudioEngine mdOrig{}, mdFm{}, mdPsgDemake{};
        auto setupMdNote = [](algol::audio::AudioEngine& eng) {
            eng.ym2612.enabled = true;
            eng.ym2612.writePort(0, 0xA4); eng.ym2612.writePort(1, 0x22); // block 4, fnum hi
            eng.ym2612.writePort(0, 0xA0); eng.ym2612.writePort(1, 0x69); // fnum lo (~440 Hz)
            eng.ym2612.writePort(0, 0x4C); eng.ym2612.writePort(1, 0x08); // low attenuation (loud)
            eng.ym2612.writePort(0, 0x28); eng.ym2612.writePort(1, 0xF0); // key-on ch 0
            eng.psg.write(0x8Au); eng.psg.write(0x10u); eng.psg.write(0x94u); // accompanying MD PSG
        };
        setupMdNote(mdOrig); mdOrig.soundMode = algol::core::SoundMode::Original;
        setupMdNote(mdFm);   mdFm.soundMode = algol::core::SoundMode::AlwaysFm;
        setupMdNote(mdPsgDemake); mdPsgDemake.soundMode = algol::core::SoundMode::AlwaysPsg;
        std::vector<int16_t> bOrig, bFm, bDemake;
        mdOrig.mixFrame(bOrig);
        mdFm.mixFrame(bFm);
        mdPsgDemake.mixFrame(bDemake);
        assert(bOrig == bFm); // PS2/PS4 AlwaysFm preserves full FM + PSG audio
        bool demakeDiff = false;
        int32_t maxDemake = 0;
        for (size_t i = 0; i < bOrig.size(); ++i) {
            if (bOrig[i] != bDemake[i]) demakeDiff = true;
            maxDemake = std::max(maxDemake, std::abs(static_cast<int32_t>(bDemake[i])));
        }
        assert(demakeDiff && maxDemake > 200);
    }

    // Persistent UserSettings save/load round-trip (saves/user_settings.json)
    {
        const std::filesystem::path cfgPath = "build/test_user_settings_roundtrip.json";
        std::error_code ec;
        std::filesystem::remove(cfgPath, ec);
        algol::core::UserSettings out{};
        out.language = algol::core::Language::EnUS;
        out.graphicStyle = algol::core::GraphicStyle::Classic;
        out.scanlines = algol::core::ScanlinePreset::Strong;
        out.sharpen = true;
        out.aspectRatio = algol::core::AspectRatio::Ratio16x9;
        out.showMaps = false;
        out.fullscreenMapOpacity = 0.5f;
        out.xpMultiplier = 4.0;
        out.mesetaMultiplier = 2.0;
        out.soundMode = algol::core::SoundMode::AlwaysFm;
        out.autosaveEnabled = false;
        assert(algol::core::saveUserSettings(out, cfgPath));

        algol::core::UserSettings loaded{};
        assert(algol::core::loadUserSettings(loaded, cfgPath));
        assert(loaded == out);
        std::filesystem::remove(cfgPath, ec);
    }

    std::cout << "[C++ Tests] All Algol Phases 0-6.3 (PS1 + PS2 + PS4) tests passed!\n";
    return 0;
}
