#ifndef DWP2_PACER_H
#define DWP2_PACER_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* TCP chunks need not end on a PCM frame. Keep bytes intact until a complete
 * S32 stereo frame can be emitted; never discard samples to control latency. */
typedef struct {
 uint8_t *data;
 size_t capacity,head,used;
} dwp2_pcm_queue;
static inline size_t dwp2_queue_write_span(dwp2_pcm_queue *q,uint8_t **out){
 size_t tail=(q->head+q->used)%q->capacity;
 size_t n=q->capacity-q->used;
 if(n>q->capacity-tail)n=q->capacity-tail;
 *out=q->data+tail;return n;
}
static inline void dwp2_queue_take(dwp2_pcm_queue *q,uint8_t *out,size_t n){
 size_t first=q->capacity-q->head;if(first>n)first=n;
 memcpy(out,q->data+q->head,first);
 memcpy(out+first,q->data,n-first);
 q->head=(q->head+n)%q->capacity;q->used-=n;
}

typedef struct {
 uint32_t rate,fraction;
 uint64_t next_us,wire_us,observe_us,adjust_us;
 int filtered_us,ppm,running;
 unsigned underflows;
} dwp2_pacer;
static inline void dwp2_pacer_start(dwp2_pacer *p,uint64_t now){
 p->next_us=p->wire_us=now;p->fraction=0;p->ppm=0;
 p->filtered_us=30000;p->observe_us=p->adjust_us=now;p->running=1;
}
static inline uint64_t dwp2_pacer_due(const dwp2_pacer *p){
 return p->next_us>p->wire_us?p->next_us:p->wire_us;
}
static inline void dwp2_pacer_advance(dwp2_pacer *p,uint32_t frames,
                                     uint32_t wire_bytes,uint64_t sent_us){
 /* Absolute sample clock with fractional carry. Source read/scheduler jitter
  * must NOT move this clock forward and accumulate TCP backlog. Ppm changes
  * packet timing only; the PCM bytes and declared sample rate are unchanged. */
 uint64_t ticks=(uint64_t)frames*(uint32_t)(1000000-p->ppm)+p->fraction;
 p->next_us+=ticks/p->rate;p->fraction=(uint32_t)(ticks%p->rate);
 /* Bound catch-up after a scheduling stall to 32 Mbit/s. */
 p->wire_us=sent_us+(wire_bytes+3u)/4u;
}
static inline void dwp2_pacer_observe(dwp2_pacer *p,size_t queued_bytes,uint64_t now){
 if(!p->running||now-p->observe_us<10000u)return;
 p->observe_us=now;
 int queued_us=(int)((uint64_t)(queued_bytes/8u)*1000000u/p->rate);
 p->filtered_us+=(queued_us-p->filtered_us)/8;
 if(now-p->adjust_us<100000u)return;
 p->adjust_us=now;
 /* The 40 ms start buffer normally oscillates around 30 ms because the tap
  * produces ~20 ms batches. Follow slow source-clock drift, not each batch. */
 int error=p->filtered_us-30000;
 if(error>5000)error-=5000;else if(error< -5000)error+=5000;else error=0;
 p->ppm=error;
 if(p->ppm>10000)p->ppm=10000;
 if(p->ppm< -10000)p->ppm= -10000;
}
#endif
