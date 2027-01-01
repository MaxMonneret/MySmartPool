'use strict';
let page = 'home', sub = null, metric = 0, period = 1, cal = null;
const view = $('#view');
let toastT; function toast(t) { const e = $('#toast'); e.textContent = t; e.classList.add('on'); clearTimeout(toastT); toastT = setTimeout(() => e.classList.remove('on'), 3800); }
function ask(title, body, okLabel, danger) {
  return new Promise(r => { const s = $('#sheet'); $('#sh-t').textContent = title; $('#sh-b').textContent = body; const o = $('#sh-ok'); o.textContent = okLabel; o.className = 'btn' + (danger ? ' stop' : ''); s.hidden = false; o.focus();
    const end = v => { s.hidden = true; r(v); }; o.onclick = () => end(true); $('#sh-no').onclick = () => end(false); s._end = end; });
}
async function act(btn, o, done, as) {
  if (btn) btn.disabled = true;
  try { const r = await request(o, as); if (done) toast(done); return r; } catch (e) { toast(errText(e)); return null; } finally { if (btn) btn.disabled = false; }
}
const when = ts => { const d = new Date(ts * 1000), same = d.toDateString() === new Date().toDateString(); return (same ? 'Aujourd’hui' : d.toLocaleDateString('fr-FR', { day: 'numeric', month: 'short' })) + ' à ' + d.toLocaleTimeString('fr-FR', { hour: '2-digit', minute: '2-digit' }); };
function go(p, s) { view.dataset.p = ''; if (cal && !(p === 'sub' && s === 'cal')) { if (S.conn === 'on') link.send({ cmd: 'cal_cancel', probe: cal.probe }); cal = null; keepOn(false); } if (p !== 'sub') page = p; sub = s || null; render(); view.scrollTop = 0; }
const keepOn = v => native && native.keepScreenOn(v);
window.goBack = () => { if (!$('#sheet').hidden) { $('#sheet')._end(false); return true; } if (sub) { go(page); return true; } if (page !== 'home') { go('home'); return true; } return false; };
$('#nav').onclick = e => { const b = e.target.closest('button'); if (b) go(b.dataset.p); };

// Jamais de rafraîchissement pendant un appui : le bouton Arrêter ne doit pas disparaître sous le doigt.
let held = 0; addEventListener('pointerdown', () => held = Date.now(), true); for (const t of ['click', 'pointercancel']) addEventListener(t, () => held = 0, true);
function refresh(what) {
  if ((what === 'live' || what === 'status') && held && Date.now() - held < 1500) return;
  if (S.conn === 'on' && sub === 'conn' && what === 'config') return go('home');
  $('#badge').hidden = !(S.alerts[0] && S.alerts[0].ts > S.seen);
  if (sub === 'cal') { if (what === 'live') calLive(); else if (what === 'conn' && S.conn !== 'on') render(); return; }
  if (sub === 'conn') { if (what === 'conn') render(); return; }
  if (page === 'home' && what !== 'hist') return home();
  if (page === 'hist' && what === 'hist') return hist();
  if (page === 'stats') { const f = document.activeElement; if ((what === 'hist' || what === 'conn') && !(view.contains(f) && f.tagName === 'INPUT')) stats(); return; }
  if (page === 'alerts' && what === 'alerts') return alertsPage();
  if (page === 'set') { if (what === 'status') return levels(); const f = document.activeElement; if ((what === 'config' || what === 'conn') && !(view.contains(f) && /INPUT|SELECT/.test(f.tagName))) settings(); }
}
function render() {
  for (const b of $('#nav').children) { const on = b.dataset.p === page; b.classList.toggle('on', on); on ? b.setAttribute('aria-current', 'page') : b.removeAttribute('aria-current'); }
  if (sub === 'conn') return connPage(); if (sub === 'cal') return calPage();
  ({ home, hist, stats, alerts: alertsPage, set: settings })[page]();
  $('#badge').hidden = !(S.alerts[0] && S.alerts[0].ts > S.seen);
}

// ---------------------------------------------------------------- Accueil
const bar = t => `<header class="bar">${t}</header>`;
const temp = v => v == null ? '–' : S.unit === 'F' ? nf(v * 9 / 5 + 32, 1) + ' °F' : nf(v, 1) + ' °C';
const WHY = { manuel: 'Dosage automatique arrêté.', etalonnage: 'Étalonnage en cours : dosage suspendu.', demarrage: 'La carte vient de démarrer, mesures en cours.', debit: 'Pas de circulation d’eau : dosage suspendu.', injection: 'injection en cours.', sonde: 'sonde en défaut, dosage bloqué.', non_etalonnee: 'étalonne la sonde sur 2 points pour autoriser le dosage.', ok: 'rien à corriger.', confirmation: 'écart détecté, vérification sur 1 minute.', sans_effet: 'doses sans effet, dosage bloqué.', max_jour: 'maximum du jour atteint.', bidon_vide: 'bidon vide d’après l’estimation.' };
const whyText = w => w === 'melange' ? 'mélange en cours, prochaine dose possible dans ' + Math.ceil((S.status.mix || 0) / 60) + ' min.' : WHY[w] || '';
function ago(ts) { const m = Math.floor((Date.now() / 1000 - ts) / 60); return m < 1 ? 'il y a moins d’1 min' : m < 60 ? 'il y a ' + m + ' min' : m < 1440 ? 'il y a ' + Math.floor(m / 60) + ' h' : 'le ' + new Date(ts * 1000).toLocaleDateString('fr-FR'); }
function spark(i, color) {                            // courbe des dernières 24 h
  const now = Date.now() / 1000, from = now - 86400, n = 48, bk = []; let lo = Infinity, hi = -Infinity;
  for (let k = S.hist.length - 1; k >= 0 && S.hist[k][0] > from; k--) { const r = S.hist[k]; if (r[i] == null || r[4] & i || r[4] & 4) continue; const q = Math.min(n - 1, Math.floor((r[0] - from) / 86400 * n)); (bk[q] = bk[q] || [0, 0])[0] += r[i]; bk[q][1]++; }
  const pts = []; for (let k = 0; k < n; k++) if (bk[k]) { const v = bk[k][0] / bk[k][1]; pts.push([k, v]); lo = Math.min(lo, v); hi = Math.max(hi, v); }
  if (pts.length < 2) return '<div class="spark"></div>'; const m = Math.max(hi - lo, i === 1 ? .2 : 40), c = (hi + lo) / 2;
  return `<svg class="spark" viewBox="0 0 120 40" preserveAspectRatio="none" aria-hidden="true"><path d="${pts.map((p, k) => (k ? 'L' : 'M') + (p[0] / (n - 1) * 120).toFixed(1) + ' ' + (20 - (p[1] - c) / m * 34).toFixed(1)).join('')}" fill="none" stroke="${color}" stroke-width="2" vector-effect="non-scaling-stroke" stroke-linejoin="round"/></svg>`;
}
function tile(name, v, unit, dec, lo, hi, min, max, color, fault, i) {
  const pc = x => Math.max(0, Math.min(100, (x - min) / (max - min) * 100));
  const st = v == null ? ['off', 'Pas de mesure'] : fault ? ['bad', 'Sonde en défaut'] : v > hi || v < lo ? ['bad', v > hi ? 'Trop haut' : 'Trop bas'] : ['ok', 'Idéal'];
  return `<section class="card tile"><div class="k">${name}</div><div class="val">${v == null ? '–' : nf(v, dec)}${unit ? `<small>${unit}</small>` : ''}</div><div class="state ${st[0]}">${st[1]}</div>${spark(i, color)}
  <div class="scale"><b style="left:${pc(lo)}%;width:${pc(hi) - pc(lo)}%"></b>${v == null || fault ? '' : `<i style="left:${pc(v)}%;background:${color}"></i>`}</div><div class="ends"><span>${nf(min, dec ? 1 : 0)}</span><span>${nf(max, dec ? 1 : 0)}</span></div></section>`;
}
function home() {
  const c = cfg(), on = S.conn === 'on', l = on ? S.live : null, last = S.hist[S.hist.length - 1], s = on ? S.status : null;
  const ph = l ? l.ph : last ? last[1] : null, rx = l ? l.rx : last ? last[2] : null, t = l ? l.t : last ? last[3] : null, pf = l ? l.pf : last ? last[4] & 1 : 0, rf = l ? l.rf : last ? last[4] & 2 : 0;
  const bad = ph > c.ph_high || ph < c.ph_low || rx < c.redox_low || rx > c.redox_high;
  const [cls, title] = !on ? ['off', S.conn === 'wait' ? 'Connexion…' : 'Hors ligne'] : !l ? ['off', 'Lecture des sondes…'] : pf || rf ? ['bad', 'Sonde à vérifier'] : bad ? ['bad', 'Attention requise'] : ['ok', 'Tout est OK !'];
  const sub = (l ? 'Mise à jour en direct' : last ? 'Dernière mise à jour : ' + ago(last[0]) : 'Aucune mesure pour l’instant') + (t == null ? '' : ' · Eau ' + temp(t));
  const pump = l && l.pump >= 0 ? l.pump : -1, auto = s && s.auto, stuck = s && (s.why_ph === 'sans_effet' || s.why_rx === 'sans_effet');
  const dos = on ? `<h2 class="sec">Dosage</h2><section class="card"><div class="head"><div><b>Dosage automatique</b><div class="hint">${pump >= 0 ? 'Pompe ' + PUMP_FR[pump] + ' en marche' : auto ? 'Actif, pompes à l’arrêt' : 'Arrêté'}</div></div><input type="checkbox" class="sw" id="auto" aria-label="Dosage automatique" ${auto ? 'checked' : ''}></div>
    ${auto ? `<p class="why">pH : ${whyText(s.why_ph)}<br>Redox : ${whyText(s.why_rx)}</p>` : ''}${stuck ? '<button class="btn ghost" id="unlock">Débloquer après vérification</button>' : ''}${auto || pump >= 0 ? '<button class="btn stop" id="stop">Arrêter les pompes</button>' : ''}</section>` : '';
  const calDate = d => d ? 'Étalonnée le ' + new Date(d * 1000).toLocaleDateString('fr-FR') : null, known = s || store.get('cal', null) || {};
  const probe = (k, name, n, d, f) => `<button class="prow" data-cal="${k}"><span class="em">🧪</span><span class="grow"><b>${name}</b><span class="${!on ? 'offt' : f ? 'badt' : 'okt'}">${!on ? 'Déconnectée' : f ? 'En défaut' : 'Connectée'}</span><span class="hint">${n >= 2 ? calDate(d) || 'Étalonnée' : on || n != null ? 'Étalonnage à faire' : 'Étalonnage inconnu'}</span></span><i class="dot ${!on ? 'offd' : f ? 'badd' : ''}"></i><span class="chev">›</span></button>`;
  const todo = []; const due = (n, d, name) => { if (n == null) return; const j = n < 2 || !d ? 0 : Math.ceil((d + 30 * 86400 - Date.now() / 1000) / 86400); todo.push([j, '📅', 'Étalonnage ' + name + ' recommandé', j <= 0 ? 'À faire' : j === 1 ? 'Demain' : 'Dans ' + j + ' jours']); };
  due(known.cal_ph, known.cd_ph, 'pH'); due(known.cal_rx, known.cd_rx, 'Redox'); if (s) s.rem.forEach((r, i) => { if (r < c.tank[i] * .1) todo.push([-1, '🛢️', 'Remplir le bidon ' + PUMP_FR[i], nf(r) + ' mL']); }); todo.sort((a, b) => a[0] - b[0]);
  const top = view.scrollTop;
  view.innerHTML = bar('Accueil') + `<div class="wrap"><div class="head big"><h2>Ma piscine${S.demo ? ' <span class="tag">démo</span>' : ''}</h2><button class="gear" id="gear" aria-label="Connexion à la carte"><svg viewBox="0 0 24 24"><path d="M7 7l10 10-5 4V3l5 4L7 17"/></svg></button></div>
  <section class="card water"><div><b class="t">État de l’eau</b><div class="st ${cls}">${title}</div><div class="hint">${esc(sub)}</div></div><div class="drop">💧</div></section>
  ${on ? '' : `<button class="btn" id="gc" style="margin-bottom:6px">${S.conn === 'wait' ? 'Connexion…' : 'Connecter la carte'}</button>`}
  <div class="head sech"><h2>Mesures en temps réel</h2>${on ? '<button class="btn sm" id="meas">Mesurer maintenant</button>' : ''}</div>
  <div class="two">${tile('pH', ph, '', 2, c.ph_low, c.ph_high, 6, 8.5, '#16a34a', pf, 1)}${tile('Redox', rx, 'mV', 0, c.redox_low, c.redox_high, 400, 900, '#7c3aed', rf, 2)}</div>${dos}
  <h2 class="sec">Sondes</h2><section class="card list">${probe('ph', 'Sonde pH', known.cal_ph, known.cd_ph, l && pf)}${probe('redox', 'Sonde Redox', known.cal_rx, known.cd_rx, l && rf)}</section>
  <h2 class="sec">Prochaines actions</h2><section class="card list">${todo.length ? todo.slice(0, 3).map(x => `<div class="prow"><span class="em">${x[1]}</span><span class="grow">${x[2]}</span><span class="hint">${x[3]}</span></div>`).join('') : '<div class="prow"><span class="em">📅</span><span class="grow hint">Connecte la carte pour voir ce qu’il y a à faire.</span></div>'}</section></div>`;
  view.scrollTop = top;
  $('#gear').onclick = () => go('sub', 'conn'); if ($('#gc')) $('#gc').onclick = () => go('sub', 'conn');
  view.querySelectorAll('[data-cal]').forEach(b => b.onclick = () => on ? startCal(b.dataset.cal) : toast('Connecte la carte pour étalonner la sonde.'));
  if ($('#meas')) $('#meas').onclick = async e => { if (await act(e.target, { cmd: 'measure_now' }, 'Mesure enregistrée')) { S.lastSync = 0; if (S.live) recordLive(S.live, true); act(null, { cmd: 'get_status' }, null, 'status'); } };
  if ($('#stop')) $('#stop').onclick = async e => { await act(e.target, { cmd: 'stop' }, 'Pompes arrêtées'); act(null, { cmd: 'get_status' }, null, 'status'); };
  if ($('#unlock')) $('#unlock').onclick = async e => { if (await ask('Débloquer le dosage ?', 'Vérifie d’abord que le bidon n’est pas vide, que les tuyaux sont amorcés et que la sonde est propre.', 'Débloquer')) { await act(e.target, { cmd: 'unlock' }, 'Dosage débloqué'); act(null, { cmd: 'get_status' }, null, 'status'); } };
  if ($('#auto')) $('#auto').onclick = async e => {
    e.preventDefault(); const want = !auto;
    if (want) {
      if (s && s.cal_ph < 2 && s.cal_rx < 2) return toast('Étalonne au moins une sonde avant d’activer le dosage.');
      if (!await ask('Activer le dosage automatique ?', 'À vérifier avant :\n• bidons et tuyaux raccordés au bon produit, acide et chlore séparés\n• la filtration tourne et le 12 V des pompes dépend d’elle\n• mesures confirmées par un test manuel\n• personne dans l’eau pendant les premiers essais', 'Activer')) return;
    }
    await act(null, { cmd: 'set_mode', auto: want }, want ? 'Dosage automatique activé' : 'Dosage automatique arrêté'); act(null, { cmd: 'get_status' }, null, 'status');
  };
}

// ---------------------------------------------------------------- Connexion
function connPage() {
  const on = S.conn === 'on', busy = S.conn === 'scan' || S.conn === 'wait';
  view.innerHTML = `<div class="plain"><button class="back" id="bk">‹ Retour</button><h1>Connexion</h1></div><div class="wrap" style="margin-top:12px">
  ${on ? `<section class="card"><h2>${S.demo ? 'Mode démo' : 'Carte connectée'}</h2><p class="hint" style="margin-top:4px">${S.demo ? 'Carte simulée : rien n’est enregistré.' : (S.via === 'wifi' ? 'En Wi-Fi' : 'En Bluetooth') + ' · firmware ' + esc(S.status ? S.status.fw : '…')}</p>${!S.demo && S.via === 'ble' && !isNano() ? `<p class="hint">${S.wifi ? 'Wi-Fi prêt : hors de portée du Bluetooth, l’appli passera par le Wi-Fi de la maison.' : 'Pour te connecter aussi en Wi-Fi, règle le Wi-Fi dans Paramètres.'}</p>` : ''}<button class="btn ghost" id="off">${S.demo ? 'Quitter la démo' : 'Se déconnecter'}</button></section>`
    : `<section class="card"><button class="btn" id="scan" ${busy || !native ? 'disabled' : ''}>${S.conn === 'scan' ? 'Recherche…' : S.conn === 'wait' ? 'Connexion…' : 'Rechercher en Bluetooth'}</button>${S.wifi && native && native.connectWifi ? `<button class="btn ghost" id="wf" style="margin-top:10px" ${busy ? 'disabled' : ''}>Connexion Wi-Fi</button>` : ''}
    ${S.found.map(d => `<div class="tank row"><div><b>${esc(d.name)}</b><br><span class="hint">${d.rssi > -65 ? 'Signal fort' : d.rssi > -80 ? 'Signal moyen' : 'Signal faible'}</span></div><button class="btn sm fix" data-a="${esc(d.addr)}">Connecter</button></div>`).join('')}
    ${!busy && !S.found.length ? '<p class="hint" style="margin:14px 0 0">Carte alimentée, téléphone à moins de 5 m. Une seule appli peut être connectée à la fois : ferme l’ancienne.</p>' : ''}</section>
    <section class="card"><h2>Sans carte</h2><p class="hint" style="margin-top:4px">Découvre tous les écrans avec un bassin simulé.</p><button class="btn ghost" id="demo">Essayer la démo</button></section>`}</div>`;
  $('#bk').onclick = () => go(page);
  if ($('#scan')) $('#scan').onclick = () => { S.found = []; S.conn = 'scan'; render(); native.scan(); };
  if ($('#wf')) $('#wf').onclick = () => { S.netAsked = true; S.tries = 1; S.conn = 'wait'; render(); openLink(0); };
  view.querySelectorAll('[data-a]').forEach(b => b.onclick = () => { S.conn = 'wait'; render(); native.connect(b.dataset.a); });
  if ($('#demo')) $('#demo').onclick = () => { if (native) native.disconnect(); setTimeout(() => { Demo.start(); go('home'); }, 50); };
  if ($('#off')) $('#off').onclick = () => { if (S.demo) Demo.stop(); else native.disconnect(); go(page === 'home' ? 'home' : page); };
}

// ---------------------------------------------------------------- Historique
const M = [{ n: 'pH', i: 1, d: 2, u: '', c: '#16a34a', f: 1, k: 'm-ph' }, { n: 'Redox', i: 2, d: 0, u: ' mV', c: '#7c3aed', f: 2, k: 'm-rx' }, { n: 'Température', i: 3, d: 1, u: ' °C', c: '#0284c7', f: 0, k: 'm-t' }], P = [['24h', 1, 'Dernières 24 h'], ['7 jours', 7, '7 derniers jours'], ['30 jours', 30, '30 derniers jours'], ['Tout', 0, 'Toute la période']];
const cv = v => metric === 2 && S.unit === 'F' ? v * 9 / 5 + 32 : v, unitOf = m => metric === 2 && S.unit === 'F' ? ' °F' : m.u;
function exportHist() { if (!S.hist.length && !S.doses.length) return toast('Rien à exporter.'); if (!native) return toast('Disponible dans l’appli Android.'); native.saveFile('MySmartPool ' + new Date().toISOString().slice(0, 10) + '.csv', 'unix;ph;redox_mV;eau_C;drapeaux\n' + S.hist.map(toLine).join('') + S.doses.map(d => toLine([d[0], null, +d[2].toFixed(1), +d[3].toFixed(1), 8 | d[1] << 4 | (d[4] === 1 ? 64 : d[4] === 2 ? 128 : 0)])).join('')); }
function importHist() { if (S.demo) return toast('Quitte la démo pour importer.'); if (native) native.openFile(); else toast('Disponible dans l’appli Android.'); }
function series() {
  const m = M[metric], now = Date.now() / 1000, from = P[period][1] ? now - P[period][1] * 86400 : S.hist.length ? S.hist[0][0] : now - 86400;
  let a = 0, b = S.hist.length; while (a < b) { const k = a + b >> 1; S.hist[k][0] < from ? a = k + 1 : b = k; }
  const out = []; for (let k = a; k < S.hist.length; k++) { const r = S.hist[k]; if (r[m.i] != null && !(r[4] & m.f) && !(r[4] & 4)) out.push(r); } return { from, to: now, rows: out };
}
function hist() {
  const m = M[metric], { from, to, rows } = series(); let lo = Infinity, hi = -Infinity, sum = 0; for (const r of rows) { const v = r[m.i]; if (v < lo) lo = v; if (v > hi) hi = v; sum += v; }
  view.innerHTML = bar('Historique') + `<div class="wrap"><div class="seg" id="sm">${M.map((x, i) => `<button class="${i === metric ? 'on ' + x.k : ''}" data-i="${i}">${x.n}</button>`).join('')}</div><div class="seg per" id="sp">${P.map((x, i) => `<button class="${i === period ? 'on' : ''}" data-i="${i}">${x[0]}</button>`).join('')}</div><p class="mid">${P[period][2]}</p>
  <section class="card">${rows.length > 1 ? chart(m, from, to, rows, lo, hi) : `<div class="empty">Aucune mesure sur cette période.<br>${isNano() ? 'Avec un Nano, les mesures s’enregistrent quand l’appli est ouverte.' : 'La carte enregistre même sans téléphone : l’historique arrive à la prochaine connexion.'}</div>`}</section>
  <section class="card"><h2>Statistiques</h2>${[['Minimum', lo], ['Maximum', hi], ['Moyenne', sum / rows.length]].map(x => `<div class="stat"><span>${x[0]}</span><b>${rows.length ? nf(cv(x[1]), m.d) + unitOf(m) : '–'}</b></div>`).join('')}</section>
  <p class="hint" style="text-align:center">${nf(S.hist.length)} mesures gardées sur ce téléphone.<br>Exporte-les de temps en temps depuis Paramètres.</p></div>`;
  $('#sm').onclick = e => { if (e.target.dataset.i) { metric = +e.target.dataset.i; hist(); } }; $('#sp').onclick = e => { if (e.target.dataset.i) { period = +e.target.dataset.i; hist(); } };
  const sv = $('svg.chart'); if (sv) { const mv = e => cursor(sv, e, m, from, to, rows); sv.onpointerdown = mv; sv.onpointermove = mv; }
}
const W = 340, H = 210, L = 38, R = 6, T = 24, B = 24;
function chart(m, from, to, rows, lo, hi) {
  const c = cfg(), band = metric === 0 ? [c.ph_low, c.ph_high] : metric === 1 ? [c.redox_low, c.redox_high] : null;
  let a = lo, b = hi; if (band) { a = Math.min(a, band[0]); b = Math.max(b, band[1]); } const pad = (b - a || 1) * .08; a -= pad; b += pad;
  const x = t => L + (t - from) / (to - from || 1) * (W - L - R), y = v => T + (b - v) / (b - a) * (H - T - B);
  const n = 240, bk = new Array(n); for (const r of rows) { const k = Math.min(n - 1, Math.floor((r[0] - from) / (to - from || 1) * n)); (bk[k] = bk[k] || [0, 0]); bk[k][0] += r[m.i]; bk[k][1]++; }
  const w = (to - from) / n, gap = Math.max(3, Math.ceil(3 * 3600 / w)); let d = '', prev = -99; bk.forEach((q, k) => { if (!q) return; d += (k - prev > gap ? 'M' : 'L') + x(from + (k + .5) * w).toFixed(1) + ' ' + y(q[0] / q[1]).toFixed(1); prev = k; });
  const st = [.1, .2, .5, 1, 2, 5, 10, 20, 50, 100, 200, 500].find(s => (b - a) / s <= 5) || 1000; let g = ''; for (let v = Math.ceil(a / st) * st; v <= b; v += st) g += `<line x1="${L}" x2="${W - R}" y1="${y(v)}" y2="${y(v)}" stroke="#e9edf3"/><text x="${L - 5}" y="${y(v) + 4}" text-anchor="end">${nf(cv(v), st < 1 || metric === 2 ? 1 : 0)}</text>`;
  const days = (to - from) / 86400; let xt = ''; for (let k = 0; k < 4; k++) { const t = from + (to - from) * (k + .5) / 4, dt = new Date(t * 1000); xt += `<text x="${x(t)}" y="${H - 6}" text-anchor="middle">${days <= 1.5 ? dt.toLocaleTimeString('fr-FR', { hour: '2-digit', minute: '2-digit' }) : dt.toLocaleDateString('fr-FR', { day: 'numeric', month: days > 300 ? '2-digit' : 'short', year: days > 300 ? '2-digit' : undefined })}</text>`; }
  return `<svg class="chart" viewBox="0 0 ${W} ${H}" role="img" aria-label="Courbe ${m.n}">${band ? `<rect x="${L}" width="${W - L - R}" y="${y(band[1])}" height="${y(band[0]) - y(band[1])}" fill="#e3f6ea"/>` : ''}${g}${xt}<path d="${d}" fill="none" stroke="${m.c}" stroke-width="2" stroke-linejoin="round" stroke-linecap="round"/><g id="cur" data-a="${a}" data-b="${b}"></g></svg>`;
}
function cursor(sv, e, m, from, to, rows) {
  const r = sv.getBoundingClientRect(), px = (e.clientX - r.left) / r.width * W, t = from + (px - L) / (W - L - R) * (to - from); let a = 0, b = rows.length - 1; while (a < b) { const k = a + b >> 1; rows[k][0] < t ? a = k + 1 : b = k; } if (a && t - rows[a - 1][0] < rows[a][0] - t) a--;
  const q = rows[a], g = $('#cur'), A = +g.dataset.a, Bm = +g.dataset.b, x = L + (q[0] - from) / (to - from || 1) * (W - L - R), y = T + (Bm - q[m.i]) / (Bm - A) * (H - T - B);
  g.innerHTML = `<line x1="${x}" x2="${x}" y1="${T}" y2="${H - B}" stroke="#98a2b3"/><circle cx="${x}" cy="${y}" r="4.500" fill="${m.c}" stroke="#fff" stroke-width="2"/><text x="${Math.max(L + 60, Math.min(W - 70, x))}" y="14" text-anchor="middle" style="fill:#101828;font-weight:600">${nf(cv(q[m.i]), m.d)}${unitOf(m)} · ${when(q[0])}</text>`;
}
window.onFile = s => toast(s === 'saved' ? 'Historique exporté.' : 'Fichier illisible ou écriture impossible.');
window.onImport = async b64 => {
  const raw = atob(b64); let list = parseCsv(raw);
  if (!list.length && raw.length % 16 === 0 && raw.length) {        // ancienne appli : 16 octets = date (int64) + valeur (double)
    const dv = new DataView(new ArrayBuffer(raw.length)); for (let i = 0; i < raw.length; i++) dv.setUint8(i, raw.charCodeAt(i)); const vals = []; for (let o = 0; o < raw.length; o += 16) vals.push([dv.getUint32(o, true), dv.getFloat64(o + 8, true)]);
    if (!vals.every(v => v[0] > 1e9 && isFinite(v[1]))) return toast('Format non reconnu.');
    const avg = vals.reduce((s, v) => s + v[1], 0) / vals.length, col = Math.abs(avg) > 60 ? 2 : avg > 14 ? 3 : 1;
    if (!await ask('Ancien fichier d’historique', vals.length + ' mesures, reconnues comme : ' + M[col - 1].n + '. Elles viennent de l’ancien étalonnage et restent telles quelles.', 'Importer')) return;
    list = vals.map(v => { let ts = v[0]; while (S.keys.has(ts)) ts++; const r = [ts, null, null, null, 0]; r[col] = v[1]; return r; });
  }
  if (!list.length) return toast('Aucune mesure dans ce fichier.'); const n = S.hist.length + S.doses.length; if (!addRecords(list)) return toast('Écriture impossible sur le téléphone.'); toast(nf(S.hist.length + S.doses.length - n) + ' lignes ajoutées.'); render();
};

// ---------------------------------------------------------------- Alertes
function alertsPage() {
  view.innerHTML = bar('Alertes') + `<div class="wrap"><section class="card">${S.alerts.length ? S.alerts.slice(0, 60).map(a => { const d = ALERT[a.type] || [a.type, () => '']; return `<div class="al"><b>${esc(d[0])}</b>${esc(d[1](a.v))}<br><span>${when(a.ts)}</span></div>`; }).join('') : '<p class="hint" style="margin:0">Aucune alerte. Elles s’affichent ici, même si elles sont arrivées sans le téléphone.</p>'}</section></div>`;
  if (S.alerts[0]) { S.seen = S.alerts[0].ts; if (!S.demo) store.set('seen', S.seen); } $('#badge').hidden = true;
}

// ---------------------------------------------------------------- Paramètres
const fr = v => v == null ? '' : String(+(+v).toFixed(2)).replace('.', ',');
const fld = (id, label, v, attr = 'inputmode="decimal"') => `<label class="f">${label}<input id="${id}" value="${esc(v == null ? '' : v)}" ${attr}></label>`;
const line = (id, label, v, soft) => `<label class="ln ${soft ? 'soft' : ''}"><span>${label}</span><input id="${id}" value="${esc(fr(v))}" inputmode="decimal"></label>`;
function readNum(id, lo, hi) { const e = $('#' + id), v = Number(e.value.trim().replace(',', '.')); const ok = e.value.trim() !== '' && v >= lo && v <= hi; e.classList.toggle('err', !ok); if (!ok) { toast('Valeur attendue entre ' + nf(lo, lo % 1 ? 1 : 0) + ' et ' + nf(hi, hi % 1 ? 1 : 0) + '.'); throw 0; } return v; }
/** Enregistre un réglage : dans la carte si elle est là, sinon gardé pour la prochaine connexion. */
async function saveCfg(patch, cmd) {
  S.config = Object.assign(cfg(), patch); if (!S.demo) store.set('config', S.config);
  if (S.conn === 'on') { if (!await act(null, cmd, 'Enregistré dans la carte')) act(null, { cmd: 'get_config' }, null, 'config'); }
  else { S.pending[cmd.cmd] = cmd; store.set('pending', S.pending); toast('Gardé : sera envoyé à la prochaine connexion'); }
}
const limCmd = () => { const c = cfg(); return { cmd: 'set_alerts', enabled: !!c.alerts, ph_low: +c.ph_low.toFixed(1), ph_high: +c.ph_high.toFixed(1), redox_low: c.redox_low, redox_high: c.redox_high }; };
const safCmd = () => { const c = cfg(); return { cmd: 'set_safety', mix: c.mix, maxs: c.maxs, flow_en: !!c.flow_en }; };
function dosCmd(c) { const o = { cmd: 'set_dosing', vol: c.vol };['phm', 'php', 'chl'].forEach((k, i) => { o[k] = c.rate[i]; o['f' + k] = c.flow[i]; o['t' + k] = c.tank[i]; }); return o; }
const LIM = { ph_low: ['Alerte pH bas', '<', .1, 1, ''], ph_high: ['Alerte pH haut', '>', .1, 1, ''], redox_low: ['Alerte Redox bas', '<', 10, 0, ' mV'], redox_high: ['Alerte Redox haut', '>', 10, 0, ' mV'] };
let limT;
function stepLim(k, dir) {
  const c = cfg(), d = LIM[k], ph = k.startsWith('ph'), v = +(c[k] + dir * d[2]).toFixed(1), o = Object.assign({}, c, { [k]: v });
  if (v < (ph ? 6 : 200) || v > (ph ? 8.5 : k === 'redox_low' ? 900 : 950) || o.ph_high - o.ph_low < .19 || o.redox_high - o.redox_low < 20) return toast(ph ? 'Limite atteinte : garde au moins 0,2 entre pH bas et haut.' : 'Limite atteinte : garde au moins 20 mV entre bas et haut.');
  S.config = o; $('#v-' + k).textContent = d[1] + ' ' + nf(v, d[3]) + d[4]; clearTimeout(limT); limT = setTimeout(() => saveCfg({}, limCmd()), 900);
}
const GSM = { ok: '', demarrage: 'Démarrage du modem…', sans_modem: 'Modem muet : vérifie la version de carte choisie dans le programme, et l’alimentation.', sans_sim: 'Carte SIM absente ou mal insérée. Coupe l’alimentation avant de la mettre.', pin_requis: 'La SIM demande son code PIN.', pin_refuse: 'Code PIN refusé. Vérifie-le : la carte ne réessaiera pas toute seule.', puk: 'SIM bloquée : débloque-la dans un téléphone avec le code PUK.', recherche: 'Recherche du réseau…', refuse: 'Le réseau refuse cette SIM : forfait inactif ?' };
window.onNtfyMissing = () => toast('Installe ntfy, puis reviens toucher « Recevoir sur ce téléphone ».');
function levels() { cloudText(); const s = S.conn === 'on' ? S.status : null, c = cfg(); PUMPS.forEach((p, i) => { const e = $('#lv' + i); if (!e) return; if (!s) { e.innerHTML = ''; return; } const pc = Math.max(0, Math.min(100, s.rem[i] / c.tank[i] * 100)); e.innerHTML = `<div class="barre"><b class="${pc < 10 ? 'low' : ''}" style="width:${pc}%"></b></div><span class="hint">Reste environ ${nf(s.rem[i] / 1000, 1)} L · ${nf(s.day[i])} s de pompe aujourd’hui</span>`; }); const g = $('#gsm-st'); if (g && s) g.textContent = GSM[s.gsm] === undefined ? '' : s.gsm === 'ok' ? 'Réseau ' + (s.gsmop || '4G') + ', signal ' + (s.gsmq > 19 ? 'fort' : s.gsmq > 9 ? 'moyen' : 'faible') + (s.gsmr === 1 ? '. Dernier SMS envoyé.' : s.gsmr === 2 ? '. Dernier SMS en échec, nouvel essai automatique.' : s.gsmr === 3 ? '. Limite de 30 SMS par jour atteinte.' : '.') : GSM[s.gsm]; const q = $('#pu-st'); if (q) q.textContent = !s ? '' : !s.wifi ? 'La carte n’est pas sur le Wi-Fi.' : s.push === 1 ? 'Dernière notification envoyée.' : s.push ? 'Dernier envoi en échec, nouvel essai toutes les 2 min.' : ''; const n = $('#net-st'); if (n) n.textContent = !s ? '' : s.wifi ? 'Wi-Fi connecté' + (s.mail === 1 ? ', dernier email envoyé' : s.mail === 2 ? ', dernier email en échec' : '') + (!s.sms ? '' : s.sms === 1 ? ', dernier SMS envoyé' : s.sms === 403 || s.sms === 400 ? ', SMS refusé : vérifie l’identifiant et la clé' : ', dernier SMS en échec') : c.ssid ? 'Wi-Fi non connecté' : ''; }
function settings() {
  const on = S.conn === 'on', c = cfg(), s = S.status || {}, top = view.scrollTop;
  const mins = [1, 2, 5, 10, 15, 30, 60]; if (!mins.includes(c.minutes)) mins.push(c.minutes);
  const est = i => '≈ ' + nf(c.vol * c.rate[i] / c.flow[i] * 60) + ' s';
  const prod = (i, label) => `<div class="prod">${line('r' + i, label, c.rate[i])}${line('f' + i, 'Débit pompe (mL/min)', c.flow[i], 1)}<div class="est" id="e${i}">${est(i)}</div>${line('t' + i, 'Taille du bidon (mL)', c.tank[i], 1)}<div id="lv${i}"></div><div class="row"><button class="btn ghost sm" data-fill="${i}" ${on ? '' : 'disabled'}>Bidon rempli</button><button class="btn ghost sm" data-run="${i}" ${on ? '' : 'disabled'}>Marche 60 s</button></div></div>`;
  const has4g = on && !!s.gsm;
  view.innerHTML = bar('Paramètres') + `<div class="wrap">${on ? '' : `<div class="note">Hors ligne : tes changements seront envoyés à la prochaine connexion.</div>`}
  <section class="card"><h2>Fréquence de mesure</h2><label class="ln"><span>Intervalle entre chaque mesure</span><select id="min">${mins.map(m => `<option ${m === c.minutes ? 'selected' : ''}>${m}</option>`).join('')}</select></label><div class="hint">En minutes</div></section>
  <section class="card"><h2>Alertes</h2><div class="ln"><span>Activer les alertes</span><input type="checkbox" class="sw" id="al" aria-label="Activer les alertes" ${c.alerts ? 'checked' : ''}></div>${Object.keys(LIM).map(k => { const d = LIM[k]; return `<div class="lim"><span>${d[0]}</span><b id="v-${k}">${d[1]} ${nf(c[k], d[3])}${d[4]}</b><button class="stp" data-k="${k}" data-d="-1" aria-label="${d[0]} moins">−</button><button class="stp" data-k="${k}" data-d="1" aria-label="${d[0]} plus">+</button></div>`; }).join('')}<div class="hint">Le dosage automatique corrige en dehors de ces limites.</div></section>
  <section class="card"><h2>Autres</h2><label class="ln"><span>Unités de température</span><select id="unit"><option value="C" ${S.unit === 'C' ? 'selected' : ''}>°C</option><option value="F" ${S.unit === 'F' ? 'selected' : ''}>°F</option></select></label><div class="ln" style="min-height:40px"><span>Historique des mesures</span></div><div class="row"><button class="btn ghost sm" id="ex">Exporter</button><button class="btn ghost sm" id="im">Importer</button></div></section>
  <section class="card"><h2>Mon bassin</h2><div class="hint">Valeurs à reprendre depuis l’étiquette de tes produits. ≈ : temps de pompe pour corriger 0,1 pH ou 100 mV.</div>${line('vol', 'Volume du bassin (m³)', c.vol)}${prod(0, 'Produit pH− (mL/m³ par 0,1 pt)')}${prod(1, 'Produit pH+ (mL/m³ par 0,1 pt)')}${prod(2, 'Chlore (mL/m³ par 100 mV)')}</section>
  <section class="card"><h2>Sécurité du dosage</h2>${line('mix', 'Mélange entre deux doses (min)', c.mix)}${line('maxs', 'Maximum par pompe et par jour (s)', c.maxs)}<div class="ln"><span>Contact de débit branché</span><input type="checkbox" class="sw" id="flow" aria-label="Contact de débit" ${c.flow_en ? 'checked' : ''}></div><div class="hint">Une dose seule ne dépasse jamais 30 s.</div></section>
  <section class="card"><h2>Wi-Fi & alertes email</h2>${on && isNano() ? '<div class="note">Carte Nano : pas de Wi-Fi ni d’email. Les alertes s’affichent quand l’appli est ouverte.</div></section>' : `<div class="hint" id="net-st"></div>${fld('n1', 'Nom du réseau Wi-Fi', c.ssid, 'autocapitalize="off" placeholder="MaBoxInternet"')}${fld('n2', 'Mot de passe Wi-Fi', '', 'type="password" autocomplete="off" placeholder="vide = inchangé"')}${fld('n3', 'Email qui reçoit les alertes', c.to, 'type="email"')}${fld('n4', 'Compte Gmail expéditeur', c.from, 'type="email"')}${fld('n5', 'Mot de passe d’application', '', 'type="password" autocomplete="off" placeholder="vide = inchangé"')}<div class="note bad">L’expéditeur doit être un compte Gmail. Outlook et Hotmail n’acceptent plus l’envoi par simple mot de passe, mais peuvent recevoir les alertes.</div><div class="hint" style="margin-bottom:12px">Utilise un mot de passe d’application dédié, jamais celui du compte.</div><button class="btn" id="net" ${on ? '' : 'disabled'}>${on ? 'Enregistrer dans la carte' : 'Connecte la carte pour enregistrer'}</button><button class="btn ghost" id="rep" ${on ? '' : 'disabled'} style="margin-top:10px">Envoyer un rapport maintenant</button></section>
  ${cloudCard()}
  ${on && c.topic ? `<section class="card"><h2>Notifications</h2><div class="hint">Le téléphone sonne même loin de la piscine, par l’appli gratuite ntfy. La carte doit être sur le Wi-Fi.</div><div class="ln"><span>Envoyer les alertes en notification</span><input type="checkbox" class="sw" id="pu" aria-label="Notifications" ${c.push_on ? 'checked' : ''}></div>${c.push_on ? `<button class="btn" id="pu1">Recevoir sur ce téléphone</button><button class="btn ghost" id="pu2" style="margin-top:10px">Envoyer un test</button><div class="hint" id="pu-st" style="margin-top:10px"></div><div class="hint" style="margin-top:6px;overflow-wrap:anywhere">Canal : ${esc(c.topic)}. Garde-le pour toi : il suffit pour lire tes alertes.</div>` : ''}</section>` : ''}
  ${has4g ? `<section class="card"><h2>SMS par la carte 4G</h2><div class="hint" id="gsm-st"></div><div class="hint" style="margin:6px 0 10px">La carte SIM doit être réservée à la piscine : les SMS reçus sont lus puis effacés.</div>${fld('g1', 'Numéro qui reçoit les alertes', c.gsm1, 'type="tel" placeholder="06 12 34 56 78"')}${fld('g2', 'Deuxième numéro (facultatif)', c.gsm2, 'type="tel"')}${fld('g3', 'Code PIN de la SIM', '', `type="password" inputmode="numeric" autocomplete="off" placeholder="${c.gsm_pin ? 'vide = inchangé' : 'vide si la SIM n’en a pas'}"`)}<button class="btn" id="gs">Enregistrer dans la carte</button><button class="btn ghost" id="gt" style="margin-top:10px">Envoyer un SMS de test</button><div class="hint" style="margin-top:10px">Depuis ces numéros, envoie <b>ETAT</b> pour recevoir les mesures, ou <b>STOP</b> pour arrêter les pompes. Aucun SMS ne peut démarrer une pompe.</div></section>` : ''}
  <section class="card" ${has4g ? 'hidden' : ''}><details><summary style="font-weight:600">SMS (ligne Free Mobile seulement)</summary><div class="hint" style="margin:10px 0">Gratuit avec une ligne Free Mobile : active « Notifications par SMS » dans ton espace abonné, puis recopie l’identifiant et la clé. La carte passe par le Wi-Fi.</div>${fld('m1', 'Identifiant Free Mobile', c.smsu, 'inputmode="numeric" autocomplete="off"')}${fld('m2', 'Clé du service SMS', '', 'type="password" autocomplete="off" placeholder="vide = inchangé"')}<button class="btn" id="sms" ${on ? '' : 'disabled'}>Enregistrer dans la carte</button><button class="btn ghost" id="smst" ${on ? '' : 'disabled'} style="margin-top:10px">Envoyer un SMS de test</button></details></section>`}
  <p class="hint" style="text-align:center">Appli 3.6${on ? ' · carte ' + esc(s.fw || '') : ''}</p></div>`;
  view.scrollTop = top; levels(); cloudBind();
  const num = (id, lo, hi, f) => $('#' + id).onchange = () => { try { f(readNum(id, lo, hi)); } catch (x) { if (x !== 0) throw x; } };
  $('#min').onchange = e => { const m = +e.target.value; saveCfg({ minutes: m }, { cmd: 'set_interval', minutes: m }); };
  $('#al').onchange = e => { S.config = Object.assign(cfg(), { alerts: e.target.checked }); saveCfg({}, limCmd()); };
  view.querySelectorAll('.stp').forEach(b => b.onclick = () => stepLim(b.dataset.k, +b.dataset.d));
  $('#unit').onchange = e => { S.unit = e.target.value; store.set('unit', S.unit); toast('Unité enregistrée'); };
  $('#ex').onclick = exportHist; $('#im').onclick = importHist;
  const dos = f => v => { const k = cfg(), n = { vol: k.vol, rate: k.rate.slice(), flow: k.flow.slice(), tank: k.tank.slice() }; f(n, v); saveCfg(n, dosCmd(n)); for (let i = 0; i < 3; i++) $('#e' + i).textContent = '≈ ' + nf(n.vol * n.rate[i] / n.flow[i] * 60) + ' s'; };
  num('vol', .5, 2000, dos((n, v) => n.vol = v)); for (let i = 0; i < 3; i++) { num('r' + i, .01, 500, dos((n, v) => n.rate[i] = v)); num('f' + i, .5, 2000, dos((n, v) => n.flow[i] = v)); num('t' + i, 50, 200000, dos((n, v) => n.tank[i] = v)); }
  const saf = p => { S.config = Object.assign(cfg(), p); saveCfg({}, safCmd()); };
  num('mix', 5, 240, v => saf({ mix: Math.round(v) })); num('maxs', 10, 1800, v => saf({ maxs: Math.round(v) })); $('#flow').onchange = e => saf({ flow_en: e.target.checked });
  view.querySelectorAll('[data-fill]').forEach(b => b.onclick = async () => { await act(b, { cmd: 'refill_tank', probe: PUMPS[b.dataset.fill] }, 'Niveau remis à 100 %'); act(null, { cmd: 'get_status' }, null, 'status'); });
  view.querySelectorAll('[data-run]').forEach(b => b.onclick = async () => { const i = +b.dataset.run; if (await ask('Faire tourner la pompe ' + PUMP_FR[i] + ' ?', '60 secondes, pour amorcer ou mesurer le débit.\n• tuyau de sortie dans un verre doseur, pas dans le bassin\n• gants et lunettes\nPuis note les mL obtenus dans « Débit pompe ». Pour arrêter : Accueil, Arrêter les pompes.', 'Lancer 60 s')) { if (await act(b, { cmd: 'pump', p: PUMPS[i], s: 60 }, 'Pompe en marche, arrêt dans 60 s')) { act(null, { cmd: 'get_status' }, null, 'status'); go('home'); } } });
  if ($('#net')) $('#net').onclick = async e => { const o = { cmd: 'set_network', ssid: $('#n1').value.trim(), to: $('#n3').value.trim(), from: $('#n4').value.trim(), host: 'smtp.gmail.com', port: 465 }; if (o.from && !/@(gmail|googlemail)\./i.test(o.from)) return toast('Le compte expéditeur doit être une adresse Gmail.'); if ($('#n2').value) o.wpwd = $('#n2').value; if ($('#n5').value) o.fpwd = $('#n5').value.replace(/\s/g, ''); if (await act(e.target, o, 'Wi-Fi et email enregistrés')) { document.activeElement.blur(); act(null, { cmd: 'get_config' }, null, 'config'); } };
  if ($('#gs')) $('#gs').onclick = async e => { const o = { cmd: 'set_gsm', n1: $('#g1').value.trim(), n2: $('#g2').value.trim() }; if ($('#g3').value) o.pin = $('#g3').value.trim(); if (await act(e.target, o, 'Numéros enregistrés')) { document.activeElement.blur(); act(null, { cmd: 'get_config' }, null, 'config'); } };
  if ($('#gt')) $('#gt').onclick = e => act(e.target, { cmd: 'test_gsm' }, 'SMS de test en cours d’envoi');
  if ($('#pu')) $('#pu').onchange = async e => { await act(e.target, { cmd: 'set_push', on: e.target.checked }, e.target.checked ? 'Notifications activées' : 'Notifications coupées'); document.activeElement.blur(); act(null, { cmd: 'get_config' }, null, 'config'); };
  if ($('#pu1')) $('#pu1').onclick = () => native && native.openNtfy ? native.openNtfy(c.topic) : toast('Disponible dans l’appli Android.');
  if ($('#pu2')) $('#pu2').onclick = e => act(e.target, { cmd: 'test_push' }, 'Notification en cours d’envoi');
  if ($('#sms')) $('#sms').onclick = async e => { const o = { cmd: 'set_sms', user: $('#m1').value.replace(/\s/g, '') }; if ($('#m2').value) o.key = $('#m2').value.trim(); if (await act(e.target, o, 'Réglage SMS enregistré')) { document.activeElement.blur(); act(null, { cmd: 'get_config' }, null, 'config'); } };
  if ($('#smst')) $('#smst').onclick = e => act(e.target, { cmd: 'test_sms' }, 'SMS de test en cours d’envoi');
  if ($('#rep')) $('#rep').onclick = e => act(e.target, { cmd: 'send_report_now' }, 'Rapport en cours d’envoi');
}

// ---------------------------------------------------------------- Étalonnage
const CAL = {
  ph: { t: 'Étalonnage pH', k: 'pmv', s: 'ps', refs: [7, 4], lo: 1, hi: 13, u: 'pH', how: ['Rince la sonde à l’eau claire et tamponne-la sans frotter.', 'Plonge-la dans la solution et agite doucement.', 'Attends 1 à 2 minutes que la mesure se stabilise.'] },
  redox: { t: 'Étalonnage Redox', k: 'rmv', s: 'rs', refs: [0, 470], lo: -500, hi: 1000, u: 'mV', how: [] }
};
const SHORT = ['Débranche la sonde Redox du module.', 'Relie le centre et la couronne de la prise BNC du module avec un trombone : cela fait 0 mV.', 'Attends que la mesure se stabilise.'], BUF = ['Retire le trombone et rebranche la sonde.', 'Rince-la, puis plonge-la dans la solution étalon (souvent 470 mV, lis le flacon).', 'Attends 1 à 2 minutes que la mesure se stabilise.'];
async function startCal(probe) { if (!await act(null, { cmd: 'cal_start', probe })) return; cal = { probe, step: 0, pts: [] }; keepOn(true); link.send({ cmd: 'live', on: true }); go('sub', 'cal'); }
function calPage() {
  if (!cal) return go(page); const d = CAL[cal.probe], st = cal.step;
  if (S.conn !== 'on') { view.innerHTML = '<div class="plain"><h1>Connexion perdue</h1><p>L’étalonnage est interrompu, l’ancien reste actif.</p></div><div class="wrap" style="margin-top:14px"><button class="btn" id="x">Revenir</button></div>'; $('#x').onclick = () => { cal = null; keepOn(false); go('home'); }; return; }
  const how = cal.probe === 'ph' ? d.how : st ? BUF : SHORT;
  view.innerHTML = `<div class="plain"><button class="back" id="bk">‹ Annuler</button><h1>${d.t}</h1><p>${st < 2 ? 'Point ' + (st + 1) + ' sur 2' : 'Vérification'}</p></div><div class="wrap" style="margin-top:12px">${st < 2 ? `<section class="card"><ol class="st">${how.map(x => `<li>${x}</li>`).join('')}</ol>${cal.probe === 'redox' && !st ? '' : fld('ref', 'Valeur écrite sur la solution (' + d.u + ')', fr(d.refs[st]))}</section>
  <section class="card"><div class="head"><h2>Tension lue</h2><span class="tag" id="stab">…</span></div><div class="val" id="mv">–<small>mV</small></div><button class="btn" id="cap" style="margin-top:12px" disabled>Enregistrer ce point</button></section>`
    : `<section class="card">${cal.pts.map(p => `<div class="tank head"><b>${cal.probe === 'ph' ? 'pH ' + nf(p.ref, 2) : nf(p.ref) + ' mV'}</b><span>${nf(p.mv)} mV</span></div>`).join('')}<p class="hint" style="margin-top:12px">Remets la sonde en place avant de relancer le dosage.</p><button class="btn" id="ok">Appliquer l’étalonnage</button></section>`}<div class="note ok">Les pompes sont bloquées pendant l’étalonnage.</div></div>`;
  $('#bk').onclick = () => go('home');
  if ($('#cap')) $('#cap').onclick = async e => { let ref; try { ref = cal.probe === 'redox' && !st ? 0 : readNum('ref', d.lo, d.hi); } catch (x) { return; } const r = await act(e.target, { cmd: 'cal_point', probe: cal.probe, buffer: ref }); if (r && cal) { cal.pts.push({ ref, mv: r.mv }); cal.step++; calPage(); } };
  if ($('#ok')) $('#ok').onclick = async e => { const p = cal.probe; if (await act(e.target, { cmd: 'cal_save', probe: p }, 'Étalonnage enregistré')) { cal = null; keepOn(false); act(null, { cmd: 'get_status' }, null, 'status'); go('home'); } else if (cal) { await act(null, { cmd: 'cal_start', probe: p }); cal = { probe: p, step: 0, pts: [] }; calPage(); } };
  calLive();
}
function calLive() { if (!cal || !$('#mv') || !S.live) return; const d = CAL[cal.probe], ok = !!S.live[d.s]; $('#mv').innerHTML = nf(S.live[d.k]) + '<small>mV</small>'; const t = $('#stab'); t.textContent = ok ? 'Stable' : 'Se stabilise…'; t.className = 'tag ' + (ok ? 'ok' : 'warn'); $('#cap').disabled = !ok; }

// ---------------------------------------------------------------- Départ
loadHistory(); render(); cloudPull(); if (native && S.addr) reconnectLater(400);
