'use strict';
// ---------------------------------------------------------------- État
const $ = (s, r = document) => r.querySelector(s);
const esc = s => String(s == null ? '' : s).replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const nf = (v, d = 0) => v == null || isNaN(v) ? '–' : Number(v).toLocaleString('fr-FR', { minimumFractionDigits: d, maximumFractionDigits: d });
const store = { get(k, d) { try { const v = localStorage.getItem(k); return v == null ? d : JSON.parse(v); } catch (e) { return d; } }, set(k, v) { try { localStorage.setItem(k, JSON.stringify(v)); } catch (e) { /* stockage plein */ } } };
const S = {
  conn: 'off', via: '', wifi: store.get('wifi', null), demo: false, found: [], live: null, liveAt: 0, status: null, lastSync: 0, syncing: false, syncRx: 0, fg: true, tries: 0,
  config: store.get('config', null), addr: store.get('addr', null), alerts: store.get('alerts', []), seen: store.get('seen', 0),
  hist: [], doses: [], keys: new Set(), unit: store.get('unit', 'C'), pending: store.get('pending', {})
};
const PUMPS = ['ph_minus', 'ph_plus', 'chlore'], PUMP_FR = ['pH−', 'pH+', 'Chlore'];
const DEF = { ph_low: 7.4, ph_high: 7.9, redox_low: 470, redox_high: 780, minutes: 1, alerts: true, flow_en: false, mix: 10, maxs: 300, vol: 60, rate: [10, 10, 15], flow: [80, 80, 80], tank: [5000, 5000, 5000], ssid: '', to: '', from: '', smsu: '', gsm1: '', gsm2: '' };
const cfg = () => Object.assign({}, DEF, S.config || {});

// ---------------------------------------------------------------- Liaison carte
const native = window.Android || null;
const waits = {};                                   // une attente par type de réponse
const link = { send(o) { const t = JSON.stringify(o); return S.demo ? Demo.receive(t) : !!native && native.send(t); } };
function request(o, as, ms = 7000) {
  const key = as || o.cmd;
  return new Promise((ok, no) => {
    if (S.conn !== 'on') return no(new Error('hors_ligne'));
    if (waits[key]) { clearTimeout(waits[key].t); waits[key].no(new Error('remplacee')); }
    const w = waits[key] = { ok, no, t: setTimeout(() => { if (waits[key] === w) delete waits[key]; no(new Error('delai')); }, ms) };
    if (!link.send(o)) { clearTimeout(w.t); delete waits[key]; no(new Error('hors_ligne')); }
  });
}
const ERR = {
  hors_ligne: 'Carte non connectée.', delai: 'La carte ne répond pas. Rapproche-toi et réessaie.', remplacee: 'Action remplacée.',
  parametre: 'Valeur refusée par la carte : hors limites.', seuils: 'Seuils incohérents : laisse au moins 0,2 pH et 20 mV d’écart.',
  mode_auto: 'Coupe d’abord le dosage automatique.', pompe_occupee: 'Une pompe tourne déjà.', instable: 'La mesure bouge encore. Attends qu’elle se stabilise.',
  pente_anormale: 'Écart anormal entre les deux solutions : sonde usée, solutions inversées ou câblage à revoir.', points_identiques: 'Les deux solutions donnent la même tension : sonde ou câblage à vérifier.',
  code: 'Code de suivi refusé par la carte.',
  aucun_point: 'Aucun point enregistré.', reseau_non_configure: 'Règle d’abord le Wi-Fi et l’adresse email.', push_non_configure: 'Règle le Wi-Fi et active les notifications d’abord.', numero: 'Entre un numéro complet, par exemple 06 12 34 56 78. Le code PIN ne contient que des chiffres.', sms_non_configure: 'Règle d’abord le Wi-Fi, l’identifiant et la clé Free Mobile.', sans_wifi: 'Le Nano n’a pas de Wi-Fi : pas d’envoi d’email.', inconnue: 'Le firmware de la carte est trop ancien : installe la version 3.'
};
const errText = e => ERR[e && e.message] || 'Échec : ' + (e && e.message || 'inconnu');

window.onBleData = text => {
  let m; try { m = JSON.parse(text); } catch (e) { return; }
  if (m.live) { S.live = m; S.liveAt = Date.now(); recordLive(m); refresh('live'); return; }
  if (m.sync === 'b') { receiveBatch(m.d); return; }
  if (m.resp === 'sync_request' && m.status === 'done') { finishSync(m.n); return; }
  if (m.resp === 'alert') { addAlert(m); return; }
  if (m.resp === 'dose') { const p = PUMPS.indexOf(m.p); if (isNano()) addRecords([[Math.floor(Date.now() / 1000), null, m.ms / 60000 * cfg().flow[p], m.ms / 1000, 8 | p << 4]]); toast('Injection ' + PUMP_FR[p] + ' : ' + nf(m.ms / 1000, 1) + ' s'); return; }
  if (m.resp === 'status') { S.status = m; if (!S.demo) store.set('cal', { cal_ph: m.cal_ph, cal_rx: m.cal_rx, cd_ph: m.cd_ph, cd_rx: m.cd_rx }); if (m.log > 0 && Date.now() - S.lastSync > 60000) startSync(); if (!S.demo && m.wifi && S.config && S.config.lkey && !S.config.ip) link.send({ cmd: 'get_config' }); refresh('status'); }
  if (m.resp === 'config') { S.config = m; if (!S.demo) { store.set('config', m); if (m.ip && m.lkey) store.set('wifi', S.wifi = { ip: m.ip, port: m.lport, key: m.lkey }); } refresh('config'); }
  const w = waits[m.resp];
  if (w) { clearTimeout(w.t); delete waits[m.resp]; m.status === 'ok' ? w.ok(m) : w.no(new Error(m.why || 'erreur')); }
};
window.onBleState = json => {
  const { state, detail } = JSON.parse(json);
  if (state === 'connected') { S.conn = 'on'; S.via = 'ble'; S.tries = 0; S.addr = detail; store.set('addr', detail); afterConnect(); }
  else if (state === 'connecting') S.conn = 'wait';
  else if (state === 'scanning') { S.conn = 'scan'; S.found = []; }
  else if (state === 'scan_end') { if (S.conn === 'scan') S.conn = 'off'; }
  else if (state === 'error') { S.conn = 'off'; toast(detail === 'permission' ? 'Autorise « Appareils à proximité » pour trouver la carte.' : detail === 'bluetooth' ? 'Active le Bluetooth du téléphone.' : 'Recherche impossible (' + detail + ').'); }
  else if (state === 'disconnected') {
    S.conn = 'off'; S.live = null; S.syncing = false; dropWaits();
    if (detail !== 'user') reconnectLater();
  }
  refresh('conn');
};
window.onNetState = json => {
  const { state, detail } = JSON.parse(json);
  if (state === 'connecting') S.conn = 'wait';
  else if (state === 'connected') { S.conn = 'on'; S.via = 'wifi'; S.tries = 0; S.wifi = Object.assign({}, S.wifi, { ip: detail }); store.set('wifi', S.wifi); afterConnect(); }
  else if (state === 'disconnected') {
    const was = S.conn === 'on'; S.conn = 'off'; S.live = null; S.syncing = false; dropWaits();
    if (detail === 'wifi_cle') { S.wifi = null; store.set('wifi', null); toast('Clé Wi-Fi refusée : reconnecte-toi une fois en Bluetooth.'); }
    if (S.netAsked) { S.netAsked = false; if (!was) toast('Carte introuvable en Wi-Fi. Le téléphone est-il sur le Wi-Fi de la maison ?'); }
    if (was) S.tries = 0;
    if (detail === 'wifi_pris') { S.tries = 99; toast('Un autre téléphone s’est connecté à la carte.'); }
    reconnectLater(was ? 1500 : 200);
  }
  refresh('conn');
};
/** Ouvre la liaison : Wi-Fi s'il est connu, sinon Bluetooth ; en cas d'échec on alterne. */
function openLink(n) {
  const w = S.wifi && S.wifi.key && native.connectWifi;
  if (w && (n % 2 === 0 || !S.addr)) native.connectWifi(S.wifi.ip || '', S.wifi.port || 4210, S.wifi.key);
  else if (S.addr) native.connect(S.addr);
}
window.onBleFound = json => { const d = JSON.parse(json); const i = S.found.findIndex(x => x.addr === d.addr); i < 0 ? S.found.push(d) : S.found[i] = d; refresh('conn'); };
window.onForeground = v => { S.fg = v === 'true'; if (S.fg && typeof cloudPull === 'function') cloudPull(); if (S.conn === 'on') link.send({ cmd: 'live', on: S.fg }); else if (S.fg && !S.demo && S.conn === 'off' && (S.addr || S.wifi)) { S.tries = 0; reconnectLater(300); } };
function dropWaits() { for (const k in waits) { clearTimeout(waits[k].t); waits[k].no(new Error('hors_ligne')); delete waits[k]; } }
let recT;
function reconnectLater(ms) {
  clearTimeout(recT); if (!(S.addr || S.wifi) || !native || S.demo || !S.fg || S.tries > 8) return;
  recT = setTimeout(() => { if (S.conn === 'off' && !S.demo && S.fg) { S.conn = 'wait'; refresh('conn'); openLink(S.tries++); } }, ms || Math.min(30000, 3000 * (S.tries + 1)));
}
/** Réglages modifiés hors ligne : envoyés dès que la carte est là. */
async function pushPending() {
  for (const k of Object.keys(S.pending)) {
    try { await request(S.pending[k]); } catch (e) { if (e.message === 'hors_ligne' || e.message === 'delai') throw e; toast(errText(e)); }
    delete S.pending[k]; store.set('pending', S.pending);
  }
}
async function afterConnect() {
  try {
    await request({ cmd: 'set_time', unix: Math.floor(Date.now() / 1000) });
    if (!S.demo) await pushPending();
    await request({ cmd: 'get_config' }, 'config'); await request({ cmd: 'get_status' }, 'status');
    await request({ cmd: 'live', on: true }); if (!isNano()) link.send({ cmd: 'get_alerts' });
  } catch (e) { toast(errText(e)); }
}
setInterval(() => { if (S.conn === 'on' && S.fg) link.send({ cmd: 'live', on: true }); }, 120000);

// ---------------------------------------------------------------- Historique : [ts, ph, redox, temp, drapeaux]
// Drapeau 8 = injection : [ts, vide, mL, secondes, 8 | pompe << 4 | 64 si manuelle | 128 si bidon rempli]
function fromWire(r) { const [ts, p, x, t, f] = r; return f & 8 ? [ts, null, x == null ? 0 : f & 128 ? x * 10 : x / 10, t == null ? 0 : t / 10, f] : [ts, p == null ? null : p / 100, x, t == null ? null : t / 10, f]; }
function decodeBatch(b64) {
  const raw = atob(b64), dv = new DataView(new ArrayBuffer(raw.length)), out = [];
  for (let i = 0; i < raw.length; i++) dv.setUint8(i, raw.charCodeAt(i));
  const g = v => v === -32768 ? null : v;
  for (let o = 0; o + 12 <= raw.length; o += 12) {
    const p = g(dv.getInt16(o + 4, true)), r = g(dv.getInt16(o + 6, true)), t = g(dv.getInt16(o + 8, true));
    out.push(fromWire([dv.getUint32(o, true), p, r, t, dv.getUint16(o + 10, true)]));
  }
  return out;
}
const toLine = r => r.map(v => v == null ? '' : v).join(';') + '\n';
function parseCsv(txt) {
  const out = [];
  for (const l of txt.split(/\r?\n/)) {
    const c = l.split(';'), ts = Number(c[0]); if (!(ts > 1e9) || c.length < 4) continue;
    const n = s => s === '' || s == null ? null : isNaN(Number(s.replace(',', '.'))) ? null : Number(s.replace(',', '.'));
    out.push([ts, n(c[1]), n(c[2]), n(c[3]), Number(c[4]) || 0]);
  }
  return out;
}
/** Ajoute des mesures sans doublon. Retourne false si l'écriture sur le téléphone a échoué. */
function addRecords(list) {
  const fresh = list.filter(r => r[0] > 1e9 && !S.keys.has(keyOf(r)) && S.keys.add(keyOf(r)));
  if (!fresh.length) return true;
  if (!S.demo && native && !native.appendHistory(fresh.map(toLine).join(''))) { fresh.forEach(r => S.keys.delete(keyOf(r))); return false; }
  return place(fresh);
}
const keyOf = r => r[4] & 8 ? 'd' + r[0] + '_' + (r[4] & 240) : r[0];
function place(all) {
  const fresh = all.filter(r => !(r[4] & 8)), ev = all.filter(r => r[4] & 8);
  if (ev.length) { for (const r of ev) S.doses.push([r[0], r[4] >> 4 & 3, r[2] || 0, r[3] || 0, r[4] & 128 ? 2 : r[4] & 64 ? 1 : 0]); S.doses.sort((a, b) => a[0] - b[0]); }
  if (!fresh.length) return true;
  const sorted = !S.hist.length || fresh[0][0] > S.hist[S.hist.length - 1][0];
  for (const r of fresh) S.hist.push(r);
  if (!sorted || fresh.length > 1) S.hist.sort((a, b) => a[0] - b[0]);
  return true;
}
function loadHistory() { S.hist = []; S.doses = []; S.keys = new Set(); const t = native ? native.readHistory() : '', all = []; for (const r of parseCsv(t)) if (!S.keys.has(keyOf(r))) { S.keys.add(keyOf(r)); all.push(r); } place(all); }
let batch = [];
function startSync() { if (S.syncing && Date.now() - S.lastSync < 120000) return; S.syncing = true; S.lastSync = Date.now(); batch = []; link.send({ cmd: 'sync_request', v: 3 }); }
function receiveBatch(d) { try { for (const r of decodeBatch(d)) batch.push(r); } catch (e) { /* compte faux : la carte gardera tout */ } }
function finishSync(n) {
  S.syncing = false; const got = batch.length, ok = got === n && addRecords(batch); batch = [];
  if (ok && n > 0) link.send({ cmd: 'sync_ack', n });       // la carte n'efface que si tout est bien écrit ici
  refresh('hist');
}

/** Le Nano ne garde pas d'historique : l'appli enregistre elle-même les mesures reçues. */
const isNano = () => !!(S.status && S.status.board === 'nano');
let lastRec = 0;
function recordLive(m, force) {
  if (!isNano() || !S.status) return; const now = Math.floor(Date.now() / 1000);
  if (!force && now - lastRec < cfg().minutes * 60) return;
  lastRec = now; if (!addRecords([[now, m.ph, m.rx, m.t, (m.pf ? 1 : 0) | (m.rf ? 2 : 0) | (cal ? 4 : 0)]])) toast('Écriture impossible sur le téléphone.');
}

// ---------------------------------------------------------------- Alertes
const ALERT = {
  ph_high: ['pH trop haut', v => 'Mesuré ' + nf(v, 2)], ph_low: ['pH trop bas', v => 'Mesuré ' + nf(v, 2)], redox_low: ['Redox trop bas', v => 'Mesuré ' + nf(v) + ' mV'], redox_high: ['Redox trop haut', v => 'Mesuré ' + nf(v) + ' mV'],
  sonde_ph: ['Sonde pH en défaut', () => 'Valeur impossible : le dosage pH est bloqué. Vérifie la prise BNC et le câblage.'], sonde_redox: ['Sonde Redox en défaut', () => 'Valeur impossible : le dosage de chlore est bloqué. Vérifie la prise BNC et le câblage.'],
  debit: ['Plus de circulation d’eau', () => 'Une injection a été coupée.']
};
PUMPS.forEach((p, i) => {
  ALERT['bidon_' + p] = ['Bidon ' + PUMP_FR[i] + ' presque vide', v => 'Il reste environ ' + nf(v) + ' mL.'];
  ALERT['sans_effet_' + p] = [PUMP_FR[i] + ' : doses sans effet', () => 'Dosage bloqué après 6 doses. Vérifie le bidon, les tuyaux et la sonde, puis débloque.'];
  ALERT['max_jour_' + p] = [PUMP_FR[i] + ' : maximum du jour atteint', () => 'Le dosage reprendra demain. Contrôle l’eau avec un test manuel.'];
});
function addAlert(m) {
  const ts = m.ts || Math.floor(Date.now() / 1000);
  if (S.alerts.some(a => a.type === m.type && Math.abs(a.ts - ts) < 5) || (m.old && !m.ts)) return;
  S.alerts.unshift({ type: m.type, v: m.value, ts }); S.alerts.sort((a, b) => b.ts - a.ts); S.alerts.length = Math.min(S.alerts.length, 200);
  if (!S.demo) store.set('alerts', S.alerts);
  if (!m.old) toast((ALERT[m.type] || [m.type])[0]);
  refresh('alerts');
}
