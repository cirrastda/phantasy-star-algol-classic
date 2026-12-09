#include <cassert>
#include <iostream>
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
#include "hooks/game_ram_hooks.hpp"
#include "hud/hud_renderer.hpp"
#include "i18n/translation_overlay.hpp"
#include "graphics/style_pipeline.hpp"
#include "ui/transition_player.hpp"
#include "ui/main_menu.hpp"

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
    party.members.push_back({"Alis", 14, 112, 120, 38, 45, algol::hooks::StatusAilment::Ok, true});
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

    std::cout << "[C++ Tests] All Algol Phases 0-5 tests passed!\n";
    return 0;
}
