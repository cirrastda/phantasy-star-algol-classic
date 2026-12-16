import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import { applyRewardMultiplier, computeScreenLayout } from '../tools/core/runtime_math.mjs';

const GAMES = ['ps1', 'ps2', 'ps4'];
const LANGS = ['pt-BR', 'en-US', 'ja-JP'];

test('All 9 ROM translation overlay tables (ps1/ps2/ps4 x pt-BR/en-US/ja-JP) exist with matching keys and font profiles', () => {
  for (const game of GAMES) {
    const tables = {};
    for (const lang of LANGS) {
      const p = path.join('locales', 'rom_overlays', game, `${lang}.json`);
      assert.ok(fs.existsSync(p), `Missing ROM translation overlay: ${p}`);
      const data = JSON.parse(fs.readFileSync(p, 'utf8'));
      assert.equal(data.gameId, game);
      assert.equal(data.language, lang);
      assert.equal(
        data.fontProfile,
        lang === 'ja-JP' ? 'cjk_kana_12x12' : 'latin_extended_8x8',
        `Incorrect fontProfile in ${p}`
      );
      tables[lang] = data.strings;
    }

    const refKeys = Object.keys(tables['pt-BR']).sort();
    assert.ok(refKeys.length >= 10, `Overlay ${game} must define core RPG strings`);
    assert.deepEqual(Object.keys(tables['en-US']).sort(), refKeys);
    assert.deepEqual(Object.keys(tables['ja-JP']).sort(), refKeys);

    for (const k of refKeys) {
      assert.ok(tables['pt-BR'][k].trim().length > 0);
      assert.ok(tables['en-US'][k].trim().length > 0);
      assert.ok(tables['ja-JP'][k].trim().length > 0);
    }
  }
});

test('Battle reward hooks apply native per-game caps (PS1 16-bit 65535 vs PS2/PS4 32-bit 9999999)', () => {
  const ps1Cap = 65535;
  const mdCap = 9999999;

  assert.equal(applyRewardMultiplier(30000, 4.0, ps1Cap), 65535);
  assert.equal(applyRewardMultiplier(30000, 4.0, mdCap), 120000);
  assert.equal(applyRewardMultiplier(1, 0.5, ps1Cap), 1);
  assert.equal(applyRewardMultiplier(17, 0.5, mdCap), 9);
});

test('XP hooks run before reward consumption and QA does not mix level progression with save menus', () => {
  const mdMachine = fs.readFileSync('src/recomp_runtime/md_machine.hpp', 'utf8');
  const ps2Scaler = fs.readFileSync('src/hooks/ps2_ram_map.hpp', 'utf8');
  const ps4Scaler = fs.readFileSync('src/hooks/ps4_ram_map.hpp', 'utf8');
  const playtest = fs.readFileSync('tools/qa/playtest_driver.mjs', 'utf8');

  assert.match(mdMachine, /pc == 0x0000F2CCu/);
  assert.match(mdMachine, /pc == 0x00003042u/);
  assert.match(mdMachine, /scaleBattleXpBeforeInstruction\(\);[\s\S]*const uint16_t op = fetch16\(\);/);
  assert.match(ps2Scaler, /!xpAlreadyScaled && canScale/);
  assert.match(ps4Scaler, /!xpAlreadyScaled && canScale/);

  const progressionStart = playtest.indexOf('REAL multi-battle progression at 4x');
  const menuStart = playtest.indexOf('// Keep the native COND/MAGC visual baseline separate from progression.');
  assert.ok(progressionStart >= 0 && menuStart > progressionStart);
  assert.match(playtest, /st\.alisLv < 2/);
  assert.match(playtest, /st\.alisXp > battleXpBefore/);
  assert.match(playtest, /ps1MsgNum === xpDelta/);
  assert.match(playtest, /ps2MsgNum === ps2Dx/);
  assert.match(playtest, /ps2NeiLv >= 2/);
  assert.match(playtest, /ps4ChazLv >= 2/);
});

test('Sega Ages 4:3 sidebar and 16:9 translucent floating automap obey Show Maps toggle across resolutions', () => {
  for (const [w, h] of [[1280, 720], [1920, 1080], [2560, 1440]]) {
    const l43On = computeScreenLayout({ windowWidth: w, windowHeight: h, aspectRatio: '4:3', showMaps: true });
    assert.equal(l43On.gameViewport.x, 0);
    assert.equal(l43On.sidebarRect.x, l43On.gameViewport.width);
    assert.equal(l43On.automapVisible, true);
    assert.equal(l43On.automapTranslucent, false);

    const l169On = computeScreenLayout({ windowWidth: w, windowHeight: h, aspectRatio: '16:9', showMaps: true });
    assert.equal(l169On.gameViewport.width, w);
    assert.equal(l169On.sidebarVisible, false);
    assert.equal(l169On.automapVisible, true);
    assert.equal(l169On.automapTranslucent, true);
    assert.ok(l169On.automapRect.x + l169On.automapRect.width <= w);

    const l169Off = computeScreenLayout({ windowWidth: w, windowHeight: h, aspectRatio: '16:9', showMaps: false });
    assert.equal(l169Off.automapVisible, false);
  }
});
