#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <stdio.h>

#include "audio.h"
#include "runtime.h"
#include "xport.h"
#include "psx.h"
#include "psx_spu.h"
#include "common.h"
#include "audio_stream.h"
#include "resource_io.h"
#include "effects.h"
#include "race_audio.h"
#include "camera.h"
#include "session.h"
#include "menu.h"
#include "menu_assets.h"

static SpuMallocRecord spu_malloc_records[13];

static void close_device_callbacks(void);

static uint32 reset_state(void)
{
    uint32 index;
    FUNCTION_MARKER(0x8001E5A8, "SLUS_010.53");
    audio_bank_state.count = 0;
    audio_bank_state.slots = NULL;
    audio_voice_state.count = 0;
    audio_voice_state.voices = NULL;
    audio_voice_state.flushing = 0;
    audio_voice_state.pending_start = 0;
    audio_voice_state.pending_stop = 0;
    for (index = 0; index < 3; ++index)
    {
        audio_voice_state.streams[2 - index].active = 0;
    }
    audio_voice_state.default_level = 127;
    audio_voice_state.mono = 0;
    return audio_voices_reset_pool();
}

static void free_storage(void)
{
    AUDIO_VOICE *voices;
    uint8 **slots;
    FUNCTION_MARKER(0x8001E738, "SLUS_010.53");
    slots = audio_bank_state.slots;
    if (slots)
    {
        audio_banks_clear();
        free(slots);
        audio_bank_state.slots = NULL;
        audio_bank_state.count = 0;
    }
    voices = audio_voice_state.voices;
    if (voices)
    {
        free(voices);
        audio_voice_state.voices = NULL;
        audio_voice_state.count = 0;
    }
}

static uint32 alloc_storage(uint32 bank_count, uint32 voice_count)
{
    uint8 **slots;
    AUDIO_VOICE *voices;
    uint32 index;
    FUNCTION_MARKER(0x8001E614, "SLUS_010.53");
    audio_bank_state.count = bank_count;
    slots = calloc(bank_count, sizeof(*slots));
    audio_bank_state.slots = slots;
    if (!slots)
    {
        free_storage();
        return 0xFFFFFFFF;
    }
    voices = calloc(voice_count, sizeof(*voices));
    audio_voice_state.voices = voices;
    if (!voices)
    {
        free_storage();
        return 0xFFFFFFFF;
    }
    for (index = 0; ((sint32)index) < ((sint32)voice_count); ++index)
    {
        audio_voice_state.voices[index].channel = index;
    }
    audio_voice_state.count = voice_count;
    return 0;
}

uint32 audio_init(uint32 bank_count, uint32 voice_count)
{
    uint32 allocation_status;
    FUNCTION_MARKER(0x8001EC30, "SLUS_010.53");
    reset_state();
    allocation_status = alloc_storage(bank_count, voice_count);
    if (allocation_status)
        audio_close();
    return allocation_status;
}

uint32 audio_close(void)
{
    FUNCTION_MARKER(0x8001ECEC, "SLUS_010.53");
    audio_voices_stop_all();
    close_device_callbacks();
    free_storage();
    return 0;
}

static void init_common_spu(void)
{
    SpuCommonAttr attr = {0};
    FUNCTION_MARKER(0x8001E8C4, "SLUS_010.53");
    attr.mask = 0x3FC3;
    attr.mvol.left = 0x3FFF;
    attr.mvol.right = 0x3FFF;
    SpuSetCommonAttr(&attr);
}

void audio_init_spu(void)
{
    FUNCTION_MARKER(0x8001EBF0, "SLUS_010.53");
    _SpuInit(0);
    SpuStart();
    SpuInitMalloc(12, (char *)spu_malloc_records);
    init_common_spu();
}

void audio_reset_spu_voices(void)
{
    SpuVoiceAttr attr = {0};
    FUNCTION_MARKER(0x8001F080, "SLUS_010.53");
    attr.voice = 0x00FFFFFF;
    attr.mask = 0x93;
    attr.volume.left = 0;
    attr.volume.right = 0;
    attr.pitch = 0;
    attr.addr = 0x4096;
    SpuSetVoiceAttr(&attr);
    SpuSetKey(1, attr.voice);
}

uint32 audio_set_cd_volume(uint32 left, uint32 right)
{
    FUNCTION_MARKER(0x8001F054, "SLUS_010.53");
    if (!music_stream_owns_cd_mix())
        spu_set_cd_volume(((uint16)left), ((uint16)right));
    return 0;
}

uint32 audio_configure_reverb(uint32 enabled)
{
    FUNCTION_MARKER(0x8001EFE8, "SLUS_010.53");
    if (enabled)
    {
        SpuReverbAttr parameters;
        SpuReserveReverbWorkArea(1);
        SpuSetReverb(1);
        parameters.mask = 1;
        parameters.mode = 3;
        SpuSetReverbModeParam(&parameters);
        return SpuSetReverbVoice(1, 0x00ffffff);
    }
    SpuReserveReverbWorkArea(0);
    return SpuSetReverb(0);
}

static void close_device_callbacks(void)
{
    FUNCTION_MARKER(0x8004F2E8, "SLUS_010.53");
    if (spu_dma_event_state.initialized == 1)
    {
        spu_dma_event_state.initialized = 0;
        xport_bios_enter_critical();
        audio_device_callbacks.transfer = NULL;
        audio_device_callbacks.pending_transfer = NULL;
        audio_irq_set_callback(NULL);
        DMACallback(4, NULL);
        CloseEvent(spu_dma_event_state.event_handle);
        DisableEvent(spu_dma_event_state.event_handle);
        host_exit_critical();
    }
}

typedef struct AUDIO_BANK_HEADER
{
    uint32 format;
    uint8 entry_count, format_bytes[3];
    uint32 spu_address, payload_size;
} AUDIO_BANK_HEADER;

typedef struct AUDIO_BANK_GROUP
{
    uint8 entry_count, format_bytes[3];
} AUDIO_BANK_GROUP;

AUDIO_BANK_STATE audio_bank_state;

uint8 *audio_bank_find_entry(uint8 *bank, uint32 index)
{
    FUNCTION_MARKER(0x8001E86C, "SLUS_010.53");
    sint32 count = bank[offsetof(AUDIO_BANK_HEADER, entry_count)];
    uint32 offset;
    if (((sint32)index) < 0 || ((sint32)index) >= count)
        return 0;
    memcpy(&offset, bank + sizeof(AUDIO_BANK_HEADER) + index * sizeof(offset), sizeof(offset));
    return offset ? bank + offset : NULL;
}

static uint32 relocate_sample_addresses(uint8 *bank_data, uint32 spu_base)
{
    FUNCTION_MARKER(0x8001EAA4, "SLUS_010.53");
    uint32 group_idx = 0;
    uint32 group_offset;
    uint32 sample_idx;
    sint32 group_count;
    sint32 sample_count;
    uint32 sample_spu_address;
    uint8 *entry = bank_data + sizeof(AUDIO_BANK_HEADER), *group_data, *address_field;
    if (!bank_data[offsetof(AUDIO_BANK_HEADER, entry_count)])
        return 0;
    do
    {
        memcpy(&group_offset, entry, sizeof(group_offset));
        if (group_offset)
        {
            group_data = bank_data + group_offset;
            if (group_data[offsetof(AUDIO_BANK_GROUP, entry_count)])
            {
                sample_idx = 0;
                address_field = group_data + sizeof(AUDIO_BANK_GROUP) + offsetof(AUDIO_SAMPLE_DESC, address);
                do
                {
                    memcpy(&sample_spu_address, address_field, sizeof(sample_spu_address));
                    ++sample_idx;
                    sample_spu_address += spu_base;
                    memcpy(address_field, &sample_spu_address, sizeof(sample_spu_address));
                    sample_count = group_data[offsetof(AUDIO_BANK_GROUP, entry_count)];
                    address_field += sizeof(AUDIO_SAMPLE_DESC);
                } while (((sint32)sample_idx) < sample_count);
            }
        }
        group_count = bank_data[offsetof(AUDIO_BANK_HEADER, entry_count)];
        ++group_idx;
        entry += sizeof(group_offset);
    } while (((sint32)group_idx) < group_count);
    return 0;
}

uint32 audio_bank_load(uint8 *bank_data, uint8 *payload, uint32 payload_bytes, uint32 slot, AUDIO_TRANSFER_CALLBACK callback, uint32 token, uint32 mode)
{
    uint8 **table = audio_bank_state.slots;
    uint8 *existing;
    AUDIO_BANK_HEADER header;
    uint32 idx = slot;
    uint32 spu_base;
    sint32 limit;
    FUNCTION_MARKER(0x8001ED28, "SLUS_010.53");
    if ((sint32)slot < 0)
    {
        idx = 0;
        if ((sint32)audio_bank_state.count <= 0)
            return 0xffffffff;
        existing = *table;
        ++table;
        if (existing)
        {
            limit = audio_bank_state.count;
            do
            {
                ++idx;
                if (limit <= (sint32)idx)
                    return 0xffffffff;
                existing = *table;
                ++table;
            } while (existing);
        }
    }
    /* Count is an allocation capacity, not an inclusive slot limit */
    if ((sint32)idx < 0 || (sint32)idx >= (sint32)audio_bank_state.count)
        return 0xffffffff;
    if (audio_bank_state.slots[idx])
        return 0xfffffffe;
    XASSERT(bank_data != NULL);
    XASSERT(bank_data);

    memcpy(&header, bank_data, sizeof(header));
    spu_base = audio_transfer_upload(header.payload_size, payload, payload_bytes, callback, token, mode);
    if ((sint32)spu_base <= 0)
        return 0xfffffffd;
    memcpy(bank_data + offsetof(AUDIO_BANK_HEADER, spu_address), &spu_base, sizeof(spu_base));
    relocate_sample_addresses(bank_data, spu_base);
    table = audio_bank_state.slots;
    table[idx] = bank_data;
    return idx;
}

static void free_samples(uint32 bank_idx)
{
    uint8 *bank_header_bytes;
    uint32 spu_address;
    FUNCTION_MARKER(0x8001EA54, "SLUS_010.53");
    bank_header_bytes = audio_bank_state.slots[bank_idx];
    if (!bank_header_bytes)
        return;
    memcpy(&spu_address, bank_header_bytes + offsetof(AUDIO_BANK_HEADER, spu_address), sizeof(spu_address));
    SpuFree(spu_address);
    spu_address = 0xffffffff;
    memcpy(bank_header_bytes + offsetof(AUDIO_BANK_HEADER, spu_address), &spu_address, sizeof(spu_address));
}

void audio_bank_unload(uint32 idx)
{
    uint8 **table;
    FUNCTION_MARKER(0x8001EE28, "SLUS_010.53");
    if ((sint32)audio_bank_state.count > (sint32)idx && (sint32)idx >= 0)
    {
        table = audio_bank_state.slots;
        if (table)
        {
            free_samples(idx);
            table = audio_bank_state.slots;
            table[idx] = NULL;
        }
    }
}

uint32 audio_banks_clear(void)
{
    uint32 index = 0;
    uint32 count, result;
    FUNCTION_MARKER(0x8001E818, "SLUS_010.53");
    count = audio_bank_state.count;
    result = count;
    while (((sint32)index) < ((sint32)count))
    {
        audio_bank_unload(index);
        count = audio_bank_state.count;
        ++index;
        result = ((sint32)index) < ((sint32)count);
    }
    return result;
}

uint32 audio_bank_sample_pitch(sint32 bank_idx, uint32 sample_idx, uint32 variant_idx)
{
    uint8 *bank_bytes, *sample_group_bytes;
    uint16 pitch;
    FUNCTION_MARKER(0x8001F934, "SLUS_010.53");
    if (bank_idx < 0 || (sint32)audio_bank_state.count <= bank_idx)
        return 0;
    bank_bytes = audio_bank_state.slots[(uint32)bank_idx];
    if (!bank_bytes)
        return 0;
    sample_group_bytes = audio_bank_find_entry(bank_bytes, sample_idx);
    if (!sample_group_bytes)
        return 0;
    memcpy(&pitch, sample_group_bytes + 12 * variant_idx + sizeof(AUDIO_BANK_GROUP) + offsetof(AUDIO_SAMPLE_DESC, pitch), sizeof(pitch));
    return pitch;
}

AUDIO_DEVICE_CALLBACK_STATE audio_device_callbacks;

AUDIO_DEVICE_CALLBACK audio_transfer_set_callback(AUDIO_DEVICE_CALLBACK callback)
{
    AUDIO_DEVICE_CALLBACK previous;
    FUNCTION_MARKER(0x80051058, "SLUS_010.53");
    previous = audio_device_callbacks.transfer;
    if (callback != previous)
        audio_device_callbacks.transfer = callback;
    return previous;
}

void audio_music_interrupt(void)
{
    host_context_cur()->callback_active = (uint16)1;
    audio_stream_service();
    host_context_cur()->callback_active = (uint16)0;
}

AUDIO_IRQ_CALLBACK audio_irq_set_callback(AUDIO_IRQ_CALLBACK callback)
{
    AUDIO_IRQ_CALLBACK previous = audio_device_callbacks.irq;
    if (callback != previous)
        audio_device_callbacks.irq = callback;
    InterruptCallback(9, callback);
    return previous;
}

uint32 audio_spu_write(const void *source, uint32 byte_count)
{
    uint32 bytes = byte_count > 0x7EFF0 ? 0x7EFF0 : byte_count;
    AUDIO_DEVICE_CALLBACK callback = audio_device_callbacks.transfer;
    uint32 transfer_bytes = SpuWrite(source, bytes);
    uint32 failed = spu_transfer_failed();
    XASSERT(!failed && !audio_device_callbacks.pending_transfer);
    XASSERT(callback);
    audio_device_callbacks.pending_transfer = callback;
    psx_wait_bind_service(4, audio_spu_complete);
    psx_wait_signal_service(4);
    psx_sync_callbacks();
    return transfer_bytes;
}

void audio_spu_complete(void)
{
    AUDIO_DEVICE_CALLBACK callback;

    /* Dispatch actual audio IRQs queued by the native sample renderer */
    spu_dispatch_pending_irq();
    if (!psx_callbacks_allowed())
        return;
    callback = audio_device_callbacks.pending_transfer;
    if (!callback)
        return;
    uint32 failed = spu_transfer_failed();
    XASSERT(!failed);
    if (!SpuIsTransferCompleted(0))
        return;
    audio_device_callbacks.pending_transfer = NULL;
    (void)callback();
}

static uint32 cancel(void);
static uint32 audio_transfer_complete(void);
static uint32 audio_spu_write_bounded(const void *source, uint32 byte_count);

AUDIO_TRANSFER_STATE audio_transfer_state;

uint32 audio_transfer_init(void)
{
    FUNCTION_MARKER(0x8001E138, "SLUS_010.53");
    audio_transfer_state.saved_callback = audio_transfer_set_callback(audio_transfer_complete);
    uint32 mode = spu_native_transfer_state->requested_mode;
    mode = mode == 1 ? mode : 0;
    spu_native_transfer_state->normalized_mode = mode;
    audio_transfer_state.saved_mode = mode;
    SpuSetTransferMode(0);
    audio_transfer_state.read_idx = 0;
    audio_transfer_state.write_idx = 0;
    audio_transfer_state.busy = 0;
    audio_transfer_state.dispatching = 0;
    audio_transfer_state.enabled = 1;
    return 1;
}

void audio_transfer_close(void)
{
    FUNCTION_MARKER(0x8001E188, "SLUS_010.53");
    if (audio_transfer_state.enabled)
    {
        cancel();
        SpuSetTransferMode(audio_transfer_state.saved_mode);
        audio_transfer_set_callback(audio_transfer_state.saved_callback);
    }
    audio_transfer_state.busy = 0;
    audio_transfer_state.dispatching = 0;
    audio_transfer_state.enabled = 0;
}

static uint32 cancel(void)
{
    uint32 active;
    uint32 index;
    FUNCTION_MARKER(0x8001E1D0, "SLUS_010.53");
    active = audio_transfer_state.enabled;
    if (active)
    {
        index = audio_transfer_state.read_idx;
        audio_transfer_state.write_idx = index;
        uint32 busy = audio_transfer_state.busy;
        audio_transfer_state.entries[index].callback = NULL;
        return busy;
    }
    return active;
}

static uint32 audio_transfer_start(const AUDIO_TRANSFER_REQUEST *request)
{
    uint32 address;
    uint8 *payload;
    FUNCTION_MARKER(0x8001E418, "SLUS_010.53");
    address = request->spu_address;
    audio_transfer_state.busy = 1;
    SpuSetTransferStartAddr(address);
    uint32 failed = spu_transfer_failed();
    XASSERT(!failed);
    payload = request->payload;
    return audio_spu_write_bounded(payload, request->size);
}

uint32 audio_transfer_enqueue(const AUDIO_TRANSFER_REQUEST *request, uint32 locked)
{
    uint32 idx, transfer_bytes, consumer, next_idx;
    AUDIO_TRANSFER_REQUEST *entry;
    FUNCTION_MARKER(0x8001E22C, "SLUS_010.53");
    if (request->size < 16)
        return 1;
    if (locked)
        xport_bios_enter_critical();
    idx = audio_transfer_state.write_idx;
    entry = audio_transfer_state.entries + idx;
    entry->spu_address = request->spu_address;
    transfer_bytes = request->size;
    consumer = audio_transfer_state.read_idx;
    entry->size = transfer_bytes;
    entry->payload = request->payload;
    entry->callback = request->callback;
    entry->token = request->token;
    next_idx = idx + 1;
    audio_transfer_state.write_idx = next_idx;
    uint32 ring_not_wrapped = ((sint32)next_idx) < 8;
    if (!ring_not_wrapped)
        audio_transfer_state.write_idx = 0;
    if (idx == consumer)
    {
        uint32 started_bytes = audio_transfer_start(request);
        if (locked)
        {
            host_exit_critical();
            return 0;
        }
        return started_bytes;
    }
    if (locked)
    {
        host_exit_critical();
        return 0;
    }
    return ring_not_wrapped;
}

static uint32 audio_transfer_complete(void)
{
    uint32 dispatching = audio_transfer_state.dispatching;
    uint32 consumer;
    uint32 producer;
    AUDIO_TRANSFER_REQUEST request;

    FUNCTION_MARKER(0x8001E328, "SLUS_010.53");
    if (dispatching)
        return dispatching;
    consumer = audio_transfer_state.read_idx;
    producer = audio_transfer_state.write_idx;
    if (consumer == producer)
        return 0x800D0000;
    request = audio_transfer_state.entries[consumer];
    audio_transfer_state.dispatching = 1;
    if (request.callback)
        (void)request.callback(request.token);
    consumer = audio_transfer_state.read_idx + 1;
    audio_transfer_state.read_idx = consumer;
    if (((sint32)consumer) >= 8)
        audio_transfer_state.read_idx = 0;
    producer = audio_transfer_state.write_idx;
    consumer = audio_transfer_state.read_idx;
    if (producer == consumer)
    {
        audio_transfer_state.busy = 0;
        audio_transfer_state.dispatching = 0;
        return producer;
    }
    uint32 transfer_bytes = audio_transfer_start(audio_transfer_state.entries + consumer);
    audio_transfer_state.dispatching = 0;
    return transfer_bytes;
}

static uint32 audio_transfer_upload_done(void)
{
    FUNCTION_MARKER(0x8001E928, "SLUS_010.53");
    audio_transfer_state.upload_done = 1;
    return 1;
}

static uint32 complete_transfer_latch(uint32 unused)
{
    return audio_transfer_upload_done();
}

uint32 complete_transfer_stream(uint32 unused)
{
    return audio_stream_transfer_done();
}

uint32 audio_transfer_upload(uint32 size, uint8 *payload, uint32 payload_bytes, AUDIO_TRANSFER_CALLBACK callback, uint32 argument, uint32 mode)
{
    AUDIO_TRANSFER_REQUEST request;
    uint32 spu_address;
    uint32 polls_remaining = 0xfffff;
    sint32 prev_remaining;
    FUNCTION_MARKER(0x8001E938, "SLUS_010.53");
    spu_address = SpuMalloc(size);
    if (((sint32)spu_address) < 0)
        return 0xffffffff;
    XASSERT(size < 16u || (payload != NULL && payload_bytes >= 16u));
    XASSERT(!(size >= 16 && (!payload || payload_bytes < 16)));

    request.spu_address = spu_address;
    /* Keep the declared SPU reservation but never copy another file block */
    request.size = size < payload_bytes ? size : payload_bytes;
    request.payload = request.size < 16 ? NULL : payload;
    /* TODO Original callback-free paths leave the token unwritten; this draft uses argument */
    request.token = argument;
    if (callback)
    {
        request.callback = callback;
    }
    else if (mode)
    {
        request.callback = complete_transfer_latch;
        audio_transfer_state.upload_done = 0;
    }
    else
    {
        request.callback = NULL;
        audio_transfer_state.upload_done = 1;
    }
    audio_transfer_enqueue(&request, mode);
    if (callback || audio_transfer_state.upload_done)
        return spu_address;
    do
    {
        prev_remaining = polls_remaining;
        --polls_remaining;
        if (prev_remaining <= 0)
            return 0;
    } while (!audio_transfer_state.upload_done);
    return spu_address;
}

static uint32 audio_spu_write_bounded(const void *source, uint32 byte_count)
{
    uint32 size = byte_count;
    FUNCTION_MARKER(0x80050F28, "SLUS_010.53");
    if (size > 0x7EFF0)
        size = 0x7EFF0;
    audio_spu_write(source, size);
    return size;
}

AUDIO_VOICE_STATE audio_voice_state;

static uint32 merge_mask(volatile uint32 *target, uint32 mask)
{
    uint32 merged_mask = *target | mask;
    *target = merged_mask;
    return merged_mask;
}

static uint32 queue_start(uint32 mask)
{
    FUNCTION_MARKER(0x8001EB28, "SLUS_010.53");
    return merge_mask(&audio_voice_state.pending_start, mask);
}

static uint32 queue_stop(uint32 mask)
{
    FUNCTION_MARKER(0x8001EB44, "SLUS_010.53");
    return merge_mask(&audio_voice_state.pending_stop, mask);
}

static uint32 queue_stop_alt(uint32 flags)
{
    uint32 stop_mask;
    FUNCTION_MARKER(0x8001EB60, "SLUS_010.53");
    stop_mask = audio_voice_state.pending_stop | flags;
    audio_voice_state.pending_stop = stop_mask;
    return stop_mask;
}

uint32 audio_voices_set_mono(uint32 mono_enabled)
{
    FUNCTION_MARKER(0x8001EFDC, "SLUS_010.53");
    audio_voice_state.mono = mono_enabled;
    return 0x800D0000;
}

uint32 audio_voices_reset_pool(void)
{
    sint32 idx;
    FUNCTION_MARKER(0x8001FBD4, "SLUS_010.53");
    for (idx = 21; idx >= 0; --idx)
    {
        audio_voice_state.reserved[idx] = 0xffffffff;
    }
    for (idx = 23; idx >= 0; --idx)
    {
        audio_voice_state.free_slots[idx] = (uint32)idx;
    }
    for (idx = 24; idx >= 0; --idx)
    {
        audio_voice_state.active_slots[idx] = 0xffffffff;
    }
    audio_voice_state.free_top = 23;
    audio_voice_state.active_head = 0;
    audio_voice_state.active_tail = 0;
    return 0x800D6870;
}

static AUDIO_VOICE *alloc(uint32 reserved)
{
    FUNCTION_MARKER(0x8001F9C4, "SLUS_010.53");
    uint32 top = audio_voice_state.free_top, slot = 0xffffffff, next, sequence, i;
    AUDIO_VOICE *voice;
    volatile uint32 *entry;
    if (((sint32)top) >= 0)
    {
        entry = audio_voice_state.free_slots + top;
        slot = *entry;
        *entry = 0xffffffff;
        audio_voice_state.free_top = audio_voice_state.free_top - 1;
    }
    else
    {
        uint32 head = audio_voice_state.active_head, tail = audio_voice_state.active_tail;
        if (head != tail)
        {
            entry = audio_voice_state.active_slots + tail;
            slot = *entry;
            *entry = 0xffffffff;
            next = audio_voice_state.active_tail + 1;
            audio_voice_state.active_tail = next;
            audio_voice_state.active_tail = ((sint32)next) < 25 ? next : 0;
            queue_stop(1u << (slot & 31));
        }
    }
    if (slot == 0xffffffff)
        return NULL;
    voice = audio_voice_state.voices + slot;
    if (reserved)
    {
        for (i = 0; i < 22; ++i)
        {
            if (audio_voice_state.reserved[i] == 0xffffffff)
            {
                audio_voice_state.reserved[i] = slot;
                break;
            }
        }
    }
    else
    {
        next = audio_voice_state.active_head;
        audio_voice_state.active_slots[next] = slot;
        ++next;
        audio_voice_state.active_head = next;
        audio_voice_state.active_head = ((sint32)next) < 25 ? next : 0;
    }
    sequence = audio_voice_state.generation + 1 & 0x07ffffff;
    audio_voice_state.generation = sequence;
    if (!sequence)
    {
        sequence = 1;
        audio_voice_state.generation = 1;
    }
    voice->generation = sequence;
    voice->state = 1;
    return voice;
}

static uint32 audio_voice_release(AUDIO_VOICE *voice)
{
    FUNCTION_MARKER(0x8001FB58, "SLUS_010.53");
    uint32 slot = voice->channel, reservation_idx, head_idx, next_head_idx, next_head_in_range;
    voice->generation = 0;
    voice->state = 0;
    for (reservation_idx = 0; reservation_idx < 22; ++reservation_idx)
    {
        if (audio_voice_state.reserved[reservation_idx] == slot)
        {
            audio_voice_state.reserved[reservation_idx] = 0xffffffff;
            head_idx = audio_voice_state.active_head;
            next_head_idx = head_idx + 1;
            audio_voice_state.active_slots[head_idx] = slot;
            next_head_in_range = ((sint32)next_head_idx) < 25;
            audio_voice_state.active_head = next_head_idx;
            audio_voice_state.active_head = next_head_in_range ? next_head_idx : 0;
            return next_head_in_range;
        }
    }
    return 0;
}

static uint32 audio_voice_setup(AUDIO_VOICE *voice, uint32 pitch, uint32 left, uint32 right)
{
    FUNCTION_MARKER(0x8001EB7C, "SLUS_010.53");
    const uint8 *sample = voice->sample_data;
    AUDIO_VOICE_SETUP attr;
    attr.mask = 0x60093;
    attr.left = (uint16)left;
    attr.right = (uint16)right;
    attr.pitch = (uint16)pitch;
    attr.voices = 1u << (voice->channel & 31);
    AUDIO_SAMPLE_DESC desc;
    memcpy(&desc, sample, sizeof(desc));
    attr.address = desc.address;
    attr.adsr1 = desc.adsr1;
    attr.adsr2 = desc.adsr2;
    return spu_setup(voice->channel, &attr);
}

uint32 audio_voices_flush(void)
{
    FUNCTION_MARKER(0x8001EE94, "SLUS_010.53");
    uint32 mask, count;
    AUDIO_VOICE *voice;
    if (audio_voice_state.flushing)
        return 1;
    mask = audio_voice_state.pending_stop;
    audio_voice_state.flushing = 1;
    if (mask)
    {
        SpuSetKey(SPU_OFF, mask);
        audio_voice_state.pending_stop = 0;
    }
    if (audio_voice_state.pending_start)
    {
        count = audio_voice_state.count;
        voice = audio_voice_state.voices;
        while (count)
        {
            uint32 slot = voice->channel;
            if (1u << (slot & 31) & audio_voice_state.pending_start)
            {
                uint32 pitch = voice->pitch, left = voice->left, right = voice->right;
                audio_voice_setup(voice, pitch, left, right);
            }
            voice->state = 2;
            --count;
            ++voice;
        }
        mask = audio_voice_state.pending_start;
        if (mask)
        {
            SpuSetKey(SPU_ON, mask);
        }
    }
    audio_voice_state.pending_start = 0;
    audio_voice_state.flushing = 0;
    return 0x800D6870;
}

uint32 audio_bank_play(uint32 bank, uint32 sample, uint32 loop, uint32 reserved, const AUDIO_PLAY_PARAMS *parameters)
{
    uint32 negated_pan_gain;

    FUNCTION_MARKER(0x8001F174, "SLUS_010.53");
    uint32 left, right, channel, handle;
    uint8 *bank_data, *sample_record;
    AUDIO_VOICE *voice;
    if (((sint32)audio_bank_state.count) <= ((sint32)bank) || ((sint32)bank) < 0)
        return 0;
    bank_data = audio_bank_state.slots[bank];
    if (!bank_data)
        return 0;
    sample_record = audio_bank_find_entry(bank_data, sample);
    if (!sample_record)
        return 0;
    sample_record += 4; /* Nonzero third argument is a flag; original resets its index. */
    if (sample_record - bank_data & 3)
        return 0;
    if (audio_voice_state.mono)
    {
        left = parameters->volume * sample_record[0];
        right = left;
    }
    else
    {
        uint32 pan = parameters->pan, folded_pan = ((sint32)pan) < 129 ? pan : 256 - pan;
        uint32 sample_volume = parameters->volume * sample_record[0];
        uint32 pan_gain_product = (folded_pan - 64) * sample_volume, pan_gain = pan_gain_product >> 6 | ((pan_gain_product & 0x80000000) ? (~0u << 26) : 0);
        left = sample_volume - (pan_gain & (negated_pan_gain = 0 - pan_gain, (negated_pan_gain >> ((unsigned)31) | ((negated_pan_gain & 0x80000000) ? (~0u << 1) : 0)))) ^ (pan >> ((unsigned)31) | ((pan & 0x80000000) ? (~0u << 1) : 0));
        if (((sint32)pan) >= 129)
            left = 0 - left;
        right = sample_volume + (pan_gain & (pan_gain_product >> 31 | ((pan_gain_product & 0x80000000) ? (~0u << 1) : 0)));
    }
    voice = alloc(reserved);
    if (!voice)
        return 0;
    voice->sample_data = sample_record;
    if (parameters->pitch == 0xffffffff)
    {
        uint16 sample_pitch;
        memcpy(&sample_pitch, sample_record + offsetof(AUDIO_SAMPLE_DESC, pitch), sizeof(sample_pitch));
        voice->pitch = sample_pitch;
    }
    else
        voice->pitch = parameters->pitch;
    voice->left = left;
    voice->right = right;
    if (loop)
        SpuSetReverbVoice(0, 1u << (voice->channel & 31));
    channel = voice->channel;
    handle = (channel << 27) + (voice->generation & 0x07ffffff);
    queue_start(1u << (channel & 31));
    return handle;
}

uint32 audio_voice_stop(uint32 handle)
{
    FUNCTION_MARKER(0x8001F7EC, "SLUS_010.53");
    AUDIO_VOICE *voice;
    uint32 generation;
    if (!audio_voice_state.voices || handle >> 27 >= audio_voice_state.count || !(handle & 0x07FFFFFF))
        return 0;
    voice = audio_voice_state.voices + (handle >> 27);
    generation = voice->generation & 0x7ffffff;
    if (generation != (handle & 0x7ffffff))
        return generation;
    queue_stop(1u << (voice->channel & 31));
    audio_voice_release(voice);
    return SpuSetReverbVoice(1, 1u << (voice->channel & 31));
}

uint32 audio_stream_voice_stop(uint32 handle, uint32 release)
{
    FUNCTION_MARKER(0x8001F5D4, "SLUS_010.53");
    if (!audio_voice_state.voices || handle >> 27 >= audio_voice_state.count || !(handle & 0x07FFFFFF))
        return 0;

    uint32 i, mask = 1u << (handle >> 27);
    AUDIO_STREAM_VOICE *stream = audio_voice_state.streams;
    for (i = 0; i < 3; ++i, ++stream)
    {
        if (stream->handle == handle)
        {
            if (release)
            {
                AUDIO_VOICE_SETUP attr = {0};
                attr.voices = mask;
                attr.mask = 0x40000;
                attr.adsr2 = 0x1fc0;
                spu_setup(stream->handle >> 27, &attr);
            }
            audio_voice_stop(handle);
            SpuSetReverbVoice(1, 1u << (stream->handle >> 27));
            stream->active = 0;
            stream->handle = 0;
        }
    }
    return 0;
}

uint32 audio_voice_set_offset(sint32 offset, uint32 handle)
{
    AUDIO_VOICE *record;
    SpuVoiceAttr parameters = {0};
    const uint8 *sample;
    uint32 voice;
    uint32 address;

    FUNCTION_MARKER(0x8001F874, "SLUS_010.53");
    if (!audio_voice_state.voices || handle >> 27 >= audio_voice_state.count || !(handle & 0x07FFFFFF))
        return 1;
    record = audio_voice_state.voices + (handle >> 27);
    if ((record->generation & 0x07FFFFFF) != (handle & 0x07FFFFFF))
        return 1;
    sample = record->sample_data;
    voice = record->channel;
    memcpy(&address, sample + offsetof(AUDIO_SAMPLE_DESC, address), sizeof(address));
    parameters.voice = 1u << (voice & 31);
    parameters.mask = SPU_VOICE_LSAX;
    parameters.loop_addr = address + offset;
    voice = record->channel;
    parameters.voice = SPU_KEYCH(voice);
    SpuSetVoiceAttr(&parameters);
    return 0;
}

uint32 audio_voice_set_pitch_lfo(uint32 handle, uint32 enabled)
{
    FUNCTION_MARKER(0x8001F900, "SLUS_010.53");
    return spu_set_pitch_lfo_voice(enabled != 0, 1u << (handle >> 27 & 31));
}

uint32 audio_voices_stop_all(void)
{
    uint32 count;
    AUDIO_VOICE *record;
    uint32 mask = 0;
    FUNCTION_MARKER(0x8001F0D4, "SLUS_010.53");
    count = audio_voice_state.count;
    record = audio_voice_state.voices;
    while (count)
    {
        if (record->generation)
        {
            mask |= 1u << (record->channel & 31);
            audio_voice_release(record);
        }
        ++record;
        --count;
    }
    queue_stop_alt(mask);
    return audio_voices_flush();
}

uint32 audio_stream_voice_create(uint32 alternate, const AUDIO_PLAY_PARAMS *event, uint32 owner)
{
    FUNCTION_MARKER(0x8001F37C, "SLUS_010.53");
    AUDIO_VOICE *voice;
    uint32 handle = 0;
    uint32 left, right;
    if (audio_voice_state.mono)
        left = right = event->volume << 7;
    else
    {
        uint32 pan = event->pan;
        uint32 volume = event->volume << 7;
        sint32 scaled = ((((sint32)pan) < 129 ? pan : 256 - pan) - 64) * volume;
        uint32 quarter = scaled >> 6;
        left = volume - (quarter & ((sint32)(0 - quarter)) >> 31);
        left ^= ((sint32)pan) >> 31;
        if (((sint32)pan) >= 129)
            left = 0 - left;
        right = volume + (quarter & scaled >> 31);
    }
    voice = alloc(1);
    if (voice)
    {
        uint32 slot;
        AUDIO_STREAM_VOICE *stream;
        voice->sample_data = NULL;
        handle = (voice->channel << 27) + (voice->generation & 0x07FFFFFF);
        for (slot = 0; slot < 3; ++slot)
        {
            stream = audio_voice_state.streams + slot;
            if (!stream->active)
            {
                stream->active = 1;
                stream->handle = handle;
                stream->sample.address = owner;
                stream->sample.amplitude = 127;
                stream->sample.control = 127;
                stream->sample.adsr1 = alternate ? 0xB9FF : 0x98FF;
                stream->sample.adsr2 = 0x5FCE;
                voice->sample_data = (const uint8 *)&stream->sample;
                break;
            }
        }
        if (!voice->sample_data)
        {
            audio_voice_release(voice);
            return 0;
        }
        voice->pitch = event->pitch;
        voice->left = left;
        voice->right = right;
        SpuSetReverbVoice(0, 1u << (voice->channel & 31));
    }
    return handle;
}

uint32 audio_voices_start_handles(uint32 count, const uint32 *packets)
{
    uint32 mask = 0;
    FUNCTION_MARKER(0x8001F544, "SLUS_010.53");
    if (((sint32)count) > 0)
    {
        uint32 index;
        AUDIO_VOICE *table = audio_voice_state.voices;
        for (index = 0; ((sint32)index) < ((sint32)count); ++index)
        {
            uint32 packet = packets[index];
            uint32 slot = packet >> 27;
            if (table && slot < audio_voice_state.count && packet & 0x07FFFFFF && (table[slot].generation & 0x07FFFFFF) == (packet & 0x07FFFFFF))
                mask |= 1u << slot;
        }
    }
    return queue_start(mask);
}

uint32 audio_voice_update(uint32 handle, const AUDIO_PLAY_PARAMS *event)
{
    AUDIO_VOICE *record;
    AUDIO_SAMPLE_DESC desc;
    uint32 identity;
    uint32 channel;
    SpuVoiceAttr packet = {0};
    uint32 product;
    uint32 left;
    uint32 right;

    FUNCTION_MARKER(0x8001F6A4, "SLUS_010.53");
    if (!audio_voice_state.voices || handle >> 27 >= audio_voice_state.count || !(handle & 0x07FFFFFF))
        return 0;
    record = audio_voice_state.voices + (handle >> 27);
    identity = record->generation & 0x07FFFFFF;
    if (identity != (handle & 0x07FFFFFF))
        return identity;
    if (audio_voice_state.mono)
    {
        memcpy(&desc, record->sample_data, sizeof(desc));
        product = event->volume * desc.amplitude;
        left = right = product;
    }
    else
    {
        sint32 pan = event->pan;
        uint32 distance = pan < 129 ? (uint32)pan : 256 - (uint32)pan;
        sint32 scaled;
        uint32 quarter;

        memcpy(&desc, record->sample_data, sizeof(desc));
        product = event->volume * desc.amplitude;
        scaled = (distance - 64) * product;
        quarter = scaled >> 6;
        left = product - (quarter & ((sint32)(0 - quarter)) >> 31) ^ pan >> 31;
        if (pan >= 129)
            left = 0 - left;
        right = product + (quarter & scaled >> 31);
    }
    channel = record->channel;
    packet.mask = SPU_VOICE_VOLL | SPU_VOICE_VOLR | SPU_VOICE_PITCH;
    packet.volume.left = ((uint16)left);
    packet.volume.right = ((uint16)right);
    packet.voice = 1u << (channel & 31);
    packet.pitch = (uint16)event->pitch;
    channel = record->channel;
    packet.voice = SPU_KEYCH(channel);
    SpuSetVoiceAttr(&packet);
    return 0;
}

uint32 audio_voice_update_alt(uint32 handle, const AUDIO_PLAY_PARAMS *event)
{
    AUDIO_VOICE *record;
    AUDIO_SAMPLE_DESC desc;
    uint32 identity;
    uint32 channel;
    SpuVoiceAttr packet = {0};
    uint32 product;
    uint32 left;
    uint32 right;

    FUNCTION_MARKER(0x80019C54, "SLUS_010.53");
    if (!audio_voice_state.voices || handle >> 27 >= audio_voice_state.count || !(handle & 0x07FFFFFF))
        return 0;
    record = audio_voice_state.voices + (handle >> 27);
    identity = record->generation & 0x07FFFFFF;
    if (identity != (handle & 0x07FFFFFF))
        return identity;
    if (audio_voice_state.mono)
    {
        memcpy(&desc, record->sample_data, sizeof(desc));
        product = event->volume * desc.amplitude;
        left = right = product;
    }
    else
    {
        sint32 pan = event->pan;
        uint32 distance = pan < 129 ? (uint32)pan : 256 - (uint32)pan;
        sint32 scaled;
        uint32 quarter;

        memcpy(&desc, record->sample_data, sizeof(desc));
        product = event->volume * desc.amplitude;
        scaled = (distance - 64) * product;
        quarter = scaled >> 6;
        left = product - (quarter & ((sint32)(0 - quarter)) >> 31) ^ pan >> 31;
        if (pan >= 129)
            left = 0 - left;
        right = product + (quarter & scaled >> 31);
    }
    channel = record->channel;
    packet.mask = SPU_VOICE_VOLL | SPU_VOICE_VOLR | SPU_VOICE_PITCH;
    packet.volume.left = ((uint16)left);
    packet.volume.right = ((uint16)right);
    packet.voice = 1u << (channel & 31);
    packet.pitch = (uint16)event->pitch;
    channel = record->channel;
    packet.voice = SPU_KEYCH(channel);
    SpuSetVoiceAttr(&packet);
    return 0;
}

AUDIO_LEVEL_STATE audio_level_state;
const uint32 audio_level_scale[7] = {142, 105, 105, 227, 227, 171, 85};

void audio_levels_set(uint32 slot, sint32 requested_level)
{
    sint32 product;
    sint32 scaled;
    uint32 clipped;
    uint32 upper_difference;

    FUNCTION_MARKER(0x8007F20C, "RASHCDF.BIN");
    product = requested_level * audio_level_scale[slot];
    product = (product >> 4) * audio_level_scale[6];
    scaled = product >> 7;
    if (slot == 5 && scaled < 0)
        scaled = audio_level_state.level[5];
    upper_difference = 128 - (uint32)scaled;
    clipped = (~(scaled >> 31) & scaled) + ((sint32)upper_difference >> 31 & upper_difference);
    audio_level_state.level[slot] = clipped;
    audio_level_state.saved[slot] = clipped;
}

uint32 audio_levels_cycle(void)
{
    uint32 index = audio_level_state.cycle_step - 1;
    uint32 product;
    FUNCTION_MARKER(0x80018260, "SLUS_010.53");
    audio_level_state.cycle_step = index;
    if (((sint32)index) < 0)
    {
        index = 2;
        audio_level_state.cycle_step = index;
    }
    index = audio_level_state.cycle_step;
    product = (((sint32)(index << 3)) >> 1) * audio_level_scale[2];
    product = ((sint32)product) >> 4;
    audio_level_state.level[2] = product;
    return product;
}

uint32 audio_levels_suspend(uint32 enabled)
{
    AUDIO_PLAY_PARAMS packet;
    uint32 split_screen_voice, cue_voice;
    uint32 volume;
    uint32 saved_volume, saved_gain, saved_mix, saved_level, saved_music;
    FUNCTION_MARKER(0x80018C1C, "SLUS_010.53");
    volume = audio_level_state.level[3];
    packet.pan = 64;
    packet.volume = ((sint32)((volume << 7) - volume)) >> 7;
    if (enabled)
    {
        RACE_AUDIO_LISTENER *context;
        SESSION_STATE *state;
        uint32 state_tag;
        uint32 suspended = audio_level_state.suspended;
        if (suspended)
            return suspended;
        audio_set_cd_volume(0, 0);
        context = race_audio_spatial.listeners;
        state = cur_session;
        if (context)
        {
            context->steering_mode = 0;
            if (state->player_count == 2)
                context[1].steering_mode = 0;
        }
        audio_level_state.saved[0] = audio_level_state.level[0];
        saved_mix = audio_level_state.level[2];
        saved_level = audio_level_state.level[3];
        saved_music = audio_level_state.level[5];
        state_tag = cameras[0].effect_flags;
        audio_level_state.saved[2] = saved_mix;
        audio_level_state.saved[3] = saved_level;
        audio_level_state.saved[5] = saved_music;
        if (state_tag != 2)
            audio_level_state.saved[1] = audio_level_state.level[1];
        else
        {
            if (!(cur_session->race_mode & 1))
                audio_level_state.saved[1] = audio_level_state.level[1];
        }
        split_screen_voice = race_audio_slot_state.split_screen_voice;
        audio_level_state.level[0] = 0;
        audio_level_state.level[1] = 0;
        audio_level_state.level[2] = 0;
        packet.pitch = 0;
        if (split_screen_voice)
            audio_voice_update(split_screen_voice, &packet);
        cue_voice = race_audio_slot_state.cue.handle;
        if (cue_voice)
            audio_voice_update(cue_voice, &packet);
        audio_level_state.suspended = 1;
        return 1;
    }
    saved_volume = audio_level_state.saved[0];
    saved_gain = audio_level_state.saved[1];
    saved_mix = audio_level_state.saved[2];
    saved_level = audio_level_state.saved[3];
    saved_music = audio_level_state.saved[5];
    split_screen_voice = race_audio_slot_state.split_screen_voice;
    packet.pitch = 1486;
    audio_level_state.level[0] = saved_volume;
    audio_level_state.level[1] = saved_gain;
    audio_level_state.level[2] = saved_mix;
    audio_level_state.level[3] = saved_level;
    audio_level_state.level[5] = saved_music;
    if (split_screen_voice)
        audio_voice_update(split_screen_voice, &packet);
    cue_voice = race_audio_slot_state.cue.handle;
    if (cue_voice)
    {
        packet.pitch = 743;
        uint32 voice_update_status = audio_voice_update(cue_voice, &packet);
        audio_level_state.suspended = 0;
        return voice_update_status;
    }
    audio_level_state.suspended = 0;
    return 743;
}

AUDIO_PREFERENCES audio_preferences;

uint32 spu_setup(uint32 voice, const AUDIO_VOICE_SETUP *setup)
{
    SpuVoiceAttr attr;

    XASSERT(voice < SPU_VOICE_COUNT && (setup->mask == 0x60093 || setup->mask == 0x40000));
    memset(&attr, 0, sizeof(attr));
    attr.voice = SPU_KEYCH(voice);
    attr.mask = SPU_VOICE_ADSR_ADSR2;
    attr.adsr2 = setup->adsr2;
    if (setup->mask == 0x60093)
    {
        XASSERT(setup->address < SPU_RAM_SIZE);
        attr.mask |= SPU_VOICE_VOLL | SPU_VOICE_VOLR | SPU_VOICE_PITCH | SPU_VOICE_WDSA | SPU_VOICE_ADSR_ADSR1;
        attr.volume.left = setup->left;
        attr.volume.right = setup->right;
        attr.pitch = setup->pitch;
        attr.addr = setup->address;
        attr.adsr1 = setup->adsr1;
    }
    SpuSetVoiceAttr(&attr);
    return 0;
}

void spu_set_cd_volume(sint16 left, sint16 right)
{
    SsSetSerialVol(SS_SERIAL_A, left, right);
}

static void frontend_audio_transfer(uint32 unused_cache_idx, uint32 unused_kind, uint32 index);
static uint32 transfer_done(uint32 index);
static uint32 bank_uploaded(uint32 handle);

FRONTEND_AUDIO_STATE frontend_audio_state;
MENU_MUSIC_STATE menu_music_state;

uint32 frontend_audio_play_effect(uint32 event)
{
    FUNCTION_MARKER(0x8007EAC0, "RASHCDF.BIN");
    AUDIO_PLAY_PARAMS parameters;
    if (event >= 15)
        return 0;
    parameters.pitch = 0xffffffff;
    parameters.volume = audio_level_state.level[3];
    parameters.pan = 64;
    return audio_bank_play(frontend_audio_state.bank, event, 0, 0, &parameters);
}

void frontend_audio_preview(sint32 preview_category, sint32 volume_level)
{
    AUDIO_PLAY_PARAMS preview_params;
    sint32 scaled_volume;
    uint32 sample_idx = 0;
    uint32 reserved = 0;
    FUNCTION_MARKER(0x8007EB1C, "RASHCDF.BIN");
    switch (preview_category)
    {
        case 0:
            scaled_volume = volume_level * audio_level_scale[5];
            scaled_volume = (scaled_volume >> 4) * audio_level_scale[6];
            preview_params.pitch = 1486;
            preview_params.volume = scaled_volume >> 7;
            preview_params.pan = 0;
            audio_voice_update(frontend_audio_state.voices[0], &preview_params);
            preview_params.pan = 127;
            audio_voice_update(frontend_audio_state.voices[1], &preview_params);
            return;
        case 1:
            volume_level = (sint32)(volume_level * audio_level_scale[3]) >> 4;
            sample_idx = 5;
            break;
        case 2:
            volume_level = (sint32)(volume_level * audio_level_scale[0]) >> 4;
            sample_idx = 6;
            reserved = 1;
            break;
        case 3:
            volume_level = (sint32)(volume_level * audio_level_scale[1]) >> 4;
            sample_idx = 7;
            reserved = 1;
            break;
        case 4:
            volume_level = (sint32)(volume_level * audio_level_scale[2]) >> 4;
            sample_idx = 8;
            reserved = 1;
            break;
        case 5:
            volume_level = (sint32)(volume_level * audio_level_scale[4]) >> 4;
            sample_idx = 9;
            break;
        default:
            break;
    }
    scaled_volume = volume_level * audio_level_scale[6];
    preview_params.pan = 64;
    preview_params.volume = scaled_volume >> 7;
    preview_params.pitch = audio_bank_sample_pitch(frontend_audio_state.bank, sample_idx, 0);
    if (frontend_audio_state.effect_handle)
        audio_voice_update(frontend_audio_state.effect_handle, &preview_params);
    else
        frontend_audio_state.effect_handle = audio_bank_play(frontend_audio_state.bank, sample_idx, 0, reserved, &preview_params);
    if (!reserved)
        frontend_audio_state.effect_handle = 0;
}

void frontend_audio_preview_stop(void)
{
    FUNCTION_MARKER(0x8007ECFC, "RASHCDF.BIN");
    if (frontend_audio_state.effect_handle)
    {
        audio_voice_stop(frontend_audio_state.effect_handle);
        frontend_audio_state.effect_handle = 0;
    }
}

uint32 frontend_audio_play_toggle(uint32 enabled)
{
    AUDIO_PLAY_PARAMS parameters;
    FUNCTION_MARKER(0x8007ED34, "RASHCDF.BIN");
    parameters.pitch = 0xffffffff;
    parameters.volume = audio_level_state.level[3];
    if (enabled)
    {
        parameters.pan = 0;
        audio_bank_play(frontend_audio_state.bank, 11, 0, 0, &parameters);
        parameters.pan = 127;
        return audio_bank_play(frontend_audio_state.bank, 12, 0, 0, &parameters);
    }
    parameters.pan = 64;
    return audio_bank_play(frontend_audio_state.bank, 10, 0, 0, &parameters);
}

static uint32 read_chunk(void)
{
    FUNCTION_MARKER(0x8007EF64, "RASHCDF.BIN");
    READ_JOB job;
    uint32 offset, index;
    job.cache_idx = 0;
    job.handle = frontend_audio_state.album_file;
    job.offset = frontend_audio_state.offset;
    job.kind = 512;
    index = frontend_audio_state.requested;
    job.buffer = frontend_audio_state.buffers[index & 1];
    XASSERT(job.buffer);

    job.token = frontend_audio_state.requested;
    job.callback = frontend_audio_transfer;
    job.size = 0x4000;
    if (read_jobs_enqueue(&job) == 0xffffff9c)
    {
        read_jobs_wait(2);
        read_jobs_enqueue(&job);
    }
    offset = frontend_audio_state.offset + 0x4000;
    index = frontend_audio_state.requested;
    frontend_audio_state.offset = offset;
    frontend_audio_state.requested = index + 1;
    return offset;
}

static uint32 preload(uint32 track)
{
    FUNCTION_MARKER(0x8007EEB8, "RASHCDF.BIN");
    uint32 i, active;
    if (track >= 18)
        return 0;
    if (frontend_audio_state.track != track)
    {
        frontend_audio_state.requested = 0;
        frontend_audio_state.completed = 0;
        frontend_audio_stop(1);
        active = frontend_audio_state.loading;
        frontend_audio_state.offset = track * 458752;
        if (active)
            read_jobs_abort(2);
        frontend_audio_state.loading = 1;
        for (i = 0; i < 28; ++i)
        {
            read_chunk();
        }
    }
    frontend_audio_state.track = track;
    return 0x800a0000;
}

uint32 frontend_audio_play(uint32 track)
{
    FUNCTION_MARKER(0x8007EDE0, "RASHCDF.BIN");
    AUDIO_PLAY_PARAMS event;
    uint32 handle;
    if (track >= 18)
        return 0;
    if (frontend_audio_state.track != track)
    {
        preload(track);
    }
    if (frontend_audio_state.playing)
        return 0x800a0000;
    if (((sint32)frontend_audio_state.completed) < 12)
    {
        frontend_audio_state.start_pending = 1;
        return 1;
    }
    event.pitch = 1486;
    event.volume = audio_level_state.level[5];
    event.pan = 0;
    handle = audio_stream_voice_create(1, &event, 65456);
    frontend_audio_state.voices[0] = handle;
    event.pan = 127;
    handle = audio_stream_voice_create(1, &event, 294832);
    frontend_audio_state.voices[1] = handle;
    audio_voices_start_handles(2, frontend_audio_state.voices);
    frontend_audio_state.playing = 1;
    frontend_audio_state.start_pending = 0;
    return 1;
}

static void frontend_audio_transfer(uint32 unused_cache_idx, uint32 unused_kind, uint32 index)
{
    FUNCTION_MARKER(0x8007F028, "RASHCDF.BIN");
    AUDIO_TRANSFER_REQUEST request;
    request.spu_address = (index << 13) + 0xFFB0;
    request.size = 0x2000;
    request.payload = frontend_audio_state.buffers[index & 1];
    XASSERT(request.payload);

    request.callback = NULL;
    /* Original callback-free request leaves this unused token unwritten */
    request.token = 0;
    audio_transfer_enqueue(&request, 0);
    request.callback = transfer_done;
    request.token = index;
    request.spu_address += 0x38000;
    request.payload += 0x2000u;
    audio_transfer_enqueue(&request, 0);
}

static uint32 transfer_done(uint32 index)
{
    FUNCTION_MARKER(0x8007F0D0, "RASHCDF.BIN");
    uint32 completed = frontend_audio_state.completed;
    if (completed != index)
        return completed;
    completed = frontend_audio_state.completed;
    frontend_audio_state.completed = completed + 1;
    if (((sint32)frontend_audio_state.completed) >= 12 && frontend_audio_state.start_pending)
        frontend_audio_play(frontend_audio_state.track);
    if (((sint32)frontend_audio_state.completed) >= 28)
        frontend_audio_state.loading = 0;
    return 0x800A0000;
}

uint32 frontend_audio_init(void)
{
    READ_JOB record;
    HEAP_BLOCK *buffer_reservation;
    FUNCTION_MARKER(0x8007E824, "RASHCDF.BIN");
    XASSERT(!frontend_audio_state.buffers[0] && !frontend_audio_state.buffers[1] && !frontend_audio_state.bank_header);

    audio_reset_spu_voices();
    frontend_audio_state.buffer_reservations[0] = heap_alloc(0x4000, 0);
    XASSERT(frontend_audio_state.buffer_reservations[0]);

    frontend_audio_state.buffers[0] = malloc(0x4000);
    XASSERT(frontend_audio_state.buffers[0]);

    buffer_reservation = heap_alloc(0x4000, 0);
    frontend_audio_state.buffer_reservations[1] = buffer_reservation;
    XASSERT(buffer_reservation);

    frontend_audio_state.buffers[1] = malloc(0x4000);
    XASSERT(frontend_audio_state.buffers[1]);

    uint32 bank_file = data_file_open_device("DATA\\FrontEnd.VUK", data_file_service.default_device);
    frontend_audio_state.bank_file = bank_file;
    frontend_audio_state.header_reservation = heap_alloc(316, 0);
    XASSERT(frontend_audio_state.header_reservation);

    frontend_audio_state.bank_header = malloc(316);
    XASSERT(frontend_audio_state.bank_header);

    frontend_audio_state.bank = UINT32_MAX;
    record.kind = 512;
    record.callback = read_job_complete_music;
    record.offset = 0;
    record.cache_idx = 0;
    record.token = 0;
    record.size = 61660;
    record.handle = frontend_audio_state.bank_file;
    XASSERT(resource_decoder.workspace);

    record.buffer = resource_decoder.workspace;
    if (read_jobs_enqueue(&record) == 0xFFFFFF9C)
    {
        read_jobs_wait(2);
        read_jobs_enqueue(&record);
    }
    uint32 album_file = data_file_open_device("DATA\\FEAlbum.alb", data_file_service.default_device);
    frontend_audio_state.album_file = album_file;
    frontend_audio_state.track = UINT32_MAX;
    audio_configure_reverb(0);
    frontend_audio_state.effect_handle = 0;
    audio_levels_suspend(0);
    frontend_audio_state.loading = 0;
    return 0x800A0000;
}

uint32 frontend_audio_bank_read_done(void)
{
    uint8 *destination, *source;
    FUNCTION_MARKER(0x8007E958, "RASHCDF.BIN");
    destination = frontend_audio_state.bank_header;
    source = (uint8 *)resource_decoder.workspace;
    XASSERT(destination && source);

    memory_copy_words(destination, source, 316);
    destination = frontend_audio_state.bank_header;
    source = (uint8 *)resource_decoder.workspace;
    XASSERT(destination && source);

    audio_bank_load(destination, source + 316, 61344, UINT32_MAX, bank_uploaded, 0, 0);
    data_file_close_handle(frontend_audio_state.bank_file);
    frontend_audio_state.bank_file = UINT32_MAX;
    return UINT32_MAX;
}

static uint32 bank_uploaded(uint32 handle)
{
    FUNCTION_MARKER(0x8007E9D0, "RASHCDF.BIN");
    frontend_audio_state.bank = handle;
    return 0x800A0000;
}

uint32 frontend_audio_stop(uint32 reset)
{
    FUNCTION_MARKER(0x8007F158, "RASHCDF.BIN");
    uint32 restore, release;
    if (frontend_audio_state.start_pending)
        frontend_audio_state.start_pending = 0;
    if (frontend_audio_state.playing)
    {
        release = menu_selection_state.cur_id == 47;
        audio_stream_voice_stop(frontend_audio_state.voices[0], release);
        audio_stream_voice_stop(frontend_audio_state.voices[1], release);
    }
    restore = frontend_audio_state.restore_volume;
    frontend_audio_state.playing = 0;
    if (restore)
    {
        frontend_audio_state.restore_volume = 0;
        audio_level_state.level[5] = audio_level_state.saved[5];
    }
    if (reset)
        frontend_audio_state.track = 0xffffffff;
    return 0xffffffff;
}

uint32 frontend_audio_close(void)
{
    uint8 *stream_buffer;
    uint8 *bank_header;
    uint32 bank_id, album_handle, bank_handle;
    FUNCTION_MARKER(0x8007E9DC, "RASHCDF.BIN");
    uint8 *header_snapshot = frontend_audio_state.bank_header;
    uint8 *buffers[2] = {frontend_audio_state.buffers[0], frontend_audio_state.buffers[1]};
    XASSERT(read_job_state.count <= 49u && read_job_state.read_idx < 50u);

    if (read_job_state.busy && read_job_state.active)
    {
        const READ_JOB *job = read_job_state.active;
        uint32 borrowed = buffers[0] && job->buffer == buffers[0] || buffers[1] && job->buffer == buffers[1] || header_snapshot && job->callback == read_job_complete_music;
        XASSERT(!borrowed);
    }
    for (uint32 idx = 0; idx < read_job_state.count; ++idx)
    {
        const READ_JOB *job = read_job_state.jobs + (read_job_state.read_idx + idx) % 50;
        uint32 borrowed = buffers[0] && job->buffer == buffers[0] || buffers[1] && job->buffer == buffers[1] || header_snapshot && job->callback == read_job_complete_music;
        XASSERT(!borrowed);
    }
    uint32 read_idx = audio_transfer_state.read_idx, write_idx = audio_transfer_state.write_idx;
    XASSERT(read_idx < 8u && write_idx < 8u);

    uint32 count = write_idx - read_idx & 7;
    /* The started request has already copied its source into SPU RAM */
    uint32 pending_begin = audio_transfer_state.busy && count ? 1 : 0;
    for (uint32 idx = pending_begin; idx < count; ++idx)
    {
        uintptr payload = (uintptr)audio_transfer_state.entries[read_idx + idx & 7].payload;
        for (uint32 buffer_idx = 0; buffer_idx < 2; ++buffer_idx)
        {
            uintptr buffer_base = (uintptr)buffers[buffer_idx];
            uint32 borrowed = buffer_base && payload >= buffer_base && payload - buffer_base < 0x4000u;
            XASSERT(!borrowed);
        }
    }
    stream_buffer = frontend_audio_state.buffers[0];
    if (stream_buffer)
    {
        heap_release(frontend_audio_state.buffer_reservations[0]);
        heap_release(frontend_audio_state.buffer_reservations[1]);
        free(stream_buffer);
        free(frontend_audio_state.buffers[1]);
        frontend_audio_state.buffer_reservations[0] = 0;
        frontend_audio_state.buffer_reservations[1] = 0;
        frontend_audio_state.buffers[0] = NULL;
        frontend_audio_state.buffers[1] = NULL;
    }
    bank_id = frontend_audio_state.bank;
    if (((sint32)bank_id) >= 0)
    {
        audio_bank_unload(bank_id);
        frontend_audio_state.bank = UINT32_MAX;
    }
    bank_header = frontend_audio_state.bank_header;
    if (bank_header)
    {
        for (uint32 idx = 0; idx < audio_bank_state.count; ++idx)
        {
            XASSERT(audio_bank_state.slots && audio_bank_state.slots[idx] != bank_header);
        }
        heap_release(frontend_audio_state.header_reservation);
        free(bank_header);
        frontend_audio_state.header_reservation = 0;
        frontend_audio_state.bank_header = NULL;
    }
    album_handle = frontend_audio_state.album_file;
    if (((sint32)album_handle) >= 0)
    {
        data_file_close_handle(album_handle);
        frontend_audio_state.album_file = UINT32_MAX;
    }
    bank_handle = frontend_audio_state.bank_file;
    if (((sint32)bank_handle) >= 0)
    {
        data_file_close_handle(bank_handle);
        frontend_audio_state.bank_file = UINT32_MAX;
    }
    frontend_audio_state.track = UINT32_MAX;
    return UINT32_MAX;
}
