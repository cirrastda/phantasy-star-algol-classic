import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';

const REQUIRED_FILES = [
  'AGENTS.md',
  '.gitignore',
  'mise.toml',
  '.vscode/tasks.json',
  '.vscode/launch.json',
  '.github/workflows/ci.yml',
  '.github/PULL_REQUEST_TEMPLATE.md',
  'CMakeLists.txt',
  'CMakePresets.json',
  '.agents/rules/01-recomp-and-rom-integrity.md',
  '.agents/rules/02-visuals-hud-and-gameplay.md',
  '.agents/rules/03-mandatory-testing.md',
  '.agents/skills/rom-ingestion/SKILL.md',
  '.agents/skills/static-recomp-workflow/SKILL.md',
  '.agents/skills/quality-gate/SKILL.md',
  'docs/README.md',
  'docs/architecture.md',
  'docs/rom-pipeline.md',
  'docs/classic-mode.md',
  'docs/visual-styles-and-shaders.md',
  'docs/display-and-hud.md',
  'docs/gameplay-modifiers-and-i18n.md',
  'docs/testing-strategy.md',
  'docs/roadmap.md',
  'shaders/classic_sea_of_stars.frag',
  'shaders/scanlines.frag',
  'shaders/sharpen.frag',
  'shaders/palette_remap.frag',
  'assets/splash_algol.jpg',
  'assets/menu_bg_algol.jpg',
  'src/main.cpp',
  'src/core/settings.hpp',
  'src/core/multipliers.cpp',
  'src/core/classic_mode.hpp',
  'src/core/classic_mode.cpp',
  'src/hud/layout_calculator.hpp',
  'src/hud/layout_calculator.cpp',
  'src/hud/hud_renderer.hpp',
  'src/hooks/game_ram_hooks.hpp',
  'src/i18n/translation_overlay.hpp',
  'src/recomp_runtime/cpu_contexts.hpp',
  'src/recomp_runtime/memory_bus.hpp',
  'src/recomp_runtime/sms_machine.hpp',
  'src/input/win32_joystick.hpp',
  'src/platform/win32_window.hpp',
  'src/graphics/vdp_layers.hpp',
  'src/audio/audio_hle.hpp',
  'src/input/input_manager.hpp',
  'src/save/save_manager.hpp',
  'src/hooks/game_ram_hooks.hpp',
  'src/hud/hud_renderer.hpp',
  'src/i18n/translation_overlay.hpp',
  'src/graphics/style_pipeline.hpp',
  'src/graphics/sms_vdp_renderer.hpp',
  'src/hooks/ps1_ram_map.hpp',
  'src/ui/transition_player.hpp',
  'src/ui/main_menu.hpp',
  'src/ui/in_game_menu.hpp',
  'tools/packaging/package_windows.mjs',
  'tools/scripts/run_with_msvc.ps1',
  'tools/runtime/z80_sms_core.mjs',
  'tools/runtime/headless_runner.mjs',
  'tools/recomp/z80/z80_decoder.mjs',
  'tools/recomp/z80/z80_cfg.mjs',
  'tools/recomp/m68k/m68k_decoder.mjs',
  'tools/recomp/m68k/m68k_cfg.mjs',
  'tools/recomp/codegen_cpp.mjs',
  'tools/launcher/server.mjs',
  'tools/launcher/public/index.html',
  'tools/launcher/public/styles.css',
  'tools/launcher/public/app.js',
  'tests/cpp/test_runtime_core.cpp',
];

test('All required agentic docs, project docs, shaders, and C++20 base files exist', () => {
  for (const file of REQUIRED_FILES) {
    assert.ok(fs.existsSync(file), `Required project file missing: ${file}`);
  }
});

test('.gitignore strictly prevents copyrighted ROMs and build artifacts from being committed', () => {
  const gi = fs.readFileSync('.gitignore', 'utf8');
  for (const pattern of ['roms/', '*.sms', '*.smd', '*.bin', '*.gsv', 'build/']) {
    assert.ok(gi.includes(pattern), `.gitignore must include '${pattern}'`);
  }
});
