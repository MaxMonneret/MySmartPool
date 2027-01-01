'use strict';
// Carte simulée : permet d'essayer toute l'appli sans matériel. Rien n'est enregistré.
const Demo = {
  s: null,
  start() {
    this.s = { ph: 7.98, rx: 640, t: 26.4, auto: false, pump: -1, until: 0, mix: 0, day: [0, 0, 0], rem: [3900, 4700, 620], cp: 2, cr: 2, cal: null, pts: [], tgt: null, k: 0,
      cfg: { resp: 'config', status: 'ok', alerts: true, flow_en: false, dosing: true, ph_low: 7.4, ph_high: 7.9, redox_low: 470, redox_high: 780, minutes: 5, mix: 10, maxs: 300, vol: 60, rate: [10, 10, 15], flow: [80, 80, 80], tank: [5000, 5000, 5000], ssid: '', to: '', from: '', host: 'smtp.gmail.com', port: 465, push_on: false, topic: 'msp-demo' } };
    S.demo = true; S.conn = 'on'; S.hist = []; S.doses = []; S.keys = new Set(); S.alerts = []; S.config = null; S.status = null;
    const now = Math.floor(Date.now() / 1000), rows = [];
    for (let i = 8640; i > 0; i--) { const d = i / 288; rows.push([now - i * 300, +(7.62 + .2 * Math.sin(d * 1.3) + .08 * Math.sin(d * 6.28) + Math.random() * .03).toFixed(2), Math.round(650 - 70 * Math.sin(d * 1.1) + 18 * Math.sin(d * 6.28) + Math.random() * 8), +(25.5 + 1.4 * Math.sin(d * 6.28) + Math.sin(d * .4)).toFixed(1), 0]); }
    for (let j = 44; j >= 0; j--) { const t = now - j * 86400 - 7200; for (let k = 0; k < 2 + (j * 7) % 3; k++) rows.push([t - k * 9000, null, 24 + (j * 5 + k * 11) % 17, 18 + (j + k) % 9, 8]); for (let k = 0; k < 3 + (j * 5) % 4; k++) rows.push([t - 1300 - k * 7000, null, 28 + (j * 3 + k * 7) % 13, 21, 8 | 2 << 4]); if (j % 13 === 4) rows.push([t - 500, null, 22, 16, 8 | 1 << 4]); }
    addRecords(rows); this.timer = setInterval(() => this.tick(), 1000); afterConnect();
    setTimeout(() => this.emit({ resp: 'alert', status: 'ok', type: 'bidon_chlore', value: 480, ts: now }), 2500);
  },
  stop() { clearInterval(this.timer); S.demo = false; S.conn = 'off'; S.live = null; S.status = null; S.config = store.get('config', null); S.alerts = store.get('alerts', []); dropWaits(); loadHistory(); },
  emit(o) { setTimeout(() => S.demo && onBleData(JSON.stringify(o)), 120); },
  why(ph) { const s = this.s, c = s.cfg; if (!s.auto) return 'manuel'; if (s.cal) return 'etalonnage'; if (ph ? s.cp < 2 : s.cr < 2) return 'non_etalonnee'; if (ph ? s.ph <= c.ph_high && s.ph >= c.ph_low : s.rx >= c.redox_low) return 'ok'; return s.pump >= 0 ? 'injection' : s.mix > 0 ? 'melange' : 'confirmation'; },
  tick() {
    const s = this.s; s.k++; if (s.mix > 0) s.mix--;
    if (s.pump >= 0 && Date.now() > s.until) { s.pump = -1; s.mix = s.cfg.mix * 60; }
    if (s.auto && s.pump < 0 && !s.mix && s.k % 15 === 0 && s.ph > s.cfg.ph_high) { s.pump = 0; s.until = Date.now() + 8000; s.day[0] += 8; s.rem[0] -= 11; addRecords([[Math.floor(Date.now() / 1000), null, 11, 8, 8]]); this.emit({ resp: 'dose', status: 'ok', p: 'ph_minus', ms: 8000 }); }
    if (s.pump === 0) s.ph -= .012;
    let mv = 1560, rmv = 1540; if (s.tgt != null) { s.cur += (s.tgt - s.cur) * .35; mv = rmv = s.cur; }
    const st = s.tgt == null || Math.abs(s.tgt - s.cur) < 3 ? 1 : 0;
    onBleData(JSON.stringify({ live: 1, ph: +(s.ph + Math.random() * .01).toFixed(2), pmv: Math.round(mv), ps: st, rx: Math.round(s.rx + Math.random() * 2), rmv: Math.round(rmv), rs: st, t: s.t, pump: s.pump, pf: 0, rf: 0 }));
    if (s.k % 10 === 0) this.status();
  },
  status() { const s = this.s; this.emit({ resp: 'status', status: 'ok', fw: 'démo', up: s.k, auto: s.auto, why_ph: this.why(1), why_rx: this.why(0), mix: s.mix, day: s.day, rem: s.rem, cal_ph: s.cp, cal_rx: s.cr, cd_ph: Math.floor(Date.now() / 1000) - 15 * 86400, cd_rx: Math.floor(Date.now() / 1000) - 26 * 86400, flow: true, wifi: false, mail: 0, time: true, log: 0, heap: 90000 }); },
  receive(t) {
    const m = JSON.parse(t), s = this.s, c = s.cfg, ok = (o = {}) => this.emit(Object.assign({ resp: m.cmd, status: 'ok' }, o)), no = why => this.emit({ resp: m.cmd, status: 'error', why });
    switch (m.cmd) {
      case 'get_config': this.emit(c); break; case 'get_status': this.status(); break; case 'get_alerts': break;
      case 'set_mode': s.auto = !!m.auto; ok(); break; case 'stop': s.auto = false; s.pump = -1; ok(); break;
      case 'pump': if (s.auto) return no('mode_auto'), true; if (s.pump >= 0) return no('pompe_occupee'), true; s.pump = PUMPS.indexOf(m.p); s.until = Date.now() + m.s * 1000; ok(); break;
      case 'set_alerts': if (m.ph_high - m.ph_low < .2 || m.redox_high - m.redox_low < 20) return no('seuils'), true; Object.assign(c, { alerts: m.enabled, ph_low: m.ph_low, ph_high: m.ph_high, redox_low: m.redox_low, redox_high: m.redox_high }); ok(); break;
      case 'set_safety': Object.assign(c, { mix: m.mix, maxs: m.maxs, flow_en: m.flow_en }); ok(); break; case 'set_interval': c.minutes = m.minutes; ok(); break;
      case 'set_dosing': Object.assign(c, { dosing: true, vol: m.vol, rate: [m.phm, m.php, m.chl], flow: [m.fphm, m.fphp, m.fchl], tank: [m.tphm, m.tphp, m.tchl] }); ok(); break;
      case 'refill_tank': s.rem[PUMPS.indexOf(m.probe)] = c.tank[PUMPS.indexOf(m.probe)]; ok(); break;
      case 'set_network': Object.assign(c, { ssid: m.ssid, to: m.to, from: m.from, host: m.host, port: m.port }); ok(); break;
      case 'set_push': c.push_on = m.on; ok(); break;
      case 'cal_start': s.cal = m.probe; s.pts = []; s.tgt = 1700; s.cur = 1300; ok({ probe: m.probe }); break; case 'cal_cancel': s.cal = null; s.tgt = null; ok(); break;
      case 'cal_point': if (Math.abs(s.tgt - s.cur) > 3) return no('instable'), true; s.pts.push(m.buffer); s.tgt = 2100; ok({ probe: m.probe, buffer: m.buffer, mv: Math.round(s.cur), n: s.pts.length }); break;
      case 'cal_save': s.cal = null; s.tgt = null; ok({ probe: m.probe, pts: 2 }); break; default: ok();
    }
    return true;
  }
};
