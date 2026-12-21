#include <string.h>

#include "xport.h"
#include "audio.h"
#include "session.h"
#include "audio_stream.h"
#include "common.h"
#include "psx.h"
#include "psx_spu.h"
#include "resource_io.h"
#include "resource_stream.h"
#include "runtime.h"
#include "environment.h"
#include "road_route.h"
#include "camera.h"
#include "effects.h"
#include "scene_resources.h"

static uint32 alloc(void);
static uint32 reset_playback(void);
static void set_channel_payload(uint8 *payload, uint32 channel_idx);
static uint32 audio_stream_transfer(void);
static uint32 mark_block(uint8 *pointer, uint32 mode);
static uint32 stop_if_active(void);
static uint32 audio_stream_free(void);
static uint32 audio_stream_start(void);
static uint32 audio_stream_stop(void);
static uint32 enable_irq(void);
static uint32 disable_irq(void);

AUDIO_STREAM_STATE audio_stream_state;

#ifdef AP_WEB
static struct
{
    uint32 initialized, playing, owns_ready_callback;
    CdlCB saved_ready_callback;
} music_file;

static void music_file_close(void)
{
    if (!music_file.initialized)
        return;
    CdControl(CdlStop, NULL, NULL);
    if (music_file.owns_ready_callback)
        CdReadyCallback(music_file.saved_ready_callback);
    memset(&music_file, 0, sizeof(music_file));
    resource_stream_state.playback.mode = 0;
}
#endif

static uint32 set_irq_addr(uint32 address);

void audio_stream_reset_state(void)
{
#ifdef AP_WEB
    music_file_close();
#endif
    audio_stream_state = (AUDIO_STREAM_STATE){0};
}

uint32 audio_stream_init(uint32 frequency, uint32 block_size, uint32 block_count, AUDIO_STREAM_EVENT callback)
{
    FUNCTION_MARKER(0x80020BECu, "SLUS_010.53");
    uint32 allocation_status, channel_count, channel_idx;
    AUDIO_STREAM_CHANNEL *channel;
    uint64 pitch_product;
    audio_stream_state.control = (AUDIO_STREAM_CONTROL){0};
    for (channel_idx = 0; channel_idx != 2; ++channel_idx)
    {
        audio_stream_state.channels[channel_idx] = (AUDIO_STREAM_CHANNEL){0};
    }
    audio_transfer_state.saved_mode = 0;
    audio_transfer_state.saved_callback = 0;
    pitch_product = (frequency << 12) * UINT64_C(0xBE37C63B);
    audio_stream_state.control.channel_count = 2;
    audio_stream_state.control.service_busy = 0;
    audio_stream_state.control.irq_delay = 350;
    audio_stream_state.control.block_size = block_size;
    audio_stream_state.control.block_count = block_count;
    audio_stream_state.event = callback;
    audio_stream_state.control.pitch = (uint32)(pitch_product >> 47);
    allocation_status = alloc();
    reset_playback();
    channel_count = audio_stream_state.control.channel_count;
    channel_idx = 0;
    channel = audio_stream_state.channels;
    if (channel_count)
        do
        {
            channel->payload = 0;
            channel_count = audio_stream_state.control.channel_count;
            ++channel_idx;
            ++channel;
        } while (channel_idx < channel_count);
    return allocation_status;
}

static uint32 alloc(void)
{
    FUNCTION_MARKER(0x800210C4, "SLUS_010.53");
    uint32 channel_count = audio_stream_state.control.channel_count, channel_idx = 0;
    AUDIO_STREAM_CHANNEL *channel = audio_stream_state.channels;
    uint32 block_bytes, blocks_per_channel, spu_address;
    if (channel_count)
        do
        {
            block_bytes = audio_stream_state.control.block_size;
            blocks_per_channel = audio_stream_state.control.block_count;
            spu_address = SpuMalloc(block_bytes * blocks_per_channel);
            ++channel_idx;
            if (((sint32)spu_address) < 0)
            {
                (void)DEBUG_PRINTF("Failed to Alloc SPU Bufs\n");
                return spu_address;
            }
            channel->spu_base = spu_address;
            channel_count = audio_stream_state.control.channel_count;
            ++channel;
        } while (channel_idx < channel_count);
    return 0;
}

static uint32 reset_playback(void)
{
    FUNCTION_MARKER(0x800211F4, "SLUS_010.53");
    uint32 block_bytes = audio_stream_state.control.block_size, channel_count, blocks_per_channel, music_level;
    uint32 channel_idx = 0, more_channels = 1;
    AUDIO_STREAM_CHANNEL *channel = audio_stream_state.channels;
    audio_stream_state.control.active = 0;
    channel_count = audio_stream_state.control.channel_count;
    blocks_per_channel = audio_stream_state.control.block_count;
    audio_stream_state.control.muted = 1;
    audio_stream_state.control.start_ready = 0;
    audio_stream_state.control.rearm_after_transfer = 0;
    audio_stream_state.control.unmute_blocked = 0;
    audio_stream_state.control.transfer_idx = 0;
    audio_stream_state.control.write_pos = 0;
    audio_stream_state.control.play_pos = 0;
    audio_stream_state.control.play_period = 1;
    audio_stream_state.control.play_progress = 0;
    audio_stream_state.control.ready = 1;
    audio_stream_state.control.free_blocks = blocks_per_channel;
    audio_stream_state.control.play_step = block_bytes;
    if (channel_count)
        do
        {
            channel->voice = 0;
            music_level = audio_level_state.level[5];
            channel->volume = music_level;
            channel->pan = (channel_idx & 1) ? 127 : 0;
            channel_count = audio_stream_state.control.channel_count;
            ++channel_idx;
            more_channels = channel_idx < channel_count;
            ++channel;
        } while (more_channels);
    return more_channels;
}

uint32 audio_stream_can_submit(void)
{
    FUNCTION_MARKER(0x80020F50, "SLUS_010.53");
    if (audio_stream_state.channels[0].payload)
        return 0;
    return audio_stream_state.channels[1].payload == 0;
}

void audio_stream_submit_stereo(uint8 *payload)
{
    FUNCTION_MARKER(0x80024AA0, "SLUS_010.53");
    if (audio_stream_can_submit())
    {
        set_channel_payload(payload, 0);
        set_channel_payload(payload + 0x2000, 1);
    }
}

static void set_channel_payload(uint8 *payload, uint32 channel_idx)
{
    FUNCTION_MARKER(0x80020F7C, "SLUS_010.53");
    audio_stream_state.channels[channel_idx].payload = payload;
}

uint32 audio_stream_begin_transfer(void)
{
    FUNCTION_MARKER(0x80020F9C, "SLUS_010.53");
    uint32 stream_ready = audio_stream_state.control.ready;
    if (!stream_ready)
        return stream_ready;
    uint32 has_payload = audio_stream_state.channels[0].payload != NULL;
    if (!has_payload)
        return has_payload;
    uint32 free_blocks = audio_stream_state.control.free_blocks;
    if (!free_blocks)
        return free_blocks;
    audio_stream_state.control.transfer_idx = 0;
    return audio_stream_transfer();
}

static uint32 audio_stream_transfer(void)
{
    FUNCTION_MARKER(0x800214D0, "SLUS_010.53");
    AUDIO_TRANSFER_REQUEST request;
    uint32 index = audio_stream_state.control.transfer_idx, count, capacity, offset, mode = 0;
    uint32 size, sum;
    uint8 *pointer;
    AUDIO_STREAM_CHANNEL *item;
    audio_stream_state.control.ready = 0;
    if (!index)
    {
        if (!audio_stream_state.channels[0].payload || !audio_stream_state.control.free_blocks)
            return 0;
    }
    count = audio_stream_state.control.free_blocks;
    capacity = audio_stream_state.control.block_count;
    if (count == capacity)
    {
        disable_irq();
        audio_stream_state.control.rearm_after_transfer = 1;
    }
    if (!index)
    {
        count = audio_stream_state.control.free_blocks;
        audio_stream_state.control.free_blocks = count - 1;
    }
    offset = audio_stream_state.control.write_pos;
    if (offset)
    {
        capacity = audio_stream_state.control.block_count;
        size = audio_stream_state.control.block_size;
        mode = offset == (capacity - 1) * size ? 1 : 2;
    }
    item = audio_stream_state.channels + index;
    mark_block(item->payload, mode);
    sum = item->spu_base;
    offset = audio_stream_state.control.write_pos;
    size = audio_stream_state.control.block_size;
    sum += offset;
    request.spu_address = sum;
    request.size = size;
    pointer = item->payload;
    mode = audio_stream_state.control.active;
    if (mode && audio_stream_state.control.play_pos == offset)
    {
        request.spu_address = sum + 64;
        request.size = size - 64;
        pointer += 64u;
    }
    request.payload = request.size < 16 ? NULL : pointer;
    request.callback = complete_transfer_stream;
    request.token = 0;
    return audio_transfer_enqueue(&request, 0);
}

static uint32 mark_block(uint8 *block_data, uint32 mode)
{
    FUNCTION_MARKER(0x800212B0, "SLUS_010.53");
    if (!mode)
        block_data[1] |= 4;
    if (mode == 1)
    {
        uint8 *flag_byte = block_data + audio_stream_state.control.block_size - 15;
        uint32 block_flags = *flag_byte | 1;
        *flag_byte = (uint8)block_flags;
        return block_flags;
    }
    return 0x800d0000;
}

uint32 audio_stream_transfer_done(void)
{
    FUNCTION_MARKER(0x80021884, "SLUS_010.53");
    uint32 index = audio_stream_state.control.transfer_idx, limit, count = 0, size, capacity, offset, flag;
    AUDIO_STREAM_CHANNEL *cursor;
    AUDIO_STREAM_EVENT event_callback;
    cursor = audio_stream_state.channels;
    limit = audio_stream_state.control.channel_count;
    ++index;
    audio_stream_state.control.transfer_idx = index;
    if (index < limit)
        return audio_stream_transfer();
    audio_stream_state.control.transfer_idx = 0;
    if (limit)
    {
        do
        {
            cursor->payload = 0;
            limit = audio_stream_state.control.channel_count;
            ++count;
            ++cursor;
        } while (count < limit);
    }
    event_callback = audio_stream_state.event;
    if (event_callback)
    {
        event_callback(3);
    }
    size = audio_stream_state.control.block_size;
    capacity = audio_stream_state.control.block_count;
    offset = audio_stream_state.control.write_pos + size;
    capacity *= size;
    audio_stream_state.control.write_pos = offset;
    if (offset == capacity)
        audio_stream_state.control.write_pos = 0;
    flag = audio_stream_state.control.rearm_after_transfer;
    audio_stream_state.control.ready = 1;
    if (flag)
    {
        offset = audio_stream_state.control.write_pos;
        audio_stream_state.control.play_progress = 0;
        audio_stream_state.control.play_pos = offset;
        enable_irq();
        audio_stream_state.control.rearm_after_transfer = 0;
    }
    if (audio_stream_state.channels[0].payload && audio_stream_state.control.free_blocks)
        return audio_stream_transfer();
    return 0;
}

uint32 audio_stream_service(void)
{
    FUNCTION_MARKER(0x8002169C, "SLUS_010.53");
    SESSION_STATE *timer;
    uint32 old_tick;
    uint32 tick;
    uint32 busy;
    uint32 active;
    uint32 progress;
    uint32 period;
    uint32 count;
    uint32 capacity;
    uint32 queued = 0, size, cursor, stride, product, base, delay;
    uint8 *payload;
    AUDIO_STREAM_EVENT event_callback;
    disable_irq();
    old_tick = audio_stream_state.last_irq_tick;
    tick = cur_session->ticks;
    busy = audio_stream_state.control.service_busy;
    audio_stream_state.irq_tick_delta = tick - old_tick;
    audio_stream_state.last_irq_tick = tick;
    if (busy)
        return 1;
    active = audio_stream_state.control.active;
    audio_stream_state.control.service_busy = 1;
    if (active)
    {
        progress = audio_stream_state.control.play_progress;
        period = audio_stream_state.control.play_period;
        ++progress;
        audio_stream_state.control.play_progress = progress;
        if (progress == period)
        {
            count = audio_stream_state.control.free_blocks;
            capacity = audio_stream_state.control.block_count;
            if (count < capacity)
                audio_stream_state.control.free_blocks = count + 1;
            audio_stream_state.control.play_progress = 0;
            queued = 1;
        }
        if (audio_stream_state.control.ready && audio_stream_state.control.free_blocks)
        {
            payload = audio_stream_state.channels[0].payload;
            if (!payload)
            {
                event_callback = audio_stream_state.event;
                if (event_callback)
                {
                    event_callback(3);
                }
                payload = audio_stream_state.channels[0].payload;
                if (!payload)
                {
                    capacity = audio_stream_state.control.block_count;
                    count = audio_stream_state.control.free_blocks;
                    if (count >= capacity - 1)
                    {
                        event_callback = audio_stream_state.event;
                        if (event_callback)
                        {
                            event_callback(4);
                        }
                    }
                    payload = audio_stream_state.channels[0].payload;
                }
            }
            if (payload)
            {
                audio_stream_state.control.transfer_idx = 0;
                audio_stream_transfer();
            }
        }
        capacity = audio_stream_state.control.block_count;
        size = audio_stream_state.control.block_size;
        product = capacity * size;
        cursor = audio_stream_state.control.play_pos;
        stride = audio_stream_state.control.play_step;
        cursor += stride;
        audio_stream_state.control.play_pos = cursor;
        if (cursor == product)
            audio_stream_state.control.play_pos = 0;
        base = audio_stream_state.channels[0].spu_base;
        set_irq_addr(base + audio_stream_state.control.play_pos);
        spu_set_irq_mode(1);
        timer = cur_session;
        delay = audio_stream_state.control.irq_delay;
        tick = timer->ticks;
        audio_stream_state.control.irq_deadline = tick + delay;
        if (queued)
        {
            event_callback = audio_stream_state.event;
            if (event_callback)
            {
                event_callback(5);
            }
        }
    }
    audio_stream_state.control.service_busy = 0;
    return 0x800d0000;
}

uint32 audio_stream_close(void)
{
    FUNCTION_MARKER(0x80020DB8, "SLUS_010.53");
#ifdef AP_WEB
    if (music_file.initialized)
    {
        music_file_close();
        return 0;
    }
#endif
    stop_if_active();
    audio_stream_free();
    return 0;
}

uint32 audio_stream_begin(void)
{
    FUNCTION_MARKER(0x80020DEC, "SLUS_010.53");
    if (!audio_stream_state.control.start_ready)
        return 0xFFFFFFFF;
    audio_stream_start();
    return 0;
}

uint32 audio_stream_mute(uint32 muted)
{
    AUDIO_PLAY_PARAMS packet;
    uint32 channel_count;
    uint32 channel_idx;
    FUNCTION_MARKER(0x80020E30, "SLUS_010.53");
    uint32 unmute_blocked = audio_stream_state.control.unmute_blocked;
    if (unmute_blocked && !muted)
        return unmute_blocked;
#ifdef AP_WEB
    if (music_file.initialized)
    {
        audio_stream_state.control.muted = (uint8)muted;
        if (music_file.playing)
            CdControl(muted ? CdlPause : CdlPlay, NULL, NULL);
        return 0;
    }
#endif
    uint32 stream_active = audio_stream_state.control.active;
    audio_stream_state.control.muted = (uint8)muted;
    if (!stream_active)
        return stream_active;
    if (muted)
        packet.pitch = 0;
    else
    {
        SESSION_STATE *session = cur_session;
        uint32 pitch = audio_stream_state.control.pitch;
        uint32 irq_delay = audio_stream_state.control.irq_delay;
        uint32 ticks = session->ticks;
        packet.pitch = pitch;
        audio_stream_state.control.irq_deadline = ticks + irq_delay;
    }
    channel_count = audio_stream_state.control.channel_count;
    if (!channel_count)
        return channel_count;
    uint32 more_channels;
    channel_idx = 0;
    do
    {
        AUDIO_STREAM_CHANNEL *channel = audio_stream_state.channels + channel_idx;
        uint32 voice = channel->voice;
        if (voice)
        {
            packet.volume = channel->volume;
            packet.pan = channel->pan;
            voice = channel->voice;
            audio_voice_update(voice, &packet);
        }
        channel_count = audio_stream_state.control.channel_count;
        more_channels = channel_idx + 1 < channel_count;
        ++channel_idx;
    } while (more_channels);
    return more_channels;
}

static uint32 stop_if_active(void)
{
    FUNCTION_MARKER(0x80020F24, "SLUS_010.53");
    if (audio_stream_state.control.active)
        audio_stream_stop();
    return 0;
}

static uint32 audio_stream_free(void)
{
    uint32 count;
    uint32 index;
    FUNCTION_MARKER(0x80021174, "SLUS_010.53");
    count = audio_stream_state.control.channel_count;
    for (index = 0; ((sint32)index) < ((sint32)count); ++index)
    {
        AUDIO_STREAM_CHANNEL *record = audio_stream_state.channels + index;
        SpuFree(record->spu_base);
        record->spu_base = 0;
        count = audio_stream_state.control.channel_count;
    }
    return 0;
}

static uint32 audio_stream_start(void)
{
    AUDIO_PLAY_PARAMS packet;
    uint32 handles[2];
    uint32 count;
    uint32 index;
    uint32 pan = 0;
    SESSION_STATE *timer;
    uint32 delay;
    uint32 tick;
    uint32 stride;
    FUNCTION_MARKER(0x800212FC, "SLUS_010.53");
    stride = audio_stream_state.control.play_step;
    audio_stream_state.control.play_progress = 0;
    audio_stream_state.control.play_pos = stride;
    audio_irq_set_callback(audio_music_interrupt);
    enable_irq();
    if (!audio_level_state.level[5])
        return 0;
    packet.pitch = audio_stream_state.control.muted ? 0 : audio_stream_state.control.pitch;
    count = audio_stream_state.control.channel_count;
    for (index = 0; index < count; ++index)
    {
        AUDIO_STREAM_CHANNEL *record = audio_stream_state.channels + index;
        uint32 handle;
        uint32 volume = audio_level_state.level[5];
        record->volume = volume;
        packet.volume = volume;
        record->pan = pan;
        packet.pan = pan;
        pan += 127;
        handle = audio_stream_voice_create(0, &packet, record->spu_base);
        record->voice = handle;
        handles[index] = handle;
        count = audio_stream_state.control.channel_count;
    }
    count = audio_stream_state.control.channel_count;
    audio_voices_start_handles(count, handles);
    timer = cur_session;
    delay = audio_stream_state.control.irq_delay;
    tick = timer->ticks;
    audio_stream_state.control.active = 1;
    audio_stream_state.control.irq_deadline = tick + delay;
    return 1;
}

static uint32 audio_stream_stop(void)
{
    uint32 channel_count;
    uint32 channel_idx;
    FUNCTION_MARKER(0x80021450, "SLUS_010.53");
    disable_irq();
    audio_irq_set_callback(NULL);
    audio_stream_state.control.active = 0;
    audio_stream_state.control.start_ready = 0;
    channel_count = audio_stream_state.control.channel_count;
    if (!channel_count)
        return 0x800D0000;
    uint32 more_channels;
    channel_idx = 0;
    do
    {
        audio_stream_voice_stop(audio_stream_state.channels[channel_idx].voice, 0);
        channel_count = audio_stream_state.control.channel_count;
        more_channels = channel_idx + 1 < channel_count;
        ++channel_idx;
    } while (more_channels);
    return more_channels;
}

static uint32 enable_irq(void)
{
    uint32 address;
    FUNCTION_MARKER(0x80021644, "SLUS_010.53");
    address = audio_stream_state.channels[0].spu_base + audio_stream_state.control.play_pos;
    set_irq_addr(address);
    return spu_set_irq_mode(1);
}

static uint32 disable_irq(void)
{
    FUNCTION_MARKER(0x8002167C, "SLUS_010.53");
    return spu_set_irq_mode(0);
}

static uint32 set_irq_addr(uint32 address)
{
    FUNCTION_MARKER(0x80050C58, "SLUS_010.53");
    if (address > 0x7FFF8)
        return 0;
    return _spu_FsetRXXa(210, address);
}

static void music_stream_event(uint32 event_kind);
static uint32 music_stream_request(void);
static uint32 music_stream_prepare(void);
static uint32 music_track_choose(void);
static uint32 fill(uint32 count);
static uint32 open_alternate(void);
static uint32 preload(uint32 count);
static uint32 music_track_select(uint32 index);
static uint32 music_queue_init(void);
static uint32 music_queue_push(uint32 cache_idx, uint8 *payload);
static uint32 music_queue_pop_guarded(uint8 **output);
static uint32 music_queue_pop(uint8 **output);
static uint32 music_stream_pending(void);
static uint32 music_stream_capacity(void);

typedef struct MUSIC_TRACK_RANGE
{
    uint32 offset;
    uint32 size;
} MUSIC_TRACK_RANGE;

static const MUSIC_TRACK_RANGE track_ranges[MUSIC_TRACK_COUNT] = {
    {0,        3866624},
    {3866624,  5373952},
    {9240576,  2539520},
    {11780096, 2588672},
    {14368768, 4669440},
    {19038208, 3260416},
    {22298624, 4227072},
    {26525696, 2949120},
    {29474816, 2392064},
    {31866880, 4833280},
    {36700160, 4046848},
    {40747008, 2981888},
    {43728896, 2719744},
    {46448640, 2097152},
    {48545792, 3407872},
    {51953664, 2670592},
    {54624256, 4784128},
    {59408384, 4128768},
};

static const sint8 lead_chunks[MUSIC_TRACK_COUNT] = {7, 7, 33, 16, 17, 7, 7, 20, 11, 7, 14, 19, 7, 7, 7, 8, 7, 7};

#ifdef AP_WEB
static void music_file_event(uint8 status, uint8 *result)
{
    if (status == CdlDataEnd)
        resource_stream_state.playback.refill_requested = 1;
}

static uint32 music_file_start_next(void)
{
    uint32 selected = music_track_choose();
    sint32 track, opened;
    SpuCommonAttr attributes = {0};
    CdlATV mix = {128, 0, 128, 0};
    resource_stream_state.playback.refill_requested = 0;
    if (selected >= MUSIC_TRACK_COUNT)
    {
        CdControl(CdlStop, NULL, NULL);
        music_file.playing = 0;
        resource_stream_state.playback.mode = 0;
        return 0;
    }
    if (!music_file.owns_ready_callback)
    {
        music_file.saved_ready_callback = CdReadyCallback(music_file_event);
        music_file.owns_ready_callback = 1;
    }
    track = (sint32)selected;
    opened = CdPlay(0, &track, 0);
    XASSERT(opened);
    if (!opened)
    {
        resource_stream_state.playback.mode = 0;
        return 0;
    }
    resource_stream_state.playback.track_idx = selected;
    resource_stream_state.playback.mode = 3;
    music_file.playing = 1;
    attributes.mask = SPU_COMMON_CDMIX;
    attributes.cd.mix = SPU_ON;
    SpuSetCommonAttr(&attributes);
    CdMix(&mix);
    spu_set_cd_volume((sint16)audio_level_state.level[5], (sint16)audio_level_state.level[5]);
    if (audio_stream_state.control.muted)
        CdControl(CdlPause, NULL, NULL);
    return 1;
}
#endif

void music_track_enable(uint32 track_idx, uint32 enabled)
{
    FUNCTION_MARKER(0x8002490C, "SLUS_010.53");
    uint32 track_flags;
    if (((sint32)track_idx) < 0)
        return;
    if (track_idx >= (uint32)MUSIC_TRACK_COUNT)
        return;
    track_flags = resource_stream_state.playback.track_flags[track_idx];
    if (enabled)
        track_flags |= 1;
    else
        track_flags &= 0xfffffffe;
    resource_stream_state.playback.track_flags[track_idx] = track_flags;
}

uint32 music_stream_init(void)
{
    FUNCTION_MARKER(0x80024630, "SLUS_010.53");
#ifdef AP_WEB
    music_file_close();
    music_file.initialized = 1;
    audio_stream_state.control.muted = 1;
    resource_stream_state.playback.mode = 0;
    resource_stream_state.playback.refill_requested = 0;
    resource_stream_state.playback.handles[0] = UINT32_MAX;
    resource_stream_state.playback.handles[1] = UINT32_MAX;
    return 0;
#endif
    uint32 album_handle0, album_handle1, stream_result;
    music_queue_init();
    read_job_state.completed_count = 0;
    resource_stream_state.playback.queue_guarded = 0;
    album_handle0 = data_file_open_asset("ALBUM.ALB");
    if (((sint32)album_handle0) < 0)
        return album_handle0;
    album_handle1 = data_file_open_asset("ALBUM2.ALB");
    if (((sint32)album_handle1) < 0)
        return album_handle1;
    resource_stream_state.playback.active_slot = UINT32_MAX;
    resource_stream_state.playback.refill_requested = 1;
    resource_stream_state.music.handle = album_handle0;
    resource_stream_state.music.position = 0;
    resource_stream_state.music.kind = 8;
    resource_stream_state.music.origin = 0;
    uint32 album_bytes = data_file_get_size(album_handle0);
    resource_stream_state.music.limit = album_bytes;
    resource_stream_state.playback.handles[0] = album_handle0;
    resource_stream_state.playback.handles[1] = album_handle1;
    resource_stream_state.playback.track_end = 0;
    resource_stream_state.playback.track_idx = 0;
    resource_stream_state.music.flags |= 1;
    stream_result = audio_stream_init(16000, 0x2000, 8, music_stream_event);
    if (((sint32)stream_result) >= 0)
        resource_stream_state.playback.mode = 0;
    return stream_result;
}

static uint32 music_stream_submit(void)
{
    FUNCTION_MARKER(0x800249C8, "SLUS_010.53");
    uint32 mode_not_ready = resource_stream_state.playback.mode < 2;
    uint8 *payload;
    if (mode_not_ready)
        return mode_not_ready;
    if (!audio_stream_can_submit())
        return 0x800d0000;
    uint32 stream_ready = audio_stream_state.control.ready;
    if (!stream_ready)
        return stream_ready;
    uint32 free_blocks = audio_stream_state.control.free_blocks;
    if (!free_blocks)
        return free_blocks;
    uint32 cache_slot = music_queue_pop_guarded(&payload);
    resource_stream_state.playback.active_slot = cache_slot;
    resource_stream_state.playback.slot_empty = 0;
    audio_stream_submit_stereo(payload);
    return audio_stream_begin_transfer();
}

static void music_stream_event(uint32 event_kind)
{
    FUNCTION_MARKER(0x80024F78, "SLUS_010.53");
    uint32 active_slot, cache_slot;
    uint8 *payload;
    if (((sint32)event_kind) < 3)
        return;
    if (((sint32)event_kind) >= 5)
        return;
    active_slot = resource_stream_state.playback.active_slot;
    if (((sint32)active_slot) >= 0)
    {
        resource_cache_release_idx_locked(active_slot);
        resource_stream_state.playback.active_slot = UINT32_MAX;
    }
    cache_slot = music_queue_pop_guarded(&payload);
    resource_stream_state.playback.active_slot = cache_slot;
    if (((sint32)cache_slot) < 0)
    {
        resource_stream_state.playback.slot_empty = 1;
        return;
    }
    audio_stream_submit_stereo(payload);
    resource_stream_state.playback.slot_empty = 0;
}

uint32 music_stream_start(void)
{
    FUNCTION_MARKER(0x800247A0, "SLUS_010.53");
#ifdef AP_WEB
    if (music_file.initialized)
        return music_file_start_next();
#endif
    resource_stream_state.playback.mode = 2;
    resource_stream_state.playback.file_switch_distance = (resource_stream_state.music.limit + resource_route_state.stream_size) >> 1;
    return music_stream_prepare();
}

uint32 music_stream_owns_cd_mix(void)
{
#ifdef AP_WEB
    return music_file.initialized && music_file.playing;
#else
    return 0;
#endif
}

uint32 music_stream_update(void)
{
    uint32 playback_mode = resource_stream_state.playback.mode;
    FUNCTION_MARKER(0x800247E8, "SLUS_010.53");
#ifdef AP_WEB
    if (music_file.initialized)
    {
        if (!playback_mode)
            return 2;
        if (resource_stream_state.playback.refill_requested && !audio_stream_state.control.muted)
            return music_file_start_next();
        spu_set_cd_volume((sint16)audio_level_state.level[5], (sint16)audio_level_state.level[5]);
        return 0;
    }
#endif
    if (playback_mode == 1)
    {
        resource_stream_state.playback.mode = 2;
        return music_stream_prepare();
    }
    if (!playback_mode)
        return 2;
    if (playback_mode == 2)
    {
        uint32 free_blocks = audio_stream_state.control.free_blocks;
        if (free_blocks)
        {
            if (((sint32)resource_stream_state.playback.preload_left) > 0)
                return preload(resource_stream_state.playback.preload_left);
            return free_blocks;
        }
        audio_stream_state.control.start_ready = 1;
        audio_stream_begin();
        resource_stream_state.playback.mode = 3;
        if (((sint32)resource_stream_state.alternate_music.handle) >= 0)
            return data_file_close_handle(resource_stream_state.alternate_music.handle);
        return 3;
    }
    if (playback_mode == 3)
    {
        uint32 below_queue_limit = ((sint32)music_stream_pending()) < 4;
        if (below_queue_limit)
        {
            uint32 request_status = music_stream_request();
            if (request_status)
                return fill(music_stream_capacity());
            return request_status;
        }
        return below_queue_limit;
    }
    return 3;
}

static uint32 music_stream_request(void)
{
    FUNCTION_MARKER(0x800249B8, "SLUS_010.53");
    resource_stream_state.playback.refill_requested = 1;
    return 1;
}

static uint32 music_stream_prepare(void)
{
    FUNCTION_MARKER(0x80024A54, "SLUS_010.53");
    if (!music_track_select(0xFFFFFFFF))
    {
        resource_stream_state.playback.mode = 0;
        return 0x800D0000;
    }
    open_alternate();
    resource_stream_state.playback.preload_left = 8;
    return preload(8);
}

static uint32 music_track_choose(void)
{
    uint32 count = MUSIC_TRACK_COUNT;
    uint32 active = 0;
    uint32 available = 0;
    uint32 index;
    uint32 attempt;
    FUNCTION_MARKER(0x80024B20, "SLUS_010.53");
    for (index = 0; index < count; ++index)
    {
        uint32 flags = resource_stream_state.playback.track_flags[index];
        if (flags & 1)
        {
            ++active;
            if (!(flags & 2))
                ++available;
        }
    }
    if (!active)
        return 0xFFFFFFFF;
    if (!available)
    {
        for (index = 0; index < count; ++index)
        {
            resource_stream_state.playback.track_flags[index] &= ~2;
        }
    }
    index = (count * (((uint32)runtime_frame_sample()) & 0xFF)) >> 8;
    for (attempt = 0; attempt < count; ++attempt)
    {
        uint32 flags = resource_stream_state.playback.track_flags[index];
        if (flags & 1 && !(flags & 2))
        {
            resource_stream_state.playback.track_flags[index] = flags | 2;
            return index;
        }
        ++index;
        if (index >= count)
            index = 0;
    }
    return 0xFFFFFFFF;
}

static uint32 fill(uint32 count)
{
    RESOURCE_STREAM *stream = &resource_stream_state.music;
    uint32 remaining;
    uint32 chunks;
    FUNCTION_MARKER(0x80024CB4, "SLUS_010.53");
    if (resource_cache_stats.pending_raw_count)
        return resource_cache_stats.pending_raw_count;
    remaining = resource_stream_state.playback.track_end - resource_stream_position(stream);
    if (!remaining)
    {
        if (music_track_select(0xFFFFFFFF))
            remaining = resource_stream_state.playback.track_end - resource_stream_position(stream);
        else
        {
            resource_stream_state.playback.mode = 0;
            audio_stream_close();
        }
    }
    chunks = remaining >> 14;
    if (chunks >= count)
        chunks = count;
    if (resource_route_state.stream_pos >= resource_stream_state.playback.file_switch_distance + resource_stream_state.music.position)
        stream->handle = resource_stream_state.playback.handles[1];
    else
        stream->handle = resource_stream_state.playback.handles[0];
    return resource_stream_dispatch(stream, chunks, 1, 0);
}

static uint32 music_track_get_range(uint32 index, uint32 *begin, uint32 *end)
{
    uint32 start_offset = track_ranges[index].offset;
    uint32 size = track_ranges[index].size;
    FUNCTION_MARKER(0x80024AE8, "SLUS_010.53");
    *begin = start_offset;
    *end = start_offset + size;
    return size;
}

static uint32 open_alternate(void)
{
    SESSION_STATE *session = cur_session;
    uint32 race_mode_flag;
    FUNCTION_MARKER(0x80024DA8, "SLUS_010.53");
    resource_stream_state.alternate_music.handle = 0xFFFFFFFF;
    race_mode_flag = session->race_mode & 1;
    if (!race_mode_flag)
    {
        uint32 lead_bytes;
        uint32 track_idx = resource_stream_state.playback.track_idx;
        uint32 album_handle = data_file_open_device("DATA\\INTRO.ALB", data_file_service.default_device);
        resource_stream_state.alternate_music.handle = album_handle;
        if (((sint32)album_handle) < 0)
            return album_handle;
        resource_stream_state.alternate_music.kind = 8;
        resource_stream_state.alternate_music.origin = 0;
        resource_stream_state.alternate_music.limit = data_file_get_size(album_handle);
        resource_stream_state.alternate_music.flags = 1;
        resource_stream_state.alternate_music.position = track_idx << 17;
        lead_bytes = lead_chunks[track_idx] * 16384;
        resource_stream_state.music.position += lead_bytes;
        return lead_bytes;
    }
    return race_mode_flag;
}

static uint32 preload(uint32 count)
{
    RESOURCE_STREAM *stream = &resource_stream_state.alternate_music;
    uint32 before;
    FUNCTION_MARKER(0x80024E64, "SLUS_010.53");
    if (((sint32)stream->handle) < 0 || cur_session->race_mode & 1)
        stream = &resource_stream_state.music;
    before = stream->position;
    resource_stream_dispatch(stream, count, 0, 0);
    resource_stream_state.playback.preload_left -= (stream->position - before) >> 14;
    return resource_stream_state.playback.preload_left;
}

static uint32 music_track_select(uint32 index)
{
    uint32 begin;
    uint32 end;
    FUNCTION_MARKER(0x80024EF4, "SLUS_010.53");
    if (((sint32)index) < 0)
        index = music_track_choose();
    resource_stream_state.playback.track_idx = index;
    if (((sint32)index) < 0 || index >= MUSIC_TRACK_COUNT)
        return 0;
    music_track_get_range(index, &begin, &end);
    resource_stream_state.playback.track_end = end;
    resource_stream_seek(&resource_stream_state.music, begin);
    return 1;
}

static uint32 music_queue_init(void)
{
    FUNCTION_MARKER(0x80024FF8, "SLUS_010.53");
    uint32 index;
    resource_stream_state.playback.queue.count = 0;
    resource_stream_state.playback.queue.read_idx = 0;
    resource_stream_state.playback.queue.write_idx = 0;
    for (index = 0; index < 30; ++index)
    {
        resource_stream_state.playback.queue.entries[index].cache_idx = UINT32_MAX;
        resource_stream_state.playback.queue.entries[index].payload = 0;
    }
    return 0;
}

uint32 music_queue_submit(uint32 cache_idx, uint8 *payload)
{
    FUNCTION_MARKER(0x800248E4, "SLUS_010.53");
    music_queue_push(cache_idx, payload);
    return music_stream_submit();
}

static uint32 music_queue_push(uint32 cache_idx, uint8 *payload)
{
    FUNCTION_MARKER(0x80025038, "SLUS_010.53");
    uint32 index = resource_stream_state.playback.queue.write_idx, next, wrapped, count;
    resource_stream_state.playback.queue.entries[index].cache_idx = cache_idx;
    index = resource_stream_state.playback.queue.write_idx;
    resource_stream_state.playback.queue.entries[index].payload = payload;
    index = resource_stream_state.playback.queue.write_idx;
    next = index + 1;
    wrapped = ((sint32)next) < 30 ? next : 0;
    resource_stream_state.playback.queue.write_idx = next;
    count = resource_stream_state.playback.queue.count;
    resource_stream_state.playback.queue.write_idx = wrapped;
    ++count;
    resource_stream_state.playback.queue.count = count;
    return count;
}

static uint32 music_queue_pop_guarded(uint8 **output)
{
    uint32 cache_slot;
    FUNCTION_MARKER(0x80025098, "SLUS_010.53");
    resource_stream_state.playback.queue_guarded = 1;
    cache_slot = music_queue_pop(output);
    resource_stream_state.playback.queue_guarded = 0;
    return cache_slot;
}

static uint32 music_queue_pop(uint8 **output)
{
    uint32 index, next, wrapped, flag, count;
    MUSIC_QUEUE_ENTRY *item;
    FUNCTION_MARKER(0x800250C8, "SLUS_010.53");
    count = resource_stream_state.playback.queue.count;
    if (((sint32)count) <= 0)
    {
        *output = 0;
        return UINT32_MAX;
    }
    index = resource_stream_state.playback.queue.read_idx;
    next = index + 1;
    wrapped = ((sint32)next) < 30 ? next : 0;
    resource_stream_state.playback.queue.read_idx = next;
    flag = resource_stream_state.playback.queue_guarded;
    resource_stream_state.playback.queue.read_idx = wrapped;
    if (!flag)
        xport_bios_enter_critical();
    count = resource_stream_state.playback.queue.count;
    flag = resource_stream_state.playback.queue_guarded;
    resource_stream_state.playback.queue.count = count - 1;
    if (!flag)
        host_exit_critical();
    item = resource_stream_state.playback.queue.entries + index;
    *output = item->payload;
    return item->cache_idx;
}

static uint32 music_stream_pending(void)
{
    uint32 buffered_blocks;
    FUNCTION_MARKER(0x80025190, "SLUS_010.53");
    buffered_blocks = audio_stream_state.control.block_count - audio_stream_state.control.free_blocks;
    return buffered_blocks + resource_stream_state.playback.queue.count + read_jobs_raw_count();
}

static uint32 music_stream_capacity(void)
{
    FUNCTION_MARKER(0x800251D4, "SLUS_010.53");
    return audio_stream_state.control.free_blocks + 2;
}
