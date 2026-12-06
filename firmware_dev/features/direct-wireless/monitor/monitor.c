/* Passive DWP2/ALSA timing monitor. Packet snapshots end inside the DWP2 header. */
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <inttypes.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

/* O32 interface to the stock libpcap 1.9.1 used by tcpdump. */
typedef struct pcap pcap_t;
struct bpf_program { unsigned length; void *instructions; };
struct pcap_pkthdr { struct timeval ts; uint32_t caplen, len; };
struct pcap_stat { unsigned received, dropped, interface_dropped; };
extern pcap_t *pcap_open_live(const char *, int, int, int, char *);
extern int pcap_compile(pcap_t *, struct bpf_program *, const char *, int, uint32_t);
extern int pcap_setfilter(pcap_t *, struct bpf_program *);
extern void pcap_freecode(struct bpf_program *);
extern int pcap_setnonblock(pcap_t *, int, char *);
extern int pcap_get_selectable_fd(pcap_t *), pcap_datalink(pcap_t *);
extern int pcap_dispatch(pcap_t *, int, void (*)(unsigned char *, const struct pcap_pkthdr *, const unsigned char *), unsigned char *);
extern int pcap_stats(pcap_t *, struct pcap_stat *);
extern void pcap_close(pcap_t *);

enum { SNAP_LENGTH=90, GAP_US=45000, IDLE_US=750000, LOG_LIMIT=128*1024 };
enum event { SEND_GAP, ARRIVAL_GAP, MIXED_GAP, TRANSPORT_SILENCE, PACKET_REPAIR, RECEIVE_FAULT,
             CONSUMER_STALL, ALSA_XRUN, CAPTURE_ERROR, EVENT_COUNT };
static const char *const event_name[]={
    "sender_gap","arrival_gap","mixed_gap","transport_silence","packet_repair","receiver_fault",
    "consumer_stall","alsa_xrun","capture_error"
};
static volatile sig_atomic_t stopping;
static char boot_id[48]="unknown", log_path[512], previous_path[512];
static uint64_t last_event[EVENT_COUNT], events, packets;
static unsigned capture_drops;

/* First 21 words of PCM ring ABI 2. The wire PCM and ring data are never read. */
struct ring_state {
    uint32_t magic, abi, epoch, producer, generation, active, paused, fault;
    uint32_t stream, rate, bits, channels, written, consumed, consumer_generation, consumer;
    uint32_t heartbeat, blocks, overflows, underruns, lock;
};
struct playback {
    struct ring_state ring;
    uint64_t telemetry_at, progress_at, packet_at, stream_since;
    uint32_t previous_seq;
    uint64_t previous_tx, previous_rx;
    unsigned capture_link_size;
    unsigned gap_timeouts, nacks;
    int alsa_delay;
    char alsa_state[16];
    int have_previous, have_receiver_stats, silence_reported;
};

static uint64_t monotonic_us(void){
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC,&now);
    return (uint64_t)now.tv_sec*1000000u+(uint64_t)now.tv_nsec/1000u;
}
static void finish(int signum){ (void)signum; stopping=1; }
static uint32_t little32(const unsigned char *p){
    return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
static int read_text(const char *path,char *buf,size_t size){
    int fd=open(path,O_RDONLY|O_CLOEXEC);
    if(fd<0)return 0;
    ssize_t length=read(fd,buf,size-1);
    close(fd);
    if(length<=0)return 0;
    buf[length]=0;
    return 1;
}
static unsigned stat_value(const char *data,const char *key){
    const char *p=strstr(data,key);
    return p?(unsigned)strtoul(p+strlen(key),NULL,10):0;
}
static void read_alsa(struct playback *p){
    char text[640];
    p->alsa_delay=-1;
    strcpy(p->alsa_state,"unknown");
    if(!read_text("/proc/asound/card0/pcm3p/sub0/status",text,sizeof text))return;
    if(!strncmp(text,"closed",6)){strcpy(p->alsa_state,"closed");return;}
    const char *state=strstr(text,"state:");
    if(state)sscanf(state,"state: %15s",p->alsa_state);
    const char *delay=strstr(text,"delay");
    if(delay)sscanf(delay,"delay : %d",&p->alsa_delay);
}
static void log_event(enum event kind,const struct playback *p,uint64_t now,
                      uint32_t seq,uint64_t send_gap,uint64_t receive_gap){
    if(last_event[kind]&&now-last_event[kind]<1000000u)return;
    last_event[kind]=now;
    FILE *f=fopen(log_path,"ae");
    if(!f)return;
    long length=fseek(f,0,SEEK_END)?-1:ftell(f);
    if(length<0){fclose(f);return;}
    if(length>=LOG_LIMIT){
        fclose(f);
        if(rename(log_path,previous_path))return;
        f=fopen(log_path,"ae");
        if(!f)return;
    }
    double buffered_ms=p->ring.rate?
        (double)(uint32_t)(p->ring.written-p->ring.consumed)*125.0/p->ring.rate:0;
    if(fprintf(f,"boot=%s uptime_ms=%" PRIu64 " realtime_s=%jd event=%s stream=%u seq=%u rate=%u stream_age_ms=%" PRIu64 " "
        "sender_gap_us=%" PRIu64 " arrival_gap_us=%" PRIu64 " pcm_buffer_ms=%.2f "
        "consumer=%u alsa=%s alsa_delay_frames=%d fault=%u overflows=%u ring_underruns=%u "
        "gap_timeouts=%u nacks=%u receiver_stats=%d capture_drops=%u\n",boot_id,now/1000u,
        (intmax_t)time(NULL),event_name[kind],p->ring.stream,seq,p->ring.rate,
        p->stream_since?(now-p->stream_since)/1000u:0,send_gap,receive_gap,buffered_ms,p->ring.consumer,
        p->alsa_state,p->alsa_delay,p->ring.fault,p->ring.overflows,p->ring.underruns,
        p->gap_timeouts,p->nacks,p->have_receiver_stats,capture_drops)>=0)events++;
    fclose(f);
}
static int gap_kind(uint64_t tx,uint64_t rx){
    if(tx>=IDLE_US||rx>=IDLE_US||rx<GAP_US)return -1;
    if(tx>=GAP_US)return rx>tx+25000u?MIXED_GAP:SEND_GAP;
    if(tx>=20000u&&rx<=tx+25000u)return SEND_GAP;
    return ARRIVAL_GAP;
}
static void packet(unsigned char *opaque,const struct pcap_pkthdr *header,const unsigned char *bytes){
    struct playback *p=(void *)opaque;
    unsigned ip=p->capture_link_size;
    if(header->caplen<ip+20||bytes[ip]>>4!=4)return;
    unsigned dwp=ip+(bytes[ip]&15u)*4+8;
    if(dwp<ip+28||header->caplen<dwp+40)return;
    const unsigned char *wire=bytes+dwp;
    if(little32(wire)!=0x44575032u||little32(wire+4)!=0x01010201u||
       !p->ring.active||p->ring.paused||little32(wire+8)!=p->ring.stream)return;
    packets++;
    uint64_t now=monotonic_us();
    uint32_t seq=little32(wire+12);
    uint64_t tx=(uint64_t)little32(wire+36)<<32|little32(wire+32);
    uint64_t rx=(uint64_t)header->ts.tv_sec*1000000u+header->ts.tv_usec;
    if(p->have_previous){
        int32_t step=(int32_t)(seq-p->previous_seq);
        if(step<=0)return; /* Retransmitted or out-of-order older packet. */
        if(step==1&&tx>=p->previous_tx&&rx>=p->previous_rx){
            uint64_t send=tx-p->previous_tx, receive=rx-p->previous_rx;
            int kind=gap_kind(send,receive);
            if(kind>=0)log_event((enum event)kind,p,now,seq,send,receive);
        }
    }
    p->packet_at=now;
    p->silence_reported=0;
    p->have_previous=1;
    p->previous_seq=seq;
    p->previous_tx=tx;
    p->previous_rx=rx;
}
static void sample_playback(struct playback *p,uint64_t now){
    struct ring_state r;
    int fd=open("/tmp/disc-runtime/dwp2.pcm",O_RDONLY|O_CLOEXEC);
    ssize_t length=fd<0?-1:read(fd,&r,sizeof r);
    if(fd>=0)close(fd);
    if(length!=(ssize_t)sizeof r||r.magic!=0x324d4350u||r.abi!=2||!r.rate){
        memset(&p->ring,0,sizeof p->ring);
        p->have_previous=0;
        return;
    }
    if(r.lock)return;
    int same=r.epoch==p->ring.epoch&&r.generation==p->ring.generation&&r.stream==p->ring.stream;
    unsigned old_fault=p->ring.fault,old_overflows=p->ring.overflows;
    if(!same||!r.active||r.paused||r.consumed!=p->ring.consumed)p->progress_at=now;
    if(!same||!r.active||r.paused){p->packet_at=0;p->have_previous=0;p->silence_reported=0;}
    if(!same){
        p->stream_since=now;
        p->telemetry_at=0;
        p->have_receiver_stats=0;
        p->gap_timeouts=0;
        p->nacks=0;
    }
    p->ring=r;
    if(!r.active||r.paused||!r.consumer||r.consumer_generation!=r.generation)return;
    read_alsa(p);
    if(now>=p->telemetry_at){
        char stats[512];
        p->telemetry_at=now+1000000u;
        if(read_text("/tmp/disc-runtime/dwp2.state",stats,sizeof stats)&&stat_value(stats,"\"stream\":")==r.stream){
            unsigned timeouts=stat_value(stats,"\"gap_timeouts\":");
            unsigned nacks=stat_value(stats,"\"nacks\":");
            unsigned previous_timeouts=p->gap_timeouts,previous_nacks=p->nacks;
            int comparable=p->have_receiver_stats;
            p->gap_timeouts=timeouts;p->nacks=nacks;
            p->have_receiver_stats=1;
            if(comparable&&timeouts>previous_timeouts)log_event(RECEIVE_FAULT,p,now,p->previous_seq,0,0);
            else if(comparable&&nacks>previous_nacks)log_event(PACKET_REPAIR,p,now,p->previous_seq,0,0);
        }
    }
    if(same&&((r.fault&&!old_fault)||r.overflows>old_overflows))log_event(RECEIVE_FAULT,p,now,p->previous_seq,0,0);
    if(!p->packet_at)return;
    uint64_t packet_age=now-p->packet_at;
    if(!strcmp(p->alsa_state,"XRUN"))log_event(ALSA_XRUN,p,now,p->previous_seq,0,0);
    if(packet_age>=100000u){
        if(!p->silence_reported)log_event(TRANSPORT_SILENCE,p,now,p->previous_seq,0,packet_age);
        p->silence_reported=1;
        return;
    }
    unsigned reserve_bytes=r.rate/1000u*25u*8u;
    uint64_t stall_us=strcmp(p->alsa_state,"RUNNING")==0?95000u:500000u;
    if(now-p->progress_at>=stall_us&&(uint32_t)(r.written-r.consumed)>=reserve_bytes)
        log_event(CONSUMER_STALL,p,now,p->previous_seq,0,0);
}
static pcap_t *open_capture(struct playback *p){
    char error[256];
    pcap_t *cap=pcap_open_live("any",SNAP_LENGTH,0,50,error);
    if(!cap)return NULL;
    int link=pcap_datalink(cap);
    p->capture_link_size=link==113?16:link==276?20:link==1?14:0;
    struct bpf_program filter;
    int result=-1;
    if(p->capture_link_size&&pcap_compile(cap,&filter,"ip and udp dst port 39491",1,0xffffffffu)==0){
        result=pcap_setfilter(cap,&filter);
        pcap_freecode(&filter);
    }
    if(result==0&&pcap_setnonblock(cap,1,error)==0&&pcap_get_selectable_fd(cap)>=0)return cap;
    pcap_close(cap);
    return NULL;
}
static void publish(pcap_t *cap,const struct playback *p,uint64_t now){
    struct pcap_stat stat;
    if(cap&&pcap_stats(cap,&stat)==0)capture_drops=stat.dropped;
    FILE *f=fopen("/tmp/disc-runtime/direct-watch.state.new","we");
    if(!f)return;
    fprintf(f,"pid=%ld\nupdated=%" PRIu64 "\ncapture=%d\npackets=%" PRIu64
        "\nevents=%" PRIu64 "\ncapture_drops=%u\nstream=%u\nrate=%u\n",
        (long)getpid(),now/1000000u,cap!=NULL,packets,events,capture_drops,p->ring.stream,p->ring.rate);
    if(!fclose(f))rename("/tmp/disc-runtime/direct-watch.state.new","/tmp/disc-runtime/direct-watch.state");
}
int main(void){
    const char *dir=getenv("DISC_MODULE_DATA");
    if(!dir||!*dir||strlen(dir)>400)return 2;
    umask(077);
    snprintf(log_path,sizeof log_path,"%s/events.log",dir);
    snprintf(previous_path,sizeof previous_path,"%s/events.previous.log",dir);
    read_text("/proc/sys/kernel/random/boot_id",boot_id,sizeof boot_id);
    boot_id[strcspn(boot_id,"\r\n")]=0;
    signal(SIGINT,finish);
    signal(SIGTERM,finish);
    struct playback p={.alsa_delay=-1,.alsa_state="unknown"};
    pcap_t *cap=NULL;
    uint64_t next_sample=0,next_publish=0,next_open=0;
    int capture_warned=0;
    while(!stopping){
        uint64_t now=monotonic_us();
        if(now>=next_sample){sample_playback(&p,now);next_sample=now+35000u;}
        if(!cap&&now>=next_open){
            cap=open_capture(&p);next_open=now+5000000u;
            if(cap)capture_warned=0;
            else if(!capture_warned){log_event(CAPTURE_ERROR,&p,now,0,0,0);capture_warned=1;}
        }
        if(now>=next_publish){publish(cap,&p,now);next_publish=now+5000000u;}
        struct pollfd wait={.fd=cap?pcap_get_selectable_fd(cap):-1,.events=POLLIN};
        int ready=poll(&wait,1,50);
        if(cap&&ready>0&&(wait.revents&(POLLIN|POLLERR|POLLHUP|POLLNVAL))){
            if(pcap_dispatch(cap,64,packet,(void *)&p)<0){
                pcap_close(cap);cap=NULL;p.have_previous=0;p.packet_at=0;next_open=now+5000000u;
                log_event(CAPTURE_ERROR,&p,now,0,0,0);capture_warned=1;
            }
        }
    }
    if(cap)pcap_close(cap);
    unlink("/tmp/disc-runtime/direct-watch.state");
    return 0;
}
#ifdef __mips__
__asm__(".text\n.set noreorder\n.globl _start\n_start:\n"
        "addiu $sp,$sp,-32\njal main\nnop\nmove $4,$2\nli $2,4001\nsyscall\n");
#endif
