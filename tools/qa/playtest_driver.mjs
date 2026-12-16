import fs from 'node:fs';
import path from 'node:path';
import readline from 'node:readline';
import zlib from 'node:zlib';
import { spawn } from 'node:child_process';

function decodePngRgba(filePath) {
  const buf = fs.readFileSync(filePath);
  let pos = 8, width = 0, height = 0, bitDepth = 8, colorType = 6;
  const idatChunks = [];
  while (pos + 8 <= buf.length) {
    const len = buf.readUInt32BE(pos);
    const type = buf.toString('ascii', pos + 4, pos + 8);
    const data = buf.subarray(pos + 8, pos + 8 + len);
    if (type === 'IHDR') {
      width = data.readUInt32BE(0);
      height = data.readUInt32BE(4);
      bitDepth = data[8];
      colorType = data[9];
    } else if (type === 'IDAT') {
      idatChunks.push(data);
    } else if (type === 'IEND') break;
    pos += 12 + len;
  }
  const bpp = colorType === 6 ? 4 : 3;
  const stride = width * bpp;
  const raw = zlib.inflateSync(Buffer.concat(idatChunks));
  const rgba = Buffer.alloc(width * height * 4);
  const prevRow = Buffer.alloc(stride);
  const curRow = Buffer.alloc(stride);
  for (let y = 0; y < height; y++) {
    const filter = raw[y * (stride + 1)];
    const rowOff = y * (stride + 1) + 1;
    for (let i = 0; i < stride; i++) {
      const x = raw[rowOff + i];
      const a = i >= bpp ? curRow[i - bpp] : 0;
      const b = prevRow[i];
      const c = i >= bpp ? prevRow[i - bpp] : 0;
      let v = x;
      if (filter === 1) v = (x + a) & 0xFF;
      else if (filter === 2) v = (x + b) & 0xFF;
      else if (filter === 3) v = (x + ((a + b) >> 1)) & 0xFF;
      else if (filter === 4) {
        const p = a + b - c;
        const pa = Math.abs(p - a), pb = Math.abs(p - b), pc = Math.abs(p - c);
        v = (x + ((pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c))) & 0xFF;
      }
      curRow[i] = v;
    }
    curRow.copy(prevRow);
    for (let x = 0; x < width; x++) {
      const di = (y * width + x) * 4;
      const si = x * bpp;
      rgba[di] = curRow[si];
      rgba[di + 1] = curRow[si + 1];
      rgba[di + 2] = curRow[si + 2];
      rgba[di + 3] = bpp === 4 ? curRow[si + 3] : 255;
    }
  }
  return { width, height, rgba };
}

function inspectStyleFrame(shotPath, origPath) {
  const img = decodePngRgba(shotPath);
  const orig = decodePngRgba(origPath);
  // Game viewport in 4:3 (1280x720) is left ~960px
  const vpW = Math.min(img.width, Math.floor(img.height * 4 / 3));
  let diffPx = 0, totalPx = 0, neonGreenPx = 0, streetBlueLeak = 0, treeShadowPx = 0, rawWhiteWallPx = 0;
  for (let y = 16; y < img.height - 16; y += 2) {
    for (let x = 32; x < vpW - 8; x += 2) {
      const i = (y * img.width + x) * 4;
      const r = img.rgba[i], g = img.rgba[i + 1], b = img.rgba[i + 2];
      const or = orig.rgba[i], og = orig.rgba[i + 1], ob = orig.rgba[i + 2];
      totalPx++;
      if (Math.abs(r - or) + Math.abs(g - og) + Math.abs(b - ob) > 24) diffPx++;
      if (r < 10 && g > 245 && b < 10) neonGreenPx++;
      // Main street row (left half x=100..300, y=360..410 on 720p, away from Alis): detect unstyled 8-bit deep-blue leak (not cyan seams)
      if (y >= 360 && y <= 410 && x >= 100 && x <= 300 && b > r + 60 && b > g + 40 && b > 140) streetBlueLeak++;
      // Upper Camineet tree row (y=70..130, x=80..420): verify dark-green tree canopy shading is preserved (not erased into flat grass)
      if (y >= 70 && y <= 130 && x >= 80 && x <= 420 && g < 115 && g > r + 15 && g > b + 15) treeShadowPx++;
      // Top city wall band (y=28..52, x=40..500): detect unstyled pure-white (255,255,255) SMS wall blocks
      if (y >= 28 && y <= 52 && x >= 40 && x <= 500 && r >= 245 && g >= 245 && b >= 245) rawWhiteWallPx++;
    }
  }
  return {
    diffPct: Math.round((diffPx * 1000) / Math.max(1, totalPx)) / 10,
    neonPct: Math.round((neonGreenPx * 1000) / Math.max(1, totalPx)) / 10,
    streetBlueLeak,
    treeShadowPx,
    rawWhiteWallPx
  };
}

function inspect16x9BattleMargins(shotPath) {
  const img = decodePngRgba(shotPath);
  // In 1280x720 16:9, side pillars are roughly x=0..150 and x=1130..1280 (sample y=300..680 below top-right minimap)
  let brightArtifacts = 0;
  for (let y = 300; y < img.height - 40; y += 2) {
    for (const x of [40, 80, img.width - 80, img.width - 40]) {
      const i = (y * img.width + x) * 4;
      const lum = img.rgba[i] + img.rgba[i + 1] + img.rgba[i + 2];
      if (lum > 180) brightArtifacts++;
    }
  }
  return { brightArtifacts };
}

function inspectUiHudClean(shotPath) {
  const img = decodePngRgba(shotPath);
  // Sample top-left RPG command window (COND/MAGC or ATAQ/MAGC: x=40..210, y=50..350 on 720p)
  let whiteTextPx = 0;
  let royalBlueBgPx = 0;
  let yellowBorderLeakPx = 0;
  for (let y = 50; y < 350; y += 2) {
    for (let x = 40; x < 210; x += 2) {
      const i = (y * img.width + x) * 4;
      const r = img.rgba[i], g = img.rgba[i + 1], b = img.rgba[i + 2];
      if (r >= 210 && g >= 210 && b >= 210) whiteTextPx++;
      if (r <= 45 && g >= 30 && g <= 95 && b >= 115) royalBlueBgPx++;
      if (r >= 180 && g >= 180 && b <= 90) yellowBorderLeakPx++;
    }
  }
  return { whiteTextPx, royalBlueBgPx, yellowBorderLeakPx };
}

function inspectDomeNoLeak(shotPath) {
  const img = decodePngRgba(shotPath);
  // Gray Dome in Camineet (4:3 1280x720): x=580..695, y=130..255
  let yellowLeakPx = 0;
  let blueUiLeakPx = 0;
  for (let y = 130; y <= 255; y += 2) {
    for (let x = 580; x <= 695; x += 2) {
      const i = (y * img.width + x) * 4;
      const r = img.rgba[i], g = img.rgba[i + 1], b = img.rgba[i + 2];
      if (r >= 200 && g >= 190 && b <= 90) yellowLeakPx++;
      if (b > r + 70 && b > g + 35 && b > 150) blueUiLeakPx++;
    }
  }
  return { yellowLeakPx, blueUiLeakPx };
}

function inspectCamineet16x9(shotPath) {
  const img = decodePngRgba(shotPath);
  // 16:9 side-margin checks on 1280x720:
  // 1) No bright green vertical bar at x=86..101 (maskCol0 artifact)
  // 2) Left/right side margins (x=20..80, x=1200..1260) are styled (non-black, zero neon green)
  let greenBarPx = 0;
  let marginNeonPx = 0;
  let marginNonBlackPx = 0;
  for (let y = 40; y < img.height - 40; y += 2) {
    for (let x = 86; x <= 101; x += 2) {
      const i = (y * img.width + x) * 4;
      const r = img.rgba[i], g = img.rgba[i + 1], b = img.rgba[i + 2];
      if (r < 50 && g > 170 && b < 50) greenBarPx++;
    }
    for (const x of [24, 48, 72, img.width - 72, img.width - 48, img.width - 24]) {
      const i = (y * img.width + x) * 4;
      const r = img.rgba[i], g = img.rgba[i + 1], b = img.rgba[i + 2];
      if (r < 10 && g > 245 && b < 10) marginNeonPx++;
      if (r + g + b > 30) marginNonBlackPx++;
    }
  }
  return { greenBarPx, marginNeonPx, marginNonBlackPx };
}

const INPUT_UP = 0x01;
const INPUT_DOWN = 0x02;
const INPUT_LEFT = 0x04;
const INPUT_RIGHT = 0x08;
const INPUT_A = 0x10;
const INPUT_B = 0x20;

const VK_RETURN = 0x0D;
const VK_ESCAPE = 0x1B;
const VK_LEFT = 0x25;
const VK_UP = 0x26;
const VK_RIGHT = 0x27;
const VK_DOWN = 0x28;
const VK_F1 = 0x70;
const VK_F2 = 0x71;
const VK_F3 = 0x72;
const VK_F4 = 0x73;
const VK_F5 = 0x74;
const VK_F6 = 0x75;
const VK_F9 = 0x78;
const VK_F11 = 0x7A;

function inspectMdFrame(pngPath, is16x9) {
  const img = decodePngRgba(pngPath);
  let gameNonBlack = 0;
  let hudNonBlack = 0;
  const gameRight = is16x9 ? img.width : Math.floor(img.width * 0.75);
  for (let y = 0; y < img.height; y += 2) {
    for (let x = 0; x < img.width; x += 2) {
      const i = (y * img.width + x) * 4;
      const r = img.rgba[i], g = img.rgba[i + 1], b = img.rgba[i + 2];
      if (r > 12 || g > 12 || b > 12) {
        if (x < gameRight) gameNonBlack++;
        else hudNonBlack++;
      }
    }
  }
  return { gameNonBlack, hudNonBlack };
}

const INPUT_C = 0x40;
const INPUT_START = 0x80;

export async function runRealPlaytest(exePath, shotsDir = 'build/qa/screenshots') {
  fs.mkdirSync(shotsDir, { recursive: true });
  const proc = spawn(exePath, ['--qa-bridge'], { stdio: ['pipe', 'pipe', 'pipe'] });
  const rl = readline.createInterface({ input: proc.stdout });

  const lineQueue = [];
  let lineResolver = null;
  rl.on('line', (line) => {
    if (lineResolver) {
      const r = lineResolver;
      lineResolver = null;
      r(line);
    } else {
      lineQueue.push(line);
    }
  });

  const nextLine = () => {
    if (lineQueue.length > 0) return Promise.resolve(lineQueue.shift());
    return new Promise((resolve) => { lineResolver = resolve; });
  };

  const waitForPrefix = async (prefix) => {
    while (true) {
      const l = await nextLine();
      if (l.startsWith(prefix)) return l;
    }
  };

  await waitForPrefix('QA_BRIDGE_READY');

  const step = async (frames, holdMask = 0, tapVks = [], shotName = '-') => {
    const taps = tapVks.length ? tapVks.map((v) => `0x${v.toString(16)}`).join(',') : '-';
    const shot = shotName === '-' ? '-' : `${shotsDir}/${shotName}`;
    proc.stdin.write(`STEP ${frames} ${holdMask.toString(16)} ${taps} ${shot}\n`);
    const line = await waitForPrefix('QA_STATE|');
    return JSON.parse(line.slice('QA_STATE|'.length));
  };

  const results = [];
  const record = (name, pass, st, detail) => {
    results.push({
      step: name,
      status: pass ? 'PASS' : 'FAIL',
      screenshot: st?.screenshot || '',
      detail
    });
  };

  try {
    // 1. Producer Logos (Cirrastec -> Canal do Dudu -> Cirras Retro Games) -> Splash -> MainMenu
    let st = await step(35, 0, [], '00_producer_logos.png');
    record('producer_logos', st.screen === 'ProducerLogos' && !!st.screenshot, st, `screen=${st.screen}`);

    st = await step(15, 0, [VK_ESCAPE], '01_splash.png');
    record('splash_screen', st.screen === 'SplashScreen' && st.menuBgmPlaying === true && !!st.screenshot, st, `screen=${st.screen} menuBgm=${st.menuBgmPlaying}`);

    st = await step(3, 0, [VK_RETURN], '02_main_menu.png');
    record('main_menu', st.screen === 'MainMenu' && st.menuBgmPlaying === true && !!st.screenshot, st, `screen=${st.screen} cursor=${st.cursor} menuBgm=${st.menuBgmPlaying}`);

    // 2. Navigate dynamically to Options (cursor == 4)
    for (let i = 0; i < 6 && st.cursor !== 4; i++) {
      st = await step(2, 0, [VK_DOWN]);
    }
    st = await step(3, 0, [VK_RETURN], '03_options_menu.png');
    record('options_menu', st.screen === 'OptionsMenu' && st.menuBgmPlaying === true && !!st.screenshot, st, `screen=${st.screen} menuBgm=${st.menuBgmPlaying}`);

    // 3. Return to MainMenu -> select Phantasy Star I (cursor == 1) -> Comecar do Inicio
    st = await step(2, 0, [VK_ESCAPE]);
    for (let i = 0; i < 6 && st.cursor !== 1; i++) {
      st = await step(2, 0, [st.cursor > 1 ? VK_UP : VK_DOWN]);
    }
    st = await step(3, 0, [VK_RETURN]); // GameStartMenu
    // In GameStartMenu, move to bottom ("Comecar do Inicio") regardless of whether saves exist
    for (let i = 0; i < 4; i++) {
      st = await step(2, 0, [VK_DOWN]);
    }
    st = await step(5, 0, [VK_RETURN]); // PlayingGame (PS1 boot)

    // 4. Play through Title Screen + Nero Intro using real SMS Button A (INPUT_A) until Alis is in Camineet (gameMode >= 0x08 && alisHp > 0)
    for (let i = 0; i < 90; i++) {
      st = await step(4, INPUT_A); // Hold SMS Button 1 for 4 frames
      st = await step(10, 0);      // Release for 10 frames so edge-triggered dialogs advance
      if (st.gameMode >= 0x08 && st.alisHp > 0) break;
    }
    // Let Camineet fade-in finish completely and capture
    st = await step(120, 0, [], '04_camineet_4x3_original.png');
    record(
      'camineet_start_4x3',
      st.gameMode >= 0x08 && st.area === 'Camineet' && st.alisHp === 16 && st.overworldX === 82 && st.overworldY === 44 && st.audioMaxPcm > 0 && st.menuBgmPlaying === false,
      st,
      `mode=0x${st.gameMode.toString(16)} area=${st.area} pos=(${st.overworldX},${st.overworldY}) hp=${st.alisHp}/${st.alisMaxHp} meseta=${st.mesetas} pcm=${st.audioMaxPcm} menuBgm=${st.menuBgmPlaying}`
    );

    // 5. Switch ALL Graphic Styles (PS1, PS2, PS4, Gen:1, Gen:2, Classic HD-2D) & validate pixel-level rendering!
    const origShot = st.screenshot;
    st = await step(6, 0, [VK_F2], '05a_camineet_ps1.png');
    record('style_ps1', st.style === 1 && !!st.screenshot, st, `style=${st.style}`);

    st = await step(6, 0, [VK_F3], '05b_camineet_ps2.png');
    const qPs2 = inspectStyleFrame(st.screenshot, origShot);
    const dPs2 = inspectDomeNoLeak(st.screenshot);
    record('style_ps2', st.style === 2 && qPs2.diffPct > 20 && qPs2.streetBlueLeak === 0 && qPs2.neonPct < 1.0 && qPs2.treeShadowPx >= 40 && qPs2.rawWhiteWallPx < 10 && dPs2.yellowLeakPx === 0 && dPs2.blueUiLeakPx === 0, st, `style=${st.style} diff=${qPs2.diffPct}% neon=${qPs2.neonPct}% streetLeak=${qPs2.streetBlueLeak} treeShad=${qPs2.treeShadowPx} rawWall=${qPs2.rawWhiteWallPx} domeY=${dPs2.yellowLeakPx} domeB=${dPs2.blueUiLeakPx}`);

    st = await step(6, 0, [VK_F4], '05c_camineet_ps4.png');
    const qPs4 = inspectStyleFrame(st.screenshot, origShot);
    const dPs4 = inspectDomeNoLeak(st.screenshot);
    record('style_ps4', st.style === 3 && qPs4.diffPct > 20 && qPs4.streetBlueLeak === 0 && qPs4.neonPct < 1.0 && qPs4.treeShadowPx >= 40 && qPs4.rawWhiteWallPx < 10 && dPs4.yellowLeakPx === 0 && dPs4.blueUiLeakPx === 0, st, `style=${st.style} diff=${qPs4.diffPct}% neon=${qPs4.neonPct}% streetLeak=${qPs4.streetBlueLeak} treeShad=${qPs4.treeShadowPx} rawWall=${qPs4.rawWhiteWallPx} domeY=${dPs4.yellowLeakPx} domeB=${dPs4.blueUiLeakPx}`);

    st = await step(6, 0, [VK_F5], '05_camineet_gen1.png');
    const qGen1 = inspectStyleFrame(st.screenshot, origShot);
    const dGen1 = inspectDomeNoLeak(st.screenshot);
    record('style_ps1_remake_gen1', st.style === 4 && qGen1.diffPct > 20 && qGen1.streetBlueLeak === 0 && qGen1.neonPct < 1.0 && qGen1.treeShadowPx >= 40 && qGen1.rawWhiteWallPx < 10 && dGen1.yellowLeakPx === 0 && dGen1.blueUiLeakPx === 0, st, `style=${st.style} diff=${qGen1.diffPct}% neon=${qGen1.neonPct}% streetLeak=${qGen1.streetBlueLeak} treeShad=${qGen1.treeShadowPx} rawWall=${qGen1.rawWhiteWallPx} domeY=${dGen1.yellowLeakPx} domeB=${dGen1.blueUiLeakPx}`);

    st = await step(6, 0, [VK_F6], '05d_camineet_gen2.png');
    const qGen2 = inspectStyleFrame(st.screenshot, origShot);
    const dGen2 = inspectDomeNoLeak(st.screenshot);
    record('style_ps2_remake_gen2', st.style === 5 && qGen2.diffPct > 20 && qGen2.streetBlueLeak === 0 && qGen2.neonPct < 1.0 && qGen2.treeShadowPx >= 40 && qGen2.rawWhiteWallPx < 10 && dGen2.yellowLeakPx === 0 && dGen2.blueUiLeakPx <= 25, st, `style=${st.style} diff=${qGen2.diffPct}% neon=${qGen2.neonPct}% streetLeak=${qGen2.streetBlueLeak} treeShad=${qGen2.treeShadowPx} rawWall=${qGen2.rawWhiteWallPx} domeY=${dGen2.yellowLeakPx} domeB=${dGen2.blueUiLeakPx}`);

    st = await step(6, 0, [VK_F11], '06_camineet_classic_hd2d.png');
    const qCls = inspectStyleFrame(st.screenshot, origShot);
    const dCls = inspectDomeNoLeak(st.screenshot);
    record('style_classic_hd2d', st.style === 6 && qCls.diffPct > 20 && qCls.streetBlueLeak === 0 && qCls.neonPct < 1.0 && qCls.treeShadowPx >= 40 && qCls.rawWhiteWallPx < 10 && dCls.yellowLeakPx === 0 && dCls.blueUiLeakPx === 0, st, `style=${st.style} diff=${qCls.diffPct}% neon=${qCls.neonPct}% streetLeak=${qCls.streetBlueLeak} treeShad=${qCls.treeShadowPx} rawWall=${qCls.rawWhiteWallPx} domeY=${dCls.yellowLeakPx} domeB=${dCls.blueUiLeakPx}`);

    st = await step(6, 0, [VK_F9], '07_camineet_16x9_classic.png');
    const q169 = inspectCamineet16x9(st.screenshot);
    record('widescreen_16x9_camineet', st.aspect16x9 === true && !!st.screenshot && q169.greenBarPx < 120 && q169.marginNeonPx === 0 && q169.marginNonBlackPx > 100, st, `aspect16x9=${st.aspect16x9} greenBar=${q169.greenBarPx} marginNeon=${q169.marginNeonPx} marginPx=${q169.marginNonBlackPx}`);

    // Back to 4:3 Original
    st = await step(3, 0, [VK_F9, VK_F1]);

    // 6. Pause Menu -> Save Slot 1 -> Overwrite Prompt
    st = await step(3, 0, [VK_ESCAPE]); // PauseMenu (cursor=0)
    st = await step(2, 0, [VK_DOWN]);   // Salvar Jogo (cursor=1)
    st = await step(3, 0, [VK_RETURN]); // SaveSlotMenu
    st = await step(3, 0, [VK_RETURN]); // Save Slot 1 -> returns to PauseMenu (cursor still 1!)
    st = await step(3, 0, [VK_RETURN]); // SaveSlotMenu again
    st = await step(3, 0, [VK_RETURN], '08_save_overwrite_prompt.png'); // Overwrite prompt!
    record('save_overwrite_prompt', st.screen === 'ConfirmOverwriteSave' && !!st.screenshot, st, `screen=${st.screen}`);

    // Back to game
    st = await step(2, 0, [VK_ESCAPE]);
    st = await step(2, 0, [VK_ESCAPE]);
    st = await step(2, 0, [VK_ESCAPE]);

    // 7. Walk Camineet's main stone streets (0x2c) mapped from RAM: D16 -> L64 -> D80 -> R136 into EXIT
    const beforeX = st.scrollX;
    const beforeY = st.scrollY;
    st = await step(16, INPUT_DOWN);
    st = await step(64, INPUT_LEFT);
    st = await step(80, INPUT_DOWN, [], '09_camineet_walked.png');
    const moved = (st.scrollX !== beforeX || st.scrollY !== beforeY);
    record('walk_in_camineet', moved, st, `before=(${beforeX},${beforeY}) after=(${st.scrollX},${st.scrollY})`);

    st = await step(136, INPUT_RIGHT);
    if (!st.inTown && (st.gameMode === 0x08 || st.gameMode === 0x09)) {
      st = await step(120, 0, [], '10_palma_overworld_4x3.png');
      const owOrigShot = st.screenshot;
      record('palma_overworld_4x3', true, st, `planet=${st.planet} mode=0x${st.gameMode.toString(16)} pos=(${st.overworldX},${st.overworldY})`);

      // 16:9 Widescreen in Palma Overworld
      st = await step(6, 0, [VK_F9], '11_palma_overworld_16x9.png');
      record('palma_overworld_16x9', st.aspect16x9 === true && !st.inTown, st, `aspect16x9=${st.aspect16x9}`);
      st = await step(3, 0, [VK_F9]); // back to 4:3

      // Styled Palma Overworld (PS2) visual validation
      const owPs2 = await step(6, 0, [VK_F3], '10b_palma_overworld_ps2.png');
      const qOw = inspectStyleFrame(owPs2.screenshot, owOrigShot);
      record('overworld_ps2_styled', owPs2.style === 2 && qOw.neonPct < 1.0, owPs2, `diff=${qOw.diffPct}% neon=${qOw.neonPct}%`);
      st = await step(6, 0, [VK_F1]); // back to Original for deterministic battle run

      // 8. Set 4x XP & Meseta multipliers, exit Camineet walled zone via Chunk 3 (y=5..7) gate onto open grass (avoiding forest/Owl Bear), and fight a real battle
      proc.stdin.write('SET_MULT 4 4\n');
      await waitForPrefix('QA_ACK|SET_MULT|');
      // NOTE: no RAM injection here. The multiplier must be validated on REAL progression from 0 EXP.
      const xp0 = st.alisXp;
      const lv0 = st.alisLv;
      const m0 = st.mesetas;
      let sawBattle = false;
      st = await step(144, INPUT_DOWN);
      st = await step(48, INPUT_RIGHT);
      for (let i = 0; i < 60; i++) {
        st = await step(16, (i % 2 === 0) ? INPUT_UP : INPUT_DOWN);
        if (st.gameMode !== 0x08 && st.gameMode !== 0x09) {
          sawBattle = true;
          st = await step(90, 0, [], '12_palma_battle.png');
          break;
        }
      }
      if (sawBattle) {
        // Also verify 16:9 widescreen in battle has zero 6-6-6 or map tile garbage
        const b16 = await step(3, 0, [VK_F9], '12b_palma_battle_16x9.png');
        const qBat = inspect16x9BattleMargins(b16.screenshot);
        record('battle_16x9_clean', qBat.brightArtifacts === 0, b16, `brightArtifacts=${qBat.brightArtifacts}`);
        await step(3, 0, [VK_F9]); // back to 4:3
        // Verify Battle HUD & backdrop in PS2 style (royal-blue window, crisp white text, zero yellow border leaks)
        const bPs2 = await step(6, 0, [VK_F3], '12c_palma_battle_ps2.png');
        const qBatPs2 = inspectUiHudClean(bPs2.screenshot);
        record('battle_ps2_hud_clean', qBatPs2.whiteTextPx >= 80 && qBatPs2.royalBlueBgPx >= 200 && qBatPs2.yellowBorderLeakPx === 0, bPs2, `whiteUi=${qBatPs2.whiteTextPx} royalBlue=${qBatPs2.royalBlueBgPx} yellowLeak=${qBatPs2.yellowBorderLeakPx}`);
        await step(3, 0, [VK_F1]); // back to Original
        // Stop right when XP changes so we capture the actual victory XP dialog BEFORE dismissing to the chest
        for (let i = 0; i < 240 && st.alisXp === xp0 && st.alisHp > 0; i++) {
          st = await step(4, INPUT_B);
          st = await step(10, 0);
        }
        const vic = await step(1, 0, [], '12d_ps1_victory_msg.png'); // victory XP dialog moment (inspect visually)
        const xpDelta = vic.alisXp - xp0;
        // Continue to open the post-battle treasure chest (Meseta reward)
        for (let i = 0; i < 80 && st.mesetas === m0 && st.alisHp > 0; i++) {
          st = await step(4, INPUT_B);
          st = await step(10, 0);
        }
        st = await step(45, 0, [], '13_after_battle.png');
        const mesetaDelta = st.mesetas - m0;
        const ps1MsgMatches = vic.ps1MsgNum === xpDelta && vic.lastScaledXpValue === xpDelta;
        record('battle_4x_rewards', xpDelta >= 4 && xpDelta % 4 === 0 && ps1MsgMatches && mesetaDelta >= 4, st, `xp:${xp0}->${st.alisXp} (+${xpDelta} msg=${vic.ps1MsgNum} hook=${vic.lastScaledXpValue}) meseta:${m0}->${st.mesetas} (+${mesetaDelta})`);
        // Invariant seen in the player's bug report: EXP >= 20 with Level 1 ("ALIS PRECISA DE 65532 PTS")
        record('ps1_battle1_level_consistent',
          !(st.alisXp >= 20 && st.alisLv < 2) && st.alisXp < 5000 && vic.alisXp === st.alisXp,
          st, `lv:${lv0}->${st.alisLv} xp=${st.alisXp} xpAtVictory=${vic.alisXp}`);

        // Dismiss only the victory/reward text and stop as soon as the player is back in the overworld.
        // Entering the native PS1 menu here corrupts the progression scenario and can drive it into Save/Name UI.
        for (let w = 0; w < 8 && st.gameMode !== 0x08 && st.gameMode !== 0x09; w++) {
          st = await step(15, INPUT_B);
          st = await step(30, 0);
        }
        // REAL multi-battle progression at 4x from 0 EXP (no RAM injection of XP):
        // stop attacking on XP change, then dismiss only enough text to return to overworld.
        const prog = [{ battle: 1, xp: st.alisXp, lv: st.alisLv }];
        let progBad = '';
        const checkProg = (n) => {
          const last = prog[prog.length - 2] || { xp: 0, lv: 1 };
          const cur = prog[prog.length - 1];
          if (cur.xp >= 20 && cur.lv < 2) progBad ||= `battle${n}: xp=${cur.xp} but level=${cur.lv}`;
          if (cur.xp > 20000) progBad ||= `battle${n}: xp overflow ${cur.xp}`;
          if (cur.lv < last.lv) progBad ||= `battle${n}: level decreased ${last.lv}->${cur.lv}`;
          if (cur.xp < last.xp) progBad ||= `battle${n}: xp decreased ${last.xp}->${cur.xp}`;
        };
        checkProg(1);
        for (let b = 2; b <= 8 && !progBad && st.alisLv < 2; b++) {
          if (st.gameMode !== 0x08 && st.gameMode !== 0x09) {
            progBad ||= `battle${b}: not back in overworld (mode=0x${st.gameMode.toString(16)})`;
            break;
          }
          // survival aid only (HP, never XP): refill Alis HP to max so the grind can continue
          proc.stdin.write(`POKE C401 ${st.alisMaxHp.toString(16)}\n`);
          await waitForPrefix('QA_ACK|POKE|');
          let found = false;
          for (let i = 0; i < 80; i++) {
            st = await step(16, (i % 2 === 0) ? INPUT_UP : INPUT_DOWN);
            if (st.gameMode !== 0x08 && st.gameMode !== 0x09) { found = true; break; }
          }
          if (!found) break;
          const battleXpBefore = st.alisXp;
          let rewarded = false;
          const shot = `14_ps1_prog_battle${b}.png`;
          for (let k = 0; k < 400; k++) {
            st = await step(4, INPUT_B);
            st = await step(10, 0, [], k === 40 ? shot : '-');
            if (st.alisXp > battleXpBefore) {
              rewarded = true;
              break;
            }
            if (st.alisHp <= 0) break;
          }
          if (!rewarded) {
            progBad ||= `battle${b}: no XP award (xp=${battleXpBefore}->${st.alisXp}, hp=${st.alisHp})`;
            break;
          }
          st = await step(45, 0, [], `15_ps1_prog_after${b}.png`);
          for (let w = 0; w < 8 && st.gameMode !== 0x08 && st.gameMode !== 0x09; w++) {
            st = await step(15, INPUT_B);
            st = await step(30, 0);
          }
          prog.push({ battle: b, xp: st.alisXp, lv: st.alisLv });
          checkProg(b);
        }
        record('ps1_multi_battle_progression_4x',
          !progBad && prog.length >= 2 && prog[prog.length - 1].lv >= 2,
          st, `${progBad || 'ok'} | ${prog.map((p) => `b${p.battle}:xp${p.xp}/Lv${p.lv}`).join(' ')}`);

        // Keep the native COND/MAGC visual baseline separate from progression. It is sampled only
        // after all XP/level checks, so an open menu/save screen cannot masquerade as a battle test.
        if (!progBad && st.alisHp > 0 && (st.gameMode === 0x08 || st.gameMode === 0x09)) {
          await step(15, 0, [VK_F3]);
          await step(10, INPUT_A);
          let menuPs2 = await step(90, 0, [], '10c_menu_ps2.png');
          let qMenu = inspectUiHudClean(menuPs2.screenshot);
          if (qMenu.whiteTextPx < 80) {
            await step(10, INPUT_B);
            menuPs2 = await step(90, 0, [], '10c_menu_ps2.png');
            qMenu = inspectUiHudClean(menuPs2.screenshot);
          }
          record('menu_ps2_hud_clean', qMenu.whiteTextPx >= 80 && qMenu.royalBlueBgPx >= 200 && qMenu.yellowBorderLeakPx === 0, menuPs2, `whiteUi=${qMenu.whiteTextPx} royalBlue=${qMenu.royalBlueBgPx} yellowLeak=${qMenu.yellowBorderLeakPx}`);
        } else {
          record('menu_ps2_hud_clean', false, st, `progression state invalid; mode=0x${st.gameMode.toString(16)} hp=${st.alisHp}`);
        }
      } else {
        record('battle_4x_rewards', false, st, 'no_random_encounter_on_open_grass');
      }
    } else {
      record('palma_overworld_4x3', false, st, `mode=0x${st.gameMode.toString(16)} inTown=${st.inTown} scroll=(${st.scrollX},${st.scrollY})`);
    }

    // 10. Phantasy Star II (Mega Drive Static Recomp + All Non-Style Options + Real Paseo Walk + Overworld + Full 4x Battle)
    proc.stdin.write('SET_ASPECT 0\n');
    await waitForPrefix('QA_ACK|SET_ASPECT|');
    proc.stdin.write('SET_FILTERS 0 0\n');
    await waitForPrefix('QA_ACK|SET_FILTERS|');
    proc.stdin.write('SET_MAPS 1\n');
    await waitForPrefix('QA_ACK|SET_MAPS|');
    proc.stdin.write('SET_MULT 4 4\n');
    await waitForPrefix('QA_ACK|SET_MULT|');
    proc.stdin.write('LAUNCH_GAME ps2\n');
    await waitForPrefix('QA_ACK|LAUNCH_GAME|');

    const tapMd = async (mask) => { await step(10, mask); await step(14, 0); };

    st = await step(520, 0, [], '20_ps2_intro_4x3.png');
    const qPs2Intro = inspectMdFrame(st.screenshot, false);
    record('ps2_boot_and_audio',
      st.activeGame === 'PS2' && st.frameW === 320 && st.frameH === 224 && st.audioMaxPcm > 0 && qPs2Intro.gameNonBlack > 1500 && qPs2Intro.hudNonBlack > 1500,
      st, `game=${st.activeGame} ${st.frameW}x${st.frameH} pcm=${st.audioMaxPcm} gamePx=${qPs2Intro.gameNonBlack} hudPx=${qPs2Intro.hudNonBlack}`);

    // Press Mega Drive START (must NOT be hijacked by App Pause Menu!) -> New Game -> Name Entry (A -> FIM) -> Paseo
    st = await step(12, INPUT_START);
    st = await step(120, 0, [], '21_ps2_start_4x3.png');
    const qPs2Start = inspectMdFrame(st.screenshot, false);
    record('ps2_start_and_data_check',
      st.screen === 'PlayingGame' && st.activeGame === 'PS2' && qPs2Start.gameNonBlack > 500,
      st, `screen=${st.screen} pcm=${st.audioMaxPcm} gamePx=${qPs2Start.gameNonBlack}`);

    await tapMd(INPUT_C); await step(90, 0);
    await tapMd(INPUT_C); await step(90, 0);
    await tapMd(INPUT_C); await step(120, 0);
    await tapMd(INPUT_C);
    await tapMd(INPUT_DOWN); await tapMd(INPUT_DOWN); await tapMd(INPUT_DOWN);
    await tapMd(INPUT_RIGHT); await tapMd(INPUT_RIGHT);
    await tapMd(INPUT_C);
    await step(120, 0);
    for (let i = 0; i < 75; i++) { await step(8, INPUT_C); await step(22, 0); }
    st = await step(10, 0, [], '23_ps2_paseo.png');
    const ps2M0 = st.mesetas;
    const ps2Xp0 = st.alisXp;
    record('ps2_paseo_start_4x_guard',
      ps2M0 === 200 && ps2Xp0 === 0,
      st, `meseta=${ps2M0} xp=${ps2Xp0}`);

    // Walk into Rolf's house (Nei joins!) -> exit Paseo East Gate to Motavia Overworld -> real 4x battle to FULL victory!
    await step(70, INPUT_LEFT);
    await step(100, INPUT_DOWN);
    for (let i = 0; i < 24; i++) { await step(8, INPUT_C); await step(22, 0); }
    for (let i = 0; i < 6; i++) { await step(8, INPUT_B); await step(15, 0); }
    await step(260, INPUT_DOWN);
    await step(80, INPUT_LEFT);
    await step(60, INPUT_DOWN);
    await step(140, INPUT_LEFT);
    await step(220, INPUT_DOWN);
    await step(200, INPUT_RIGHT);
    await step(140, INPUT_UP);
    await step(420, INPUT_RIGHT);
    await step(72, INPUT_UP);
    await step(140, INPUT_RIGHT);
    st = await step(30, 0, [], '24_ps2_overworld.png');
    for (let i = 0; i < 60; i++) {
      await step(22, (i % 2 === 0) ? INPUT_LEFT : INPUT_RIGHT);
    }
    await step(10, 0, [], '25_ps2_battle.png');
    // Stop right when XP changes so we capture PS2's victory XP dialog ($DE6A) BEFORE Meseta overwrites it
    for (let k = 0; k < 160 && st.alisXp === ps2Xp0; k++) {
      await step(8, INPUT_C);
      await step(20, 0);
      st = await step(4, 0);
    }
    const ps2XpMsg = await step(20, 0, [], '25b_ps2_victory_xp_msg.png');
    const ps2Dx = ps2XpMsg.alisXp - ps2Xp0;
    // Now advance through the Meseta reward and Level-Up dialogs
    for (let k = 0; k < 80 && st.mesetas === ps2M0; k++) {
      await step(8, INPUT_C);
      await step(20, 0);
      st = await step(4, 0);
    }
    st = await step(45, 0, [], '26_ps2_after_battle.png');
    const ps2Dm = st.mesetas - ps2M0;
    // Dismiss Meseta dialog so PS2 runs its native Level-Up routine (Nei levels up Lv1 -> Lv2 at >=10 EXP!)
    for (let k = 0; k < 25 && (st.partyLevels?.[1] ?? 1) < 2; k++) {
      await step(8, INPUT_C);
      await step(24, 0);
      st = await step(4, 0);
    }
    const ps2LvUp = await step(30, 0, [], '26b_ps2_levelup.png');
    const ps2MsgMatches = ps2XpMsg.ps2MsgNum === ps2Dx && ps2XpMsg.lastScaledXpValue === ps2Dx;
    const ps2NeiLv = ps2LvUp.partyLevels?.[1] ?? 1;
    record('ps2_real_battle_4x_rewards',
      ps2Dx >= 12 && ps2Dx % 4 === 0 && ps2MsgMatches && ps2Dm >= 20 && ps2NeiLv >= 2,
      ps2LvUp, `xp:${ps2Xp0}->${ps2LvUp.alisXp} (+${ps2Dx} msg=${ps2XpMsg.ps2MsgNum} hook=${ps2XpMsg.lastScaledXpValue}) meseta:${ps2M0}->${ps2LvUp.mesetas} (+${ps2Dm}) neiLv=${ps2NeiLv}`);

    // Test 16:9 Widescreen + Scanlines + Sharpen + Show Maps on Motavia Overworld (PS2)
    proc.stdin.write('SET_ASPECT 1\n');
    await waitForPrefix('QA_ACK|SET_ASPECT|');
    proc.stdin.write('SET_FILTERS 2 1\n');
    await waitForPrefix('QA_ACK|SET_FILTERS|');
    st = await step(30, 0, [], '22_ps2_16x9_crt.png');
    const qPs2Wide = inspectMdFrame(st.screenshot, true);
    record('ps2_options_16x9_crt_maps',
      st.aspect16x9 === true && st.frameW === 398 && st.frameH === 224 && qPs2Wide.gameNonBlack > 500,
      st, `wide=${st.frameW}x${st.frameH} gamePx=${qPs2Wide.gameNonBlack}`);

    // Back to 4:3 clean -> Test PS2 Pause Menu & Save Slot 1 Overwrite Prompt
    proc.stdin.write('SET_ASPECT 0\n');
    await waitForPrefix('QA_ACK|SET_ASPECT|');
    proc.stdin.write('SET_FILTERS 0 0\n');
    await waitForPrefix('QA_ACK|SET_FILTERS|');
    st = await step(3, 0, [VK_ESCAPE]); // PauseMenu
    st = await step(2, 0, [VK_DOWN]);   // Salvar Jogo
    st = await step(3, 0, [VK_RETURN]); // SaveSlotMenu
    st = await step(3, 0, [VK_RETURN]); // Save PS2 Slot 1
    st = await step(3, 0, [VK_RETURN]); // Re-open SaveSlotMenu
    st = await step(3, 0, [VK_RETURN]); // ConfirmOverwriteSave
    record('ps2_pause_and_save_slot', st.screen === 'ConfirmOverwriteSave', st, `screen=${st.screen}`);

    // 11. Phantasy Star IV (Mega Drive Static Recomp + All Non-Style Options + Piata Academy + Hahn Join + Basement Full 4x Battle)
    proc.stdin.write('LAUNCH_GAME ps4\n');
    await waitForPrefix('QA_ACK|LAUNCH_GAME|');

    st = await step(420, 0, [], '30_ps4_intro_4x3.png');
    const qPs4Intro = inspectMdFrame(st.screenshot, false);
    record('ps4_boot_intro_and_audio',
      st.activeGame === 'PS4' && st.frameW === 320 && st.frameH === 224 && st.audioMaxPcm > 0 && qPs4Intro.gameNonBlack > 1500 && qPs4Intro.hudNonBlack > 1500,
      st, `game=${st.activeGame} ${st.frameW}x${st.frameH} pcm=${st.audioMaxPcm} gamePx=${qPs4Intro.gameNonBlack} hudPx=${qPs4Intro.hudNonBlack}`);

    // Press Mega Drive START -> Title Screen -> New Game -> Piata Academy
    st = await step(12, INPUT_START);
    st = await step(120, 0, [], '31_ps4_title_4x3.png');
    const qPs4Title = inspectMdFrame(st.screenshot, false);
    st = await step(12, INPUT_START);
    st = await step(90, 0);
    st = await step(12, INPUT_C);
    st = await step(90, 0, [], '32_ps4_newgame_4x3.png');
    const qPs4New = inspectMdFrame(st.screenshot, false);
    record('ps4_title_and_new_game',
      st.screen === 'PlayingGame' && st.activeGame === 'PS4' && qPs4Title.gameNonBlack > 5000 && qPs4New.gameNonBlack > 500,
      st, `titlePx=${qPs4Title.gameNonBlack} newGamePx=${qPs4New.gameNonBlack} pcm=${st.audioMaxPcm}`);

    for (let i = 0; i < 50; i++) { await step(8, INPUT_C); await step(35, 0); }
    await step(90, INPUT_DOWN); await step(35, INPUT_RIGHT); await step(200, INPUT_DOWN);
    for (let i = 0; i < 105; i++) { await step(8, INPUT_C); await step(25, 0); }
    for (let i = 0; i < 6; i++) { await step(8, INPUT_B); await step(15, 0); }
    await step(20, INPUT_DOWN); await step(180, INPUT_LEFT); await step(35, INPUT_UP); await step(40, INPUT_LEFT);
    for (let i = 0; i < 10; i++) { await step(8, INPUT_C); await step(25, 0); }
    st = await step(10, 0, [], '34_ps4_piata.png');
    record('ps4_piata_start_4x_guard',
      st.mesetas === 500 && st.alisXp === 2457,
      st, `meseta=${st.mesetas} alysXp=${st.alisXp}`);

    // Test 16:9 Widescreen + Scanlines + Sharpen + Show Maps in Piata Academy
    proc.stdin.write('SET_ASPECT 1\n');
    await waitForPrefix('QA_ACK|SET_ASPECT|');
    proc.stdin.write('SET_FILTERS 2 1\n');
    await waitForPrefix('QA_ACK|SET_FILTERS|');
    st = await step(30, 0, [], '33_ps4_16x9_crt.png');
    const qPs4Wide = inspectMdFrame(st.screenshot, true);
    record('ps4_options_16x9_crt_maps',
      st.aspect16x9 === true && st.frameW === 398 && st.frameH === 224 && qPs4Wide.gameNonBlack > 500,
      st, `wide=${st.frameW}x${st.frameH} gamePx=${qPs4Wide.gameNonBlack}`);

    // Back to 4:3 clean -> Test PS4 Pause Menu & Save Slot 1 Overwrite Prompt
    proc.stdin.write('SET_ASPECT 0\n');
    await waitForPrefix('QA_ACK|SET_ASPECT|');
    proc.stdin.write('SET_FILTERS 0 0\n');
    await waitForPrefix('QA_ACK|SET_FILTERS|');
    st = await step(3, 0, [VK_ESCAPE]); // PauseMenu
    st = await step(2, 0, [VK_DOWN]);   // Salvar Jogo
    st = await step(3, 0, [VK_RETURN]); // SaveSlotMenu
    st = await step(3, 0, [VK_RETURN]); // Save PS4 Slot 1
    st = await step(3, 0, [VK_RETURN]); // Re-open SaveSlotMenu
    st = await step(3, 0, [VK_RETURN]); // ConfirmOverwriteSave
    record('ps4_pause_and_save_slot', st.screen === 'ConfirmOverwriteSave', st, `screen=${st.screen}`);
    await step(2, 0, [VK_ESCAPE]);
    await step(2, 0, [VK_ESCAPE]);
    await step(2, 0, [VK_ESCAPE]);

    // Principal's Office -> Academy 1F -> Recruit Hahn (3-member party!) -> Enter Academy Basement -> Real 4x Battle to FULL Victory!
    await step(48, INPUT_LEFT);
    await step(200, INPUT_UP);
    await step(8, INPUT_C); await step(30, 0);
    for (let i = 0; i < 105; i++) { await step(8, INPUT_B); await step(22, 0); }
    await step(140, INPUT_DOWN);
    for (let i = 0; i < 40; i++) { await step(8, INPUT_B); await step(22, 0); }
    await step(40, INPUT_DOWN);
    await step(120, INPUT_LEFT);
    await step(60, INPUT_DOWN);
    await step(60, INPUT_LEFT);
    await step(20, 0);
    await step(30, INPUT_UP);
    await step(140, INPUT_RIGHT);
    await step(16, INPUT_RIGHT);
    await step(140, INPUT_UP);
    await step(24, INPUT_LEFT);
    await step(120, INPUT_UP);
    await step(16, INPUT_LEFT);
    await step(10, INPUT_UP);
    st = await step(4, 0);
    for (let i = 0; i < 160 && st.mesetas === 500; i++) {
      await step(8, INPUT_C); await step(22, 0);
      st = await step(4, 0);
    }
    for (let i = 0; i < 18; i++) { await step(8, INPUT_B); await step(18, 0); }
    await step(80, INPUT_UP);
    await step(120, INPUT_RIGHT);
    await step(25, INPUT_UP);
    st = await step(30, 0, [], '35_ps4_basement.png');
    const ps4M0 = st.mesetas;
    const ps4Xp0 = st.alisXp;
    await step(60, INPUT_DOWN);
    for (let i = 0; i < 80; i++) {
      await step(22, (i % 2 === 0) ? INPUT_LEFT : INPUT_RIGHT);
    }
    await step(10, 0, [], '36_ps4_battle.png');
    for (let k = 0; k < 240 && (st.alisXp === ps4Xp0 || st.mesetas === ps4M0); k++) {
      await step(8, INPUT_C); await step(20, 0);
      st = await step(4, 0);
    }
    st = await step(45, 0, [], '37_ps4_after_battle.png');
    const ps4Dx = st.alisXp - ps4Xp0;
    const ps4Dm = st.mesetas - ps4M0;
    const ps4ChazLv = st.partyLevels?.[1] ?? 1;
    const ps4HookMatches = st.lastScaledXpValue === ps4Dx;
    record('ps4_real_battle_4x_rewards',
      ps4Dx >= 20 && ps4Dx % 4 === 0 && ps4HookMatches && ps4Dm >= 16 && ps4ChazLv >= 2,
      st, `xp:${ps4Xp0}->${st.alisXp} (+${ps4Dx} hook=${st.lastScaledXpValue}) meseta:${ps4M0}->${st.mesetas} (+${ps4Dm}) chazLv=${ps4ChazLv}`);

    proc.stdin.write('QUIT\n');
    await new Promise((resolve) => proc.on('close', resolve));
    return { exitCode: results.some((r) => r.status !== 'PASS') ? 1 : 0, steps: results };
  } catch (err) {
    try { proc.kill(); } catch {}
    return { exitCode: 1, steps: results, error: String(err) };
  }
}

if (import.meta.url === `file:///${process.argv[1].replace(/\\/g, '/')}`) {
  const exe = path.resolve('build/windows-x64-release/PhantasyStarAlgolClassic.exe');
  runRealPlaytest(exe).then((r) => {
    console.log(JSON.stringify(r, null, 2));
    process.exit(r.exitCode);
  });
}
