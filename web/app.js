const state = {
  presets: [],
  activePresetId: '',
  fileName: 'listing-cache-scan.csv',
  report: null,
  exportMode: 'md',
};

const el = (id) => document.getElementById(id);

function escapeHtml(s) {
  return String(s ?? '')
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;');
}

async function runBenchmark() {
  const cap = Math.max(4, parseInt(el('capacityInput').value || '24', 10));
  const payload = {
    raw: el('rawTextarea').value,
    fileName: state.fileName,
    capacity: cap,
  };
  const res = await fetch('/api/benchmark', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(payload),
  });
  if (!res.ok) return;
  state.report = await res.json();
  renderReport();
}

async function uploadTraceFile(file) {
  const errEl = el('uploadError');
  errEl.hidden = true;
  if (file.size > 10 * 1024 * 1024) {
    errEl.textContent = 'File exceeds 10 MB limit.';
    errEl.hidden = false;
    return;
  }
  const fd = new FormData();
  fd.append('file', file);
  fd.append('capacity', String(Math.max(4, parseInt(el('capacityInput').value || '24', 10))));

  const res = await fetch('/api/benchmark', { method: 'POST', body: fd });
  if (!res.ok) {
    errEl.textContent = 'Upload benchmark failed.';
    errEl.hidden = false;
    return;
  }

  state.report = await res.json();
  state.fileName = file.name;
  state.activePresetId = 'uploaded';
  const text = await file.text();
  el('rawTextarea').value = text.slice(0, 200000);
  el('dropzoneTitle').textContent = file.name;
  el('dropzoneSub').textContent = `${(file.size / 1024).toFixed(1)} KB loaded. Click or drop another trace to replace.`;
  renderPresets();
  renderReport();
}

function renderPresets() {
  const container = el('presetList');
  container.innerHTML = state.presets
    .map(
      (p) => `
      <button type="button" class="scenario-item ${p.id === state.activePresetId ? 'active' : ''}" data-preset="${escapeHtml(p.id)}">
        <span class="scenario-title">${escapeHtml(p.label)}</span>
        <span class="scenario-sub">${escapeHtml(p.summary)}</span>
      </button>
    `
    )
    .join('');

  container.querySelectorAll('[data-preset]').forEach((btn) => {
    btn.addEventListener('click', () => {
      const preset = state.presets.find((p) => p.id === btn.dataset.preset);
      if (!preset) return;
      state.activePresetId = preset.id;
      state.fileName = preset.fileName;
      el('rawTextarea').value = preset.raw;
      el('capacityInput').value = String(preset.defaultCapacity);
      el('capacitySlider').value = String(Math.min(256, preset.defaultCapacity));
      el('dropzoneTitle').textContent = 'Drop .csv, .tsv, .log, or .txt';
      el('dropzoneSub').textContent = 'Click to browse (up to 10 MB). Supports CSV key/size, Redis MONITOR, Nginx access, or plain keys.';
      renderPresets();
      void runBenchmark();
    });
  });
}

function renderReport() {
  const r = state.report;
  if (!r) return;

  el('formatMeta').textContent = `Format: ${r.detectedFormat}`;
  const verdictEl = el('verdictValue');
  verdictEl.textContent = r.verdict.replace(/_/g, ' ');
  verdictEl.className = 'verdict-value ' + (
    r.verdict === 'OPTIMAL_HIT_RATE' ? 'verdict-pass' : r.verdict === 'CACHE_THRASHING' ? 'verdict-fail' : 'verdict-warn'
  );

  const barColor = r.verdict === 'OPTIMAL_HIT_RATE' ? '#047857' : r.verdict === 'CACHE_THRASHING' ? '#C81E1E' : '#2346FF';
  el('scoreBarFill').style.width = `${Math.min(100, Math.max(4, r.winnerHitRatio))}%`;
  el('scoreBarFill').style.backgroundColor = barColor;

  el('metricWinner').textContent = `${r.winnerName} (${r.winnerHitRatio}%)`;
  el('metricGain').textContent = `${r.gainOverLru >= 0 ? '+' : ''}${r.gainOverLru} pp`;
  el('metricOneHit').textContent = `${r.oneHitRatio}%`;
  el('metricKnee').textContent = `${r.recommendedCapacity} slots`;
  el('showdownMeta').textContent = `${r.totalRequests} requests · ${r.uniqueKeys} unique keys · ${r.capacity} slots`;
  el('inputMeta').textContent = `${r.totalRequests} events parsed (${r.detectedFormat})`;

  el('policyStream').innerHTML = r.policies
    .map((p) => {
      const winner = p.id === r.winnerId;
      const deltaStr = `${p.deltaVsLru >= 0 ? '+' : ''}${p.deltaVsLru} pp`;
      return `
        <div class="policy-row ${winner ? 'is-winner' : ''}">
          <div class="policy-top">
            <span class="policy-name">${escapeHtml(p.name)}${winner ? ' (Best fit)' : ''}</span>
            <span class="policy-ratio">${p.hitRatio}% hit ratio</span>
          </div>
          <div class="policy-mech">${escapeHtml(p.mechanism)}</div>
          <div class="bar-track"><div class="bar-fill" style="width:${Math.min(100, p.hitRatio)}%"></div></div>
          <div class="policy-stats">
            <div class="stat-pair"><span>Delta vs LRU</span><strong>${deltaStr}</strong></div>
            <div class="stat-pair"><span>Byte hit ratio</span><strong>${p.byteHitRatio}%</strong></div>
            <div class="stat-pair"><span>Hits / misses</span><strong>${p.hits} / ${p.misses}</strong></div>
            <div class="stat-pair"><span>Evictions</span><strong>${p.evictions}</strong></div>
          </div>
        </div>`;
    })
    .join('');

  el('mrcMeta').textContent = `${r.mrc.length} capacity tiers`;
  el('mrcStream').innerHTML = r.mrc
    .map(
      (pt) => `
      <div class="mrc-row">
        <div class="mrc-cap">${pt.capacity} slots</div>
        <div class="stat-pair"><span>LRU</span><strong>${pt.lru}%</strong></div>
        <div class="stat-pair"><span>LFU</span><strong>${pt.lfu}%</strong></div>
        <div class="stat-pair"><span>ARC</span><strong>${pt.arc}%</strong></div>
        <div class="stat-pair"><span>S3-FIFO</span><strong>${pt.s3fifo}%</strong></div>
      </div>`
    )
    .join('');

  const maxCount = Math.max(1, ...r.topKeys.map((k) => k.count));
  el('hotKeysMeta').textContent = `Top ${r.topKeys.length} of ${r.uniqueKeys} keys`;
  el('hotKeysStream').innerHTML = r.topKeys
    .map((k) => {
      const pct = Math.round((k.count / maxCount) * 100);
      return `
        <div class="hotkey-row">
          <span class="hotkey-name">${escapeHtml(k.key)}</span>
          <div class="hotkey-bar-wrap"><div class="hotkey-bar" style="width:${pct}%"></div></div>
          <span class="hotkey-count">${k.count}x (${k.sharePct}%)</span>
        </div>`;
    })
    .join('');

  renderExport();
}

function renderExport() {
  const r = state.report;
  if (!r) return;
  const stem = (state.fileName || 'trace').replace(/\.[^.]+$/, '');
  if (state.exportMode === 'md') {
    el('exportFilename').textContent = `${stem}-cache-sizing.md`;
    el('exportCode').textContent = r.markdownReport;
  } else {
    el('exportFilename').textContent = `${stem}-benchmark.json`;
    el('exportCode').textContent = JSON.stringify(r, null, 2);
  }
}

function bindEvents() {
  const dz = el('dropzone');
  const fi = el('fileInput');
  dz.addEventListener('click', () => fi.click());
  dz.addEventListener('keydown', (e) => {
    if (e.key === 'Enter' || e.key === ' ') {
      e.preventDefault();
      fi.click();
    }
  });
  dz.addEventListener('dragover', (e) => {
    e.preventDefault();
    dz.classList.add('dragging');
  });
  dz.addEventListener('dragleave', () => dz.classList.remove('dragging'));
  dz.addEventListener('drop', (e) => {
    e.preventDefault();
    dz.classList.remove('dragging');
    const file = e.dataTransfer?.files?.[0];
    if (file) void uploadTraceFile(file);
  });
  fi.addEventListener('change', (e) => {
    const file = e.target.files?.[0];
    if (file) void uploadTraceFile(file);
    e.target.value = '';
  });

  el('capacitySlider').addEventListener('input', (e) => {
    el('capacityInput').value = e.target.value;
    void runBenchmark();
  });
  el('capacityInput').addEventListener('change', () => {
    const v = Math.max(4, parseInt(el('capacityInput').value || '24', 10));
    el('capacitySlider').value = String(Math.min(256, v));
    void runBenchmark();
  });
  el('runBtn').addEventListener('click', () => void runBenchmark());

  document.querySelectorAll('.tab-btn').forEach((btn) => {
    btn.addEventListener('click', () => {
      document.querySelectorAll('.tab-btn').forEach((b) => b.classList.remove('active'));
      document.querySelectorAll('.tab-panel').forEach((p) => (p.hidden = true));
      btn.classList.add('active');
      el(`tab-${btn.dataset.tab}`).hidden = false;
    });
  });

  document.querySelectorAll('.seg-btn').forEach((btn) => {
    btn.addEventListener('click', () => {
      document.querySelectorAll('.seg-btn').forEach((b) => b.classList.remove('active'));
      btn.classList.add('active');
      state.exportMode = btn.dataset.export;
      renderExport();
    });
  });

  el('copyBtn').addEventListener('click', async () => {
    await navigator.clipboard.writeText(el('exportCode').textContent).catch(() => {});
    el('copyBtn').textContent = 'Copied';
    setTimeout(() => (el('copyBtn').textContent = 'Copy output'), 1400);
  });

  el('downloadBtn').addEventListener('click', () => {
    const content = el('exportCode').textContent;
    const filename = el('exportFilename').textContent;
    const mime = state.exportMode === 'md' ? 'text/markdown;charset=utf-8' : 'application/json;charset=utf-8';
    const blob = new Blob([content], { type: mime });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = filename;
    document.body.appendChild(a);
    a.click();
    document.body.removeChild(a);
    URL.revokeObjectURL(url);
  });

  el('motionToggle').addEventListener('click', () => {
    const reduced = document.body.classList.toggle('reduced-motion');
    el('motionToggle').setAttribute('aria-pressed', String(reduced));
    el('motionToggle').textContent = reduced ? 'Motion: Reduced' : 'Motion: On';
  });
}

async function init() {
  bindEvents();
  const res = await fetch('/api/presets');
  const data = await res.json();
  state.presets = data.presets || [];
  if (state.presets.length > 0) {
    state.activePresetId = state.presets[0].id;
    state.fileName = state.presets[0].fileName;
    el('rawTextarea').value = state.presets[0].raw;
    el('capacityInput').value = String(state.presets[0].defaultCapacity);
    el('capacitySlider').value = String(Math.min(256, state.presets[0].defaultCapacity));
  }
  renderPresets();
  await runBenchmark();
}

void init();
