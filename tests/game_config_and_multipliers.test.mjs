import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import {
  ALLOWED_MULTIPLIERS,
  isAllowedMultiplier,
  applyRewardMultiplier,
  computeScreenLayout,
} from '../tools/core/runtime_math.mjs';

test('default_settings.json defines all required options and defaults', () => {
  const cfg = JSON.parse(fs.readFileSync('config/default_settings.json', 'utf8'));
  assert.equal(cfg.graphicStyle, 'original');
  assert.equal(cfg.gameplay.xpMultiplier, 1.0);
  assert.equal(cfg.gameplay.mesetaMultiplier, 1.0);
  assert.equal(cfg.display.aspectRatio, '4:3');
  assert.equal(cfg.display.showMaps, true);
  assert.deepEqual(cfg.allowedValues.multipliers, [0.5, 1.0, 2.0, 4.0]);
  assert.deepEqual(cfg.allowedValues.languages, ['pt-BR', 'en-US', 'ja-JP']);
  assert.deepEqual(cfg.allowedValues.graphicStyles, [
    'original',
    'ps1',
    'ps2',
    'ps4',
    'ps1_remake',
    'ps2_remake',
    'classic',
  ]);
});

test('XP and Meseta multipliers enforce 0.5x, 1x, 2x, 4x with deterministic rounding', () => {
  assert.deepEqual(ALLOWED_MULTIPLIERS, [0.5, 1.0, 2.0, 4.0]);
  assert.equal(isAllowedMultiplier(0.5), true);
  assert.equal(isAllowedMultiplier(3.0), false);

  assert.equal(applyRewardMultiplier(0, 4.0), 0);
  assert.equal(applyRewardMultiplier(1, 0.5), 1); // minimum 1 floor
  assert.equal(applyRewardMultiplier(3, 0.5), 2); // rounds 1.5 -> 2
  assert.equal(applyRewardMultiplier(15, 0.5), 8); // rounds 7.5 -> 8
  assert.equal(applyRewardMultiplier(50, 1.0), 50);
  assert.equal(applyRewardMultiplier(50, 2.0), 100);
  assert.equal(applyRewardMultiplier(50, 4.0), 200);
  assert.throws(() => applyRewardMultiplier(50, 1.5), RangeError);
});

test('4:3 layout anchors game LEFT and places Party Status + Automap in RIGHT sidebar (Sega Ages style)', () => {
  const withMap = computeScreenLayout({
    windowWidth: 1920,
    windowHeight: 1080,
    aspectRatio: '4:3',
    showMaps: true,
  });
  assert.deepEqual(withMap.gameViewport, { x: 0, y: 0, width: 1440, height: 1080 });
  assert.equal(withMap.sidebarVisible, true);
  assert.deepEqual(withMap.sidebarRect, { x: 1440, y: 0, width: 480, height: 1080 });
  assert.equal(withMap.partyStatusRect.x, 1440);
  assert.equal(withMap.automapVisible, true);
  assert.equal(withMap.automapTranslucent, false);
  assert.equal(withMap.automapRect.x, 1440);

  const withoutMap = computeScreenLayout({
    windowWidth: 1920,
    windowHeight: 1080,
    aspectRatio: '4:3',
    showMaps: false,
  });
  assert.equal(withoutMap.automapVisible, false);
  assert.equal(withoutMap.partyStatusRect.height, 1080);
});

test('16:9 layout uses full viewport and renders Automap as floating translucent overlay when enabled', () => {
  const withMap = computeScreenLayout({
    windowWidth: 1920,
    windowHeight: 1080,
    aspectRatio: '16:9',
    showMaps: true,
    fullscreenMapOpacity: 0.65,
  });
  assert.deepEqual(withMap.gameViewport, { x: 0, y: 0, width: 1920, height: 1080 });
  assert.equal(withMap.sidebarVisible, false);
  assert.equal(withMap.automapVisible, true);
  assert.equal(withMap.automapTranslucent, true);
  assert.equal(withMap.automapOpacity, 0.65);

  const withoutMap = computeScreenLayout({
    windowWidth: 1920,
    windowHeight: 1080,
    aspectRatio: '16:9',
    showMaps: false,
  });
  assert.equal(withoutMap.automapVisible, false);
  assert.equal(withoutMap.automapTranslucent, false);
});

test('All locale files (pt-BR, en-US, ja-JP) have identical key sets and non-empty strings', () => {
  const pt = JSON.parse(fs.readFileSync('locales/pt-BR.json', 'utf8'));
  const en = JSON.parse(fs.readFileSync('locales/en-US.json', 'utf8'));
  const ja = JSON.parse(fs.readFileSync('locales/ja-JP.json', 'utf8'));

  const ptKeys = Object.keys(pt).sort();
  assert.deepEqual(Object.keys(en).sort(), ptKeys);
  assert.deepEqual(Object.keys(ja).sort(), ptKeys);

  for (const key of ptKeys) {
    assert.ok(pt[key].trim().length > 0, `pt-BR.${key} must not be empty`);
    assert.ok(en[key].trim().length > 0, `en-US.${key} must not be empty`);
    assert.ok(ja[key].trim().length > 0, `ja-JP.${key} must not be empty`);
  }
});
