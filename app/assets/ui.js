'use strict';
let page = 'home', sub = null, metric = 0, period = 1, cal = null, openSec = null;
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
function go(p, s) { if (cal && !(p === 'sub' && s === 'cal')) { if (S.conn === 'on') link.send({ cmd: 'cal_cancel', probe: cal.probe }); cal = null; keepOn(false); } if (p !== 'sub') page = p; sub = s || null; render(); view.scrollTop = 0; }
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
  if (page === 'alerts' && what === 'alerts') return alertsPage();
  if (page === 'set' && (what === 'status' || what === 'config' || what === 'conn')) { if (!view.contains(document.activeElement) || !/INPUT|SELECT/.test(document.activeElement.tagName)) { if (what === 'status') tanksOnly(); else settings(); } }
}
function render() {
  for (const b of $('#nav').children) { const on = b.dataset.p === page; b.classList.toggle('on', on); on ? b.setAttribute('aria-current', 'page') : b.removeAttribute('aria-current'); }
  if (sub === 'conn') return connPage(); if (sub === 'cal') return calPage();
  ({ home, hist, alerts: alertsPage, set: settings })[page]();
  $('#badge').hidden = !(S.alerts[0] && S.alerts[0].ts > S.seen);
}

// ---------------------------------------------------------------- Bassin
const WHY = { manuel: 'Dosage automatique arrêté.', etalonnage: 'Étalonnage en cours : dosage suspendu.', demarrage: 'La carte vient de démarrer, mesures en cours.', debit: 'Pas de circulation d’eau : dosage suspendu.', injection: 'Injection en cours.', sonde: 'Sonde en défaut : dosage bloqué.', non_etalonnee: 'Étalonne la sonde sur 2 points pour autoriser le dosage.', ok: 'Rien à corriger.', confirmation: 'Écart détecté, vérification sur 1 minute.', sans_effet: 'Doses sans effet : dosage bloqué.', max_jour: 'Maximum du jour atteint.', bidon_vide: 'Bidon vide d’après l’estimation.' };
function whyText(w) { if (w === 'melange') { const m = Math.ceil((S.status.mix || 0) / 60); return 'Mélange en cours, prochaine dose possible dans ' + m + ' min.'; } return WHY[w] || ''; }
function gauge(name, v, unit, dec, lo, hi, min, max, color, fault, why) {
  const pc = x => Math.max(0, Math.min(100, (x - min) / (max - min) * 100));
  const st = v == null ? ['', 'Pas de mesure'] : fault ? ['bad', 'Sonde en défaut'] : v > hi ? ['warn', 'Trop haut'] : v < lo ? ['warn', 'Trop bas'] : ['ok', 'Dans la plage'];
  return `<section class="card" style="--c:${color}"><div class="head"><h2>${name}</h2><span class="tag ${st[0]}">${st[1]}</span></div>
  <div class="val">${nf(v, dec)}<small>${unit}</small></div>
  <div class="scale"><b style="left:${pc(lo)}%;width:${pc(hi) - pc(lo)}%"></b>${v == null || fault ? '' : `<i style="left:${pc(v)}%"></i>`}</div>
  <div class="lbl"><span style="left:${pc(lo)}%">${nf(lo, dec ? 1 : 0)}</span><span style="left:${pc(hi)}%">${nf(hi, dec ? 1 : 0)}</span></div>${why ? `<p class="why">${why}</p>` : ''}</section>`;
}
function home() {
  const c = cfg(), on = S.conn === 'on', l = on ? S.live : null, last = S.hist[S.hist.length - 1], s = on ? S.status : null;
  const ph = l ? l.ph : last ? last[1] : null, rx = l ? l.rx : last ? last[2] : null, t = l ? l.t : last ? last[3] : null, pf = l ? l.pf : last ? last[4] & 1 : 0, rf = l ? l.rf : last ? last[4] & 2 : 0;
  let title, text;
  if (!on) { title = S.conn === 'wait' ? 'Connexion…' : 'Hors ligne'; text = last ? 'Dernière mesure : ' + when(last[0]).toLowerCase() : 'Connecte ta carte, ou essaie le mode démo.'; }
  else if (!l) { title = 'Lecture des sondes…'; text = ''; }
  else if (pf || rf) { title = pf && rf ? 'Deux sondes à vérifier' : pf ? 'Sonde pH à vérifier' : 'Sonde Redox à vérifier'; text = 'Le dosage correspondant est bloqué.'; }
  else { const b = []; if (ph > c.ph_high) b.push('pH trop haut'); if (ph < c.ph_low) b.push('pH trop bas'); if (rx < c.redox_low) b.push('Redox trop bas'); if (rx > c.redox_high) b.push('Redox trop haut'); title = b.length ? b.join(' et ') : 'Eau dans la plage'; text = t == null ? '' : 'Eau à ' + nf(t, 1) + ' °C'; }
  const pump = l && l.pump >= 0 ? l.pump : -1, auto = s && s.auto;
  const pumps = on ? `<section class="card"><div class="head"><div><h2>Dosage automatique</h2><p class="why" style="margin:2px 0 0">${pump >= 0 ? 'Pompe ' + PUMP_FR[pump] + ' en marche' : auto ? 'Actif, pompes à l’arrêt' : 'Arrêté'}</p></div><input type="checkbox" class="sw" id="auto" aria-label="Dosage automatique" ${auto ? 'checked' : ''}></div>
    ${s && (s.why_ph === 'sans_effet' || s.why_rx === 'sans_effet') ? '<button class="btn ghost" id="unlock" style="margin-top:12px">Débloquer après vérification</button>' : ''}
    ${auto || pump >= 0 ? '<button class="btn stop" id="stop" style="margin-top:12px">Arrêter les pompes</button>' : ''}</section>` : `<section class="card"><button class="btn" id="gc">${S.conn === 'wait' ? 'Connexion…' : 'Connecter la carte'}</button></section>`;
  view.innerHTML = `<div class="top"><div class="line"><span>MySmartPool${S.demo ? ' · démo' : ''}</span><button class="chip ${on ? 'on' : ''}" id="chip">${on ? 'Connecté' : S.conn === 'wait' ? 'Connexion…' : 'Hors ligne'}</button></div><h1>${title}</h1><p>${esc(text)}</p></div>
  <div class="wrap lift">${gauge('pH', ph, '', 2, c.ph_low, c.ph_high, 6, 8.6, '#1366e0', pf, s && auto ? whyText(s.why_ph) : '')}${gauge('Redox', rx, 'mV', 0, c.redox_low, c.redox_high, 300, 900, '#7c3aed', rf, s && auto ? whyText(s.why_rx) : '')}${pumps}</div>`;
  $('#chip').onclick = () => go('sub', 'conn'); if ($('#gc')) $('#gc').onclick = () => go('sub', 'conn');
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
  ${on ? `<section class="card"><h2>${S.demo ? 'Mode démo' : 'Carte connectée'}</h2><p class="hint" style="margin-top:4px">${S.demo ? 'Carte simulée : rien n’est enregistré.' : 'Firmware ' + esc(S.status ? S.status.fw : '…')}</p><button class="btn ghost" id="off">${S.demo ? 'Quitter la démo' : 'Se déconnecter'}</button></section>`
    : `<section class="card"><button class="btn" id="scan" ${busy || !native ? 'disabled' : ''}>${S.conn === 'scan' ? 'Recherche…' : S.conn === 'wait' ? 'Connexion…' : 'Rechercher la carte'}</button>
    ${S.found.map(d => `<div class="tank row"><div><b>${esc(d.name)}</b><br><span class="hint">${d.rssi > -65 ? 'Signal fort' : d.rssi > -80 ? 'Signal moyen' : 'Signal faible'}</span></div><button class="btn sm fix" data-a="${esc(d.addr)}">Connecter</button></div>`).join('')}
    ${!busy && !S.found.length ? '<p class="hint" style="margin:14px 0 0">Carte alimentée, téléphone à moins de 5 m. Une seule appli peut être connectée à la fois : ferme l’ancienne.</p>' : ''}</section>
    <section class="card"><h2>Sans carte</h2><p class="hint" style="margin-top:4px">Découvre tous les écrans avec un bassin simulé.</p><button class="btn ghost" id="demo">Essayer la démo</button></section>`}</div>`;
  $('#bk').onclick = () => go(page);
  if ($('#scan')) $('#scan').onclick = () => { S.found = []; S.conn = 'scan'; render(); native.scan(); };
  view.querySelectorAll('[data-a]').forEach(b => b.onclick = () => { S.conn = 'wait'; render(); native.connect(b.dataset.a); });
  if ($('#demo')) $('#demo').onclick = () => { if (native) native.disconnect(); setTimeout(() => { Demo.start(); go('home'); }, 50); };
  if ($('#off')) $('#off').onclick = () => { if (S.demo) Demo.stop(); else native.disconnect(); go(page === 'home' ? 'home' : page); };
}

// ---------------------------------------------------------------- Historique
const M = [{ n: 'pH', i: 1, d: 2, u: '', c: '#1366e0', f: 1 }, { n: 'Redox', i: 2, d: 0, u: ' mV', c: '#7c3aed', f: 2 }, { n: 'Eau', i: 3, d: 1, u: ' °C', c: '#0e7490', f: 0 }], P = [['24 h', 1], ['7 j', 7], ['30 j', 30], ['Tout', 0]];
function series() {
  const m = M[metric], now = Date.now() / 1000, from = P[period][1] ? now - P[period][1] * 86400 : S.hist.length ? S.hist[0][0] : now - 86400;
  let a = 0, b = S.hist.length; while (a < b) { const k = a + b >> 1; S.hist[k][0] < from ? a = k + 1 : b = k; }
  const out = []; for (let k = a; k < S.hist.length; k++) { const r = S.hist[k]; if (r[m.i] != null && !(r[4] & m.f) && !(r[4] & 4)) out.push(r); } return { from, to: now, rows: out };
}
function hist() {
  const m = M[metric], { from, to, rows } = series(); let lo = Infinity, hi = -Infinity, sum = 0; for (const r of rows) { const v = r[m.i]; if (v < lo) lo = v; if (v > hi) hi = v; sum += v; }
  view.innerHTML = `<div class="plain"><h1>Historique</h1></div><div class="wrap" style="margin-top:12px"><div class="seg" id="sm">${M.map((x, i) => `<button class="${i === metric ? 'on' : ''}" data-i="${i}">${x.n}</button>`).join('')}</div><div class="seg" id="sp">${P.map((x, i) => `<button class="${i === period ? 'on' : ''}" data-i="${i}">${x[0]}</button>`).join('')}</div>
  <section class="card">${rows.length > 1 ? chart(m, from, to, rows, lo, hi) + `<div class="stats"><div>Minimum<b>${nf(lo, m.d)}${m.u}</b></div><div>Moyenne<b>${nf(sum / rows.length, m.d)}${m.u}</b></div><div>Maximum<b>${nf(hi, m.d)}${m.u}</b></div></div>` : '<p class="hint" style="margin:0">Aucune mesure sur cette période. La carte enregistre même sans téléphone ; l’historique arrive à la prochaine connexion.</p>'}</section>
  <section class="card"><h2>${nf(S.hist.length)} mesures gardées sur ce téléphone</h2><p class="hint" style="margin:4px 0 12px">Exporte de temps en temps : désinstaller l’appli efface l’historique.</p><div class="row"><button class="btn ghost" id="ex">Exporter</button><button class="btn ghost" id="im">Importer</button></div></section></div>`;
  $('#sm').onclick = e => { if (e.target.dataset.i) { metric = +e.target.dataset.i; hist(); } }; $('#sp').onclick = e => { if (e.target.dataset.i) { period = +e.target.dataset.i; hist(); } };
  $('#ex').onclick = () => { if (!S.hist.length) return toast('Rien à exporter.'); if (!native) return toast('Disponible dans l’appli Android.'); native.saveFile('MySmartPool ' + new Date().toISOString().slice(0, 10) + '.csv', 'unix;ph;redox_mV;eau_C;drapeaux\n' + S.hist.map(toLine).join('')); };
  $('#im').onclick = () => { if (S.demo) return toast('Quitte la démo pour importer.'); if (native) native.openFile(); };
  const sv = $('svg.chart'); if (sv) { const mv = e => cursor(sv, e, m, from, to, rows); sv.onpointerdown = mv; sv.onpointermove = mv; }
}
const W = 340, H = 210, L = 38, R = 6, T = 24, B = 24;
function chart(m, from, to, rows, lo, hi) {
  const c = cfg(), band = metric === 0 ? [c.ph_low, c.ph_high] : metric === 1 ? [c.redox_low, c.redox_high] : null;
  let a = lo, b = hi; if (band) { a = Math.min(a, band[0]); b = Math.max(b, band[1]); } const pad = (b - a || 1) * .08; a -= pad; b += pad;
  const x = t => L + (t - from) / (to - from || 1) * (W - L - R), y = v => T + (b - v) / (b - a) * (H - T - B);
  const n = 240, bk = new Array(n); for (const r of rows) { const k = Math.min(n - 1, Math.floor((r[0] - from) / (to - from || 1) * n)); (bk[k] = bk[k] || [0, 0]); bk[k][0] += r[m.i]; bk[k][1]++; }
  const w = (to - from) / n, gap = Math.max(3, Math.ceil(3 * 3600 / w)); let d = '', prev = -99; bk.forEach((q, k) => { if (!q) return; d += (k - prev > gap ? 'M' : 'L') + x(from + (k + .5) * w).toFixed(1) + ' ' + y(q[0] / q[1]).toFixed(1); prev = k; });
  const st = [.1, .2, .5, 1, 2, 5, 10, 20, 50, 100, 200, 500].find(s => (b - a) / s <= 5) || 1000; let g = ''; for (let v = Math.ceil(a / st) * st; v <= b; v += st) g += `<line x1="${L}" x2="${W - R}" y1="${y(v)}" y2="${y(v)}" stroke="#e9edf3"/><text x="${L - 5}" y="${y(v) + 4}" text-anchor="end">${nf(v, st < 1 ? 1 : 0)}</text>`;
  const days = (to - from) / 86400; let xt = ''; for (let k = 0; k < 4; k++) { const t = from + (to - from) * (k + .5) / 4, dt = new Date(t * 1000); xt += `<text x="${x(t)}" y="${H - 6}" text-anchor="middle">${days <= 1.5 ? dt.toLocaleTimeString('fr-FR', { hour: '2-digit', minute: '2-digit' }) : dt.toLocaleDateString('fr-FR', { day: 'numeric', month: days > 300 ? '2-digit' : 'short', year: days > 300 ? '2-digit' : undefined })}</text>`; }
  return `<svg class="chart" viewBox="0 0 ${W} ${H}" role="img" aria-label="Courbe ${m.n}">${band ? `<rect x="${L}" width="${W - L - R}" y="${y(band[1])}" height="${y(band[0]) - y(band[1])}" fill="#e3f6ea"/>` : ''}${g}${xt}<path d="${d}" fill="none" stroke="${m.c}" stroke-width="2" stroke-linejoin="round" stroke-linecap="round"/><g id="cur" data-a="${a}" data-b="${b}"></g></svg>`;
}
function cursor(sv, e, m, from, to, rows) {
  const r = sv.getBoundingClientRect(), px = (e.clientX - r.left) / r.width * W, t = from + (px - L) / (W - L - R) * (to - from); let a = 0, b = rows.length - 1; while (a < b) { const k = a + b >> 1; rows[k][0] < t ? a = k + 1 : b = k; } if (a && t - rows[a - 1][0] < rows[a][0] - t) a--;
  const q = rows[a], g = $('#cur'), A = +g.dataset.a, Bm = +g.dataset.b, x = L + (q[0] - from) / (to - from || 1) * (W - L - R), y = T + (Bm - q[m.i]) / (Bm - A) * (H - T - B);
  g.innerHTML = `<line x1="${x}" x2="${x}" y1="${T}" y2="${H - B}" stroke="#98a2b3"/><circle cx="${x}" cy="${y}" r="4.500" fill="${m.c}" stroke="#fff" stroke-width="2"/><text x="${Math.max(L + 60, Math.min(W - 70, x))}" y="14" text-anchor="middle" style="fill:#101828;font-weight:600">${nf(q[m.i], m.d)}${m.u} · ${when(q[0])}</text>`;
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
  if (!list.length) return toast('Aucune mesure dans ce fichier.'); const n = S.hist.length; if (!addRecords(list)) return toast('Écriture impossible sur le téléphone.'); toast(nf(S.hist.length - n) + ' mesures ajoutées.'); render();
};

// ---------------------------------------------------------------- Alertes
function alertsPage() {
  view.innerHTML = `<div class="plain"><h1>Alertes</h1></div><div class="wrap" style="margin-top:12px"><section class="card">${S.alerts.length ? S.alerts.slice(0, 60).map(a => { const d = ALERT[a.type] || [a.type, () => '']; return `<div class="al"><b>${esc(d[0])}</b>${esc(d[1](a.v))}<br><span>${when(a.ts)}</span></div>`; }).join('') : '<p class="hint" style="margin:0">Aucune alerte. Elles s’affichent ici, même si elles sont arrivées sans le téléphone.</p>'}</section></div>`;
  if (S.alerts[0]) { S.seen = S.alerts[0].ts; if (!S.demo) store.set('seen', S.seen); } $('#badge').hidden = true;
}

// ---------------------------------------------------------------- Réglages
const fld = (id, label, v, attr = 'inputmode="decimal"') => `<label class="f">${label}<input id="${id}" value="${esc(v == null ? '' : v)}" ${attr}></label>`;
const fr = v => v == null ? '' : String(+(+v).toFixed(2)).replace('.', ',');
function readNum(id, lo, hi) { const e = $('#' + id), v = Number(e.value.trim().replace(',', '.')); const ok = e.value.trim() !== '' && v >= lo && v <= hi; e.classList.toggle('err', !ok); if (!ok) { toast('Valeur attendue entre ' + nf(lo, lo % 1 ? 1 : 0) + ' et ' + nf(hi, hi % 1 ? 1 : 0) + '.'); e.focus(); throw 0; } return v; }
const sec = (id, t, d, body) => `<details class="card" id="${id}" ${openSec === id ? 'open' : ''}><summary><div><strong>${t}</strong><span>${d}</span></div></summary><div class="in">${body}</div></details>`;
function tanks() { const c = cfg(), r = S.status ? S.status.rem : [0, 0, 0], d = S.status ? S.status.day : [0, 0, 0], tk = c.tank || [5000, 5000, 5000];
  return PUMPS.map((p, i) => { const pc = Math.max(0, Math.min(100, r[i] / tk[i] * 100)); return `<div class="tank"><div class="head"><b>${PUMP_FR[i]}</b><span>${nf(r[i] / 1000, 1)} L estimés</span></div><div class="bar"><b class="${pc < 10 ? 'low' : ''}" style="width:${pc}%"></b></div><p class="hint">${nf(d[i])} s de pompe aujourd’hui, sur ${nf(c.maxs || 300)} s autorisées</p><div class="row"><button class="btn ghost sm" data-fill="${p}">Bidon rempli</button><button class="btn ghost sm" data-run="${i}">Marche 60 s</button></div></div>`; }).join(''); }
function tanksOnly() { const e = $('#tanks'); if (e) { e.innerHTML = tanks(); bindTanks(); } }
function bindTanks() {
  view.querySelectorAll('[data-fill]').forEach(b => b.onclick = async () => { await act(b, { cmd: 'refill_tank', probe: b.dataset.fill }, 'Niveau remis à 100 %'); act(null, { cmd: 'get_status' }, null, 'status'); });
  view.querySelectorAll('[data-run]').forEach(b => b.onclick = async () => { const i = +b.dataset.run; if (await ask('Faire tourner la pompe ' + PUMP_FR[i] + ' ?', '60 secondes, pour amorcer ou mesurer le débit.\n• tuyau de sortie dans un verre doseur, pas dans le bassin\n• gants et lunettes\nPuis note les mL obtenus dans « Débit », rubrique Bassin et produits.', 'Lancer 60 s')) { const r = await act(b, { cmd: 'pump', p: PUMPS[i], s: 60 }, 'Pompe en marche, arrêt dans 60 s'); if (r) act(null, { cmd: 'get_status' }, null, 'status'); } });
}
function settings() {
  const on = S.conn === 'on', c = cfg(), s = S.status || {}; const head = `<div class="plain"><h1>Réglages</h1></div><div class="wrap" style="margin-top:12px">`;
  if (!on || !S.config) { view.innerHTML = head + '<div class="note">Les réglages sont dans la carte. Connecte-toi pour les voir et les modifier.</div><button class="btn" id="gc">Connecter la carte</button></div>'; $('#gc').onclick = () => go('sub', 'conn'); return; }
  const calTxt = (n, d) => n >= 2 ? '2 points' + (d ? ', ' + when(d).split(' à ')[0].toLowerCase() : '') : 'à faire';
  const rate = c.rate || [10, 10, 15], flow = c.flow || [80, 80, 80], tk = c.tank || [5000, 5000, 5000];
  view.innerHTML = head + sec('s-cal', 'Étalonnage des sondes', 'pH : ' + calTxt(s.cal_ph, s.cd_ph) + ' · Redox : ' + calTxt(s.cal_rx, s.cd_rx), '<p class="hint">À refaire environ une fois par mois. Sans étalonnage sur 2 points, la carte ne dose pas.</p><div class="row"><button class="btn" data-cal="ph">Sonde pH</button><button class="btn" data-cal="redox">Sonde Redox</button></div>')
  + sec('s-lim', 'Plages et alertes', `pH ${nf(c.ph_low, 1)} à ${nf(c.ph_high, 1)} · Redox ${nf(c.redox_low)} à ${nf(c.redox_high)} mV`, `<div class="row">${fld('a1', 'pH minimum', fr(c.ph_low))}${fld('a2', 'pH maximum', fr(c.ph_high))}</div><div class="row">${fld('a3', 'Redox minimum (mV)', fr(c.redox_low))}${fld('a4', 'Redox maximum (mV)', fr(c.redox_high))}</div>${fld('a5', 'Une mesure enregistrée toutes les (min)', c.minutes)}<div class="head" style="margin-bottom:14px"><span>M’alerter (appli et email)</span><input type="checkbox" class="sw" id="a6" aria-label="Alertes" ${c.alerts ? 'checked' : ''}></div><button class="btn" id="save-lim">Enregistrer</button>`)
  + sec('s-pmp', 'Pompes et bidons', 'Niveaux, amorçage, débit', `<div id="tanks">${tanks()}</div>`)
  + sec('s-dos', 'Bassin et produits', c.dosing ? nf(c.vol, c.vol % 1 ? 1 : 0) + ' m³' : 'à régler : doses fixes de 3 s en attendant', `${fld('d0', 'Volume du bassin (m³)', fr(c.vol))}<p class="hint">Les quantités de produit sont sur l’étiquette du bidon.</p>${PUMP_FR.map((n, i) => `<h2 style="margin:6px 0 8px">${n}</h2>${fld('r' + i, i < 2 ? 'Produit pour 0,1 pH (mL par m³)' : 'Produit pour 100 mV (mL par m³)', fr(rate[i]))}<div class="row">${fld('f' + i, 'Débit (mL/min)', fr(flow[i]))}${fld('t' + i, 'Bidon (mL)', fr(tk[i]))}</div>`).join('')}<button class="btn" id="save-dos">Enregistrer</button>`)
  + sec('s-saf', 'Sécurité du dosage', `${nf(c.maxs)} s max par jour et par pompe`, `${fld('m1', 'Temps de mélange entre deux doses (min, 5 à 240)', c.mix)}${fld('m2', 'Maximum par pompe et par jour (secondes, 10 à 1800)', c.maxs)}<p class="hint">À 80 mL/min, 300 s font 400 mL. Une dose seule est toujours limitée à 30 s.</p><div class="head" style="margin-bottom:14px"><span>Contact de débit branché</span><input type="checkbox" class="sw" id="m3" aria-label="Contact de débit" ${c.flow_en ? 'checked' : ''}></div><button class="btn" id="save-saf">Enregistrer</button>`)
  + sec('s-net', 'Wi-Fi et emails', s.wifi ? 'Wi-Fi connecté' + (s.mail === 1 ? ', dernier email envoyé' : s.mail === 2 ? ', dernier email en échec' : '') : c.ssid ? 'Wi-Fi non connecté' : 'facultatif', `${fld('n1', 'Nom du Wi-Fi (2,4 GHz)', c.ssid, 'autocapitalize="off"')}${fld('n2', 'Mot de passe du Wi-Fi', '', 'type="password" autocomplete="off" placeholder="laisser vide = inchangé"')}${fld('n3', 'Recevoir les alertes à', c.to, 'type="email"')}${fld('n4', 'Compte Gmail qui envoie', c.from, 'type="email"')}${fld('n5', 'Mot de passe d’application Gmail', '', 'type="password" autocomplete="off" placeholder="laisser vide = inchangé"')}<p class="hint">Crée un compte Gmail réservé aux alertes : son mot de passe est stocké dans la carte. Rapport chaque vendredi à 18 h.</p><button class="btn" id="save-net">Enregistrer</button><button class="btn ghost" id="test-net" style="margin-top:10px">Envoyer un rapport maintenant</button>`)
  + `<p class="hint" style="text-align:center;margin-top:16px">Appli 3.0 · carte ${esc(s.fw || '')}</p></div>`;
  view.querySelectorAll('details').forEach(d => d.ontoggle = () => { if (d.open) openSec = d.id; else if (openSec === d.id) openSec = null; });
  view.querySelectorAll('[data-cal]').forEach(b => b.onclick = () => startCal(b.dataset.cal)); bindTanks();
  const save = (id, f) => $('#' + id).onclick = async e => { try { await f(e.target); } catch (x) { if (x !== 0) throw x; } }; const reload = () => { document.activeElement.blur(); act(null, { cmd: 'get_config' }, null, 'config'); };
  save('save-lim', async b => { const o = { cmd: 'set_alerts', enabled: $('#a6').checked, ph_low: readNum('a1', 6, 8.5), ph_high: readNum('a2', 6, 8.5), redox_low: readNum('a3', 200, 900), redox_high: readNum('a4', 200, 950) }, m = readNum('a5', 1, 1440); if (await act(b, o) && await act(b, { cmd: 'set_interval', minutes: Math.round(m) }, 'Plages enregistrées')) reload(); });
  save('save-dos', async b => { const o = { cmd: 'set_dosing', vol: readNum('d0', .5, 2000) };['phm', 'php', 'chl'].forEach((k, i) => { o[k] = readNum('r' + i, .01, 500); o['f' + k] = readNum('f' + i, .5, 2000); o['t' + k] = readNum('t' + i, 50, 200000); }); if (await act(b, o, 'Bassin et produits enregistrés')) reload(); });
  save('save-saf', async b => { if (await act(b, { cmd: 'set_safety', mix: Math.round(readNum('m1', 5, 240)), maxs: Math.round(readNum('m2', 10, 1800)), flow_en: $('#m3').checked }, 'Sécurité enregistrée')) reload(); });
  save('save-net', async b => { const o = { cmd: 'set_network', ssid: $('#n1').value.trim(), to: $('#n3').value.trim(), from: $('#n4').value.trim(), host: 'smtp.gmail.com', port: 465 }; if ($('#n2').value) o.wpwd = $('#n2').value; if ($('#n5').value) o.fpwd = $('#n5').value.replace(/\s/g, ''); if (await act(b, o, 'Wi-Fi et email enregistrés')) reload(); });
  save('test-net', async b => act(b, { cmd: 'send_report_now' }, 'Rapport en cours d’envoi'));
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
  if (S.conn !== 'on') { view.innerHTML = '<div class="plain"><h1>Connexion perdue</h1><p>L’étalonnage est interrompu, l’ancien reste actif.</p></div><div class="wrap" style="margin-top:14px"><button class="btn" id="x">Revenir</button></div>'; $('#x').onclick = () => { cal = null; keepOn(false); go('set'); }; return; }
  const how = cal.probe === 'ph' ? d.how : st ? BUF : SHORT;
  view.innerHTML = `<div class="plain"><button class="back" id="bk">‹ Annuler</button><h1>${d.t}</h1><p>${st < 2 ? 'Point ' + (st + 1) + ' sur 2' : 'Vérification'}</p></div><div class="wrap" style="margin-top:12px">${st < 2 ? `<section class="card"><ol class="st">${how.map(x => `<li>${x}</li>`).join('')}</ol>${cal.probe === 'redox' && !st ? '' : fld('ref', 'Valeur écrite sur la solution (' + d.u + ')', fr(d.refs[st]))}</section>
  <section class="card"><div class="head"><h2>Tension lue</h2><span class="tag" id="stab">…</span></div><div class="val" id="mv">–<small>mV</small></div><button class="btn" id="cap" style="margin-top:12px" disabled>Enregistrer ce point</button></section>`
    : `<section class="card">${cal.pts.map(p => `<div class="tank head"><b>${cal.probe === 'ph' ? 'pH ' + nf(p.ref, 2) : nf(p.ref) + ' mV'}</b><span>${nf(p.mv)} mV</span></div>`).join('')}<p class="hint" style="margin-top:12px">Remets la sonde en place avant de relancer le dosage.</p><button class="btn" id="ok">Appliquer l’étalonnage</button></section>`}<div class="note ok">Les pompes sont bloquées pendant l’étalonnage.</div></div>`;
  $('#bk').onclick = () => go('set');
  if ($('#cap')) $('#cap').onclick = async e => { let ref; try { ref = cal.probe === 'redox' && !st ? 0 : readNum('ref', d.lo, d.hi); } catch (x) { return; } const r = await act(e.target, { cmd: 'cal_point', probe: cal.probe, buffer: ref }); if (r && cal) { cal.pts.push({ ref, mv: r.mv }); cal.step++; calPage(); } };
  if ($('#ok')) $('#ok').onclick = async e => { const p = cal.probe; if (await act(e.target, { cmd: 'cal_save', probe: p }, 'Étalonnage enregistré')) { cal = null; keepOn(false); act(null, { cmd: 'get_status' }, null, 'status'); openSec = 's-cal'; go('set'); } else if (cal) { await act(null, { cmd: 'cal_start', probe: p }); cal = { probe: p, step: 0, pts: [] }; calPage(); } };
  calLive();
}
function calLive() { if (!cal || !$('#mv') || !S.live) return; const d = CAL[cal.probe], ok = !!S.live[d.s]; $('#mv').innerHTML = nf(S.live[d.k]) + '<small>mV</small>'; const t = $('#stab'); t.textContent = ok ? 'Stable' : 'Se stabilise…'; t.className = 'tag ' + (ok ? 'ok' : 'warn'); $('#cap').disabled = !ok; }

// ---------------------------------------------------------------- Départ
loadHistory(); render(); if (native && S.addr) reconnectLater(400);
