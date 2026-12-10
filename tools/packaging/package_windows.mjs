import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';

const FORBIDDEN_ROM_EXTENSIONS = new Set(['.sms', '.smd', '.bin', '.gen', '.gsv', '.srm']);

function copyDirClean(srcDir, dstDir, shippedFiles, rootOut) {
  fs.mkdirSync(dstDir, { recursive: true });
  for (const entry of fs.readdirSync(srcDir, { withFileTypes: true })) {
    const src = path.join(srcDir, entry.name);
    const dst = path.join(dstDir, entry.name);
    if (entry.isDirectory()) {
      copyDirClean(src, dst, shippedFiles, rootOut);
    } else if (entry.isFile()) {
      const ext = path.extname(entry.name).toLowerCase();
      if (FORBIDDEN_ROM_EXTENSIONS.has(ext)) {
        throw new Error(`Legal hygiene violation: attempted to package copyrighted ROM/save file '${src}'`);
      }
      const data = fs.readFileSync(src);
      fs.writeFileSync(dst, data);
      shippedFiles.push({
        path: path.relative(rootOut, dst).replace(/\\/g, '/'),
        size: data.length,
        sha256: crypto.createHash('sha256').update(data).digest('hex'),
      });
    }
  }
}

export function stageWindowsPackage({
  rootDir = process.cwd(),
  outDir = path.join(rootDir, 'build', 'dist', 'PhantasyStarAlgolClassic-win64'),
} = {}) {
  fs.rmSync(outDir, { recursive: true, force: true });
  fs.mkdirSync(outDir, { recursive: true });

  const shippedFiles = [];
  for (const folder of ['config', 'transitions', 'locales', 'shaders', 'assets']) {
    if (fs.existsSync(path.join(rootDir, folder))) {
      copyDirClean(path.join(rootDir, folder), path.join(outDir, folder), shippedFiles, outDir);
    }
  }

  // Create empty user roms/ placeholder directory with instructions (zero copyrighted bytes)
  const romsPlaceholderDir = path.join(outDir, 'roms');
  fs.mkdirSync(romsPlaceholderDir, { recursive: true });
  const romsReadme =
    'Coloque aqui suas próprias ROMs de Phantasy Star I (.sms), II (.smd/.bin) e IV (.bin/.smd).\n' +
    'Este pacote não contém ROMs nem assets protegidos por direitos autorais.\n';
  fs.writeFileSync(path.join(romsPlaceholderDir, 'PLACE_ROMS_HERE.txt'), romsReadme, 'utf8');

  // Include compiled native executable if present
  let nativeBinaryIncluded = false;
  for (const candidate of [
    path.join(rootDir, 'build', 'windows-x64-release', 'PhantasyStarAlgolClassic.exe'),
    path.join(rootDir, 'build', 'windows-x64-debug', 'PhantasyStarAlgolClassic.exe'),
  ]) {
    if (fs.existsSync(candidate)) {
      const dst = path.join(outDir, 'PhantasyStarAlgolClassic.exe');
      const data = fs.readFileSync(candidate);
      fs.writeFileSync(dst, data);
      shippedFiles.push({
        path: 'PhantasyStarAlgolClassic.exe',
        size: data.length,
        sha256: crypto.createHash('sha256').update(data).digest('hex'),
      });
      nativeBinaryIncluded = true;
      break;
    }
  }

  const manifest = {
    schemaVersion: 1,
    project: 'Phantasy Star Algol Classic',
    target: 'windows-x64',
    generatedAt: new Date().toISOString(),
    romFreeVerified: true,
    nativeBinaryIncluded,
    fileCount: shippedFiles.length,
    files: shippedFiles.sort((a, b) => a.path.localeCompare(b.path)),
  };

  const manifestPath = path.join(outDir, 'package_manifest.json');
  fs.writeFileSync(manifestPath, JSON.stringify(manifest, null, 2), 'utf8');
  return { manifest, manifestPath, outDir };
}

if (process.argv[1] && import.meta.url.endsWith(path.basename(process.argv[1]))) {
  const { manifest, outDir } = stageWindowsPackage();
  console.log(`[Packaging] Staged ROM-free Windows package at ${outDir}`);
  console.log(
    `[Packaging] Files: ${manifest.fileCount} | ROM-Free Verified: ${manifest.romFreeVerified} | Native .exe included: ${manifest.nativeBinaryIncluded}`
  );
}
