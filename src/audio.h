#ifndef AUDIO_H
#define AUDIO_H

#include "xport.h"
#include "common.h"
#include "runtime.h"

typedef struct AUDIO_LEVEL_STATE
{
    volatile uint32 level[7];
    volatile uint32 saved[7];
    volatile uint32 suspended;
    volatile uint32 cycle_step;
} AUDIO_LEVEL_STATE;

extern AUDIO_LEVEL_STATE audio_level_state;
extern const uint32 audio_level_scale[7];

void audio_levels_set(uint32 slot, sint32 requested_level);
uint32 audio_levels_cycle(void);
uint32 audio_levels_suspend(uint32 enabled);

typedef struct FRONTEND_AUDIO_STATE
{
    volatile uint32 track;
    volatile uint32 playing;
    volatile uint32 start_pending;
    uint32 restore_volume;
    uint32 voices[2];
    uint32 album_file;
    uint32 offset;
    uint32 bank;
    volatile uint32 completed;
    uint32 effect_handle;
    uint8 *bank_header;
    /* Original heap budget metadata, never payload addresses */
    HEAP_BLOCK *header_reservation, *buffer_reservations[2];
    volatile uint32 requested;
    uint32 bank_file;
    uint8 *buffers[2];
    volatile uint32 loading;
} FRONTEND_AUDIO_STATE;

extern FRONTEND_AUDIO_STATE frontend_audio_state;

typedef struct MENU_MUSIC_STATE
{
    uint8 selected_track, resource_active, play_issued, preview_enabled;
} MENU_MUSIC_STATE;

extern MENU_MUSIC_STATE menu_music_state;

uint32 frontend_audio_play_effect(uint32 event);
void frontend_audio_preview(sint32 preview_category, sint32 volume_level);
void frontend_audio_preview_stop(void);
uint32 frontend_audio_play_toggle(uint32 enabled);

uint32 frontend_audio_play(uint32 track);

uint32 frontend_audio_init(void);
uint32 frontend_audio_bank_read_done(void);

uint32 frontend_audio_stop(uint32 reset);
uint32 frontend_audio_close(void);

typedef struct AUDIO_PLAY_PARAMS
{
    uint32 pitch, volume, pan;
} AUDIO_PLAY_PARAMS;

typedef struct AUDIO_SAMPLE_DESC
{
    uint8 amplitude, control;
    uint16 adsr1, adsr2, pitch;
    uint32 address;
} AUDIO_SAMPLE_DESC;

typedef struct AUDIO_VOICE
{
    uint32 generation;
    const uint8 *sample_data;
    uint32 state;
    uint32 channel;
    uint32 pitch;
    uint32 left;
    uint32 right;
} AUDIO_VOICE;

typedef struct AUDIO_STREAM_VOICE
{
    uint32 active;
    AUDIO_SAMPLE_DESC sample;
    uint32 handle;
} AUDIO_STREAM_VOICE;

typedef struct AUDIO_VOICE_STATE
{
    AUDIO_VOICE *voices;
    uint32 count;
    AUDIO_STREAM_VOICE streams[3];
    volatile uint32 reserved[22];
    volatile uint32 free_slots[24];
    volatile uint32 active_slots[25];
    volatile uint32 free_top;
    volatile uint32 active_head;
    volatile uint32 active_tail;
    volatile uint32 generation;
    volatile uint32 flushing;
    volatile uint32 pending_start;
    volatile uint32 pending_stop;
    /* The original initializes this word to127 without any current readers */
    volatile uint32 default_level;
    volatile uint32 mono;
} AUDIO_VOICE_STATE;

extern AUDIO_VOICE_STATE audio_voice_state;

/* Only fields selected by the original0x60093 attribute mask are defined */
typedef struct AUDIO_VOICE_SETUP
{
    uint32 voices, mask;
    uint16 left, right, pitch;
    uint32 address;
    uint16 adsr1, adsr2;
} AUDIO_VOICE_SETUP;

uint32 audio_voices_set_mono(uint32 mono_enabled);
uint32 audio_voices_reset_pool(void);

uint32 audio_voices_flush(void);

uint32 audio_bank_play(uint32 bank, uint32 sample, uint32 loop, uint32 reserved, const AUDIO_PLAY_PARAMS *parameters);
uint32 audio_voice_stop(uint32 handle);
uint32 audio_stream_voice_stop(uint32 handle, uint32 release);
uint32 audio_voice_set_offset(sint32 offset, uint32 handle);
uint32 audio_voice_set_pitch_lfo(uint32 handle, uint32 enabled);
uint32 audio_voices_stop_all(void);
uint32 audio_stream_voice_create(uint32 alternate, const AUDIO_PLAY_PARAMS *event, uint32 owner);
uint32 audio_voices_start_handles(uint32 count, const uint32 *packets);
uint32 audio_voice_update(uint32 handle, const AUDIO_PLAY_PARAMS *event);
uint32 audio_voice_update_alt(uint32 handle, const AUDIO_PLAY_PARAMS *event);

typedef uint32 (*AUDIO_DEVICE_CALLBACK)(void);
typedef void (*AUDIO_IRQ_CALLBACK)(void);

typedef struct AUDIO_DEVICE_CALLBACK_STATE
{
    AUDIO_DEVICE_CALLBACK transfer;
    AUDIO_DEVICE_CALLBACK pending_transfer;
    AUDIO_IRQ_CALLBACK irq;
} AUDIO_DEVICE_CALLBACK_STATE;

extern AUDIO_DEVICE_CALLBACK_STATE audio_device_callbacks;
AUDIO_DEVICE_CALLBACK audio_transfer_set_callback(AUDIO_DEVICE_CALLBACK callback);
AUDIO_IRQ_CALLBACK audio_irq_set_callback(AUDIO_IRQ_CALLBACK callback);
void audio_music_interrupt(void);
uint32 audio_spu_write(const void *source, uint32 byte_count);
void audio_spu_complete(void);

typedef uint32 (*AUDIO_TRANSFER_CALLBACK)(uint32 token);

typedef struct AUDIO_TRANSFER_REQUEST
{
    uint32 spu_address;
    uint32 size;
    /* Borrow the resource bytes until completion or cancellation */
    uint8 *payload;
    AUDIO_TRANSFER_CALLBACK callback;
    uint32 token;
} AUDIO_TRANSFER_REQUEST;

typedef struct AUDIO_TRANSFER_STATE
{
    AUDIO_TRANSFER_REQUEST entries[8];
    volatile uint32 write_idx;
    AUDIO_DEVICE_CALLBACK saved_callback;
    volatile uint32 enabled;
    uint32 saved_mode;
    volatile uint32 busy;
    volatile uint32 read_idx;
    volatile uint32 dispatching;
    volatile uint32 upload_done;
} AUDIO_TRANSFER_STATE;

extern AUDIO_TRANSFER_STATE audio_transfer_state;

uint32 audio_transfer_init(void);
void audio_transfer_close(void);

uint32 audio_transfer_enqueue(const AUDIO_TRANSFER_REQUEST *request, uint32 locked);

uint32 audio_transfer_upload(uint32 size, uint8 *payload, uint32 payload_bytes, AUDIO_TRANSFER_CALLBACK callback, uint32 argument, uint32 mode);
uint32 complete_transfer_stream(uint32 unused);

typedef struct AUDIO_BANK_STATE
{
    uint32 count;
    /* Borrow live resource headers until the slot is unloaded */
    uint8 **slots;
} AUDIO_BANK_STATE;

extern AUDIO_BANK_STATE audio_bank_state;

uint32 audio_bank_load(uint8 *bank_data, uint8 *payload, uint32 payload_bytes, uint32 slot, AUDIO_TRANSFER_CALLBACK callback, uint32 token, uint32 mode);
void audio_bank_unload(uint32 idx);
uint32 audio_banks_clear(void);
uint8 *audio_bank_find_entry(uint8 *bank, uint32 idx);
uint32 audio_bank_sample_pitch(sint32 bank_idx, uint32 sample_idx, uint32 variant_idx);

void audio_init_spu(void);
uint32 audio_init(uint32 bank_count, uint32 voice_count);
uint32 audio_close(void);
uint32 audio_set_cd_volume(uint32 left, uint32 right);
void audio_reset_spu_voices(void);

uint32 audio_configure_reverb(uint32 enabled);

typedef struct AUDIO_PREFERENCES
{
    uint32 levels[7];
    uint8 music_enabled[18];
    uint8 sound_mode;
} AUDIO_PREFERENCES;

extern AUDIO_PREFERENCES audio_preferences;

uint32 spu_setup(uint32 voice, const AUDIO_VOICE_SETUP *setup);
void spu_set_cd_volume(sint16 left, sint16 right);

#endif
