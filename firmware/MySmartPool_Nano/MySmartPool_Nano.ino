/*
 * ============================================================================
 *  MySmartPool pour Arduino NANO classique (ATmega328P, 5 V) + module HM-10
 * ============================================================================
 *  IDE : Type de carte "Arduino Nano". Si le televersement echoue, essayer
 *        Outils > Processeur > "ATmega328P (Old Bootloader)".
 *  Bibliotheques : OneWire, DallasTemperature.
 *
 *  >>> DEBRANCHER LE FIL D0 (venant du HM-10) PENDANT LE TELEVERSEMENT <<<
 *
 *  CABLAGE
 *    A0  sonde pH   (sortie Po du PH4502C, en direct : le Nano accepte 5 V)
 *    A2  sonde Redox (sortie Po du module ORP, en direct)
 *    D0  TXD du HM-10
 *    D1  RXD du HM-10, via pont 1k / 2k (le HM-10 est en 3,3 V)
 *    D2  DS18B20 + 4,7k vers 5V
 *    D3  contact de debit vers GND (facultatif)
 *    D5  relais pH-     D6  relais pH+     D7  relais chlore   (actifs BAS)
 *    D13 n'est plus utilisee : elle clignote au demarrage du Nano.
 *
 *  PAR RAPPORT A L'ESP32 : pas de Wi-Fi ni d'email, et pas d'historique quand
 *  le telephone est absent. Les securites de dosage sont les memes.
 *  La coupure des pompes est faite par interruption (toutes les 1 ms) : rien
 *  dans la boucle principale ne peut la retarder.
 * ============================================================================
 */
#include <EEPROM.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <util/atomic.h>

const uint8_t PIN_PH = A0, PIN_RX = A2, PIN_DS = 2, PIN_FLOW = 3;
const uint8_t PIN_RELAY[3] = { 5, 6, 7 };
#define RELAY_ON  LOW
#define RELAY_OFF HIGH
const long BLE_BAUD = 9600;              // vitesse d'usine du HM-10

enum { ACID = 0, BASE = 1, CHLORE = 2, NO_PUMP = 255 };

// Limites de securite, volontairement dans le code
const uint32_t DOSE_MS_DEFAULT = 3000, DOSE_MS_MAX = 30000, MANUAL_MS_MAX = 60000;
const uint32_t CONFIRM_MS = 60000, WARMUP_MS = 60000, FLOW_STABLE_MS = 30000, CAL_TIMEOUT_MS = 1800000UL;
const uint8_t  NO_EFFECT_DOSES = 6;
const float    STABLE_MV = 10;

struct Cal { float slope, offset; uint8_t pts; uint32_t date; };     // valeur = mV * slope + offset
struct Config {
  uint16_t magic; bool autoMode, alerts, flowSensor, dosing;
  float phLow, phHigh, rxLow, rxHigh; uint16_t intervalMin, mixMin, maxDaySec;
  float volume, rate[3], flow[3], tank[3]; Cal ph, rx;
} cfg;
struct State { uint16_t magic; float remain[3]; uint32_t dayMs[3]; uint32_t dayNum; } st;
const uint16_t MAGIC = 0x5033;
const int AT_CFG = 0, AT_ST = 256;
void saveConfig() { EEPROM.put(AT_CFG, cfg); }
void saveState()  { EEPROM.put(AT_ST, st); }
void loadAll() {
  EEPROM.get(AT_CFG, cfg); EEPROM.get(AT_ST, st);
  if (cfg.magic != MAGIC) {
    memset(&cfg, 0, sizeof(cfg)); cfg.magic = MAGIC; cfg.alerts = true;
    cfg.phLow = 7.4; cfg.phHigh = 7.9; cfg.rxLow = 470; cfg.rxHigh = 780;
    cfg.intervalMin = 1; cfg.mixMin = 10; cfg.maxDaySec = 300; cfg.volume = 60;
    cfg.rate[0] = 10; cfg.rate[1] = 10; cfg.rate[2] = 15;
    for (uint8_t i = 0; i < 3; i++) { cfg.flow[i] = 80; cfg.tank[i] = 5000; }
    cfg.ph.slope = -1.0 / 180; cfg.ph.offset = 7 + 2500.0 / 180;     // avant etalonnage
    cfg.rx.slope = 1; cfg.rx.offset = -2500;
    saveConfig();
  }
  if (st.magic != MAGIC) { memset(&st, 0, sizeof(st)); st.magic = MAGIC; for (uint8_t i = 0; i < 3; i++) st.remain[i] = cfg.tank[i]; saveState(); }
}

// ---------------------------------------------------------------- Pompes (interruption)
volatile uint8_t pumpActive = NO_PUMP; volatile uint32_t pumpLeft = 0, lastPumpEnd = 0;
volatile bool pumpManual = false, pumpEver = false, pumpCut = false;
volatile bool flowNeeded = false;
bool flowOk() { return !cfg.flowSensor || digitalRead(PIN_FLOW) == LOW; }
void pumpTick() {                         // appelee environ 976 fois par seconde
  uint8_t a = pumpActive;
  if (a == NO_PUMP) return;
  bool cut = flowNeeded && !pumpManual && digitalRead(PIN_FLOW) == HIGH;
  if (cut || pumpLeft == 0) {
    for (uint8_t i = 0; i < 3; i++) digitalWrite(PIN_RELAY[i], RELAY_OFF);
    pumpActive = NO_PUMP; lastPumpEnd = millis(); pumpEver = true; if (cut) pumpCut = true;
  } else pumpLeft--;
}
ISR(TIMER0_COMPA_vect) { pumpTick(); }
void stopPumps() { ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { pumpLeft = 0; } }
bool requestPump(uint8_t p, uint32_t ms, bool manual) {
  uint32_t cap = manual ? MANUAL_MS_MAX : DOSE_MS_MAX;
  if (p > 2 || ms == 0) return false;
  if (ms > cap) ms = cap;
  bool ok = false;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    if (pumpActive == NO_PUMP) {
      pumpLeft = ms - ms / 42;            // 1 pas = 1,024 ms
      pumpManual = manual; pumpActive = p; digitalWrite(PIN_RELAY[p], RELAY_ON); ok = true;
    }
  }
  return ok;
}
uint32_t pumpEndTime() { uint32_t t; ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { t = lastPumpEnd; } return t; }

/// Secondes de melange restantes. Comparaison signee : la pompe peut s'arreter juste APRES la lecture de now.
uint32_t mixLeft(uint32_t now) {
  if (!pumpEver) return 0;
  int32_t left = (int32_t)(cfg.mixMin * 60000UL) - (int32_t)(now - pumpEndTime());
  return left > 0 ? left / 1000 + 1 : 0;
}

// ---------------------------------------------------------------- Liaison HM-10
char line[200]; uint8_t lineN = 0; int8_t depth = 0; bool lineReady = false; uint32_t lineAt = 0;
void pollRx() {
  while (!lineReady && Serial.available()) {
    char c = Serial.read();
    if (lineN && millis() - lineAt > 1500) { lineN = 0; depth = 0; }     // morceau perdu
    lineAt = millis();
    if (depth == 0 && c != '{') continue;                                // ignore OK+CONN, etc.
    if (lineN >= sizeof(line) - 1) { lineN = 0; depth = 0; continue; }
    line[lineN++] = c;
    if (c == '{') depth++;
    else if (c == '}' && --depth == 0) { line[lineN] = 0; lineN = 0; lineReady = true; }
  }
}
struct Out : Print {                      // ecrit sans jamais cesser d'ecouter
  size_t write(uint8_t c) { while (!Serial.availableForWrite()) pollRx(); Serial.write(c); return 1; }
  using Print::write;
} out;
void head(const __FlashStringHelper* r, bool ok = true) { out.print(F("{\"resp\":\"")); out.print(r); out.print(ok ? F("\",\"status\":\"ok\"") : F("\",\"status\":\"error\"")); }
void headCmd(const char* r, bool ok) { out.print(F("{\"resp\":\"")); out.print(r); out.print(ok ? F("\",\"status\":\"ok\"") : F("\",\"status\":\"error\"")); }
void tail() { out.println('}'); }
void key(const __FlashStringHelper* k) { out.print(F(",\"")); out.print(k); out.print(F("\":")); }
void kv(const __FlashStringHelper* k, float v, uint8_t d) { key(k); if (isnan(v)) out.print(F("null")); else out.print(v, d); }
void kb(const __FlashStringHelper* k, bool v) { key(k); out.print(v ? F("true") : F("false")); }
void ks(const __FlashStringHelper* k, const __FlashStringHelper* v) { key(k); out.print('"'); out.print(v); out.print('"'); }
void ka(const __FlashStringHelper* k, const float* v, uint8_t d) { key(k); out.print('['); for (uint8_t i = 0; i < 3; i++) { if (i) out.print(','); out.print(v[i], d); } out.print(']'); }
void pumpName(uint8_t p) { out.print(p == ACID ? F("ph_minus") : p == BASE ? F("ph_plus") : F("chlore")); }

const char* find(const char* k) {         // position juste apres "cle":
  size_t n = strlen(k);
  for (const char* p = line; (p = strstr(p, k)); p += n)
    if (p > line && p[-1] == '"' && p[n] == '"') { const char* q = p + n + 1; while (*q == ' ') q++; if (*q == ':') { q++; while (*q == ' ') q++; return q; } }
  return 0;
}
float num(const char* k) { const char* p = find(k); if (!p) return NAN; char* e; float v = strtod(p, &e); return e == p ? NAN : v; }
bool truth(const char* k) { const char* p = find(k); return p && (*p == 't' || *p == '1'); }
bool is(const char* k, const __FlashStringHelper* v) { const char* p = find(k); size_t n = strlen_P((PGM_P)v); return p && *p == '"' && !strncmp_P(p + 1, (PGM_P)v, n) && p[n + 1] == '"'; }
bool rd(const char* k, float lo, float hi, float& o) { float v = num(k); if (isnan(v) || v < lo || v > hi) return false; o = v; return true; }
int8_t pumpArg(const char* k) { return is(k, F("ph_minus")) ? 0 : is(k, F("ph_plus")) ? 1 : is(k, F("chlore")) ? 2 : -1; }

// ---------------------------------------------------------------- Heure (donnee par le telephone)
uint32_t unixBase = 0, unixAt = 0, dayMillis = 0;
uint32_t unixNow() { return unixBase ? unixBase + (millis() - unixAt) / 1000 : 0; }

// ---------------------------------------------------------------- Sondes
struct Probe {
  float mv, value, ring[10]; uint8_t n, pos, good; bool fault;
  float mean() const { float s = 0; for (uint8_t i = 0; i < n; i++) s += ring[i]; return n ? s / n : NAN; }
  bool stable() const { if (n < 10) return false; float a = ring[0], b = a; for (uint8_t i = 1; i < 10; i++) { a = min(a, ring[i]); b = max(b, ring[i]); } return b - a <= STABLE_MV; }
} phP, rxP;
float waterTemp = NAN;
float readMv(uint8_t pin) {               // 64 lectures, 8 extremes ecartees par blocs
  analogRead(pin); uint32_t sum = 0;
  for (uint8_t b = 0; b < 16; b++) { uint16_t v[4], lo = 1023, hi = 0, t = 0; for (uint8_t i = 0; i < 4; i++) { v[i] = analogRead(pin); t += v[i]; lo = min(lo, v[i]); hi = max(hi, v[i]); } sum += t - lo - hi; }
  return sum / 32.0 * 5000.0 / 1023.0;
}
void updateProbe(Probe& p, uint8_t pin, const Cal& c, float lo, float hi) {
  float raw = readMv(pin);
  p.ring[p.pos] = raw; p.pos = (p.pos + 1) % 10; if (p.n < 10) p.n++;
  p.mv = isnan(p.mv) || fabs(raw - p.mv) > 200 ? raw : p.mv + 0.15 * (raw - p.mv);
  p.value = p.mv * c.slope + c.offset;
  bool ok = raw > 60 && raw < 4900 && p.value >= lo && p.value <= hi;
  if (!ok) { p.good = 0; p.fault = true; } else if (p.good < 30 && ++p.good == 30) p.fault = false;
}
OneWire ow(PIN_DS); DallasTemperature ds(&ow);

// ---------------------------------------------------------------- Alertes
uint32_t alertOn = 0;
enum { A_PH_HIGH, A_PH_LOW, A_RX_LOW, A_RX_HIGH, A_PROBE_PH, A_PROBE_RX, A_FLOW, A_TANK, A_NOEFF = 10, A_DAY = 13 };
void setAlert(uint8_t id, bool on, float v) {
  uint32_t m = 1UL << id;
  if (!on) { alertOn &= ~m; return; }
  if (alertOn & m) return;
  alertOn |= m; if (!cfg.alerts) return;
  head(F("alert")); key(F("type")); out.print('"');
  if (id >= A_TANK) { uint8_t p = id >= A_DAY ? id - A_DAY : id >= A_NOEFF ? id - A_NOEFF : id - A_TANK; out.print(id >= A_DAY ? F("max_jour_") : id >= A_NOEFF ? F("sans_effet_") : F("bidon_")); pumpName(p); }
  else out.print(id == A_PH_HIGH ? F("ph_high") : id == A_PH_LOW ? F("ph_low") : id == A_RX_LOW ? F("redox_low") : id == A_RX_HIGH ? F("redox_high") : id == A_PROBE_PH ? F("sonde_ph") : id == A_PROBE_RX ? F("sonde_redox") : F("debit"));
  out.print('"'); kv(F("value"), v, 2); key(F("ts")); out.print(unixNow()); tail();
}

// ---------------------------------------------------------------- Etalonnage
struct CalSession { float ref[2], mv[2]; uint8_t n; } calPh, calRx;
bool calActive = false; uint32_t calSince = 0;
const __FlashStringHelper* computeCal(const CalSession& s, Cal& c, bool isPh) {
  if (!s.n) return F("aucun_point");
  Cal r = c;
  if (s.n == 2) { float d = s.mv[1] - s.mv[0]; if (fabs(d) < 30) return F("points_identiques"); r.slope = (s.ref[1] - s.ref[0]) / d; }
  float u = fabs(1 / r.slope), a = fabs(r.slope);
  if (isPh ? (u < 90 || u > 390) : (a < 0.13 || a > 8)) return F("pente_anormale");
  r.offset = s.ref[0] - s.mv[0] * r.slope; r.pts = s.n; r.date = unixNow(); c = r; return 0;
}

// ---------------------------------------------------------------- Regulation
struct Track { uint32_t outSince; bool out, locked; uint8_t doses; float first; } track[3];
const __FlashStringHelper *whyPh, *whyRx;
uint32_t flowSince = 0, rxHighSince = 0; bool flowWas = false, rxHigh = false; uint8_t lastPump = NO_PUMP;

uint32_t computeDoseMs(uint8_t p, float dev) {
  if (!cfg.dosing || cfg.flow[p] <= 0) return DOSE_MS_DEFAULT;
  float ms = cfg.volume * cfg.rate[p] * dev / (p == CHLORE ? 100 : 0.1) / cfg.flow[p] * 60000.0;
  return ms < 500 ? 500 : ms > DOSE_MS_MAX ? DOSE_MS_MAX : (uint32_t)ms;
}
void accountDose(uint8_t p, uint32_t ms) {
  float ml = ms / 60000.0 * cfg.flow[p]; st.dayMs[p] += ms; st.remain[p] = max(0.0f, (float)(st.remain[p] - ml));
  saveState(); setAlert(A_TANK + p, st.remain[p] < cfg.tank[p] * 0.1, st.remain[p]);
}
void newDay(uint32_t d) { st.dayNum = d; for (uint8_t i = 0; i < 3; i++) { st.dayMs[i] = 0; setAlert(A_DAY + i, false, 0); } saveState(); }
void checkDay() {
  if (unixBase) { uint32_t d = (unixNow() + 3600) / 86400; if (d != st.dayNum) newDay(d); }
  else if (millis() - dayMillis > 86400000UL) { dayMillis = millis(); newDay(st.dayNum); }
}
void setOut(uint8_t p, bool o, uint32_t now) { Track& t = track[p]; if (o && !t.out) { t.out = true; t.outSince = now; } if (!o) { t.out = false; t.doses = 0; } }
bool confirmed(uint8_t p, uint32_t now) { return track[p].out && now - track[p].outSince >= CONFIRM_MS; }

const __FlashStringHelper* tryDose(uint8_t p, float v, float dev, uint32_t now) {
  Track& t = track[p];
  if (t.locked) return F("sans_effet");
  if (!confirmed(p, now)) return F("confirmation");
  if (t.doses >= NO_EFFECT_DOSES) {
    float gain = p == ACID ? t.first - v : v - t.first;
    if (gain < (p == CHLORE ? 20 : 0.1)) { t.locked = true; setAlert(A_NOEFF + p, true, v); return F("sans_effet"); }
    t.doses = 0;
  }
  uint32_t ms = computeDoseMs(p, dev), cap = cfg.maxDaySec * 1000UL, left = st.dayMs[p] < cap ? cap - st.dayMs[p] : 0;
  if (left < 500) { setAlert(A_DAY + p, true, v); return F("max_jour"); }
  if (ms > left) ms = left;
  if (st.remain[p] <= 0) return F("bidon_vide");
  if (!requestPump(p, ms, false)) return F("injection");
  if (t.doses++ == 0) t.first = v;
  lastPump = p; accountDose(p, ms);
  head(F("dose")); key(F("p")); out.print('"'); pumpName(p); out.print('"'); key(F("ms")); out.print(ms); tail();
  return F("injection");
}
void regulate(uint32_t now) {
  bool fl = flowOk(); if (fl && !flowWas) flowSince = now; flowWas = fl;
  if (pumpCut) { pumpCut = false; setAlert(A_FLOW, true, 0); } else if (fl && now - flowSince > 600000UL) setAlert(A_FLOW, false, 0);
  float ph = phP.value, rx = rxP.value; bool pu = !phP.fault && !calActive, ru = !rxP.fault && !calActive;
  setOut(ACID, pu && ph > cfg.phHigh, now); setOut(BASE, pu && ph < cfg.phLow, now); setOut(CHLORE, ru && rx < cfg.rxLow, now);
  bool hi = ru && rx > cfg.rxHigh; if (hi && !rxHigh) rxHighSince = now; rxHigh = hi;
  if (confirmed(ACID, now)) setAlert(A_PH_HIGH, true, ph);  else if (pu && ph < cfg.phHigh - 0.05) setAlert(A_PH_HIGH, false, 0);
  if (confirmed(BASE, now)) setAlert(A_PH_LOW, true, ph);   else if (pu && ph > cfg.phLow + 0.05)  setAlert(A_PH_LOW, false, 0);
  if (confirmed(CHLORE, now)) setAlert(A_RX_LOW, true, rx); else if (ru && rx > cfg.rxLow + 10)    setAlert(A_RX_LOW, false, 0);
  if (hi && now - rxHighSince > CONFIRM_MS) setAlert(A_RX_HIGH, true, rx); else if (ru && rx < cfg.rxHigh - 10) setAlert(A_RX_HIGH, false, 0);
  if (now > WARMUP_MS && !calActive) { setAlert(A_PROBE_PH, phP.fault, ph); setAlert(A_PROBE_RX, rxP.fault, rx); }

  if (!cfg.autoMode) { whyPh = whyRx = F("manuel"); return; }
  if (calActive)     { whyPh = whyRx = F("etalonnage"); return; }
  const __FlashStringHelper* common = now < WARMUP_MS ? F("demarrage") : (!flowWas || now - flowSince < FLOW_STABLE_MS) ? F("debit")
    : pumpActive != NO_PUMP ? F("injection") : mixLeft(now) ? F("melange") : 0;
  whyPh = phP.fault ? F("sonde") : cfg.ph.pts < 2 ? F("non_etalonnee") : !(track[ACID].out || track[BASE].out) ? F("ok") : common;
  whyRx = rxP.fault ? F("sonde") : cfg.rx.pts < 2 ? F("non_etalonnee") : !track[CHLORE].out ? F("ok") : common;
  for (uint8_t k = 0; k < 2; k++) {       // priorite au pH, en alternance avec le chlore
    bool chl = (lastPump == ACID || lastPump == BASE) ? k == 0 : k == 1;
    const __FlashStringHelper*& why = chl ? whyRx : whyPh;
    if (why) continue;
    if (pumpActive != NO_PUMP) { why = F("injection"); continue; }
    why = chl ? tryDose(CHLORE, rx, cfg.rxLow - rx, now) : track[ACID].out ? tryDose(ACID, ph, ph - cfg.phHigh, now) : tryDose(BASE, ph, cfg.phLow - ph, now);
  }
}

// ---------------------------------------------------------------- Messages
bool liveOn = false; uint32_t liveSince = 0;
void sendLive() {
  out.print(F("{\"live\":1")); kv(F("ph"), phP.value, 2); kv(F("pmv"), phP.mean(), 0); key(F("ps")); out.print(phP.stable()); kv(F("rx"), rxP.value, 0); kv(F("rmv"), rxP.mean(), 0); key(F("rs")); out.print(rxP.stable());
  kv(F("t"), waterTemp, 1); key(F("pump")); out.print(pumpActive == NO_PUMP ? -1 : (int)pumpActive); key(F("pf")); out.print(phP.fault); key(F("rf")); out.print(rxP.fault); tail();
}
void sendStatus() {
  uint32_t now = millis(); float d[3]; for (uint8_t i = 0; i < 3; i++) d[i] = st.dayMs[i] / 1000.0;
  head(F("status")); ks(F("board"), F("nano")); ks(F("fw"), F("3.1 Nano")); key(F("up")); out.print(now / 1000); kb(F("auto"), cfg.autoMode);
  ks(F("why_ph"), whyPh ? whyPh : F("")); ks(F("why_rx"), whyRx ? whyRx : F("")); key(F("mix")); out.print(mixLeft(now));
  ka(F("day"), d, 0); ka(F("rem"), st.remain, 0); key(F("cal_ph")); out.print(cfg.ph.pts); key(F("cal_rx")); out.print(cfg.rx.pts); key(F("cd_ph")); out.print(cfg.ph.date); key(F("cd_rx")); out.print(cfg.rx.date);
  kb(F("flow"), flowOk()); key(F("log")); out.print(0); tail();
}
void sendConfig() {
  head(F("config")); ks(F("board"), F("nano")); kb(F("alerts"), cfg.alerts); kb(F("flow_en"), cfg.flowSensor); kb(F("dosing"), cfg.dosing);
  kv(F("ph_low"), cfg.phLow, 2); kv(F("ph_high"), cfg.phHigh, 2); kv(F("redox_low"), cfg.rxLow, 0); kv(F("redox_high"), cfg.rxHigh, 0);
  key(F("minutes")); out.print(cfg.intervalMin); key(F("mix")); out.print(cfg.mixMin); key(F("maxs")); out.print(cfg.maxDaySec); kv(F("vol"), cfg.volume, 1);
  ka(F("rate"), cfg.rate, 2); ka(F("flow"), cfg.flow, 1); ka(F("tank"), cfg.tank, 0); tail();
}

// ---------------------------------------------------------------- Commandes de l'appli
char cmdName[18];
void ok() { headCmd(cmdName, true); tail(); }
void err(const __FlashStringHelper* why) { headCmd(cmdName, false); ks(F("why"), why); tail(); }
void calCommand() {
  bool isPh = is("probe", F("ph")); if (!isPh && !is("probe", F("redox"))) return err(F("parametre"));
  CalSession& s = isPh ? calPh : calRx; Probe& p = isPh ? phP : rxP; Cal& c = isPh ? cfg.ph : cfg.rx;
  if (is("cmd", F("cal_start"))) { s.n = 0; calActive = true; calSince = millis(); stopPumps(); ok(); }
  else if (is("cmd", F("cal_cancel"))) { s.n = 0; calActive = false; ok(); }
  else if (is("cmd", F("cal_point"))) {
    float ref; if (!(isPh ? rd("buffer", 1, 13, ref) : rd("buffer", -500, 1000, ref))) return err(F("parametre"));
    if (!calActive) { calActive = true; stopPumps(); } calSince = millis();
    if (!p.stable()) return err(F("instable"));
    uint8_t k = s.n; for (uint8_t i = 0; i < s.n; i++) if (fabs(s.ref[i] - ref) < 0.01) k = i; if (k > 1) k = 1;
    s.ref[k] = ref; s.mv[k] = p.mean(); if (k >= s.n) s.n = k + 1;
    headCmd(cmdName, true); kv(F("mv"), s.mv[k], 0); key(F("n")); out.print(s.n); tail();
  } else if (is("cmd", F("cal_save"))) {
    const __FlashStringHelper* e = computeCal(s, c, isPh); if (e) return err(e);
    s.n = 0; calActive = false; p.mv = NAN; p.good = 0; p.fault = true; saveConfig(); ok();
  } else err(F("inconnue"));
}
void handle() {
  const char* q = find("cmd"); uint8_t n = 0; if (q && *q == '"') for (q++; *q && *q != '"' && n < sizeof(cmdName) - 1; q++) cmdName[n++] = *q; cmdName[n] = 0;
  #define C(x) (!strcmp_P(cmdName, PSTR(x)))
  if (C("stop")) { cfg.autoMode = false; stopPumps(); saveConfig(); ok(); }
  else if (C("set_mode")) { cfg.autoMode = truth("auto"); if (!cfg.autoMode) stopPumps(); saveConfig(); ok(); }
  else if (C("unlock")) { for (uint8_t i = 0; i < 3; i++) { track[i].locked = false; track[i].doses = 0; setAlert(A_NOEFF + i, false, 0); } ok(); }
  else if (C("pump")) {
    int8_t p = pumpArg("p"); float s; if (p < 0 || !rd("s", 0.1, 60, s)) return err(F("parametre"));
    if (cfg.autoMode) return err(F("mode_auto")); if (!requestPump(p, s * 1000, true)) return err(F("pompe_occupee"));
    lastPump = p; accountDose(p, s * 1000); ok();
  }
  else if (C("get_status")) sendStatus();
  else if (C("get_config")) sendConfig();
  else if (C("get_alerts")) { }
  else if (C("live")) { liveOn = truth("on"); liveSince = millis(); ok(); }
  else if (C("set_time")) { const char* p = find("unix"); uint32_t u = p ? strtoul(p, 0, 10) : 0; if (u < 1700000000UL) return err(F("parametre")); unixBase = u; unixAt = millis(); checkDay(); ok(); }
  else if (C("set_interval")) { float m; if (!rd("minutes", 1, 1440, m)) return err(F("parametre")); cfg.intervalMin = m; saveConfig(); ok(); }
  else if (C("set_alerts")) {
    float a, b, c, d; if (!rd("ph_low", 6, 8.51, a) || !rd("ph_high", 6, 8.51, b) || !rd("redox_low", 200, 900, c) || !rd("redox_high", 200, 950, d) || b - a < 0.19 || d - c < 20) return err(F("seuils"));
    cfg.alerts = truth("enabled"); cfg.phLow = a; cfg.phHigh = b; cfg.rxLow = c; cfg.rxHigh = d; saveConfig(); ok();
  }
  else if (C("set_safety")) {
    float m, x; if (!rd("mix", 5, 240, m) || !rd("maxs", 10, 1800, x)) return err(F("parametre"));
    cfg.mixMin = m; cfg.maxDaySec = x; cfg.flowSensor = flowNeeded = truth("flow_en"); for (uint8_t i = 0; i < 3; i++) setAlert(A_DAY + i, false, 0); saveConfig(); ok();
  }
  else if (C("set_dosing")) {
    float v, r[3], f[3], t[3]; static const char K[3][6] = { "tfphm", "tfphp", "tfchl" };
    if (!rd("vol", 0.5, 2000, v)) return err(F("parametre"));
    for (uint8_t i = 0; i < 3; i++) { char k[5]; const char* b = K[i] + 2; k[0] = 't'; strcpy(k + 1, b); if (!rd(b, 0.01, 500, r[i]) || !rd(K[i] + 1, 0.5, 2000, f[i]) || !rd(k, 50, 200000, t[i])) return err(F("parametre")); }
    bool first = !cfg.dosing; cfg.volume = v; for (uint8_t i = 0; i < 3; i++) { cfg.rate[i] = r[i]; cfg.flow[i] = f[i]; cfg.tank[i] = t[i]; if (first) st.remain[i] = t[i]; }
    cfg.dosing = true; if (first) saveState(); saveConfig(); ok();
  }
  else if (C("refill_tank")) { int8_t p = pumpArg("probe"); if (p < 0) return err(F("parametre")); st.remain[p] = cfg.tank[p]; setAlert(A_TANK + p, false, 0); saveState(); ok(); }
  else if (C("measure_now")) ok();
  else if (C("sync_request")) { out.println(F("{\"resp\":\"sync_request\",\"status\":\"done\",\"n\":0}")); }
  else if (C("sync_ack")) ok();
  else if (!strncmp_P(cmdName, PSTR("cal_"), 4)) calCommand();
  else if (C("set_network") || C("send_report_now")) err(F("sans_wifi"));
  else err(F("inconnue"));
}

// ---------------------------------------------------------------- Setup et boucle
void setup() {
  for (uint8_t i = 0; i < 3; i++) { digitalWrite(PIN_RELAY[i], RELAY_OFF); pinMode(PIN_RELAY[i], OUTPUT); }   // coupes des le depart
  pinMode(PIN_FLOW, INPUT_PULLUP);
  loadAll(); flowNeeded = cfg.flowSensor;
  phP.fault = rxP.fault = true; phP.mv = rxP.mv = NAN; whyPh = whyRx = F("demarrage");
  Serial.begin(BLE_BAUD);
  ds.begin(); ds.setWaitForConversion(false); ds.requestTemperatures();
  OCR0A = 0x80; TIMSK0 |= _BV(OCIE0A);    // interruption des pompes
}
void loop() {
  static uint32_t t1 = 0, t10 = 0; uint32_t now = millis();
  pollRx(); if (lineReady) { handle(); lineReady = false; }
  if (now - t1 >= 1000) {
    t1 = now;
    updateProbe(phP, PIN_PH, cfg.ph, 4, 10); updateProbe(rxP, PIN_RX, cfg.rx, 100, 950);
    if (calActive && now - calSince > CAL_TIMEOUT_MS) { calActive = false; calPh.n = calRx.n = 0; }
    checkDay(); if (pumpEver && pumpActive == NO_PUMP && (int32_t)(now - pumpEndTime()) > 86400000L) pumpEver = false;
    regulate(now);
    if (liveOn && now - liveSince > 300000UL) liveOn = false;
    if (liveOn) sendLive();
  }
  if (now - t10 >= 10000) { t10 = now; float t = ds.getTempCByIndex(0); waterTemp = t > -20 && t < 60 ? t : NAN; ds.requestTemperatures(); if (liveOn) sendStatus(); }
}
