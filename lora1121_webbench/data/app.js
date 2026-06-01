const $ = (selector) => document.querySelector(selector);
const log = (message, bad = false) => { $('#log').innerHTML = `<span class="${bad ? 'err' : 'ok'}">${message}</span>`; };

async function api(path, options = {}) {
  const response = await fetch(path, options);
  const data = await response.json();
  if (!response.ok || data.ok === false) throw new Error(data.error || response.statusText);
  return data;
}

function formBody(form) {
  const params = new URLSearchParams();
  new FormData(form).forEach((value, key) => params.set(key, value));
  for (const checkbox of form.querySelectorAll('input[type="checkbox"]')) params.set(checkbox.name, checkbox.checked ? '1' : '0');
  return params;
}

function fillConfig(config) {
  const form = $('#configForm');
  form.freq.value = config.frequencyHz;
  form.sf.value = config.spreadingFactor;
  form.bw.value = config.bandwidthKHz;
  form.cr.value = config.codingRate;
  form.power.value = config.txPowerDbm;
  form.preamble.value = config.preambleSymbols;
  form.sync.value = config.syncWord;
  form.crc.checked = config.crcEnabled;
  form.iq.checked = config.iqInverted;
}

async function refreshStatus() {
  try {
    const status = await api('/api/status');
    $('#status').textContent = `AP ready\nRX: ${status.rxEnabled ? 'on' : 'off'}\nTX done: ${status.txDone}\nRX done: ${status.rxDone}\nErrors: ${status.irqErrors}`;
    fillConfig(status.config);
  } catch (error) {
    $('#status').textContent = 'Disconnected';
  }
}

async function refreshPackets() {
  try {
    const packets = await api('/api/rx/packets');
    $('#packets').innerHTML = packets.slice().reverse().map((packet) => `
      <div class="packet">
        <strong>${packet.length} B</strong> RSSI ${packet.rssiDbm} dBm / SNR ${packet.snrDb} dB / ${packet.atMs} ms<br>
        <div>${packet.text}</div><code>${packet.hex}</code>
      </div>`).join('') || '<p>No packets yet.</p>';
  } catch (error) {
    log(error.message, true);
  }
}

function drawSpectrum(points) {
  const canvas = $('#spectrum');
  const ctx = canvas.getContext('2d');
  const w = canvas.width, h = canvas.height, pad = 46;
  ctx.clearRect(0, 0, w, h);
  ctx.fillStyle = '#07101d'; ctx.fillRect(0, 0, w, h);
  ctx.strokeStyle = 'rgba(142,163,197,.25)'; ctx.lineWidth = 1;
  for (let i = 0; i <= 4; i++) { const y = pad + i * (h - pad * 2) / 4; ctx.beginPath(); ctx.moveTo(pad, y); ctx.lineTo(w - pad, y); ctx.stroke(); }
  if (!points.length) return;
  const minR = -130, maxR = 0;
  const minF = points[0].freq, maxF = points[points.length - 1].freq;
  const x = (f) => pad + ((f - minF) / Math.max(1, maxF - minF)) * (w - pad * 2);
  const y = (r) => pad + ((maxR - r) / (maxR - minR)) * (h - pad * 2);
  ctx.strokeStyle = '#38d5ff'; ctx.lineWidth = 3; ctx.beginPath();
  points.forEach((p, i) => { const px = x(p.freq), py = y(p.rssi); if (i) ctx.lineTo(px, py); else ctx.moveTo(px, py); });
  ctx.stroke();
  ctx.fillStyle = '#edf4ff'; ctx.font = '18px system-ui';
  ctx.fillText(`${(minF / 1e6).toFixed(3)} MHz`, pad, h - 14);
  ctx.fillText(`${(maxF / 1e6).toFixed(3)} MHz`, w - 190, h - 14);
  ctx.fillText('RSSI dBm', pad, 26);
}

$('#configForm').addEventListener('submit', async (event) => {
  event.preventDefault();
  try { await api('/api/config', { method: 'POST', body: formBody(event.target) }); log('Settings applied'); refreshStatus(); }
  catch (error) { log(error.message, true); }
});

$('#sendBtn').addEventListener('click', async () => {
  try { const body = new URLSearchParams({ payload: $('#payload').value }); await api('/api/tx', { method: 'POST', body }); log('Payload queued for TX'); refreshStatus(); }
  catch (error) { log(error.message, true); }
});

$('#rxStart').addEventListener('click', async () => { try { await api('/api/rx/start', { method: 'POST' }); log('RX started'); refreshStatus(); } catch (e) { log(e.message, true); } });
$('#rxStop').addEventListener('click', async () => { try { await api('/api/rx/stop', { method: 'POST' }); log('RX stopped'); refreshStatus(); } catch (e) { log(e.message, true); } });
$('#clearPackets').addEventListener('click', async () => { await api('/api/rx/clear', { method: 'POST' }); refreshPackets(); });

$('#scanForm').addEventListener('submit', async (event) => {
  event.preventDefault();
  try {
    log('Scanning…');
    const params = formBody(event.target);
    const data = await api(`/api/scan?${params}`);
    drawSpectrum(data.points);
    log(`Scan complete: ${data.points.length} points`);
  } catch (error) { log(error.message, true); }
});

refreshStatus(); refreshPackets(); drawSpectrum([]);
setInterval(refreshStatus, 2500);
setInterval(refreshPackets, 1500);
