#ifndef DISC_DIRECT_RATE_METER_H
#define DISC_DIRECT_RATE_METER_H
typedef struct {
 unsigned epoch,generation,written,last_data,kbps,count,next;
 unsigned times[6],bytes[6];
} DirectRateMeter;
static void direct_rate_update(DirectRateMeter *m,unsigned t,unsigned epoch,unsigned generation,unsigned written,int active){
 if(!active){memset(m,0,sizeof *m);return;}
 if(!m->count||m->epoch!=epoch||m->generation!=generation){
  memset(m,0,sizeof *m);m->epoch=epoch;m->generation=generation;m->written=written;
 }else if(m->written!=written){m->last_data=t;m->written=written;}
 unsigned oldest=m->count<6?0:m->next;
 if(m->count){
  unsigned elapsed=t-m->times[oldest],delta=written-m->bytes[oldest];
  if(elapsed>=200&&elapsed<=2000&&delta)m->kbps=delta/elapsed*8u+(delta%elapsed)*8u/elapsed;
 }
 m->times[m->next]=t;m->bytes[m->next]=written;m->next=(m->next+1)%6;
 if(m->count<6)m->count++;
 if(m->last_data&&t-m->last_data>=1500)m->kbps=0;
}
#endif
