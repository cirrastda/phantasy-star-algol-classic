import fs from 'node:fs';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import { runRealPlaytest } from './playtest_driver.mjs';

const root = process.cwd();
const exePath = path.join(root, 'build', 'windows-x64-release', 'PhantasyStarAlgolClassic.exe');
const outDir = path.join(root, 'build', 'qa');
const shotsDir = path.join(outDir, 'screenshots');
fs.mkdirSync(shotsDir, { recursive: true });

function runCmd(cmd, args) {
  const res = spawnSync(cmd, args, { cwd: root, encoding: 'utf8', shell: process.platform === 'win32' });
  return {
    code: res.status ?? 1,
    stdout: res.stdout || '',
    stderr: res.stderr || ''
  };
}

if (!fs.existsSync(exePath)) {
  console.error(`[QA] Missing executable: ${exePath}. Build Release first (mise run cpp:build).`);
  process.exit(1);
}

console.log('[QA] 1/4 Running interactive player walkthrough (--qa-bridge) ...');
const playtestRes = await runRealPlaytest(exePath, 'build/qa/screenshots');

console.log('[QA] 2/4 Running baseline audit (PhantasyStarAlgolClassic.exe --qa-audit) ...');
const auditRes = runCmd(exePath, ['--qa-audit']);
const checks = [];
for (const line of auditRes.stdout.split(/\r?\n/)) {
  if (line.startsWith('QA_CHECK|')) {
    const [, id, status, detail] = line.split('|');
    checks.push({ id, status, detail });
  }
}

console.log('[QA] 3/4 Running CTest (windows-x64-release via MSVC helper) ...');
const ctestRes = runCmd('powershell', [
  '-ExecutionPolicy', 'Bypass',
  '-File', 'tools/scripts/run_with_msvc.ps1',
  '-Action', 'test',
  '-Mode', 'release'
]);

console.log('[QA] 4/4 Running npm test ...');
const npmRes = runCmd('npm', ['test']);

const failCount =
  playtestRes.steps.filter((s) => s.status !== 'PASS').length +
  checks.filter((c) => c.status !== 'PASS').length +
  (playtestRes.exitCode !== 0 ? 1 : 0) +
  (auditRes.code !== 0 ? 1 : 0) +
  (ctestRes.code !== 0 ? 1 : 0) +
  (npmRes.code !== 0 ? 1 : 0);

const report = {
  generatedAt: new Date().toISOString(),
  approvalState: 'AWAITING_USER_APPROVAL',
  overallStatus: failCount === 0 ? 'PASS' : 'FAIL',
  executable: exePath,
  playtestExitCode: playtestRes.exitCode,
  exeAuditExitCode: auditRes.code,
  ctestExitCode: ctestRes.code,
  npmTestExitCode: npmRes.code,
  playtestSteps: playtestRes.steps,
  baselineChecks: checks
};

const mdLines = [
  '# QA Validation Report — Phantasy Star Algol Classic',
  '',
  `- **Status Geral**: **${report.overallStatus}**`,
  `- **Aprovação**: \`${report.approvalState}\` (Aguardando aprovação explícita do usuário no chat)`,
  `- **Data**: ${report.generatedAt}`,
  '',
  '## 1. Playtest Real com Inputs & Capturas (`--qa-bridge`)',
  '',
  '| Etapa | Status | Screenshot | Detalhes |',
  '| :--- | :--- | :--- | :--- |',
  ...playtestRes.steps.map((s) => `| \`${s.step}\` | **${s.status}** | \`${s.screenshot}\` | ${s.detail} |`),
  '',
  '## 2. Baselines Técnicas (`PhantasyStarAlgolClassic.exe --qa-audit`)',
  '',
  '| Baseline | Status | Detalhes |',
  '| :--- | :--- | :--- |',
  ...checks.map((c) => `| \`${c.id}\` | **${c.status}** | ${c.detail} |`),
  '',
  '## 3. Suítes Automatizadas',
  `- **CTest (\`windows-x64-release\`)**: exit code \`${ctestRes.code}\``,
  `- **Node.js (\`npm test\`)**: exit code \`${npmRes.code}\``,
  ''
];

fs.writeFileSync(path.join(outDir, 'latest_report.json'), JSON.stringify(report, null, 2));
fs.writeFileSync(path.join(outDir, 'latest_report.md'), mdLines.join('\n'));

console.log(mdLines.join('\n'));
process.exit(failCount === 0 ? 0 : 1);
