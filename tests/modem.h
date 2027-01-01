  // Modem 4G simulé : SIM avec code PIN 1234, réseau, boîte de réception
  {
  static struct { bool on=true,pinOk=false,reg=true,fail=false; int keys=0,pinTries=0; std::string num; bool body=false; std::vector<std::pair<std::string,std::string>> sent; std::map<int,std::pair<std::string,std::string>> box; } M;
  g_modem.onByte=[](ModemSim&m,char c){
    if(!M.on)return;
    if(M.body){ if(c==26){M.body=false; if(M.fail)m.out+="\r\n+CMS ERROR: 38\r\n"; else{M.sent.push_back({M.num,m.in});m.out+="\r\n+CMGS: 7\r\n\r\nOK\r\n";} m.in="";} else m.in+=c; return; }
    if(c!='\r'){m.in+=c;return;}
    std::string q=m.in;m.in="";auto R=[&](const std::string&s){m.out+=s+"\r\nOK\r\n";};
    if(q=="AT+CPIN?")R(M.pinOk?"\r\n+CPIN: READY\r\n":"\r\n+CPIN: SIM PIN\r\n");
    else if(q.rfind("AT+CPIN=",0)==0){M.pinTries++;if(q=="AT+CPIN=\"1234\""){M.pinOk=true;R("");}else m.out+="\r\n+CME ERROR: incorrect password\r\n";}
    else if(q=="AT+CEREG?")R(std::string("\r\n+CEREG: 0,")+(M.reg?"1":"2")+"\r\n"); else if(q=="AT+CREG?")R(std::string("\r\n+CREG: 0,")+(M.reg?"1":"2")+"\r\n");
    else if(q=="AT+CSQ")R("\r\n+CSQ: 21,99\r\n"); else if(q=="AT+COPS?")R("\r\n+COPS: 0,0,\"Bouygues Telecom\",7\r\n"); else if(q=="AT+CCLK?")R("\r\n+CCLK: \"27/01/01,20:15:30+04\"\r\n");
    else if(q=="AT+CMGL=\"ALL\""){std::string t;for(auto&b:M.box)t+="\r\n+CMGL: "+std::to_string(b.first)+",\"REC UNREAD\",\""+b.second.first+"\",,\"27/01/01,20:00:00+04\"\r\n"+b.second.second;R(t+"\r\n");}
    else if(q.rfind("AT+CMGR=",0)==0){auto i=M.box.find(atoi(q.c_str()+8));if(i==M.box.end())R("");else R("\r\n+CMGR: \"REC UNREAD\",\""+i->second.first+"\",,\"27/01/01,20:00:00+04\"\r\n"+i->second.second+"\r\n");}
    else if(q.rfind("AT+CMGD=",0)==0){M.box.erase(atoi(q.c_str()+8));R("");}
    else if(q.rfind("AT+CMGS=",0)==0){M.num=q.substr(9,q.size()-10);M.body=true;m.out+="\r\n> ";}
    else R("");
  };
  auto mod=[&](double s){uint64_t e=g_ms+(uint64_t)(s*1000);while(g_ms<e){modemStep();loop();}};
  cmd("{\"cmd\":\"set_mode\",\"auto\":false}");run(1);
  CHECK(cleanNumber("06 12 34 56 78")=="+33612345678"&&cleanNumber("0033612345678")=="+33612345678"&&cleanNumber("+32470123456")=="+32470123456","numeros remis au format international");
  clr();cmd("{\"cmd\":\"set_gsm\",\"n1\":\"12\",\"n2\":\"\"}");CHECK(rx("numero").size(),"numero incomplet refuse");
  M.box[1]={"+33612345678","STOP"};cfg.autoMode=true;
  mod(5);CHECK(!strcmp(gsmState,"pin_requis"),"SIM avec code : code PIN demande");
  cmd("{\"cmd\":\"set_gsm\",\"n1\":\"06 12 34 56 78\",\"n2\":\"0700000000\",\"pin\":\"9999\"}");mod(300);CHECK(!strcmp(gsmState,"pin_refuse")&&M.pinTries==1,"mauvais code : un seul essai en 5 min, la SIM ne se bloque pas");
  cmd("{\"cmd\":\"set_gsm\",\"n1\":\"06 12 34 56 78\",\"n2\":\"0700000000\",\"pin\":\"1234\"}");mod(60);CHECK(!strcmp(gsmState,"ok")&&operatorCopy()=="Bouygues Telecom"&&gsmSignal==21,"bon code : reseau et signal lus");
  CHECK(M.box.empty()&&cfg.autoMode,"vieux SMS STOP efface au demarrage sans etre execute");
  {time_t a=g_unix0;gsmClock=0;modemClock();CHECK(gsmClock==1798830930u-0u,"heure du reseau convertie en UTC");gsmClock=0;(void)a;}
  clr();cmd("{\"cmd\":\"test_gsm\"}");mod(20);CHECK(M.sent.size()==2&&M.sent[0].first=="+33612345678"&&M.sent[1].first=="+33700000000"&&M.sent[0].second.size()<=155,"SMS de test recu par les deux numeros");
  M.sent.clear();M.box[3]={"+33612345678","\x1ftat"};mod(25);CHECK(M.sent.size()==1&&M.sent[0].second.find("Redox")!=std::string::npos&&M.sent[0].second.size()<=155,"ETAT avec accent : reponse avec les mesures");if(M.sent.size())printf("       %s\n",M.sent[0].second.c_str());
  M.sent.clear();M.box[4]={"+33699999999","STOP"};M.box[5]={"+33699999999","x\r\n+CMGR: \"REC UNREAD\",\"+33612345678\",,\"\"\r\nSTOP"};mod(25);CHECK(cfg.autoMode&&M.sent.empty()&&M.box.empty(),"numero inconnu ou en-tete falsifie : ignore et efface");
  M.box[6]={"+33612345678","Stop svp"};mod(25);CHECK(!cfg.autoMode&&M.sent.size()==1&&M.sent[0].second.find("arretees")!=std::string::npos,"STOP : dosage coupe et confirme");
  M.box[7]={"+33612345678","MARCHE"};mod(25);CHECK(!cfg.autoMode&&pumpActive==NO_PUMP,"aucune commande SMS ne peut demarrer une pompe");
  M.sent.clear();M.fail=true;setAlert(A_TANK2,false,0);memset(alertSent,0,sizeof alertSent);cmd("{\"cmd\":\"set_gsm\",\"n1\":\"0612345678\",\"n2\":\"\"}");setAlert(A_TANK2,true,400);mod(30);CHECK(M.sent.empty()&&gsmResult==2,"envoi refuse par le reseau : echec signale");M.fail=false;mod(200);CHECK(M.sent.size()==1&&M.sent[0].second.find("Bidon chlore")!=std::string::npos,"alerte renvoyee apres l'echec");if(M.sent.size())printf("       %s\n",M.sent[0].second.c_str());
  M.sent.clear();for(int i=0;i<60;i++){queueGsm("+33612345678","x");mod(15);}CHECK(M.sent.size()<=30&&gsmResult==3,"jamais plus de 30 SMS par jour");
  // modem muet pendant une injection : la pompe s'arrete a l'heure
  M.on=false;gsmKick=true;run(1);cmd("{\"cmd\":\"pump\",\"p\":\"chlore\",\"s\":10}");clr();mod(40);CHECK(!on(2)&&onMs[2]>8000&&onMs[2]<=10050,"modem en panne pendant une marche : pompe coupee a l'heure");
  mod(60);CHECK(!strcmp(gsmState,"sans_modem"),"modem absent signale");
  }
