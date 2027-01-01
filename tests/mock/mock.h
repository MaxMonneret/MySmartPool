// Faux environnement ESP32 pour exécuter le vrai .ino sur PC
#pragma once
#include <string>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <map>
#include <vector>
#include <deque>
#include <algorithm>
#include <functional>
#include <cstdlib>
#include <cstdint>
#include <ctime>
#include <sys/time.h>
using std::min; using std::max; using std::isnan;
typedef uint8_t byte;
struct String : std::string {
  String(){} String(const char*s):std::string(s?s:""){} String(const std::string&s):std::string(s){}
  explicit String(float v,int d=2){char b[40];snprintf(b,40,"%.*f",d,v);assign(b);} explicit String(double v,int d=2){char b[40];snprintf(b,40,"%.*f",d,v);assign(b);}
  explicit String(int v):std::string(std::to_string(v)){} explicit String(unsigned v):std::string(std::to_string(v)){} explicit String(long v):std::string(std::to_string(v)){} explicit String(unsigned long v):std::string(std::to_string(v)){}
  explicit String(unsigned short v):std::string(std::to_string(v)){} explicit String(short v):std::string(std::to_string(v)){} explicit String(uint8_t v):std::string(std::to_string(v)){}
  int indexOf(const String&s,int p=0)const{auto r=find(s,p);return r==npos?-1:(int)r;}
  bool startsWith(const char*s,int p=0)const{return compare(p,strlen(s),s)==0;}
  String substring(int a,int b=-1)const{return String(substr(a,b<0?npos:b-a));}
  void trim(){while(size()&&isspace(back()))pop_back();while(size()&&isspace(front()))erase(0,1);}
  void replace(const char*a,const char*b){size_t p=0;while((p=find(a,p))!=npos){std::string::replace(p,strlen(a),b);p+=strlen(b);}}
};
inline String operator+(const String&a,const String&b){return String((const std::string&)a+(const std::string&)b);}
inline String operator+(const String&a,const char*b){return String((const std::string&)a+b);}
inline String operator+(const char*a,const String&b){return String(a+(const std::string&)b);}
extern uint64_t g_ms; extern time_t g_unix0; extern uint64_t g_unixms; extern int g_pin[64]; extern int g_mode[64]; extern float g_mv[64];
void onRelay(); void pumpStep();
inline uint32_t millis(){return (uint32_t)g_ms;}
void delay(uint32_t n); inline void delayMicroseconds(int){}
#define INPUT_PULLUP 5
#define OUTPUT 3
#define LOW 0
#define HIGH 1
#define ADC_11db 3
inline void pinMode(int p,int m){g_mode[p]=m;onRelay();} inline void digitalWrite(int p,int v){g_pin[p]=v;onRelay();} inline int digitalRead(int p){return g_pin[p];}
inline uint32_t analogReadMilliVolts(int p){float v=g_mv[p]+(rand()%5-2);return v<0?0:v>3300?3300:(uint32_t)v;}
inline void analogReadResolution(int){} inline void analogSetPinAttenuation(int,int){}
template<class T,class A,class B>T constrain(T v,A a,B b){return v<(T)a?(T)a:v>(T)b?(T)b:v;}
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(x)
#define portEXIT_CRITICAL(x)
#define portMAX_DELAY 0
#define pdTRUE 1
#define pdMS_TO_TICKS(x) (x)
inline void vTaskDelay(int){}
struct Q{size_t n,sz;std::deque<std::vector<char>>d;}; typedef Q* QueueHandle_t; typedef int* SemaphoreHandle_t;
inline Q*xQueueCreate(int n,size_t s){return new Q{(size_t)n,s,{}};}
inline int xQueueSend(Q*q,const void*p,int){if(q->d.size()>=q->n)return 0;q->d.emplace_back((char*)p,(char*)p+q->sz);return 1;}
inline int xQueueReceive(Q*q,void*p,int){if(q->d.empty())return 0;memcpy(p,q->d[0].data(),q->sz);q->d.pop_front();return 1;}
inline SemaphoreHandle_t xSemaphoreCreateMutex(){return new int;} inline void xSemaphoreTake(SemaphoreHandle_t,int){} inline void xSemaphoreGive(SemaphoreHandle_t){}
inline void xTaskCreatePinnedToCore(void(*)(void*),const char*,int,void*,int,void*,int){}
inline void enableLoopWDT(){} inline void feedLoopWDT(){} inline int esp_reset_reason(){return 1;}
struct SerialT{void begin(int){} template<class...A>void printf(const char*f,A...a){if(getenv("V")){::printf(f,a...);}} void println(const String&s){if(getenv("V"))puts(s.c_str());} int available(){return 0;} int read(){return -1;}}; static SerialT Serial;
#define SERIAL_8N1 0
// Modem simulé (tests/modem.h) : reçoit les commandes AT, répond comme un A7670E
struct ModemSim{std::string in,out;void(*onByte)(ModemSim&,char)=nullptr;}; extern ModemSim g_modem;
struct Serial1T{void begin(int,int,int,int){} int available(){return g_modem.out.size();} int read(){if(g_modem.out.empty())return -1;unsigned char c=g_modem.out[0];g_modem.out.erase(0,1);return c;} void write(int c){if(g_modem.onByte)g_modem.onByte(g_modem,(char)c);} void print(const String&s){for(char c:s)write(c);}}; static Serial1T Serial1;
struct EspT{uint32_t getFreeHeap(){return 90000;}}; static EspT ESP;
// heure simulée
time_t sim_time(time_t*); int sim_settimeofday(const timeval*,void*);
#define time(x) sim_time(x)
#define settimeofday sim_settimeofday
inline void configTzTime(const char*,const char*,const char*){}
// NVS
extern std::map<std::string,std::vector<char>> g_nvs;
struct Preferences{void begin(const char*,bool){} size_t getBytesLength(const char*k){return g_nvs[k].size();} size_t getBytes(const char*k,void*p,size_t n){auto&v=g_nvs[k];memcpy(p,v.data(),std::min(n,v.size()));return v.size();}
 void putBytes(const char*k,const void*p,size_t n){g_nvs[k]=std::vector<char>((char*)p,(char*)p+n);} String getString(const char*k,const char*d){auto&v=g_nvs[k];return v.empty()?String(d):String(std::string(v.begin(),v.end()));} void putString(const char*k,const String&s){g_nvs[k]=std::vector<char>(s.begin(),s.end());} int getInt(const char*,int d){return d;} void putInt(const char*,int){}};
// Fichiers
extern std::map<std::string,std::string> g_fs;
struct File{std::string*f=nullptr;size_t p=0;operator bool()const{return f;} size_t size(){return f->size();} void close(){f=nullptr;} void seek(size_t n){p=n;} int read(uint8_t*b,size_t n){size_t k=std::min(n,f->size()-p);memcpy(b,f->data()+p,k);p+=k;return k;} size_t write(const uint8_t*b,size_t n){f->append((const char*)b,n);return n;}};
struct LFS{bool begin(bool){return true;} bool exists(const char*n){return g_fs.count(n);} File open(const char*n,const char*m){File f;if(*m=='r'&&!g_fs.count(n))return f;if(*m=='w')g_fs[n]="";f.f=&g_fs[n];return f;} void remove(const char*n){g_fs.erase(n);} void rename(const char*a,const char*b){g_fs[b]=g_fs[a];g_fs.erase(a);}}; static LFS LittleFS;
// BLE
extern std::vector<std::string> g_notify; extern int g_mtu;
struct BLEUUID{BLEUUID(const char*){}}; struct BLE2902{}; struct BLECharacteristic; struct BLEServer;
struct BLECharacteristicCallbacks{virtual void onWrite(BLECharacteristic*){}}; struct BLEServerCallbacks{virtual void onConnect(BLEServer*){} virtual void onDisconnect(BLEServer*){}};
struct BLECharacteristic{static const int PROPERTY_NOTIFY=1,PROPERTY_READ=2,PROPERTY_WRITE=4;std::string u,v;BLECharacteristicCallbacks*cb=nullptr;void addDescriptor(BLE2902*){} void setValue(uint8_t*d,size_t n){v.assign((char*)d,n);} void setValue(const char*s){v=s;} void notify(){if(u.back()=='7')g_notify.push_back(v.substr(0,g_mtu-3));} String getValue(){return v;} void setCallbacks(BLECharacteristicCallbacks*c){cb=c;}};
struct BLEService{BLECharacteristic*createCharacteristic(const char*u,int){auto c=new BLECharacteristic;c->u=u;return c;} void start(){}};
struct BLEServer{BLEServerCallbacks*cb=nullptr;void setCallbacks(BLEServerCallbacks*c){cb=c;} BLEService*createService(BLEUUID,int){return new BLEService;} uint16_t getPeerMTU(int){return g_mtu;} int getConnId(){return 0;}};
struct BLEAdvertising{void addServiceUUID(const char*){} void setScanResponse(bool){}};
struct BLEDevice{static void init(const char*){} static void setMTU(int){} static BLEServer*createServer(){return new BLEServer;} static BLEAdvertising*getAdvertising(){static BLEAdvertising a;return &a;} static void startAdvertising(){}};
// Réseau
#define WL_CONNECTED 3
#define WIFI_STA 1
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <memory>
#include <random>
#include <openssl/sha.h>
#define lwip_send(fd,b,n,f) ::send(fd,b,n,(f)|MSG_NOSIGNAL)
inline uint32_t esp_random(){static std::random_device d;return d();}
inline void mbedtls_sha256(const unsigned char*d,size_t n,unsigned char*o,int){SHA256(d,n,o);}
// Vraies prises réseau : la liaison Wi-Fi est testée pour de bon
struct WiFiClient{struct S{int fd;~S(){::close(fd);}};std::shared_ptr<S>s;WiFiClient(){} WiFiClient(int f):s(new S{f}){} operator bool(){return (bool)s;} int fd(){return s?s->fd:-1;} void stop(){s.reset();}
 int available(){int n=0;if(s)ioctl(s->fd,FIONREAD,&n);return n;} int read(){unsigned char c;return s&&::recv(s->fd,&c,1,MSG_DONTWAIT)==1?c:-1;}
 bool connected(){if(!s)return false;char c;int n=::recv(s->fd,&c,1,MSG_PEEK|MSG_DONTWAIT);return n>0||(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK));}};
struct WiFiServer{int f=-1,p;WiFiServer(int q):p(q){} void begin(){f=socket(AF_INET,SOCK_STREAM,0);int o=1;setsockopt(f,SOL_SOCKET,SO_REUSEADDR,&o,sizeof o);sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(p);a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);if(bind(f,(sockaddr*)&a,sizeof a)||listen(f,4))perror("bind");fcntl(f,F_SETFL,O_NONBLOCK);} WiFiClient available(){int c=f<0?-1:accept(f,0,0);return c<0?WiFiClient():WiFiClient(c);}};
struct MDNST{bool begin(const char*){return true;} void addService(const char*,const char*,int){}}; static MDNST MDNS;
extern int g_wifi; struct IPA{String toString(){return "127.0.0.1";}};
struct WiFiT{int status(){return g_wifi;} IPA localIP(){return IPA();} void mode(int){} void disconnect(){} void begin(const char*,const char*){}}; static WiFiT WiFi;
struct WiFiClientSecure{void setInsecure(){}}; extern std::string g_url,g_body; extern int g_http; struct HTTPClient{bool begin(WiFiClientSecure&,const char*){return false;} void addHeader(const char*,const String&){} int POST(const String&b){g_body=b;return g_http;} void setTimeout(int){} bool begin(WiFiClientSecure&,const String&u){g_url=u;return true;} int GET(){return g_http;} void end(){}};
struct SMTPStatus{String text;}; enum{readymail_auth_password,rfc822_from,rfc822_to,rfc822_subject};
struct SMTPMessage{struct H{void add(int,const String&){}}headers;struct T{void body(const String&){}}text;uint32_t timestamp;};
struct SMTPClient{SMTPClient(WiFiClientSecure&){} template<class F>void connect(const String&,int,F){} bool isConnected(){return false;} void authenticate(const String&,const String&,int){} bool isAuthenticated(){return false;} bool send(SMTPMessage&){return false;} void stop(){}};
extern float g_temp; struct OneWire{OneWire(int){}}; struct DallasTemperature{DallasTemperature(OneWire*){} void begin(){} void setWaitForConversion(bool){} void requestTemperatures(){} float getTempCByIndex(int){return g_temp;}};
#define ESP32
