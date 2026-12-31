'use strict';
const $ = id => document.getElementById(id);
const fmt = (v, digits = 1) => Number.isFinite(v) ? v.toLocaleString('sv-SE', {minimumFractionDigits: digits, maximumFractionDigits: digits}) : '—';
const hex = v => Number.isInteger(v) ? '0x' + v.toString(16).toUpperCase().padStart(4, '0') : '—';
const age = ms => Number.isFinite(ms) ? `${Math.floor(ms / 1000)} s` : 'Aldrig';
const duration = ms => `${Math.floor(ms / 86400000)} d ${Math.floor(ms / 3600000) % 24} h ${Math.floor(ms / 60000) % 60} min`;
const safePercent = v => Number.isFinite(v) ? Math.max(0, Math.min(100, v)) : 0;
const storageSize = bytes => !Number.isFinite(bytes) || bytes < 0 ? 'Ej tillgängligt' : bytes >= 1048576 ? `${fmt(bytes / 1048576, 2)} MiB` : bytes >= 1024 ? `${fmt(bytes / 1024, 1)} KiB` : `${fmt(bytes, 0)} byte`;
if ($('pressure-cards')) {
  for (let i = 1; i < 4; i++) {
    const card = document.createElement('article');
    card.className = 'card pressure';
    card.innerHTML = `<div class="card-top"><h2>Reserv ${i}</h2><span class="tag">KANAL 0${i + 1}</span></div><div class="pressure-meta"><div class="reading"><span id="value-${i}">—</span><small>bar</small></div><div><p id="state-${i}" class="channel-state">Väntar på mätning</p><p id="ma-${i}" class="muted">— mA</p></div></div><div class="bar"><div id="bar-${i}"></div></div><div class="scale"><span id="min-${i}">0 bar</span><span id="max-${i}">10 bar</span></div>`;
    $('pressure-cards').append(card);
  }
}
function grid(target, entries) {
  const parent = $(target);
  if (!parent) return;
  parent.replaceChildren();
  for (const [label, value] of entries) {
    const div = document.createElement('div'), small = document.createElement('small'), strong = document.createElement('strong');
    small.textContent = label; strong.textContent = value; div.append(small, strong); parent.append(div);
  }
}
function channelState(c) {
  if (!c.enabled) return 'Ej ansluten';
  if (!c.valid) return 'Ingen giltig mätning';
  if (!c.latestValid) return 'Ogiltigt floatvärde · visar senaste giltiga';
  if (c.stale) return 'Inaktuell mätning';
  if (c.rangeError) return 'Mätfel · signal utanför området';
  if (c.overFull) return 'Varning · över konfigurerad fullnivå';
  return 'Signal OK';
}
let webPollMs = 5000, webRequestTimeoutMs = 2500, webOfflineMs = 13000;
let lastChannels = [];
function render(s) {
  const version = typeof s.firmwareVersion === 'string' && s.firmwareVersion ? s.firmwareVersion : '—';
  if ($('firmware-version')) $('firmware-version').textContent = version;
  if ($('github-current')) $('github-current').textContent = version;
  lastChannels = s.channels;
  if (Number.isFinite(s.webPollMs) && s.webPollMs > 0) webPollMs = s.webPollMs;
  if (Number.isFinite(s.webRequestTimeoutMs) && s.webRequestTimeoutMs > 0) webRequestTimeoutMs = s.webRequestTimeoutMs;
  if (Number.isFinite(s.webOfflineMs) && s.webOfflineMs > 0) webOfflineMs = s.webOfflineMs;
  if ($('refresh-label')) $('refresh-label').textContent = `Lokal övervakning · uppdateras var ${webPollMs / 1000} sekund`;
  renderHistoryStatus(s.history);
  const tank = s.channels[0];
  if ($('tank-overfull')) {
    $('tank-overfull').hidden = !tank.enabled || !tank.valid || tank.stale || tank.rangeError || !tank.overFull;
    $('tank-overfull').textContent = `Varning: tanknivån är ${fmt(tank.value)} % (${fmt(tank.levelM, 2)} m), över fullnivån ${fmt(tank.tankFullM, 2)} m. Fullnivån är preliminär.`;
  }
  const m = s.modbus;
  const ok = m.connected && !m.stale;
  $('connection').textContent = !m.enabled ? 'RS485 ej konfigurerad' : ok ? 'Modbus anslutet' : 'Modbus kommunikationsfel';
  $('connection').className = `badge${ok ? '' : ' bad'}`;
  const invalid = s.channels.some(c => c.enabled && (c.stale || c.rangeError || !c.latestValid));
  const diagnosticError = m.blocks.some(b => !b.lastOk || b.stale);
  $('offline').hidden = ok && !invalid && !diagnosticError;
  $('offline').textContent = !m.enabled ? 'Ange RS485-pinnar i config.h och ladda upp firmware.' : !ok ? 'Modbus-data saknas eller är inaktuella. Tidigare giltiga värden behålls.' : diagnosticError ? 'Ett diagnostikblock saknar aktuella data. Kontrollera blockstatus på diagnostiksidan.' : 'En eller flera kanaler har mätfel eller inaktuella data. Kontrollera signal och skalning.';
  grid('system', [ ['WiFi', s.wifi.connected ? 'Anslutet' : 'Frånkopplat'], ['IP-adress', s.wifi.ip], ['Senaste floatläsning', age(m.ageMs)], ['Lyckade anrop', m.successes], ['Misslyckade anrop', m.errors], ['Senaste felkod', hex(m.lastError)], ['Senaste resultat', hex(m.lastResult)], ['Drifttid', duration(s.uptimeMs)] ]);
  for (let i = 0; i < s.channels.length; i++) {
    const c = s.channels[i];
    if (!$(`value-${i}`)) continue;
    $(`value-${i}`).textContent = c.enabled ? fmt(c.value) : '—';
    $(`ma-${i}`).textContent = c.enabled ? `${fmt(c.milliamps, 2)} mA · ${age(c.ageMs)}` : 'Inaktiverad i config.h';
    $(`state-${i}`).textContent = channelState(c);
    $(`state-${i}`).classList.toggle('error', c.enabled && (c.stale || c.rangeError || c.overFull || !c.valid));
    $(`value-${i}`).closest('.card').classList.toggle('stale', c.enabled && c.stale);
    if (i === 0) {
      $('tank-fill').style.height = `${c.enabled ? safePercent(c.percent) : 0}%`;
      $('tank-percent').textContent = c.enabled ? `${fmt(c.value)} ${c.unit}` : 'Ej ansluten';
      $('range-0').textContent = `${fmt(c.min, 0)}–${fmt(c.max, 0)} ${c.unit}`;
      $('tank-fill').parentElement.setAttribute('aria-label', `${c.name}: ${fmt(c.value)} ${c.unit}, ${channelState(c)}`);
    } else {
      $(`bar-${i}`).style.width = `${c.enabled ? safePercent(c.percent) : 0}%`;
      $(`min-${i}`).textContent = `${fmt(c.min, 0)} ${c.unit}`;
      $(`max-${i}`).textContent = `${fmt(c.max, 0)} ${c.unit}`;
    }
  }
  if ($('diagnostic-rows')) {
    $('bus-config').textContent = `ID ${m.slaveId} · ${m.baud} 8N1 · ${m.wordOrder}`;
    $('diagnostic-rows').replaceChildren();
    for (const c of s.channels) {
      const tr = document.createElement('tr');
      const cells = [[c.name], [fmt(c.raw, 0), hex(c.rawAddress)], [fmt(c.integer, 0), hex(c.integerAddress)], [c.floatWords.map(hex).join(' / ') || '—', `${hex(c.floatAddress)}–${hex(c.floatAddress + 1)}`], [fmt(c.module, 4)], [fmt(c.enabled ? c.latestMilliamps : null, 3)], [c.enabled && Number.isFinite(c.latestLevelM) ? `${fmt(c.latestLevelM, 3)} m` : '—'], [c.enabled ? `${fmt(c.latestValue, 3)} ${c.unit}` : '—'], [c.enabled ? channelState(c) : 'Ej ansluten · inaktiverad']];
      for (const [value, detail] of cells) {
        const td = document.createElement('td'); td.textContent = value;
        if (detail) { const small = document.createElement('small'); small.textContent = detail; td.append(small); }
        tr.append(td);
      }
      $('diagnostic-rows').append(tr);
    }
    grid('blocks', m.blocks.map(b => [`${b.name} @ ${hex(b.address)}`, `${b.valid ? age(b.ageMs) : 'Inga data'} · ${b.lastOk && !b.stale ? 'OK' : 'Fel / inaktuellt'}`]));
  }
}
let lastResponse = 0;
function offline() {
  $('offline').hidden = false;
  $('offline').textContent = 'Ingen kontakt med webbservern. Visade värden är inaktuella.';
  $('connection').textContent = 'Webbserver frånkopplad';
  if ($('history-message')) $('history-message').textContent = lastChannels[0]?.enabled === false ? 'Kanal 1 är inaktiverad. Historik och prognos är pausade.' : 'Ingen kontakt – prognos och historikstatus kan vara inaktuella.';
  $('connection').className = 'badge bad';
  lastChannels.forEach((c, i) => {
    if (!c.enabled) return;
    if ($(`value-${i}`)) $(`value-${i}`).closest('.card').classList.add('stale');
    if ($(`state-${i}`)) {
      $(`state-${i}`).textContent = 'Inaktuell · webbserver frånkopplad';
      $(`state-${i}`).classList.add('error');
    }
  });
}
async function poll() {
  const started = performance.now();
  const controller = new AbortController();
  const timeout = setTimeout(() => controller.abort(), webRequestTimeoutMs);
  try {
    const response = await fetch('/api/status', {cache:'no-store', signal:controller.signal});
    if (!response.ok) throw new Error(`HTTP ${response.status}`);
    const s = await response.json();
    render(s);
    lastResponse = performance.now();
  } catch (_) { offline(); }
  finally { clearTimeout(timeout); setTimeout(poll, Math.max(0, webPollMs - (performance.now() - started))); }
}
setInterval(() => { if (lastResponse && performance.now() - lastResponse > webOfflineMs) offline(); }, 500);
poll();

const localDate = utc => Number.isFinite(utc) && utc > 0 ? new Date(utc * 1000).toLocaleString('sv-SE', {timeZone:'Europe/Stockholm', year:'numeric', month:'2-digit', day:'2-digit', hour:'2-digit', minute:'2-digit'}) : '—';
function renderHistoryStatus(h) {
  if (!h) return;
  const fs = h.filesystem;
  const freePercent = fs && Number.isFinite(fs.freeBytes) && fs.totalBytes > 0 ? ` (${fmt(fs.freeBytes / fs.totalBytes * 100)} %)` : '';
  grid('history-storage', [['Ledigt utrymme', `${storageSize(fs?.freeBytes)}${freePercent}`], ['Använt utrymme', storageSize(fs?.usedBytes)], ['Totalt utrymme', storageSize(fs?.totalBytes)]]);
  let message = h.forecastReady ? 'Prognos från giltig historik i aktuell fyllnadscykel.' : 'Samlar statistik';
  if (!h.timeSynced) message = 'Väntar på NTP-tid. Sparad historik behålls.';
  else if (!h.timeConsistent) message = 'Klockan stämmer inte med sparad historik. Lagring och prognos väntar.';
  else if (h.emptyingPending) message = 'Möjlig pågående tömning – inväntar bekräftelse.';
  if (h.channelEnabled === false) message = 'Kanal 1 är inaktiverad. Historik och prognos är pausade; sparad historik bevaras.';
  if (h.fullReached) message = '100 %-gränsen är uppnådd. ' + message;
  if (h.channelEnabled !== false) message += ` Preliminär prognos: 100 % motsvarar ${fmt(h.tankFullM, 2)} m; fullnivån är ännu inte verifierad.`;
  if ($('legacy-archive')) $('legacy-archive').hidden = !h.legacyArchiveAvailable;
  if (h.calibrationChanged) message += ' Historiken är omräknad till aktuell kalibrering.';
  if (h.possibleEmptying) message += ' Möjlig tömning under avbrott; inte registrerad som bekräftad.';
  if (!h.storageOk) message += ' Lagringsfel: nya data är inte säkert sparade. Se diagnostik.';
  else if (h.unsaved) message += ' Ändringar väntar på lagring.';
  if ($('history-message')) $('history-message').textContent = message;
  grid('forecast', [['Fyllnadstakt', h.channelEnabled === false ? 'Pausad' : h.forecastReady ? `${fmt(h.ratePerDay, 2)} procentenheter/dygn` : 'Samlar statistik'], ['Tid till full tank', h.channelEnabled === false ? 'Pausad' : h.fullReached ? 'Gränsen uppnådd' : h.forecastReady ? `${fmt(h.daysUntilFull)} dagar` : 'Samlar statistik'], ['Beräknad 100 %-gräns (Stockholm)', h.channelEnabled === false ? 'Pausad' : h.fullReached ? 'Uppnådd' : localDate(h.fullUtc)], ['Senaste bekräftade tömning', localDate(h.lastEmptying?.utc)]]);
  grid('history-diagnostics', [['Sparade mätpunkter (i minnet)', h.pointCount], ['Senaste timmätning', localDate(h.lastSampleUtc)], ['Senaste filskrivning', localDate(h.lastWriteUtc)], ['NTP efter uppstart', h.timeSynced ? 'Synkroniserad' : 'Väntar'], ['Senaste NTP-synk', localDate(h.lastSyncUtc)], ['Lagring', h.storageOk ? (h.unsaved ? 'Väntar på skrivning' : 'OK') : 'Fel'], ['Återläst reservkopia', h.recovered ? 'Ja / saknad kopia' : 'Nej'], ['Format / integritet', h.formatError ? 'Fel – filer bevarade' : 'OK'], ['Fyllnadscykel från', localDate(h.cycleStartUtc)], ['Punkter i prognos', h.forecastPoints], ['Bekräftade tömningar', h.eventCount], ['Senaste tömning', h.lastEmptying ? `${localDate(h.lastEmptying.utc)} · ${fmt(h.lastEmptying.before)} → ${fmt(h.lastEmptying.after)} %` : 'Ingen registrerad']]);
}
function renderHistory(data) {
  const points = data.points;
  if ($('emptying-rows')) {
    $('emptying-rows').replaceChildren();
    for (const e of [...data.emptyings].reverse()) {
      const tr = document.createElement('tr');
      for (const value of [localDate(e.utc), `${fmt(e.before)} %`, `${fmt(e.after)} %`]) {
        const td = document.createElement('td'); td.textContent = value; tr.append(td);
      }
      $('emptying-rows').append(tr);
    }
    $('chart-message').textContent = data.emptyings.length ? 'Datum avser när tömningen bekräftades.' : 'Inga bekräftade tömningar ännu.';
  }
  if (!$('history-chart')) return;
  $('history-title').textContent = `Nivåhistorik · ${data.days} dagar`;
  $('chart-message').textContent = points.length ? `${points.length} timvärden. Luckor och nya fyllnadscykler visas utan sammanbindning.` : 'Inga timvärden ännu. Första punkten sparas vid en hel timme med giltig nivå och synkroniserad tid.';
  const svg = $('history-chart'); svg.replaceChildren();
  const add = (tag, attrs, text) => { const el = document.createElementNS('http://www.w3.org/2000/svg', tag); for (const [k,v] of Object.entries(attrs)) el.setAttribute(k,v); if (text) el.textContent=text; svg.append(el); return el; };
  const minLevel = Math.min(0, ...points.map(p => p[1]));
  const maxLevel = Math.max(100, ...points.map(p => p[1]));
  const step = Math.max(25, Math.ceil((maxLevel-minLevel)/100) * 25);
  const low = Math.floor(minLevel/step)*step, high = Math.ceil(maxLevel/step)*step;
  const graphY = level => 215 - (level-low)/(high-low)*190;
  for (let level = low; level <= high; level += step) {
    const y = graphY(level);
    add('line', {x1:45,x2:885,y1:y,y2:y,stroke:'#dce5df'});
    add('text', {x:0,y:y+4,fill:'#687974','font-size':12}, `${level} %`);
  }
  add('line', {x1:45,x2:885,y1:graphY(100),y2:graphY(100),stroke:'#b34b35','stroke-dasharray':'5 4'});
  if (!points.length) return;
  const end = data.channelEnabled === false ? points[points.length-1][0] : Math.max(points[points.length-1][0], data.nowUtc || 0);
  const start = end - data.days * 86400;
  const x = t => 45 + (t-start)/(end-start)*840, y = graphY;
  let segment = [], previous = null;
  const finish = () => { if (segment.length > 1) add('polyline', {points:segment.join(' '), fill:'none',stroke:'#126b55','stroke-width':2}); segment=[]; };
  for (const p of points) {
    if (previous && (p[2] !== previous[2] || !p[2] || p[0]-previous[0] > data.sampleSeconds * 1.5)) finish();
    segment.push(`${x(p[0])},${y(p[1])}`);
    add('circle',{cx:x(p[0]),cy:y(p[1]),r:2,fill:'#126b55'});
    previous=p;
  }
  finish();
  $('chart-start').textContent=localDate(start); $('chart-end').textContent=localDate(end);
}
let historyRefreshMs = 60000;
async function pollHistory() {
  const controller = new AbortController(), timeout = setTimeout(() => controller.abort(), 5000);
  try {
    const response = await fetch('/api/history', {cache:'no-store',signal:controller.signal});
    if (!response.ok) throw new Error('HTTP');
    const data = await response.json();
    historyRefreshMs = Math.max(1000, data.refreshSeconds * 1000 || 60000);
    renderHistory(data);
  } catch (_) { if ($('chart-message')) $('chart-message').textContent = 'Historiken kunde inte hämtas. Visad graf/lista kan vara inaktuell.'; }
  finally { clearTimeout(timeout); setTimeout(pollHistory, historyRefreshMs); }
}
pollHistory();
