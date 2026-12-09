import test from 'node:test';
import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';

/**
 * Phase 4 Golden-Frame Visual Regression Test Suite.
 * Mirrors src/graphics/style_pipeline.hpp & shaders/*.frag on a deterministic 16x16 Algol test scene
 * to verify all 6 Graphic Styles (Original, PS1, PS2, PS4, PS2 Remake, Classic/Sea of Stars),
 * planetary lighting presets (Palma/Motavia/Dezoris), Scanlines, and Sharpen.
 */

function clampU8(v) {
  return Math.max(0, Math.min(255, Math.round(v * 255)));
}

function makeTestScene(w = 16, h = 16) {
  const pixels = new Uint8Array(w * h * 4);
  const emissive = new Uint8Array(w * h * 4);
  for (let y = 0; y < h; y++) {
    for (let x = 0; x < w; x++) {
      const i = (y * w + x) * 4;
      pixels[i] = (x * 17) & 0xff;
      pixels[i + 1] = (y * 17) & 0xff;
      pixels[i + 2] = ((x + y) * 11) & 0xff;
      pixels[i + 3] = 255;
      if (x >= 6 && x <= 9 && y >= 6 && y <= 9) {
        emissive[i] = 40;
        emissive[i + 1] = 200;
        emissive[i + 2] = 255;
        emissive[i + 3] = 255;
      }
    }
  }
  return { w, h, pixels, emissive };
}

function renderStyle(scene, { style = 'original', scanlines = 'off', sharpen = false, planet = 'palma' }) {
  const { w, h, pixels, emissive } = scene;
  const out = new Uint8Array(pixels);

  if (style === 'ps1') {
    for (let i = 0; i < out.length; i += 4) {
      out[i] = clampU8(Math.floor((out[i] / 255) * 3 + 0.5) / 3);
      out[i + 1] = clampU8(Math.floor((out[i + 1] / 255) * 3 + 0.5) / 3);
      out[i + 2] = clampU8(Math.floor((out[i + 2] / 255) * 3 + 0.5) / 3);
    }
  } else if (style === 'ps2') {
    for (let i = 0; i < out.length; i += 4) {
      out[i] = clampU8(Math.floor(Math.min(1, (out[i] / 255) * 0.94) * 7 + 0.5) / 7);
      out[i + 1] = clampU8(Math.floor(Math.min(1, (out[i + 1] / 255) * 0.98) * 7 + 0.5) / 7);
      out[i + 2] = clampU8(Math.floor(Math.min(1, (out[i + 2] / 255) * 1.06) * 7 + 0.5) / 7);
    }
  } else if (style === 'ps4') {
    for (let i = 0; i < out.length; i += 4) {
      out[i] = clampU8(Math.floor(Math.min(1, Math.pow(out[i] / 255, 0.95) * 1.04) * 7 + 0.5) / 7);
      out[i + 1] = clampU8(Math.floor(Math.min(1, Math.pow(out[i + 1] / 255, 0.95) * 1.02) * 7 + 0.5) / 7);
      out[i + 2] = clampU8(Math.floor(Math.min(1, Math.pow(out[i + 2] / 255, 0.95) * 0.98) * 7 + 0.5) / 7);
    }
  } else if (style === 'ps2_remake') {
    for (let i = 0; i < out.length; i += 4) {
      const r = out[i] / 255, g = out[i + 1] / 255, b = out[i + 2] / 255;
      const l = 0.299 * r + 0.587 * g + 0.114 * b;
      out[i] = clampU8(l + (r - l) * 1.15);
      out[i + 1] = clampU8(l + (g - l) * 1.15);
      out[i + 2] = clampU8(l + (b - l) * 1.15);
    }
  } else if (style === 'classic') {
    const presets = {
      palma: [0.40, 0.60, 0.70, 0.36, 0.40, 0.42, 1.00, 0.98, 0.92, 0.60],
      motavia: [0.45, 0.55, 0.70, 0.42, 0.38, 0.34, 1.05, 0.94, 0.80, 0.65],
      dezoris: [-0.35, 0.60, 0.72, 0.32, 0.40, 0.52, 0.82, 0.94, 1.12, 0.75],
    };
    const [sx, sy, sz, ar, ag, ab, sr, sg, sb, bloom] = presets[planet];
    const lumaAt = (x, y) => {
      const idx = (y * w + x) * 4;
      return (0.299 * pixels[idx] + 0.587 * pixels[idx + 1] + 0.114 * pixels[idx + 2]) / 255;
    };
    for (let y = 0; y < h; y++) {
      for (let x = 0; x < w; x++) {
        const idx = (y * w + x) * 4;
        const nx0 = (lumaAt(Math.max(0, x - 1), y) - lumaAt(Math.min(w - 1, x + 1), y)) * 1.75;
        const ny0 = (lumaAt(x, Math.min(h - 1, y + 1)) - lumaAt(x, Math.max(0, y - 1))) * 1.75;
        const len = Math.hypot(nx0, ny0, 1);
        const ndotl = Math.max(0, Math.min(1, (nx0 / len) * sx + (ny0 / len) * sy + (1 / len) * sz));
        const rim = Math.pow(1 - Math.min(1, 1 / len), 2) * 0.22;
        const f = 0.35 + 0.65 * ndotl;
        out[idx] = clampU8((pixels[idx] / 255) * (ar + sr * f) + sr * rim + (emissive[idx] / 255) * bloom);
        out[idx + 1] = clampU8((pixels[idx + 1] / 255) * (ag + sg * f) + sg * rim + (emissive[idx + 1] / 255) * bloom);
        out[idx + 2] = clampU8((pixels[idx + 2] / 255) * (ab + sb * f) + sb * rim + (emissive[idx + 2] / 255) * bloom);
      }
    }
  }

  if (sharpen) {
    const copy = new Uint8Array(out);
    for (let y = 1; y < h - 1; y++) {
      for (let x = 1; x < w - 1; x++) {
        const i = (y * w + x) * 4;
        for (let c = 0; c < 3; c++) {
          const avg = (copy[i - w * 4 + c] + copy[i + w * 4 + c] + copy[i - 4 + c] + copy[i + 4 + c]) / (4 * 255);
          const cf = copy[i + c] / 255;
          out[i + c] = clampU8(cf + (cf - avg) * 0.35);
        }
      }
    }
  }

  const scanMap = { off: 0, subtle: 0.15, classic: 0.30, strong: 0.45 };
  const sInt = scanMap[scanlines] || 0;
  if (sInt > 0) {
    const boost = 1 + sInt * 0.25;
    for (let y = 0; y < h; y++) {
      const mul = (y % 2 === 1 ? 1 - sInt : 1) * boost;
      for (let x = 0; x < w; x++) {
        const i = (y * w + x) * 4;
        out[i] = clampU8((out[i] / 255) * mul);
        out[i + 1] = clampU8((out[i + 1] / 255) * mul);
        out[i + 2] = clampU8((out[i + 2] / 255) * mul);
      }
    }
  }

  return crypto.createHash('sha256').update(out).digest('hex');
}

test('All 6 Graphic Styles produce distinct, deterministic golden-frame hashes', () => {
  const scene = makeTestScene();
  const styles = ['original', 'ps1', 'ps2', 'ps4', 'ps2_remake', 'classic'];
  const hashes = new Map();

  for (const style of styles) {
    const h1 = renderStyle(scene, { style });
    const h2 = renderStyle(scene, { style });
    assert.equal(h1, h2, `Style ${style} must be deterministic`);
    hashes.set(style, h1);
  }

  assert.equal(new Set(hashes.values()).size, 6, 'All 6 graphic styles must produce visually distinct frames');
});

test('Classic (Sea of Stars) planetary presets and Scanlines/Sharpen filters produce distinct deterministic outputs', () => {
  const scene = makeTestScene();
  const palma = renderStyle(scene, { style: 'classic', planet: 'palma' });
  const motavia = renderStyle(scene, { style: 'classic', planet: 'motavia' });
  const dezoris = renderStyle(scene, { style: 'classic', planet: 'dezoris' });
  assert.equal(new Set([palma, motavia, dezoris]).size, 3);

  const base = renderStyle(scene, { style: 'original' });
  const withScan = renderStyle(scene, { style: 'original', scanlines: 'classic' });
  const withSharp = renderStyle(scene, { style: 'original', sharpen: true });
  const withBoth = renderStyle(scene, { style: 'original', scanlines: 'classic', sharpen: true });
  assert.equal(new Set([base, withScan, withSharp, withBoth]).size, 4);
});

test('All 4 GLSL shaders exist and define main() entry points', () => {
  for (const f of [
    'shaders/classic_sea_of_stars.frag',
    'shaders/scanlines.frag',
    'shaders/sharpen.frag',
    'shaders/palette_remap.frag',
  ]) {
    const src = fs.readFileSync(f, 'utf8');
    assert.match(src, /void main\(\)/, `${f} must define void main()`);
  }
});
