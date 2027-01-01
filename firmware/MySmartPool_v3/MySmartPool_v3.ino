/*
 * ============================================================================
 *  MySmartPool v3.4 — Régulation pH / chlore de piscine, Bluetooth + Wi-Fi
 * ============================================================================
 *  CARTES : ESP32 DevKit (WROOM-32, 30 ou 38 broches)  -> "ESP32 Dev Module"
 *           Arduino Nano ESP32                         -> "Arduino Nano ESP32"
 *  Arduino Nano classique : utiliser MySmartPool_Nano.ino avec un module HM-10.
 *
 *  BIBLIOTHÈQUES (Outils > Gérer les bibliothèques) :
 *    - ReadyMail          (Mobizt)
 *    - OneWire            (Paul Stoffregen)
 *    - DallasTemperature  (Miles Burton)
 *  RÉGLAGE IDE : Outils > Partition Scheme > "Huge APP (3MB No OTA/1MB SPIFFS)"
 *
 *  CÂBLAGE             DevKit     Nano ESP32
 *    Sonde pH          GPIO34     A0      \  via pont diviseur 10k / 20k
 *    Sonde Redox       GPIO32     A2      /  (3,3 V MAX sur ces entrées)
 *    DS18B20           GPIO4      D4      + 4,7k vers 3V3
 *    Contact débit     GPIO33     D2      contact vers GND = l'eau circule
 *    Relais pH-        GPIO25     D13     \
 *    Relais pH+        GPIO26     D12      > actifs à l'état BAS
 *    Relais chlore     GPIO27     D7      /
 *
 *  LIAISONS : Bluetooth, et Wi-Fi local (port 4210) une fois le Wi-Fi réglé dans l'appli.
 *  ALERTES  : dans l'appli, par notification (appli gratuite ntfy), par email, et par SMS avec un abonnement Free Mobile.
 *
 *  TTGO T-Call V1.3 (ESP32 + SIM800L) : décommenter CARTE_TCALL plus bas, choisir
 *  "ESP32 Dev Module". Le modem occupe 4, 5, 23, 26, 27 : il reste éteint.
 *    pH 34, Redox 32, DS18B20 14, débit 33, relais pH- 25, pH+ 18, chlore 19.
 *
 *  LILYGO T-Call A7670E (ESP32 + modem 4G, SMS avec une carte SIM) : lire la version
 *  imprimée sur la carte, décommenter CARTE_4G_V11 ou CARTE_4G_V10 plus bas.
 *    pH 34, Redox 35, DS18B20 21, débit 22, relais pH- 18, pH+ 19, chlore 23.
 *    SIM réservée à la carte : les SMS reçus sont lus puis effacés.
 *
 *  SÉCURITÉS DE DOSAGE
 *    - aucun dosage tant que le mode automatique n'est pas activé dans l'appli ;
 *    - aucun dosage sans étalonnage 2 points de la sonde concernée ;
 *    - sonde hors plage plausible = dosage bloqué ;
 *    - une seule pompe à la fois, puis un temps de mélange avant la suivante ;
 *    - durée maximale par injection ET par jour, conservées après un redémarrage ;
 *    - arrêt si plusieurs doses de suite restent sans effet ;
 *    - arrêt si l'eau ne circule plus (contact de débit, si activé) ;
 *    - la coupure des pompes a sa propre tâche : ni un email, ni le Bluetooth
 *      ne peuvent la retarder.
 *  Ces sécurités logicielles ne remplacent pas un asservissement électrique à
 *  la filtration : alimente le 12 V des pompes depuis le contacteur de filtration.
 * ============================================================================
 */

#if !defined(ESP32)
#error "Carte sans Bluetooth : choisis 'ESP32 Dev Module' ou 'Arduino Nano ESP32'."
#endif

#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <lwip/sockets.h>
#include <mbedtls/sha256.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <sys/time.h>
#include <time.h>
#define ENABLE_SMTP
#include <ReadyMail.h>

#define FW_VERSION "3.5"

// Carte TTGO T-Call V1.3 : enlever les deux barres de la ligne suivante.
//#define CARTE_TCALL

// Carte 4G LILYGO T-Call A7670E : enlever les deux barres d'UNE seule de ces lignes.
//#define CARTE_4G_V11      // « V1.1 » imprimé sur la carte
//#define CARTE_4G_V10      // « V1.0 » imprimé sur la carte
#if defined(CARTE_4G_V11) || defined(CARTE_4G_V10)
#define MODEM_4G
#endif

// ---------------------------------------------------------------------------
//  Broches
// ---------------------------------------------------------------------------
#if defined(ARDUINO_NANO_ESP32)
const int PIN_PH = A0, PIN_RX = A2, PIN_DS18B20 = D4, PIN_FLOW = D2;
const int PIN_RELAY[3] = { D13, D12, D7 };
#elif defined(MODEM_4G)
const int PIN_PH = 34, PIN_RX = 35, PIN_DS18B20 = 21, PIN_FLOW = 22;   // libres sur les deux versions
const int PIN_RELAY[3] = { 18, 19, 23 };
const int PIN_M_KEY = 4;
#if defined(CARTE_4G_V11)
const int PIN_M_TX = 27, PIN_M_RX = 26, PIN_M_RESET = 5, PIN_M_DTR = 32;
#else
const int PIN_M_TX = 26, PIN_M_RX = 25, PIN_M_RESET = 27, PIN_M_DTR = 14;
#endif
#elif defined(CARTE_TCALL)
const int PIN_PH = 34, PIN_RX = 32, PIN_DS18B20 = 14, PIN_FLOW = 33;
const int PIN_RELAY[3] = { 25, 18, 19 };
const int PIN_MODEM_ALIM = 23;            // LOW = modem SIM800L éteint
#else
const int PIN_PH = 34, PIN_RX = 32, PIN_DS18B20 = 4, PIN_FLOW = 33;
const int PIN_RELAY[3] = { 25, 26, 27 };
#endif
#define RELAY_ON  LOW
#define RELAY_OFF HIGH

enum { ACID = 0, BASE = 1, CHLORE = 2, NO_PUMP = 255 };
const char* const PUMP_NAME[3] = { "ph_minus", "ph_plus", "chlore" };

// ---------------------------------------------------------------------------
//  Limites de sécurité (volontairement dans le code, pas dans l'appli)
// ---------------------------------------------------------------------------
const uint32_t DOSE_MS_DEFAULT = 3000;     // tant que le volume du bassin n'est pas réglé
const uint32_t DOSE_MS_MAX     = 30000;    // une injection automatique
const uint32_t MANUAL_MS_MAX   = 60000;    // amorçage / mesure de débit
const uint32_t CONFIRM_MS      = 60000;    // hors plage depuis au moins 1 min
const uint32_t WARMUP_MS       = 60000;    // après démarrage
const uint32_t FLOW_STABLE_MS  = 30000;    // l'eau doit circuler depuis 30 s
const uint8_t  NO_EFFECT_DOSES = 6;        // doses de suite sans effet -> blocage
const uint32_t CAL_TIMEOUT_MS  = 30UL * 60000UL;
const uint32_t MAIL_REPEAT_MS  = 6UL * 3600000UL;

// ---------------------------------------------------------------------------
//  Configuration et compteurs, conservés en mémoire (NVS)
// ---------------------------------------------------------------------------
struct Cal { float slope; float offset; uint32_t pts; uint32_t date; };  // valeur = mV * slope + offset

struct Config {
  uint32_t magic;
  bool  autoMode, alerts, flowSensor, dosing;
  float phLow, phHigh, rxLow, rxHigh;
  uint32_t intervalMin, mixMin, maxDaySec;
  float volume;          // m3
  float rate[3];         // mL par m3 pour 0,1 pH (acide, base) ou 100 mV (chlore)
  float flow[3];         // débit des pompes, mL/min
  float tank[3];         // taille des bidons, mL
  Cal   ph, rx;
};
const uint32_t CONFIG_MAGIC = 0x4D535033;

struct State {
  uint32_t magic;
  float    remain[3];    // estimation du reste dans chaque bidon, mL
  uint32_t dayMs[3];     // temps de pompe du jour
  int32_t  dayNum;
  int32_t  lastReport;
  // statistiques de la semaine
  uint32_t n, nRx, nT, alerts, doseMs[3];
  float    phSum, phMin, phMax, rxSum, rxMin, rxMax, tSum, doseMl[3];
};
const uint32_t STATE_MAGIC = 0x4D535335;

Config cfg;
State  st;
Preferences prefs;

struct NetCfg { String ssid, wpwd, to, from, fpwd, host, smsUser, smsKey; int port; } net;
String pushTopic; bool pushOn = false;   // canal ntfy, tiré au hasard : le connaître suffit pour lire les alertes
String linkKey;                 // clé de la liaison Wi-Fi, tirée au hasard, donnée à l'appli par Bluetooth

String randomHex(int bytes) {
  String o; char b[3];
  for (int i = 0; i < bytes; i++) { snprintf(b, sizeof(b), "%02x", (unsigned)(esp_random() & 0xFF)); o += b; }
  return o;
}

void defaultConfig() {
  memset(&cfg, 0, sizeof(cfg));
  cfg.magic = CONFIG_MAGIC;
  cfg.autoMode = false; cfg.alerts = true; cfg.flowSensor = false; cfg.dosing = false;
  cfg.phLow = 7.4f; cfg.phHigh = 7.9f; cfg.rxLow = 470; cfg.rxHigh = 780;
  cfg.intervalMin = 1; cfg.mixMin = 10; cfg.maxDaySec = 300;
  cfg.volume = 60;
  cfg.rate[ACID] = 10; cfg.rate[BASE] = 10; cfg.rate[CHLORE] = 15;
  for (int i = 0; i < 3; i++) { cfg.flow[i] = 80; cfg.tank[i] = 5000; }
  // Avant étalonnage : PH4502C centré sur 2,5 V, ramené à 1,667 V par le pont 10k/20k.
  cfg.ph.slope = -1.0f / 120.0f; cfg.ph.offset = 7.0f + 1666.7f / 120.0f;
  cfg.rx.slope = 1.5f;           cfg.rx.offset = -2500.0f;
}
void resetWeek() {
  st.n = st.nRx = st.nT = st.alerts = 0;
  st.phSum = st.rxSum = st.tSum = 0;
  st.phMin = 99; st.phMax = -99; st.rxMin = 9999; st.rxMax = -9999;
  for (int i = 0; i < 3; i++) { st.doseMs[i] = 0; st.doseMl[i] = 0; }
}
void saveConfig() { prefs.putBytes("cfg", &cfg, sizeof(cfg)); }
void saveState()  { prefs.putBytes("st", &st, sizeof(st)); }

void loadAll() {
  prefs.begin("mysmartpool", false);
  if (prefs.getBytesLength("cfg") != sizeof(cfg) || prefs.getBytes("cfg", &cfg, sizeof(cfg)) != sizeof(cfg)
      || cfg.magic != CONFIG_MAGIC) defaultConfig();
  if (prefs.getBytesLength("st") != sizeof(st) || prefs.getBytes("st", &st, sizeof(st)) != sizeof(st)
      || st.magic != STATE_MAGIC) {
    memset(&st, 0, sizeof(st));
    st.magic = STATE_MAGIC; st.dayNum = -1; st.lastReport = -1;
    for (int i = 0; i < 3; i++) st.remain[i] = cfg.tank[i];
    resetWeek();
  }
  net.ssid = prefs.getString("ssid", ""); net.wpwd = prefs.getString("wpwd", "");
  net.to   = prefs.getString("to", "");   net.from = prefs.getString("from", "");
  net.fpwd = prefs.getString("fpwd", ""); net.host = prefs.getString("host", "smtp.gmail.com");
  net.port = prefs.getInt("port", 465);
  net.smsUser = prefs.getString("smsu", ""); net.smsKey = prefs.getString("smsk", "");
  linkKey = prefs.getString("lkey", "");
  pushTopic = prefs.getString("ptop", ""); pushOn = prefs.getString("pon", "") == "1";
}

// ---------------------------------------------------------------------------
//  Heure
// ---------------------------------------------------------------------------
bool timeValid() { return time(nullptr) > 1700000000; }
int32_t localDay(time_t t) { struct tm m; localtime_r(&t, &m); return m.tm_year * 366 + m.tm_yday; }

// ---------------------------------------------------------------------------
//  POMPES — tâche dédiée : elle seule écrit sur les relais
// ---------------------------------------------------------------------------
portMUX_TYPE pumpMux = portMUX_INITIALIZER_UNLOCKED;
volatile uint8_t  pumpActive = NO_PUMP;
volatile uint32_t pumpStart = 0, pumpMs = 0, lastPumpEnd = 0;
volatile bool     pumpManual = false, pumpEver = false, pumpCut = false;

/// Secondes de mélange restantes. Comparaison signée : la pompe peut s'arrêter juste APRÈS la lecture de now.
uint32_t mixLeft(uint32_t now) {
  if (!pumpEver) return 0;
  int32_t left = (int32_t)(cfg.mixMin * 60000UL) - (int32_t)(now - lastPumpEnd);
  return left > 0 ? left / 1000 + 1 : 0;
}

bool flowOk() { return !cfg.flowSensor || digitalRead(PIN_FLOW) == LOW; }

void pumpStep() {
  uint8_t active; bool manual; uint32_t start, dur;
  portENTER_CRITICAL(&pumpMux);
  active = pumpActive; manual = pumpManual; start = pumpStart; dur = pumpMs;
  portEXIT_CRITICAL(&pumpMux);

  uint32_t now = millis();
  bool cut = active != NO_PUMP && !manual && !flowOk();
  if (active != NO_PUMP && (cut || now - start >= dur)) {
    for (int i = 0; i < 3; i++) digitalWrite(PIN_RELAY[i], RELAY_OFF);
    portENTER_CRITICAL(&pumpMux);
    pumpActive = NO_PUMP; lastPumpEnd = now; pumpEver = true;
    if (cut) pumpCut = true;
    portEXIT_CRITICAL(&pumpMux);
    return;
  }
  for (int i = 0; i < 3; i++) digitalWrite(PIN_RELAY[i], i == active ? RELAY_ON : RELAY_OFF);
}
void pumpTask(void*) { for (;;) { pumpStep(); vTaskDelay(pdMS_TO_TICKS(10)); } }

void stopPumps() {
  portENTER_CRITICAL(&pumpMux);
  if (pumpActive != NO_PUMP) { pumpMs = 0; }
  portEXIT_CRITICAL(&pumpMux);
}
bool requestPump(uint8_t p, uint32_t ms, bool manual) {
  uint32_t cap = manual ? MANUAL_MS_MAX : DOSE_MS_MAX;
  if (p > 2 || ms == 0) return false;
  if (ms > cap) ms = cap;
  bool ok = false;
  portENTER_CRITICAL(&pumpMux);
  if (pumpActive == NO_PUMP) {
    pumpStart = millis(); pumpMs = ms; pumpManual = manual; pumpActive = p; ok = true;
  }
  portEXIT_CRITICAL(&pumpMux);
  return ok;
}

// ---------------------------------------------------------------------------
//  Bluetooth — UUID identiques à la v2
// ---------------------------------------------------------------------------
#define SVC_UUID   "0fd7a1d0-1f4a-4c6e-9b2a-7e3c5a1b0001"
#define PH_UUID    "0fd7a1d0-1f4a-4c6e-9b2a-7e3c5a1b0002"
#define REDOX_UUID "0fd7a1d0-1f4a-4c6e-9b2a-7e3c5a1b0003"
#define TEMP_UUID  "0fd7a1d0-1f4a-4c6e-9b2a-7e3c5a1b0004"
#define STAT_UUID  "0fd7a1d0-1f4a-4c6e-9b2a-7e3c5a1b0005"
#define CMD_UUID   "0fd7a1d0-1f4a-4c6e-9b2a-7e3c5a1b0006"
#define RESP_UUID  "0fd7a1d0-1f4a-4c6e-9b2a-7e3c5a1b0007"

BLEServer* bleServer = nullptr;
BLECharacteristic *chPh, *chRx, *chT, *chStat, *chCmd, *chResp;
volatile bool deviceConnected = false;
QueueHandle_t cmdQueue;

// Le rappel Bluetooth ne fait QUE déposer la commande : tout est traité dans loop().
void enqueueCommand(const char* s, size_t len) {
  if (len == 0 || len > 600) return;
  char* copy = (char*)malloc(len + 1);
  if (!copy) return;
  memcpy(copy, s, len); copy[len] = 0;
  if (xQueueSend(cmdQueue, &copy, 0) != pdTRUE) free(copy);
}
class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer*) override { deviceConnected = true; }
  void onDisconnect(BLEServer*) override { deviceConnected = false; }
};
class CmdCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override { auto v = c->getValue(); enqueueCommand(v.c_str(), v.length()); }
};

// ---------------------------------------------------------------------------
//  Wi-Fi local — mêmes messages JSON que le Bluetooth, un par ligne.
//  L'appli prouve qu'elle connaît la clé : SHA-256(clé + nombre tiré au hasard).
// ---------------------------------------------------------------------------
const uint16_t TCP_PORT = 4210;
WiFiServer tcpServer(TCP_PORT);
WiFiClient tcp, tcpNew;            // liaison active, et candidate pas encore reconnue
bool tcpOk = false, tcpNewOn = false, tcpUp = false;
String tcpLine, tcpNewLine, tcpNonce;
uint32_t tcpRx = 0, tcpNewAt = 0;

bool linkUp() { return deviceConnected || tcpOk; }

/// Envoi sans jamais bloquer la boucle plus de 300 ms : un téléphone parti ne doit pas gêner la régulation.
bool tcpWrite(WiFiClient& c, const String& s) {
  String t = s + "\n";
  size_t done = 0; uint32_t t0 = millis(); int fd = c.fd();
  if (fd < 0) return false;
  while (done < t.length()) {
    int n = lwip_send(fd, t.c_str() + done, t.length() - done, MSG_DONTWAIT);
    if (n > 0) done += n;
    else if (millis() - t0 > 300) return false;
    else delay(5);
  }
  return true;
}
void tcpClose() { tcp.stop(); tcpOk = false; tcpLine = ""; }
String sha256Hex(const String& s) {
  uint8_t h[32]; String o; char b[3];
  mbedtls_sha256((const unsigned char*)s.c_str(), s.length(), h, 0);
  for (int i = 0; i < 32; i++) { snprintf(b, sizeof(b), "%02x", h[i]); o += b; }
  return o;
}
/// Lit une ligne complète ; trop longue = liaison refusée (retourne -1).
int tcpReadLine(WiFiClient& c, String& line, size_t maxLen) {
  for (int k = 0; k < 700 && c.available() > 0; k++) {
    int b = c.read();
    if (b < 0) return 0;
    if (b == '\n') return 1;
    if (line.length() >= maxLen) return -1;
    if (b != '\r') line += (char)b;
  }
  return 0;
}
void tcpStep() {
  uint32_t now = millis();
  if (WiFi.status() == WL_CONNECTED && !tcpUp) {
    tcpUp = true; tcpServer.begin();
    if (MDNS.begin("mysmartpool")) MDNS.addService("mysmartpool", "tcp", TCP_PORT);
    Serial.println("Wi-Fi : adresse " + WiFi.localIP().toString());
  }
  if (!tcpUp) return;
  WiFiClient c = tcpServer.available();
  if (c) {
    tcpNew = c; tcpNewOn = true; tcpNewAt = now; tcpNewLine = ""; tcpNonce = randomHex(16);
    if (!tcpWrite(tcpNew, "{\"hello\":\"MySmartPool\",\"nonce\":\"" + tcpNonce + "\"}")) { tcpNew.stop(); tcpNewOn = false; }
  }
  if (tcpNewOn) {
    int r = tcpReadLine(tcpNew, tcpNewLine, 120);
    if (r == 1) {
      bool good = linkKey.length() == 32 && tcpNewLine == "{\"auth\":\"" + sha256Hex(linkKey + tcpNonce) + "\"}";
      tcpWrite(tcpNew, good ? "{\"auth\":\"ok\"}" : "{\"auth\":\"no\"}");
      if (good) { if (tcpOk) tcpWrite(tcp, "{\"auth\":\"pris\"}"); tcpClose(); tcp = tcpNew; tcpOk = true; tcpRx = now; tcpNew = WiFiClient(); }
      else tcpNew.stop();
      tcpNewOn = false;
    } else if (r < 0 || now - tcpNewAt > 5000) { tcpNew.stop(); tcpNewOn = false; }
  }
  if (!tcpOk) return;
  int r = tcpReadLine(tcp, tcpLine, 600);
  if (r != 0) tcpRx = now;
  if (r == 1) { enqueueCommand(tcpLine.c_str(), tcpLine.length()); tcpLine = ""; }
  if (r < 0 || now - tcpRx > 40000 || !tcp.connected()) tcpClose();   // l'appli envoie un « ping » toutes les 10 s
}

/// Envoie un message JSON. S'il dépasse la taille négociée avec le téléphone
/// (certains restent à 20 octets), il part en morceaux que l'appli recolle.
void sendJson(const String& s) {
  if (tcpOk && !tcpWrite(tcp, s)) tcpClose();
  if (!deviceConnected) return;
  uint16_t mtu = bleServer->getPeerMTU(bleServer->getConnId());
  if (mtu < 23) mtu = 23;
  if (mtu > 247) mtu = 247;
  size_t step = mtu - 3, len = s.length();
  for (size_t i = 0; i < len && deviceConnected; i += step) {
    size_t n = len - i < step ? len - i : step;
    chResp->setValue((uint8_t*)s.c_str() + i, n);
    chResp->notify();
    delay(12);
  }
}
void sendResponse(const String& cmd, bool ok, const String& extra = "") {
  String r = "{\"resp\":\"" + cmd + "\",\"status\":\"" + (ok ? "ok" : "error") + "\"";
  if (extra.length()) r += "," + extra;
  sendJson(r + "}");
}
void sendError(const String& cmd, const char* why) { sendResponse(cmd, false, "\"why\":\"" + String(why) + "\""); }

// ---------------------------------------------------------------------------
//  JSON minimal (objets plats)
// ---------------------------------------------------------------------------
int jsonFind(const String& s, const char* key) {   // position juste après "clé":
  String k = "\"" + String(key) + "\"";
  int p = 0;
  while ((p = s.indexOf(k, p)) >= 0) {
    int i = p + k.length();
    while (i < (int)s.length() && s[i] == ' ') i++;
    bool startsKey = p == 0 || s[p - 1] != '\\';
    if (startsKey && i < (int)s.length() && s[i] == ':') {
      i++;
      while (i < (int)s.length() && s[i] == ' ') i++;
      return i;
    }
    p += k.length();
  }
  return -1;
}
bool jsonHas(const String& s, const char* key) { return jsonFind(s, key) >= 0; }
String jsonString(const String& s, const char* key) {
  int i = jsonFind(s, key);
  String out;
  if (i < 0 || i >= (int)s.length() || s[i] != '"') return out;
  for (i++; i < (int)s.length() && s[i] != '"'; i++) {
    if (s[i] == '\\' && i + 1 < (int)s.length()) i++;
    out += s[i];
  }
  return out;
}
double jsonNumber(const String& s, const char* key) {
  int i = jsonFind(s, key);
  if (i < 0) return NAN;
  const char* p = s.c_str() + i; char* end;
  double v = strtod(p, &end);
  return end == p ? NAN : v;
}
bool jsonBool(const String& s, const char* key) {
  int i = jsonFind(s, key);
  return i >= 0 && (s.startsWith("true", i) || s[i] == '1');
}
bool readNum(const String& s, const char* key, double lo, double hi, float& out) {
  double v = jsonNumber(s, key);
  if (isnan(v) || v < lo || v > hi) return false;
  out = (float)v; return true;
}
String jsonEsc(const String& s) {
  String o;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if (c == '\n') o += "\\n";
    else if ((uint8_t)c >= 32) o += c;
  }
  return o;
}
String num(float v, int dec) { return isnan(v) ? String("null") : String(v, dec); }

// ---------------------------------------------------------------------------
//  SONDES — médiane de 21 lectures chaque seconde, puis lissage
// ---------------------------------------------------------------------------
struct Probe {
  float mv = NAN, value = NAN;
  float ring[10]; uint8_t n = 0, pos = 0;
  uint8_t good = 0; bool fault = true;
  float mean() const { float s = 0; for (int i = 0; i < n; i++) s += ring[i]; return n ? s / n : NAN; }
  float span() const {
    if (n < 10) return 9999;
    float a = ring[0], b = ring[0];
    for (int i = 1; i < 10; i++) { if (ring[i] < a) a = ring[i]; if (ring[i] > b) b = ring[i]; }
    return b - a;
  }
} phP, rxP;
float waterTemp = NAN;
const float STABLE_MV = 6.0f;   // variation maximale sur 10 s pour accepter un point d'étalonnage

float medianMilliVolts(int pin) {
  uint16_t a[21];
  for (int i = 0; i < 21; i++) {
    uint16_t v = (uint16_t)analogReadMilliVolts(pin);
    int j = i; while (j > 0 && a[j - 1] > v) { a[j] = a[j - 1]; j--; }
    a[j] = v; delayMicroseconds(200);
  }
  return a[10];
}
void updateProbe(Probe& p, int pin, const Cal& c, float lo, float hi) {
  float raw = medianMilliVolts(pin);
  p.ring[p.pos] = raw; p.pos = (p.pos + 1) % 10; if (p.n < 10) p.n++;
  p.mv = isnan(p.mv) || fabsf(raw - p.mv) > 150 ? raw : p.mv + 0.15f * (raw - p.mv);
  p.value = p.mv * c.slope + c.offset;
  bool ok = raw > 60 && raw < 3080 && p.value >= lo && p.value <= hi;
  if (!ok) { p.good = 0; p.fault = true; }
  else if (p.good < 30) { if (++p.good == 30) p.fault = false; }
}

OneWire oneWire(PIN_DS18B20);
DallasTemperature ds(&oneWire);
void updateTemp() {
  float t = ds.getTempCByIndex(0);
  waterTemp = (t > -20 && t < 60) ? t : NAN;
  ds.requestTemperatures();         // non bloquant (setWaitForConversion(false))
}

// ---------------------------------------------------------------------------
//  Emails — préparés ici, envoyés par une tâche séparée
// ---------------------------------------------------------------------------
struct Mail { String subject, body; uint8_t tries; };
QueueHandle_t mailQueue;
SemaphoreHandle_t netMutex;
volatile int mailResult = 0;       // 0 = aucun envoi, 1 = envoyé, 2 = échec
volatile bool wifiKick = true;
String outlookToken, tokenBuffer;  // jeton Microsoft Graph fourni par le téléphone

NetCfg netCopy() { xSemaphoreTake(netMutex, portMAX_DELAY); NetCfg c = net; xSemaphoreGive(netMutex); return c; }

bool queueMail(const String& subject, const String& body) {
  if (net.ssid.length() == 0 || net.to.length() == 0) return false;
  Mail* m = new Mail{ subject, body, 0 };
  if (xQueueSend(mailQueue, &m, 0) != pdTRUE) { delete m; return false; }
  return true;
}
bool isOutlook(const NetCfg& c) { return c.host == "smtp-mail.outlook.com" || c.host == "smtp.office365.com"; }

bool sendViaGraph(const NetCfg& c, const Mail& m) {
  xSemaphoreTake(netMutex, portMAX_DELAY); String token = outlookToken; xSemaphoreGive(netMutex);
  if (token.length() == 0) { Serial.println("Outlook : pas de jeton."); return false; }
  WiFiClientSecure client; client.setInsecure();
  HTTPClient https;
  if (!https.begin(client, "https://graph.microsoft.com/v1.0/me/sendMail")) return false;
  https.addHeader("Authorization", "Bearer " + token);
  https.addHeader("Content-Type", "application/json");
  int code = https.POST("{\"message\":{\"subject\":\"" + jsonEsc(m.subject) + "\",\"body\":{\"contentType\":\"Text\",\"content\":\""
                        + jsonEsc(m.body) + "\"},\"toRecipients\":[{\"emailAddress\":{\"address\":\"" + jsonEsc(c.to) + "\"}}]}}");
  https.end();
  Serial.printf("Outlook : code HTTP %d\n", code);
  return code == 202;
}
bool sendViaSmtp(const NetCfg& c, const Mail& m) {
  if (c.from.length() == 0) return false;
  // Certificat non vérifié, comme en v2. Utilise un compte dédié aux alertes.
  WiFiClientSecure ssl; ssl.setInsecure();
  SMTPClient smtp(ssl);
  smtp.connect(c.host, c.port, [](SMTPStatus s) { Serial.println(s.text); });
  if (!smtp.isConnected()) return false;
  smtp.authenticate(c.from, c.fpwd, readymail_auth_password);
  if (!smtp.isAuthenticated()) return false;
  SMTPMessage msg;
  msg.headers.add(rfc822_from, "MySmartPool <" + c.from + ">");
  msg.headers.add(rfc822_to, c.to);
  msg.headers.add(rfc822_subject, m.subject);
  msg.text.body(m.body);
  msg.timestamp = time(nullptr);
  bool ok = smtp.send(msg);
  smtp.stop();
  return ok;
}
// ---------------------------------------------------------------------------
//  SMS — service gratuit de Free Mobile vers le téléphone de l'abonné
// ---------------------------------------------------------------------------
struct Sms { String text; uint8_t tries; };
QueueHandle_t smsQueue;
volatile int smsResult = 0;        // 0 = aucun envoi, 1 = envoyé, sinon code d'erreur HTTP

String urlEncode(const String& s) {
  String o; char b[4];
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = s[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.') o += (char)c;
    else { snprintf(b, sizeof(b), "%%%02X", c); o += b; }
  }
  return o;
}
bool queueSms(const String& text) {
  if (net.ssid.length() == 0 || net.smsUser.length() == 0 || net.smsKey.length() == 0) return false;
  Sms* m = new Sms{ text, 0 };
  if (xQueueSend(smsQueue, &m, 0) != pdTRUE) { delete m; return false; }
  return true;
}
// Notifications : service public gratuit ntfy.sh, reçu par l'appli ntfy du téléphone
struct Push { String title, body; uint8_t tries; };
QueueHandle_t pushQueue;
volatile int pushResult = 0;       // 0 = aucun envoi, 1 = envoyée, sinon code d'erreur HTTP
bool queuePush(const String& title, const String& body) {
  if (!pushOn || net.ssid.length() == 0) return false;
  Push* m = new Push{ title, body, 0 };
  if (xQueueSend(pushQueue, &m, 0) != pdTRUE) { delete m; return false; }
  return true;
}
int sendPush(const Push& m) {
  WiFiClientSecure client; client.setInsecure();
  HTTPClient https; https.setTimeout(10000);
  String url = "https://ntfy.sh/" + pushTopic;
  if (!https.begin(client, url)) return -1;
  https.addHeader("Title", m.title); https.addHeader("Priority", "high"); https.addHeader("Tags", "droplet");
  int code = https.POST(m.body); https.end();
  Serial.printf("Notification : code HTTP %d\n", code);
  return code;
}
int sendSms(const NetCfg& c, const String& text) {
  WiFiClientSecure client; client.setInsecure();
  HTTPClient https; https.setTimeout(10000);
  String url = "https://smsapi.free-mobile.fr/sendmsg?user=" + urlEncode(c.smsUser) + "&pass=" + urlEncode(c.smsKey) + "&msg=" + urlEncode(text);
  if (!https.begin(client, url)) return -1;
  int code = https.GET(); https.end();
  Serial.printf("SMS : code HTTP %d\n", code);
  return code;
}

#if defined(MODEM_4G)
// ---------------------------------------------------------------------------
//  MODEM 4G — SMS avec la carte SIM, dans sa propre tâche
//  Par SMS on peut demander l'état ou tout ARRÊTER, jamais démarrer une pompe :
//  un numéro d'expéditeur se falsifie.
// ---------------------------------------------------------------------------
struct GsmCfg { String num[2], pin; } gsm;          // protégé par netMutex
struct GsmMsg { String to, text; uint8_t tries; };
struct GsmIn  { String from, text; };
QueueHandle_t gsmQueue, gsmInQueue;
const char* volatile gsmState = "demarrage";
volatile int  gsmSignal = 0, gsmResult = 0;          // résultat : 0 aucun, 1 envoyé, 2 échec
volatile uint32_t gsmClock = 0;                      // heure donnée par le réseau
volatile bool gsmKick = false;
String gsmOperator;                                  // protégé par netMutex
const uint16_t GSM_MAX_PER_DAY = 30;                 // protège le forfait
uint16_t gsmSent = 0; uint32_t gsmDayAt = 0;

String cleanNumber(const String& s) {                // 06 12 34 56 78 -> +33612345678
  String o;
  for (size_t i = 0; i < s.length(); i++) if (isdigit((uint8_t)s[i]) || (s[i] == '+' && o.length() == 0)) o += s[i];
  if (o.startsWith("00")) o = "+" + String(o.c_str() + 2);
  else if (o.length() == 10 && o[0] == '0') o = "+33" + String(o.c_str() + 1);
  return o;
}
bool sameNumber(const String& a, const String& b) {  // 9 derniers chiffres
  return a.length() >= 9 && b.length() >= 9 && !strcmp(a.c_str() + a.length() - 9, b.c_str() + b.length() - 9);
}
bool queueGsm(const String& to, const String& text) {
  if (to.length() < 10) return false;
  GsmMsg* m = new GsmMsg{ to, text, 0 };
  if (xQueueSend(gsmQueue, &m, 0) != pdTRUE) { delete m; return false; }
  return true;
}
bool gsmAlert(const String& text) { bool a = queueGsm(gsm.num[0], text), b = queueGsm(gsm.num[1], text); return a || b; }

/// Envoie une commande et attend la fin de la réponse. 1 = OK, 0 = erreur, -1 = pas de réponse.
int atWait(String& r, uint32_t ms, bool prompt = false) {
  uint32_t t0 = millis();
  while (millis() - t0 < ms) {
    while (Serial1.available()) { char c = Serial1.read(); if (r.length() < 2000) r += c; }
    size_t n = r.length();
    if (prompt && n >= 1 && r.indexOf("> ") >= 0) return 1;
    if (n >= 6 && !strcmp(r.c_str() + n - 6, "\r\nOK\r\n")) return 1;
    if (r.indexOf("\r\nERROR\r\n") >= 0 || r.indexOf("\r\n+CME ERROR") >= 0 || r.indexOf("\r\n+CMS ERROR") >= 0) { delay(50); return 0; }
    delay(10);
  }
  return -1;
}
int at(const String& cmd, String& r, uint32_t ms = 3000) {
  while (Serial1.available()) Serial1.read();
  r = ""; Serial1.print(cmd + "\r");
  return atWait(r, ms);
}
int at(const char* cmd, uint32_t ms = 3000) { String r; return at(String(cmd), r, ms); }
int atField(const String& r, const char* tag, int k) {   // k-ième nombre après « +XXX: »
  int i = r.indexOf(tag); if (i < 0) return -1;
  const char* p = r.c_str() + i + strlen(tag);
  while (k-- > 0) { p = strchr(p, ','); if (!p) return -1; p++; }
  while (*p == ' ') p++;
  return isdigit((uint8_t)*p) ? atoi(p) : -1;
}
String quoted(const String& r, int from, int k) {        // k-ième texte entre guillemets, sur la même ligne
  String o; const char* p = r.c_str() + from;
  for (int q = 0; *p && *p != '\r'; p++) { if (*p == '"') { if (++q > 2 * k + 1) break; } else if (q == 2 * k + 1) o += *p; }
  return o;
}
void modemPower(bool reset) {
  if (reset) { digitalWrite(PIN_M_RESET, LOW); delay(2600); digitalWrite(PIN_M_RESET, HIGH); delay(500); }
  digitalWrite(PIN_M_KEY, LOW); delay(100); digitalWrite(PIN_M_KEY, HIGH); delay(100); digitalWrite(PIN_M_KEY, LOW);
}
bool modemSync(uint32_t ms) { uint32_t t0 = millis(); while (millis() - t0 < ms) if (at("AT", 500) == 1) return true; return false; }

/// Retourne true quand le modem est prêt à chercher le réseau.
bool modemInit() {
  static uint8_t fails = 0;
  if (!modemSync(2000)) { modemPower(fails > 0); if (!modemSync(20000)) { if (fails < 250) fails++; gsmState = "sans_modem"; return false; } }
  fails = 0;
  at("ATE0"); String r;
  int ok = -1;
  for (int i = 0; i < 10 && ok != 1; i++) { ok = at("AT+CPIN?", r); if (ok != 1) delay(1000); }   // la SIM met quelques secondes
  if (ok != 1) { gsmState = "sans_sim"; return false; }
  if (r.indexOf("SIM PUK") >= 0) { gsmState = "puk"; return false; }
  if (r.indexOf("SIM PIN") >= 0) {
    xSemaphoreTake(netMutex, portMAX_DELAY); String pin = gsm.pin; xSemaphoreGive(netMutex);
    if (pin.length() < 4) { gsmState = "pin_requis"; return false; }
    // Un code refusé n'est JAMAIS réessayé, même après un redémarrage : 3 erreurs bloquent la SIM.
    if (prefs.getString("pinbad", "") == pin) { gsmState = "pin_refuse"; return false; }
    prefs.putString("pinbad", pin);
    if (at("AT+CPIN=\"" + pin + "\"", r, 10000) != 1) { gsmState = "pin_refuse"; return false; }
    prefs.putString("pinbad", "");
    delay(3000);
  }
  bool good = at("AT+CMGF=1") == 1;
  at("AT+CSCS=\"GSM\""); at("AT+CTZU=1"); at("AT+COPS=3,0"); at("AT+CNMI=2,1");
  gsmState = good ? "recherche" : "demarrage";
  return good;
}
bool modemRegistered() {
  String r; int a = -1, b = -1;
  if (at("AT+CEREG?", r) == 1) a = atField(r, "+CEREG:", 1);
  else if (r.length() == 0) return false;
  if (at("AT+CREG?", r) == 1) b = atField(r, "+CREG:", 1);
  bool ok = a == 1 || a == 5 || b == 1 || b == 5;
  gsmState = ok ? "ok" : a == 3 || b == 3 ? "refuse" : "recherche";
  if (at("AT+CSQ", r) == 1) { int q = atField(r, "+CSQ:", 0); gsmSignal = q >= 0 && q <= 31 ? q : 0; }
  if (ok && at("AT+COPS?", r) == 1) { int i = r.indexOf("+COPS:"); String o = i < 0 ? String("") : quoted(r, i, 0); xSemaphoreTake(netMutex, portMAX_DELAY); gsmOperator = o; xSemaphoreGive(netMutex); }
  return ok;
}
void modemClock() {                                  // +CCLK: "27/01/01,20:15:30+04" (quarts d'heure)
  String r; if (at("AT+CCLK?", r) != 1) return;
  int i = r.indexOf("+CCLK:"); if (i < 0) return;
  String q = quoted(r, i, 0); int Y, M, D, h, m, s, z = 0;
  if (sscanf(q.c_str(), "%d/%d/%d,%d:%d:%d%d", &Y, &M, &D, &h, &m, &s, &z) < 7 || Y < 26 || Y > 60) return;
  int y = 2000 + Y - (M <= 2), era = y / 400, yoe = y - era * 400, doy = (153 * (M + (M > 2 ? -3 : 9)) + 2) / 5 + D - 1;
  int64_t days = (int64_t)era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
  gsmClock = (uint32_t)(days * 86400 + h * 3600 + m * 60 + s - z * 900);
}
bool gsmSend(const GsmMsg& m) {
  String t, r;
  for (size_t i = 0; i < m.text.length() && t.length() < 155; i++) { char c = m.text[i]; if (c >= 32 && c < 127) t += c; }
  while (Serial1.available()) Serial1.read();
  Serial1.print("AT+CMGS=\"" + m.to + "\"\r");
  if (atWait(r, 10000, true) != 1) { Serial1.write(27); delay(500); return false; }
  r = ""; Serial1.print(t); Serial1.write(26);
  bool ok = atWait(r, 60000) == 1 && r.indexOf("+CMGS:") >= 0;
  Serial.printf("SMS vers le reseau 4G : %s\n", ok ? "envoye" : "echec");
  return ok;
}
void gsmReceive(bool discard) {
  String r; if (at("AT+CMGL=\"ALL\"", r, 10000) != 1) return;
  int p = 0, n = 0, idx[20];
  while (n < 20 && (p = r.indexOf("+CMGL: ", p)) >= 0) { idx[n++] = atoi(r.c_str() + p + 7); p += 7; }
  for (int i = 0; i < n; i++) {
    String m;
    // Relu un par un : seule la première ligne fait foi pour l'expéditeur, pas le contenu du message
    if (!discard && at("AT+CMGR=" + String(idx[i]), m, 5000) == 1) {
      int h = m.indexOf("+CMGR: "), e = h < 0 ? -1 : m.indexOf("\r\n", h);
      if (e > 0) {
        String from = quoted(m, h, 1), body(m.c_str() + e + 2); int z = body.indexOf("\r\n"); 
        GsmIn* in = new GsmIn{ from, z >= 0 ? body.substring(0, z) : body };
        if (xQueueSend(gsmInQueue, &in, 0) != pdTRUE) delete in;
      }
    }
    at(("AT+CMGD=" + String(idx[i])).c_str(), 5000);
  }
}
/// Un tour de la tâche modem. Sépare ce qui bloque (ici) de la régulation (loop).
void modemStep() {
  static bool ready = false, purged = false; static uint32_t tryAt = 0, regAt = 0, rxAt = 0, sendAt = 0, clockAt = 0, lostAt = 0; static GsmMsg* out = nullptr;
  uint32_t now = millis();
  if (gsmKick) { gsmKick = false; ready = false; tryAt = now; }
  if (!ready) {
    if ((int32_t)(now - tryAt) < 0) return;
    ready = modemInit(); tryAt = millis() + 60000; regAt = millis(); lostAt = millis(); purged = false;
    if (!ready) return;
  }
  if ((int32_t)(now - regAt) >= 0) {
    bool reg = modemRegistered(); regAt = millis() + (reg ? 30000 : 5000);
    if (reg) lostAt = millis();
    else if (millis() - lostAt > 600000UL) { ready = false; tryAt = millis(); modemPower(true); return; }   // 10 min sans réseau : on repart de zéro
    if (reg && (clockAt == 0 || millis() - clockAt > 3600000UL)) { modemClock(); clockAt = millis() | 1; }
  }
  if (strcmp(gsmState, "ok")) return;
  if (!purged) { gsmReceive(true); purged = true; rxAt = millis(); }      // vieux messages : effacés sans être exécutés
  if (millis() - rxAt > 10000) { rxAt = millis(); gsmReceive(false); }
  if (!out) { xQueueReceive(gsmQueue, &out, 0); sendAt = millis(); }
  if (out && (int32_t)(millis() - sendAt) >= 0) {
    if (gsmSent && millis() - gsmDayAt > 86400000UL) gsmSent = 0;
    if (gsmSent == 0) gsmDayAt = millis();
    if (gsmSent >= GSM_MAX_PER_DAY) { gsmResult = 3; delete out; out = nullptr; return; }
    bool ok = gsmSend(*out); gsmSent++;
    gsmResult = ok ? 1 : 2;
    if (ok || ++out->tries >= 5) { delete out; out = nullptr; } else sendAt = millis() + 120000;
  }
}
void modemTask(void*) { for (;;) { modemStep(); vTaskDelay(pdMS_TO_TICKS(200)); } }
void gsmBegin() {
  gsm.num[0] = prefs.getString("gsm1", ""); gsm.num[1] = prefs.getString("gsm2", ""); gsm.pin = prefs.getString("gsmp", "");
  gsmQueue = xQueueCreate(12, sizeof(GsmMsg*)); gsmInQueue = xQueueCreate(6, sizeof(GsmIn*));
  pinMode(PIN_M_RESET, OUTPUT); digitalWrite(PIN_M_RESET, HIGH);       // actif à l'état BAS
  pinMode(PIN_M_DTR, OUTPUT); digitalWrite(PIN_M_DTR, LOW);            // modem jamais en veille
  pinMode(PIN_M_KEY, OUTPUT); digitalWrite(PIN_M_KEY, LOW);
  Serial1.begin(115200, SERIAL_8N1, PIN_M_RX, PIN_M_TX);
}
#endif

// ---------------------------------------------------------------------------
//  SUIVI EN LIGNE — mesures (moyennes de 10 min) et injections vers la base Supabase
//  Sens unique : la carte n'y lit aucun ordre. Elle ne peut pas être pilotée par internet.
// ---------------------------------------------------------------------------
#define CLOUD_URL "https://mbvxifhcwzwousaonkzb.supabase.co/rest/v1/rpc/msp_envoi"
#define CLOUD_KEY "sb_publishable_BdUUGhnu4XRLFQnFrXugtA_JCpBJXAz"   // clé publique : sans le code du bassin, elle ne donne accès à rien
#define CLOUD_FILE "/cloud.bin"
#define CLOUD_TMP  "/cloud.tmp"
struct __attribute__((packed)) Rec { uint32_t ts; int16_t ph100, rx, t10; uint16_t flags; };
const uint16_t F_EVENT = 8, F_MANUAL = 64, F_REFILL = 128;   // bits 4-5 : numéro de la pompe
const size_t MAX_CLOUD_BYTES = 72000;      // 6 000 lignes : environ 40 jours sans internet
const int CLOUD_BATCH = 60;
String cloudCode; volatile bool cloudOn = false;
volatile int cloudResult = 0;              // 0 = aucun envoi, 1 = envoyé, 2 = code refusé, sinon code d'erreur HTTP
SemaphoreHandle_t fsMutex; size_t cloudPos = 0; bool fsOk = false;
volatile bool cloudKick = false; volatile uint32_t cloudGen = 0;

/// Supprime le début d'un journal. Retourne le nombre d'octets retirés.
size_t dropHead(const char* name, const char* tmpName, size_t bytes) {
  File src = LittleFS.open(name, "r");
  if (!src) return 0;
  if (bytes >= src.size()) { bytes = src.size(); src.close(); LittleFS.remove(name); return bytes; }
  File tmp = LittleFS.open(tmpName, "w");
  if (!tmp) { src.close(); return 0; }
  src.seek(bytes);
  uint8_t buf[512]; int n; bool ok = true;
  while ((n = src.read(buf, sizeof(buf))) > 0) { ok &= tmp.write(buf, n) == (size_t)n; feedLoopWDT(); }
  src.close(); tmp.close();
  if (!ok) { LittleFS.remove(tmpName); return 0; }   // flash pleine : on garde l'original
  LittleFS.remove(name); LittleFS.rename(tmpName, name); return bytes;
}
void cloudAppend(const Rec& r) {           // appelé par loop()
  if (!fsOk || !cloudOn || r.ts < 1700000000UL) return;
  xSemaphoreTake(fsMutex, portMAX_DELAY);
  size_t size = 0; File f = LittleFS.open(CLOUD_FILE, "a");
  if (f) { f.write((const uint8_t*)&r, sizeof(r)); size = f.size(); f.close(); }
  if (size > MAX_CLOUD_BYTES) { size_t d = dropHead(CLOUD_FILE, CLOUD_TMP, (MAX_CLOUD_BYTES / 4 / sizeof(Rec)) * sizeof(Rec)); cloudPos = cloudPos > d ? cloudPos - d : 0; cloudGen++; }
  xSemaphoreGive(fsMutex);
}
void cloudClear() {
  xSemaphoreTake(fsMutex, portMAX_DELAY); if (LittleFS.exists(CLOUD_FILE)) LittleFS.remove(CLOUD_FILE); cloudPos = 0; cloudGen++; xSemaphoreGive(fsMutex);
}
uint32_t cloudPending() {
  if (!fsOk) return 0;
  xSemaphoreTake(fsMutex, portMAX_DELAY);
  size_t n = 0; if (LittleFS.exists(CLOUD_FILE)) { File f = LittleFS.open(CLOUD_FILE, "r"); if (f) { n = f.size(); f.close(); } }
  n = n > cloudPos ? n - cloudPos : 0; xSemaphoreGive(fsMutex); return n / sizeof(Rec);
}
String cloudNum(int16_t v) { return v == INT16_MIN ? String("null") : String((int)v); }
String cloudState();                       // défini plus bas : bidons, mode, version
/// Envoie un paquet. Retourne true s'il reste des lignes à envoyer tout de suite.
bool cloudStep() {
  Rec b[CLOUD_BATCH]; int n = 0; uint32_t gen;
  xSemaphoreTake(fsMutex, portMAX_DELAY);
  gen = cloudGen;
  if (LittleFS.exists(CLOUD_FILE)) { File f = LittleFS.open(CLOUD_FILE, "r"); if (f) { if (f.size() > cloudPos) { f.seek(cloudPos); n = f.read((uint8_t*)b, sizeof(b)) / (int)sizeof(Rec); } f.close(); } }
  xSemaphoreGive(fsMutex);
  xSemaphoreTake(netMutex, portMAX_DELAY); String code = cloudCode; xSemaphoreGive(netMutex);
  String body = "{\"p_code\":\"" + jsonEsc(code) + "\",\"p_lignes\":["; body.reserve(200 + n * 34);
  for (int i = 0; i < n; i++) body += String(i ? "," : "") + "[" + String(b[i].ts) + "," + cloudNum(b[i].ph100) + "," + cloudNum(b[i].rx) + "," + cloudNum(b[i].t10) + "," + String((unsigned)b[i].flags) + "]";
  body += "],\"p_etat\":" + cloudState() + "}";
  WiFiClientSecure client; client.setInsecure();
  HTTPClient https; https.setTimeout(10000);
  int http = -1;
  if (https.begin(client, String(CLOUD_URL))) { https.addHeader("apikey", CLOUD_KEY); https.addHeader("Content-Type", "application/json"); http = https.POST(body); https.end(); }
  Serial.printf("Suivi en ligne : %d lignes, code HTTP %d\n", n, http);
  cloudResult = http == 200 ? 1 : http == 401 || http == 403 ? 2 : http;
  if (http != 200) return false;
  xSemaphoreTake(fsMutex, portMAX_DELAY);
  bool more = false;
  if (gen == cloudGen && n) {               // le fichier n'a pas été raccourci pendant l'envoi
    cloudPos += n * sizeof(Rec);
    File f = LittleFS.open(CLOUD_FILE, "r"); size_t size = f ? f.size() : 0; if (f) f.close();
    if (cloudPos >= size) { LittleFS.remove(CLOUD_FILE); cloudPos = 0; } else more = true;
  } else more = n > 0;
  xSemaphoreGive(fsMutex);
  return more;
}

void netTask(void*) {
  uint32_t lastTry = 0; bool was = false; uint32_t retryAt = 0; Mail* pending = nullptr; Sms* sms = nullptr; uint32_t smsAt = 0; Push* push = nullptr; uint32_t pushAt = 0; uint32_t cloudAt = 0;
  for (;;) {
    NetCfg c = netCopy();
    bool up = WiFi.status() == WL_CONNECTED;
    if (up && !was) configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org", "time.google.com");
    was = up;
    if (c.ssid.length() && (wifiKick || (!up && millis() - lastTry > 60000))) {
      wifiKick = false; lastTry = millis();
      WiFi.mode(WIFI_STA); WiFi.disconnect(); WiFi.begin(c.ssid.c_str(), c.wpwd.c_str());
    }
    if (!push) xQueueReceive(pushQueue, &push, 0);
    if (push && up && (push->tries == 0 || (int32_t)(millis() - pushAt) >= 0)) {
      int code = sendPush(*push);
      pushResult = code == 200 ? 1 : code;
      if (code == 200 || ++push->tries >= 30) { delete push; push = nullptr; }   // internet coupé : nouvel essai pendant 1 h
      else pushAt = millis() + 120000;
    }
    if (!sms) xQueueReceive(smsQueue, &sms, 0);
    if (sms && up && (sms->tries == 0 || (int32_t)(millis() - smsAt) >= 0)) {
      int code = sendSms(c, sms->text);
      smsResult = code == 200 ? 1 : code;
      if (code == 200 || code == 400 || code == 403 || ++sms->tries >= 5) { delete sms; sms = nullptr; }   // 400 / 403 : réglage à corriger
      else smsAt = millis() + 120000;
    }
    if (!pending) xQueueReceive(mailQueue, &pending, 0);
    if (pending && up && timeValid() && (pending->tries == 0 || (int32_t)(millis() - retryAt) >= 0)) {
      bool ok = isOutlook(c) ? sendViaGraph(c, *pending) : sendViaSmtp(c, *pending);
      mailResult = ok ? 1 : 2;
      if (ok || ++pending->tries >= 3) { delete pending; pending = nullptr; }
      else retryAt = millis() + 300000;
    }
    if (up && cloudOn && timeValid() && !push && !sms && (cloudKick || (int32_t)(millis() - cloudAt) >= 0)) {   // les alertes passent d'abord
      cloudKick = false;
      bool more = cloudStep(); cloudAt = millis() + (more ? 2000 : 600000);
    }
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

// ---------------------------------------------------------------------------
//  ALERTES — une par évènement, mémorisées pour l'appli, email espacé de 6 h
// ---------------------------------------------------------------------------
enum AlertId { A_PH_HIGH, A_PH_LOW, A_RX_LOW, A_RX_HIGH, A_PROBE_PH, A_PROBE_RX,
               A_TANK0, A_TANK1, A_TANK2, A_NOEFF0, A_NOEFF1, A_NOEFF2,
               A_DAY0, A_DAY1, A_DAY2, A_FLOW, A_COUNT };
const char* const ALERT_KEY[A_COUNT] = { "ph_high", "ph_low", "redox_low", "redox_high", "sonde_ph", "sonde_redox",
  "bidon_ph_minus", "bidon_ph_plus", "bidon_chlore", "sans_effet_ph_minus", "sans_effet_ph_plus", "sans_effet_chlore",
  "max_jour_ph_minus", "max_jour_ph_plus", "max_jour_chlore", "debit" };
const char* const ALERT_TEXT[A_COUNT] = { "pH trop haut", "pH trop bas", "Redox trop bas", "Redox trop haut",
  "Sonde pH : valeur impossible, dosage bloque", "Sonde Redox : valeur impossible, dosage bloque",
  "Bidon pH- presque vide", "Bidon pH+ presque vide", "Bidon chlore presque vide",
  "pH- : doses sans effet, dosage bloque", "pH+ : doses sans effet, dosage bloque", "Chlore : doses sans effet, dosage bloque",
  "pH- : maximum du jour atteint", "pH+ : maximum du jour atteint", "Chlore : maximum du jour atteint",
  "Plus de circulation d'eau pendant une injection" };
bool alertOn[A_COUNT]; bool alertMailed[A_COUNT]; uint32_t alertMailAt[A_COUNT]; bool alertSent[A_COUNT]; uint32_t alertSmsAt[A_COUNT]; bool alertPushed[A_COUNT]; uint32_t alertPushAt[A_COUNT];
struct AlertLog { uint32_t ts; uint8_t id; float v; } alertLog[20]; uint8_t alertN = 0, alertPos = 0;

void setAlert(AlertId id, bool on, float value) {
  if (!on) { alertOn[id] = false; return; }
  if (alertOn[id]) return;
  alertOn[id] = true;
  st.alerts++;
  uint32_t ts = timeValid() ? (uint32_t)time(nullptr) : 0;
  alertLog[alertPos] = { ts, (uint8_t)id, value }; alertPos = (alertPos + 1) % 20; if (alertN < 20) alertN++;
  Serial.printf("ALERTE %s (%.2f)\n", ALERT_KEY[id], value);
  if (!cfg.alerts) return;
  sendResponse("alert", true, "\"type\":\"" + String(ALERT_KEY[id]) + "\",\"value\":" + num(value, 2) + ",\"ts\":" + String(ts));
  if (!alertPushed[id] || millis() - alertPushAt[id] > MAIL_REPEAT_MS) {
    String t = id >= A_TANK0 && id <= A_TANK2 ? "Reste environ " + num(value, 0) + " mL, pense a recharger.\n" : String("");
    t += "pH " + num(phP.value, 2) + ", Redox " + num(rxP.value, 0) + " mV, eau " + num(waterTemp, 1) + " C";
    if (queuePush(ALERT_TEXT[id], t)) { alertPushed[id] = true; alertPushAt[id] = millis(); }
  }
  if (!alertSent[id] || millis() - alertSmsAt[id] > MAIL_REPEAT_MS) {
    String t = "MySmartPool : " + String(ALERT_TEXT[id]) + ".";
    if (id >= A_TANK0 && id <= A_TANK2) t += " Reste environ " + num(value, 0) + " mL, pense a recharger.";
    t += " pH " + num(phP.value, 2) + ", Redox " + num(rxP.value, 0) + " mV.";
    bool sent = queueSms(t);
#if defined(MODEM_4G)
    sent = gsmAlert(t) || sent;
#endif
    if (sent) { alertSent[id] = true; alertSmsAt[id] = millis(); }
  }
  if (!alertMailed[id] || millis() - alertMailAt[id] > MAIL_REPEAT_MS) {
    String body = String(ALERT_TEXT[id]) + ".\n\npH : " + num(phP.value, 2) + "\nRedox : " + num(rxP.value, 0)
                + " mV\nEau : " + num(waterTemp, 1) + " C\n";
    if (queueMail("MySmartPool - " + String(ALERT_TEXT[id]), body)) { alertMailed[id] = true; alertMailAt[id] = millis(); }
  }
}

// ---------------------------------------------------------------------------
//  ÉTALONNAGE — 1 ou 2 points, moyenne sur 10 s, refusé si la mesure bouge
// ---------------------------------------------------------------------------
struct CalPoint { float ref, mv; };
struct CalSession { CalPoint p[2]; uint8_t n = 0; } calPh, calRx;
bool calActive = false; uint32_t calSince = 0;

const char* computeCal(const CalSession& s, Cal& c, bool isPh) {   // nullptr si réussi
  if (s.n == 0) return "aucun_point";
  Cal r = c;
  if (s.n == 2) {
    float dmv = s.p[1].mv - s.p[0].mv, dref = s.p[1].ref - s.p[0].ref;
    if (fabsf(dmv) < 20) return "points_identiques";
    r.slope = dref / dmv;
  }
  float mvPerUnit = fabsf(1.0f / r.slope);
  if (isPh ? (mvPerUnit < 60 || mvPerUnit > 260) : (fabsf(r.slope) < 0.2f || fabsf(r.slope) > 12)) return "pente_anormale";
  r.offset = s.p[0].ref - s.p[0].mv * r.slope;
  r.pts = s.n; r.date = timeValid() ? (uint32_t)time(nullptr) : 0;
  c = r; return nullptr;
}

// ---------------------------------------------------------------------------
//  HISTORIQUE — 12 octets par mesure, en mémoire flash
// ---------------------------------------------------------------------------
#define LOG_FILE "/hist3.bin"
#define LOG_TMP  "/hist3.tmp"
const size_t MAX_LOG_BYTES = 360000;    // 30 000 mesures, environ 100 jours à 5 min
File syncFile; uint32_t syncLeft = 0, syncCount = 0; bool syncing = false, syncV2 = false, syncEvents = false;

int16_t toI16(float v) { return isnan(v) ? INT16_MIN : (int16_t)constrain(lroundf(v), -32767L, 32767L); }
Rec makeRec() {
  Rec r; r.ts = (uint32_t)time(nullptr);
  r.ph100 = toI16(phP.value * 100); r.rx = toI16(rxP.value); r.t10 = toI16(waterTemp * 10);
  r.flags = (phP.fault ? 1 : 0) | (rxP.fault ? 2 : 0) | (calActive ? 4 : 0);
  return r;
}
void dropOldest(size_t bytes) { dropHead(LOG_FILE, LOG_TMP, bytes); }
void logRec(const Rec& r) {
  File f = LittleFS.open(LOG_FILE, "a");
  if (!f) return;
  f.write((const uint8_t*)&r, sizeof(r)); size_t size = f.size(); f.close();
  if (size > MAX_LOG_BYTES && !syncing) dropOldest((MAX_LOG_BYTES / 2 / sizeof(Rec)) * sizeof(Rec));
}
void logMeasurement() { if (fsOk && timeValid()) logRec(makeRec()); }   // sans heure fiable, rien d'exploitable
/// Injection ou bidon rempli, dans le même journal que les mesures. ml x10, ou mL / 10 pour un remplissage.
void logEvent(uint8_t p, float ml, uint32_t ms, uint16_t kind) {
  if (!fsOk || !timeValid()) return;
  Rec r; r.ts = (uint32_t)time(nullptr); r.ph100 = INT16_MIN;
  r.rx = toI16(kind == F_REFILL ? ml / 10 : ml * 10); r.t10 = toI16(ms / 100.0f); r.flags = F_EVENT | (p << 4) | kind;
  logRec(r); cloudAppend(r);
}
/// Appelé chaque seconde : moyenne de 10 minutes pour le suivi en ligne.
void cloudSample() {
  static float sum[3]; static uint16_t n[3], total = 0, bad[3]; static uint32_t slot = 0;
  if (!cloudOn || !timeValid()) { total = 0; for (int i = 0; i < 3; i++) { sum[i] = 0; n[i] = bad[i] = 0; } slot = 0; return; }
  uint32_t ts = (uint32_t)time(nullptr), k = ts / 600;
  if (slot && k != slot && total) {
    Rec r; r.ts = slot * 600 + 599 < ts ? slot * 600 + 599 : ts;
    r.ph100 = n[0] ? toI16(sum[0] / n[0] * 100) : INT16_MIN; r.rx = n[1] ? toI16(sum[1] / n[1]) : INT16_MIN; r.t10 = n[2] ? toI16(sum[2] / n[2] * 10) : INT16_MIN;
    r.flags = (bad[0] * 2 > total ? 1 : 0) | (bad[1] * 2 > total ? 2 : 0) | (bad[2] * 2 > total ? 4 : 0);
    cloudAppend(r); total = 0; for (int i = 0; i < 3; i++) { sum[i] = 0; n[i] = bad[i] = 0; }
  }
  slot = k; if (total < 60000) total++;
  if (calActive) { bad[2]++; return; }
  if (phP.fault) bad[0]++; else { sum[0] += phP.value; n[0]++; }
  if (rxP.fault) bad[1]++; else { sum[1] += rxP.value; n[1]++; }
  if (!isnan(waterTemp)) { sum[2] += waterTemp; n[2]++; }
}
uint32_t logCount() {
  if (!fsOk || !LittleFS.exists(LOG_FILE)) return 0;
  File f = LittleFS.open(LOG_FILE, "r"); uint32_t n = f ? f.size() / sizeof(Rec) : 0; if (f) f.close(); return n;
}
String base64(const uint8_t* d, size_t n) {
  static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  String o; o.reserve((n + 2) / 3 * 4);
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = d[i] << 16 | (i + 1 < n ? d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
    o += T[v >> 18]; o += T[(v >> 12) & 63];
    o += i + 1 < n ? T[(v >> 6) & 63] : '='; o += i + 2 < n ? T[v & 63] : '=';
  }
  return o;
}
void endSync() { if (syncFile) syncFile.close(); syncing = false; }
void startSync(bool v2, bool events) {
  endSync(); syncEvents = events;
  syncCount = syncLeft = logCount(); syncV2 = v2;
  sendResponse("sync_request", true, "\"count\":" + String(v2 ? syncCount : syncCount * 3));
  if (syncCount) syncFile = LittleFS.open(LOG_FILE, "r");
  syncing = true;
}
void stepSync() {     // quelques mesures à chaque tour : la régulation continue
  if (!syncing) return;
  if (!linkUp()) { endSync(); syncCount = 0; return; }
  for (int k = 0; k < 4 && syncLeft; k++) {
    Rec b[13]; uint32_t want = syncV2 ? (syncLeft < 13 ? syncLeft : 13) : 1;
    int got = syncFile.read((uint8_t*)b, want * sizeof(Rec));
    if (got != (int)(want * sizeof(Rec))) { endSync(); syncCount = 0; sendError("sync_request", "lecture"); return; }
    syncLeft -= want;
    if (!syncEvents) for (uint32_t i = 0; i < want; i++) if (b[i].flags & F_EVENT) b[i].ph100 = b[i].rx = b[i].t10 = INT16_MIN;   // appli 3.5 et avant
    if (syncV2) sendJson("{\"sync\":\"b\",\"d\":\"" + base64((uint8_t*)b, got) + "\"}");
    else if (b[0].flags & F_EVENT) continue;
    else {            // ancienne appli : une valeur par message
      String ts = ",\"ts\":" + String(b[0].ts) + ",\"v\":";
      sendJson("{\"sync\":\"point\",\"t\":0" + ts + String(b[0].ph100 / 100.0f, 2) + "}");
      sendJson("{\"sync\":\"point\",\"t\":1" + ts + String(b[0].rx) + "}");
      if (b[0].t10 != INT16_MIN) sendJson("{\"sync\":\"point\",\"t\":2" + ts + String(b[0].t10 / 10.0f, 1) + "}");
    }
  }
  if (syncLeft == 0) { endSync(); sendJson("{\"resp\":\"sync_request\",\"status\":\"done\",\"n\":" + String(syncCount) + "}"); }
}

// ---------------------------------------------------------------------------
//  RÉGULATION
// ---------------------------------------------------------------------------
struct Track { uint32_t outSince = 0; bool out = false; uint8_t doses = 0; float first = 0; bool locked = false; } track[3];
const char *whyPh = "demarrage", *whyRx = "demarrage";
uint32_t flowSince = 0; bool flowWas = false; uint8_t lastPump = NO_PUMP; uint32_t dayMillis = 0;

uint32_t computeDoseMs(uint8_t p, float deviation) {
  if (!cfg.dosing || cfg.flow[p] <= 0) return DOSE_MS_DEFAULT;
  float ml = cfg.volume * cfg.rate[p] * deviation / (p == CHLORE ? 100.0f : 0.1f);
  float ms = ml / cfg.flow[p] * 60000.0f;
  return (uint32_t)constrain(ms, 500.0f, (float)DOSE_MS_MAX);
}
void accountDose(uint8_t p, uint32_t ms, bool manual) {
  float ml = ms / 60000.0f * cfg.flow[p];
  logEvent(p, ml, ms, manual ? F_MANUAL : 0);
  st.dayMs[p] += ms; st.doseMs[p] += ms; st.doseMl[p] += ml;
  st.remain[p] = st.remain[p] > ml ? st.remain[p] - ml : 0;
  saveState();                       // avant la fin de la dose : un redémarrage ne remet rien à zéro
  setAlert((AlertId)(A_TANK0 + p), st.remain[p] < cfg.tank[p] * 0.10f, st.remain[p]);
}
void checkDay() {
  if (timeValid()) {
    int32_t d = localDay(time(nullptr));
    if (d != st.dayNum) {
      st.dayNum = d; for (int i = 0; i < 3; i++) { st.dayMs[i] = 0; setAlert((AlertId)(A_DAY0 + i), false, 0); }
      saveState();
    }
  } else if (millis() - dayMillis > 86400000UL) {
    dayMillis = millis(); for (int i = 0; i < 3; i++) st.dayMs[i] = 0; saveState();
  }
}
const char* commonBlock(uint32_t now) {
  if (!cfg.autoMode) return "manuel";
  if (calActive) return "etalonnage";
  if (now < WARMUP_MS) return "demarrage";
  if (!flowWas || now - flowSince < FLOW_STABLE_MS) return "debit";
  if (pumpActive != NO_PUMP) return "injection";
  if (mixLeft(now)) return "melange";
  return nullptr;
}
void setOut(uint8_t p, bool out, uint32_t now) {
  Track& t = track[p];
  if (out && !t.out) { t.out = true; t.outSince = now; }
  if (!out) { t.out = false; t.doses = 0; }
}
bool confirmed(uint8_t p, uint32_t now) { return track[p].out && now - track[p].outSince >= CONFIRM_MS; }

/// Retourne la raison du blocage, ou nullptr si la dose est partie.
const char* tryDose(uint8_t p, float value, float deviation, uint32_t now) {
  Track& t = track[p];
  if (t.locked) return "sans_effet";
  if (!confirmed(p, now)) return "confirmation";
  if (t.doses >= NO_EFFECT_DOSES) {
    float gain = p == ACID ? t.first - value : value - t.first;
    if (gain < (p == CHLORE ? 20.0f : 0.1f)) {
      t.locked = true; setAlert((AlertId)(A_NOEFF0 + p), true, value); return "sans_effet";
    }
    t.doses = 0;
  }
  uint32_t ms = computeDoseMs(p, deviation), cap = cfg.maxDaySec * 1000UL;
  uint32_t left = st.dayMs[p] < cap ? cap - st.dayMs[p] : 0;
  if (left < 500) { setAlert((AlertId)(A_DAY0 + p), true, value); return "max_jour"; }
  if (ms > left) ms = left;
  if (st.remain[p] <= 0) return "bidon_vide";
  if (!requestPump(p, ms, false)) return "injection";
  if (t.doses++ == 0) t.first = value;
  lastPump = p;
  accountDose(p, ms, false);
  Serial.printf("DOSE %s %lu ms\n", PUMP_NAME[p], (unsigned long)ms);
  sendResponse("dose", true, "\"p\":\"" + String(PUMP_NAME[p]) + "\",\"ms\":" + String(ms));
  return nullptr;
}
void regulate(uint32_t now) {
  bool fl = flowOk();
  if (fl && !flowWas) flowSince = now;
  flowWas = fl;
  if (pumpCut) { pumpCut = false; setAlert(A_FLOW, true, 0); }
  else if (fl && now - flowSince > 600000UL) setAlert(A_FLOW, false, 0);

  float ph = phP.value, rx = rxP.value;
  bool phUse = !phP.fault && !calActive, rxUse = !rxP.fault && !calActive;
  setOut(ACID,   phUse && ph > cfg.phHigh, now);
  setOut(BASE,   phUse && ph < cfg.phLow,  now);
  setOut(CHLORE, rxUse && rx < cfg.rxLow,  now);

  // Alertes (indépendantes du mode automatique)
  static uint32_t rxHighSince = 0; static bool rxHigh = false;
  bool hi = rxUse && rx > cfg.rxHigh; if (hi && !rxHigh) rxHighSince = now; rxHigh = hi;
  if (confirmed(ACID, now)) setAlert(A_PH_HIGH, true, ph);     else if (phUse && ph < cfg.phHigh - 0.05f) setAlert(A_PH_HIGH, false, 0);
  if (confirmed(BASE, now)) setAlert(A_PH_LOW, true, ph);      else if (phUse && ph > cfg.phLow + 0.05f)  setAlert(A_PH_LOW, false, 0);
  if (confirmed(CHLORE, now)) setAlert(A_RX_LOW, true, rx);    else if (rxUse && rx > cfg.rxLow + 10)     setAlert(A_RX_LOW, false, 0);
  if (hi && now - rxHighSince > CONFIRM_MS) setAlert(A_RX_HIGH, true, rx); else if (rxUse && rx < cfg.rxHigh - 10) setAlert(A_RX_HIGH, false, 0);
  if (now > WARMUP_MS && !calActive) { setAlert(A_PROBE_PH, phP.fault, ph); setAlert(A_PROBE_RX, rxP.fault, rx); }

  // Dosage
  const char* common = commonBlock(now);
  whyPh = phP.fault ? "sonde" : cfg.ph.pts < 2 ? "non_etalonnee" : (!track[ACID].out && !track[BASE].out) ? "ok" : common;
  whyRx = rxP.fault ? "sonde" : cfg.rx.pts < 2 ? "non_etalonnee" : !track[CHLORE].out ? "ok" : common;
  if (!cfg.autoMode) { whyPh = whyRx = "manuel"; return; }
  if (calActive)     { whyPh = whyRx = "etalonnage"; return; }
  // Priorité au pH, mais en alternance pour que le chlore ne soit jamais oublié.
  for (int turn = 0; turn < 2; turn++) {
    bool chl = (lastPump == ACID || lastPump == BASE) ? turn == 0 : turn == 1;
    const char*& why = chl ? whyRx : whyPh;
    if (why) continue;
    if (pumpActive != NO_PUMP) { why = "injection"; continue; }
    if (chl) why = tryDose(CHLORE, rx, cfg.rxLow - rx, now);
    else if (track[ACID].out) why = tryDose(ACID, ph, ph - cfg.phHigh, now);
    else why = tryDose(BASE, ph, cfg.phLow - ph, now);
    if (!why) why = "injection";
  }
}

// ---------------------------------------------------------------------------
//  Statistiques et rapport hebdomadaire (vendredi à partir de 18 h)
// ---------------------------------------------------------------------------
const int REPORT_WEEKDAY = 5, REPORT_HOUR = 18;
void weekStats() {
  if (calActive) return;
  if (!phP.fault) { st.n++; st.phSum += phP.value; st.phMin = min(st.phMin, phP.value); st.phMax = max(st.phMax, phP.value); }
  if (!rxP.fault) { st.nRx++; st.rxSum += rxP.value; st.rxMin = min(st.rxMin, rxP.value); st.rxMax = max(st.rxMax, rxP.value); }
  if (!isnan(waterTemp)) { st.nT++; st.tSum += waterTemp; }
}
bool sendReport() {
  String b = "Rapport hebdomadaire MySmartPool\n\npH : " + num(phP.value, 2);
  if (st.n) b += " (moyenne " + String(st.phSum / st.n, 2) + ", min " + String(st.phMin, 2) + ", max " + String(st.phMax, 2) + ")";
  b += "\nRedox : " + num(rxP.value, 0) + " mV";
  if (st.nRx) b += " (moyenne " + String(st.rxSum / st.nRx, 0) + ", min " + String(st.rxMin, 0) + ", max " + String(st.rxMax, 0) + ")";
  if (st.nT) b += "\nEau : " + String(st.tSum / st.nT, 1) + " C en moyenne";
  const char* label[3] = { "pH-", "pH+", "Chlore" };
  b += "\n\nInjections de la semaine\n";
  for (int i = 0; i < 3; i++) {
    b += "  " + String(label[i]) + " : " + String(st.doseMl[i], 0) + " mL (" + String(st.doseMs[i] / 60000.0f, 1) + " min), reste environ " + String(st.remain[i], 0) + " mL";
    if (st.doseMl[i] > 1) b += ", soit " + String((int)(st.remain[i] / (st.doseMl[i] / 7))) + " jours";
    b += "\n";
  }
  b += "\nAlertes de la semaine : " + String(st.alerts) + "\n";
  return queueMail("MySmartPool - Rapport hebdomadaire", b);
}
void checkReport() {
  if (!timeValid()) return;
  time_t t = time(nullptr); struct tm m; localtime_r(&t, &m);
  int32_t d = localDay(t);
  if (m.tm_wday != REPORT_WEEKDAY || m.tm_hour < REPORT_HOUR || st.lastReport == d) return;
  if (!sendReport()) return;
  st.lastReport = d; resetWeek(); saveState();
}

// ---------------------------------------------------------------------------
//  Messages vers l'appli
// ---------------------------------------------------------------------------
bool liveOn = false; uint32_t liveSince = 0;
void sendLive() {
  sendJson("{\"live\":1,\"ph\":" + num(phP.value, 2) + ",\"pmv\":" + num(phP.mean(), 0) + ",\"ps\":" + (phP.span() <= STABLE_MV ? "1" : "0")
    + ",\"rx\":" + num(rxP.value, 0) + ",\"rmv\":" + num(rxP.mean(), 0) + ",\"rs\":" + (rxP.span() <= STABLE_MV ? "1" : "0")
    + ",\"t\":" + num(waterTemp, 1) + ",\"pump\":" + String(pumpActive == NO_PUMP ? -1 : (int)pumpActive)
    + ",\"pf\":" + (phP.fault ? "1" : "0") + ",\"rf\":" + (rxP.fault ? "1" : "0") + "}");
}
String arr(float a, float b, float c, int d) { return "[" + String(a, d) + "," + String(b, d) + "," + String(c, d) + "]"; }
#if defined(MODEM_4G)
String operatorCopy() { xSemaphoreTake(netMutex, portMAX_DELAY); String o = gsmOperator; xSemaphoreGive(netMutex); return o; }
#endif
String cloudState() { return "{\"rem\":" + arr(st.remain[0], st.remain[1], st.remain[2], 0) + ",\"auto\":" + (cfg.autoMode ? "true" : "false") + ",\"fw\":\"" FW_VERSION "\"}"; }
void sendStatus() {
  uint32_t now = millis();
  uint32_t mix = mixLeft(now);
  sendResponse("status", true, "\"fw\":\"" FW_VERSION "\",\"up\":" + String(now / 1000) + ",\"auto\":" + (cfg.autoMode ? "true" : "false")
    + ",\"why_ph\":\"" + String(whyPh ? whyPh : "") + "\",\"why_rx\":\"" + String(whyRx ? whyRx : "") + "\",\"mix\":" + String(mix)
    + ",\"day\":" + arr(st.dayMs[0] / 1000.0f, st.dayMs[1] / 1000.0f, st.dayMs[2] / 1000.0f, 0)
    + ",\"rem\":" + arr(st.remain[0], st.remain[1], st.remain[2], 0)
    + ",\"cal_ph\":" + String(cfg.ph.pts) + ",\"cal_rx\":" + String(cfg.rx.pts) + ",\"cd_ph\":" + String(cfg.ph.date) + ",\"cd_rx\":" + String(cfg.rx.date)
    + ",\"flow\":" + (flowOk() ? "true" : "false") + ",\"wifi\":" + (WiFi.status() == WL_CONNECTED ? "true" : "false")
    + ",\"mail\":" + String(mailResult) + ",\"sms\":" + String(smsResult) + ",\"push\":" + String(pushResult)
#if defined(MODEM_4G)
    + ",\"gsm\":\"" + String((const char*)gsmState) + "\",\"gsmq\":" + String((int)gsmSignal) + ",\"gsmr\":" + String((int)gsmResult) + ",\"gsmop\":\"" + jsonEsc(operatorCopy()) + "\""
#endif
    + ",\"time\":" + (timeValid() ? "true" : "false")
    + ",\"cloud\":" + String((int)cloudResult) + ",\"cloudq\":" + String(cloudPending())
    + ",\"log\":" + String(logCount()) + ",\"heap\":" + String(ESP.getFreeHeap()));
}
void sendConfig() {
  sendResponse("config", true, "\"alerts\":" + String(cfg.alerts ? "true" : "false") + ",\"flow_en\":" + (cfg.flowSensor ? "true" : "false")
    + ",\"dosing\":" + (cfg.dosing ? "true" : "false")
    + ",\"ph_low\":" + String(cfg.phLow, 2) + ",\"ph_high\":" + String(cfg.phHigh, 2) + ",\"redox_low\":" + String(cfg.rxLow, 0) + ",\"redox_high\":" + String(cfg.rxHigh, 0)
    + ",\"minutes\":" + String(cfg.intervalMin) + ",\"mix\":" + String(cfg.mixMin) + ",\"maxs\":" + String(cfg.maxDaySec) + ",\"vol\":" + String(cfg.volume, 1)
    + ",\"rate\":" + arr(cfg.rate[0], cfg.rate[1], cfg.rate[2], 2) + ",\"flow\":" + arr(cfg.flow[0], cfg.flow[1], cfg.flow[2], 1) + ",\"tank\":" + arr(cfg.tank[0], cfg.tank[1], cfg.tank[2], 0)
    + ",\"ssid\":\"" + jsonEsc(net.ssid) + "\",\"to\":\"" + jsonEsc(net.to) + "\",\"from\":\"" + jsonEsc(net.from) + "\",\"host\":\"" + jsonEsc(net.host) + "\",\"port\":" + String(net.port)
#if defined(MODEM_4G)
    + ",\"gsm1\":\"" + jsonEsc(gsm.num[0]) + "\",\"gsm2\":\"" + jsonEsc(gsm.num[1]) + "\",\"gsm_pin\":" + (gsm.pin.length() ? "true" : "false")
#endif
    + ",\"cloud_on\":" + (cloudOn ? "true" : "false")
    + ",\"push_on\":" + (pushOn ? "true" : "false") + ",\"topic\":\"" + pushTopic + "\""
    + ",\"smsu\":\"" + jsonEsc(net.smsUser) + "\",\"ip\":\"" + (WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : String("")) + "\",\"lport\":" + String(TCP_PORT) + ",\"lkey\":\"" + linkKey + "\"");
}
void sendAlerts() {
  for (int k = 0; k < alertN; k++) {
    AlertLog& a = alertLog[(alertPos + 20 - alertN + k) % 20];
    sendJson("{\"resp\":\"alert\",\"status\":\"ok\",\"old\":true,\"type\":\"" + String(ALERT_KEY[a.id]) + "\",\"value\":" + num(a.v, 2) + ",\"ts\":" + String(a.ts) + "}");
  }
}
void measureAndSend() {
  logMeasurement(); weekStats();
  if (!deviceConnected) return;
  String v = String(phP.value, 2); chPh->setValue((uint8_t*)v.c_str(), v.length()); chPh->notify();
  v = String(rxP.value, 0);        chRx->setValue((uint8_t*)v.c_str(), v.length()); chRx->notify();
  if (!isnan(waterTemp)) { v = String(waterTemp, 1); chT->setValue((uint8_t*)v.c_str(), v.length()); chT->notify(); }
}
uint32_t lastMeasure = 0; bool measured = false;

int pumpIndex(const String& s) { for (int i = 0; i < 3; i++) if (s == PUMP_NAME[i]) return i; return -1; }

// ---------------------------------------------------------------------------
//  Commandes de l'appli (celles de la v2 restent acceptées)
// ---------------------------------------------------------------------------
void handleCommand(const String& j) {
  String cmd = jsonString(j, "cmd");
  if (cmd == "ping") return sendResponse(cmd, true);
  Serial.println("CMD " + cmd);

  if (cmd == "stop") { cfg.autoMode = false; stopPumps(); saveConfig(); sendResponse(cmd, true); }
  else if (cmd == "set_mode") {
    cfg.autoMode = jsonBool(j, "auto"); if (!cfg.autoMode) stopPumps(); saveConfig(); sendResponse(cmd, true);
  }
  else if (cmd == "unlock") {
    for (int i = 0; i < 3; i++) { track[i].locked = false; track[i].doses = 0; setAlert((AlertId)(A_NOEFF0 + i), false, 0); }
    sendResponse(cmd, true);
  }
  else if (cmd == "pump") {                       // marche manuelle : amorçage, mesure de débit
    int p = pumpIndex(jsonString(j, "p")); double s = jsonNumber(j, "s");
    if (p < 0 || isnan(s) || s <= 0 || s > MANUAL_MS_MAX / 1000) return sendError(cmd, "parametre");
    if (cfg.autoMode) return sendError(cmd, "mode_auto");
    uint32_t ms = (uint32_t)(s * 1000);
    if (!requestPump(p, ms, true)) return sendError(cmd, "pompe_occupee");
    lastPump = p; accountDose(p, ms, true); sendResponse(cmd, true);
  }
  else if (cmd == "get_status") sendStatus();
  else if (cmd == "get_config") sendConfig();
  else if (cmd == "get_alerts") sendAlerts();
  else if (cmd == "live") { liveOn = jsonBool(j, "on"); liveSince = millis(); sendResponse(cmd, true); }
  else if (cmd == "set_time") {
    double u = jsonNumber(j, "unix");
    if (isnan(u) || u < 1700000000.0 || u > 4102444800.0) return sendError(cmd, "parametre");
    struct timeval tv = { (time_t)u, 0 }; settimeofday(&tv, nullptr); checkDay(); sendResponse(cmd, true);
  }
  else if (cmd == "set_interval") {
    double m = jsonNumber(j, "minutes");
    if (isnan(m) || m < 1 || m > 1440) return sendError(cmd, "parametre");
    cfg.intervalMin = (uint32_t)m; saveConfig(); sendResponse(cmd, true, "\"minutes\":" + String(cfg.intervalMin));
  }
  else if (cmd == "set_alerts") {
    float a, b, c, d;
    if (!readNum(j, "ph_low", 6, 8.5, a) || !readNum(j, "ph_high", 6, 8.5, b) || !readNum(j, "redox_low", 200, 900, c)
        || !readNum(j, "redox_high", 200, 950, d) || b - a < 0.2f || d - c < 20) return sendError(cmd, "seuils");
    cfg.alerts = jsonBool(j, "enabled"); cfg.phLow = a; cfg.phHigh = b; cfg.rxLow = c; cfg.rxHigh = d;
    saveConfig(); sendResponse(cmd, true);
  }
  else if (cmd == "set_safety") {
    float mix, maxs;
    if (!readNum(j, "mix", 5, 240, mix) || !readNum(j, "maxs", 10, 1800, maxs)) return sendError(cmd, "parametre");
    cfg.mixMin = (uint32_t)mix; cfg.maxDaySec = (uint32_t)maxs; cfg.flowSensor = jsonBool(j, "flow_en");
    for (int i = 0; i < 3; i++) setAlert((AlertId)(A_DAY0 + i), false, 0);
    saveConfig(); sendResponse(cmd, true);
  }
  else if (cmd == "set_dosing") {
    Config c = cfg;
    const char* kr[3] = { "phm", "php", "chl" }; const char* kf[3] = { "fphm", "fphp", "fchl" }; const char* kt[3] = { "tphm", "tphp", "tchl" };
    if (!readNum(j, "vol", 0.5, 2000, c.volume)) return sendError(cmd, "parametre");
    for (int i = 0; i < 3; i++)
      if (!readNum(j, kr[i], 0.01, 500, c.rate[i]) || !readNum(j, kf[i], 0.5, 2000, c.flow[i]) || !readNum(j, kt[i], 50, 200000, c.tank[i])) return sendError(cmd, "parametre");
    bool first = !cfg.dosing;
    cfg = c; cfg.dosing = true;
    if (first) { for (int i = 0; i < 3; i++) st.remain[i] = cfg.tank[i]; saveState(); }
    saveConfig(); sendResponse(cmd, true);
  }
  else if (cmd == "refill_tank") {
    int p = pumpIndex(jsonString(j, "probe"));
    if (p < 0) return sendError(cmd, "parametre");
    st.remain[p] = cfg.tank[p]; setAlert((AlertId)(A_TANK0 + p), false, 0); saveState(); logEvent(p, cfg.tank[p], 0, F_REFILL);
    sendResponse(cmd, true, "\"probe\":\"" + String(PUMP_NAME[p]) + "\"");
  }
  else if (cmd == "set_network") {
    NetCfg c = net;
    c.ssid = jsonString(j, "ssid"); c.to = jsonString(j, "to"); c.from = jsonString(j, "from"); c.host = jsonString(j, "host");
    double port = jsonNumber(j, "port"); c.port = port > 0 && port < 65536 ? (int)port : 465;
    // Mot de passe absent du message = inchangé
    c.wpwd = jsonHas(j, "wpwd") ? jsonString(j, "wpwd") : net.wpwd;
    c.fpwd = jsonHas(j, "fpwd") ? jsonString(j, "fpwd") : net.fpwd;
    xSemaphoreTake(netMutex, portMAX_DELAY); net = c; xSemaphoreGive(netMutex);
    prefs.putString("ssid", c.ssid); prefs.putString("wpwd", c.wpwd); prefs.putString("to", c.to);
    prefs.putString("from", c.from); prefs.putString("fpwd", c.fpwd); prefs.putString("host", c.host); prefs.putInt("port", c.port);
    wifiKick = true; sendResponse(cmd, true);
  }
  else if (cmd == "set_cloud") {
    String k = jsonHas(j, "code") ? jsonString(j, "code") : cloudCode; bool on = jsonBool(j, "on");
    if (k.length() > 40 || (on && k.length() < 20)) return sendError(cmd, "code");
    if (k != cloudCode) cloudClear();             // autre bassin : ne pas y envoyer les anciennes lignes
    xSemaphoreTake(netMutex, portMAX_DELAY); cloudCode = k; xSemaphoreGive(netMutex);
    cloudOn = on; cloudResult = 0; cloudKick = on;
    prefs.putString("ccod", k); prefs.putString("con", on ? "1" : "0"); sendResponse(cmd, true);
  }
  else if (cmd == "set_push") { pushOn = jsonBool(j, "on"); prefs.putString("pon", pushOn ? "1" : "0"); sendResponse(cmd, true); }
  else if (cmd == "test_push") { if (queuePush("MySmartPool", "Notification de test : les alertes arriveront ici.")) sendResponse(cmd, true); else sendError(cmd, "push_non_configure"); }
#if defined(MODEM_4G)
  else if (cmd == "set_gsm") {
    String a = cleanNumber(jsonString(j, "n1")), b = cleanNumber(jsonString(j, "n2")), p = jsonHas(j, "pin") ? jsonString(j, "pin") : gsm.pin;
    bool ok = (a.length() == 0 || (a[0] == '+' && a.length() >= 10 && a.length() <= 16)) && (b.length() == 0 || (b[0] == '+' && b.length() >= 10 && b.length() <= 16)) && p.length() <= 8;
    for (size_t i = 0; i < p.length(); i++) ok &= isdigit((uint8_t)p[i]) != 0;
    if (!ok) return sendError(cmd, "numero");
    bool newPin = p != gsm.pin;
    xSemaphoreTake(netMutex, portMAX_DELAY); gsm.num[0] = a; gsm.num[1] = b; gsm.pin = p; xSemaphoreGive(netMutex);
    prefs.putString("gsm1", a); prefs.putString("gsm2", b); prefs.putString("gsmp", p);
    if (newPin) gsmKick = true;
    sendResponse(cmd, true);
  }
  else if (cmd == "test_gsm") { if (gsmAlert("MySmartPool : SMS de test. Reponds ETAT pour les mesures, STOP pour arreter les pompes.")) sendResponse(cmd, true); else sendError(cmd, "numero"); }
#endif
  else if (cmd == "set_sms") {
    String u = jsonString(j, "user"), k = jsonHas(j, "key") ? jsonString(j, "key") : net.smsKey;
    if (u.length() > 40 || k.length() > 60) return sendError(cmd, "parametre");
    xSemaphoreTake(netMutex, portMAX_DELAY); net.smsUser = u; net.smsKey = k; xSemaphoreGive(netMutex);
    prefs.putString("smsu", u); prefs.putString("smsk", k); sendResponse(cmd, true);
  }
  else if (cmd == "test_sms") { if (queueSms("MySmartPool : SMS de test, les alertes arriveront ici.")) sendResponse(cmd, true); else sendError(cmd, "sms_non_configure"); }
  else if (cmd == "send_report_now") { if (sendReport()) sendResponse(cmd, true); else sendError(cmd, "reseau_non_configure"); }
  else if (cmd == "token_start") { tokenBuffer = ""; sendResponse(cmd, true); }
  else if (cmd == "token_chunk") { if (tokenBuffer.length() < 6000) tokenBuffer += jsonString(j, "data"); }
  else if (cmd == "token_end") {
    xSemaphoreTake(netMutex, portMAX_DELAY); outlookToken = tokenBuffer; xSemaphoreGive(netMutex);
    tokenBuffer = ""; sendResponse(cmd, true, "\"len\":" + String(outlookToken.length()));
  }
  else if (cmd == "measure_now") { measureAndSend(); lastMeasure = millis(); measured = true; sendResponse(cmd, true); }
  else if (cmd == "sync_request") startSync(jsonNumber(j, "v") >= 2, jsonNumber(j, "v") >= 3);
  else if (cmd == "sync_ack") {
    double n = jsonNumber(j, "n");                // l'appli confirme le nombre reçu : sinon on n'efface rien
    if (syncing || syncCount == 0 || (!isnan(n) && (uint32_t)n != syncCount)) { sendResponse(cmd, syncCount == 0 && !syncing); syncCount = 0; return; }
    dropOldest((size_t)syncCount * sizeof(Rec)); syncCount = 0; sendResponse(cmd, true);
  }
  else if (cmd.startsWith("cal_")) {
    String probe = jsonString(j, "probe");
    if (probe != "ph" && probe != "redox") return sendError(cmd, "parametre");
    bool isPh = probe == "ph"; CalSession& s = isPh ? calPh : calRx; Probe& p = isPh ? phP : rxP;
    String tag = "\"probe\":\"" + probe + "\"";
    if (cmd == "cal_start") { s.n = 0; calActive = true; calSince = millis(); stopPumps(); sendResponse(cmd, true, tag); }
    else if (cmd == "cal_cancel") { s.n = 0; calActive = false; sendResponse(cmd, true, tag); }
    else if (cmd == "cal_point") {
      double ref = jsonNumber(j, "buffer");
      if (isnan(ref) || (isPh ? (ref < 1 || ref > 13) : (ref < -500 || ref > 1000))) return sendError(cmd, "parametre");
      if (!calActive) { calActive = true; stopPumps(); }
      calSince = millis();
      if (p.span() > STABLE_MV && !jsonBool(j, "force")) return sendError(cmd, "instable");
      CalPoint pt = { (float)ref, p.mean() };
      int slot = s.n; for (int i = 0; i < s.n; i++) if (fabsf(s.p[i].ref - pt.ref) < 0.01f) slot = i;
      if (slot > 1) slot = 1;
      s.p[slot] = pt; if (slot >= s.n) s.n = slot + 1;
      sendResponse(cmd, true, tag + ",\"buffer\":" + String(ref, 2) + ",\"mv\":" + String(pt.mv, 0) + ",\"n\":" + String(s.n));
    }
    else if (cmd == "cal_save") {
      const char* err = computeCal(s, isPh ? cfg.ph : cfg.rx, isPh);
      if (err) return sendError(cmd, err);
      s.n = 0; calActive = false; p.mv = NAN; p.good = 0; p.fault = true;
      saveConfig(); sendResponse(cmd, true, tag + ",\"pts\":" + String((isPh ? cfg.ph : cfg.rx).pts));
    }
    else sendError(cmd, "inconnue");
  }
  else sendError(cmd, "inconnue");
}

#if defined(MODEM_4G)
/// SMS reçus et heure du réseau : traités dans loop(), comme les commandes de l'appli.
void gsmLoop() {
  if (gsmClock) { uint32_t t = gsmClock; gsmClock = 0; if (!timeValid()) { struct timeval tv = { (time_t)t, 0 }; settimeofday(&tv, nullptr); checkDay(); } }
  GsmIn* in;
  while (xQueueReceive(gsmInQueue, &in, 0) == pdTRUE) {
    String from = in->from, w; 
    for (size_t i = 0; i < in->text.length() && w.length() < 12; i++) { char c = in->text[i]; if (isalpha((uint8_t)c) && (uint8_t)c < 128) w += (char)toupper(c); else if (w.length()) break; }
    delete in;
    if (!sameNumber(from, gsm.num[0]) && !sameNumber(from, gsm.num[1])) { Serial.println("SMS d'un numero inconnu : ignore."); continue; }
    if (w == "STOP") {
      cfg.autoMode = false; stopPumps(); saveConfig();
      queueGsm(from, "MySmartPool : pompes arretees, dosage automatique coupe. Pour le remettre, utilise l'appli.");
    } else if (w == "ETAT" || w == "TAT" || w == "INFO") {       // « Etat » avec ou sans accent
      queueGsm(from, "pH " + num(phP.value, 2) + (phP.fault ? " (sonde en defaut)" : "") + ", Redox " + num(rxP.value, 0) + " mV" + (rxP.fault ? " (sonde en defaut)" : "")
        + ", eau " + num(waterTemp, 1) + " C. Dosage auto " + (cfg.autoMode ? "actif" : "arrete") + ". Bidons pH-/pH+/Cl : "
        + String(st.remain[0] / 1000, 1) + "/" + String(st.remain[1] / 1000, 1) + "/" + String(st.remain[2] / 1000, 1) + " L");
    } else if (w.length()) queueGsm(from, "MySmartPool : envoie ETAT pour les mesures, STOP pour arreter les pompes.");
  }
}
#endif

// ---------------------------------------------------------------------------
//  Setup
// ---------------------------------------------------------------------------
void setup() {
  // Relais coupés avant toute autre chose, sans impulsion au démarrage.
  for (int i = 0; i < 3; i++) { pinMode(PIN_RELAY[i], INPUT_PULLUP); digitalWrite(PIN_RELAY[i], RELAY_OFF); pinMode(PIN_RELAY[i], OUTPUT); digitalWrite(PIN_RELAY[i], RELAY_OFF); }
#if defined(CARTE_TCALL)
  pinMode(PIN_MODEM_ALIM, OUTPUT); digitalWrite(PIN_MODEM_ALIM, LOW);
#endif
  pinMode(PIN_FLOW, INPUT_PULLUP);
  Serial.begin(115200);
  Serial.printf("\nMySmartPool " FW_VERSION " (cause du redemarrage : %d)\n", (int)esp_reset_reason());

  loadAll();
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1); tzset();
  fsOk = LittleFS.begin(true);
  if (!fsOk) Serial.println("LittleFS indisponible : verifie le Partition Scheme.");
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_PH, ADC_11db); analogSetPinAttenuation(PIN_RX, ADC_11db);
  ds.begin(); ds.setWaitForConversion(false); ds.requestTemperatures();

  cmdQueue = xQueueCreate(16, sizeof(char*));
  mailQueue = xQueueCreate(6, sizeof(Mail*));
  smsQueue = xQueueCreate(6, sizeof(Sms*));
  pushQueue = xQueueCreate(6, sizeof(Push*));
  netMutex = xSemaphoreCreateMutex(); fsMutex = xSemaphoreCreateMutex();
  cloudCode = prefs.getString("ccod", ""); cloudOn = prefs.getString("con", "") == "1" && cloudCode.length() >= 20;
  xTaskCreatePinnedToCore(pumpTask, "pompes", 3072, nullptr, 10, nullptr, 1);

  BLEDevice::init("MySmartPool");
  BLEDevice::setMTU(247);
  bleServer = BLEDevice::createServer();
  bleServer->setCallbacks(new ServerCallbacks());
  BLEService* s = bleServer->createService(BLEUUID(SVC_UUID), 30);
  auto notifyChar = [&](const char* uuid) {
    BLECharacteristic* c = s->createCharacteristic(uuid, BLECharacteristic::PROPERTY_NOTIFY);
    c->addDescriptor(new BLE2902()); return c;
  };
  chPh = notifyChar(PH_UUID); chRx = notifyChar(REDOX_UUID); chT = notifyChar(TEMP_UUID);
  chStat = s->createCharacteristic(STAT_UUID, BLECharacteristic::PROPERTY_READ);
  chStat->setValue("{\"fw\":\"" FW_VERSION "\",\"name\":\"MySmartPool\"}");
  chCmd = s->createCharacteristic(CMD_UUID, BLECharacteristic::PROPERTY_WRITE);
  chCmd->setCallbacks(new CmdCallbacks());
  chResp = notifyChar(RESP_UUID);
  s->start();
  BLEAdvertising* adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(SVC_UUID); adv->setScanResponse(true);
  BLEDevice::startAdvertising();

  if (pushTopic.length() != 28) { pushTopic = "msp-" + randomHex(12); prefs.putString("ptop", pushTopic); }
  if (linkKey.length() != 32) { linkKey = randomHex(16); prefs.putString("lkey", linkKey); }   // radio active : vrai hasard
#if defined(MODEM_4G)
  gsmBegin(); xTaskCreatePinnedToCore(modemTask, "modem", 8192, nullptr, 1, nullptr, 0);
#endif
  xTaskCreatePinnedToCore(netTask, "reseau", 12288, nullptr, 1, nullptr, 0);
  enableLoopWDT();                  // boucle bloquée = redémarrage, donc relais au repos
  Serial.println("Pret.");
}

// ---------------------------------------------------------------------------
//  Boucle principale
// ---------------------------------------------------------------------------
void loop() {
  static uint32_t t1s = 0, t10s = 0, tAdv = 0, tSave = 0;
  static bool wasConnected = false, wasLinked = false; static String line;
  uint32_t now = millis();

  char* raw;
  while (xQueueReceive(cmdQueue, &raw, 0) == pdTRUE) { String j(raw); free(raw); handleCommand(j); }
  while (Serial.available()) {      // les mêmes commandes JSON marchent au moniteur série
    char c = Serial.read();
    if (c == '\n') { line.trim(); if (line.length()) enqueueCommand(line.c_str(), line.length()); line = ""; }
    else if (line.length() < 600) line += c;
  }

  tcpStep();
#if defined(MODEM_4G)
  gsmLoop();
#endif
  if (wasLinked && !linkUp()) liveOn = false;
  wasLinked = linkUp();
  if (wasConnected && !deviceConnected) tAdv = now - 2000;
  wasConnected = deviceConnected;
  if (!deviceConnected && now - tAdv > 3000) { tAdv = now; BLEDevice::startAdvertising(); }

  if (now - t1s >= 1000) {
    t1s = now;
    updateProbe(phP, PIN_PH, cfg.ph, 4.0f, 10.0f);
    updateProbe(rxP, PIN_RX, cfg.rx, 100.0f, 950.0f);
    if (calActive && now - calSince > CAL_TIMEOUT_MS) { calActive = false; calPh.n = calRx.n = 0; }
    checkDay(); cloudSample();
    if (pumpEver && pumpActive == NO_PUMP && (int32_t)(now - lastPumpEnd) > 86400000L) pumpEver = false;
    regulate(now);
    if (liveOn && now - liveSince > 300000UL) liveOn = false;
    if (liveOn) sendLive();
  }
  if (now - t10s >= 10000) { t10s = now; updateTemp(); checkReport(); if (liveOn && !syncing) sendStatus(); }
  if (now - tSave >= 3600000UL) { tSave = now; saveState(); }

  // Première mesure après 30 s, le temps que les sondes se stabilisent
  if ((!measured && now > 30000) || (measured && now - lastMeasure >= cfg.intervalMin * 60000UL)) { lastMeasure = now; measured = true; measureAndSend(); }
  stepSync();
  delay(5);
}
