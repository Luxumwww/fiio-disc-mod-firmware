#ifndef DISC_WIFI_ENABLE_POLICY_H
#define DISC_WIFI_ENABLE_POLICY_H
typedef struct {unsigned active,first,last,tries,fallback;} DiscWifiEnable;
enum {DWIFI_WAIT,DWIFI_OPEN,DWIFI_READY,DWIFI_FALLBACK,DWIFI_FAILED,DWIFI_CANCELLED};
static int disc_wifi_enable_step(DiscWifiEnable *s,unsigned now,int ready,int cancelled){
 if(!s->active){s->active=1;s->first=now;s->last=now;s->tries=s->fallback=0;}
 if(cancelled&&s->tries)return DWIFI_CANCELLED;
 if(ready)return DWIFI_READY;
 if(now-s->first>=15000)return DWIFI_FAILED;
 if(s->tries<3&&(!s->tries||now-s->last>=2000)){s->tries++;s->last=now;return DWIFI_OPEN;}
 if(s->tries==3&&!s->fallback&&now-s->last>=2000){s->fallback=1;return DWIFI_FALLBACK;}
 return DWIFI_WAIT;
}
#endif
