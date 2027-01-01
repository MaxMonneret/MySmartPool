'use strict';
// ---------------------------------------------------------------- Suivi en ligne (base Supabase) : lecture seule depuis l'appli
const CLOUD = { url: 'https://mbvxifhcwzwousaonkzb.supabase.co/rest/v1/rpc/msp_lecture', key: 'sb_publishable_BdUUGhnu4XRLFQnFrXugtA_JCpBJXAz' };   // clé publique : rien n'est lisible sans le code du bassin
const cloud = { code: store.get('cloud', ''), ts: store.get('cloudTs', 0), st: store.get('cloudSt', null), err: '', busy: false };
const codeOk = c => /^[A-Z2-9]{4}(-[A-Z2-9]{4}){4}$/.test(c);
async function cloudCall(code, from) {
  const ctl = new AbortController(), t = setTimeout(() => ctl.abort(), 20000);
  try {
    const r = await fetch(CLOUD.url, { method: 'POST', signal: ctl.signal, headers: { apikey: CLOUD.key, 'Content-Type': 'application/json' }, body: JSON.stringify({ p_code: code, p_depuis: from }) });
    if (r.status === 401 || r.status === 403) throw new Error('code'); if (!r.ok) throw new Error('reseau'); return await r.json();
  } catch (e) { throw new Error(e.message === 'code' ? 'code' : 'reseau'); } finally { clearTimeout(t); }
}
function near(ts) { let a = 0, b = S.hist.length; while (a < b) { const k = a + b >> 1; S.hist[k][0] < ts - 600 ? a = k + 1 : b = k; } return a < S.hist.length && S.hist[a][0] <= ts + 60; }
/** Récupère ce que la carte a envoyé. Les moyennes sont ignorées là où le téléphone a déjà les mesures détaillées. */
async function cloudPull() {
  if (!cloud.code || cloud.busy || S.demo) return; cloud.busy = true; let n = 0;
  try {
    for (let page = 0; page < 60; page++) {
      const code = cloud.code, d = await cloudCall(code, cloud.ts); if (S.demo || code !== cloud.code) break;
      const rows = d.lignes.map(fromWire), add = rows.filter(r => r[4] & 8 || !near(r[0])); if (!addRecords(add)) { cloud.err = 'ecriture'; break; }
      n += add.length; cloud.err = ''; cloud.st = { vu: d.vu, rem: d.rem, auto: d.auto, fw: d.fw }; store.set('cloudSt', cloud.st);
      if (rows.length) store.set('cloudTs', cloud.ts = rows[rows.length - 1][0]); if (!d.suite) break;
    }
  } catch (e) { cloud.err = e.message; } finally { cloud.busy = false; }
  if (n) { refresh('hist'); if (S.conn !== 'on') refresh('conn'); } cloudText();
}
setInterval(() => { if (S.fg) cloudPull(); }, 600000);
function cloudText() {
  const e = $('#cl-st'); if (!e) return; const on = S.conn === 'on' && !S.demo, s = S.status, t = [];
  if (!cloud.code) t.push('Pas encore activé.');
  else t.push(cloud.err === 'code' ? 'Code refusé.' : cloud.err ? 'Pas d’accès à internet pour l’instant.' : cloud.st && cloud.st.vu ? 'Dernier envoi de la carte : ' + ago(cloud.st.vu) + '.' : 'La carte n’a encore rien envoyé.');
  if (on && s && cloud.code) t.push(s.cloud === undefined ? 'Programme de la carte trop ancien : installe la version 3.5.' : !s.wifi ? 'La carte n’est pas sur le Wi-Fi.' : s.cloud === 2 ? 'La carte a un mauvais code.' : s.cloud && s.cloud !== 1 ? 'Envoi en échec, nouvel essai toutes les 10 min.' : '', s.cloudq > 3 ? nf(s.cloudq) + ' lignes en attente d’envoi.' : '');
  e.textContent = t.filter(Boolean).join(' ');
}
function cloudCard() {
  const on = S.conn === 'on', c = cfg();
  if (on && isNano()) return '<section class="card"><h2>Suivi en ligne</h2><div class="hint">Le Nano n’a pas de Wi-Fi : les stats viennent seulement des moments où l’appli est ouverte.</div></section>';
  return `<section class="card"><h2>Suivi en ligne</h2><div class="hint">La carte envoie ses mesures et ses injections par le Wi-Fi. Tu les retrouves partout, même après un changement de téléphone.</div>${cloud.code ? `<div class="ln"><span>La carte envoie ses données</span><input type="checkbox" class="sw" id="cl-on" aria-label="Envoi en ligne" ${c.cloud_on ? 'checked' : ''} ${on ? '' : 'disabled'}></div>` : ''}<div class="hint" id="cl-st"></div>${fld('cl-code', cloud.code ? 'Changer de code' : 'Code de ta piscine', '', 'autocapitalize="characters" autocomplete="off" spellcheck="false" placeholder="ABCD-EFGH-JKMN-PQRS-TUVW"')}<button class="btn" id="cl-ok">${cloud.code ? 'Enregistrer le nouveau code' : 'Activer'}</button>${cloud.code ? '<button class="btn ghost" id="cl-off" style="margin-top:10px">Retirer le code de ce téléphone</button>' : ''}<div class="hint" style="margin-top:10px">Ce code suffit pour lire tes mesures : garde-le pour toi. Il ne permet pas de commander les pompes.</div></section>`;
}
function cloudBind() {
  cloudText(); if (!$('#cl-ok')) return;
  const send = (on, code) => { const o = { cmd: 'set_cloud', on }; if (code) o.code = code; return o; };
  $('#cl-ok').onclick = async e => {
    if (S.demo) return toast('Quitte la démo pour activer le suivi.');
    const code = $('#cl-code').value.toUpperCase().replace(/[^A-Z0-9]/g, '').replace(/(.{4})(?=.)/g, '$1-'); if (!codeOk(code)) return toast('Le code fait 20 caractères, par groupes de 4.');
    e.target.disabled = true; try { await cloudCall(code, Math.floor(Date.now() / 1000)); } catch (x) { e.target.disabled = false; return toast(x.message === 'code' ? 'Code inconnu. Vérifie chaque caractère.' : 'Pas d’accès à internet : réessaie.'); }
    if (code !== cloud.code) { cloud.ts = 0; cloud.st = null; store.set('cloudTs', 0); store.set('cloudSt', null); } cloud.code = code; cloud.err = ''; store.set('cloud', code); document.activeElement.blur();
    if (S.conn === 'on' && !S.demo) { if (await act(null, send(true, code), 'Suivi en ligne activé')) act(null, { cmd: 'get_config' }, null, 'config'); } else { S.pending.set_cloud = send(true, code); store.set('pending', S.pending); toast('Code accepté. La carte le recevra à la prochaine connexion.'); }
    settings(); cloudPull();
  };
  if ($('#cl-on')) $('#cl-on').onchange = async e => { await act(e.target, send(e.target.checked, cloud.code), e.target.checked ? 'Envoi activé' : 'Envoi coupé'); document.activeElement.blur(); act(null, { cmd: 'get_config' }, null, 'config'); };
  if ($('#cl-off')) $('#cl-off').onclick = async () => { if (!await ask('Retirer le code ?', 'Ce téléphone ne recevra plus les mesures en ligne. Celles déjà reçues restent. La carte, elle, continue d’envoyer.', 'Retirer')) return; cloud.code = ''; cloud.ts = 0; cloud.st = null; for (const k of ['cloud', 'cloudTs', 'cloudSt']) store.set(k, k === 'cloudTs' ? 0 : k === 'cloud' ? '' : null); settings(); };
}

// ---------------------------------------------------------------- Statistiques. Injection : [ts, pompe, mL, secondes, genre] ; genre 0 auto, 1 manuelle, 2 bidon rempli
const PC = ['#1366e0', '#c2570c', '#0f8a7a'], SP = [['7 jours', 7], ['30 jours', 30], ['12 mois', 365]];
let sper = 1, prix = store.get('prix', [null, null, null]);
const vol = ml => ml >= 1000 ? nf(ml / 1000, ml >= 10000 ? 1 : 2) + ' L' : nf(ml) + ' mL', eur = v => nf(v, 2) + ' €';
function buckets() {                                  // jours ou mois civils, du plus ancien au plus récent
  const out = [], d = new Date(); d.setHours(0, 0, 0, 0);
  if (sper === 2) { d.setDate(1); for (let k = 11; k >= 0; k--) { const a = new Date(d.getFullYear(), d.getMonth() - k, 1), b = new Date(d.getFullYear(), d.getMonth() - k + 1, 1); out.push({ a: a / 1000, b: b / 1000, t: a.toLocaleDateString('fr-FR', { month: 'short' }), l: a.toLocaleDateString('fr-FR', { month: 'long', year: 'numeric' }) }); } }
  else for (let k = SP[sper][1] - 1; k >= 0; k--) { const a = new Date(d.getFullYear(), d.getMonth(), d.getDate() - k), b = new Date(d.getFullYear(), d.getMonth(), d.getDate() - k + 1); out.push({ a: a / 1000, b: b / 1000, t: a.toLocaleDateString('fr-FR', { day: 'numeric', month: sper ? 'short' : undefined, weekday: sper ? undefined : 'short' }), l: a.toLocaleDateString('fr-FR', { weekday: 'long', day: 'numeric', month: 'long' }) }); }
  for (const x of out) x.v = [0, 0, 0]; return out;
}
const sumDoses = (from, to) => { const v = [0, 0, 0]; for (const d of S.doses) if (d[4] !== 2 && d[0] >= from && d[0] < to) v[d[1]] += d[2]; return v; };
/** Moyennes pondérées par le temps : une mesure compte jusqu'à la suivante, 15 minutes au plus. */
function water(from, to) {
  const c = cfg(), o = [1, 2, 3].map(i => ({ i, w: 0, s: 0, ok: 0, lo: Infinity, hi: -Infinity })), lim = [[c.ph_low, c.ph_high], [c.redox_low, c.redox_high]];
  let a = 0, b = S.hist.length; while (a < b) { const k = a + b >> 1; S.hist[k][0] < from ? a = k + 1 : b = k; }
  for (let k = a; k < S.hist.length && S.hist[k][0] < to; k++) { const r = S.hist[k]; if (r[4] & 4) continue; const dt = Math.max(1, Math.min(900, k + 1 < S.hist.length ? S.hist[k + 1][0] - r[0] : 60));
    for (const q of o) { const v = r[q.i]; if (v == null || (q.i < 3 && r[4] & q.i)) continue; q.w += dt; q.s += v * dt; if (v < q.lo) q.lo = v; if (v > q.hi) q.hi = v; if (q.i < 3 && v >= lim[q.i - 1][0] && v <= lim[q.i - 1][1]) q.ok += dt; } }
  return o;
}
function bars(bk) {
  const W = 340, H = 176, L = 40, R = 4, T = 22, B = 22, max = Math.max(...bk.map(x => x.v[0] + x.v[1] + x.v[2])); if (!max) return '<div class="empty">Aucune injection sur cette période.</div>';
  const raw = max / 3, p = Math.pow(10, Math.floor(Math.log10(raw))), st = [1, 2, 5, 10].map(k => k * p).find(k => k >= raw), top = Math.ceil(max / st) * st, litre = top >= 1000;
  const w = (W - L - R) / bk.length, bw = Math.min(24, Math.max(3, w * .68)), y = v => T + (1 - v / top) * (H - T - B); let g = '';
  for (let v = 0; v <= top + 1e-6; v += st) g += `<line x1="${L}" x2="${W - R}" y1="${y(v)}" y2="${y(v)}" stroke="${v ? '#e9edf3' : '#c9d0da'}"/><text x="${L - 5}" y="${y(v) + 4}" text-anchor="end">${litre ? nf(v / 1000, st < 1000 ? 1 : 0) : nf(v)}</text>`;
  g += `<text x="${L - 5}" y="12" text-anchor="end">${litre ? 'L' : 'mL'}</text>`;
  const every = Math.ceil(bk.length / (sper === 1 ? 5 : 7));
  bk.forEach((x, k) => { const cx = L + (k + .5) * w; let base = 0; const on = [0, 1, 2].filter(i => x.v[i] > 0);
    on.forEach((i, n) => { const y1 = y(base), y0 = y(base + x.v[i]), h = Math.max(1, y1 - y0 - (n ? 1.5 : 0)), last = n === on.length - 1, r = last ? Math.min(3, h, bw / 2) : 0; g += `<path d="M${(cx - bw / 2).toFixed(1)} ${(y0 + h).toFixed(1)}v${(-h + r).toFixed(1)}q0 ${-r} ${r} ${-r}h${(bw - 2 * r).toFixed(1)}q${r} 0 ${r} ${r}v${(h - r).toFixed(1)}z" fill="${PC[i]}"/>`; base += x.v[i]; });
    if ((bk.length - 1 - k) % every === 0) g += `<text x="${Math.max(L + 8, Math.min(W - 18, cx)).toFixed(1)}" y="${H - 6}" text-anchor="middle">${esc(x.t)}</text>`; });
  return `<svg class="chart" id="sb" viewBox="0 0 ${W} ${H}" role="img" aria-label="Produit injecté par ${sper === 2 ? 'mois' : 'jour'}">${g}<rect id="sbh" y="${T}" height="${H - T - B}" width="${w}" x="-99" fill="#101828" opacity=".07"/><text id="sbt" x="${(W + L) / 2}" y="12" text-anchor="middle" style="fill:#101828;font-weight:600"></text></svg>`;
}
function stats() {
  const keep = view.dataset.p === 'stats' ? view.scrollTop : 0, openP = $('#px') && $('#px').open, openT = $('#tb') && $('#tb').open;
  const bk = buckets(), from = bk[0].a, now = Date.now() / 1000; for (const d of S.doses) { if (d[4] === 2 || d[0] < from) continue; const x = bk.find(q => d[0] >= q.a && d[0] < q.b); if (x) x.v[d[1]] += d[2]; }
  const tot = [0, 1, 2].map(i => bk.reduce((s, x) => s + x.v[i], 0)), first = S.doses.length ? S.doses[0][0] : now, days = Math.max(1, (now - Math.max(from, first)) / 86400);
  const span = now - from, prev = first <= from - span ? sumDoses(from - span, from) : null, man = S.doses.reduce((s, d) => s + (d[4] === 1 && d[0] >= from ? d[2] : 0), 0);
  const c = cfg(), rem = S.conn === 'on' && S.status ? S.status.rem : cloud.st && !S.demo ? cloud.st.rem : null, d14 = Math.max(1, Math.min(14, (now - first) / 86400)), r14 = sumDoses(now - 14 * 86400, now + 60).map(v => v / d14);
  const cost = tot.map((v, i) => prix[i] == null ? null : v / 1000 * prix[i]), some = cost.some(v => v != null), sumC = cost.reduce((s, v) => s + (v || 0), 0), none = !tot.some(v => v);
  const trend = i => { if (!prev || prev[i] < 1) return ''; const p = Math.round((tot[i] / prev[i] - 1) * 100); return Math.abs(p) < 5 ? 'comme avant' : (p > 0 ? '+' : '−') + Math.abs(p) + ' % par rapport à avant'; };
  const prow = i => `<div class="cs"><i style="background:${PC[i]}"></i><div class="grow"><b>${PUMP_FR[i]}</b><span class="hint">${tot[i] ? [vol(tot[i] / days) + ' par jour', trend(i), cost[i] == null ? '' : eur(cost[i])].filter(Boolean).join(' · ') : 'Rien injecté'}</span></div><strong>${vol(tot[i])}</strong></div>`;
  const tank = i => { const pc = Math.max(0, Math.min(100, rem[i] / c.tank[i] * 100)), j = r14[i] > .5 ? Math.floor(rem[i] / r14[i]) : null; return `<div class="tk"><div class="head"><b>${PUMP_FR[i]}</b><span class="${j != null && j < 7 ? 'badt' : 'hint'}">${j == null ? 'pas de consommation récente' : j < 1 ? 'moins d’un jour' : j > 365 ? 'encore plus d’un an' : 'encore environ ' + j + (j > 1 ? ' jours' : ' jour')}</span></div><div class="barre"><b class="${pc < 10 ? 'low' : ''}" style="width:${pc}%"></b></div><span class="hint">Reste environ ${vol(rem[i])} sur ${vol(c.tank[i])}</span></div>`; };
  const wq = water(from, now + 60), wr = (q, n, d, u) => !q.w ? '' : `<div class="wq"><div class="head"><b>${n}</b>${q.i < 3 ? `<strong>${nf(q.ok / q.w * 100)} %<small> dans la plage</small></strong>` : `<strong>${q.i === 3 && S.unit === 'F' ? nf(q.s / q.w * 9 / 5 + 32, 1) : nf(q.s / q.w, d)}${u}<small> en moyenne</small></strong>`}</div>${q.i < 3 ? `<div class="barre"><b style="width:${q.ok / q.w * 100}%;background:#15803d"></b></div>` : ''}<span class="hint">${q.i < 3 ? 'Moyenne ' + nf(q.s / q.w, d) + u + ', de ' : 'De '}${[q.lo, q.hi].map(v => nf(q.i === 3 && S.unit === 'F' ? v * 9 / 5 + 32 : v, d)).join(' à ')}${u}</span></div>`;
  const table = bk.filter(x => x.v.some(v => v)).reverse();
  view.innerHTML = bar('Statistiques') + `<div class="wrap"><div class="seg per" id="ss">${SP.map((x, i) => `<button class="${i === sper ? 'on' : ''}" data-i="${i}">${x[0]}</button>`).join('')}</div>
  <section class="card"><h2>Produits consommés</h2>${bars(bk)}${[0, 1, 2].map(prow).join('')}${some ? `<div class="stat" style="border-top:1px solid var(--line);margin-top:8px;padding-top:12px"><span>Coût des produits${cost.some((v, i) => v == null && tot[i]) ? ' (prix incomplets)' : ''}</span><b style="white-space:nowrap">${eur(sumC)}</b></div>` : ''}${man >= 1 ? `<div class="hint">Dont ${vol(man)} en marche manuelle (amorçage, test de débit).</div>` : ''}${none && !S.doses.length ? '<div class="hint">Chaque injection est notée à partir du programme 3.5 de la carte.</div>' : ''}
  <details id="px" ${openP ? 'open' : ''}><summary>Prix des produits</summary>${[0, 1, 2].map(i => line('px' + i, PUMP_FR[i] + ' (€ par litre)', prix[i])).join('')}<div class="hint">Laisse vide si tu ne veux pas suivre le coût.</div></details>
  ${table.length ? `<details id="tb" ${openT ? 'open' : ''}><summary>Détail par ${sper === 2 ? 'mois' : 'jour'}</summary><table class="tb"><tr><th></th>${PUMP_FR.map(n => `<th>${n}</th>`).join('')}</tr>${table.map(x => `<tr><td>${esc(sper === 2 ? x.l : new Date(x.a * 1000).toLocaleDateString('fr-FR', { day: 'numeric', month: 'short' }))}</td>${x.v.map(v => `<td>${v ? vol(v) : '–'}</td>`).join('')}</tr>`).join('')}</table><button class="btn ghost" id="exd">Exporter les injections</button></details>` : ''}</section>
  ${rem ? `<section class="card"><h2>Autonomie des bidons</h2>${[0, 1, 2].map(tank).join('')}<div class="hint" style="margin-top:8px">D’après les 14 derniers jours et le débit réglé pour chaque pompe.</div></section>` : ''}
  <section class="card"><h2>Qualité de l’eau</h2>${wq.some(q => q.w) ? wr(wq[0], 'pH', 2, '') + wr(wq[1], 'Redox', 0, ' mV') + wr(wq[2], 'Température', 1, S.unit === 'F' ? ' °F' : ' °C') : '<div class="hint">Aucune mesure sur cette période.</div>'}</section>
  <p class="hint" style="text-align:center">${S.demo ? 'Données de démonstration.' : cloud.code ? (cloud.st && cloud.st.vu ? 'Suivi en ligne, dernier envoi ' + ago(cloud.st.vu) + '.' : 'Suivi en ligne activé, rien reçu pour l’instant.') : 'Données de ce téléphone. Active le suivi en ligne dans Paramètres pour les garder en sécurité.'}</p></div>`;
  view.dataset.p = 'stats'; view.scrollTop = keep;
  $('#ss').onclick = e => { if (e.target.dataset.i) { sper = +e.target.dataset.i; stats(); } };
  const sv = $('#sb'); if (sv) { const w = 296 / bk.length, mv = e => { const r = sv.getBoundingClientRect(), k = Math.max(0, Math.min(bk.length - 1, Math.floor(((e.clientX - r.left) / r.width * 340 - 40) / w))), x = bk[k]; $('#sbh').setAttribute('x', 40 + k * w); $('#sbt').textContent = x.l + ' : ' + ([0, 1, 2].filter(i => x.v[i]).map(i => PUMP_FR[i] + ' ' + vol(x.v[i])).join(', ') || 'rien'); }; sv.onpointerdown = mv; sv.onpointermove = mv; }
  for (let i = 0; i < 3; i++) $('#px' + i).onchange = e => { const t = e.target.value.trim().replace(',', '.'), v = Number(t); if (t && !(v >= 0 && v <= 500)) { e.target.classList.add('err'); return toast('Prix attendu entre 0 et 500 € par litre.'); } prix[i] = t ? v : null; store.set('prix', prix); setTimeout(stats, 50); };
  if ($('#exd')) $('#exd').onclick = () => { if (!native) return toast('Disponible dans l’appli Android.'); native.saveFile('MySmartPool injections ' + new Date().toISOString().slice(0, 10) + '.csv', 'date;produit;mL;secondes;type\n' + S.doses.map(d => [new Date(d[0] * 1000).toLocaleString('fr-FR'), ['pH-', 'pH+', 'Chlore'][d[1]], String(+d[2].toFixed(1)).replace('.', ','), String(+d[3].toFixed(1)).replace('.', ','), ['automatique', 'manuelle', 'bidon rempli'][d[4]]].join(';')).join('\n') + '\n'); };
}
