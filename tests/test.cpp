#include "mock/mock.h"
uint64_t g_ms=0,g_unixms=0;time_t g_unix0=0;int g_pin[64],g_mode[64];float g_mv[64];std::map<std::string,std::vector<char>>g_nvs;std::map<std::string,std::string>g_fs;std::vector<std::string>g_notify;int g_mtu=247;float g_temp=24.5;int g_wifi=0,g_http=200;std::string g_url,g_body;ModemSim g_modem;
#include "../firmware/MySmartPool_v3/MySmartPool_v3.ino"
time_t sim_time(time_t*){return g_unix0?g_unix0+(g_ms-g_unixms)/1000:g_ms/1000;} int sim_settimeofday(const timeval*t,void*){g_unix0=t->tv_sec;g_unixms=g_ms;return 0;}
bool ready=false;int fails=0,checks=0;double onMs[3];bool wasOn[3];uint64_t onAt[3];double longest=0;int starts[3];
bool on(int i){return g_mode[PIN_RELAY[i]]==OUTPUT&&g_pin[PIN_RELAY[i]]==LOW;}
#define CHECK(c,msg) do{checks++;bool ok_=(c);printf("%s  %s\n",ok_?"OK   ":"ECHEC",msg);if(!ok_)fails++;}while(0)
bool two=false;
void onRelay(){int n=0;for(int i=0;i<3;i++){bool o=on(i);n+=o;if(o&&!wasOn[i]){onAt[i]=g_ms;starts[i]++;}if(!o&&wasOn[i]){double d=g_ms-onAt[i];onMs[i]+=d;longest=std::max(longest,d);}wasOn[i]=o;}if(n>1)two=true;}
void delay(uint32_t n){while(n){uint32_t k=std::min<uint32_t>(n,5);g_ms+=k;n-=k;if(g_ms%10<5)pumpStep();}}
void run(double s){uint64_t e=g_ms+(uint64_t)(s*1000);while(g_ms<e)loop();}
void cmd(const char*s){chCmd->v=s;chCmd->cb->onWrite(chCmd);loop();}
std::string rx(const char*find){std::string all;for(auto&x:g_notify)all+=x;auto p=all.find(find);return p==std::string::npos?"":all.substr(p,400);}
void clr(){g_notify.clear();for(int i=0;i<3;i++){onMs[i]=0;starts[i]=0;}longest=0;}
void con(){deviceConnected=true;}
float phmv(float ph){return 1700-120*(ph-7);} float rxmv(float mv){return 900+mv;}
void calib(){
  cmd("{\"cmd\":\"cal_start\",\"probe\":\"ph\"}");g_mv[PIN_PH]=phmv(7);run(15);cmd("{\"cmd\":\"cal_point\",\"probe\":\"ph\",\"buffer\":7.00}");g_mv[PIN_PH]=phmv(4);run(3);
  clr();cmd("{\"cmd\":\"cal_point\",\"probe\":\"ph\",\"buffer\":4.00}");CHECK(rx("instable").size(),"point refuse pendant que la mesure bouge");
  run(15);cmd("{\"cmd\":\"cal_point\",\"probe\":\"ph\",\"buffer\":4.00}");cmd("{\"cmd\":\"cal_save\",\"probe\":\"ph\"}");
  cmd("{\"cmd\":\"cal_start\",\"probe\":\"redox\"}");g_mv[PIN_RX]=rxmv(0);run(15);cmd("{\"cmd\":\"cal_point\",\"probe\":\"redox\",\"buffer\":0}");g_mv[PIN_RX]=rxmv(470);run(15);cmd("{\"cmd\":\"cal_point\",\"probe\":\"redox\",\"buffer\":470}");cmd("{\"cmd\":\"cal_save\",\"probe\":\"redox\"}");}
void set(float ph,float r){g_mv[PIN_PH]=phmv(ph);g_mv[PIN_RX]=rxmv(r);}
std::vector<Rec>unb64(const std::string&all){std::vector<Rec>o;const std::string T="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";for(size_t p=0;(p=all.find("\"d\":\"",p))!=std::string::npos;){p+=5;size_t e=all.find('"',p);std::string r;for(size_t i=p;i+3<e;i+=4){uint32_t v=0;for(int k=0;k<4;k++){size_t q=T.find(all[i+k]);v=v<<6|(q==std::string::npos?0:q);}r+=(char)(v>>16);r+=(char)(v>>8);r+=(char)v;}for(size_t i=0;i+12<=r.size();i+=12){Rec x;memcpy(&x,r.data()+i,12);o.push_back(x);}}return o;}
int main(){
  srand(1);g_pin[PIN_FLOW]=HIGH;set(8.4,300);setup();cfg.phLow=6.8f;cfg.phHigh=7.8f;cfg.rxLow=500;cfg.rxHigh=750;cfg.intervalMin=5;onRelay();CHECK(!on(0)&&!on(1)&&!on(2),"relais coupes au demarrage");
  run(1800);CHECK(starts[0]+starts[1]+starts[2]==0,"aucune dose sans mode automatique");
  con();cmd("{\"cmd\":\"set_time\",\"unix\":1798800000}");cmd("{\"cmd\":\"set_mode\",\"auto\":true}");run(1800);CHECK(starts[0]+starts[1]+starts[2]==0,"aucune dose sans etalonnage, meme en auto");
  calib();CHECK(starts[0]+starts[1]+starts[2]==0,"aucune dose pendant l'etalonnage (sonde dans pH 4)");
  CHECK(cfg.ph.pts==2&&cfg.rx.pts==2,"etalonnages 2 points enregistres");set(7.3,620);run(60);
  CHECK(fabs(phP.value-7.3)<0.05,"pH lu a 0,05 pres");CHECK(fabs(rxP.value-620)<5,"Redox lu a 5 mV pres");
  clr();run(7200);CHECK(starts[0]+starts[1]+starts[2]==0,"eau dans la plage : aucune dose en 2 h");
  g_mv[PIN_RX]=250;clr();run(3600);CHECK(starts[2]==0,"panne reelle (Redox a 0,25 V, soit l'ancien -1400) : pas de chlore en 1 h");CHECK(rx("sonde_redox").size(),"alerte sonde Redox envoyee");
  g_mv[PIN_RX]=0;run(600);g_mv[PIN_RX]=3300;run(600);CHECK(starts[2]==0,"sonde Redox coupee ou saturee : pas de chlore");
  set(7.3,620);run(60);set(8.3,620);clr();run(50);CHECK(starts[0]==0,"pH haut depuis 50 s : on attend");run(40);CHECK(starts[0]==1,"pH haut confirme : 1 dose d'acide");
  run(500);CHECK(starts[0]==1,"pas de 2e dose pendant le melange (10 min)");CHECK(fabs(onMs[0]-3000)<40,"dose par defaut = 3,0 s");
  run(3600*3);CHECK(track[0].locked&&starts[0]==6,"6 doses sans effet : blocage");CHECK(rx("sans_effet_ph_minus").size(),"alerte sans effet envoyee");
  cmd("{\"cmd\":\"unlock\"}");cmd("{\"cmd\":\"set_dosing\",\"vol\":30,\"phm\":10,\"php\":10,\"chl\":15,\"fphm\":80,\"fphp\":80,\"fchl\":80,\"tphm\":5000,\"tphp\":5000,\"tchl\":5000}");
  cmd("{\"cmd\":\"set_time\",\"unix\":1798956000}");set(7.3,620);run(120);clr();float p0=9.0;for(int i=0;i<30;i++){set(p0-=0.035f,620);run(660);}CHECK(longest<=30020,"une dose ne depasse jamais 30 s");CHECK(st.dayMs[0]<=300000,"maximum journalier de 300 s respecte");CHECK(st.dayMs[0]==300000&&starts[0]<=10&&rx("max_jour_ph_minus").size(),"maximum atteint : injections arretees et alerte");
  printf("       pompe acide : %.0f s injectees, compteur %.0f s\n",onMs[0]/1000,st.dayMs[0]/1000.);
  uint32_t d=st.dayMs[0];memset((void*)&st,0,sizeof st);loadAll();CHECK(st.dayMs[0]==d&&d>0,"compteur du jour conserve apres redemarrage");
  // boucle bloquee pendant une dose
  st.dayMs[0]=0;for(int i=0;i<3;i++){track[i]=Track();}cmd("{\"cmd\":\"unlock\"}");set(7.3,620);run(700);clr();set(8.3,620);while(!on(0)&&g_ms<4e9)loop();delay(120000);CHECK(!on(0)&&longest<=30020,"boucle bloquee 2 min : la pompe s'arrete quand meme a l'heure");
  // alternance pH / chlore
  set(8.3,350);for(auto&t:track)t=Track();clr();run(3*660);CHECK(starts[0]&&starts[2],"pH et chlore hors plage : doses alternees");CHECK(!two,"jamais deux pompes en meme temps");
  { pumpEver=true; lastPumpEnd=(uint32_t)g_ms+12; CHECK(mixLeft((uint32_t)g_ms)>=599,"pompe arretee pendant la lecture des sondes : melange respecte"); run(601); }
  // debit
  cmd("{\"cmd\":\"set_safety\",\"mix\":10,\"maxs\":300,\"flow_en\":true}");g_pin[PIN_FLOW]=HIGH;for(auto&t:track)t=Track();clr();run(1500);CHECK(starts[0]+starts[2]==0,"pas de circulation : aucune dose");
  g_pin[PIN_FLOW]=LOW;while(!on(0)&&!on(2))loop();run(2);g_pin[PIN_FLOW]=HIGH;run(0.1);CHECK(!on(0)&&!on(2),"circulation perdue pendant une dose : arret immediat");g_pin[PIN_FLOW]=LOW;
  // arret d'urgence
  run(1);cmd("{\"cmd\":\"set_mode\",\"auto\":false}");run(1);cmd("{\"cmd\":\"pump\",\"p\":\"chlore\",\"s\":60}");run(1);CHECK(on(2),"marche manuelle");cmd("{\"cmd\":\"stop\"}");run(0.05);CHECK(!on(2)&&!cfg.autoMode,"STOP coupe la pompe et le mode auto");
  clr();cmd("{\"cmd\":\"pump\",\"p\":\"chlore\",\"s\":500}");CHECK(rx("parametre").size()&&!on(2),"duree manuelle excessive refusee");
  clr();cmd("{\"cmd\":\"set_alerts\",\"enabled\":true,\"ph_low\":7.6,\"ph_high\":7.0,\"redox_low\":600,\"redox_high\":750}");CHECK(rx("seuils").size()&&cfg.phHigh==7.8f,"seuils incoherents refuses");
  // synchro, y compris avec MTU minimal
  for(int m:{247,23}){g_mtu=m;uint32_t n=logCount();clr();cmd("{\"cmd\":\"sync_request\",\"v\":2}");run(120);size_t c=0;std::string all;for(auto&x:g_notify)all+=x;for(size_t p=0;(p=all.find("\"d\":\"",p))!=std::string::npos;){p+=5;size_t e=all.find('"',p);c+=(e-p)/4*3/12;}
    printf("       MTU %d : %u mesures, %zu recues\n",m,n,c);CHECK(n>100&&c==n&&rx("\"done\"").size(),"historique complet transfere");}
  uint32_t n=logCount();cmd("{\"cmd\":\"sync_ack\",\"n\":3}");CHECK(logCount()==n,"mauvais compte recu : rien n'est efface");
  cmd("{\"cmd\":\"sync_request\",\"v\":2}");run(120);char b[64];snprintf(b,64,"{\"cmd\":\"sync_ack\",\"n\":%u}",syncCount);cmd(b);CHECK(logCount()<3,"bon compte : journal purge");
  // mots de passe avec guillemets
  cmd("{\"cmd\":\"set_network\",\"ssid\":\"Box\",\"wpwd\":\"a\\\"b\\\\c,\\\"to\\\":x\",\"to\":\"m@x.fr\",\"from\":\"f@x.fr\",\"host\":\"smtp.gmail.com\",\"port\":465}");CHECK(net.wpwd=="a\"b\\c,\"to\":x"&&net.to=="m@x.fr","mot de passe avec guillemets conserve");
  // SMS
  clr();cmd("{\"cmd\":\"test_sms\"}");CHECK(rx("sms_non_configure").size(),"SMS refuse tant qu'il n'est pas regle");
  cmd("{\"cmd\":\"set_sms\",\"user\":\"12345678\",\"key\":\"abcDEF\"}");cmd("{\"cmd\":\"set_network\",\"ssid\":\"Box\",\"to\":\"\",\"from\":\"\",\"host\":\"smtp.gmail.com\",\"port\":465}");CHECK(net.smsUser=="12345678"&&net.smsKey=="abcDEF","reglage SMS garde quand on change le Wi-Fi");
  smsQueue->d.clear();memset(alertOn,0,sizeof alertOn);memset(alertSent,0,sizeof alertSent);setAlert(A_TANK2,true,420);CHECK(smsQueue->d.size()==1,"bidon presque vide : un SMS, meme sans email");
  {Sms*m=*(Sms**)smsQueue->d[0].data();printf("       %s\n",m->text.c_str());sendSms(net,m->text);CHECK(g_url.find("user=12345678&pass=abcDEF&msg=MySmartPool%20%3A%20Bidon%20chlore")!=std::string::npos,"adresse du service SMS correcte");}
  setAlert(A_TANK2,false,0);setAlert(A_TANK2,true,410);CHECK(smsQueue->d.size()==1,"meme alerte repetee : pas de 2e SMS avant 6 h");
  // Notifications
  clr();cmd("{\"cmd\":\"test_push\"}");CHECK(rx("push_non_configure").size()&&pushQueue->d.empty(),"rien n'est envoye tant que les notifications sont coupees");
  cmd("{\"cmd\":\"set_push\",\"on\":true}");setAlert(A_TANK0,false,0);memset(alertPushed,0,sizeof alertPushed);setAlert(A_TANK0,true,380);CHECK(pushQueue->d.size()==1,"bidon presque vide : une notification");
  {Push*m=*(Push**)pushQueue->d[0].data();int c=sendPush(*m);printf("       %s | %s\n",m->title.c_str(),g_body.c_str());CHECK(c==200&&g_url=="https://ntfy.sh/"+(std::string)pushTopic&&pushTopic.length()==28&&g_body.find("380 mL")!=std::string::npos,"canal et texte corrects");}
  setAlert(A_TANK0,false,0);setAlert(A_TANK0,true,370);CHECK(pushQueue->d.size()==1,"pas de 2e notification avant 6 h");
  {String t=pushTopic;pushTopic="";pushOn=false;loadAll();CHECK(pushTopic==t&&pushOn,"canal conserve apres redemarrage");}
  // Suivi en ligne et journal des injections
  clr();cmd("{\"cmd\":\"set_cloud\",\"on\":true}");CHECK(rx("\"code\"").size()&&!cloudOn,"suivi en ligne refuse sans code");
  run(3700);CHECK(cloudPending()==0,"suivi coupe : rien n'est mis en attente");
  cmd("{\"cmd\":\"set_cloud\",\"on\":true,\"code\":\"ESSAI-ESSAI-ESSAI-ESSAI\"}");CHECK(cloudOn&&cloudCode=="ESSAI-ESSAI-ESSAI-ESSAI","suivi active avec un code");
  clr();cmd("{\"cmd\":\"get_config\"}");CHECK(rx("\"cloud_on\":true").size()&&!rx("ESSAI-ESSAI").size(),"le code n'est jamais renvoye a l'appli");
  cmd("{\"cmd\":\"set_mode\",\"auto\":false}");run(700);set(7.25,655);run(3600);{uint32_t q=cloudPending();printf("       %u moyennes en 1 h\n",q);CHECK(q>=6&&q<=8,"une moyenne toutes les 10 min");}
  {uint32_t q=cloudPending(),l=logCount();cmd("{\"cmd\":\"pump\",\"p\":\"chlore\",\"s\":15}");run(20);CHECK(cloudPending()==q+1&&logCount()>=l+1,"injection notee dans les deux journaux");cmd("{\"cmd\":\"refill_tank\",\"probe\":\"chlore\"}");CHECK(cloudPending()==q+2,"bidon rempli note");}
  {uint32_t q=cloudPending();g_http=-11;CHECK(!cloudStep()&&cloudPending()==q&&cloudResult==-11,"internet coupe : rien n'est perdu");g_http=403;cloudStep();CHECK(cloudResult==2&&cloudPending()==q,"code refuse : signale, rien n'est perdu");
   g_http=200;bool more=cloudStep();CHECK(!more&&cloudPending()==0&&cloudResult==1,"envoi reussi : file videe");printf("       %s\n",g_body.c_str());CHECK(g_url.find("/rpc/msp_envoi")!=std::string::npos&&g_body.find(",200,150,104]")!=std::string::npos&&g_body.find(",500,0,168]")!=std::string::npos,"20 mL de chlore en 15 s et bidon de 5 L dans l'envoi");if(FILE*f=fopen("/tmp/envoi.json","w")){fputs(g_body.c_str(),f);fclose(f);}}
  run(30000);{uint32_t q=cloudPending();cmd("{\"cmd\":\"pump\",\"p\":\"ph_minus\",\"s\":5}");for(int i=0;i<70;i++){Rec r=makeRec();r.ts+=i;cloudAppend(r);}int k=1;while(cloudStep())k++;CHECK(k==(int)((q+71+59)/60)&&cloudPending()==0,"longue coupure : rattrapage par paquets de 60");}
  {for(int i=0;i<6100;i++){Rec r=makeRec();r.ts+=i;cloudAppend(r);}CHECK(cloudPending()<=6000&&cloudPending()>4000,"file pleine : les plus anciennes lignes sont retirees");cmd("{\"cmd\":\"set_cloud\",\"on\":true,\"code\":\"AUTRE-AUTRE-AUTRE-AUTRE\"}");CHECK(cloudPending()==0,"nouveau code : ancienne file effacee");}
  for(int v:{3,2}){clr();char b[64];snprintf(b,64,"{\"cmd\":\"sync_request\",\"v\":%d}",v);cmd(b);run(120);std::string all;for(auto&x:g_notify)all+=x;auto a=unb64(all);int ev=0,val=0;for(auto&r:a)if(r.flags&8){ev++;if(r.rx!=INT16_MIN)val++;}CHECK(ev>0&&(v==3?val==ev:val==0),v==3?"appli recente : injections transmises avec leur volume":"ancienne appli : injections sans valeur, courbes intactes");}
  {String t=cloudCode;cloudCode="";cloudOn=false;setup();CHECK(cloudOn&&cloudCode==t,"code et suivi conserves apres redemarrage");}
#ifdef MODEM_4G
  #include "modem.h"
#endif
  printf("\n%d controles, %d echec(s)\n",checks,fails);return fails;}
