#ifndef DWP2_PROTOCOL_H
#define DWP2_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DWP2_MAGIC 0x44575032u
#define DWP2_AUDIO_VERSION_HEADER 0x0201u
#define DWP2_CONTROL_VERSION 2u
#define DWP2_CONTROL_PORT 39490u
#define DWP2_AUDIO_PORT 39491u

#define DWP2_AUDIO_HEADER_BYTES 48u
/* The specified fields total 28 bytes (4+2+2+4+8+4+4), not 24. */
#define DWP2_CONTROL_HEADER_BYTES 28u
#define DWP2_MAX_PAYLOAD_BYTES 1200u
#define DWP2_MAX_AUDIO_PACKET_BYTES 1248u
#define DWP2_SAMPLE_BYTES 4u
#define DWP2_REORDER_WINDOW 4096u

#define DWP2_AUDIO_TYPE_PCM 1u
#define DWP2_CODEC_S32LE 1u

#define DWP2_FLAG_RETRANSMISSION 0x1u
#define DWP2_FLAG_END 0x2u
#define DWP2_FLAG_FORMAT_CHANGE 0x4u
#define DWP2_FLAG_KNOWN_MASK 0x7u

typedef enum dwp2_status {
    DWP2_OK = 0,
    DWP2_DUPLICATE = 1,
    DWP2_ERR_ARGUMENT = -1,
    DWP2_ERR_SIZE = -2,
    DWP2_ERR_MAGIC = -3,
    DWP2_ERR_VERSION = -4,
    DWP2_ERR_TYPE = -5,
    DWP2_ERR_CODEC = -6,
    DWP2_ERR_FORMAT = -7,
    DWP2_ERR_FLAGS = -8,
    DWP2_ERR_CRC = -9,
    DWP2_ERR_NOMEM = -10,
    DWP2_ERR_STATE = -11,
    DWP2_ERR_STREAM = -12,
    DWP2_ERR_TIMELINE = -13
} dwp2_status;

typedef enum dwp2_control_type {
    DWP2_CONTROL_HELLO = 1,
    DWP2_CONTROL_OFFER = 2,
    DWP2_CONTROL_START = 3,
    DWP2_CONTROL_NACK = 4,
    DWP2_CONTROL_STATS = 5,
    DWP2_CONTROL_STOP = 6,
    DWP2_CONTROL_PAUSE = 7,
    DWP2_CONTROL_RESUME = 8,
    DWP2_CONTROL_PING = 9,
    DWP2_CONTROL_PONG = 10,
    DWP2_CONTROL_ERROR = 11,
    DWP2_CONTROL_END = 12
} dwp2_control_type;

/* Media extensions use a separate message-type namespace from control types. */
typedef enum dwp2_media_type {
    DWP2_MEDIA_META_TITLE = 32,
    DWP2_MEDIA_META_ARTIST = 33,
    DWP2_MEDIA_META_ALBUM = 34,
    DWP2_MEDIA_META_COVER = 35,
    DWP2_MEDIA_PLAY = 36,
    DWP2_MEDIA_PAUSE = 37,
    DWP2_MEDIA_NEXT = 38,
    DWP2_MEDIA_PREVIOUS = 39,
    DWP2_MEDIA_VOLUME = 40,
    DWP2_MEDIA_EQ_STATE = 41,
    DWP2_MEDIA_COVER_ACK = 42
} dwp2_media_type;

typedef struct dwp2_audio_header {
    uint32_t magic;
    uint16_t version_header;
    uint8_t type;
    uint8_t codec;
    uint32_t stream_id;
    uint32_t seq;
    uint64_t sample_index;
    uint32_t sample_rate;
    uint8_t channels;
    uint32_t frames;
    uint32_t payload_bytes;
    uint64_t sender_time_us;
    uint32_t crc32;
    uint32_t flags;
} dwp2_audio_header;

typedef struct dwp2_control_header {
    uint32_t magic;
    uint16_t version;
    uint16_t type;
    uint32_t stream_id;
    uint64_t nonce;
    uint32_t payload_bytes;
    uint32_t crc32;
} dwp2_control_header;

typedef struct dwp2_offer {
    uint32_t sample_rate;
    uint32_t channels;
    uint32_t bits;
    uint32_t frames_per_packet;
} dwp2_offer;

typedef struct dwp2_nack {
    uint32_t first_seq;
    uint32_t last_seq;
} dwp2_nack;

/* Running CRC API: start with crc=0 and pass the previous return on update. */
uint32_t dwp2_crc32_update(uint32_t crc, const void *data, size_t size);
uint32_t dwp2_crc32(const void *data, size_t size);

/* Returns zero for an invalid format. The 1200-byte cap may shorten a packet. */
uint32_t dwp2_frames_per_packet(uint32_t sample_rate, uint32_t channels);
int dwp2_offer_is_valid(const dwp2_offer *offer);

void dwp2_audio_header_init(dwp2_audio_header *header,
                            uint32_t stream_id,
                            uint32_t seq,
                            uint64_t sample_index,
                            uint32_t sample_rate,
                            uint8_t channels,
                            uint32_t frames,
                            uint64_t sender_time_us,
                            uint32_t flags);
int dwp2_audio_pack(const dwp2_audio_header *header,
                    const uint8_t *payload,
                    uint8_t *out,
                    size_t out_capacity,
                    size_t *out_size);
/* payload points into packet and remains valid only while packet is valid. */
int dwp2_audio_parse(const uint8_t *packet,
                     size_t packet_size,
                     dwp2_audio_header *header,
                     const uint8_t **payload);

void dwp2_control_header_init(dwp2_control_header *header,
                              uint16_t type,
                              uint32_t stream_id,
                              uint64_t nonce,
                              uint32_t payload_bytes);
int dwp2_control_pack(const dwp2_control_header *header,
                      const uint8_t *payload,
                      uint8_t *out,
                      size_t out_capacity,
                      size_t *out_size);
int dwp2_control_parse(const uint8_t *packet,
                       size_t packet_size,
                       dwp2_control_header *header,
                       const uint8_t **payload);

int dwp2_control_pack_offer(uint32_t stream_id,
                            uint64_t nonce,
                            const dwp2_offer *offer,
                            uint8_t *out,
                            size_t out_capacity,
                            size_t *out_size);
int dwp2_control_parse_offer(const uint8_t *payload,
                             size_t payload_size,
                             dwp2_offer *offer);
int dwp2_control_pack_nack(uint32_t stream_id,
                           uint64_t nonce,
                           uint32_t first_seq,
                           uint32_t last_seq,
                           uint8_t *out,
                           size_t out_capacity,
                           size_t *out_size);
int dwp2_control_parse_nack(const uint8_t *payload,
                            size_t payload_size,
                            dwp2_nack *nack);

#ifdef __cplusplus
}
#endif

#endif
