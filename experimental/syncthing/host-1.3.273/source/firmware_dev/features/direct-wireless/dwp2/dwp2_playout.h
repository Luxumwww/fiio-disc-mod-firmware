#ifndef DWP2_PLAYOUT_H
#define DWP2_PLAYOUT_H
#include "dwp2_pcm_ring.h"

enum {
 DWP2_PLAYOUT_RESERVE_MS=700,
 DWP2_PLAYOUT_FREE_MS=250,
 DWP2_PLAYOUT_DECODER_LEAD_MS=150,
 DWP2_PLAYOUT_REFILL_AFTER_MS=100,
 DWP2_PLAYOUT_SHORT_STREAM_IDLE_MS=1000
};

typedef struct {unsigned at_ms, credit;} Dwp2PlayoutClock;

static inline unsigned dwp2_playout_reserve(unsigned rate){
 /* Leave room for a burst plus the native control tick at high rates. */
 unsigned desired=(rate*DWP2_PLAYOUT_RESERVE_MS/1000u)*8u;
 unsigned free_bytes=(rate*DWP2_PLAYOUT_FREE_MS/1000u)*8u;
 unsigned available=DWP2_PCM_CAPACITY-free_bytes;
 return desired<available?desired:available;
}

static inline int dwp2_playout_ready(const Dwp2PcmRing *ring,unsigned queued,unsigned now){
 if(queued<8u||queued>DWP2_PCM_CAPACITY||ring->paused)return 0;
 if(queued>=dwp2_playout_reserve(ring->rate)||ring->ended)return 1;
 /* The deployed sender can finish short sources without an END datagram. */
 return ring->last_pcm_ms&&now-ring->last_pcm_ms>=DWP2_PLAYOUT_SHORT_STREAM_IDLE_MS;
}

static inline void dwp2_playout_clock_start(Dwp2PlayoutClock *clock,unsigned rate,unsigned now){
 clock->at_ms=now;
 clock->credit=rate*DWP2_PLAYOUT_DECODER_LEAD_MS;
}

static inline int dwp2_playout_allow(Dwp2PlayoutClock *clock,unsigned rate,unsigned bytes,unsigned now){
 /* Accumulate fractional frames and bound how far the native decoder can
  * run ahead of playback, including after a temporarily stalled decoder. */
 unsigned max_credit=rate*DWP2_PLAYOUT_DECODER_LEAD_MS;
 unsigned elapsed=now-clock->at_ms;
 if(elapsed>=DWP2_PLAYOUT_DECODER_LEAD_MS)clock->credit=max_credit;
 else{
  clock->credit+=elapsed*rate;
  if(clock->credit>max_credit)clock->credit=max_credit;
 }
 clock->at_ms=now;
 unsigned cost=bytes/8u*1000u;
 if(cost>clock->credit)return 0;
 clock->credit-=cost;
 return 1;
}
#endif
