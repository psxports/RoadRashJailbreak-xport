#ifndef RACE_AUDIO_H
#define RACE_AUDIO_H

#include "xport.h"
#include "common.h"
#include "actors.h"

typedef struct RACE_AUDIO_HEADER
{
    uint8 *volatile data;
    HEAP_BLOCK *reservation;
    uint32 bytes;
} RACE_AUDIO_HEADER;

typedef struct RACE_AUDIO_BANK_STATE
{
    volatile uint32 common;
    volatile uint32 vehicles;
    volatile uint32 cues;
    volatile uint32 selected_vehicle_sample;
    volatile uint32 ready;
    RACE_AUDIO_HEADER common_header;
    RACE_AUDIO_HEADER vehicles_header;
    RACE_AUDIO_HEADER cues_header;
} RACE_AUDIO_BANK_STATE;

typedef struct RACE_AUDIO_SLOT
{
    volatile uint32 bank;
    volatile uint32 identifier;
    volatile uint32 state;
    volatile uint32 candidates[2];
    volatile uint32 samples[2];
    RACE_AUDIO_HEADER header;
} RACE_AUDIO_SLOT;

typedef struct RACE_AUDIO_CUE_STATE
{
    volatile uint32 handle;
    volatile uint32 deadline;
    volatile uint32 ready;
    volatile uint32 slot;
    volatile uint32 blocked;
    volatile uint32 blocked_until;
} RACE_AUDIO_CUE_STATE;

typedef struct RACE_AUDIO_SLOT_STATE
{
    volatile uint32 tags[9];
    RACE_AUDIO_SLOT slots[9];
    RACE_AUDIO_CUE_STATE cue;
    volatile uint32 split_screen_voice;
    volatile uint32 player_stream_pending;
    volatile uint32 alternate_side;
} RACE_AUDIO_SLOT_STATE;

extern RACE_AUDIO_SLOT_STATE race_audio_slot_state;
extern RACE_AUDIO_BANK_STATE race_audio_banks;

uint32 race_audio_load(void);
uint32 race_audio_release(void);

uint32 race_audio_select_vehicle_sample(uint32 mode);

uint32 race_audio_slot_load(uint8 *record, uint32 record_bytes, uint32 identifier, uint32 owner_token);

uint32 race_audio_slots_init(void);
uint32 race_audio_play_cue(uint32 mode);
uint32 race_audio_start_player_stream(void);

uint32 race_audio_init(void);
uint32 race_audio_close(void);

uint32 race_audio_start_split_screen_voice(void);

struct RIDER_ACTOR;

typedef struct RACE_AUDIO_PLAYER_PROFILE
{
    uint32 pitch_limit;
    uint32 engaged_offset;
    uint32 free_offset;
    uint32 pair_pitch_scale;
    uint32 pair_pitch_shift;
} RACE_AUDIO_PLAYER_PROFILE;

typedef struct RACE_AUDIO_PLAYER
{
    struct RIDER_ACTOR *volatile actor;
    volatile uint8 active;
    volatile uint32 bank;
    RACE_AUDIO_HEADER header;
    volatile uint32 engine_voice;
    volatile uint32 engine_alt_voice;
    volatile uint32 engine_idle_voice;
    volatile uint32 paired_voice[2];
    volatile uint32 effect_voice[2];
    const RACE_AUDIO_PLAYER_PROFILE *volatile profile;
    volatile uint32 pitch;
    volatile uint32 pitch_target;
    volatile uint32 pitch_step;
    volatile uint32 engine_scale;
    volatile uint32 pair_offset;
    volatile uint32 slide_scale;
    volatile uint32 skid_scale;
    volatile uint32 quiet_frames;
    volatile uint32 motion_scale;
    volatile sint32 effect_sample[2];
    volatile uint32 collision_frames;
    volatile uint32 mix;
    volatile uint32 mix_target;
    volatile uint32 mix_step;
    volatile uint32 last_gear;
    volatile uint32 level;
    volatile uint32 pan;
    volatile uint32 pitch_ratio;
    volatile uint32 pending_effects;
} RACE_AUDIO_PLAYER;

typedef struct RACE_AUDIO_PLAYER_STATE
{
    RACE_AUDIO_PLAYER *items;
    uint32 capacity;
    volatile uint32 selector;
    volatile uint32 gear_scale[10];
} RACE_AUDIO_PLAYER_STATE;

extern RACE_AUDIO_PLAYER_STATE race_audio_players;

uint32 race_audio_players_configure(void);
uint32 race_audio_player_stop(uint32 player);
uint32 race_audio_player_reset(uint32 player);

uint32 race_audio_players_tick(void);
uint32 race_audio_player_update_engine(uint32 player_index);
void race_audio_player_update_effects(uint32 player_index);

void race_audio_player_reset_effects(uint32 player_idx, uint32 mark_pending);

typedef struct RACE_AUDIO_DELAYED_SOUND
{
    volatile uint32 sample;
    struct RIDER_ACTOR *volatile actor;
    volatile uint32 frames;
} RACE_AUDIO_DELAYED_SOUND;

typedef struct RACE_AUDIO_DELAY_STATE
{
    RACE_AUDIO_DELAYED_SOUND sounds[2][2];
} RACE_AUDIO_DELAY_STATE;

extern RACE_AUDIO_DELAY_STATE race_audio_delayed_state;

void race_audio_queue_delayed(struct RIDER_ACTOR *actor, uint32 sample, uint32 frames, uint32 listener);

struct MODEL_BINDING;

typedef struct RACE_AUDIO_SPATIAL_VOICE
{
    volatile uint16 actor_id;
    volatile uint32 active;
    volatile uint32 kind;
    volatile sint32 x;
    volatile sint32 z;
    volatile sint32 velocity_x;
    volatile sint32 velocity_z;
    volatile uint32 pitch;
    volatile uint32 handle;
    volatile uint32 expires;
    volatile uint32 sound_slot;
} RACE_AUDIO_SPATIAL_VOICE;

typedef struct RACE_AUDIO_LISTENER
{
    volatile uint32 heading;
    volatile sint32 x;
    volatile sint32 z;
    volatile sint32 velocity_x;
    volatile sint32 velocity_z;
    volatile uint32 pan;
    volatile uint32 steering_mode;
    volatile uint32 last_angle;
    volatile uint32 cd_level;
    volatile uint32 primary_count;
    volatile uint32 secondary_count;
    volatile uint32 secondary_busy;
} RACE_AUDIO_LISTENER;

typedef struct RACE_AUDIO_SPATIAL_STATE
{
    RACE_AUDIO_LISTENER *listeners;
    RACE_AUDIO_SPATIAL_VOICE *voices[2];
    uint16 voice_tick_hi[RIDER_ACTOR_LIMIT];
    uint32 selection_step;
    uint32 last_throttled_sound_tick;
} RACE_AUDIO_SPATIAL_STATE;

extern RACE_AUDIO_SPATIAL_STATE race_audio_spatial;

uint32 race_audio_spatial_stop(uint32 voice_idx, uint32 listener_idx);

uint32 race_audio_start_status_voice(uint32 listener_idx);
uint32 race_audio_stop_status_voice(uint32 listener_idx);

uint32 race_audio_play_throttled(uint32 listener_idx, uint32 sound_offset, sint32 sound_x, sint32 sound_z);

uint32 actor_play_collision_sound(sint32 x, sint32 z, const struct MODEL_BINDING *model, uint32 active);

uint32 race_audio_contact_sound(sint32 geometry_kind);
uint32 race_audio_update(void);

sint32 race_audio_measure(uint32 listener_idx, sint32 x, sint32 z, sint32 source_velocity_x, sint32 source_velocity_z, uint32 *level_out, uint32 *pan_out, uint32 *pitch_ratio_out, uint32 distance_shift);
uint32 race_audio_play_positioned_sound(sint32 x, sint32 z, uint32 sound, uint32 handle);
void rider_play_voice(struct RIDER_ACTOR *rider, uint32 mode);

#endif
