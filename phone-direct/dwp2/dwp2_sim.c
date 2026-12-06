#include "dwp2_protocol.h"
#include "dwp2_stream.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIM_MAX_PACKETS 4096u
#define SIM_MAX_NACKS 16384u
#define SIM_MAX_SEGMENTS 8u

#define CHECK(expression)                                                       \
    do {                                                                        \
        if (!(expression)) {                                                     \
            fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, \
                    #expression);                                               \
            return 1;                                                           \
        }                                                                       \
    } while (0)

static void sim_put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static int test_protocol(void)
{
    static const char crc_vector[] = "123456789";
    uint8_t packet[DWP2_MAX_AUDIO_PACKET_BYTES];
    uint8_t control[128];
    uint8_t pcm[16];
    dwp2_audio_header header;
    dwp2_audio_header parsed_audio;
    dwp2_control_header control_header;
    dwp2_control_header parsed_control;
    dwp2_offer offer;
    dwp2_offer parsed_offer;
    dwp2_nack nack;
    const uint8_t *payload = NULL;
    size_t packet_size = 0u;
    size_t control_size = 0u;
    uint32_t i;

    CHECK(dwp2_crc32(crc_vector, 9u) == 0xcbf43926u);
    CHECK(dwp2_frames_per_packet(44100u, 2u) == 88u);
    CHECK(dwp2_frames_per_packet(48000u, 2u) == 96u);
    CHECK(dwp2_frames_per_packet(192000u, 2u) == 150u);
    CHECK(dwp2_frames_per_packet(384000u, 2u) == 150u);
    CHECK(dwp2_frames_per_packet(1000u, 2u) == 2u);
    CHECK(dwp2_frames_per_packet(192000u, 0u) == 0u);
    CHECK(dwp2_frames_per_packet(192000u, 301u) == 0u);

    for (i = 0u; i < 16u; ++i) {
        pcm[i] = (uint8_t)(i * 17u + 3u);
    }
    dwp2_audio_header_init(&header, 0x10203040u, 0x55667788u,
                           0x0102030405060708ull, 192000u, 2u, 2u,
                           0x1122334455667788ull, DWP2_FLAG_FORMAT_CHANGE);
    CHECK(dwp2_audio_pack(&header, pcm, packet, sizeof(packet),
                          &packet_size) == DWP2_OK);
    CHECK(packet_size == 64u);
    CHECK(packet[0] == 0x32u && packet[1] == 0x50u &&
          packet[2] == 0x57u && packet[3] == 0x44u);
    CHECK(packet[4] == 0x01u && packet[5] == 0x02u);
    CHECK(packet[6] == 1u && packet[7] == 1u);
    CHECK(packet[24] == 0x02u && packet[25] == 0x00u &&
          packet[26] == 0xeeu && packet[27] == 0x02u);
    CHECK(dwp2_audio_parse(packet, packet_size, &parsed_audio, &payload) ==
          DWP2_OK);
    CHECK(parsed_audio.stream_id == header.stream_id);
    CHECK(parsed_audio.seq == header.seq);
    CHECK(parsed_audio.sample_index == header.sample_index);
    CHECK(parsed_audio.sample_rate == 192000u && parsed_audio.channels == 2u);
    CHECK(parsed_audio.frames == 2u && parsed_audio.payload_bytes == 16u);
    CHECK(parsed_audio.sender_time_us == header.sender_time_us);
    CHECK(parsed_audio.flags == DWP2_FLAG_FORMAT_CHANGE);
    CHECK(payload != NULL && memcmp(payload, pcm, sizeof(pcm)) == 0);

    packet[48] ^= 0x80u;
    CHECK(dwp2_audio_parse(packet, packet_size, &parsed_audio, &payload) ==
          DWP2_ERR_CRC);
    packet[48] ^= 0x80u;
    CHECK(dwp2_audio_parse(packet, packet_size - 1u, &parsed_audio, &payload) ==
          DWP2_ERR_SIZE);
    packet[44] = 0x80u;
    CHECK(dwp2_audio_parse(packet, packet_size, &parsed_audio, &payload) ==
          DWP2_ERR_FLAGS);
    packet[44] = 0x00u;

    offer.sample_rate = 192000u;
    offer.channels = 2u;
    offer.bits = 32u;
    offer.frames_per_packet = 96u;
    CHECK(dwp2_offer_is_valid(&offer));
    CHECK(dwp2_control_pack_offer(0x10203040u, 0x8899aabbccddeeffull,
                                  &offer, control, sizeof(control),
                                  &control_size) == DWP2_OK);
    CHECK(control_size == DWP2_CONTROL_HEADER_BYTES + 16u);
    CHECK(DWP2_CONTROL_HEADER_BYTES == 28u);
    CHECK(dwp2_control_parse(control, control_size, &parsed_control, &payload) ==
          DWP2_OK);
    CHECK(parsed_control.type == DWP2_CONTROL_OFFER);
    CHECK(parsed_control.stream_id == offer.sample_rate * 0u + 0x10203040u);
    CHECK(parsed_control.nonce == 0x8899aabbccddeeffull);
    CHECK(dwp2_control_parse_offer(payload, parsed_control.payload_bytes,
                                   &parsed_offer) == DWP2_OK);
    CHECK(memcmp(&offer, &parsed_offer, sizeof(offer)) == 0);
    control[28] ^= 1u;
    CHECK(dwp2_control_parse(control, control_size, &parsed_control, &payload) ==
          DWP2_ERR_CRC);
    control[28] ^= 1u;

    CHECK(dwp2_control_pack_nack(7u, 9u, 11u, 15u, control, sizeof(control),
                                 &control_size) == DWP2_OK);
    dwp2_control_header_init(&control_header, DWP2_CONTROL_NACK, 7u, 9u, 8u);
    CHECK(dwp2_control_parse(control, control_size, &parsed_control, &payload) ==
          DWP2_OK);
    CHECK(parsed_control.magic == control_header.magic);
    CHECK(parsed_control.payload_bytes == control_header.payload_bytes);
    CHECK(dwp2_control_parse_nack(payload, parsed_control.payload_bytes, &nack) ==
          DWP2_OK);
    CHECK(nack.first_seq == 11u && nack.last_seq == 15u);

    dwp2_control_header_init(&control_header, DWP2_CONTROL_START, 7u, 10u, 0u);
    CHECK(dwp2_control_pack(&control_header, NULL, control, sizeof(control),
                            &control_size) == DWP2_OK);
    CHECK(control_size == DWP2_CONTROL_HEADER_BYTES);
    CHECK(dwp2_control_parse(control, control_size, &parsed_control, &payload) ==
          DWP2_OK);
    CHECK(parsed_control.type == DWP2_CONTROL_START &&
          parsed_control.payload_bytes == 0u);
    CHECK(DWP2_MEDIA_META_TITLE == 32 && DWP2_MEDIA_COVER_ACK == 42);

    puts("ok - protocol wire format, CRC32, OFFER/START/NACK");
    return 0;
}

typedef struct sim_packet {
    uint64_t order_key;
    size_t size;
    uint8_t data[DWP2_MAX_AUDIO_PACKET_BYTES];
} sim_packet;

typedef struct sim_nack_range {
    uint32_t first;
    uint32_t last;
} sim_nack_range;

typedef struct sim_segment {
    uint64_t first_frame;
    uint64_t end_frame;
    uint32_t rate;
    uint32_t channels;
} sim_segment;

typedef struct sim_context {
    dwp2_sender *sender;
    dwp2_receiver *receiver;
    dwp2_receiver_callbacks callbacks;
    sim_packet *packets;
    size_t packet_count;
    sim_nack_range *nacks;
    size_t nack_count;
    size_t nack_pos;
    uint8_t *expected;
    size_t expected_bytes;
    size_t received_bytes;
    uint64_t received_frames;
    uint32_t received_packets;
    sim_segment segments[SIM_MAX_SEGMENTS];
    size_t segment_count;
    uint64_t now_us;
    uint32_t dropped;
    uint32_t corrupted;
    uint32_t duplicated;
    uint32_t retransmitted;
    uint32_t format_events;
    uint32_t end_events;
    int failed;
} sim_context;

static int sim_packet_compare(const void *left, const void *right)
{
    const sim_packet *a = (const sim_packet *)left;
    const sim_packet *b = (const sim_packet *)right;
    if (a->order_key < b->order_key) {
        return -1;
    }
    if (a->order_key > b->order_key) {
        return 1;
    }
    return 0;
}

static void sim_original_packet(const uint8_t *packet, size_t size, void *user)
{
    sim_context *sim = (sim_context *)user;
    dwp2_audio_header header;
    sim_packet *copy;
    uint32_t delay;
    uint32_t duplicate;

    if (dwp2_audio_parse(packet, size, &header, NULL) != DWP2_OK) {
        sim->failed = 1;
        return;
    }
    if (header.seq % 17u == 3u) {
        sim->dropped += 1u;
        return;
    }
    if (sim->packet_count + 2u > SIM_MAX_PACKETS) {
        sim->failed = 1;
        return;
    }
    copy = &sim->packets[sim->packet_count++];
    copy->size = size;
    memcpy(copy->data, packet, size);
    delay = header.seq % 11u == 4u ? 7u : 0u;
    copy->order_key = ((uint64_t)header.seq + delay) * 2u;
    if (header.seq % 29u == 7u) {
        copy->data[DWP2_AUDIO_HEADER_BYTES] ^= 0x01u;
        sim->corrupted += 1u;
    } else if (header.seq % 13u == 2u) {
        duplicate = 1u;
        copy = &sim->packets[sim->packet_count++];
        copy->size = size;
        memcpy(copy->data, packet, size);
        copy->order_key = ((uint64_t)header.seq + delay) * 2u + duplicate;
        sim->duplicated += 1u;
    }
}

static void sim_output(const uint8_t *pcm, uint32_t bytes,
                       const dwp2_audio_header *header, void *user)
{
    sim_context *sim = (sim_context *)user;
    size_t i;
    sim_segment *segment = NULL;

    if (sim->failed) {
        return;
    }
    for (i = 0u; i < sim->segment_count; ++i) {
        if (sim->received_frames >= sim->segments[i].first_frame &&
            sim->received_frames < sim->segments[i].end_frame) {
            segment = &sim->segments[i];
            break;
        }
    }
    if (segment == NULL || header->sample_rate != segment->rate ||
        header->channels != segment->channels ||
        header->sample_index != sim->received_frames ||
        header->seq != sim->received_packets ||
        bytes != header->frames * header->channels * DWP2_SAMPLE_BYTES ||
        sim->received_bytes + bytes > sim->expected_bytes ||
        memcmp(pcm, sim->expected + sim->received_bytes, bytes) != 0) {
        sim->failed = 1;
        return;
    }
    sim->received_bytes += bytes;
    sim->received_frames += header->frames;
    sim->received_packets += 1u;
}

static void sim_on_nack(uint32_t first, uint32_t last, void *user)
{
    sim_context *sim = (sim_context *)user;
    if (sim->nack_count >= SIM_MAX_NACKS) {
        sim->failed = 1;
        return;
    }
    sim->nacks[sim->nack_count].first = first;
    sim->nacks[sim->nack_count].last = last;
    sim->nack_count += 1u;
}

static void sim_event(dwp2_receiver_event_type type,
                      dwp2_receiver_state state,
                      const dwp2_audio_header *header, void *user)
{
    sim_context *sim = (sim_context *)user;
    (void)state;
    (void)header;
    if (type == DWP2_EVENT_FORMAT_CHANGED) {
        sim->format_events += 1u;
    } else if (type == DWP2_EVENT_END) {
        sim->end_events += 1u;
    }
}

static void sim_deliver(sim_context *sim, const uint8_t *packet, size_t size)
{
    int status;
    if (sim->failed) {
        return;
    }
    status = dwp2_receiver_push(sim->receiver, packet, size, sim->now_us,
                                &sim->callbacks);
    if (status != DWP2_OK && status != DWP2_DUPLICATE &&
        status != DWP2_ERR_CRC) {
        sim->failed = 1;
    }
    sim->now_us += 500u;
}

static void sim_retransmitted_packet(const uint8_t *packet, size_t size,
                                     void *user)
{
    sim_context *sim = (sim_context *)user;
    dwp2_audio_header header;
    if (dwp2_audio_parse(packet, size, &header, NULL) != DWP2_OK ||
        (header.flags & DWP2_FLAG_RETRANSMISSION) == 0u) {
        sim->failed = 1;
        return;
    }
    sim->retransmitted += 1u;
    sim_deliver(sim, packet, size);
}

static uint32_t sim_sample(uint64_t frame, uint32_t channel)
{
    uint32_t x = (uint32_t)frame * 0x9e3779b1u;
    x ^= (uint32_t)(frame >> 32) * 0x85ebca6bu;
    x ^= (channel + 1u) * 0xc2b2ae35u;
    x ^= x >> 16;
    return x;
}

static int test_stream_impairments(void)
{
    static const uint32_t rates[] = {44100u, 48000u, 192000u};
    sim_context *sim = (sim_context *)calloc(1u, sizeof(*sim));
    dwp2_sender_config sender_config;
    dwp2_receiver_config receiver_config;
    dwp2_receiver_stats stats;
    size_t expected_offset = 0u;
    uint64_t total_frames = 0u;
    uint32_t segment_index;
    uint32_t rounds = 0u;
    int result = 1;

    CHECK(sim != NULL);
    sim->packets = (sim_packet *)calloc(SIM_MAX_PACKETS, sizeof(*sim->packets));
    sim->nacks = (sim_nack_range *)calloc(SIM_MAX_NACKS, sizeof(*sim->nacks));
    CHECK(sim->packets != NULL && sim->nacks != NULL);

    for (segment_index = 0u; segment_index < 3u; ++segment_index) {
        uint32_t frames = dwp2_frames_per_packet(rates[segment_index], 2u) *
                              70u +
                          segment_index + 1u;
        sim->segments[segment_index].first_frame = total_frames;
        total_frames += frames;
        sim->segments[segment_index].end_frame = total_frames;
        sim->segments[segment_index].rate = rates[segment_index];
        sim->segments[segment_index].channels = 2u;
    }
    sim->segment_count = 3u;
    sim->expected_bytes = (size_t)total_frames * 2u * DWP2_SAMPLE_BYTES;
    sim->expected = (uint8_t *)malloc(sim->expected_bytes);
    CHECK(sim->expected != NULL);
    {
        uint64_t frame;
        for (frame = 0u; frame < total_frames; ++frame) {
            sim_put_le32(sim->expected + expected_offset,
                         sim_sample(frame, 0u));
            sim_put_le32(sim->expected + expected_offset + 4u,
                         sim_sample(frame, 1u));
            expected_offset += 8u;
        }
    }

    memset(&sender_config, 0, sizeof(sender_config));
    sender_config.stream_id = 0xa5a55a5au;
    sender_config.sample_rate = rates[0];
    sender_config.channels = 2u;
    sim->sender = dwp2_sender_create(&sender_config);
    memset(&receiver_config, 0, sizeof(receiver_config));
    receiver_config.stream_id = sender_config.stream_id;
    sim->receiver = dwp2_receiver_create(&receiver_config);
    CHECK(sim->sender != NULL && sim->receiver != NULL);
    sim->callbacks.on_pcm = sim_output;
    sim->callbacks.on_nack = sim_on_nack;
    sim->callbacks.on_event = sim_event;
    sim->callbacks.user = sim;

    expected_offset = 0u;
    for (segment_index = 0u; segment_index < 3u; ++segment_index) {
        size_t frames = (size_t)(sim->segments[segment_index].end_frame -
                                 sim->segments[segment_index].first_frame);
        uint32_t flags = segment_index == 2u ? DWP2_FLAG_END : 0u;
        CHECK(dwp2_sender_set_format(sim->sender, rates[segment_index], 2u, 0u) ==
              DWP2_OK);
        CHECK(dwp2_sender_write_ex(sim->sender, sim->expected + expected_offset,
                                   frames, 1000000u + segment_index * 1000000u,
                                   flags, sim_original_packet, sim) == DWP2_OK);
        expected_offset += frames * 2u * DWP2_SAMPLE_BYTES;
    }
    CHECK(!sim->failed && sim->dropped != 0u && sim->corrupted != 0u &&
          sim->duplicated != 0u);

    qsort(sim->packets, sim->packet_count, sizeof(*sim->packets),
          sim_packet_compare);
    {
        size_t i;
        for (i = 0u; i < sim->packet_count; ++i) {
            sim_deliver(sim, sim->packets[i].data, sim->packets[i].size);
        }
    }
    while (!sim->failed && sim->received_bytes < sim->expected_bytes &&
           rounds++ < 10000u) {
        size_t emitted = 0u;
        if (sim->nack_pos < sim->nack_count) {
            sim_nack_range item = sim->nacks[sim->nack_pos++];
            CHECK(dwp2_sender_retransmit(sim->sender, item.first, item.last,
                                         sim_retransmitted_packet, sim,
                                         &emitted) == DWP2_OK);
        } else {
            sim->now_us += DWP2_DEFAULT_NACK_INTERVAL_US;
            CHECK(dwp2_receiver_poll(sim->receiver, sim->now_us,
                                     &sim->callbacks) == DWP2_OK);
        }
    }

    CHECK(!sim->failed);
    CHECK(sim->received_bytes == sim->expected_bytes);
    CHECK(sim->received_frames == total_frames);
    CHECK(sim->retransmitted != 0u);
    CHECK(sim->format_events == 2u);
    CHECK(sim->end_events == 1u);
    CHECK(dwp2_receiver_get_state(sim->receiver) == DWP2_RECEIVER_NORMAL);
    dwp2_receiver_get_stats(sim->receiver, &stats);
    CHECK(stats.crc_errors >= sim->corrupted);
    CHECK(stats.duplicates >= sim->duplicated);
    CHECK(stats.nacks_generated != 0u);
    CHECK(stats.frames_emitted == total_frames);
    printf("ok - loss/reorder/duplicate/CRC/NACK/format: %u drops, %u corrupt, "
           "%u duplicate, %u retransmitted, %llu bit-exact frames\n",
           sim->dropped, sim->corrupted, sim->duplicated, sim->retransmitted,
           (unsigned long long)sim->received_frames);
    result = 0;

    dwp2_sender_destroy(sim->sender);
    dwp2_receiver_destroy(sim->receiver);
    free(sim->expected);
    free(sim->nacks);
    free(sim->packets);
    free(sim);
    return result;
}

typedef struct ordered_output {
    uint32_t expected_seq;
    uint64_t expected_sample;
    uint32_t packets;
    uint32_t nacks;
    uint32_t timeout_events;
    uint32_t overflow_events;
} ordered_output;

static void ordered_pcm(const uint8_t *pcm, uint32_t bytes,
                        const dwp2_audio_header *header, void *user)
{
    ordered_output *out = (ordered_output *)user;
    uint32_t i;
    if (header->seq != out->expected_seq ||
        header->sample_index != out->expected_sample) {
        out->packets = 0xffffffffu;
        return;
    }
    for (i = 0u; i < bytes; ++i) {
        if (pcm[i] != (uint8_t)(header->seq * 31u + i)) {
            out->packets = 0xffffffffu;
            return;
        }
    }
    out->expected_seq += 1u;
    out->expected_sample += header->frames;
    out->packets += 1u;
}

static void ordered_nack(uint32_t first, uint32_t last, void *user)
{
    ordered_output *out = (ordered_output *)user;
    (void)first;
    (void)last;
    out->nacks += 1u;
}

static void ordered_event(dwp2_receiver_event_type type,
                          dwp2_receiver_state state,
                          const dwp2_audio_header *header, void *user)
{
    ordered_output *out = (ordered_output *)user;
    (void)state;
    (void)header;
    if (type == DWP2_EVENT_GAP_TIMEOUT) {
        out->timeout_events += 1u;
    } else if (type == DWP2_EVENT_WINDOW_OVERFLOW) {
        out->overflow_events += 1u;
    }
}

static void capture_packet(const uint8_t *packet, size_t size, void *user)
{
    sim_packet *capture = (sim_packet *)user;
    dwp2_audio_header header;
    size_t index;
    if (dwp2_audio_parse(packet, size, &header, NULL) != DWP2_OK) {
        capture->size = 0u;
        return;
    }
    index = header.seq & 4095u;
    capture[index].size = size;
    memcpy(capture[index].data, packet, size);
}

static int test_timeout_and_window(void)
{
    sim_packet *capture = (sim_packet *)calloc(4096u, sizeof(*capture));
    dwp2_sender_config sender_config;
    dwp2_receiver_config receiver_config;
    dwp2_sender *sender = NULL;
    dwp2_sender *far_sender = NULL;
    dwp2_receiver *receiver = NULL;
    dwp2_receiver_callbacks callbacks;
    dwp2_receiver_stats stats;
    ordered_output out;
    uint8_t pcm[64];
    uint32_t i;
    size_t emitted;

    CHECK(capture != NULL);
    memset(&out, 0, sizeof(out));
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.on_pcm = ordered_pcm;
    callbacks.on_nack = ordered_nack;
    callbacks.on_event = ordered_event;
    callbacks.user = &out;
    for (i = 0u; i < sizeof(pcm); ++i) {
        pcm[i] = (uint8_t)((i / 8u) * 31u + i % 8u);
    }

    memset(&sender_config, 0, sizeof(sender_config));
    sender_config.stream_id = 55u;
    sender_config.sample_rate = 48000u;
    sender_config.channels = 2u;
    sender_config.frames_per_packet = 1u;
    sender = dwp2_sender_create(&sender_config);
    CHECK(sender != NULL);
    CHECK(dwp2_sender_write(sender, pcm, 3u, 0u, capture_packet, capture) ==
          DWP2_OK);

    memset(&receiver_config, 0, sizeof(receiver_config));
    receiver_config.stream_id = 55u;
    receiver_config.target_buffer_us = 1000u;
    receiver_config.max_buffer_us = 5000u;
    receiver_config.nack_interval_us = 1000u;
    receiver = dwp2_receiver_create(&receiver_config);
    CHECK(receiver != NULL);
    CHECK(dwp2_receiver_push(receiver, capture[1].data, capture[1].size, 0u,
                             &callbacks) == DWP2_OK);
    CHECK(out.packets == 0u && out.nacks != 0u);
    CHECK(dwp2_receiver_poll(receiver, 5001u, &callbacks) == DWP2_OK);
    CHECK(dwp2_receiver_get_state(receiver) == DWP2_RECEIVER_RECOVERING);
    CHECK(out.timeout_events == 1u && out.packets == 0u);

    CHECK(dwp2_receiver_push(receiver, capture[0].data, capture[0].size, 5002u,
                             &callbacks) == DWP2_OK);
    CHECK(out.packets == 2u && out.expected_seq == 2u);
    CHECK(dwp2_receiver_get_state(receiver) == DWP2_RECEIVER_NORMAL);
    CHECK(dwp2_receiver_push(receiver, capture[0].data, capture[0].size, 5003u,
                             &callbacks) == DWP2_DUPLICATE);
    CHECK(out.packets == 2u);
    capture[2].data[DWP2_AUDIO_HEADER_BYTES] ^= 1u;
    CHECK(dwp2_receiver_push(receiver, capture[2].data, capture[2].size, 5004u,
                             &callbacks) == DWP2_ERR_CRC);
    CHECK(out.packets == 2u);
    capture[2].data[DWP2_AUDIO_HEADER_BYTES] ^= 1u;
    CHECK(dwp2_receiver_push(receiver, capture[2].data, capture[2].size, 5005u,
                             &callbacks) == DWP2_OK);
    CHECK(out.packets == 3u);

    CHECK(dwp2_receiver_reset(receiver, 0u, 0u) == DWP2_OK);
    memset(&out, 0, sizeof(out));
    CHECK(dwp2_receiver_push(receiver, capture[1].data, capture[1].size, 0u,
                             &callbacks) == DWP2_OK);
    sender_config.start_seq = 4096u;
    sender_config.start_sample_index = 2u;
    far_sender = dwp2_sender_create(&sender_config);
    CHECK(far_sender != NULL);
    CHECK(dwp2_sender_write(far_sender, pcm, 1u, 0u, capture_packet, capture) ==
          DWP2_OK);
    CHECK(dwp2_receiver_push(receiver, capture[0].data, capture[0].size, 1u,
                             &callbacks) == DWP2_ERR_STATE);
    /* capture[0] was overwritten by seq 4096 because both use slot zero. */
    CHECK(out.packets == 0u && out.overflow_events == 1u);
    CHECK(dwp2_receiver_get_state(receiver) == DWP2_RECEIVER_RECOVERING);
    dwp2_receiver_get_stats(receiver, &stats);
    CHECK(stats.window_overflows == 1u && stats.packets_emitted == 0u);

    puts("ok - gap timeout holds PCM; full window reports without discontinuity");
    dwp2_receiver_get_stats(receiver, &stats);
    (void)emitted;
    dwp2_sender_destroy(far_sender);
    dwp2_sender_destroy(sender);
    dwp2_receiver_destroy(receiver);
    free(capture);
    return 0;
}

static void discard_packet(const uint8_t *packet, size_t size, void *user)
{
    (void)packet;
    (void)size;
    (void)user;
}

static void check_retransmission(const uint8_t *packet, size_t size, void *user)
{
    int *valid = (int *)user;
    dwp2_audio_header header;
    if (dwp2_audio_parse(packet, size, &header, NULL) != DWP2_OK ||
        (header.flags & DWP2_FLAG_RETRANSMISSION) == 0u) {
        *valid = 0;
    }
}

static int test_retransmission_cache_bounds(void)
{
    dwp2_sender_config config;
    dwp2_sender *sender;
    uint8_t *pcm;
    size_t emitted = 0u;
    int valid = 1;

    memset(&config, 0, sizeof(config));
    config.stream_id = 99u;
    config.sample_rate = 2000u;
    config.channels = 2u;
    config.frames_per_packet = 1u;
    sender = dwp2_sender_create(&config);
    pcm = (uint8_t *)calloc(4097u, 8u);
    CHECK(sender != NULL && pcm != NULL);
    CHECK(dwp2_sender_write(sender, pcm, 4097u, 0u, discard_packet, NULL) ==
          DWP2_OK);
    CHECK(dwp2_sender_retransmit(sender, 0u, 0u, check_retransmission, &valid,
                                 &emitted) == DWP2_OK);
    CHECK(emitted == 0u);
    CHECK(dwp2_sender_retransmit(sender, 1u, 1u, check_retransmission, &valid,
                                 &emitted) == DWP2_OK);
    CHECK(emitted == 1u && valid);
    CHECK(dwp2_sender_retransmit(sender, 4096u, 4096u, check_retransmission,
                                 &valid, &emitted) == DWP2_OK);
    CHECK(emitted == 1u && valid);
    CHECK(dwp2_sender_retransmit(sender, 0u, 4096u, check_retransmission,
                                 &valid, &emitted) == DWP2_ERR_ARGUMENT);
    dwp2_sender_destroy(sender);
    free(pcm);
    puts("ok - 4096-packet retransmission cache is bounded and evicts safely");
    return 0;
}

int main(void)
{
    CHECK(test_protocol() == 0);
    CHECK(test_stream_impairments() == 0);
    CHECK(test_timeout_and_window() == 0);
    CHECK(test_retransmission_cache_bounds() == 0);
    puts("all DWP2 offline tests passed");
    return 0;
}
