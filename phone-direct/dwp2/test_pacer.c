#include "dwp2_pacer.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static void test_fragments(void){
 uint8_t storage[1016],source[16008],received[16008];
 for(size_t i=0;i<sizeof source;i++)source[i]=(uint8_t)(i*37u+i/17u);
 dwp2_pcm_queue q={storage,sizeof storage,0,0};
 size_t in=0,out=0;
 while(out<sizeof source){
  if(in<sizeof source){
   uint8_t *p;size_t n=dwp2_queue_write_span(&q,&p);
   size_t fragment=(in*13u)%337u+1u;
   if(n>fragment)n=fragment;
   if(n>sizeof source-in)n=sizeof source-in;
   memcpy(p,source+in,n);q.used+=n;in+=n;
  }
  size_t n=q.used/8u*8u;if(n>136u)n=136u;
  if(n){dwp2_queue_take(&q,received+out,n);out+=n;}
 }
 assert(in==out&&q.used==0);
 assert(!memcmp(source,received,sizeof source));
}
static void test_fraction(uint32_t rate){
 dwp2_pacer p={.rate=rate};dwp2_pacer_start(&p,1234567u);
 uint64_t frames=0;
 for(unsigned i=0;i<100003;i++){
  uint32_t n=(i%150u)+1u;frames+=n;
  dwp2_pacer_advance(&p,n,n*8u+48u,p.next_us);
 }
 assert(p.next_us==1234567u+frames*1000000u/rate);
}
static void test_clocked_source(uint32_t rate,int source_ppm){
 dwp2_pacer p={.rate=rate};
 uint32_t fpp=rate/500u;if(fpp>150u)fpp=150u;
 uint64_t now=0,source_next=0,source_remainder=0;
 size_t queued=0,max_frames=0;unsigned batches=0,sends=0;
 uint32_t block=rate/50u;
 const uint64_t denominator=1000000u+(int64_t)source_ppm;
 /* Two minutes of +/- 0.8% source drift, 20 ms chunks, and scheduling jitter.
  * This catches the former per-source-read clock reset / growing TCP queue. */
 while(now<120000000u){
  while(now>=source_next){
   queued+=block;batches++;
   uint64_t span=20000000000ull+source_remainder;
   source_next+=span/denominator;source_remainder=span%denominator;
  }
  if(queued>max_frames)max_frames=queued;
  if(!p.running&&queued>=rate*40u/1000u)dwp2_pacer_start(&p,now);
  dwp2_pacer_observe(&p,queued*8u,now);
  if(p.running&&now>=dwp2_pacer_due(&p)){
   assert(queued>=fpp);
   queued-=fpp;sends++;
   dwp2_pacer_advance(&p,fpp,fpp*8u+48u,now);
   continue;
  }
  uint64_t next=source_next;
  if(p.running&&dwp2_pacer_due(&p)<next)next=dwp2_pacer_due(&p);
  assert(next>now);
  now=next;
  /* Occasional late wakeup must be caught up, not added to the audio clock. */
  if(sends&&sends%997u==0u)now+=3000u;
 }
 assert(batches>5900&&sends>20000);
 assert(max_frames*1000u/rate<100u);
 printf("rate=%u source_ppm=%d max_queue_ms=%zu final_queue_ms=%zu pace_ppm=%d\n",
        rate,source_ppm,max_frames*1000u/rate,queued*1000u/rate,p.ppm);
}
int main(void){
 test_fragments();
 const uint32_t rates[]={44100u,48000u,192000u,384000u};
 for(unsigned i=0;i<sizeof rates/sizeof rates[0];i++){
  test_fraction(rates[i]);
  test_clocked_source(rates[i],0);
  test_clocked_source(rates[i],8000);
  test_clocked_source(rates[i],-8000);
 }
 puts("pacer fraction, byte fragments/wrap, jitter and drift: PASS");return 0;
}
