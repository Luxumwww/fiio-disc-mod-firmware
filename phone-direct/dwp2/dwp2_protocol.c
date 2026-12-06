#include "dwp2_protocol.h"

#include <limits.h>
#include <string.h>

static uint16_t dwp2_get_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t dwp2_get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint64_t dwp2_get_le64(const uint8_t *p)
{
    return (uint64_t)dwp2_get_le32(p) |
           ((uint64_t)dwp2_get_le32(p + 4) << 32);
}

static void dwp2_put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void dwp2_put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void dwp2_put_le64(uint8_t *p, uint64_t v)
{
    dwp2_put_le32(p, (uint32_t)v);
    dwp2_put_le32(p + 4, (uint32_t)(v >> 32));
}

uint32_t dwp2_crc32_update(uint32_t crc, const void *data, size_t size)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t value = crc ^ 0xffffffffu;
    size_t i;

    if (size != 0u && p == NULL) {
        return crc;
    }
    for (i = 0u; i < size; ++i) {
        unsigned bit;
        value ^= p[i];
        for (bit = 0u; bit < 8u; ++bit) {
            uint32_t mask = (uint32_t)-(int32_t)(value & 1u);
            value = (value >> 1) ^ (0xedb88320u & mask);
        }
    }
    return value ^ 0xffffffffu;
}

uint32_t dwp2_crc32(const void *data, size_t size)
{
    return dwp2_crc32_update(0u, data, size);
}

uint32_t dwp2_frames_per_packet(uint32_t sample_rate, uint32_t channels)
{
    uint32_t frames;
    uint32_t frame_limit;

    if (sample_rate == 0u || sample_rate > 0xffffffu ||
        channels == 0u || channels > 255u) {
        return 0u;
    }
    if (channels > DWP2_MAX_PAYLOAD_BYTES / DWP2_SAMPLE_BYTES) {
        return 0u;
    }
    /* 2 ms packets at low rates avoid thousands of tiny Wi-Fi datagrams.
     * High rates remain bounded by the 1200-byte path-MTU payload. */
    frames = sample_rate / 500u;
    if (frames == 0u) {
        frames = 1u;
    }
    frame_limit = DWP2_MAX_PAYLOAD_BYTES / (channels * DWP2_SAMPLE_BYTES);
    if (frames > frame_limit) {
        frames = frame_limit;
    }
    if (frames > 0xffffu) {
        frames = 0xffffu;
    }
    return frames;
}

int dwp2_offer_is_valid(const dwp2_offer *offer)
{
    uint64_t payload_bytes;

    if (offer == NULL || offer->sample_rate == 0u ||
        offer->sample_rate > 0xffffffu || offer->channels == 0u ||
        offer->channels > 255u || offer->bits != 32u ||
        offer->frames_per_packet == 0u ||
        offer->frames_per_packet > 0xffffu) {
        return 0;
    }
    payload_bytes = (uint64_t)offer->frames_per_packet *
                    (uint64_t)offer->channels * DWP2_SAMPLE_BYTES;
    return payload_bytes <= DWP2_MAX_PAYLOAD_BYTES;
}

static int dwp2_audio_header_is_valid(const dwp2_audio_header *header)
{
    uint64_t expected_payload;

    if (header == NULL) {
        return DWP2_ERR_ARGUMENT;
    }
    if (header->magic != DWP2_MAGIC) {
        return DWP2_ERR_MAGIC;
    }
    if (header->version_header != DWP2_AUDIO_VERSION_HEADER) {
        return DWP2_ERR_VERSION;
    }
    if (header->type != DWP2_AUDIO_TYPE_PCM) {
        return DWP2_ERR_TYPE;
    }
    if (header->codec != DWP2_CODEC_S32LE) {
        return DWP2_ERR_CODEC;
    }
    if (header->sample_rate == 0u || header->sample_rate > 0xffffffu ||
        header->channels == 0u || header->frames == 0u ||
        header->frames > 0xffffu || header->payload_bytes == 0u ||
        header->payload_bytes > DWP2_MAX_PAYLOAD_BYTES) {
        return DWP2_ERR_FORMAT;
    }
    if ((header->flags & ~DWP2_FLAG_KNOWN_MASK) != 0u) {
        return DWP2_ERR_FLAGS;
    }
    expected_payload = (uint64_t)header->frames *
                       (uint64_t)header->channels * DWP2_SAMPLE_BYTES;
    if (expected_payload != header->payload_bytes) {
        return DWP2_ERR_FORMAT;
    }
    return DWP2_OK;
}

void dwp2_audio_header_init(dwp2_audio_header *header,
                            uint32_t stream_id,
                            uint32_t seq,
                            uint64_t sample_index,
                            uint32_t sample_rate,
                            uint8_t channels,
                            uint32_t frames,
                            uint64_t sender_time_us,
                            uint32_t flags)
{
    if (header == NULL) {
        return;
    }
    memset(header, 0, sizeof(*header));
    header->magic = DWP2_MAGIC;
    header->version_header = DWP2_AUDIO_VERSION_HEADER;
    header->type = DWP2_AUDIO_TYPE_PCM;
    header->codec = DWP2_CODEC_S32LE;
    header->stream_id = stream_id;
    header->seq = seq;
    header->sample_index = sample_index;
    header->sample_rate = sample_rate;
    header->channels = channels;
    header->frames = frames;
    header->payload_bytes = frames * (uint32_t)channels * DWP2_SAMPLE_BYTES;
    header->sender_time_us = sender_time_us;
    header->flags = flags;
}

int dwp2_audio_pack(const dwp2_audio_header *header,
                    const uint8_t *payload,
                    uint8_t *out,
                    size_t out_capacity,
                    size_t *out_size)
{
    size_t packet_size;
    uint32_t crc;
    int status;

    status = dwp2_audio_header_is_valid(header);
    if (status != DWP2_OK) {
        return status;
    }
    if (payload == NULL || out == NULL) {
        return DWP2_ERR_ARGUMENT;
    }
    packet_size = DWP2_AUDIO_HEADER_BYTES + (size_t)header->payload_bytes;
    if (out_capacity < packet_size) {
        return DWP2_ERR_SIZE;
    }

    dwp2_put_le32(out, header->magic);
    dwp2_put_le16(out + 4, header->version_header);
    out[6] = header->type;
    out[7] = header->codec;
    dwp2_put_le32(out + 8, header->stream_id);
    dwp2_put_le32(out + 12, header->seq);
    dwp2_put_le64(out + 16, header->sample_index);
    dwp2_put_le32(out + 24,
                  (header->sample_rate << 8) | (uint32_t)header->channels);
    dwp2_put_le32(out + 28,
                  (header->frames << 16) | header->payload_bytes);
    dwp2_put_le64(out + 32, header->sender_time_us);
    dwp2_put_le32(out + 40, 0u);
    dwp2_put_le32(out + 44, header->flags);
    memcpy(out + DWP2_AUDIO_HEADER_BYTES, payload, header->payload_bytes);

    crc = dwp2_crc32_update(0u, out, 40u);
    crc = dwp2_crc32_update(crc, out + DWP2_AUDIO_HEADER_BYTES,
                            header->payload_bytes);
    dwp2_put_le32(out + 40, crc);
    if (out_size != NULL) {
        *out_size = packet_size;
    }
    return DWP2_OK;
}

int dwp2_audio_parse(const uint8_t *packet,
                     size_t packet_size,
                     dwp2_audio_header *header,
                     const uint8_t **payload)
{
    dwp2_audio_header parsed;
    size_t expected_size;
    uint32_t crc;
    int status;

    if (packet == NULL || header == NULL) {
        return DWP2_ERR_ARGUMENT;
    }
    if (packet_size < DWP2_AUDIO_HEADER_BYTES) {
        return DWP2_ERR_SIZE;
    }
    memset(&parsed, 0, sizeof(parsed));
    parsed.magic = dwp2_get_le32(packet);
    parsed.version_header = dwp2_get_le16(packet + 4);
    parsed.type = packet[6];
    parsed.codec = packet[7];
    parsed.stream_id = dwp2_get_le32(packet + 8);
    parsed.seq = dwp2_get_le32(packet + 12);
    parsed.sample_index = dwp2_get_le64(packet + 16);
    {
        uint32_t rate_channels = dwp2_get_le32(packet + 24);
        uint32_t frames_payload = dwp2_get_le32(packet + 28);
        parsed.sample_rate = rate_channels >> 8;
        parsed.channels = (uint8_t)(rate_channels & 0xffu);
        parsed.frames = frames_payload >> 16;
        parsed.payload_bytes = frames_payload & 0xffffu;
    }
    parsed.sender_time_us = dwp2_get_le64(packet + 32);
    parsed.crc32 = dwp2_get_le32(packet + 40);
    parsed.flags = dwp2_get_le32(packet + 44);

    status = dwp2_audio_header_is_valid(&parsed);
    if (status != DWP2_OK) {
        return status;
    }
    expected_size = DWP2_AUDIO_HEADER_BYTES + (size_t)parsed.payload_bytes;
    if (packet_size != expected_size) {
        return DWP2_ERR_SIZE;
    }
    crc = dwp2_crc32_update(0u, packet, 40u);
    crc = dwp2_crc32_update(crc, packet + DWP2_AUDIO_HEADER_BYTES,
                            parsed.payload_bytes);
    if (crc != parsed.crc32) {
        return DWP2_ERR_CRC;
    }
    *header = parsed;
    if (payload != NULL) {
        *payload = packet + DWP2_AUDIO_HEADER_BYTES;
    }
    return DWP2_OK;
}

void dwp2_control_header_init(dwp2_control_header *header,
                              uint16_t type,
                              uint32_t stream_id,
                              uint64_t nonce,
                              uint32_t payload_bytes)
{
    if (header == NULL) {
        return;
    }
    memset(header, 0, sizeof(*header));
    header->magic = DWP2_MAGIC;
    header->version = DWP2_CONTROL_VERSION;
    header->type = type;
    header->stream_id = stream_id;
    header->nonce = nonce;
    header->payload_bytes = payload_bytes;
}

int dwp2_control_pack(const dwp2_control_header *header,
                      const uint8_t *payload,
                      uint8_t *out,
                      size_t out_capacity,
                      size_t *out_size)
{
    size_t packet_size;
    uint32_t crc;

    if (header == NULL || out == NULL ||
        (header->payload_bytes != 0u && payload == NULL)) {
        return DWP2_ERR_ARGUMENT;
    }
    if (header->magic != DWP2_MAGIC) {
        return DWP2_ERR_MAGIC;
    }
    if (header->version != DWP2_CONTROL_VERSION) {
        return DWP2_ERR_VERSION;
    }
    if (header->type == 0u) {
        return DWP2_ERR_TYPE;
    }
#if SIZE_MAX < UINT32_MAX
    if (header->payload_bytes > SIZE_MAX - DWP2_CONTROL_HEADER_BYTES) {
        return DWP2_ERR_SIZE;
    }
#endif
    packet_size = DWP2_CONTROL_HEADER_BYTES + (size_t)header->payload_bytes;
    if (out_capacity < packet_size) {
        return DWP2_ERR_SIZE;
    }

    dwp2_put_le32(out, header->magic);
    dwp2_put_le16(out + 4, header->version);
    dwp2_put_le16(out + 6, header->type);
    dwp2_put_le32(out + 8, header->stream_id);
    dwp2_put_le64(out + 12, header->nonce);
    dwp2_put_le32(out + 20, header->payload_bytes);
    dwp2_put_le32(out + 24, 0u);
    if (header->payload_bytes != 0u) {
        memcpy(out + DWP2_CONTROL_HEADER_BYTES, payload, header->payload_bytes);
    }
    crc = dwp2_crc32_update(0u, out, DWP2_CONTROL_HEADER_BYTES);
    crc = dwp2_crc32_update(crc, out + DWP2_CONTROL_HEADER_BYTES,
                            header->payload_bytes);
    dwp2_put_le32(out + 24, crc);
    if (out_size != NULL) {
        *out_size = packet_size;
    }
    return DWP2_OK;
}

int dwp2_control_parse(const uint8_t *packet,
                       size_t packet_size,
                       dwp2_control_header *header,
                       const uint8_t **payload)
{
    dwp2_control_header parsed;
    size_t expected_size;
    uint32_t crc;

    if (packet == NULL || header == NULL) {
        return DWP2_ERR_ARGUMENT;
    }
    if (packet_size < DWP2_CONTROL_HEADER_BYTES) {
        return DWP2_ERR_SIZE;
    }
    parsed.magic = dwp2_get_le32(packet);
    parsed.version = dwp2_get_le16(packet + 4);
    parsed.type = dwp2_get_le16(packet + 6);
    parsed.stream_id = dwp2_get_le32(packet + 8);
    parsed.nonce = dwp2_get_le64(packet + 12);
    parsed.payload_bytes = dwp2_get_le32(packet + 20);
    parsed.crc32 = dwp2_get_le32(packet + 24);

    if (parsed.magic != DWP2_MAGIC) {
        return DWP2_ERR_MAGIC;
    }
    if (parsed.version != DWP2_CONTROL_VERSION) {
        return DWP2_ERR_VERSION;
    }
    if (parsed.type == 0u) {
        return DWP2_ERR_TYPE;
    }
#if SIZE_MAX < UINT32_MAX
    if (parsed.payload_bytes > SIZE_MAX - DWP2_CONTROL_HEADER_BYTES) {
        return DWP2_ERR_SIZE;
    }
#endif
    expected_size = DWP2_CONTROL_HEADER_BYTES + (size_t)parsed.payload_bytes;
    if (packet_size != expected_size) {
        return DWP2_ERR_SIZE;
    }
    {
        uint8_t zero_crc_header[DWP2_CONTROL_HEADER_BYTES];
        memcpy(zero_crc_header, packet, DWP2_CONTROL_HEADER_BYTES);
        memset(zero_crc_header + 24, 0, 4u);
        crc = dwp2_crc32_update(0u, zero_crc_header,
                                DWP2_CONTROL_HEADER_BYTES);
    }
    crc = dwp2_crc32_update(crc, packet + DWP2_CONTROL_HEADER_BYTES,
                            parsed.payload_bytes);
    if (crc != parsed.crc32) {
        return DWP2_ERR_CRC;
    }
    *header = parsed;
    if (payload != NULL) {
        *payload = packet + DWP2_CONTROL_HEADER_BYTES;
    }
    return DWP2_OK;
}

int dwp2_control_pack_offer(uint32_t stream_id,
                            uint64_t nonce,
                            const dwp2_offer *offer,
                            uint8_t *out,
                            size_t out_capacity,
                            size_t *out_size)
{
    uint8_t payload[16];
    dwp2_control_header header;

    if (!dwp2_offer_is_valid(offer)) {
        return DWP2_ERR_FORMAT;
    }
    dwp2_put_le32(payload, offer->sample_rate);
    dwp2_put_le32(payload + 4, offer->channels);
    dwp2_put_le32(payload + 8, offer->bits);
    dwp2_put_le32(payload + 12, offer->frames_per_packet);
    dwp2_control_header_init(&header, DWP2_CONTROL_OFFER, stream_id, nonce,
                             sizeof(payload));
    return dwp2_control_pack(&header, payload, out, out_capacity, out_size);
}

int dwp2_control_parse_offer(const uint8_t *payload,
                             size_t payload_size,
                             dwp2_offer *offer)
{
    if (payload == NULL || offer == NULL) {
        return DWP2_ERR_ARGUMENT;
    }
    if (payload_size != 16u) {
        return DWP2_ERR_SIZE;
    }
    offer->sample_rate = dwp2_get_le32(payload);
    offer->channels = dwp2_get_le32(payload + 4);
    offer->bits = dwp2_get_le32(payload + 8);
    offer->frames_per_packet = dwp2_get_le32(payload + 12);
    return dwp2_offer_is_valid(offer) ? DWP2_OK : DWP2_ERR_FORMAT;
}

int dwp2_control_pack_nack(uint32_t stream_id,
                           uint64_t nonce,
                           uint32_t first_seq,
                           uint32_t last_seq,
                           uint8_t *out,
                           size_t out_capacity,
                           size_t *out_size)
{
    uint8_t payload[8];
    dwp2_control_header header;

    /* A range may cross uint32_t wrap; the stream API limits it to 4096. */
    dwp2_put_le32(payload, first_seq);
    dwp2_put_le32(payload + 4, last_seq);
    dwp2_control_header_init(&header, DWP2_CONTROL_NACK, stream_id, nonce,
                             sizeof(payload));
    return dwp2_control_pack(&header, payload, out, out_capacity, out_size);
}

int dwp2_control_parse_nack(const uint8_t *payload,
                            size_t payload_size,
                            dwp2_nack *nack)
{
    if (payload == NULL || nack == NULL) {
        return DWP2_ERR_ARGUMENT;
    }
    if (payload_size != 8u) {
        return DWP2_ERR_SIZE;
    }
    nack->first_seq = dwp2_get_le32(payload);
    nack->last_seq = dwp2_get_le32(payload + 4);
    return DWP2_OK;
}
