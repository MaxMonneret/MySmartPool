// Fait tourner le vrai binaire du Nano dans simavr : liaison serie, sondes, relais
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <simavr/sim_avr.h>
#include <simavr/sim_elf.h>
#include <simavr/avr_adc.h>
#include <simavr/avr_uart.h>
#include <simavr/avr_ioport.h>
avr_t*a; char buf[4000000]; int bn; double ph=2500,rx=2900; double onAt[3],dur[3]; int st[3],two,starts;
static double now(){return a->cycle/16e6;}
static void tx(struct avr_irq_t*i,uint32_t v,void*p){if(bn<(int)sizeof(buf)-1){buf[bn++]=v;buf[bn]=0;}}
static void adc(struct avr_irq_t*i,uint32_t v,void*p){ avr_adc_mux_t m; memcpy(&m,&v,sizeof m); double x=m.src==0?ph:m.src==2?rx:0; x+=rand()%5-2; avr_raise_irq(avr_io_getirq(a,AVR_IOCTL_ADC_GETIRQ,ADC_IRQ_ADC0+m.src),(int)x);}
static void pin(struct avr_irq_t*i,uint32_t v,void*p){int k=(long)p; if(now()<0.05)return; if(!v&&!st[k]){st[k]=1;onAt[k]=now();starts++;} if(v&&st[k]){st[k]=0;dur[k]=now()-onAt[k];} if(st[0]+st[1]+st[2]>1)two=1;}
static void run(double s){avr_cycle_count_t e=a->cycle+(avr_cycle_count_t)(s*16e6);while(a->cycle<e){int q=avr_run(a);if(q==cpu_Done||q==cpu_Crashed){puts("PLANTAGE");exit(1);}}}
static void sendc(const char*s){for(;*s;s++){avr_raise_irq(avr_io_getirq(a,AVR_IOCTL_UART_GETIRQ('0'),UART_IRQ_INPUT),*s);run(0.00105);}}
static int fails; static void ck(int c,const char*m){printf("%s  %s\n",c?"OK   ":"ECHEC",m);fails+=!c;}
int has(const char*s){return strstr(buf,s)!=0;} void clr(){bn=0;buf[0]=0;}
void cmd(const char*s,double w){clr();sendc(s);run(w);}
int main(int c,char**v){ elf_firmware_t f={0}; elf_read_firmware(v[1],&f); a=avr_make_mcu_by_name("atmega328p"); avr_init(a); a->log=0; f.frequency=16000000; f.aref=5000;f.avcc=5000;f.vcc=5000; avr_load_firmware(a,&f); a->avcc=a->aref=a->vcc=5000;
 uint32_t fl=0;avr_ioctl(a,AVR_IOCTL_UART_GET_FLAGS('0'),&fl);fl&=~(AVR_UART_FLAG_STDIO|AVR_UART_FLAG_POLL_SLEEP);avr_ioctl(a,AVR_IOCTL_UART_SET_FLAGS('0'),&fl);
 avr_irq_register_notify(avr_io_getirq(a,AVR_IOCTL_UART_GETIRQ('0'),UART_IRQ_OUTPUT),tx,0); avr_irq_register_notify(avr_io_getirq(a,AVR_IOCTL_ADC_GETIRQ,ADC_IRQ_OUT_TRIGGER),adc,0);
 for(long k=0;k<3;k++)avr_irq_register_notify(avr_io_getirq(a,AVR_IOCTL_IOPORT_GETIRQ('D'),5+k),pin,(void*)k);
 run(2); ck(starts==0,"relais au repos au demarrage");
 cmd("OK+CONN{\"cmd\":\"get_config\"}",1.0); ck(has("\"vol\":60.0")&&has("\"tank\":[5000,5000,5000]}"),"configuration complete, bruit du HM-10 ignore");
 cmd("{\"cmd\":\"set_time\",\"unix\":1798800000}",.3); ck(has("set_time\",\"status\":\"ok"),"heure acceptee");
 cmd("{\"cmd\":\"set_dosing\",\"vol\":60,\"phm\":10,\"fphm\":80,\"tphm\":5000,\"php\":10,\"fphp\":75.5,\"tphp\":4000,\"chl\":15,\"fchl\":80,\"tchl\":5000}",.3); ck(has("set_dosing\",\"status\":\"ok"),"commande longue (150 caracteres) recue");
 cmd("{\"cmd\":\"get_config\"}",1.0); ck(has("\"flow\":[80.0,75.5,80.0]")&&has("[5000,4000,5000]"),"valeurs memorisees");
 cmd("{\"cmd\":\"live\",\"on\":true}",.1); sendc("{\"cmd\":\"set_alerts\",\"enabled\":true,\"ph_low\":7.4,\"ph_high\":7.9,\"redox_low\":480,\"redox_high\":780}"); run(13); ck(has("\"live\":1")&&has("\"resp\":\"status\""),"mesures en direct et etat"); ck(has("set_alerts\",\"status\":\"ok"),"commande recue pendant l'envoi des mesures");
 cmd("{\"cmd\":\"pump\",\"p\":\"chlore\",\"s\":5}",1); ck(st[2],"pompe chlore en marche"); ck(!st[0]&&!st[1],"les deux autres a l'arret"); run(5); ck(!st[2]&&dur[2]>4.9&&dur[2]<5.1,"arret a 5 s"); printf("       duree mesuree : %.3f s\n",dur[2]);
 cmd("{\"cmd\":\"pump\",\"p\":\"ph_minus\",\"s\":60}",1); cmd("{\"cmd\":\"stop\"}",.1); ck(!st[0]&&dur[0]<2,"STOP immediat");
 cmd("{\"cmd\":\"cal_start\",\"probe\":\"ph\"}",.3); ph=2510; run(14); cmd("{\"cmd\":\"cal_point\",\"probe\":\"ph\",\"buffer\":7}",.3); ck(has("\"n\":1"),"point pH 7"); ph=3050; run(1.5); cmd("{\"cmd\":\"cal_point\",\"probe\":\"ph\",\"buffer\":4}",.3); ck(has("instable"),"point refuse tant que la mesure bouge"); run(14); cmd("{\"cmd\":\"cal_point\",\"probe\":\"ph\",\"buffer\":4}",.3); ck(has("\"n\":2"),"point pH 4"); cmd("{\"cmd\":\"cal_save\",\"probe\":\"ph\"}",.5); ck(has("cal_save\",\"status\":\"ok"),"etalonnage pH enregistre");
 starts=0; ph=2510-180*1.2; cmd("{\"cmd\":\"set_mode\",\"auto\":true}",50); ck(starts==0,"pH 8,2 : pas de dose avant confirmation"); cmd("{\"cmd\":\"set_safety\",\"mix\":5,\"maxs\":300}",.3); run(45); ck(starts==0,"melange respecte apres la marche manuelle"); clr(); for(int k=0;k<300&&!starts;k++)run(1); run(1); ck(starts==1,"puis une dose d'acide"); ck(has("\"p\":\"ph_minus\",\"ms\":30000"),"dose plafonnee a 30 s"); run(32); ck(!st[0]&&dur[0]>29.5&&dur[0]<30.5,"arret a 30 s"); printf("       duree mesuree : %.3f s\n",dur[0]);
 rx=250; run(5); cmd("{\"cmd\":\"get_status\"}",1); ck(has("\"why_rx\":\"sonde\""),"sonde Redox en panne : chlore bloque"); ck(has("\"why_ph\":\"melange\""),"temps de melange respecte"); ck(!two,"jamais deux pompes ensemble");
 printf("\n%s\n",fails?"ECHECS":"Tous les controles reussis"); return fails; }
