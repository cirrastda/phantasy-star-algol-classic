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
    // 1. Splash -> MainMenu
    let st = await step(15, 0, [], '01_splash.png');
    record('splash_screen', st.screen === 'SplashScreen' && !!st.screenshot, st, `screen=${st.screen}`);

    st = await step(3, 0, [VK_RETURN], '02_main_menu.png');
    record('main_menu', st.screen === 'MainMenu' && !!st.screenshot, st, `screen=${st.screen} cursor=${st.cursor}`);

    // 2. Navigate dynamically to Options (cursor == 4)
    for (let i = 0; i < 6 && st.cursor !== 4; i++) {
      st = await step(2, 0, [VK_DOWN]);
    }
    st = await step(3, 0, [VK_RETURN], '03_options_menu.png');
    record('options_menu', st.screen === 'OptionsMenu' && !!st.screenshot, st, `screen=${st.screen}`);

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
      st.gameMode >= 0x08 && st.area === 'Camineet' && st.alisHp === 16 && st.overworldX === 82 && st.overworldY === 44 && st.audioMaxPcm > 0,
      st,
      `mode=0x${st.gameMode.toString(16)} area=${st.area} pos=(${st.overworldX},${st.overworldY}) hp=${st.alisHp}/${st.alisMaxHp} meseta=${st.mesetas} pcm=${st.audioMaxPcm}`
    );

    // 5. Switch ALL Graphic Styles (PS1, PS2, PS4, Gen:1, Gen:2, Classic HD-2D) & validate pixel-level rendering!
    const origShot = st.screenshot;
    st = await step(6, 0, [VK_F2], '05a_camineet_ps1.png');
    record('style_ps1', st.style === 1 && !!st.screenshot, st, `style=${st.style}`);

    st = await step(6, 0, [VK_F3], '05b_camineet_ps2.png');
    const qPs2 = inspectStyleFrame(st.screenshot, origShot);
    record('style_ps2', st.style === 2 && qPs2.diffPct > 20 && qPs2.streetBlueLeak === 0 && qPs2.neonPct < 1.0 && qPs2.treeShadowPx >= 40 && qPs2.rawWhiteWallPx < 10, st, `style=${st.style} diff=${qPs2.diffPct}% neon=${qPs2.neonPct}% streetLeak=${qPs2.streetBlueLeak} treeShad=${qPs2.treeShadowPx} rawWall=${qPs2.rawWhiteWallPx}`);

    st = await step(6, 0, [VK_F4], '05c_camineet_ps4.png');
    const qPs4 = inspectStyleFrame(st.screenshot, origShot);
    record('style_ps4', st.style === 3 && qPs4.diffPct > 20 && qPs4.streetBlueLeak === 0 && qPs4.neonPct < 1.0 && qPs4.treeShadowPx >= 40 && qPs4.rawWhiteWallPx < 10, st, `style=${st.style} diff=${qPs4.diffPct}% neon=${qPs4.neonPct}% streetLeak=${qPs4.streetBlueLeak} treeShad=${qPs4.treeShadowPx} rawWall=${qPs4.rawWhiteWallPx}`);

    st = await step(6, 0, [VK_F5], '05_camineet_gen1.png');
    const qGen1 = inspectStyleFrame(st.screenshot, origShot);
    record('style_ps1_remake_gen1', st.style === 4 && qGen1.diffPct > 20 && qGen1.streetBlueLeak === 0 && qGen1.neonPct < 1.0 && qGen1.treeShadowPx >= 40 && qGen1.rawWhiteWallPx < 10, st, `style=${st.style} diff=${qGen1.diffPct}% neon=${qGen1.neonPct}% streetLeak=${qGen1.streetBlueLeak} treeShad=${qGen1.treeShadowPx} rawWall=${qGen1.rawWhiteWallPx}`);

    st = await step(6, 0, [VK_F6], '05d_camineet_gen2.png');
    const qGen2 = inspectStyleFrame(st.screenshot, origShot);
    record('style_ps2_remake_gen2', st.style === 5 && qGen2.diffPct > 20 && qGen2.streetBlueLeak === 0 && qGen2.neonPct < 1.0 && qGen2.treeShadowPx >= 40 && qGen2.rawWhiteWallPx < 10, st, `style=${st.style} diff=${qGen2.diffPct}% neon=${qGen2.neonPct}% streetLeak=${qGen2.streetBlueLeak} treeShad=${qGen2.treeShadowPx} rawWall=${qGen2.rawWhiteWallPx}`);

    st = await step(6, 0, [VK_F11], '06_camineet_classic_hd2d.png');
    const qCls = inspectStyleFrame(st.screenshot, origShot);
    record('style_classic_hd2d', st.style === 6 && qCls.diffPct > 20 && qCls.streetBlueLeak === 0 && qCls.neonPct < 1.0 && qCls.treeShadowPx >= 40 && qCls.rawWhiteWallPx < 10, st, `style=${st.style} diff=${qCls.diffPct}% neon=${qCls.neonPct}% streetLeak=${qCls.streetBlueLeak} treeShad=${qCls.treeShadowPx} rawWall=${qCls.rawWhiteWallPx}`);

    st = await step(6, 0, [VK_F9], '07_camineet_16x9_classic.png');
    record('widescreen_16x9_camineet', st.aspect16x9 === true && !!st.screenshot, st, `aspect16x9=${st.aspect16x9}`);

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
      record('palma_overworld_4x3', true, st, `planet=${st.planet} mode=0x${st.gameMode.toString(16)} pos=(${st.overworldX},${st.overworldY})`);

      // 16:9 Widescreen in Palma Overworld
      st = await step(6, 0, [VK_F9], '11_palma_overworld_16x9.png');
      record('palma_overworld_16x9', st.aspect16x9 === true && !st.inTown, st, `aspect16x9=${st.aspect16x9}`);
      st = await step(3, 0, [VK_F9]); // back to 4:3

      // 8. Set 4x XP & Meseta multipliers, exit Camineet walled zone via Chunk 3 (y=5..7) gate onto open grass (avoiding forest/Owl Bear), and fight a real battle
      proc.stdin.write('SET_MULT 4 4\n');
      await waitForPrefix('QA_ACK|SET_MULT|');
      const xp0 = st.alisXp;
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
        for (let i = 0; i < 240 && (st.alisXp === xp0 || st.mesetas === m0) && st.alisHp > 0; i++) {
          st = await step(4, INPUT_B);
          st = await step(10, 0);
        }
        st = await step(45, 0, [], '13_after_battle.png');
        const xpDelta = st.alisXp - xp0;
        const mesetaDelta = st.mesetas - m0;
        record('battle_4x_rewards', xpDelta >= 4 && mesetaDelta >= 4, st, `xp:${xp0}->${st.alisXp} (+${xpDelta}) meseta:${m0}->${st.mesetas} (+${mesetaDelta})`);
      } else {
        record('battle_4x_rewards', false, st, 'no_random_encounter_on_open_grass');
      }
    } else {
      record('palma_overworld_4x3', false, st, `mode=0x${st.gameMode.toString(16)} inTown=${st.inTown} scroll=(${st.scrollX},${st.scrollY})`);
    }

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
