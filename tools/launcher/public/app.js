const BUILDER_I18N = {
  'pt-BR': {
    title: 'Phantasy Star Algol Classic',
    subtitle: 'PC Static Recompilation Builder • Windows x64',
    heading: 'Configuração de Build & ROMs',
    desc: 'Selecione o idioma, a API da sua placa gráfica e as 3 ROMs da trilogia para gerar a build recompilada. Menu Principal, Modo Classic, Estilos Gráficos, HUD 4:3/16:9 e Multiplicadores ficam dentro do jogo.',
    lang: 'Idioma',
    gpu: 'Placa Gráfica / API de Renderização',
    rebuildBtn: '⚡ Recompilar / Buildar',
    logTitle: 'Log do Pipeline (Ingestão + Deinterleave + Recompilação Z80 / M68K)',
    readyTrilogy: 'Trilogia Pronta (PS1 + PS2 + PS4)',
    pendingTrilogy: 'Aguardando ROMs / Rebuild',
    slotReady: 'Pronta & Recompilada',
    slotPending: 'ROM detectada (Rebuild pendente)',
    slotMissing: 'ROM ausente',
    dropText: '📂 Selecionar ou arrastar ROM',
  },
  'en-US': {
    title: 'Phantasy Star Algol Classic',
    subtitle: 'PC Static Recompilation Builder • Windows x64',
    heading: 'Build & ROM Setup',
    desc: 'Select language, graphics API for your GPU, and the 3 trilogy ROMs to build the recompiled game. Main Menu, Classic Mode, Graphic Styles, 4:3/16:9 HUD, and Multipliers live inside the game.',
    lang: 'Language',
    gpu: 'Graphics Card / Rendering API',
    rebuildBtn: '⚡ Recompile / Build',
    logTitle: 'Pipeline Log (Ingestion + Deinterleave + Z80 / M68K Static Recomp)',
    readyTrilogy: 'Trilogy Ready (PS1 + PS2 + PS4)',
    pendingTrilogy: 'Waiting for ROMs / Rebuild',
    slotReady: 'Ready & Recompiled',
    slotPending: 'ROM detected (Rebuild pending)',
    slotMissing: 'ROM missing',
    dropText: '📂 Select or drag ROM',
  },
  'ja-JP': {
    title: 'ファンタシースター アルゴル クラシック',
    subtitle: 'PC 静的リコンパイルビルダー • Windows x64',
    heading: 'ビルド設定・ROM選択',
    desc: '言語、GPUの描画API、三部作のROMを選択してビルドを実行します。メインメニュー、クラシックモード、グラフィック切替、HUD、倍率設定はゲーム内で設定します。',
    lang: '言語',
    gpu: 'グラフィックボード / 描画API',
    rebuildBtn: '⚡ リコンパイル / ビルド',
    logTitle: 'パイプラインログ（ROM検証・デインターリーブ・Z80/M68K静的リコンパイル）',
    readyTrilogy: '三部作ビルド準備完了 (PS1 + PS2 + PS4)',
    pendingTrilogy: 'ROM / リビルド待ち',
    slotReady: '準備完了・リコンパイル済',
    slotPending: 'ROM検出済（リビルド待ち）',
    slotMissing: 'ROM未選択',
    dropText: '📂 ROMを選択またはドラッグ',
  },
};

const GAME_META = {
  ps1: { name: 'Phantasy Star I', platform: 'Master System (Z80)', accept: '.sms' },
  ps2: { name: 'Phantasy Star II', platform: 'Mega Drive (M68K)', accept: '.smd,.bin,.md,.gen' },
  ps4: { name: 'Phantasy Star IV', platform: 'Mega Drive (M68K)', accept: '.bin,.smd,.md,.gen' },
};

let currentStatus = null;

function tr() {
  const lang = currentStatus?.buildConfig?.language || 'pt-BR';
  return BUILDER_I18N[lang] || BUILDER_I18N['pt-BR'];
}

async function fetchJson(url, opts) {
  const res = await fetch(url, opts);
  const data = await res.json();
  if (!res.ok) throw new Error(data.error || `HTTP ${res.status}`);
  return data;
}

function applyLanguage() {
  const t = tr();
  document.getElementById('app-title').textContent = t.title;
  document.getElementById('builder-subtitle').textContent = t.subtitle;
  document.getElementById('builder-heading').textContent = t.heading;
  document.getElementById('builder-desc').textContent = t.desc;
  document.getElementById('label-lang').textContent = t.lang;
  document.getElementById('label-gpu').textContent = t.gpu;
  document.getElementById('btn-rebuild').textContent = t.rebuildBtn;
  document.getElementById('label-log').textContent = t.logTitle;
}

function renderSlots() {
  const t = tr();
  const container = document.getElementById('rom-slots');
  container.innerHTML = '';

  for (const slot of currentStatus.slots) {
    const meta = GAME_META[slot.gameId];
    const card = document.createElement('div');
    card.className = `slot-card ${slot.ready ? 'ready' : ''}`;

    const badge = slot.ready
      ? `<span class="badge badge-ok">${t.slotReady}</span>`
      : slot.romPresent
      ? `<span class="badge badge-warn">${t.slotPending}</span>`
      : `<span class="badge badge-warn">${t.slotMissing}</span>`;

    const details = slot.rom
      ? `Arquivo: <strong>${slot.rom.filename}</strong><br/>
         Formato: <code>${slot.rom.sourceFormat} → ${slot.rom.normalizedFormat}</code> ${slot.rom.deinterleaved ? '• <strong>SMD Deinterleaved</strong>' : ''}<br/>
         Região: ${slot.rom.region} (${slot.rom.languageHint}) ${slot.rom.supportsFmYm2413 ? '• <strong>FM YM2413</strong>' : ''}<br/>
         ${slot.recomp ? `CFG: <strong>${slot.recomp.blockCount}</strong> blocos • <strong>${slot.recomp.instructionCount}</strong> instruções` : ''}`
      : `Nenhuma ROM encontrada em <code>roms/</code> para ${meta.name}.`;

    card.innerHTML = `
      <div class="slot-top">
        <div>
          <strong>${meta.name}</strong>
          <div class="muted">${meta.platform}</div>
        </div>
        ${badge}
      </div>
      <div class="slot-meta">${details}</div>
      <label class="dropzone">
        ${t.dropText} (${meta.accept})
        <input type="file" accept="${meta.accept}" style="display:none" />
      </label>
    `;

    const input = card.querySelector('input[type="file"]');
    const handleFile = async (file) => {
      if (!file) return;
      const logEl = document.getElementById('rebuild-log');
      logEl.textContent = `Validando ${file.name}...`;
      try {
        const res = await fetch('/api/roms/upload', {
          method: 'POST',
          headers: { 'x-rom-filename': file.name },
          body: await file.arrayBuffer(),
        });
        const data = await res.json();
        if (!res.ok) throw new Error(data.error);
        logEl.textContent = `[OK] ${file.name} validada como ${data.inspection.title} (${data.inspection.platform}/${data.inspection.cpu}). Clique em "${tr().rebuildBtn}" para atualizar.`;
        await refresh();
      } catch (err) {
        logEl.textContent = `[ERRO] ${err.message}`;
      }
    };

    input.addEventListener('change', (e) => handleFile(e.target.files[0]));
    const dz = card.querySelector('.dropzone');
    dz.addEventListener('dragover', (e) => e.preventDefault());
    dz.addEventListener('drop', (e) => {
      e.preventDefault();
      handleFile(e.dataTransfer.files[0]);
    });

    container.appendChild(card);
  }

  const badge = document.getElementById('trilogy-badge');
  badge.className = `badge ${currentStatus.trilogyReady ? 'badge-ok' : 'badge-warn'}`;
  badge.textContent = currentStatus.trilogyReady ? t.readyTrilogy : t.pendingTrilogy;
}

async function saveBuildConfig() {
  const payload = {
    language: document.getElementById('cfg-lang').value,
    graphicsBackend: document.getElementById('cfg-gpu').value,
  };
  const res = await fetchJson('/api/build-config', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(payload),
  });
  currentStatus.buildConfig = res.buildConfig;
  applyLanguage();
  renderSlots();
}

async function refresh() {
  currentStatus = await fetchJson('/api/status');
  document.getElementById('cfg-lang').value = currentStatus.buildConfig.language;
  document.getElementById('cfg-gpu').value = currentStatus.buildConfig.graphicsBackend;
  applyLanguage();
  renderSlots();
}

document.getElementById('cfg-lang').addEventListener('change', saveBuildConfig);
document.getElementById('cfg-gpu').addEventListener('change', saveBuildConfig);

document.getElementById('btn-rebuild').addEventListener('click', async () => {
  const btn = document.getElementById('btn-rebuild');
  const bar = document.getElementById('rebuild-progress');
  const logEl = document.getElementById('rebuild-log');
  const stEl = document.getElementById('rebuild-status');

  btn.disabled = true;
  stEl.textContent = 'Recompilando...';
  bar.style.width = '40%';
  logEl.textContent = 'Executando ingestão de ROMs e recompilação estática...';

  try {
    const res = await fetchJson('/api/rebuild', { method: 'POST' });
    bar.style.width = '100%';
    stEl.textContent = 'Concluído!';
    logEl.textContent = res.logs.join('\n');
    await refresh();
  } catch (err) {
    stEl.textContent = 'Erro';
    logEl.textContent = `[ERRO] ${err.message}`;
  } finally {
    btn.disabled = false;
  }
});

refresh();
