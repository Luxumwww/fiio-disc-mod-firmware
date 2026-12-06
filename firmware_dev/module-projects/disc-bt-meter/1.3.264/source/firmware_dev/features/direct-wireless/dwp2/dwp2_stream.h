#ifndef DWP2_STREAM_H
#define DWP2_STREAM_H

#include "dwp2_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DWP2_DEFAULT_TARGET_BUFFER_US 80000u
#define DWP2_DEFAULT_MAX_BUFFER_US 250000u
#define DWP2_DEFAULT_NACK_INTERVAL_US 50000u

typedef struct dwp2_sender dwp2_sender;
typedef struct dwp2_receiver dwp2_receiver;

typedef void (*dwp2_emit_packet_fn)(const uint8_t *packet,
                                    size_t packet_size,
                                    void *user);

typedef struct dwp2_sender_config {
    uint32_t stream_id;
    uint32_t sample_rate;
    uint32_t channels;
    uint32_t frames_per_packet; /* zero selects dwp2_frames_per_packet(). */
    uint32_t start_seq;
    uint64_t start_sample_index;
} dwp2_sender_config;

typedef enum dwp2_receiver_state {
    DWP2_RECEIVER_NORMAL = 0,
    DWP2_RECEIVER_RECOVERING = 1
} dwp2_receiver_state;

typedef enum dwp2_receiver_event_type {
    DWP2_EVENT_STATE_CHANGED = 1,
    DWP2_EVENT_FORMAT_CHANGED = 2,
    DWP2_EVENT_END = 3,
    DWP2_EVENT_TARGET_EXCEEDED = 4,
    DWP2_EVENT_GAP_TIMEOUT = 5,
    DWP2_EVENT_WINDOW_OVERFLOW = 6,
    DWP2_EVENT_TIMELINE_ERROR = 7
} dwp2_receiver_event_type;

typedef void (*dwp2_pcm_output_fn)(const uint8_t *pcm_le,
                                   uint32_t payload_bytes,
                                   const dwp2_audio_header *header,
                                   void *user);
typedef void (*dwp2_nack_fn)(uint32_t first_seq,
                             uint32_t last_seq,
                             void *user);
typedef void (*dwp2_receiver_event_fn)(dwp2_receiver_event_type type,
                                       dwp2_receiver_state state,
                                       const dwp2_audio_header *header,
                                       void *user);

typedef struct dwp2_receiver_callbacks {
    dwp2_pcm_output_fn on_pcm;
    dwp2_nack_fn on_nack;
    dwp2_receiver_event_fn on_event;
    void *user;
} dwp2_receiver_callbacks;

typedef struct dwp2_receiver_config {
    uint32_t stream_id;
    uint32_t start_seq;
    uint64_t start_sample_index;
    uint32_t target_buffer_us; /* zero selects 80 ms. */
    uint32_t max_buffer_us;    /* zero selects 250 ms. */
    uint32_t nack_interval_us; /* zero selects 50 ms. */
} dwp2_receiver_config;

typedef struct dwp2_receiver_stats {
    uint64_t packets_accepted;
    uint64_t packets_buffered;
    uint64_t packets_emitted;
    uint64_t frames_emitted;
    uint64_t duplicates;
    uint64_t crc_errors;
    uint64_t format_errors;
    uint64_t timeline_errors;
    uint64_t window_overflows;
    uint64_t gap_timeouts;
    uint64_t nacks_generated;
    /* Current (not cumulative) playout backlog for latency inspection. */
    uint64_t current_buffered_packets;
    uint64_t current_buffered_frames;
} dwp2_receiver_stats;

dwp2_sender *dwp2_sender_create(const dwp2_sender_config *config);
void dwp2_sender_destroy(dwp2_sender *sender);
int dwp2_sender_set_format(dwp2_sender *sender,
                           uint32_t sample_rate,
                           uint32_t channels,
                           uint32_t frames_per_packet);
int dwp2_sender_reset(dwp2_sender *sender,
                      uint32_t start_seq,
                      uint64_t start_sample_index);

/* Splits an arbitrary frame block into bounded packets and caches every packet. */
int dwp2_sender_write(dwp2_sender *sender,
                      const uint8_t *pcm_le,
                      size_t frames,
                      uint64_t sender_time_us,
                      dwp2_emit_packet_fn emit,
                      void *user);
/* Only DWP2_FLAG_END is accepted in flags; FORMAT_CHANGE is automatic. */
int dwp2_sender_write_ex(dwp2_sender *sender,
                         const uint8_t *pcm_le,
                         size_t frames,
                         uint64_t sender_time_us,
                         uint32_t flags,
                         dwp2_emit_packet_fn emit,
                         void *user);
/* Inclusive sequence range, at most 4096 packets; evicted packets are skipped. */
int dwp2_sender_retransmit(dwp2_sender *sender,
                           uint32_t first_seq,
                           uint32_t last_seq,
                           dwp2_emit_packet_fn emit,
                           void *user,
                           size_t *packets_emitted);

dwp2_receiver *dwp2_receiver_create(const dwp2_receiver_config *config);
void dwp2_receiver_destroy(dwp2_receiver *receiver);
int dwp2_receiver_reset(dwp2_receiver *receiver,
                        uint32_t start_seq,
                        uint64_t start_sample_index);
dwp2_receiver_state dwp2_receiver_get_state(const dwp2_receiver *receiver);
void dwp2_receiver_get_stats(const dwp2_receiver *receiver,
                             dwp2_receiver_stats *stats);
int dwp2_receiver_push(dwp2_receiver *receiver,
                       const uint8_t *packet,
                       size_t packet_size,
                       uint64_t now_us,
                       const dwp2_receiver_callbacks *callbacks);
int dwp2_receiver_poll(dwp2_receiver *receiver,
                       uint64_t now_us,
                       const dwp2_receiver_callbacks *callbacks);

#ifdef __cplusplus
}
#endif

#endif
