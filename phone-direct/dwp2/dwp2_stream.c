#include "dwp2_stream.h"

#include <stdlib.h>
#include <string.h>

typedef struct dwp2_sender_slot {
    uint32_t seq;
    size_t packet_size;
    int valid;
} dwp2_sender_slot;

struct dwp2_sender {
    uint32_t stream_id;
    uint32_t sample_rate;
    uint32_t channels;
    uint32_t frames_per_packet;
    uint32_t next_seq;
    uint64_t next_sample_index;
    int format_change_pending;
    int ended;
    dwp2_sender_slot *slots;
    uint8_t *storage;
};

typedef struct dwp2_receiver_slot {
    dwp2_audio_header header;
    uint32_t payload_bytes;
    int valid;
} dwp2_receiver_slot;

struct dwp2_receiver {
    uint32_t stream_id;
    uint32_t next_seq;
    uint64_t next_sample_index;
    uint32_t target_buffer_us;
    uint32_t max_buffer_us;
    uint32_t nack_interval_us;

    dwp2_receiver_state state;
    int overflow_latched;
    int timeline_error;
    int ended;
    int has_format;
    uint32_t sample_rate;
    uint8_t channels;

    int has_highest;
    uint32_t highest_seq;
    uint32_t buffered_count;
    uint64_t buffered_frames;
    int gap_active;
    uint64_t gap_since_us;
    int gap_timed_out;
    int target_reported;
    int has_last_nack;
    uint64_t last_nack_us;

    dwp2_receiver_stats stats;
    dwp2_receiver_slot *slots;
    uint8_t *storage;
};

static void dwp2_stream_put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t dwp2_stream_get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static int dwp2_format_values_are_valid(uint32_t sample_rate,
                                        uint32_t channels,
                                        uint32_t frames_per_packet)
{
    dwp2_offer offer;
    offer.sample_rate = sample_rate;
    offer.channels = channels;
    offer.bits = 32u;
    offer.frames_per_packet = frames_per_packet;
    return dwp2_offer_is_valid(&offer);
}

dwp2_sender *dwp2_sender_create(const dwp2_sender_config *config)
{
    dwp2_sender *sender;
    uint32_t frames_per_packet;

    if (config == NULL) {
        return NULL;
    }
    frames_per_packet = config->frames_per_packet;
    if (frames_per_packet == 0u) {
        frames_per_packet = dwp2_frames_per_packet(config->sample_rate,
                                                   config->channels);
    }
    if (!dwp2_format_values_are_valid(config->sample_rate, config->channels,
                                      frames_per_packet)) {
        return NULL;
    }
    sender = (dwp2_sender *)calloc(1u, sizeof(*sender));
    if (sender == NULL) {
        return NULL;
    }
    sender->slots = (dwp2_sender_slot *)calloc(DWP2_REORDER_WINDOW,
                                               sizeof(*sender->slots));
    sender->storage = (uint8_t *)malloc((size_t)DWP2_REORDER_WINDOW *
                                        DWP2_MAX_AUDIO_PACKET_BYTES);
    if (sender->slots == NULL || sender->storage == NULL) {
        dwp2_sender_destroy(sender);
        return NULL;
    }
    sender->stream_id = config->stream_id;
    sender->sample_rate = config->sample_rate;
    sender->channels = config->channels;
    sender->frames_per_packet = frames_per_packet;
    sender->next_seq = config->start_seq;
    sender->next_sample_index = config->start_sample_index;
    sender->format_change_pending = 1;
    return sender;
}

void dwp2_sender_destroy(dwp2_sender *sender)
{
    if (sender != NULL) {
        free(sender->storage);
        free(sender->slots);
        free(sender);
    }
}

int dwp2_sender_set_format(dwp2_sender *sender,
                           uint32_t sample_rate,
                           uint32_t channels,
                           uint32_t frames_per_packet)
{
    if (sender == NULL) {
        return DWP2_ERR_ARGUMENT;
    }
    if (sender->ended) {
        return DWP2_ERR_STATE;
    }
    if (frames_per_packet == 0u) {
        frames_per_packet = dwp2_frames_per_packet(sample_rate, channels);
    }
    if (!dwp2_format_values_are_valid(sample_rate, channels,
                                      frames_per_packet)) {
        return DWP2_ERR_FORMAT;
    }
    if (sender->sample_rate != sample_rate || sender->channels != channels) {
        sender->format_change_pending = 1;
    }
    sender->sample_rate = sample_rate;
    sender->channels = channels;
    sender->frames_per_packet = frames_per_packet;
    return DWP2_OK;
}

int dwp2_sender_reset(dwp2_sender *sender,
                      uint32_t start_seq,
                      uint64_t start_sample_index)
{
    if (sender == NULL) {
        return DWP2_ERR_ARGUMENT;
    }
    memset(sender->slots, 0,
           (size_t)DWP2_REORDER_WINDOW * sizeof(*sender->slots));
    sender->next_seq = start_seq;
    sender->next_sample_index = start_sample_index;
    sender->format_change_pending = 1;
    sender->ended = 0;
    return DWP2_OK;
}

static uint64_t dwp2_sender_timestamp(uint64_t first_time_us,
                                      uint64_t frame_offset,
                                      uint32_t sample_rate)
{
    uint64_t whole_seconds = frame_offset / sample_rate;
    uint64_t remainder = frame_offset % sample_rate;
    return first_time_us + whole_seconds * 1000000u +
           remainder * 1000000u / sample_rate;
}

int dwp2_sender_write_ex(dwp2_sender *sender,
                         const uint8_t *pcm_le,
                         size_t frames,
                         uint64_t sender_time_us,
                         uint32_t flags,
                         dwp2_emit_packet_fn emit,
                         void *user)
{
    size_t done = 0u;
    size_t frame_bytes;

    if (sender == NULL || pcm_le == NULL || emit == NULL || frames == 0u ||
        (flags & ~DWP2_FLAG_END) != 0u) {
        return DWP2_ERR_ARGUMENT;
    }
    if (sender->ended) {
        return DWP2_ERR_STATE;
    }
    frame_bytes = (size_t)sender->channels * DWP2_SAMPLE_BYTES;
    if (frames > SIZE_MAX / frame_bytes ||
        frames > UINT64_MAX - sender->next_sample_index) {
        return DWP2_ERR_SIZE;
    }

    while (done < frames) {
        uint8_t packet[DWP2_MAX_AUDIO_PACKET_BYTES];
        dwp2_audio_header header;
        dwp2_sender_slot *slot;
        uint8_t *cached_packet;
        size_t packet_size = 0u;
        size_t remaining = frames - done;
        uint32_t chunk = remaining > sender->frames_per_packet
                             ? sender->frames_per_packet
                             : (uint32_t)remaining;
        uint32_t packet_flags = flags & DWP2_FLAG_END;
        int status;

        if (done + chunk != frames) {
            packet_flags &= ~DWP2_FLAG_END;
        }
        if (sender->format_change_pending) {
            packet_flags |= DWP2_FLAG_FORMAT_CHANGE;
        }
        dwp2_audio_header_init(&header, sender->stream_id, sender->next_seq,
                               sender->next_sample_index, sender->sample_rate,
                               (uint8_t)sender->channels, chunk,
                               dwp2_sender_timestamp(sender_time_us,
                                                     (uint64_t)done,
                                                     sender->sample_rate),
                               packet_flags);
        status = dwp2_audio_pack(&header, pcm_le + done * frame_bytes,
                                 packet, sizeof(packet), &packet_size);
        if (status != DWP2_OK) {
            return status;
        }

        slot = &sender->slots[sender->next_seq & (DWP2_REORDER_WINDOW - 1u)];
        cached_packet = sender->storage +
                        (size_t)(sender->next_seq & (DWP2_REORDER_WINDOW - 1u)) *
                            DWP2_MAX_AUDIO_PACKET_BYTES;
        memcpy(cached_packet, packet, packet_size);
        slot->seq = sender->next_seq;
        slot->packet_size = packet_size;
        slot->valid = 1;
        emit(packet, packet_size, user);

        sender->next_seq += 1u;
        sender->next_sample_index += chunk;
        sender->format_change_pending = 0;
        done += chunk;
    }
    if ((flags & DWP2_FLAG_END) != 0u) {
        sender->ended = 1;
    }
    return DWP2_OK;
}

int dwp2_sender_write(dwp2_sender *sender,
                      const uint8_t *pcm_le,
                      size_t frames,
                      uint64_t sender_time_us,
                      dwp2_emit_packet_fn emit,
                      void *user)
{
    return dwp2_sender_write_ex(sender, pcm_le, frames, sender_time_us, 0u,
                                emit, user);
}

int dwp2_sender_retransmit(dwp2_sender *sender,
                           uint32_t first_seq,
                           uint32_t last_seq,
                           dwp2_emit_packet_fn emit,
                           void *user,
                           size_t *packets_emitted)
{
    uint32_t distance;
    uint32_t i;
    size_t emitted = 0u;

    if (sender == NULL || emit == NULL) {
        return DWP2_ERR_ARGUMENT;
    }
    distance = last_seq - first_seq;
    if (distance >= DWP2_REORDER_WINDOW) {
        return DWP2_ERR_ARGUMENT;
    }
    for (i = 0u; i <= distance; ++i) {
        uint32_t seq = first_seq + i;
        uint32_t index = seq & (DWP2_REORDER_WINDOW - 1u);
        dwp2_sender_slot *slot = &sender->slots[index];
        const uint8_t *cached_packet;
        uint8_t packet[DWP2_MAX_AUDIO_PACKET_BYTES];
        uint32_t flags;

        if (!slot->valid || slot->seq != seq) {
            continue;
        }
        cached_packet = sender->storage +
                        (size_t)index * DWP2_MAX_AUDIO_PACKET_BYTES;
        memcpy(packet, cached_packet, slot->packet_size);
        flags = dwp2_stream_get_le32(packet + 44) | DWP2_FLAG_RETRANSMISSION;
        dwp2_stream_put_le32(packet + 44, flags);
        emit(packet, slot->packet_size, user);
        ++emitted;
    }
    if (packets_emitted != NULL) {
        *packets_emitted = emitted;
    }
    return DWP2_OK;
}

dwp2_receiver *dwp2_receiver_create(const dwp2_receiver_config *config)
{
    dwp2_receiver *receiver;

    if (config == NULL) {
        return NULL;
    }
    receiver = (dwp2_receiver *)calloc(1u, sizeof(*receiver));
    if (receiver == NULL) {
        return NULL;
    }
    receiver->target_buffer_us = config->target_buffer_us != 0u
                                     ? config->target_buffer_us
                                     : DWP2_DEFAULT_TARGET_BUFFER_US;
    receiver->max_buffer_us = config->max_buffer_us != 0u
                                  ? config->max_buffer_us
                                  : DWP2_DEFAULT_MAX_BUFFER_US;
    receiver->nack_interval_us = config->nack_interval_us != 0u
                                     ? config->nack_interval_us
                                     : DWP2_DEFAULT_NACK_INTERVAL_US;
    if (receiver->target_buffer_us > receiver->max_buffer_us) {
        free(receiver);
        return NULL;
    }
    receiver->slots = (dwp2_receiver_slot *)calloc(DWP2_REORDER_WINDOW,
                                                   sizeof(*receiver->slots));
    receiver->storage = (uint8_t *)malloc((size_t)DWP2_REORDER_WINDOW *
                                          DWP2_MAX_PAYLOAD_BYTES);
    if (receiver->slots == NULL || receiver->storage == NULL) {
        dwp2_receiver_destroy(receiver);
        return NULL;
    }
    receiver->stream_id = config->stream_id;
    if (dwp2_receiver_reset(receiver, config->start_seq,
                            config->start_sample_index) != DWP2_OK) {
        dwp2_receiver_destroy(receiver);
        return NULL;
    }
    return receiver;
}

void dwp2_receiver_destroy(dwp2_receiver *receiver)
{
    if (receiver != NULL) {
        free(receiver->storage);
        free(receiver->slots);
        free(receiver);
    }
}

int dwp2_receiver_reset(dwp2_receiver *receiver,
                        uint32_t start_seq,
                        uint64_t start_sample_index)
{
    if (receiver == NULL) {
        return DWP2_ERR_ARGUMENT;
    }
    memset(receiver->slots, 0,
           (size_t)DWP2_REORDER_WINDOW * sizeof(*receiver->slots));
    receiver->next_seq = start_seq;
    receiver->next_sample_index = start_sample_index;
    receiver->state = DWP2_RECEIVER_NORMAL;
    receiver->overflow_latched = 0;
    receiver->timeline_error = 0;
    receiver->ended = 0;
    receiver->has_format = 0;
    receiver->sample_rate = 0u;
    receiver->channels = 0u;
    receiver->has_highest = 0;
    receiver->highest_seq = 0u;
    receiver->buffered_count = 0u;
    receiver->buffered_frames = 0u;
    receiver->gap_active = 0;
    receiver->gap_since_us = 0u;
    receiver->gap_timed_out = 0;
    receiver->target_reported = 0;
    receiver->has_last_nack = 0;
    receiver->last_nack_us = 0u;
    memset(&receiver->stats, 0, sizeof(receiver->stats));
    return DWP2_OK;
}

dwp2_receiver_state dwp2_receiver_get_state(const dwp2_receiver *receiver)
{
    return receiver != NULL ? receiver->state : DWP2_RECEIVER_RECOVERING;
}

void dwp2_receiver_get_stats(const dwp2_receiver *receiver,
                             dwp2_receiver_stats *stats)
{
    if (receiver != NULL && stats != NULL) {
        *stats = receiver->stats;
        stats->current_buffered_packets = receiver->buffered_count;
        stats->current_buffered_frames = receiver->buffered_frames;
    }
}

static void dwp2_receiver_set_state(dwp2_receiver *receiver,
                                    dwp2_receiver_state state,
                                    const dwp2_receiver_callbacks *callbacks,
                                    const dwp2_audio_header *header)
{
    if (receiver->state != state) {
        receiver->state = state;
        if (callbacks != NULL && callbacks->on_event != NULL) {
            callbacks->on_event(DWP2_EVENT_STATE_CHANGED, state, header,
                                callbacks->user);
        }
    }
}

static void dwp2_receiver_event(dwp2_receiver *receiver,
                                dwp2_receiver_event_type type,
                                const dwp2_receiver_callbacks *callbacks,
                                const dwp2_audio_header *header)
{
    (void)receiver;
    if (callbacks != NULL && callbacks->on_event != NULL) {
        callbacks->on_event(type, receiver->state, header, callbacks->user);
    }
}

static int dwp2_receiver_seq_is_old(const dwp2_receiver *receiver, uint32_t seq)
{
    uint32_t distance = seq - receiver->next_seq;
    return distance >= 0x80000000u;
}

static uint8_t *dwp2_receiver_payload(dwp2_receiver *receiver, uint32_t seq)
{
    return receiver->storage +
           (size_t)(seq & (DWP2_REORDER_WINDOW - 1u)) *
               DWP2_MAX_PAYLOAD_BYTES;
}

static void dwp2_receiver_generate_nacks(dwp2_receiver *receiver,
                                         uint64_t now_us,
                                         const dwp2_receiver_callbacks *callbacks)
{
    uint32_t remaining;
    uint32_t cursor;

    if (!receiver->gap_active || !receiver->has_highest || callbacks == NULL ||
        callbacks->on_nack == NULL) {
        return;
    }
    remaining = receiver->highest_seq - receiver->next_seq + 1u;
    cursor = receiver->next_seq;
    while (remaining != 0u) {
        dwp2_receiver_slot *slot =
            &receiver->slots[cursor & (DWP2_REORDER_WINDOW - 1u)];
        if (!slot->valid) {
            uint32_t first = cursor;
            uint32_t last = cursor;
            remaining -= 1u;
            cursor += 1u;
            while (remaining != 0u) {
                slot = &receiver->slots[cursor & (DWP2_REORDER_WINDOW - 1u)];
                if (slot->valid) {
                    break;
                }
                last = cursor;
                remaining -= 1u;
                cursor += 1u;
            }
            callbacks->on_nack(first, last, callbacks->user);
            receiver->stats.nacks_generated += 1u;
        } else {
            remaining -= 1u;
            cursor += 1u;
        }
    }
    receiver->has_last_nack = 1;
    receiver->last_nack_us = now_us;
}

static void dwp2_receiver_check_buffer(dwp2_receiver *receiver,
                                       uint64_t now_us,
                                       const dwp2_receiver_callbacks *callbacks)
{
    if (!receiver->gap_active) {
        return;
    }
    if (!receiver->target_reported && receiver->has_format &&
        receiver->sample_rate != 0u) {
        uint64_t duration_us = receiver->buffered_frames * 1000000u /
                               receiver->sample_rate;
        if (duration_us > receiver->target_buffer_us) {
            receiver->target_reported = 1;
            dwp2_receiver_event(receiver, DWP2_EVENT_TARGET_EXCEEDED,
                                callbacks, NULL);
        }
    }
    if (!receiver->gap_timed_out && now_us >= receiver->gap_since_us &&
        now_us - receiver->gap_since_us > receiver->max_buffer_us) {
        receiver->gap_timed_out = 1;
        receiver->stats.gap_timeouts += 1u;
        dwp2_receiver_set_state(receiver, DWP2_RECEIVER_RECOVERING, callbacks,
                                NULL);
        dwp2_receiver_event(receiver, DWP2_EVENT_GAP_TIMEOUT, callbacks, NULL);
    }
    if (!receiver->has_last_nack ||
        (now_us >= receiver->last_nack_us &&
         now_us - receiver->last_nack_us >= receiver->nack_interval_us)) {
        dwp2_receiver_generate_nacks(receiver, now_us, callbacks);
    }
}

static int dwp2_receiver_drain(dwp2_receiver *receiver,
                               const dwp2_receiver_callbacks *callbacks)
{
    while (!receiver->ended) {
        uint32_t index = receiver->next_seq & (DWP2_REORDER_WINDOW - 1u);
        dwp2_receiver_slot *slot = &receiver->slots[index];
        dwp2_audio_header *header;
        int format_changed;

        if (!slot->valid) {
            break;
        }
        if (slot->header.seq != receiver->next_seq) {
            slot->valid = 0;
            receiver->buffered_count -= 1u;
            receiver->buffered_frames -= slot->header.frames;
            continue;
        }
        header = &slot->header;
        if (header->sample_index != receiver->next_sample_index) {
            receiver->timeline_error = 1;
            receiver->stats.timeline_errors += 1u;
            dwp2_receiver_set_state(receiver, DWP2_RECEIVER_RECOVERING,
                                    callbacks, header);
            dwp2_receiver_event(receiver, DWP2_EVENT_TIMELINE_ERROR, callbacks,
                                header);
            return DWP2_ERR_TIMELINE;
        }
        format_changed = receiver->has_format &&
                         (header->sample_rate != receiver->sample_rate ||
                          header->channels != receiver->channels);
        if (format_changed &&
            (header->flags & DWP2_FLAG_FORMAT_CHANGE) == 0u) {
            receiver->stats.format_errors += 1u;
            dwp2_receiver_set_state(receiver, DWP2_RECEIVER_RECOVERING,
                                    callbacks, header);
            return DWP2_ERR_FORMAT;
        }
        if (!receiver->has_format || format_changed) {
            receiver->has_format = 1;
            receiver->sample_rate = header->sample_rate;
            receiver->channels = header->channels;
            if (format_changed) {
                dwp2_receiver_event(receiver, DWP2_EVENT_FORMAT_CHANGED,
                                    callbacks, header);
            }
        }

        callbacks->on_pcm(dwp2_receiver_payload(receiver, receiver->next_seq),
                          slot->payload_bytes, header, callbacks->user);
        receiver->stats.packets_emitted += 1u;
        receiver->stats.frames_emitted += header->frames;
        receiver->next_sample_index += header->frames;
        receiver->next_seq += 1u;
        receiver->buffered_count -= 1u;
        receiver->buffered_frames -= header->frames;
        slot->valid = 0;

        if ((header->flags & DWP2_FLAG_END) != 0u) {
            receiver->ended = 1;
            dwp2_receiver_event(receiver, DWP2_EVENT_END, callbacks, header);
        }
    }

    if (receiver->buffered_count == 0u) {
        receiver->has_highest = 0;
        receiver->gap_active = 0;
        receiver->gap_timed_out = 0;
        receiver->target_reported = 0;
        receiver->has_last_nack = 0;
        if (!receiver->overflow_latched && !receiver->timeline_error) {
            dwp2_receiver_set_state(receiver, DWP2_RECEIVER_NORMAL, callbacks,
                                    NULL);
        }
    }
    return DWP2_OK;
}

int dwp2_receiver_push(dwp2_receiver *receiver,
                       const uint8_t *packet,
                       size_t packet_size,
                       uint64_t now_us,
                       const dwp2_receiver_callbacks *callbacks)
{
    dwp2_audio_header header;
    const uint8_t *payload = NULL;
    uint32_t distance;
    uint32_t index;
    dwp2_receiver_slot *slot;
    int status;

    if (receiver == NULL || callbacks == NULL || callbacks->on_pcm == NULL) {
        return DWP2_ERR_ARGUMENT;
    }
    status = dwp2_audio_parse(packet, packet_size, &header, &payload);
    if (status != DWP2_OK) {
        if (status == DWP2_ERR_CRC) {
            receiver->stats.crc_errors += 1u;
        }
        return status;
    }
    if (header.stream_id != receiver->stream_id) {
        return DWP2_ERR_STREAM;
    }
    if (dwp2_receiver_seq_is_old(receiver, header.seq)) {
        receiver->stats.duplicates += 1u;
        return DWP2_DUPLICATE;
    }
    if (receiver->ended) {
        return DWP2_ERR_STATE;
    }

    distance = header.seq - receiver->next_seq;
    if (distance >= DWP2_REORDER_WINDOW) {
        receiver->stats.window_overflows += 1u;
        receiver->overflow_latched = 1;
        dwp2_receiver_set_state(receiver, DWP2_RECEIVER_RECOVERING, callbacks,
                                &header);
        dwp2_receiver_event(receiver, DWP2_EVENT_WINDOW_OVERFLOW, callbacks,
                            &header);
        dwp2_receiver_generate_nacks(receiver, now_us, callbacks);
        return DWP2_ERR_STATE;
    }
    index = header.seq & (DWP2_REORDER_WINDOW - 1u);
    slot = &receiver->slots[index];
    if (slot->valid && slot->header.seq == header.seq) {
        receiver->stats.duplicates += 1u;
        return DWP2_DUPLICATE;
    }

    slot->header = header;
    slot->payload_bytes = header.payload_bytes;
    memcpy(dwp2_receiver_payload(receiver, header.seq), payload,
           header.payload_bytes);
    slot->valid = 1;
    receiver->buffered_count += 1u;
    receiver->buffered_frames += header.frames;
    receiver->stats.packets_accepted += 1u;
    receiver->stats.packets_buffered += 1u;

    if (!receiver->has_highest ||
        (header.seq != receiver->highest_seq &&
         header.seq - receiver->highest_seq < 0x80000000u)) {
        receiver->highest_seq = header.seq;
        receiver->has_highest = 1;
    }
    if (distance != 0u && !receiver->gap_active) {
        receiver->gap_active = 1;
        receiver->gap_since_us = now_us;
        receiver->gap_timed_out = 0;
        receiver->target_reported = 0;
        receiver->has_last_nack = 0;
    }

    status = dwp2_receiver_drain(receiver, callbacks);
    if (status != DWP2_OK) {
        return status;
    }
    dwp2_receiver_check_buffer(receiver, now_us, callbacks);
    return DWP2_OK;
}

int dwp2_receiver_poll(dwp2_receiver *receiver,
                       uint64_t now_us,
                       const dwp2_receiver_callbacks *callbacks)
{
    if (receiver == NULL) {
        return DWP2_ERR_ARGUMENT;
    }
    dwp2_receiver_check_buffer(receiver, now_us, callbacks);
    return DWP2_OK;
}
