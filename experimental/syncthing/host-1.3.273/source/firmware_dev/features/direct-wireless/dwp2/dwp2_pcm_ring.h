/* Local producer/consumer ABI. S32LE stereo bytes are copied without conversion.
 * One writer (dwp2d), one reader (the native codec worker). All positions are
 * unsigned byte counters; subtraction remains valid across 32-bit wrap. */
#ifndef DWP2_PCM_RING_H
#define DWP2_PCM_RING_H
#define DWP2_PCM_PATH "/tmp/disc-runtime/dwp2.pcm"
#define DWP2_PCM_MAGIC 0x324d4350u
#define DWP2_PCM_ABI 2u
#define DWP2_PCM_CAPACITY (2u*1024u*1024u)
typedef struct {
 unsigned magic,abi,epoch,producer_pid;
 volatile unsigned generation,active,paused,fault;
 unsigned stream_id,rate,bits,channels;
 volatile unsigned written,consumed,consumer_generation,consumer_pid;
 volatile unsigned heartbeat,blocks,overflows,underruns;
 volatile unsigned lock;
 volatile unsigned last_pcm_ms,ended;
 unsigned reserved[9];
 unsigned char pcm[DWP2_PCM_CAPACITY];
} Dwp2PcmRing;
static inline void dwp2_pcm_barrier(void){__sync_synchronize();}
static inline int dwp2_pcm_trylock(Dwp2PcmRing *r){return __sync_lock_test_and_set(&r->lock,1u)==0;}
static inline void dwp2_pcm_unlock(Dwp2PcmRing *r){__sync_lock_release(&r->lock);}
#endif
