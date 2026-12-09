import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { inspectRomBuffer } from '../rom_pipeline/rom_inspector.mjs';
import { ingestRomsDirectory } from '../rom_pipeline/cli.mjs';
import { generateRecompModules } from '../recomp/cli.mjs';

const MIME_TYPES = {
  '.html': 'text/html; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.js': 'application/javascript; charset=utf-8',
  '.mjs': 'application/javascript; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
};

const ALLOWED_BACKENDS = new Set(['auto', 'd3d11', 'vulkan', 'opengl']);
const ALLOWED_LANGUAGES = new Set(['pt-BR', 'en-US', 'ja-JP']);

function readJsonSafe(filePath, fallback = null) {
  if (!fs.existsSync(filePath)) return fallback;
  return JSON.parse(fs.readFileSync(filePath, 'utf8'));
}

function sendJson(res, status, data) {
  const body = JSON.stringify(data, null, 2);
  res.writeHead(status, {
    'Content-Type': 'application/json; charset=utf-8',
    'Content-Length': Buffer.byteLength(body),
  });
  res.end(body);
}

function readRequestBody(req, maxBytes = 8 * 1024 * 1024) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let total = 0;
    req.on('data', (chunk) => {
      total += chunk.length;
      if (total > maxBytes) {
        reject(new Error('Payload too large (max 8 MiB)'));
        req.destroy();
        return;
      }
      chunks.push(chunk);
    });
    req.on('end', () => resolve(Buffer.concat(chunks)));
    req.on('error', reject);
  });
}

export function createLauncherServer({
  rootDir = process.cwd(),
  romsDir = path.join(rootDir, 'roms'),
  romOutDir = path.join(rootDir, 'build', 'rom_pipeline'),
  recompOutDir = path.join(rootDir, 'build', 'generated_recomp'),
  buildConfigPath = path.join(rootDir, 'build', 'build_config.json'),
} = {}) {
  const uiDir = path.join(rootDir, 'tools', 'launcher', 'public');
  const localesDir = path.join(rootDir, 'locales');

  function getBuildConfig() {
    const saved = readJsonSafe(buildConfigPath, {});
    return {
      language: ALLOWED_LANGUAGES.has(saved?.language) ? saved.language : 'pt-BR',
      graphicsBackend: ALLOWED_BACKENDS.has(saved?.graphicsBackend) ? saved.graphicsBackend : 'auto',
    };
  }

  function getStatus() {
    const manifest = readJsonSafe(path.join(romOutDir, 'rom_manifest.json'), null);
    const recompReport = readJsonSafe(path.join(recompOutDir, 'recomp_report.json'), null);
    const rawFiles = fs.existsSync(romsDir) ? fs.readdirSync(romsDir).sort() : [];

    const slots = ['ps1', 'ps2', 'ps4'].map((id) => {
      const rom = manifest?.primary?.[id] ?? null;
      const mod = recompReport?.modules?.[id] ?? null;
      return {
        gameId: id,
        ready: Boolean(rom && mod),
        romPresent: Boolean(rom),
        recompiled: Boolean(mod),
        rom,
        recomp: mod,
      };
    });

    return {
      project: 'Phantasy Star Algol Classic',
      trilogyReady: slots.every((s) => s.ready),
      romsDirFiles: rawFiles,
      slots,
      ignoredSidecars: manifest?.ignoredSidecars ?? [],
      buildConfig: getBuildConfig(),
    };
  }

  const server = http.createServer(async (req, res) => {
    try {
      const url = new URL(req.url || '/', 'http://127.0.0.1');
      const pathname = url.pathname;

      if (req.method === 'GET' && pathname === '/api/status') {
        return sendJson(res, 200, getStatus());
      }

      if (req.method === 'GET' && pathname === '/api/locales') {
        const locales = {};
        for (const lang of ['pt-BR', 'en-US', 'ja-JP']) {
          locales[lang] = readJsonSafe(path.join(localesDir, `${lang}.json`), {});
        }
        return sendJson(res, 200, locales);
      }

      if (req.method === 'GET' && pathname === '/api/build-config') {
        return sendJson(res, 200, getBuildConfig());
      }

      if (req.method === 'POST' && pathname === '/api/build-config') {
        const raw = await readRequestBody(req);
        const incoming = JSON.parse(raw.toString('utf8'));
        const current = getBuildConfig();
        const next = {
          language: ALLOWED_LANGUAGES.has(incoming.language) ? incoming.language : current.language,
          graphicsBackend: ALLOWED_BACKENDS.has(incoming.graphicsBackend)
            ? incoming.graphicsBackend
            : current.graphicsBackend,
        };
        fs.mkdirSync(path.dirname(buildConfigPath), { recursive: true });
        fs.writeFileSync(buildConfigPath, JSON.stringify(next, null, 2), 'utf8');
        return sendJson(res, 200, { ok: true, buildConfig: next });
      }

      if (req.method === 'POST' && pathname === '/api/roms/upload') {
        const filenameHeader = req.headers['x-rom-filename'];
        const safeName = path.basename(String(filenameHeader || 'uploaded.rom')).replace(/[^a-zA-Z0-9._() -]/g, '_');
        const buf = await readRequestBody(req);
        const inspection = inspectRomBuffer(buf, safeName);

        if (inspection.kind !== 'rom') {
          return sendJson(res, 400, {
            ok: false,
            error: inspection.reason || 'Arquivo não reconhecido como ROM SMS ou Mega Drive',
            inspection,
          });
        }

        fs.mkdirSync(romsDir, { recursive: true });
        fs.writeFileSync(path.join(romsDir, safeName), buf);
        const { normalizedBuffer, ...meta } = inspection;
        return sendJson(res, 200, { ok: true, savedAs: safeName, inspection: meta });
      }

      if (req.method === 'POST' && pathname === '/api/rebuild') {
        const cfg = getBuildConfig();
        const logs = [];
        const t0 = Date.now();
        logs.push(`[Config] Idioma: ${cfg.language} | API Gráfica alvo: ${cfg.graphicsBackend.toUpperCase()}`);
        logs.push('[1/2] Executando pipeline de ingestão e deinterleave de ROMs...');
        const { manifest, manifestPath } = ingestRomsDirectory(romsDir, romOutDir);
        logs.push(
          `[1/2] Manifesto gerado em ${path.relative(rootDir, manifestPath).replace(/\\/g, '/')} (Trilogia pronta: ${
            manifest.trilogyReady ? 'SIM' : 'NÃO'
          })`
        );

        logs.push('[2/2] Executando recompilação estática Fase 1 (Z80 & M68K CFG + C++20 Codegen)...');
        const { report, reportPath } = generateRecompModules(manifestPath, recompOutDir);
        for (const [id, mod] of Object.entries(report.modules)) {
          logs.push(
            `      • ${id.toUpperCase()} (${mod.cpu.toUpperCase()}): ${mod.blockCount} blocos, ${mod.instructionCount} instruções, ${mod.callTargetCount} chamadas -> ${mod.headerFile}`
          );
        }
        logs.push(`[OK] Rebuild concluído em ${Date.now() - t0}ms (${path.relative(rootDir, reportPath).replace(/\\/g, '/')}).`);

        return sendJson(res, 200, {
          ok: true,
          logs,
          status: getStatus(),
        });
      }

      const relPath = pathname === '/' ? 'index.html' : pathname.replace(/^\/+/, '');
      const fullPath = path.join(uiDir, relPath);
      if (fullPath.startsWith(uiDir) && fs.existsSync(fullPath) && fs.statSync(fullPath).isFile()) {
        const ext = path.extname(fullPath);
        res.writeHead(200, { 'Content-Type': MIME_TYPES[ext] || 'application/octet-stream' });
        fs.createReadStream(fullPath).pipe(res);
        return;
      }

      sendJson(res, 404, { error: 'Not Found' });
    } catch (err) {
      sendJson(res, 500, { ok: false, error: err.message });
    }
  });

  return server;
}

if (process.argv[1] && import.meta.url.endsWith(path.basename(process.argv[1]))) {
  const port = Number(process.env.PORT || 4173);
  const server = createLauncherServer();
  server.listen(port, '127.0.0.1', () => {
    console.log(`[Algol Builder] Interface disponível em http://127.0.0.1:${port}`);
    console.log('[Algol Builder] Pressione Ctrl+C para encerrar.');
  });
}
