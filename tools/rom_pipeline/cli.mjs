import fs from 'node:fs';
import path from 'node:path';
import { inspectRomBuffer } from './rom_inspector.mjs';

function parseArgs(argv) {
  const args = { romsDir: 'roms', outDir: 'build/rom_pipeline' };
  for (let i = 2; i < argv.length; i++) {
    if (argv[i] === '--roms-dir' && argv[i + 1]) args.romsDir = argv[++i];
    else if (argv[i] === '--out-dir' && argv[i + 1]) args.outDir = argv[++i];
  }
  return args;
}

export function ingestRomsDirectory(romsDir, outDir) {
  if (!fs.existsSync(romsDir)) {
    throw new Error(`ROMs directory not found: ${romsDir}`);
  }

  const normalizedDir = path.join(outDir, 'normalized_roms');
  fs.mkdirSync(normalizedDir, { recursive: true });

  const entries = fs.readdirSync(romsDir).sort();
  const discovered = [];
  const ignored = [];
  const unrecognized = [];
  const primaryByGame = { ps1: null, ps2: null, ps4: null };

  for (const name of entries) {
    const fullPath = path.join(romsDir, name);
    if (!fs.statSync(fullPath).isFile()) continue;

    const buf = fs.readFileSync(fullPath);
    const info = inspectRomBuffer(buf, name);

    if (info.kind === 'ignored_sidecar') {
      ignored.push(info);
      continue;
    }
    if (info.kind !== 'rom') {
      unrecognized.push(info);
      continue;
    }

    const { normalizedBuffer, ...metadata } = info;
    const baseSafe = `${metadata.gameId}_${metadata.languageHint.toLowerCase().replace(/[^a-z0-9]/g, '_')}.${metadata.normalizedFormat}`;
    const outPath = path.join(normalizedDir, baseSafe);
    fs.writeFileSync(outPath, normalizedBuffer);

    const record = {
      ...metadata,
      normalizedPath: path.relative(process.cwd(), outPath).replace(/\\/g, '/'),
    };
    discovered.push(record);

    if (metadata.gameId in primaryByGame) {
      // Prefer pt-BR or first found as primary slot, keeping all variants listed in `roms`
      if (!primaryByGame[metadata.gameId] || metadata.languageHint === 'pt-BR') {
        primaryByGame[metadata.gameId] = record;
      }
    }
  }

  const manifest = {
    schemaVersion: 1,
    project: 'Phantasy Star Algol Classic',
    generatedAt: new Date().toISOString(),
    trilogyReady: Boolean(primaryByGame.ps1 && primaryByGame.ps2 && primaryByGame.ps4),
    primary: primaryByGame,
    roms: discovered,
    ignoredSidecars: ignored,
    unrecognized,
  };

  const manifestPath = path.join(outDir, 'rom_manifest.json');
  fs.writeFileSync(manifestPath, JSON.stringify(manifest, null, 2), 'utf8');
  return { manifest, manifestPath };
}

if (process.argv[1] && import.meta.url.endsWith(path.basename(process.argv[1]))) {
  const { romsDir, outDir } = parseArgs(process.argv);
  const { manifest, manifestPath } = ingestRomsDirectory(romsDir, outDir);
  console.log(`[ROM Pipeline] Manifest written to ${manifestPath}`);
  console.log(`[ROM Pipeline] Trilogy Ready (PS1 + PS2 + PS4): ${manifest.trilogyReady ? 'YES' : 'NO'}`);
  for (const id of ['ps1', 'ps2', 'ps4']) {
    const p = manifest.primary[id];
    if (p) {
      console.log(
        `  - ${id.toUpperCase()}: ${p.title} (${p.platform}/${p.cpu}, ${p.sourceFormat}->${p.normalizedFormat}, deinterleaved=${p.deinterleaved}, lang=${p.languageHint}) -> ${p.normalizedPath}`
      );
    } else {
      console.log(`  - ${id.toUpperCase()}: MISSING`);
    }
  }
  if (manifest.ignoredSidecars.length > 0) {
    console.log(`  - Ignored sidecars: ${manifest.ignoredSidecars.map((s) => s.filename).join(', ')}`);
  }
}
