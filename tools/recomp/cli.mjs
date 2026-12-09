import fs from 'node:fs';
import path from 'node:path';
import { extractZ80Vectors, extractM68kVectors } from './vector_extractor.mjs';
import { analyzeZ80Cfg } from './z80/z80_cfg.mjs';
import { analyzeM68kCfg } from './m68k/m68k_cfg.mjs';
import { emitZ80RecompCpp, emitM68kRecompCpp } from './codegen_cpp.mjs';

function parseArgs(argv) {
  const args = {
    manifest: 'build/rom_pipeline/rom_manifest.json',
    outDir: 'build/generated_recomp',
    maxInstructions: 2000,
    maxEmittedBlocks: 64,
  };
  for (let i = 2; i < argv.length; i++) {
    if (argv[i] === '--manifest' && argv[i + 1]) args.manifest = argv[++i];
    else if (argv[i] === '--out-dir' && argv[i + 1]) args.outDir = argv[++i];
    else if (argv[i] === '--max-instructions' && argv[i + 1]) args.maxInstructions = Number(argv[++i]);
    else if (argv[i] === '--max-blocks' && argv[i + 1]) args.maxEmittedBlocks = Number(argv[++i]);
  }
  return args;
}

export function generateRecompModules(manifestPath, outDir, options = {}) {
  if (!fs.existsSync(manifestPath)) {
    throw new Error(`ROM manifest not found at ${manifestPath}. Run 'npm run rom:ingest' first.`);
  }
  const manifest = JSON.parse(fs.readFileSync(manifestPath, 'utf8'));
  fs.mkdirSync(outDir, { recursive: true });

  const report = {
    schemaVersion: 2,
    phase: 'Phase 1 — Static Recompiler (Z80 & M68K CFG + C++20 Codegen)',
    generatedAt: new Date().toISOString(),
    modules: {},
  };

  for (const gameId of ['ps1', 'ps2', 'ps4']) {
    const romMeta = manifest.primary?.[gameId];
    if (!romMeta) continue;

    const romBuf = fs.readFileSync(romMeta.normalizedPath);
    let vectorInfo;
    let cfg;
    let cppSource;

    if (romMeta.cpu === 'z80') {
      vectorInfo = extractZ80Vectors(romBuf);
      cfg = analyzeZ80Cfg(romBuf, { maxInstructions: options.maxInstructions ?? 2000 });
      cppSource = emitZ80RecompCpp(gameId, romMeta, vectorInfo, cfg, {
        maxEmittedBlocks: options.maxEmittedBlocks ?? 64,
      });
    } else {
      vectorInfo = extractM68kVectors(romBuf);
      cfg = analyzeM68kCfg(romBuf, { maxInstructions: options.maxInstructions ?? 2500 });
      cppSource = emitM68kRecompCpp(gameId, romMeta, vectorInfo, cfg, {
        maxEmittedBlocks: options.maxEmittedBlocks ?? 64,
      });
    }

    const outFile = path.join(outDir, `${gameId}_recomp_module.hpp`);
    fs.writeFileSync(outFile, cppSource, 'utf8');

    const cfgFile = path.join(outDir, `${gameId}_cfg.json`);
    fs.writeFileSync(
      cfgFile,
      JSON.stringify(
        {
          gameId,
          cpu: romMeta.cpu,
          vectors: vectorInfo.vectors,
          blockCount: cfg.blockCount,
          instructionCount: cfg.instructionCount,
          callTargetCount: cfg.callTargetCount,
          indirectSites: cfg.indirectSites ?? cfg.indirectJumpSites ?? [],
          mapperWrites: cfg.mapperWrites ?? [],
          ramVectorEntries: cfg.ramVectorEntries ?? [],
        },
        null,
        2
      ),
      'utf8'
    );

    report.modules[gameId] = {
      headerFile: path.relative(process.cwd(), outFile).replace(/\\/g, '/'),
      cfgFile: path.relative(process.cwd(), cfgFile).replace(/\\/g, '/'),
      cpu: romMeta.cpu,
      vectors: vectorInfo.vectors,
      blockCount: cfg.blockCount,
      instructionCount: cfg.instructionCount,
      callTargetCount: cfg.callTargetCount,
    };
  }

  const reportPath = path.join(outDir, 'recomp_report.json');
  fs.writeFileSync(reportPath, JSON.stringify(report, null, 2), 'utf8');
  return { report, reportPath };
}

if (process.argv[1] && import.meta.url.endsWith(path.basename(process.argv[1]))) {
  const { manifest, outDir, maxInstructions, maxEmittedBlocks } = parseArgs(process.argv);
  const { report, reportPath } = generateRecompModules(manifest, outDir, {
    maxInstructions,
    maxEmittedBlocks,
  });
  console.log(`[Static Recomp] Phase 1 report written to ${reportPath}`);
  for (const [id, mod] of Object.entries(report.modules)) {
    console.log(
      `  - ${id.toUpperCase()} (${mod.cpu}): ${mod.blockCount} blocks, ${mod.instructionCount} insns, ${mod.callTargetCount} calls -> ${mod.headerFile}`
    );
  }
}
