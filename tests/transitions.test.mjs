import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';

const REQUIRED_TRANSITIONS = [
  '00_intro_algol.json',
  '01_ps1_to_ps2.json',
  '02_ps2_to_ps4.json',
  '03_epilogue_algol.json',
];

const VALID_EFFECTS_IN = new Set(['fade_in', 'typewriter', 'starfield_rise', 'slide_up_fade', 'glow_reveal']);
const VALID_EFFECTS_OUT = new Set(['fade_out', 'crossfade', 'dissolve_stars', 'slide_out_fade']);
const REQUIRED_LANGS = ['pt-BR', 'en-US', 'ja-JP'];

test('Every Classic Mode transition has its own dedicated editable file with valid schema and effects', () => {
  for (let idx = 0; idx < REQUIRED_TRANSITIONS.length; idx++) {
    const file = REQUIRED_TRANSITIONS[idx];
    const fullPath = path.join('transitions', file);
    assert.ok(fs.existsSync(fullPath), `Missing transition file: ${fullPath}`);

    const data = JSON.parse(fs.readFileSync(fullPath, 'utf8'));
    assert.equal(data.order, idx, `Transition ${file} must have order=${idx}`);
    assert.ok(Array.isArray(data.slides) && data.slides.length > 0, `${file} must have at least 1 slide`);

    for (const slide of data.slides) {
      assert.ok(VALID_EFFECTS_IN.has(slide.effectIn), `Invalid effectIn '${slide.effectIn}' in ${file}`);
      assert.ok(VALID_EFFECTS_OUT.has(slide.effectOut), `Invalid effectOut '${slide.effectOut}' in ${file}`);
      assert.ok(slide.durationMs >= 1000, `Slide ${slide.id} durationMs must be >= 1000`);
      for (const lang of REQUIRED_LANGS) {
        assert.equal(typeof slide.text?.[lang], 'string', `Missing ${lang} text in ${file}/${slide.id}`);
        assert.ok(slide.text[lang].trim().length > 0, `Empty ${lang} text in ${file}/${slide.id}`);
      }
    }
  }
});
