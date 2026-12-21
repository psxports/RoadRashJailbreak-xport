#ifndef AUDIO_STREAM_H
#define AUDIO_STREAM_H

#include "xport.h"
#include "resource_io.h"

typedef void (*AUDIO_STREAM_EVENT)(uint32 event_kind);

typedef struct AUDIO_STREAM_CONTROL
{
    volatile uint8 active;
    volatile uint8 muted;
    volatile uint8 start_ready;
    volatile uint8 rearm_after_transfer;
    volatile uint32 channel_count;
    volatile uint32 pitch;
    volatile uint32 transfer_idx;
    volatile uint32 block_size;
    volatile uint32 block_count;
    volatile uint32 free_blocks;
    volatile uint32 write_pos;
    volatile uint32 play_pos;
    volatile uint32 play_period;
    volatile uint32 play_step;
    volatile uint32 play_progress;
    volatile uint8 ready;
    volatile uint8 unmute_blocked;
    volatile uint32 irq_delay;
    volatile uint32 irq_deadline;
    volatile uint8 service_busy;
} AUDIO_STREAM_CONTROL;

typedef struct AUDIO_STREAM_CHANNEL
{
    uint32 voice;
    uint32 volume;
    uint32 pan;
    /* Borrow the resource bytes until both channels complete */
    uint8 *volatile payload;
    uint32 spu_base;
} AUDIO_STREAM_CHANNEL;

typedef struct AUDIO_STREAM_STATE
{
    AUDIO_STREAM_EVENT event;
    AUDIO_STREAM_CONTROL control;
    AUDIO_STREAM_CHANNEL channels[2];
    uint32 last_irq_tick;
    uint32 irq_tick_delta;
} AUDIO_STREAM_STATE;

extern AUDIO_STREAM_STATE audio_stream_state;
void audio_stream_reset_state(void);

uint32 audio_stream_init(uint32 frequency, uint32 block_size, uint32 block_count, AUDIO_STREAM_EVENT callback);

uint32 audio_stream_can_submit(void);

void audio_stream_submit_stereo(uint8 *payload);

uint32 audio_stream_begin_transfer(void);

uint32 audio_stream_transfer_done(void);

uint32 audio_stream_service(void);

uint32 audio_stream_close(void);

uint32 audio_stream_begin(void);

uint32 audio_stream_mute(uint32 muted);

void music_track_enable(uint32 index, uint32 enabled);

uint32 music_stream_init(void);

uint32 music_stream_start(void);

uint32 music_stream_update(void);
uint32 music_stream_owns_cd_mix(void);

uint32 music_queue_submit(uint32 cache_idx, uint8 *payload);

#endif
