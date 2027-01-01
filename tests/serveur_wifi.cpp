// Fait tourner le vrai firmware en temps réel, liaison Wi-Fi ouverte sur 127.0.0.1:4210 (voir app/NetTest.java)
#define main main_controles
#include "test.cpp"
#undef main
#include <chrono>
static uint64_t real(){using namespace std::chrono;return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();}
int main(int c,char**v){g_wifi=3;linkKey="00112233445566778899aabbccddeeff";g_nvs["lkey"]=std::vector<char>(linkKey.begin(),linkKey.end());g_pin[PIN_FLOW]=LOW;set(7.3,620);setup();
  // delay() fait avancer l'heure simulée : on attend que l'heure réelle la rattrape
  uint64_t t0=real()-g_ms,end=g_ms+atoi(v[1])*1000;while(g_ms<end){loop();while(real()-t0<g_ms)usleep(500);}return 0;}
