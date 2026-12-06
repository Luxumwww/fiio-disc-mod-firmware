#ifndef DISC_RAW_VISUAL_CLOCK_H
#define DISC_RAW_VISUAL_CLOCK_H
#include "ring.h"
/* Read-only S32 stereo observation of the native FIFO. Advance the visible
 * window by elapsed time, not by 10/20ms network/decoder publication jumps. */
typedef struct {DiscVisualClock clock;unsigned data,pid,kind,behind_bytes;} DiscRawVisualClock;
static int disc_raw_visual_window(DiscRawVisualClock *c,const unsigned *ring,unsigned rate,unsigned bytes,unsigned pid,unsigned kind,unsigned t,unsigned *offset){
 if(!rate||!bytes||(bytes&7)||ring[9]<bytes||ring[9]%8)return 0;
 if(c->data!=ring[0]||c->pid!=pid||c->kind!=kind){*c=(DiscRawVisualClock){0};c->data=ring[0];c->pid=pid;c->kind=kind;}
 unsigned valid=ring[3]||ring[2]>=ring[9]?ring[9]/8:ring[2]/8;
 unsigned written=(ring[2]>>3)|(ring[3]<<29),consumed=(ring[6]>>3)|(ring[7]<<29),queued=written-consumed;
 if(queued>valid)return 0;valid-=queued;
 /* The native output fills80ms of ALSA buffer. Follow its consumption
  * cursor, whose cadence is steadier than the decoder's refill bursts. */
 DiscVisualWindow window={.rate=rate,.request=1,.total=consumed,.valid=valid,.max_frames=rate*80/1000};
 unsigned elapsed=c->clock.ready?t-c->clock.stamp:0;
 unsigned end;if(!disc_vs_clock(&c->clock,&window,bytes/8,t,&end))return 0;
 /* Keep the display clock near the source clock without chasing each native
  * publication jump. A40..100ms deadband absorbs normal output-block jitter; slow,
  * bounded correction prevents a nominal-rate mismatch accumulating delay. */
 if(elapsed&&elapsed<=250){
  unsigned low=rate*40/1000,high=rate*100/1000,delay=c->clock.delay_frames;
  int error=delay>high?(int)(delay-high):delay<low?(int)delay-(int)low:0;
  int correction=error*(int)elapsed/500,limit=(int)(rate*elapsed/4000);
  if(limit>(int)(rate/1000))limit=(int)(rate/1000);
  if(correction>limit)correction=limit;if(correction<-limit)correction=-limit;
  c->clock.end+=(unsigned)correction;c->clock.delay_frames-=(unsigned)correction;end=c->clock.end;
 }
 unsigned behind=(written-end)*8;if(behind>ring[9]-bytes)return 0;c->behind_bytes=behind;
 *offset=(ring[4]+ring[9]-bytes-behind)%ring[9];return 1;
}
#endif
