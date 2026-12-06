/* Explicit, bounded ON transaction, independent of the Wi-Fi settings page. */
#include "wifi_enable_policy.h"
extern int connect(int,const void *,unsigned),posix_spawn(int *,const char *,const void *,const void *,char *const[],char *const[]),waitpid(int,int *,int);
extern char **environ;
static DiscWifiEnable wifi_enable;
static unsigned wifi_enable_poll;
static int wifi_enable_child;
static int wifi_control_ready(void){
 char flags[24];int fd=open("/sys/class/net/wlan0/flags",0);if(fd<0)return 0;
 int n=read(fd,flags,sizeof flags-1);close(fd);if(n<=0)return 0;flags[n]=0;if(!(strtol(flags,0,16)&1))return 0;
 /* Connecting the local datagram socket rejects a stale filesystem entry. */
 struct {unsigned short family;char path[108];} address={1,"/var/run/wpa_supplicant/wlan0"};
 fd=socket(1,1,0);if(fd<0)return 0;int ready=connect(fd,&address,2+sizeof("/var/run/wpa_supplicant/wlan0"))==0;close(fd);return ready;
}
static void wifi_enable_report(int status){
 char b[96];int n=snprintf(b,sizeof b,"pid=%d\nstatus=%d\nupdated=%u\n",getpid(),status,milliseconds()/1000);
 int fd=open("/tmp/disc-runtime/wifi-enable.state.new",1|0x100|0x200,0600);
 if(fd>=0){int ok=write(fd,b,n)==n;close(fd);if(ok)rename("/tmp/disc-runtime/wifi-enable.state.new","/tmp/disc-runtime/wifi-enable.state");}
}
static void wifi_request(void){
 if(wifi_enable_child){int status;if(waitpid(wifi_enable_child,&status,1)!=0)wifi_enable_child=0;}
 if(access("/usr/data/disc-settings.wifi-enable",0)){wifi_enable.active=0;return;}
 unsigned t=milliseconds();if(wifi_enable.active&&t-wifi_enable_poll<250)return;wifi_enable_poll=t;
 int ready=wifi_control_ready();
 int cancelled=wifi_enable.tries&&!*(volatile unsigned char *)0x8e171d&&!*(volatile unsigned char *)0x8de000;
 int action=disc_wifi_enable_step(&wifi_enable,t,ready,cancelled);
 if(action==DWIFI_OPEN){
  bt_wifi_manual_request();
  FN(0x48b28c,void (*)(const char *,unsigned,const char *))((const char *)0x69fd48,0,0);
  *(volatile unsigned char *)0x8e171d=1;FN(0x481bec,void (*)(int))(1);
  wifi_enable_report(0);
 }else if(action==DWIFI_READY){
  bt_wifi_manual_request();*(volatile unsigned char *)0x8e171d=1;FN(0x481bec,void (*)(int))(1);
  /* Native success callback clears its busy state and publishes scan intent. */
  if(*(volatile unsigned char *)0x8de000)FN(0x46ff98,void (*)(int))(0);
  wifi_enable_report(1);unlink("/usr/data/disc-settings.wifi-enable");wifi_enable.active=0;
  note("Wi-Fi ON confirmed by local control socket\n");
 }else if(action==DWIFI_FALLBACK){
  char pid[20];snprintf(pid,sizeof pid,"%d",getpid());int helper_pid=0;
  char *args[]={"/bin/sh","/usr/data/disc-runtime/components/disc-bt-meter/current/wifi-enable-worker.sh",pid,0};
  if(!posix_spawn(&helper_pid,"/bin/sh",0,0,args,environ))wifi_enable_child=helper_pid;
 }else if(action==DWIFI_FAILED||action==DWIFI_CANCELLED){
  wifi_enable_report(action==DWIFI_FAILED?-1:-2);unlink("/usr/data/disc-settings.wifi-enable");wifi_enable.active=0;
  note(action==DWIFI_FAILED?"Wi-Fi ON timed out\n":"Wi-Fi ON cancelled\n");
 }
}
