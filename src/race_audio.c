#include <stdlib.h>
#include <stddef.h>
#include <string.h>

#include "race_audio.h"
#include "audio.h"
#include "xport.h"
#include "rider.h"
#include "session.h"
#include "common.h"
#include "psx.h"
#include "rider_body.h"
#include "effects.h"
#include "resource_stream.h"
#include "resource_io.h"
#include "animation.h"
#include "actors.h"
#include "runtime.h"
#include "collision.h"
#include "geometry.h"
#include "passing_actors.h"
#include "traffic.h"
#include "model.h"
#include "race.h"
#include "camera.h"

static uint32 start_player(uint32 player_index);

RACE_AUDIO_PLAYER_STATE race_audio_players;
static const RACE_AUDIO_PLAYER_PROFILE profiles[3] = {
    {3389, 224, 128, 65536,  3},
    {2930, 480, 320, 121858, 2},
    {2048, 432, 304, 251316, 2},
};

uint32 race_audio_player_stop(uint32 player)
{
    uint32 handle;
    RACE_AUDIO_PLAYER *block;
    FUNCTION_MARKER(0x800632B4, "RASHCDI.BIN");
    block = race_audio_players.items + player;
    if (!block->active)
        return 0;
    audio_voice_stop(block->engine_alt_voice);
    audio_voice_stop(block->engine_idle_voice);
    audio_voice_stop(block->paired_voice[1]);
    audio_voice_stop(block->paired_voice[0]);
    audio_voice_stop(block->engine_voice);
    audio_voice_stop(block->effect_voice[0]);
    audio_voice_stop(block->effect_voice[1]);
    handle = block->paired_voice[0];
    block->active = 0;
    return audio_voice_set_pitch_lfo(handle, 0);
}

uint32 race_audio_players_configure(void)
{
    SESSION_STATE *session = cur_session;
    uint32 player_count = session->player_count;
    uint32 player_idx;
    FUNCTION_MARKER(0x8001654C, "SLUS_010.53");
    for (player_idx = 0; player_idx < player_count; ++player_idx)
    {
        RIDER_ACTOR *rider = rider_actor_roots.players[player_idx];
        RACE_AUDIO_PLAYER *player_audio = race_audio_players.items + player_idx;
        XASSERT(rider);

        RIDER_PHYSICS *physics = rider->physics;
        const RACE_AUDIO_PLAYER_PROFILE *profile;
        uint32 gear_idx;
        sint32 gear_force, slide_threshold, scaled_angular_limit;
        uint32 reciprocal_denominator;
        uint32 reciprocal;
        player_audio->actor = rider;
        profile = &profiles[session->rider[player_idx] / 9];
        player_audio->profile = profile;
        for (gear_idx = 0; gear_idx < 10; ++gear_idx)
        {
            gear_force = ((uint32)fixed_mul(physics->engine_force_scale, physics->gear_ratios[gear_idx]));
            if (gear_force)
            {
                reciprocal_denominator = (gear_force >> 1) + ((gear_force - 2) >> 31);
                reciprocal = (reciprocal_denominator ? 0x80000000 / reciprocal_denominator : 0xFFFFFFFF);
                race_audio_players.gear_scale[gear_idx] = (uint32)fixed_mul(physics->gear_ratios[0], reciprocal);
            }
        }
        reciprocal_denominator = ((sint32)physics->rpm_max >> 1) + (((sint32)physics->rpm_max - 2) >> 31);
        reciprocal = (reciprocal_denominator ? 0x80000000 / reciprocal_denominator : 0xFFFFFFFF);
        player_audio->engine_scale = (uint32)fixed_mul(profile->pitch_limit << 4, reciprocal);
        slide_threshold = physics->slide_speed_threshold;
        reciprocal_denominator = (slide_threshold >> 2) + (((slide_threshold >> 1) - 2) >> 31);
        player_audio->slide_scale = (reciprocal_denominator ? 0x80000000 / reciprocal_denominator : 0xFFFFFFFF);
        reciprocal_denominator = (slide_threshold >> 3) + (((slide_threshold >> 2) - 2) >> 31);
        player_audio->skid_scale = (reciprocal_denominator ? 0x80000000 / reciprocal_denominator : 0xFFFFFFFF);
        scaled_angular_limit = (((sint32)physics->angular_speed_limit) >> 2) + (((sint32)physics->angular_speed_limit) >> 1);
        reciprocal_denominator = (scaled_angular_limit >> 1) + ((scaled_angular_limit - 2) >> 31);
        player_audio->motion_scale = (reciprocal_denominator ? 0x80000000 / reciprocal_denominator : 0xFFFFFFFF);
    }
    return 0;
}

uint32 race_audio_player_reset(uint32 player)
{
    RACE_AUDIO_PLAYER *voices;
    RACE_AUDIO_LISTENER *settings;
    RACE_AUDIO_SPATIAL_VOICE **table;
    uint32 index = 0;
    uint32 more_voices;
    uint32 voice_count;
    FUNCTION_MARKER(0x80063448, "RASHCDI.BIN");
    settings = race_audio_spatial.listeners;
    voices = race_audio_players.items + player;
    voices->engine_voice = 0xFFFFFFFF;
    voices->engine_alt_voice = 0xFFFFFFFF;
    voices->engine_idle_voice = 0xFFFFFFFF;
    voices->effect_voice[0] = 0xFFFFFFFF;
    voices->effect_voice[1] = 0xFFFFFFFF;
    voices->bank = 0xFFFFFFFF;
    settings += player;
    settings->last_angle = 0xFFFFFFFF;
    table = &race_audio_spatial.voices[player];
    voice_count = settings->primary_count + settings->secondary_count;
    if ((sint32)voice_count <= 0)
        return voice_count;
    do
    {
        (*table)[index].actor_id = 224;
        ++index;
        more_voices = (sint32)index < (sint32)(settings->primary_count + settings->secondary_count);
    } while (more_voices);
    return more_voices;
}

uint32 race_audio_players_tick(void)
{
    FUNCTION_MARKER(0x80019990, "SLUS_010.53");
    if (session_state.initialized_groups & 4)
    {
        uint32 player_idx;
        RACE_AUDIO_PLAYER *player_audio;
        uint32 pitch_step;
        uint32 pitch;
        uint32 pitch_target;
        uint32 next_pitch;
        uint32 selected_pitch;
        uint32 mix_target;
        uint32 mix_step;
        uint32 mix;
        uint32 selected_mix;
        uint32 active;

        if (cur_session->player_count != 2)
        {
            player_idx = race_audio_players.selector;
            if (player_idx)
            {
                race_audio_players.selector = player_idx ^ 1;
                return audio_voices_flush();
            }
        }
        player_idx = race_audio_players.selector;
        player_audio = race_audio_players.items + player_idx;
        pitch_step = player_audio->pitch_step;
        pitch = player_audio->pitch;
        pitch_target = player_audio->pitch_target;
        next_pitch = pitch + pitch_step;
        selected_pitch = next_pitch;
        player_audio->pitch = next_pitch;
        if (((sint32)((next_pitch - pitch_target) * pitch_step)) >= 0)
            selected_pitch = pitch_target;
        mix_target = player_audio->mix_target;
        mix_step = player_audio->mix_step;
        mix = player_audio->mix;
        player_audio->pitch = selected_pitch;
        mix += mix_step;
        selected_mix = mix;
        player_audio->mix = mix;
        if (((sint32)((next_pitch - mix_target) * mix_step)) >= 0)
            selected_mix = mix_target;
        active = player_audio->active;
        player_audio->mix = selected_mix;
        if (active)
        {
            AUDIO_PLAY_PARAMS voice_params;
            RIDER_ACTOR *rider = player_audio->actor;
            XASSERT(rider);

            uint32 event_pan = player_audio->pan;
            uint32 engine_mix_mode = rider->motion.state_flags >> 9 & 1;
            uint32 adjusted_pitch;
            uint32 pitch_ratio;
            uint32 base_volume;
            uint32 voice_handle;
            const RACE_AUDIO_PLAYER_PROFILE *voice_profile;
            uint32 pair_pitch_shift;
            uint32 pair_pitch_offset;
            sint32 pair_volume_scale;

            voice_params.pan = event_pan;
            pitch = player_audio->pitch;
            adjusted_pitch = pitch + ((0 - engine_mix_mode) & ((sint32)pitch) >> 2);
            voice_params.pitch = adjusted_pitch;
            pitch_ratio = player_audio->pitch_ratio;
            voice_params.pitch = ((sint32)(adjusted_pitch * pitch_ratio)) >> 16;
            base_volume = player_audio->level;
            voice_params.volume = engine_mix_mode ? base_volume : (uint32)(((sint32)(base_volume * mix)) >> 7);
            audio_voice_update_alt(player_audio->engine_voice, &voice_params);
            if (player_audio->engine_alt_voice)
            {
                if (engine_mix_mode)
                {
                    voice_params.volume = base_volume;
                    voice_params.pitch = ((sint32)voice_params.pitch >> 1) + ((sint32)voice_params.pitch >> 2);
                }
                else
                    voice_params.volume = ((sint32)(base_volume * (127 - mix))) >> 7;
                voice_handle = player_audio->engine_alt_voice;
            }
            else
            {
                uint32 sample_pitch = audio_bank_sample_pitch(((sint32)player_audio->bank), 4, 0);

                pitch_ratio = player_audio->pitch_ratio;
                voice_params.volume = base_volume;
                voice_params.pitch = ((sint32)(pitch_ratio * sample_pitch)) >> 16;
                voice_handle = player_audio->engine_idle_voice;
            }
            audio_voice_update_alt(voice_handle, &voice_params);
            pair_volume_scale = ((sint32)player_audio->pitch) >> 4;
            if (pair_volume_scale >= 128)
                pair_volume_scale = 127;
            voice_params.volume = ((sint32)(base_volume * pair_volume_scale)) >> 7;
            voice_profile = player_audio->profile;
            uint32 pair_pitch = voice_params.pitch;
            pair_pitch = ((sint32)(pair_pitch * voice_profile->pair_pitch_scale)) >> 16;
            voice_params.pitch = pair_pitch;
            pitch_ratio = player_audio->pitch_ratio;
            voice_params.pitch = ((sint32)(pair_pitch * pitch_ratio)) >> 16;
            audio_voice_update_alt(player_audio->paired_voice[0], &voice_params);
            voice_params.volume = 0;
            voice_profile = player_audio->profile;
            pitch = player_audio->pitch;
            pair_pitch_shift = voice_profile->pair_pitch_shift;
            pair_pitch_offset = player_audio->pair_offset;
            uint32 shifted_pair_pitch = (((sint32)pitch) >> (pair_pitch_shift & 31)) + pair_pitch_offset;
            voice_params.pitch = shifted_pair_pitch;
            pitch_ratio = player_audio->pitch_ratio;
            voice_params.pitch = ((sint32)(shifted_pair_pitch * pitch_ratio)) >> 16;
            audio_voice_update_alt(player_audio->paired_voice[1], &voice_params);
        }
        race_audio_players.selector = race_audio_players.selector ^ 1;
    }
    return audio_voices_flush();
}

static uint32 start_player(uint32 player_index)
{
    RACE_AUDIO_PLAYER *player_audio = race_audio_players.items + player_index;
    RIDER_ACTOR *rider;
    uint32 level_out;
    uint32 pan_out;
    AUDIO_PLAY_PARAMS parameters;
    uint32 engine_voice, paired_voice1;
    uint32 paired_voice0;
    uint32 was_active, idle_voice;
    sint32 engine_level;
    uint32 pan;

    FUNCTION_MARKER(0x800167A4, "SLUS_010.53");
    was_active = player_audio->active;
    if (was_active)
        return was_active;
    rider = player_audio->actor;
    XASSERT(rider);

    race_audio_measure(player_index, rider->motion.spatial.position.x, rider->motion.spatial.position.z, 0, 0, &level_out, &pan_out, NULL, 0);
    engine_level = fixed_mul_low_asr(level_out, ((sint32)audio_level_state.level[0]), 7);
    pan = pan_out;
    parameters.pitch = fixed_mul_low_asr(((sint32)player_audio->pitch), ((sint32)player_audio->pitch_ratio), 16);
    parameters.volume = fixed_mul_low_asr(engine_level, ((sint32)player_audio->mix), 7);
    parameters.pan = pan;
    engine_voice = audio_bank_play(player_audio->bank, 0, 0, 1, &parameters);
    player_audio->engine_voice = engine_voice;
    parameters.volume = 0;
    paired_voice0 = audio_bank_play(player_audio->bank, 3, 0, 1, &parameters);
    player_audio->paired_voice[0] = paired_voice0;
    audio_voice_set_pitch_lfo(paired_voice0, 1);
    parameters.pitch = 128;
    paired_voice1 = audio_bank_play(player_audio->bank, 2, 0, 1, &parameters);
    player_audio->paired_voice[1] = paired_voice1;
    if ((player_audio->paired_voice[0] >> 27) - (paired_voice1 >> 27) != 1)
    {
        audio_voice_stop(paired_voice1);
        audio_voice_stop(player_audio->paired_voice[0]);
        audio_voice_set_pitch_lfo(player_audio->paired_voice[0], 0);
        player_audio->paired_voice[1] = UINT32_MAX;
        player_audio->paired_voice[0] = UINT32_MAX;
    }
    parameters.pitch = UINT32_MAX;
    parameters.volume = fixed_mul_low_asr(engine_level, 127 - ((sint32)player_audio->mix), 7);
    idle_voice = audio_bank_play(player_audio->bank, 4, 0, 1, &parameters);
    player_audio->engine_idle_voice = idle_voice;
    player_audio->engine_alt_voice = 0;
    player_audio->pitch_step = 0;
    player_audio->mix_step = 0;
    player_audio->pending_effects = 0;
    player_audio->quiet_frames = 0;
    player_audio->effect_voice[0] = 0;
    player_audio->effect_voice[1] = 0;
    player_audio->effect_sample[0] = -1;
    player_audio->effect_sample[1] = -1;
    player_audio->collision_frames = 0;
    player_audio->active = 1;
    player_audio->pitch_target = player_audio->pitch;
    player_audio->mix_target = player_audio->mix;
    player_audio->level = (uint32)engine_level;
    player_audio->pan = pan;
    return idle_voice;
}

uint32 race_audio_player_update_engine(uint32 player_index)
{
    RACE_AUDIO_PLAYER *player_audio = race_audio_players.items + player_index;
    RIDER_ACTOR *rider = player_audio->actor;
    XASSERT(rider);

    RIDER_BODY_STATE *body = rider->motion.body;
    XASSERT(body);

    uint32 spatial_volume;
    uint32 spatial_pan;
    uint32 spatial_pitch_ratio;
    AUDIO_PLAY_PARAMS parameters;
    uint32 body_mode = body->mode;
    sint32 engine_pitch;
    sint32 drive_mix_level;
    sint32 volume;
    uint32 pan;
    sint32 pitch_ratio;
    sint32 gear;
    sint32 previous_gear;
    uint32 voice_handle;
    const RACE_AUDIO_PLAYER_PROFILE *profile;
    sint32 drive_variant;

    FUNCTION_MARKER(0x800169D0, "SLUS_010.53");
    engine_pitch = (sint32)fixed_mul(((sint32)rider->controls.engine_rpm) >> 4, ((sint32)player_audio->engine_scale));
    if (body_mode >= 3 || !((uint16)body->action_selection))
        engine_pitch = 0;
    drive_mix_level = 0;
    if (body_mode < 2)
    {
        sint32 drive_mix = (sint32)fixed_mul(rider->controls.drive_command, ((sint32)race_audio_players.gear_scale[((sint8)rider->pose.gear)])) >> 9;

        drive_mix_level = drive_mix < 127 ? drive_mix : 127;
    }
    race_audio_measure(player_index, rider->motion.spatial.position.x, rider->motion.spatial.position.z, rider->motion.spatial.movement.x, rider->motion.spatial.movement.z, &spatial_volume, &spatial_pan, &spatial_pitch_ratio, 0);
    volume = fixed_mul_low_asr(spatial_volume, ((sint32)audio_level_state.level[0]), 7);
    pan = spatial_pan;
    pitch_ratio = spatial_pitch_ratio;
    player_audio->level = (uint32)volume;
    player_audio->pan = pan;
    player_audio->pitch_ratio = (uint32)pitch_ratio;
    if (engine_pitch < 896)
    {
        engine_pitch = 896;
        if (!player_audio->engine_idle_voice)
        {
            parameters.pitch = fixed_mul_low_asr(pitch_ratio, (sint32)audio_bank_sample_pitch(((sint32)player_audio->bank), 4, 0), 16);
            parameters.volume = fixed_mul_low_asr(volume, 127 - ((sint32)player_audio->mix), 7);
            parameters.pan = pan;
            voice_handle = audio_bank_play(player_audio->bank, 4, 0, 1, &parameters);
            player_audio->engine_idle_voice = voice_handle;
            audio_voice_stop(player_audio->engine_alt_voice);
            player_audio->engine_alt_voice = 0;
        }
    }
    else
    {
        if (!player_audio->engine_alt_voice)
        {
            parameters.pitch = fixed_mul_low_asr(((sint32)player_audio->pitch), pitch_ratio, 16);
            parameters.volume = fixed_mul_low_asr(volume, 127 - ((sint32)player_audio->mix), 7);
            parameters.pan = pan;
            voice_handle = audio_bank_play(player_audio->bank, 1, 0, 1, &parameters);
            player_audio->engine_alt_voice = voice_handle;
            audio_voice_stop(player_audio->engine_idle_voice);
            player_audio->engine_idle_voice = 0;
        }
        if (rider->motion.spatial.collision.material - 1 >= 2u)
        {
            engine_pitch += (101 * (sint32)(runtime_frame_sample() & 0xFFu)) >> 8;
            drive_mix_level += (11 * (sint32)(runtime_frame_sample() & 0xFFu)) >> 8;
        }
    }
    profile = player_audio->profile;
    if (((sint32)rider->controls.drive_command) < ((sint32)rider->controls.drive_limit) >> 1 && !(rider->motion.state_flags & 0x20))
    {
        player_audio->pair_offset = profile->free_offset;
        drive_variant = 0;
    }
    else
    {
        player_audio->pair_offset = profile->engaged_offset;
        drive_variant = 1;
    }
    audio_voice_set_offset((uint32)drive_variant << 7, player_audio->paired_voice[1]);
    sint32 motion_variant = 0;
    if (rider->motion.state_flags & 0x200)
        motion_variant = 4;
    else if (rider->motion.state_flags & 0x20)
        motion_variant = 2;
    audio_voice_set_offset((uint32)motion_variant << 7, player_audio->paired_voice[0]);
    previous_gear = player_audio->last_gear;
    gear = (sint8)rider->pose.gear;
    if (previous_gear < gear)
        engine_pitch += 512;
    else if (previous_gear > gear)
    {
        engine_pitch -= 512;
        drive_mix_level += 96;
        if (drive_mix_level >= 127)
            drive_mix_level = 126;
    }
    player_audio->last_gear = (uint32)gear;
    if (engine_pitch > (sint32)profile->pitch_limit)
        engine_pitch = profile->pitch_limit;
    if (!player_audio->active)
        return start_player(player_index);
    player_audio->pitch_target = (uint32)engine_pitch;
    player_audio->mix_target = (uint32)drive_mix_level;
    player_audio->pitch_step = (uint32)((engine_pitch - ((sint32)player_audio->pitch)) >> 1);
    drive_mix_level = (drive_mix_level - ((sint32)player_audio->mix)) >> 1;
    player_audio->mix_step = (uint32)drive_mix_level;
    return drive_mix_level;
}

void race_audio_player_update_effects(uint32 player_index)
{
    sint32 collision_volume;
    sint32 skid_volume;
    sint32 brake_volume;

    sint32 steer_angle;

    sint32 body_height_delta;

    sint32 heading_angle;

    RACE_AUDIO_PLAYER *player_audio = race_audio_players.items + player_index;
    RIDER_ACTOR *rider = player_audio->actor;
    XASSERT(rider);

    RIDER_BODY_STATE *body = rider->motion.body;
    XASSERT(body);

    AUDIO_PLAY_PARAMS parameters;
    sint32 primary_volume = 0;
    sint32 secondary_volume = 0;
    sint32 primary_sample = -1;
    sint32 secondary_sample = -1;
    sint32 pending_effects = player_audio->pending_effects;
    uint32 alternate_surface_samples = rider->motion.spatial.collision.material - 1 >= 2u;
    sint32 effect_level;
    uint32 pan = ((sint32)player_audio->pan);
    uint32 handle;

    FUNCTION_MARKER(0x80016E4C, "SLUS_010.53");
    if (pending_effects > 0)
    {
        if (pending_effects & 1)
        {
            sint32 rider_speed = rider->motion.spatial.speed;
            sint32 rider_height_delta = rider->motion.spatial.position.y - rider->motion.spatial.collision.origin.y;

            primary_volume = rider_speed > 0x7FFFF ? 127 : rider_speed >> 12;
            if (((sint32)(rider_height_delta < 0 ? (0 - ((uint32)rider_height_delta)) : (uint32)rider_height_delta)) >= 0x4000)
                primary_sample = -1;
            else if (alternate_surface_samples)
                primary_sample = (steer_angle = rider->dynamics.steer_angle, (sint32)(steer_angle < 0 ? (0 - ((uint32)steer_angle)) : (uint32)steer_angle)) >= 0x4001 ? 18 : 16;
            else
                primary_sample = (steer_angle = rider->dynamics.steer_angle, (sint32)(steer_angle < 0 ? (0 - ((uint32)steer_angle)) : (uint32)steer_angle)) >= 0x4001 ? 17 : 12;
            if (rider_speed <= 0x7FFF)
            {
                primary_sample = -1;
                pending_effects &= ~1;
                player_audio->pending_effects = (uint32)pending_effects;
            }
        }
        if (pending_effects & 2)
        {
            sint32 body_speed = body->spatial.speed;

            secondary_volume = body_speed > 0x7FFFF ? 127 : body_speed >> 12;
            secondary_sample = 19 + (rider->motion.spatial.surface_contact.state.flags & 1 || (sint8)rider->motion.spatial.collision.material >= 3);
            if (body->flags & 0x40000000 && (body_height_delta = body->spatial.position.y - body->spatial.collision.origin.y, (sint32)(body_height_delta < 0 ? (0 - ((uint32)body_height_delta)) : (uint32)body_height_delta)) >= 0x4000)
                secondary_sample = -1;
            if (player_audio->effect_sample[1] < 0 && secondary_sample >= 0)
                race_audio_play_positioned_sound(body->spatial.position.x, body->spatial.position.z, ((uint8)rider->motion.spatial.collision.material) == 4 ? 102 : 55, 0);
            if (body_speed <= 0x7FFF)
            {
                secondary_sample = -1;
                pending_effects &= ~2;
                player_audio->pending_effects = (uint32)pending_effects;
            }
        }
    }
    else if (!(rider->motion.mode_flags & 0x400))
    {
        uint32 model_effect_flags = rider->motion.model.flags >> 25 & 3;
        sint32 drive_slip = rider->dynamics.drive_slip;

        if (model_effect_flags || player_audio->collision_frames)
        {
            primary_sample = 17;
            if (model_effect_flags)
                player_audio->collision_frames = 4;
            else
                player_audio->collision_frames = player_audio->collision_frames - 1;
            primary_volume = (collision_volume = 32 * ((sint32)player_audio->collision_frames), ((collision_volume < 0) ? 0 : (collision_volume < 128 ? collision_volume : 127)));
        }
        if (drive_slip > 73727)
        {
            primary_volume = drive_slip >> 10;
            if ((steer_angle = rider->dynamics.steer_angle, (sint32)(steer_angle < 0 ? (0 - ((uint32)steer_angle)) : (uint32)steer_angle)) < 16385)
            {
                primary_sample = 13;
                if (primary_volume >= 128)
                    primary_volume = 127;
            }
            else
            {
                sint32 slide_volume = ((sint32)fixed_mul(((sint32)player_audio->slide_scale), (heading_angle = rider->dynamics.heading_angle, (sint32)(heading_angle < 0 ? (0 - ((uint32)heading_angle)) : (uint32)heading_angle))) >> 9) - 32 + (random_next() & 63);
                sint32 skid_delta = (heading_angle = rider->dynamics.heading_angle, (sint32)(heading_angle < 0 ? (0 - ((uint32)heading_angle)) : (uint32)heading_angle)) - (((sint32)rider->physics->slide_speed_threshold) >> 1);

                primary_sample = 12;
                primary_volume = ((slide_volume < 0) ? 0 : (slide_volume < 128 ? slide_volume : 127));
                if (primary_volume >= 40)
                    player_audio->quiet_frames = 0;
                else
                {
                    uint32 quiet_frames_snapshot = player_audio->quiet_frames;

                    player_audio->quiet_frames = quiet_frames_snapshot + 1;
                    if (quiet_frames_snapshot >= 8)
                    {
                        player_audio->quiet_frames = 0;
                        primary_sample = -1;
                    }
                }
                if (skid_delta < 0)
                    skid_delta = 0;
                secondary_sample = 14;
                secondary_volume = (skid_volume = ((sint32)fixed_mul(((sint32)player_audio->skid_scale), skid_delta) >> 9) - 32 + (random_next() & 63), ((skid_volume < 0) ? 0 : (skid_volume < 128 ? skid_volume : 127)));
                player_audio->pitch = player_audio->pitch + secondary_volume;
                player_audio->pitch_target = player_audio->pitch_target + secondary_volume;
            }
        }
        else if (((sint32)rider->dynamics.brake_slip) > 51199)
        {
            primary_sample = 14;
            primary_volume = (brake_volume = (((sint32)rider->dynamics.brake_slip) - 51200) >> 7, ((brake_volume < 0) ? 0 : (brake_volume < 128 ? brake_volume : 127)));
        }
        if (alternate_surface_samples)
        {
            if (!player_audio->collision_frames)
            {
                if (primary_sample != 17)
                {
                    primary_sample = 16;
                    if (secondary_volume > primary_volume)
                        primary_volume = secondary_volume;
                }
            }
            secondary_sample = 15;
            secondary_volume = rider->motion.spatial.speed > 0xFFFFF ? 127 : rider->motion.spatial.speed >> 14;
        }
        if (body->mode - 1 >= 3)
            primary_volume = 0;
    }

    effect_level = fixed_mul_low_asr(((sint32)player_audio->level), ((sint32)audio_level_state.level[3]), 7);
    if (audio_level_state.suspended)
        effect_level = 0;
    parameters.pitch = fixed_mul_low_asr(((sint32)player_audio->pitch_ratio), (sint32)audio_bank_sample_pitch(((sint32)race_audio_banks.vehicles), primary_sample, 0), 16);
    parameters.volume = fixed_mul_low_asr(effect_level, primary_volume, 7);
    parameters.pan = pan;
    if (primary_sample == player_audio->effect_sample[0])
    {
        handle = player_audio->effect_voice[0];
        if (handle)
            audio_voice_update(handle, &parameters);
    }
    else
    {
        handle = player_audio->effect_voice[0];
        player_audio->effect_sample[0] = primary_sample;
        if (handle)
            audio_voice_stop(handle);
        if (primary_sample >= 0)
            player_audio->effect_voice[0] = audio_bank_play(race_audio_banks.vehicles, primary_sample, 0, 1, &parameters);
    }
    if (pending_effects)
    {
        uint32 level_out;
        uint32 pan_out;

        race_audio_measure(player_index, body->spatial.position.x, body->spatial.position.z, 0, 0, &level_out, &pan_out, NULL, 0);
        effect_level = fixed_mul_low_asr(level_out, ((sint32)audio_level_state.level[3]), 7);
        if (audio_level_state.suspended)
            effect_level = 0;
        pan = pan_out;
    }
    parameters.pitch = fixed_mul_low_asr(((sint32)player_audio->pitch_ratio), (sint32)audio_bank_sample_pitch(((sint32)race_audio_banks.vehicles), secondary_sample, 0), 16);
    parameters.volume = fixed_mul_low_asr(effect_level, secondary_volume, 7);
    parameters.pan = pan;
    if (secondary_sample == player_audio->effect_sample[1])
    {
        handle = player_audio->effect_voice[1];
        if (handle)
            audio_voice_update(handle, &parameters);
    }
    else
    {
        handle = player_audio->effect_voice[1];
        player_audio->effect_sample[1] = secondary_sample;
        if (handle)
            audio_voice_stop(handle);
        if (secondary_sample >= 0)
            player_audio->effect_voice[1] = audio_bank_play(race_audio_banks.vehicles, secondary_sample, 0, 1, &parameters);
    }
    if (rider->motion.state_flags & 0x18000000)
        effect_spawn_burst(&rider->motion.model, 1, 600, 0);
    else if (rider->motion.spatial.surface_contact.state.flags & 1 && ((sint16)((uint16)((uint32)rider->motion.spatial.speed >> 16))) >= 13)
        effect_spawn_splash(rider, 0);
    else if (((sint32)rider->dynamics.drive_slip) > 73727 && rider->motion.state_flags & 8)
        effect_spawn_splash(rider, 0);
    if (((sint32)rider->dynamics.brake_slip) > 73727 && rider->motion.state_flags & 4)
        effect_spawn_splash(rider, 2);
    return;
}

void race_audio_player_reset_effects(uint32 player_idx, uint32 mark_pending)
{
    FUNCTION_MARKER(0x80018440, "SLUS_010.53");
    RACE_AUDIO_PLAYER *players = race_audio_players.items;
    RACE_AUDIO_PLAYER *player_audio;
    if (!players)
        return;
    player_audio = players + player_idx;
    if (mark_pending)
    {
        player_audio->pending_effects = 7;
        return;
    }
    audio_voice_stop(player_audio->effect_voice[0]);
    audio_voice_stop(player_audio->effect_voice[1]);
    player_audio->effect_sample[0] = -1;
    player_audio->effect_sample[1] = -1;
    player_audio->pending_effects = 0;
}

RACE_AUDIO_DELAY_STATE race_audio_delayed_state;

void race_audio_queue_delayed(struct RIDER_ACTOR *actor, uint32 sample, uint32 frames, uint32 listener)
{
    RACE_AUDIO_DELAYED_SOUND *pending;
    FUNCTION_MARKER(0x80017B6C, "SLUS_010.53");
    pending = &race_audio_delayed_state.sounds[listener][sample == 0x6D];
    pending->sample = sample;
    pending->actor = actor;
    pending->frames = frames;
}

/* Serialized audio member following the common cache header */
typedef struct RACE_AUDIO_CACHE_HEADER
{
    uint32 candidates[2];
    uint8 bank[56];
} RACE_AUDIO_CACHE_HEADER;

typedef char race_audio_cache_header_size[sizeof(RACE_AUDIO_CACHE_HEADER) == 64 ? 1 : -1];

RACE_AUDIO_SLOT_STATE race_audio_slot_state;
RACE_AUDIO_BANK_STATE race_audio_banks;

uint32 race_audio_play_cue(uint32 mode)
{
    uint32 bank;
    uint32 sample;
    SESSION_STATE *state;
    uint32 volume;
    AUDIO_PLAY_PARAMS parameters;

    FUNCTION_MARKER(0x8001B244, "SLUS_010.53");
    if (mode == 4)
    {
        if (race_audio_slot_state.tags[6] != 23)
            return 0x800D0000;
        if (race_audio_slot_state.slots[6].state != 2)
            return 2;
        bank = race_audio_slot_state.slots[6].bank;
        sample = 0;
        race_audio_slot_state.cue.slot = 6;
        race_audio_slot_state.slots[6].state = 3;
        race_audio_slot_state.tags[6] = 4;
    }
    else
    {
        bank = race_audio_banks.cues;
        sample = mode;
        race_audio_slot_state.cue.slot = UINT32_MAX;
    }
    if (mode == 3)
    {
        uint32 cue_blocked = race_audio_slot_state.cue.blocked;
        if (cue_blocked)
            return cue_blocked;
    }
    if (race_audio_slot_state.cue.ready)
    {
        uint32 handle = race_audio_slot_state.cue.handle;

        if (handle)
            audio_voice_stop(handle);
        parameters.pan = 64;
        volume = audio_level_state.level[3];
        parameters.pitch = UINT32_MAX;
        parameters.volume = (sint32)((volume << 7) - volume) >> 7;
        uint32 cue_voice = audio_bank_play(bank, sample, 1, 1, &parameters);
        state = cur_session;
        race_audio_slot_state.cue.handle = cue_voice;
        uint32 cue_start_tick = state->race_ticks;
        race_audio_slot_state.cue.ready = 0;
        race_audio_slot_state.cue.deadline = cue_start_tick + 1500;
    }
    if (mode == 3)
    {
        state = cur_session;
        race_audio_slot_state.cue.blocked = 1;
        uint32 blocked_until = state->race_ticks;
        race_audio_slot_state.cue.ready = 1;
        blocked_until += 9000;
        race_audio_slot_state.cue.blocked_until = blocked_until;
        return blocked_until;
    }
    return 3;
}

static uint32 find(uint32 identifier)
{
    uint32 mode = 2, index, attempt = 0, tag, state, handle, current;
    RACE_AUDIO_SLOT *entry;
    FUNCTION_MARKER(0x8001A2E4, "SLUS_010.53");
    RACE_AUDIO_PLAYER *players = race_audio_players.items;
    if (players)
    {
        RIDER_ACTOR *actor = players->actor;
        if (actor)
        {
            if (rider_compute_race_rank(actor, 0) < 6)
                mode = 1;
        }
    }

    index = (9 * (((uint32)runtime_frame_sample()) & 255)) >> 8;

    do
    {
        tag = race_audio_slot_state.tags[index];

        if ((tag & 15) < 2)
            race_audio_slot_state.tags[index] = tag & 3 | mode << 4;
        if (race_audio_slot_state.tags[index] == (identifier & 255))
        {
            entry = &race_audio_slot_state.slots[index];
            if ((uint32)(uint8)entry->identifier >> 4 != (identifier & 255) >> 4)
                return index;
            state = entry->state;

            if (state >= 3)
            {
                handle = entry->bank;
                current = race_audio_banks.common;
                if (handle != current)
                    return index;
            }
            if (!state)
                return index;
        }
        ++index;
        if (((sint32)index) >= 9)
            index = 0;
        ++attempt;

    } while (((sint32)attempt) < 9);
    return UINT32_MAX;
}

uint32 race_audio_slots_init(void)
{
    SESSION_STATE *session = cur_session;
    uint32 race_mode = session->race_mode;
    uint32 player_count = session->player_count;
    uint32 sound_slot_idx;
    FUNCTION_MARKER(0x8001A424, "SLUS_010.53");
    race_audio_slot_state.tags[0] = 6;
    race_audio_slot_state.tags[1] = 0;
    race_audio_slot_state.tags[2] = 1;
    race_audio_slot_state.tags[3] = 4;
    race_audio_slot_state.tags[4] = 3;
    race_audio_slot_state.tags[5] = 11;
    race_audio_slot_state.tags[6] = 4;
    race_audio_slot_state.tags[7] = 255;
    race_audio_slot_state.tags[8] = 15;
    if (player_count == 2)
    {
        race_audio_slot_state.tags[7] = 22;
        race_audio_slot_state.tags[8] = 7;
    }
    if (race_mode == 33)
    {
        race_audio_slot_state.tags[1] = 7;
        race_audio_slot_state.tags[2] = 7;
        race_audio_slot_state.tags[3] = 7;
        race_audio_slot_state.tags[6] = 7;
    }
    if (race_mode & 1 && race_mode != 33)
    {
        race_audio_slot_state.tags[6] = 23;
        if (player_count == 1)
            race_audio_slot_state.tags[0] = 7;
        sint32 rider_count = actor_pool_state[0].active_count;
        if (rider_count >= 3)
        {
            XASSERT(actor_pool_state[0].capacity >= 3u);
        }
        if (rider_count < 3 || rider_actors[2].motion.descriptor.state.geometry_kind >= 9)
            race_audio_slot_state.tags[1] = 255;
        else
            race_audio_slot_state.tags[2] = 255;
        if (player_count == 1)
            race_audio_slot_state.tags[3] = 255;
    }
    for (sound_slot_idx = 0; sound_slot_idx < 9; ++sound_slot_idx)
    {
        RACE_AUDIO_SLOT *sound_slot = &race_audio_slot_state.slots[sound_slot_idx];
        if (!(race_audio_slot_state.tags[sound_slot_idx] & 8))
        {
            XASSERT(!sound_slot->header.data && !sound_slot->header.reservation);
            XASSERT((!sound_slot->header.data && !sound_slot->header.reservation));

            sound_slot->header.bytes = 56;
            sound_slot->header.reservation = heap_alloc(sound_slot->header.bytes, 0);
            if (sound_slot->header.reservation)
            {
                sound_slot->header.data = malloc(sound_slot->header.bytes);
                XASSERT(sound_slot->header.data);
                XASSERT(sound_slot->header.data);
            }
        }
        sound_slot->candidates[0] = 255;
        sound_slot->candidates[1] = 255;
    }
    if (((sint32)resource_stream_state.effects.handle) >= 0)
    {
        RESOURCE_STREAM *stream = &resource_stream_state.effects;
        if (race_mode == 33)
            stream->position = 0x23C000;
        else
        {
            uint32 stream_sample = runtime_frame_sample() & 0xFF;
            stream->position = ((133 * stream_sample) >> 8) << 14;
        }
        resource_stream_dispatch(stream, 7, 0, 0);
        if (race_mode & 1 && race_mode != 33)
        {
            stream->position = race_audio_slot_state.tags[2] == 255 ? 0x234000 : 0x238000;
            resource_stream_dispatch(stream, 1, 0, 0);
        }
        race_audio_slot_state.cue.handle = 0;
        race_audio_slot_state.cue.deadline = 0;
        race_audio_slot_state.cue.ready = 1;
        race_audio_slot_state.cue.blocked = 0;
        race_audio_slot_state.cue.blocked_until = 0;
        race_audio_slot_state.slots[5].bank = race_audio_banks.common;
        race_audio_slot_state.slots[5].identifier = 11;
        race_audio_slot_state.slots[5].state = 2;
        race_audio_slot_state.slots[5].candidates[0] = 11;
        race_audio_slot_state.slots[5].candidates[1] = 11;
        race_audio_slot_state.slots[5].samples[0] = 88;
        race_audio_slot_state.slots[5].samples[1] = 89;
        XASSERT(!race_audio_slot_state.slots[5].header.data && !race_audio_slot_state.slots[5].header.reservation);
        XASSERT((!race_audio_slot_state.slots[5].header.data && !race_audio_slot_state.slots[5].header.reservation));

        race_audio_slot_state.slots[5].header = (RACE_AUDIO_HEADER){0};
        race_audio_slot_state.player_stream_pending = 0;
        uint32 slot8_uses_common_bank = race_audio_slot_state.tags[8] == 15;
        if (slot8_uses_common_bank)
        {
            race_audio_slot_state.slots[8].bank = race_audio_banks.common;
            race_audio_slot_state.slots[8].identifier = 7;
            race_audio_slot_state.slots[8].state = 2;
            race_audio_slot_state.slots[8].candidates[0] = 15;
            race_audio_slot_state.slots[8].candidates[1] = 255;
            race_audio_slot_state.slots[8].samples[0] = 108;
            race_audio_slot_state.slots[8].samples[1] = 108;
            XASSERT(!race_audio_slot_state.slots[8].header.data && !race_audio_slot_state.slots[8].header.reservation);
            XASSERT((!race_audio_slot_state.slots[8].header.data && !race_audio_slot_state.slots[8].header.reservation));

            race_audio_slot_state.slots[8].header = (RACE_AUDIO_HEADER){0};
        }
        race_audio_slot_state.alternate_side = 0;
        return slot8_uses_common_bank ? 108 : 7;
    }
    return 0x800D0000;
}

uint32 race_audio_start_player_stream(void)
{
    SESSION_STATE *state = cur_session;

    FUNCTION_MARKER(0x8001B3C8, "SLUS_010.53");
    if (state->player_count >= 2)
        return 0;
    if (state->race_mode & 1)
        return 1;
    race_audio_slot_state.tags[0] = 7;
    resource_stream_state.effects.position = 0x230000;
    resource_stream_dispatch(&resource_stream_state.effects, 1, 1, 0);
    race_audio_slot_state.player_stream_pending = 1;
    race_audio_slot_state.slots[0].state = 4;
    return 4;
}

static uint32 race_audio_slot_loaded(uint32 handle)
{
    FUNCTION_MARKER(0x80016464, "SLUS_010.53");
    if (handle)
    {
        race_audio_slot_state.slots[handle >> 16 & 127].state = 2;
        return resource_cache_release_idx_locked(handle & 255);
    }
    race_audio_banks.ready = 1;
    return 1;
}

uint32 race_audio_slot_load(uint8 *record, uint32 record_bytes, uint32 identifier, uint32 owner_token)
{
    uint32 slot_idx;
    uint32 slot_state;
    SESSION_STATE *session;
    uint32 listener_count;
    uint32 listener_idx = 0;
    uint8 *bank_header;
    const RACE_AUDIO_CACHE_HEADER *file;
    uint32 slot;
    uint32 count;
    sint32 limit;
    uint32 prev_bank;
    uint32 completion_token;
    uint32 bank_handle;
    uint32 candidate0, candidate1;
    RACE_AUDIO_SPATIAL_VOICE *row;
    RACE_AUDIO_SLOT *entry;
    FUNCTION_MARKER(0x8001A0C0, "SLUS_010.53");
    slot_idx = find(identifier);
    if (((sint32)slot_idx) < 0)
        return 2;
    entry = &race_audio_slot_state.slots[slot_idx];
    slot_state = entry->state;
    if (slot_state == 3)
    {
        if ((identifier & 255) != 6 && (identifier & 255) != 22)
            return 2;
        session = cur_session;
        if (session->player_count)
        {
            do
            {
                RACE_AUDIO_LISTENER *listener_context = race_audio_spatial.listeners + listener_idx;
                slot = listener_context->primary_count;
                row = race_audio_spatial.voices[listener_idx] + slot;
                count = listener_context->secondary_count;
                limit = slot + count;
                while (((sint32)slot) < limit)
                {
                    session = cur_session;
                    uint32 actor_id = row->actor_id;
                    if (actor_id < session->player_count)
                    {
                        uint32 voice_kind = row->kind;
                        if (voice_kind == 2)
                        {
                            race_audio_spatial_stop(slot, listener_idx);
                        }
                    }
                    ++slot;
                    ++row;
                }
                listener_count = cur_session->player_count;
                ++listener_idx;
            } while (listener_idx < listener_count);
        }
    }
    prev_bank = entry->bank;
    entry->state = 1;
    if (((sint32)prev_bank) >= 0)
        audio_bank_unload(prev_bank);
    XASSERT(record != NULL && record_bytes >= sizeof(*file) && !((uintptr)record & 3u));
    XASSERT(!(!record || record_bytes < sizeof(*file) || ((uintptr)record & 3u)));

    file = (const RACE_AUDIO_CACHE_HEADER *)record;
    uint8 *header_data = entry->header.data;
    XASSERT(header_data && entry->header.bytes >= 56u);

    memory_copy_words(header_data, file->bank, 56);
    completion_token = owner_token;
    completion_token |= 0x80000000 | slot_idx << 16;
    bank_header = entry->header.data;
    prev_bank = entry->bank;
    bank_handle = audio_bank_load(bank_header, record + sizeof(*file), record_bytes - sizeof(*file), prev_bank, race_audio_slot_loaded, completion_token, 1);
    entry->bank = bank_handle;
    entry->identifier = identifier;
    candidate0 = file->candidates[0];
    entry->candidates[0] = candidate0;
    candidate1 = file->candidates[1];
    entry->samples[0] = 0;
    entry->samples[1] = 1;
    entry->candidates[1] = candidate1;
    return 1;
}

/* Eight little-endian records form the 96-byte RASHNZ_E.DAT directory */
typedef struct RACE_AUDIO_FILE_BANK
{
    uint32 payload_offset;
    uint32 header_bytes;
    uint32 sample_bytes;
} RACE_AUDIO_FILE_BANK;

typedef char race_audio_file_bank_size[sizeof(RACE_AUDIO_FILE_BANK) == 12 ? 1 : -1];

static sint32 race_audio_bank_read(uint32 handle, const RACE_AUDIO_FILE_BANK *bank, const RACE_AUDIO_HEADER *header, uint8 *scratch, uint32 scratch_bytes)
{
    uint32 bytes;
    uint8 *buffer;
    sint32 bank_id;
    FUNCTION_MARKER(0x80062D84, "RASHCDI.BIN");
    bytes = bank->header_bytes + bank->sample_bytes;
    buffer = header->data;
    if (!buffer)
        return -1;
    XASSERT(scratch && bank->header_bytes <= scratch_bytes && bank->sample_bytes <= scratch_bytes - bank->header_bytes);
    if (!scratch || bank->header_bytes > scratch_bytes || bank->sample_bytes > scratch_bytes - bank->header_bytes)
        return -1;
    uint32 read_idx = audio_transfer_state.read_idx, write_idx = audio_transfer_state.write_idx;
    XASSERT(read_idx < 8u && write_idx < 8u);

    uint32 queued = write_idx - read_idx & 7;
    /* The started request has already copied its source into SPU RAM */
    uint32 pending_begin = audio_transfer_state.busy && queued ? 1 : 0;
    for (uint32 idx = pending_begin; idx < queued; ++idx)
    {
        uintptr payload = (uintptr)audio_transfer_state.entries[read_idx + idx & 7].payload;
        uintptr begin = (uintptr)scratch;
        uint32 borrowed = payload >= begin && payload - begin < scratch_bytes;
        XASSERT(!borrowed);
        if (borrowed)
            return -1;
    }
    data_file_seek_handle(handle, bank->payload_offset + 96, 0);
    if ((sint32)data_file_read_bytes(handle, scratch, bytes) < (sint32)bytes)
        return -1;
    buffer = header->data;
    XASSERT(buffer && bank->header_bytes <= header->bytes);
    if (!buffer || bank->header_bytes > header->bytes)
        return -1;
    memory_copy_words(buffer, scratch, bank->header_bytes);
    race_audio_banks.ready = 0;
    buffer = header->data;
    XASSERT(buffer && bank->header_bytes <= header->bytes);
    if (!buffer || bank->header_bytes > header->bytes)
        return -1;
    bank_id = audio_bank_load(buffer, scratch + bank->header_bytes, bank->sample_bytes, 0xFFFFFFFF, race_audio_slot_loaded, 0, 1);
    if (bank_id > 0)
        while (!race_audio_banks.ready)
        {
            game_wait_events();
        }
    return bank_id;
}

uint32 race_audio_select_vehicle_sample(uint32 mode)
{
    FUNCTION_MARKER(0x80018DC8, "SLUS_010.53");
    uint32 sample_id;
    switch (mode)
    {
        case 1:
            sample_id = 21;
            break;
        case 2:
            sample_id = 22;
            break;
        case 4:
            sample_id = 23;
            break;
        case 5:
            sample_id = 24;
            break;
        default:
            sample_id = UINT32_MAX;
            break;
    }
    race_audio_banks.selected_vehicle_sample = sample_id;
    return sample_id;
}

uint32 race_audio_load(void)
{
    RACE_AUDIO_FILE_BANK banks[8];
    sint32 rider_group0;
    sint32 rider_group1 = 0;
    uint32 random_bank;
    SESSION_STATE *session;
    uint32 effects_file;
    uint32 bank_file;
    HEAP_BLOCK *scratch_reservation;
    uint8 *scratch;
    uint32 index;
    FUNCTION_MARKER(0x800627F8, "RASHCDI.BIN");
    XASSERT(cur_session->player_count == 1u || cur_session->player_count == 2u);

    rider_group0 = ((sint32)cur_session->rider[0]) / 9;
    audio_set_cd_volume(0, 0);
    audio_reset_spu_voices();
    audio_voices_stop_all();
    audio_voices_reset_pool();
    if (!race_audio_spatial.listeners)
    {
        race_audio_spatial.listeners = calloc(cur_session->player_count, sizeof(*race_audio_spatial.listeners));
        for (index = 0; index < cur_session->player_count; ++index)
        {
            race_audio_delayed_state.sounds[index][0] = (RACE_AUDIO_DELAYED_SOUND){0};
            race_audio_delayed_state.sounds[index][1] = (RACE_AUDIO_DELAYED_SOUND){0};
        }
    }
    if (!race_audio_players.items)
    {
        race_audio_players.capacity = cur_session->player_count;
        race_audio_players.items = calloc(race_audio_players.capacity, sizeof(*race_audio_players.items));
    }
    if (!race_audio_spatial.voices[0])
    {
        race_audio_spatial.voices[0] = calloc(8, sizeof(*race_audio_spatial.voices[0]));
    }
    session = cur_session;
    if (session->player_count == 1)
    {
        RACE_AUDIO_LISTENER *listeners = race_audio_spatial.listeners;
        listeners->pan = 64;
        listeners->primary_count = 5;
        listeners->secondary_count = 3;
        if (session->race_mode == 33)
        {
            uint32 secondary_count = listeners->secondary_count + 1;
            listeners->primary_count = listeners->primary_count - 1;
            listeners->secondary_count = secondary_count;
        }
        race_audio_player_reset(0);
    }
    else
    {
        if (!race_audio_spatial.voices[1])
        {
            race_audio_spatial.voices[1] = calloc(8, sizeof(*race_audio_spatial.voices[1]));
        }
        RACE_AUDIO_LISTENER *listeners = race_audio_spatial.listeners;
        listeners[1].pan = 127;
        listeners->pan = 0;
        listeners->primary_count = 3;
        listeners->secondary_count = 2;
        listeners[1].primary_count = 3;
        listeners[1].secondary_count = 2;
        race_audio_player_reset(0);
        race_audio_player_reset(1);
    }
    bank_file = data_file_open_device("DATA\\RASHNZ_E.DAT", data_file_service.default_device);
    if ((sint32)bank_file < 0)
        return bank_file;
    if (data_file_read_bytes(bank_file, banks, 96) != 96 || rider_group0 < 0 || rider_group0 >= 3)
    {
        data_file_close_handle(bank_file);
        return 0xFFFFFFFF;
    }
    uint32 common_header_bytes = cur_session->player_count == 1 ? banks[0].header_bytes : banks[1].header_bytes;
    XASSERT(!race_audio_banks.common_header.data && !race_audio_banks.common_header.reservation);
    XASSERT((!race_audio_banks.common_header.data && !race_audio_banks.common_header.reservation));

    race_audio_banks.common_header.bytes = common_header_bytes;
    race_audio_banks.common_header.reservation = heap_alloc(race_audio_banks.common_header.bytes, 0);
    if (race_audio_banks.common_header.reservation)
    {
        race_audio_banks.common_header.data = malloc(race_audio_banks.common_header.bytes);
        XASSERT(race_audio_banks.common_header.data);
        XASSERT(race_audio_banks.common_header.data);
    }
    XASSERT(!race_audio_banks.vehicles_header.data && !race_audio_banks.vehicles_header.reservation);
    XASSERT((!race_audio_banks.vehicles_header.data && !race_audio_banks.vehicles_header.reservation));

    race_audio_banks.vehicles_header.bytes = banks[2].header_bytes;
    race_audio_banks.vehicles_header.reservation = heap_alloc(race_audio_banks.vehicles_header.bytes, 0);
    if (race_audio_banks.vehicles_header.reservation)
    {
        race_audio_banks.vehicles_header.data = malloc(race_audio_banks.vehicles_header.bytes);
        XASSERT(race_audio_banks.vehicles_header.data);
        XASSERT(race_audio_banks.vehicles_header.data);
    }
    XASSERT(race_audio_players.items && race_audio_players.capacity >= 1u);

    XASSERT(!race_audio_players.items[0].header.data && !race_audio_players.items[0].header.reservation);
    XASSERT((!race_audio_players.items[0].header.data && !race_audio_players.items[0].header.reservation));

    race_audio_players.items[0].header.bytes = banks[(uint32)rider_group0 + 3].header_bytes;
    race_audio_players.items[0].header.reservation = heap_alloc(race_audio_players.items[0].header.bytes, 0);
    if (race_audio_players.items[0].header.reservation)
    {
        race_audio_players.items[0].header.data = malloc(race_audio_players.items[0].header.bytes);
        XASSERT(race_audio_players.items[0].header.data);
        XASSERT(race_audio_players.items[0].header.data);
    }
    session = cur_session;
    if (session->player_count == 2)
    {
        rider_group1 = ((sint32)session->rider[1]) / 9;
        if (rider_group1 < 0 || rider_group1 >= 3)
        {
            data_file_close_handle(bank_file);
            return 0xFFFFFFFF;
        }
        XASSERT(race_audio_players.capacity >= 2u);

        XASSERT(!race_audio_players.items[1].header.data && !race_audio_players.items[1].header.reservation);
        XASSERT((!race_audio_players.items[1].header.data && !race_audio_players.items[1].header.reservation));

        race_audio_players.items[1].header.bytes = banks[(uint32)rider_group1 + 3].header_bytes;
        race_audio_players.items[1].header.reservation = heap_alloc(race_audio_players.items[1].header.bytes, 0);
        if (race_audio_players.items[1].header.reservation)
        {
            race_audio_players.items[1].header.data = malloc(race_audio_players.items[1].header.bytes);
            XASSERT(race_audio_players.items[1].header.data);
            XASSERT(race_audio_players.items[1].header.data);
        }
    }
    random_bank = (((uint32)runtime_frame_sample() & 255) >> 7) + 6;
    if (cur_session->race_mode & 1)
    {
        XASSERT(!race_audio_banks.cues_header.data && !race_audio_banks.cues_header.reservation);
        XASSERT((!race_audio_banks.cues_header.data && !race_audio_banks.cues_header.reservation));

        race_audio_banks.cues_header.bytes = banks[random_bank].header_bytes;
        race_audio_banks.cues_header.reservation = heap_alloc(race_audio_banks.cues_header.bytes, 0);
        if (race_audio_banks.cues_header.reservation)
        {
            race_audio_banks.cues_header.data = malloc(race_audio_banks.cues_header.bytes);
            XASSERT(race_audio_banks.cues_header.data);
            XASSERT(race_audio_banks.cues_header.data);
        }
    }
    scratch_reservation = heap_alloc(0x40000, 0);
    if (!scratch_reservation)
    {
        data_file_close_handle(bank_file);
        return 0xFFFFFFFF;
    }
    scratch = malloc(0x40000);
    XASSERT(scratch);

    uint32 common_bank = race_audio_bank_read(bank_file, banks + (uint32)(cur_session->player_count == 1 ? 0 : 1), &race_audio_banks.common_header, scratch, 0x40000);
    race_audio_banks.common = common_bank;
    uint32 vehicle_bank = race_audio_bank_read(bank_file, banks + 2, &race_audio_banks.vehicles_header, scratch, 0x40000);
    race_audio_banks.vehicles = vehicle_bank;
    uint32 player_bank0 = race_audio_bank_read(bank_file, banks + (uint32)rider_group0 + 3, &race_audio_players.items[0].header, scratch, 0x40000);
    RACE_AUDIO_PLAYER *player_contexts = race_audio_players.items;
    session = cur_session;
    player_contexts->bank = player_bank0;
    if (session->player_count == 2)
    {
        uint32 player_bank1 = race_audio_bank_read(bank_file, banks + (uint32)rider_group1 + 3, &player_contexts[1].header, scratch, 0x40000);
        race_audio_players.items[1].bank = player_bank1;
    }
    if (cur_session->race_mode & 1)
    {
        uint32 cue_bank = race_audio_bank_read(bank_file, banks + random_bank, &race_audio_banks.cues_header, scratch, 0x40000);
        race_audio_banks.cues = cue_bank;
    }
    effects_file = data_file_open_device("DATA\\AUDTAUNT.STR", data_file_service.default_device);
    resource_stream_state.effects.handle = effects_file;
    resource_stream_state.effects.position = 0;
    resource_stream_state.effects.kind = 16;
    resource_stream_state.effects.origin = 0;
    resource_stream_state.effects.limit = data_file_get_size(effects_file);
    resource_stream_state.effects.flags = 1;
    for (index = 0; index < 9; ++index)
    {
        race_audio_slot_state.slots[index].bank = 0xFFFFFFFF;
        race_audio_slot_state.slots[index].identifier = 0xFFFFFFFF;
        race_audio_slot_state.slots[index].state = 0;
    }
    uint32 read_idx = audio_transfer_state.read_idx, write_idx = audio_transfer_state.write_idx;
    XASSERT(read_idx < 8u && write_idx < 8u);

    uint32 queued = write_idx - read_idx & 7;
    /* The started request has already copied its source into SPU RAM */
    uint32 pending_begin = audio_transfer_state.busy && queued ? 1 : 0;
    for (uint32 idx = pending_begin; idx < queued; ++idx)
    {
        uintptr payload = (uintptr)audio_transfer_state.entries[read_idx + idx & 7].payload;
        uintptr begin = (uintptr)scratch;
        uint32 borrowed = payload >= begin && payload - begin < 0x40000u;
        XASSERT(!borrowed);
    }
    heap_release(scratch_reservation);
    free(scratch);
    audio_configure_reverb(1);
    data_file_close_handle(bank_file);
    race_audio_slot_state.split_screen_voice = (uint32)0;
    audio_level_state.cycle_step = 2;
    uint32 default_level = (sint32)(7 * audio_level_scale[2]) >> 4;
    audio_level_state.level[2] = default_level;
    return default_level;
}

uint32 race_audio_release(void)
{
    uint32 player, slot, bank_id;
    uint8 *header_data;
    RACE_AUDIO_SPATIAL_VOICE **entry;
    RACE_AUDIO_LISTENER *block;
    FUNCTION_MARKER(0x80062E9C, "RASHCDI.BIN");
    if (race_audio_players.items)
    {
        XASSERT(race_audio_players.capacity >= 1u && race_audio_players.capacity <= 2u && race_audio_players.capacity == cur_session->player_count);

        audio_bank_unload(race_audio_players.items[0].bank);
        uint8 *player_header0 = race_audio_players.items[0].header.data;
        if (player_header0)
        {
            for (uint32 bank_idx = 0; bank_idx < audio_bank_state.count; ++bank_idx)
            {
                XASSERT(audio_bank_state.slots && audio_bank_state.slots[bank_idx] != player_header0);
            }
        }
        if (player_header0)
        {
            for (uint32 voice_idx = 0; voice_idx < audio_voice_state.count; ++voice_idx)
            {
                XASSERT(audio_voice_state.voices);

                AUDIO_VOICE *voice = audio_voice_state.voices + voice_idx;
                uintptr sample = (uintptr)voice->sample_data, begin = (uintptr)player_header0;
                if (sample >= begin && sample - begin < race_audio_players.items[0].header.bytes)
                {
                    XASSERT(!voice->generation && !(audio_voice_state.pending_start & (1u << (voice->channel & 31u))));
                    XASSERT((!voice->generation && !(audio_voice_state.pending_start & 1u << (voice->channel & 31))));

                    voice->sample_data = NULL;
                }
            }
        }
        heap_release(race_audio_players.items[0].header.reservation);
        free(player_header0);
        race_audio_players.items[0].header = (RACE_AUDIO_HEADER){0};
        if (cur_session->player_count == 2)
        {
            audio_bank_unload(race_audio_players.items[1].bank);
            uint8 *player_header1 = race_audio_players.items[1].header.data;
            if (player_header1)
            {
                for (uint32 bank_idx = 0; bank_idx < audio_bank_state.count; ++bank_idx)
                {
                    XASSERT(audio_bank_state.slots && audio_bank_state.slots[bank_idx] != player_header1);
                }
            }
            if (player_header1)
            {
                for (uint32 voice_idx = 0; voice_idx < audio_voice_state.count; ++voice_idx)
                {
                    XASSERT(audio_voice_state.voices);

                    AUDIO_VOICE *voice = audio_voice_state.voices + voice_idx;
                    uintptr sample = (uintptr)voice->sample_data, begin = (uintptr)player_header1;
                    if (sample >= begin && sample - begin < race_audio_players.items[1].header.bytes)
                    {
                        XASSERT(!voice->generation && !(audio_voice_state.pending_start & (1u << (voice->channel & 31u))));
                        XASSERT((!voice->generation && !(audio_voice_state.pending_start & 1u << (voice->channel & 31))));

                        voice->sample_data = NULL;
                    }
                }
            }
            heap_release(race_audio_players.items[1].header.reservation);
            free(player_header1);
            race_audio_players.items[1].header = (RACE_AUDIO_HEADER){0};
        }
        race_audio_player_stop(0);
        if (cur_session->player_count == 2)
            race_audio_player_stop(1);
        free(race_audio_players.items);
        race_audio_players.items = NULL;
        race_audio_players.capacity = 0;
    }
    for (player = 0; player < 2; ++player)
    {
        entry = &race_audio_spatial.voices[player];
        if (*entry && race_audio_spatial.listeners)
        {
            slot = 0;
            block = race_audio_spatial.listeners + player;
            while ((sint32)slot < (sint32)(block->primary_count + block->secondary_count))
            {
                race_audio_spatial_stop(slot, player);
                ++slot;
                block = race_audio_spatial.listeners + player;
            }
            free(*entry);
            *entry = NULL;
        }
    }
    if (race_audio_spatial.listeners)
    {
        free(race_audio_spatial.listeners);
        race_audio_spatial.listeners = NULL;
    }
    for (uint32 index = 0; index < 9; ++index)
    {
        RACE_AUDIO_SLOT *audio_slot = &race_audio_slot_state.slots[index];
        bank_id = audio_slot->bank;
        if (bank_id != race_audio_banks.common)
        {
            audio_bank_unload(bank_id);
            header_data = audio_slot->header.data;
            if (header_data)
            {
                for (uint32 bank_idx = 0; bank_idx < audio_bank_state.count; ++bank_idx)
                {
                    XASSERT(audio_bank_state.slots && audio_bank_state.slots[bank_idx] != header_data);
                }
                if (header_data)
                {
                    for (uint32 voice_idx = 0; voice_idx < audio_voice_state.count; ++voice_idx)
                    {
                        XASSERT(audio_voice_state.voices);

                        AUDIO_VOICE *voice = audio_voice_state.voices + voice_idx;
                        uintptr sample = (uintptr)voice->sample_data, begin = (uintptr)header_data;
                        if (sample >= begin && sample - begin < audio_slot->header.bytes)
                        {
                            XASSERT(!voice->generation && !(audio_voice_state.pending_start & (1u << (voice->channel & 31u))));
                            XASSERT((!voice->generation && !(audio_voice_state.pending_start & 1u << (voice->channel & 31))));

                            voice->sample_data = NULL;
                        }
                    }
                }
                heap_release(audio_slot->header.reservation);
                free(header_data);
                audio_slot->header = (RACE_AUDIO_HEADER){0};
            }
        }
        audio_slot->bank = 0xFFFFFFFF;
        audio_slot->identifier = 0xFFFFFFFF;
        audio_slot->state = 0;
        XASSERT(!audio_slot->header.data && !audio_slot->header.reservation);
        XASSERT(!(audio_slot->header.data || audio_slot->header.reservation));

        audio_slot->header = (RACE_AUDIO_HEADER){0};
    }
    audio_bank_unload(race_audio_banks.common);
    audio_bank_unload(race_audio_banks.vehicles);
    bank_id = race_audio_banks.cues;
    if ((sint32)bank_id >= 0)
        audio_bank_unload(bank_id);
    header_data = race_audio_banks.common_header.data;
    race_audio_banks.common = 0xFFFFFFFF;
    race_audio_banks.vehicles = 0xFFFFFFFF;
    race_audio_banks.cues = 0xFFFFFFFF;
    if (header_data)
    {
        for (uint32 bank_idx = 0; bank_idx < audio_bank_state.count; ++bank_idx)
        {
            XASSERT(audio_bank_state.slots && audio_bank_state.slots[bank_idx] != header_data);
        }
        if (header_data)
        {
            for (uint32 voice_idx = 0; voice_idx < audio_voice_state.count; ++voice_idx)
            {
                XASSERT(audio_voice_state.voices);

                AUDIO_VOICE *voice = audio_voice_state.voices + voice_idx;
                uintptr sample = (uintptr)voice->sample_data, begin = (uintptr)header_data;
                if (sample >= begin && sample - begin < race_audio_banks.common_header.bytes)
                {
                    XASSERT(!voice->generation && !(audio_voice_state.pending_start & (1u << (voice->channel & 31u))));
                    XASSERT((!voice->generation && !(audio_voice_state.pending_start & 1u << (voice->channel & 31))));

                    voice->sample_data = NULL;
                }
            }
        }
        heap_release(race_audio_banks.common_header.reservation);
        free(header_data);
        race_audio_banks.common_header = (RACE_AUDIO_HEADER){0};
    }
    header_data = race_audio_banks.vehicles_header.data;
    if (header_data)
    {
        for (uint32 bank_idx = 0; bank_idx < audio_bank_state.count; ++bank_idx)
        {
            XASSERT(audio_bank_state.slots && audio_bank_state.slots[bank_idx] != header_data);
        }
        if (header_data)
        {
            for (uint32 voice_idx = 0; voice_idx < audio_voice_state.count; ++voice_idx)
            {
                XASSERT(audio_voice_state.voices);

                AUDIO_VOICE *voice = audio_voice_state.voices + voice_idx;
                uintptr sample = (uintptr)voice->sample_data, begin = (uintptr)header_data;
                if (sample >= begin && sample - begin < race_audio_banks.vehicles_header.bytes)
                {
                    XASSERT(!voice->generation && !(audio_voice_state.pending_start & (1u << (voice->channel & 31u))));
                    XASSERT((!voice->generation && !(audio_voice_state.pending_start & 1u << (voice->channel & 31))));

                    voice->sample_data = NULL;
                }
            }
        }
        heap_release(race_audio_banks.vehicles_header.reservation);
        free(header_data);
        race_audio_banks.vehicles_header = (RACE_AUDIO_HEADER){0};
    }
    header_data = race_audio_banks.cues_header.data;
    if (header_data)
    {
        for (uint32 bank_idx = 0; bank_idx < audio_bank_state.count; ++bank_idx)
        {
            XASSERT(audio_bank_state.slots && audio_bank_state.slots[bank_idx] != header_data);
        }
        if (header_data)
        {
            for (uint32 voice_idx = 0; voice_idx < audio_voice_state.count; ++voice_idx)
            {
                XASSERT(audio_voice_state.voices);

                AUDIO_VOICE *voice = audio_voice_state.voices + voice_idx;
                uintptr sample = (uintptr)voice->sample_data, begin = (uintptr)header_data;
                if (sample >= begin && sample - begin < race_audio_banks.cues_header.bytes)
                {
                    XASSERT(!voice->generation && !(audio_voice_state.pending_start & (1u << (voice->channel & 31u))));
                    XASSERT((!voice->generation && !(audio_voice_state.pending_start & 1u << (voice->channel & 31))));

                    voice->sample_data = NULL;
                }
            }
        }
        heap_release(race_audio_banks.cues_header.reservation);
        free(header_data);
        race_audio_banks.cues_header = (RACE_AUDIO_HEADER){0};
    }
    return data_file_close_handle(resource_stream_state.effects.handle);
}

static uint32 race_audio_reset(void)
{
    uint32 level_idx;
    FUNCTION_MARKER(0x80019D9C, "SLUS_010.53");
    XASSERT(!race_audio_players.items && !race_audio_banks.common_header.data && !race_audio_banks.vehicles_header.data && !race_audio_banks.cues_header.data);
    XASSERT((!race_audio_players.items && !race_audio_banks.common_header.data && !race_audio_banks.vehicles_header.data && !race_audio_banks.cues_header.data));

    race_audio_banks.common = 0xFFFFFFFF;
    race_audio_banks.vehicles = 0xFFFFFFFF;
    race_audio_banks.cues = 0xFFFFFFFF;
    race_audio_spatial.listeners = NULL;
    race_audio_players.items = NULL;
    race_audio_players.capacity = 0;
    race_audio_spatial.voices[0] = NULL;
    race_audio_spatial.voices[1] = NULL;
    race_audio_banks.common_header = (RACE_AUDIO_HEADER){0};
    race_audio_banks.vehicles_header = (RACE_AUDIO_HEADER){0};
    race_audio_banks.cues_header = (RACE_AUDIO_HEADER){0};
    race_audio_spatial.selection_step = 0;
    animation_events_reset();
    race_audio_players.selector = 0;
    audio_level_state.suspended = 0;
    (void)0;
    race_audio_banks.ready = 1;
    for (level_idx = 0; level_idx < 7; ++level_idx)
    {
        uint32 default_level = ((sint32)(audio_level_scale[level_idx] * 7)) >> 4;
        audio_level_state.level[level_idx] = default_level;
        audio_level_state.saved[level_idx] = default_level;
    }
    return 0;
}

uint32 race_audio_init(void)
{
    FUNCTION_MARKER(0x800163D4, "SLUS_010.53");
    race_audio_reset();
    audio_init_spu();
    audio_init(12, 24);
    audio_transfer_init();
    return 1;
}

uint32 race_audio_close(void)
{
    FUNCTION_MARKER(0x8001643C, "SLUS_010.53");
    audio_transfer_close();
    return audio_close();
}

uint32 race_audio_start_split_screen_voice(void)
{
    FUNCTION_MARKER(0x800164B4, "SLUS_010.53");
    if (cur_session->player_count == 2)
    {
        AUDIO_PLAY_PARAMS parameters;
        uint32 sound_level = audio_level_state.level[3];
        parameters.pitch = 0xFFFFFFFF;
        parameters.volume = ((sint32)(sound_level * 127)) >> 7;
        parameters.pan = 64;
        uint32 voice = audio_bank_play(race_audio_banks.common, 110, 0, 1, &parameters);
        race_audio_slot_state.split_screen_voice = voice;
        return voice;
    }
    return 64;
}

enum
{
    GEOMETRY_CONTACT_SOUND_COUNT = 52
};

static const uint8 geometry_contact_sounds[GEOMETRY_CONTACT_SOUND_COUNT] = {
    7, 21, 20, 22, 22, 23, 25, 20, 28, 22, 32, 25, 25, 25, 25, 25, 0, 24, 24, 26, 25, 26, 28, 27, 27, 22, 29, 31, 30, 32, 33, 25, 25, 25, 25, 25, 25, 25, 25, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19,
};

static const sint8 vehicle_samples[6] = {5, 6, 7, 8, 9, 10};

static uint32 update_voice(uint32 slot, uint32 listener);
static MODEL_BINDING *resolve_candidate_model(uint16 id);
static uint32 start_secondary_voice(uint32 actor_id, uint32 listener);
static uint32 select_voices(uint32 player_index);

RACE_AUDIO_SPATIAL_STATE race_audio_spatial;

static uint32 race_audio_listener_update(uint32 player_index, sint32 x, sint32 z, sint32 velocity_x, sint32 velocity_z, uint32 view_yaw)
{
    RACE_AUDIO_LISTENER *listener_state = race_audio_spatial.listeners + player_index;
    uint32 listener_heading = 2048 - view_yaw;

    FUNCTION_MARKER(0x80016768, "SLUS_010.53");
    listener_state->heading = listener_heading;
    listener_state->x = x;
    listener_state->z = z;
    listener_state->velocity_x = velocity_x;
    listener_state->velocity_z = velocity_z;
    return listener_heading;
}

static uint32 race_audio_spatial_start(uint32 voice_idx, uint32 listener_idx, uint32 bank_handle, uint32 sample_idx)
{
    RACE_AUDIO_SPATIAL_VOICE *voices = race_audio_spatial.voices[listener_idx];
    uint32 slot_offset = 44 * voice_idx;
    RACE_AUDIO_SPATIAL_VOICE *spatial_voice;
    uint32 volume;
    uint32 pan;
    uint32 pitch_ratio;
    AUDIO_PLAY_PARAMS parameters;
    uint32 level_channel;
    sint32 next_x;
    sint32 next_z;
    FUNCTION_MARKER(0x8001769C, "SLUS_010.53");
    if (!voices)
        return slot_offset;
    spatial_voice = voices + voice_idx;
    next_x = spatial_voice->x + (spatial_voice->velocity_x >> 6);
    next_z = spatial_voice->z + (spatial_voice->velocity_z >> 6);
    spatial_voice->x = next_x;
    spatial_voice->z = next_z;
    race_audio_measure(listener_idx, next_x, next_z, spatial_voice->velocity_x, spatial_voice->velocity_z, &volume, &pan, &pitch_ratio, spatial_voice->kind == 6 ? 3 : 0);
    if (spatial_voice->kind >= 3 && spatial_voice->kind <= 5)
        level_channel = 2;
    else if (spatial_voice->kind == 2)
        level_channel = 4;
    else
        level_channel = 1;
    parameters.pitch = ((sint32)((uint32)((uint64)(uint32)((sint32)spatial_voice->pitch) * (uint32)((sint32)pitch_ratio)))) >> ((uint32)16);
    parameters.volume = ((sint32)((uint32)((uint64)(uint32)((sint32)volume) * (uint32)((sint32)audio_level_state.level[level_channel])))) >> ((uint32)7);
    parameters.pan = pan;
    uint32 voice_handle = audio_bank_play(bank_handle, sample_idx, 0, 1, &parameters);
    spatial_voice->handle = voice_handle;
    spatial_voice->active = 1;
    return 1;
}

uint32 race_audio_spatial_stop(uint32 voice_idx, uint32 listener_idx)
{
    uint32 offset = 44 * voice_idx;
    RACE_AUDIO_SPATIAL_VOICE **voices_ref = &race_audio_spatial.voices[listener_idx];
    RACE_AUDIO_SPATIAL_VOICE *voices = *voices_ref;
    RACE_AUDIO_SPATIAL_VOICE *spatial_voice;
    RACE_AUDIO_LISTENER *listener_state;
    uint32 primary_count;
    uint32 secondary_idx;
    FUNCTION_MARKER(0x80017814, "SLUS_010.53");
    if (!voices && !voice_idx)
        return offset;
    spatial_voice = voices + voice_idx;
    if (spatial_voice->active)
    {
        audio_voice_stop(spatial_voice->handle);
        listener_state = race_audio_spatial.listeners + listener_idx;
        primary_count = listener_state->primary_count;
        if (((sint32)voice_idx) < ((sint32)primary_count))
        {
            RACE_AUDIO_SPATIAL_VOICE *secondary_voice = voices + primary_count;
            for (secondary_idx = 0; ((sint32)secondary_idx) < ((sint32)listener_state->secondary_count); ++secondary_idx, ++secondary_voice)
            {
                if (spatial_voice->actor_id == secondary_voice->actor_id && ((sint32)secondary_voice->kind) >= 3)
                    race_audio_spatial_stop(primary_count + secondary_idx, listener_idx);
            }
        }
        if (spatial_voice->kind == 2)
        {
            sint32 sound_slot_idx = spatial_voice->sound_slot;
            RACE_AUDIO_SLOT *sound_slot = &race_audio_slot_state.slots[(uint32)sound_slot_idx];
            if (sound_slot->state == 3 || sound_slot_idx < 0)
            {
                sound_slot->state = 4;
                listener_state->secondary_busy = 0;
            }
        }
    }
    spatial_voice->actor_id = 224;
    spatial_voice->kind = 0;
    spatial_voice->active = 0;
    spatial_voice->expires = cur_session->ticks;
    return 224;
}

uint32 race_audio_start_status_voice(uint32 listener_idx)
{
    RACE_AUDIO_LISTENER *listener_state = race_audio_spatial.listeners + listener_idx;
    uint32 secondary_begin = listener_state->primary_count;
    uint32 secondary_end = secondary_begin + listener_state->secondary_count;
    RACE_AUDIO_SPATIAL_VOICE *voices = race_audio_spatial.voices[listener_idx];
    uint32 voice_idx;

    FUNCTION_MARKER(0x800182B0, "SLUS_010.53");
    if (voices != 0)
    {
        for (voice_idx = secondary_begin; voice_idx < secondary_end; ++voice_idx)
        {
            RACE_AUDIO_SPATIAL_VOICE *spatial_voice = voices + voice_idx;

            if (((sint32)spatial_voice->kind) >= 3 && spatial_voice->actor_id == listener_idx)
                return listener_idx;
        }
    }
    return start_secondary_voice(listener_idx, listener_idx);
}

uint32 race_audio_stop_status_voice(uint32 listener_idx)
{
    RACE_AUDIO_LISTENER *listener_state = race_audio_spatial.listeners + listener_idx;
    uint32 secondary_begin = listener_state->primary_count;
    uint32 secondary_end = secondary_begin + listener_state->secondary_count;
    RACE_AUDIO_SPATIAL_VOICE *voices = race_audio_spatial.voices[listener_idx];
    uint32 voice_idx;

    FUNCTION_MARKER(0x8001836C, "SLUS_010.53");
    if (voices == 0)
        return 0;
    for (voice_idx = secondary_begin; voice_idx < secondary_end; ++voice_idx)
    {
        RACE_AUDIO_SPATIAL_VOICE *spatial_voice = voices + voice_idx;

        if (((sint32)spatial_voice->kind) >= 3 && spatial_voice->actor_id == listener_idx)
            race_audio_spatial_stop(voice_idx, listener_idx);
    }
    return 0;
}

uint32 race_audio_play_throttled(uint32 listener_idx, uint32 sound_offset, sint32 sound_x, sint32 sound_z)
{
    FUNCTION_MARKER(0x80017CF0, "SLUS_010.53");
    uint32 tick_delta = race_audio_spatial.last_throttled_sound_tick - cur_session->ticks;
    sint32 delta_sign = (sint32)tick_delta >> 31;
    uint32 cooldown_active = (sint32)(tick_delta + delta_sign ^ delta_sign) < 76;
    if (!cooldown_active)
    {
        RACE_AUDIO_LISTENER *listeners = race_audio_spatial.listeners;
        if (listeners)
        {
            RACE_AUDIO_LISTENER *listener = listeners + listener_idx;
            sint32 listener_x = listener->x, listener_z = listener->z;
            sound_x = listener_x + ((sound_x - listener_x) >> 2);
            sound_z = listener_z + ((sound_z - listener_z) >> 2);
        }
        race_audio_play_positioned_sound(sound_x, sound_z, sound_offset + 98, 0);
        uint32 sound_tick = cur_session->ticks;
        race_audio_spatial.last_throttled_sound_tick = sound_tick;
        return sound_tick;
    }
    return cooldown_active;
}

uint32 actor_play_collision_sound(sint32 x, sint32 z, const MODEL_BINDING *model, uint32 active)
{
    FUNCTION_MARKER(0x8001B44C, "SLUS_010.53");
    if (active)
    {
        XASSERT(model && model->catalogue);

        uint32 sound = model->catalogue->identity - 400 == 30 ? 104 : 103;

        return race_audio_play_positioned_sound(x, z, sound, race_audio_banks.common);
    }
    return 0;
}

uint32 race_audio_contact_sound(sint32 geometry_kind)
{
    FUNCTION_MARKER(0x80017B30, "SLUS_010.53");
    if (geometry_kind < 0)
        geometry_kind = 0;
    if (geometry_kind > GEOMETRY_CONTACT_SOUND_COUNT - 1)
        geometry_kind = GEOMETRY_CONTACT_SOUND_COUNT - 1;
    return geometry_contact_sounds[geometry_kind];
}

static uint32 update_voice(uint32 voice_idx, uint32 listener_idx)
{
    RACE_AUDIO_SPATIAL_VOICE *spatial_voice = race_audio_spatial.voices[listener_idx] + voice_idx;
    uint32 volume;
    uint32 pan;
    uint32 pitch_ratio;
    AUDIO_PLAY_PARAMS parameters;
    uint32 voice_kind = spatial_voice->kind;
    uint32 level_channel;
    uint32 distance_shift = voice_kind == 3 || voice_kind == 4 || voice_kind == 6 ? 2 : 0;
    sint32 next_x;
    sint32 next_z;
    uint32 scaled_volume;
    sint32 position_x;
    sint32 position_z;
    sint32 velocity_x;
    sint32 velocity_z;
    uint32 pitch;

    FUNCTION_MARKER(0x800179D8, "SLUS_010.53");
    position_x = spatial_voice->x;
    velocity_x = spatial_voice->velocity_x;
    next_x = position_x + (velocity_x >> 6);
    velocity_z = spatial_voice->velocity_z;
    position_z = spatial_voice->z;
    spatial_voice->x = next_x;
    next_z = position_z + (velocity_z >> 6);
    spatial_voice->z = next_z;
    velocity_z = spatial_voice->velocity_z;
    velocity_x = spatial_voice->velocity_x;
    race_audio_measure(listener_idx, next_x, next_z, velocity_x, velocity_z, &volume, &pan, &pitch_ratio, distance_shift);
    voice_kind = spatial_voice->kind;
    if (voice_kind >= 3 && voice_kind <= 5)
        level_channel = 2;
    else if (voice_kind == 2)
        level_channel = 4;
    else
        level_channel = 1;
    scaled_volume = fixed_mul_low_asr(volume, ((sint32)audio_level_state.level[level_channel]), 7);
    if (audio_level_state.suspended)
        scaled_volume = 0;
    volume = scaled_volume;
    parameters.volume = volume;
    parameters.pan = pan;
    pitch = spatial_voice->pitch;
    parameters.pitch = fixed_mul_low_asr(pitch, pitch_ratio, 16);
    return audio_voice_update(spatial_voice->handle, &parameters);
}

static MODEL_BINDING *resolve_candidate_model(uint16 id)
{
    uint32 type = id >> 5;
    uint32 index = id & 31;

    if (type == 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && index < actor_pool_state[0].capacity && index < RIDER_ACTOR_LIMIT);

        return &rider_actors[index].motion.model;
    }
    if (type == 3)
    {
        XASSERT(index < PASSING_ACTOR_LIMIT);

        return &passing_actor_states[index].model;
    }
    if (type == 5 && index >= 29)
    {
        XASSERT(traffic_state.actors_reservation && index - 29u < TRAFFIC_ACTOR_LIMIT);

        return &traffic_state.actor_control[index - 29].render.model;
    }
    XASSERT(0);
}

static uint32 start_secondary_voice(uint32 actor_id, uint32 listener_idx)
{
    RACE_AUDIO_SPATIAL_VOICE *voices = race_audio_spatial.voices[listener_idx];
    RACE_AUDIO_LISTENER *listener_state = race_audio_spatial.listeners + listener_idx;
    uint32 secondary_begin;
    uint32 secondary_end;
    uint32 voice_idx;
    uint32 selected_voice_idx = UINT32_MAX;
    uint32 protected_count = 0;
    RACE_AUDIO_SPATIAL_VOICE *spatial_voice;
    MODEL_BINDING *source_model;
    ACTOR_SPATIAL *spatial;
    ACTOR_DESCRIPTOR *descriptor;
    uint32 bank_handle;

    FUNCTION_MARKER(0x80017F64, "SLUS_010.53");
    if (voices == 0)
        return 0;
    secondary_begin = listener_state->primary_count;
    secondary_end = secondary_begin + listener_state->secondary_count;
    for (voice_idx = secondary_begin; voice_idx < secondary_end; ++voice_idx)
    {
        spatial_voice = voices + voice_idx;
        if (spatial_voice->actor_id == actor_id && ((sint32)spatial_voice->kind) >= 3 && spatial_voice->active != 0)
            return spatial_voice->active;
    }
    for (voice_idx = secondary_begin; voice_idx < secondary_end; ++voice_idx)
    {
        spatial_voice = voices + voice_idx;
        if (spatial_voice->active == 0)
        {
            selected_voice_idx = voice_idx;
            break;
        }
        if (cur_session->race_mode == 33 && ((sint32)spatial_voice->kind) >= 3 && ++protected_count >= 2)
            return 0;
    }
    if (selected_voice_idx == UINT32_MAX)
        selected_voice_idx = secondary_begin;
    spatial_voice = voices + selected_voice_idx;
    if (spatial_voice->active != 0)
        race_audio_spatial_stop(selected_voice_idx, listener_idx);
    spatial_voice->actor_id = (uint16)actor_id;
    XASSERT(actor_id <= UINT16_MAX);

    source_model = resolve_candidate_model((uint16)actor_id);
    spatial = model_owner_spatial(source_model);
    XASSERT(spatial != NULL);
    XASSERT(spatial);

    spatial_voice->x = spatial->position.x;
    spatial_voice->z = spatial->position.z;
    spatial_voice->velocity_x = ((sint64)spatial->direction.x * (spatial->speed >> 4)) >> 8;
    spatial_voice->velocity_z = ((sint64)spatial->direction.z * (spatial->speed >> 4)) >> 8;
    bank_handle = race_audio_banks.vehicles;
    spatial_voice->pitch = audio_bank_sample_pitch(bank_handle, 11, 0);
    descriptor = model_owner_descriptor(source_model);
    XASSERT(descriptor != NULL);
    XASSERT(descriptor);

    spatial_voice->kind = descriptor->state.geometry_kind != 0 ? (actor_id & 1) + 3 : 5;
    return race_audio_spatial_start(selected_voice_idx, listener_idx, bank_handle, 11);
}

static uint32 select_voices(uint32 player_index)
{
    XASSERT(player_index < CAMERA_COUNT);

    CAMERA *camera = &cameras[player_index];

    sint32 target_progress_delta;

    uint16 candidates[16];
    RACE_AUDIO_LISTENER *listener = race_audio_spatial.listeners + player_index;
    RACE_AUDIO_SPATIAL_VOICE *voices = race_audio_spatial.voices[player_index];
    uint32 voice_capacity = listener->primary_count;
    sint32 selected_candidates[16];
    sint32 candidate_distances[16];
    uint32 candidate_count;
    uint32 i;
    uint32 j;

    FUNCTION_MARKER(0x800184AC, "SLUS_010.53");
    if (voice_capacity > 16)
        voice_capacity = 16;
    candidate_count = 10;
    collision_query_neighbors(candidates, &candidate_count, camera->spatial.position.values, 0x800000, 9, race_audio_players.items[player_index].actor->motion.descriptor.state.tag);
    if (traffic_state.active_count)
    {
        XASSERT(traffic_state.actors_reservation);

        for (i = 0; i < 3 && candidate_count < 16; ++i)
        {
            uint16 id = traffic_state.actor_control[i].id;

            if (id && traffic_state.actor_control[i].render.model.part_idx != 9)
            {
                candidates[candidate_count] = id;
                ++candidate_count;
            }
        }
    }
    if (candidate_count > 16)
        candidate_count = 16;
    for (i = 0; i < 16; ++i)
    {
        selected_candidates[i] = -1;
        candidate_distances[i] = INT32_MAX;
    }
    for (i = 0; i < candidate_count; ++i)
    {
        uint16 id = candidates[i];
        MODEL_BINDING *candidate_model = resolve_candidate_model(id);
        const TRAFFIC_ACTOR_CONTROL *traffic = candidate_model->owner.kind == MODEL_OWNER_TRAFFIC ? candidate_model->owner.actor.traffic : NULL;
        const ACTOR_SPATIAL *spatial = model_owner_spatial(candidate_model);
        const ACTOR_DESCRIPTOR *descriptor = model_owner_descriptor(candidate_model);
        sint32 dx = ((sint32)(traffic ? (uint32)traffic->pos.x : spatial->position.x)) - listener->x;
        sint32 dz = ((sint32)(traffic ? (uint32)traffic->pos.z : spatial->position.z)) - listener->z;
        sint32 high = (dx < 0 ? (0 - ((uint32)dx)) : (uint32)dx);
        sint32 low = (dz < 0 ? (0 - ((uint32)dz)) : (uint32)dz);
        sint32 mixed;
        sint32 candidate_distance;

        if (high < low)
        {
            sint32 swap = high;

            high = low;
            low = swap;
        }
        mixed = low + (low >> 1);
        candidate_distance = high - (high >> 5) - (high >> 7) + (mixed >> 2) + (mixed >> 6);
        candidate_distances[i] = candidate_distance;
        if (cur_session->race_mode & 1 && cur_session->race_mode != 33)
        {
            RIDER_ACTOR *player_rider = rider_actor_roots.players[player_index];
            XASSERT(player_rider);

            if ((player_rider->descriptor->kind_flags & 15) == 2 && (traffic ? traffic->id : descriptor->state.tag) == cur_session->target_player && (target_progress_delta = ((sint32)((uint32)spatial->race_progress)) - ((sint32)((uint32)player_rider->motion.spatial.race_progress)), (sint32)(target_progress_delta < 0 ? (0 - ((uint32)target_progress_delta)) : (uint32)target_progress_delta)) <= 204799)
                race_audio_play_cue(3);
        }
        for (j = 0; j < voice_capacity; ++j)
        {
            if (selected_candidates[j] < 0 || candidate_distance < candidate_distances[selected_candidates[j]])
            {
                uint32 move = voice_capacity - 1;

                while (move > j)
                {
                    selected_candidates[move] = selected_candidates[move - 1];
                    --move;
                }
                selected_candidates[j] = i;
                break;
            }
        }
    }
    for (i = 0; i < voice_capacity; ++i)
    {
        uint16 id = voices[i].actor_id;
        uint32 found = id == 224;

        for (j = 0; !found && j < voice_capacity; ++j)
        {
            if (selected_candidates[j] >= 0 && id == candidates[(uint32)selected_candidates[j]])
                found = 1;
        }
        if (!found)
            race_audio_spatial_stop(i, player_index);
    }
    for (i = 0; i < voice_capacity; ++i)
    {
        uint32 found = selected_candidates[i] < 0;
        uint16 id;

        if (found)
            continue;
        id = candidates[(uint32)selected_candidates[i]];
        for (j = 0; j < voice_capacity; ++j)
        {
            if (voices[j].actor_id == id)
                found = 1;
        }
        if (!found)
        {
            for (j = 0; j < voice_capacity; ++j)
            {
                RACE_AUDIO_SPATIAL_VOICE *voice = voices + j;

                if (voice->actor_id == 224)
                {
                    voice->actor_id = id;
                    voice->kind = 1;
                    break;
                }
            }
        }
    }
    for (i = 0; i < voice_capacity; ++i)
    {
        uint16 id = voices[i].actor_id;

        if (id == 224)
            continue;
        for (j = i + 1; j < voice_capacity; ++j)
        {
            if (id == voices[j].actor_id)
                race_audio_spatial_stop(j, player_index);
        }
    }
    return i < voice_capacity;
}

uint32 race_audio_update(void)
{
    uint32 changed = 0;
    uint32 player_idx;

    FUNCTION_MARKER(0x80018FAC, "SLUS_010.53");
    if (race_audio_players.items)
    {
        if (!race_audio_spatial.listeners)
            goto audio_tail;
        for (player_idx = 0; player_idx < cur_session->player_count; ++player_idx)
        {
            RIDER_ACTOR *player_rider = race_audio_players.items[player_idx].actor;
            XASSERT(player_rider);

            XASSERT(player_idx < CAMERA_COUNT);

            CAMERA *camera = &cameras[player_idx];
            RIDER_BODY_STATE *body;
            RACE_AUDIO_LISTENER *listener_state;
            uint32 steering_mode;
            uint32 timer_index;

            if (camera->effect_flags == 2 && cur_session->race_mode & 1)
                audio_level_state.level[1] = 0;
            if (camera->director.active || rider_body_require(player_rider->motion.body)->mode >= 3)
            {
                sint32 speed = camera->spatial.speed >> 4;
                sint32 velocity_z = fixed_mul_low_asr(camera->spatial.direction.z, speed, 8);
                sint32 velocity_x = fixed_mul_low_asr(camera->spatial.direction.x, speed, 8);
                race_audio_listener_update(player_idx, camera->spatial.position.x, camera->spatial.position.z, velocity_x, velocity_z, ((sint16)race_views[0]->yaw));
            }
            else
                race_audio_listener_update(player_idx, player_rider->motion.spatial.position.x, player_rider->motion.spatial.position.z, player_rider->motion.spatial.movement.x, player_rider->motion.spatial.movement.z, ((sint16)race_views[0]->yaw));
            body = player_rider->motion.body;
            XASSERT(body);

            steering_mode = ((body->mode >= 3 ? body->model.flags : player_rider->motion.model.flags) >> 5 & 3) == 1 ? 2 : 0;
            listener_state = race_audio_spatial.listeners + player_idx;
            if (steering_mode != listener_state->steering_mode && !audio_level_state.suspended)
            {
                sint32 previous;
                uint32 step;
                uint32 phase;

                listener_state->steering_mode = 1;
                previous = listener_state->last_angle;
                if (previous >= 0)
                {
                    sint32 difference = previous - (uint32)((sint16)((uint16)(player_rider->motion.spatial.road_position.progress >> 16)));
                    uint32 sign = difference >> 31;
                    step = (difference + sign ^ sign) << 11;
                }
                else
                    step = 2048;
                if (!steering_mode)
                    step = 0 - step;
                changed = 1;
                listener_state = race_audio_spatial.listeners + player_idx;
                phase = listener_state->cd_level + step;
                listener_state->cd_level = phase;
                listener_state->last_angle = (uint32)(sint32)((sint16)((uint16)(player_rider->motion.spatial.road_position.progress >> 16)));
                if (phase >= 0x5000)
                {
                    listener_state->steering_mode = steering_mode;
                    listener_state->cd_level = steering_mode ? 20479 : 0;
                    listener_state->last_angle = UINT32_MAX;
                }
            }
            race_audio_player_update_engine(player_idx);
            race_audio_player_update_effects(player_idx);
            for (timer_index = 0; timer_index < 2; ++timer_index)
            {
                RACE_AUDIO_DELAYED_SOUND *timer = &race_audio_delayed_state.sounds[player_idx][timer_index];
                if (timer->actor)
                {
                    sint32 remaining = timer->frames - 1;
                    timer->frames = (uint32)remaining;
                    if (remaining <= 0)
                    {
                        uint32 sample = timer->sample;
                        RIDER_ACTOR *source_rider = timer->actor;
                        timer->frames = 0;
                        XASSERT(source_rider);

                        race_audio_play_positioned_sound(source_rider->motion.spatial.position.x, source_rider->motion.spatial.position.z, sample, 0);
                        timer = &race_audio_delayed_state.sounds[player_idx][timer_index];
                        timer->actor = NULL;
                        timer->sample = 0;
                    }
                }
            }
        }
        if (changed)
        {
            RACE_AUDIO_LISTENER *listeners = race_audio_spatial.listeners;
            uint32 right_cd_level = cur_session->player_count == 1 ? listeners->cd_level : listeners[1].cd_level;
            audio_set_cd_volume(listeners->cd_level, right_cd_level);
        }
    }
    if (race_audio_spatial.listeners)
    {
        uint32 selection_step = race_audio_spatial.selection_step;
        race_audio_spatial.selection_step = selection_step + 1;
        if (!(selection_step & 3))
        {
            uint32 selected_listener_idx = (selection_step + 1 & 4) >> 2;
            if (!selected_listener_idx || cur_session->player_count == 2)
                select_voices(selected_listener_idx);
        }
        for (player_idx = 0; player_idx < cur_session->player_count; ++player_idx)
        {
            RACE_AUDIO_LISTENER *listener_state = race_audio_spatial.listeners + player_idx;
            sint32 voice_count = listener_state->primary_count + listener_state->secondary_count;
            uint32 voice_idx = 0;
            if (voice_count <= 0)
                continue;
            do
            {
                RACE_AUDIO_SPATIAL_VOICE *spatial_voice = race_audio_spatial.voices[player_idx] + voice_idx;
                uint16 actor_id = spatial_voice->actor_id;
                MODEL_BINDING *actor_model;
                RIDER_BODY_STATE *actor_body = NULL;
                RIDER_ACTOR *rider;
                TRAFFIC_ACTOR_CONTROL *traffic;
                ACTOR_SPATIAL *spatial;
                ACTOR_DESCRIPTOR *descriptor;
                uint32 body_model_selected = 0;
                const sint16 *direction;
                uint32 voice_kind;
                sint32 speed;

                if (actor_id == 224)
                    goto next_audio_record;
                actor_model = resolve_candidate_model(actor_id);
                if (actor_model->owner.kind == MODEL_OWNER_PASSING)
                {
                    PASSING_ACTOR_STATE *passing = actor_model->owner.actor.passing;
                    XASSERT(passing);

                    if (!passing->descriptor.state.tag)
                    {
                        race_audio_spatial_stop(voice_idx, player_idx);
                        goto next_audio_record;
                    }
                }
                if (spatial_voice->kind == 2)
                {
                    RIDER_ACTOR *source_rider = actor_model->owner.kind == MODEL_OWNER_RIDER ? actor_model->owner.actor.rider : NULL;
                    RIDER_BODY_STATE *body = source_rider ? source_rider->motion.body : NULL;
                    rider_body_require(body);
                    if (body->mode >= 3)
                    {
                        actor_model = &body->model;
                        actor_body = body;
                        body_model_selected = 1;
                    }
                }
                rider = actor_model->owner.kind == MODEL_OWNER_RIDER ? actor_model->owner.actor.rider : NULL;
                traffic = actor_model->owner.kind == MODEL_OWNER_TRAFFIC ? actor_model->owner.actor.traffic : NULL;
                spatial = model_owner_spatial(actor_model);
                descriptor = model_owner_descriptor(actor_model);
                spatial_voice->x = (traffic ? (uint32)traffic->pos.x : spatial->position.x);
                actor_id = spatial_voice->actor_id;
                spatial_voice->z = (traffic ? (uint32)traffic->pos.z : spatial->position.z);
                if (actor_id >> 5 == 5 && (actor_id & 31) >= 29)
                {
                    direction = traffic->dir;
                    speed = (sint32)traffic->speed >> 4;
                    spatial_voice->kind = 6;
                }
                else
                {
                    direction = spatial->direction.values;
                    speed = spatial->speed >> 4;
                }
                spatial_voice->velocity_x = fixed_mul_low_asr(direction[0], speed, 8);
                voice_kind = spatial_voice->kind;
                spatial_voice->velocity_z = fixed_mul_low_asr(direction[2], speed, 8);
                if (voice_kind == 1)
                {
                    sint32 target_pitch;
                    if ((traffic ? traffic->id : descriptor->state.tag) >> 5)
                        target_pitch = spatial->speed >> 10;
                    else
                    {
                        XASSERT(rider);

                        target_pitch = ((sint32)rider->controls.engine_rpm >> 16) + ((sint32)rider->controls.engine_rpm >> 17);
                    }
                    target_pitch = (uint32)target_pitch + 384;
                    if (target_pitch < 704)
                        target_pitch = 704;
                    if (!spatial_voice->active)
                    {
                        uint32 sample;
                        uint32 geometry_kind = (traffic ? traffic->render.variant : descriptor->state.geometry_kind);
                        if ((traffic ? traffic->id : descriptor->state.tag) >> 5)
                            sample = vehicle_samples[geometry_kind % 6];
                        else if (geometry_kind >= 18)
                            sample = 4;
                        else
                        {
                            XASSERT(rider && rider->descriptor);

                            uint32 alternate = rider->descriptor->kind_flags >> 4 & 1;
                            sample = geometry_kind >= 9 ? alternate + 2 : alternate;
                        }
                        spatial_voice->pitch = (uint32)target_pitch;
                        race_audio_spatial_start(voice_idx, player_idx, race_audio_banks.vehicles, sample);
                        spatial_voice->kind = 1;
                    }
                    else
                    {
                        spatial_voice->pitch = (uint32)target_pitch;
                    }

                    {
                        uint32 geometry_kind = (traffic ? traffic->render.variant : descriptor->state.geometry_kind);
                        if (geometry_kind >= 18 && rider_body_require(rider ? rider->motion.body : NULL)->mode < 3 || cur_session->race_mode & 1 && (traffic ? traffic->id : descriptor->state.tag) >> 5 == 3 && !geometry_kind)
                            start_secondary_voice(spatial_voice->actor_id, player_idx);
                    }
                }
                voice_kind = spatial_voice->kind;
                if (voice_kind == 6 && !spatial_voice->active && (sint32)race_audio_banks.selected_vehicle_sample >= 0)
                {
                    uint32 pitch = audio_bank_sample_pitch((sint32)race_audio_banks.vehicles, race_audio_banks.selected_vehicle_sample, 0);
                    uint32 bank = race_audio_banks.vehicles;
                    uint32 sample = race_audio_banks.selected_vehicle_sample;
                    spatial_voice->pitch = pitch;
                    race_audio_spatial_start(voice_idx, player_idx, bank, sample);
                    voice_kind = spatial_voice->kind;
                }
                if (voice_kind == 2 && (sint32)spatial_voice->expires < (sint32)cur_session->ticks)
                {
                    RIDER_BODY_STATE *body = body_model_selected ? actor_body : (rider ? rider->motion.body : NULL);
                    rider_body_require(body);
                    body->action_flags = (uint8)(body->action_flags & 0xF3);
                    race_audio_spatial_stop(voice_idx, player_idx);
                }
                voice_kind = spatial_voice->kind;
                if (voice_kind - 3 < 3 && (traffic ? traffic->render.variant : descriptor->state.geometry_kind) >= 18 && rider_body_require(rider ? rider->motion.body : NULL)->mode >= 3)
                    race_audio_spatial_stop(voice_idx, player_idx);
                if (spatial_voice->actor_id != 224 && spatial_voice->active)
                    update_voice(voice_idx, player_idx);
            next_audio_record:
                listener_state = race_audio_spatial.listeners + player_idx;
                ++voice_idx;
                voice_count = listener_state->primary_count + listener_state->secondary_count;
            } while ((sint32)voice_idx < voice_count);
        }
    }
audio_tail:
{
    uint32 cue_voice_handle = race_audio_slot_state.cue.handle;
    if (cue_voice_handle)
    {
        sint32 frame = cur_session->race_ticks;
        uint32 deadline = race_audio_slot_state.cue.deadline;
        if ((sint32)deadline < frame)
        {
            sint32 sound_slot_idx;
            audio_voice_stop(cue_voice_handle);
            sound_slot_idx = race_audio_slot_state.cue.slot;
            race_audio_slot_state.cue.handle = 0;
            if (sound_slot_idx >= 0)
            {
                race_audio_slot_state.cue.ready = 1;
                race_audio_slot_state.slots[(uint32)sound_slot_idx].state = 4;
            }
        }
    }
}
    if (!race_audio_slot_state.cue.ready && session_state.race_control.outcome_flags == 8)
        race_audio_slot_state.cue.ready = 1;
    if (race_audio_slot_state.cue.blocked)
    {
        sint32 frame = cur_session->race_ticks;
        uint32 deadline = race_audio_slot_state.cue.blocked_until;
        if ((sint32)deadline < frame)
        {
            race_audio_slot_state.cue.blocked = 0;
            race_audio_slot_state.cue.blocked_until = 0;
        }
    }
    if (race_audio_slot_state.player_stream_pending)
    {
        if (race_audio_slot_state.slots[0].state == 2)
        {
            uint32 sound_reply = race_audio_play_positioned_sound(0, 0, 0, race_audio_slot_state.slots[0].bank);
            race_audio_slot_state.player_stream_pending = 0;
            return sound_reply;
        }
        return 2;
    }
    return 0;
}

static sint32 estimate_distance(sint32 x, sint32 z)
{
    sint32 x_sign = x >> 31;
    sint32 z_sign = z >> 31;
    sint32 ax = x + (uint32)x_sign ^ x_sign;
    sint32 az = z + (uint32)z_sign ^ z_sign;
    sint32 high = ax >= az ? ax : az;
    sint32 low = ax >= az ? az : ax;
    sint32 mixed = low + (uint32)(low >> 1);
    return high - (uint32)(high >> 5) - (high >> 7) + (mixed >> 2) + (mixed >> 6);
}

sint32 race_audio_measure(uint32 listener_idx, sint32 x, sint32 z, sint32 source_velocity_x, sint32 source_velocity_z, uint32 *level_out, uint32 *pan_out, uint32 *pitch_ratio_out, uint32 distance_shift)
{
    RACE_AUDIO_LISTENER *listeners = race_audio_spatial.listeners;
    RACE_AUDIO_LISTENER *listener_state;
    sint32 offset_x;
    sint32 offset_z;
    sint32 distance;
    uint32 source_bearing = 0;
    sint32 spatial_pan;
    uint32 single_player;
    FUNCTION_MARKER(0x80019E40, "SLUS_010.53");
    if (!listeners)
    {
        *level_out = 127;
        *pan_out = 64;
        return 64;
    }
    listener_state = listeners + listener_idx;
    *pan_out = listener_state->pan;
    offset_x = x - listener_state->x;
    offset_z = z - listener_state->z;
    distance = estimate_distance(offset_x, offset_z) >> (distance_shift & 31);
    if (distance > 0x400000)
    {
        *level_out = 0;
        if (pitch_ratio_out)
        {
            *pitch_ratio_out = 0x10000;
            return 0x10000;
        }
        return 0xFFFF;
    }
    if (distance > 0xFFFF)
    {
        uint32 attenuation = 127 - (distance >> 15);
        uint32 sign = ((sint32)attenuation) >> 31;
        uint32 reduced = 127 - attenuation;
        uint32 reduced_sign = ((sint32)reduced) >> 31;
        *level_out = (~sign & attenuation) + (reduced_sign & reduced);
        source_bearing = fixed_atan2_angle(offset_x, 0u - offset_z);
        single_player = cur_session->player_count == 1;
        if (single_player)
        {
            spatial_pan = ((listener_state->heading - source_bearing & 0xFFFu) >> 4) + 64u & 0xFFu;
            *pan_out = spatial_pan;
        }
    }
    else
    {
        *level_out = 127;
    }
    if (pitch_ratio_out)
    {
        sint32 relative_velocity_x = source_velocity_x - listener_state->velocity_x;
        sint32 relative_velocity_z = source_velocity_z - listener_state->velocity_z;
        sint32 relative_speed = estimate_distance(relative_velocity_x, relative_velocity_z);
        sint32 velocity_bearing_delta = fixed_atan2_angle(relative_velocity_x, 0u - relative_velocity_z) - source_bearing & 0xFFF;
        sint32 doppler_divisor = (relative_speed >> 8) * (uint32)(((sint16)rcos(velocity_bearing_delta)) >> 4) + 0x02000000;
        sint32 pitch_ratio;
        if (doppler_divisor > 0)
            pitch_ratio = fixed_unsigned_ratio(0x02000000, doppler_divisor);
        else
            pitch_ratio = 0 - fixed_unsigned_ratio(0x02000000, 0u - doppler_divisor);
        *pitch_ratio_out = pitch_ratio;
        return pitch_ratio;
    }
    if (distance > 0xFFFF)
        return single_player ? spatial_pan : 1;
    return 127;
}

uint32 race_audio_play_positioned_sound(sint32 x, sint32 z, uint32 sound, uint32 handle)
{
    SESSION_STATE *state = cur_session;
    uint32 players;
    uint32 index = 0;
    uint32 level_out;
    uint32 pan_out;
    AUDIO_PLAY_PARAMS parameters;
    FUNCTION_MARKER(0x80017BA0, "SLUS_010.53");
    if (handle == race_audio_banks.vehicles)
        return handle;
    players = state->player_count;
    if (!players)
        return 0;
    do
    {
        if (x || z)
            race_audio_measure(index, x, z, 0, 0, &level_out, &pan_out, NULL, 0);
        else
        {
            level_out = 127;
            pan_out = 64;
            index = players;
        }
        parameters.pitch = 0xFFFFFFFF;
        parameters.volume = ((sint32)((uint32)((uint64)(uint32)((sint32)level_out) * (uint32)((sint32)audio_level_state.level[3])))) >> ((uint32)7);
        parameters.pan = pan_out;
        if (!handle)
            handle = race_audio_banks.common;
        audio_bank_play(handle, sound, 0, 0, &parameters);
        ++index;
    } while (index < state->player_count);
    return 0;
}

void rider_play_voice(RIDER_ACTOR *rider, uint32 mode)
{
    uint32 play_directly = 0;
    uint32 random_choice = 0;

    SESSION_STATE *session = cur_session;
    uint32 player_count = session->player_count;
    uint32 rider_tag;
    uint32 listener_idx;
    uint32 sample_selected = 0;
    uint32 saved_bank_handle = 0;
    uint32 saved_sample_idx = 0;
    uint32 saved_sound_slot = 0;
    uint32 saved_variant = 0;
    uint32 saved_sound_code = 255;
    FUNCTION_MARKER(0x8001A760, "SLUS_010.53");
    if (!player_count)
        return;
    XASSERT(rider != NULL);
    XASSERT(rider);

    rider_tag = rider->motion.descriptor.state.tag;
    for (listener_idx = 0; listener_idx < player_count; ++listener_idx)
    {
        RACE_AUDIO_LISTENER *listener_state = race_audio_spatial.listeners + listener_idx;
        RACE_AUDIO_SPATIAL_VOICE *voices = race_audio_spatial.voices[listener_idx];
        RIDER_ACTOR *other_rider = rider_actor_roots.players[listener_idx];
        uint32 secondary_begin;
        uint32 secondary_end;
        uint32 voice_slot;
        RACE_AUDIO_SPATIAL_VOICE *spatial_voice;
        uint32 bank_handle;
        uint32 sample_idx;
        uint32 sound_slot = 0;
        uint32 sample_variant = 0;
        uint32 sound_code = 255;
        uint32 sound_codes[3] = {255, 255, 255};
        uint32 sound_found = 0;
        uint32 rider_kind;
        if (!voices)
            return;
        if (!mode)
        {
            XASSERT(other_rider != NULL);
            XASSERT(other_rider);

            uint32 progress_gap = other_rider->motion.spatial.race_progress - (uint32)rider->motion.spatial.race_progress;
            sint32 gap_sign = (sint32)progress_gap >> 31;
            if ((sint32)(progress_gap + gap_sign ^ gap_sign) > 0xF000)
                continue;
            if (rider->motion.descriptor.state.tag >= player_count && listener_state->secondary_busy && (rider->list_node.next != NULL))
                continue;
        }
        secondary_begin = listener_state->primary_count;
        secondary_end = secondary_begin + listener_state->secondary_count;
        spatial_voice = voices + secondary_begin;
        for (voice_slot = secondary_begin; voice_slot < secondary_end; ++voice_slot, ++spatial_voice)
        {
            if (spatial_voice->actor_id == rider_tag && ((sint32)spatial_voice->kind) < 3)
            {
                if (!mode && rider->motion.descriptor.state.tag >= player_count && (rider->list_node.next != NULL))
                    return;
                race_audio_spatial_stop(voice_slot, listener_idx);
                break;
            }
        }
        if (sample_selected)
        {
            bank_handle = saved_bank_handle;
            sample_idx = saved_sample_idx;
            sound_slot = saved_sound_slot;
            sample_variant = saved_variant;
            sound_code = saved_sound_code;
        }
        else
        {
            rider_kind = rider->descriptor->kind_flags;
            if (mode)
            {
                sound_codes[0] = 3;
                sound_codes[1] = 11;
            }
            else if (rider->motion.descriptor.state.tag < player_count)
            {
                if ((rider_kind & 15) == 2 && session->race_mode != 33)
                    sound_codes[0] = 7;
                else
                    sound_codes[0] = rider_tag << 4 | 6;
                random_choice = 1;
            }
            else if ((rider_kind & 15) == 2 || session->race_mode == 33)
            {
                sound_codes[0] = 7;
                sound_codes[1] = 15;
                random_choice = 1;
            }
            else if (((rider_kind >> 4) - 1 & 0xFFFFFFFF) < 2 || rider_kind >> 4 == 5)
            {
                sound_codes[0] = player_count == 2 ? rider_kind & 3 : rider_kind;
                sound_codes[1] = (rider_kind & 3) + 4;
                sound_codes[2] = (rider_kind & 3) + 68;
            }
            else
            {
                sound_codes[0] = (rider_kind & 3) + 4;
                sound_codes[1] = (rider_kind & 3) + 68;
            }
            for (uint32 candidate_idx = 0; candidate_idx < 3 && sound_codes[candidate_idx] != 255 && !sound_found; ++candidate_idx)
            {
                uint32 attempts;
                sound_code = sound_codes[candidate_idx];
                sample_variant = ((uint32)runtime_frame_sample() & 255) >> 7;
                sound_slot = (9 * ((uint32)runtime_frame_sample() & 255)) >> 8;
                for (attempts = 0; attempts < 9; ++attempts)
                {
                    RACE_AUDIO_SLOT *sound = &race_audio_slot_state.slots[sound_slot];
                    if (sound->candidates[sample_variant] != sound_code)
                    {
                        sample_variant ^= 1;
                        if (sound->candidates[sample_variant] != sound_code)
                        {
                            if (++sound_slot >= 9)
                                sound_slot = 0;
                            continue;
                        }
                    }
                    sound_found = 1;
                    break;
                }
            }
            if (!sound_found)
                return;
            if (sound_code == 6 || (rider_kind & 15) == 2 && rider->motion.descriptor.state.tag < player_count)
            {
                sample_variant = race_audio_slot_state.alternate_side == 0;
                race_audio_slot_state.alternate_side = sample_variant;
            }
            if ((rider->list_node.next != NULL))
            {
                if (sound_code - 68 < 2 || sound_code == 7 && rider->motion.descriptor.state.tag >= player_count)
                {
                    sint32 now = session->ticks >> 8 & 0xFFFF;
                    sint32 voice_age = now - (sint16)race_audio_spatial.voice_tick_hi[(uint32)(rider - rider_actors)];
                    if ((voice_age < 0 ? -voice_age : voice_age) < 21)
                        return;
                    race_audio_spatial.voice_tick_hi[(uint32)(rider - rider_actors)] = ((uint16)now);
                }
            }
            bank_handle = race_audio_slot_state.slots[sound_slot].bank;
            sample_idx = race_audio_slot_state.slots[sound_slot].samples[sample_variant];
        }
        uint32 voice_slot_found = 0;
        secondary_begin = listener_state->primary_count;
        secondary_end = secondary_begin + listener_state->secondary_count;
        spatial_voice = voices + secondary_begin;
        for (voice_slot = secondary_begin; voice_slot < secondary_end; ++voice_slot, ++spatial_voice)
        {
            if (!spatial_voice->active)
            {
                voice_slot_found = 1;
                break;
            }
        }
        if (voice_slot >= secondary_end)
            voice_slot_found = 0;
        if (!voice_slot_found)
        {
            if (mode || rider->motion.descriptor.state.tag < player_count)
                play_directly = 1;
            else
                continue;
        }
        if (!mode)
        {
            if (rider->motion.descriptor.state.tag < player_count || !(rider->list_node.next != NULL))
            {
                const RIDER_ACTOR *source = rider->list_node.next ? rider : rider->motion.paired_rider;
                XASSERT(source != NULL);
                XASSERT(source);

                uint32 nearest = rider_find_nearest(source) & 0xFFFF;
                if (nearest != 224)
                {
                    XASSERT(actor_pool_state[0].allocation.reservation && nearest < actor_pool_state[0].capacity && nearest < RIDER_ACTOR_LIMIT);

                    other_rider = &rider_actors[nearest];
                    uint32 peer_gap = (other_rider->motion.spatial.race_progress - (uint32)source->motion.spatial.race_progress) << 4;
                    sint32 peer_gap_sign = (sint32)peer_gap >> 31;
                    if ((sint32)(peer_gap + peer_gap_sign ^ peer_gap_sign) <= 0x13FFFF && other_rider->motion.input_flags & 0x08000000)
                    {
                        RIDER_STATE *vehicle = other_rider->descriptor;
                        uint32 table_index = rider_state_indices[source->motion.descriptor.state.tag];
                        vehicle->peer_bias[table_index] = (uint8)15;
                        uint32 queued = rider_event_count(&other_rider->events);
                        XASSERT(queued <= RIDER_EVENT_CAPACITY);

                        if (queued && (uint32)(rider_event_at(&other_rider->events, queued - 1)->code - 4) < 13 && rider_peer_action_allowed(other_rider, source, peer_gap))
                        {
                            RIDER_EVENT event = {0};
                            rider_choose_strategy(vehicle);
                            event.code = (uint16)16;
                            event.arg = rider->motion.descriptor.state.tag;
                            rider_event_enqueue(other_rider, &event, 2);
                        }
                    }
                }
            }
            if ((rider->list_node.next != NULL))
            {
                sint32 delta;
                if (other_rider->motion.spatial.road_position.route_key == rider->motion.spatial.road_position.route_key && (!(other_rider->motion.spatial.road_position.route_key >> 16) || other_rider->motion.spatial.route.state.segment_ref == rider->motion.spatial.route.state.segment_ref))
                {
                    delta = other_rider->motion.spatial.route.state.lateral - ((uint32)rider->motion.spatial.route.state.lateral);
                    if (((sint32)((uint32)rider->motion.spatial.road_position.direction)) < 0)
                        delta = 0u - delta;
                }
                else
                {
                    delta = vector3_dot_offset(other_rider->motion.spatial.position.values, rider->motion.spatial.world_basis.values, rider->motion.spatial.position.values);
                }
                {
                    RIDER_BODY_STATE *voice_body = rider->motion.body;
                    XASSERT(voice_body != NULL);
                    XASSERT(voice_body);

                    voice_body->action_flags |= delta < 0 ? 8 : 4;
                }
            }
        }
        if ((sound_code & 0xFE) == 4 || (sound_code & 0xFE) == 68)
            race_audio_slot_state.slots[sound_slot].candidates[sample_variant] = (sound_code & 1) + 68;
        else if (!sample_selected && !(sound_code & 8) && !random_choice)
            race_audio_slot_state.slots[sound_slot].candidates[sample_variant] = 0xFFFFFFFF;
        if (play_directly)
        {
            race_audio_play_positioned_sound(rider->motion.spatial.position.x, rider->motion.spatial.position.z, sample_idx, bank_handle);
            race_audio_slot_state.slots[sound_slot].state = 4;
        }
        else
        {
            spatial_voice->actor_id = (uint16)rider_tag;
            spatial_voice->x = rider->motion.spatial.position.x;
            spatial_voice->z = rider->motion.spatial.position.z;
            spatial_voice->velocity_x = fixed_mul_low_asr(rider->motion.spatial.direction.x, rider->motion.spatial.speed >> 4, 8);
            spatial_voice->velocity_z = fixed_mul_low_asr(rider->motion.spatial.direction.z, rider->motion.spatial.speed >> 4, 8);
            spatial_voice->pitch = audio_bank_sample_pitch(bank_handle, sample_idx, 0);
            spatial_voice->kind = 2;
            race_audio_spatial_start(voice_slot, listener_idx, bank_handle, sample_idx);
            spatial_voice->expires = session->ticks + 500;
            if (rider->motion.descriptor.state.tag >= player_count && !mode)
                listener_state->secondary_busy = 1;
            race_audio_slot_state.slots[sound_slot].state = 3;
            spatial_voice->sound_slot = sound_slot;
        }
        sample_selected = 1;
        saved_bank_handle = bank_handle;
        saved_sample_idx = sample_idx;
        saved_sound_slot = sound_slot;
        saved_variant = sample_variant;
        saved_sound_code = sound_code;
    }
    return;
}
