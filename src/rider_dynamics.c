#include <stdlib.h>
#include <string.h>

#include "actors.h"
#include "race_audio.h"
#include "xport.h"
#include "rider.h"
#include "input.h"
#include "rider_body.h"
#include "session.h"
#include "environment.h"
#include "effects.h"
#include "common.h"
#include "animation.h"
#include "track_map.h"
#include "camera.h"
#include "collision.h"
#include "psx.h"
#include "road_route.h"
#include "race.h"
#include "mission_placements.h"
#include "race_hud.h"
#include "audio_stream.h"
#include "passing_actors.h"

static uint32 steering_ratio(uint32 numerator, uint32 denominator);

uint32 rider_input_chord_recent_release(const PAD_INPUT *input, uint32 selector)
{
    const PAD_COMBAT_CHORD *chord = pad_combat_chord(selector);
    sint32 primary_held_ticks = input->buttons[input->mapping[chord->primary]].held;
    uint32 secondary;

    FUNCTION_MARKER(0x800C2070, "RASHCDG.BIN");
    if (primary_held_ticks >= 0 || 0u - primary_held_ticks >= 75)
        return 0;
    secondary = chord->secondary;
    if (secondary == PAD_COMBAT_NO_SECONDARY)
        return 1;
    return ((sint32)input->buttons[input->mapping[secondary]].held) > 0;
}

uint32 rider_input_primary_held(const PAD_INPUT *input, uint32 selector)
{
    uint32 channel = pad_combat_chord(selector)->primary;

    FUNCTION_MARKER(0x800C2100, "RASHCDG.BIN");
    return ((sint32)input->buttons[input->mapping[channel]].held) > 0;
}

uint32 rider_input_primary_released(const PAD_INPUT *input, uint32 selector)
{
    uint32 channel = pad_combat_chord(selector)->primary;

    FUNCTION_MARKER(0x800C213C, "RASHCDG.BIN");
    return (uint32)((sint32)input->buttons[input->mapping[channel]].held) >> 31;
}

static uint32 chord_pressed(const PAD_INPUT *pad, uint32 chord_idx)
{
    const PAD_COMBAT_CHORD *chord = pad_combat_chord(chord_idx);
    const uint32 *mapping = pad->mapping;
    uint32 held_ticks = pad->buttons[mapping[chord->primary]].held;
    uint32 secondary_button;
    FUNCTION_MARKER(0x800C2178, "RASHCDG.BIN");
    if (((sint32)held_ticks) <= 0 || ((sint32)cur_session->animation_ticks) < ((sint32)(pad->ticks - held_ticks)))
        return 0;
    secondary_button = chord->secondary;
    if (secondary_button == PAD_COMBAT_NO_SECONDARY)
        return 1;
    return ((sint32)pad->buttons[mapping[secondary_button]].held) > 0;
}

void rider_apply_action_input(const PAD_INPUT *input, RIDER_ACTOR *rider)
{
    RIDER_STATE *state = rider->descriptor;
    uint32 changed = 0;
    uint32 code = 0;
    uint32 play = 0;
    FUNCTION_MARKER(0x800C2348, "RASHCDG.BIN");
    if (chord_pressed(input, 8))
        code = 77;
    else if (chord_pressed(input, 4))
        code = 75;
    else if (chord_pressed(input, 3))
        code = 71;
    else if (chord_pressed(input, 7))
    {
        if ((uint32)state->inventory.selected_item == 9)
            code = 38;
        else if ((uint32)state->inventory.selected_item == 5 || (uint32)state->inventory.selected_item == 1)
            code = 148;
        else if ((uint8)((uint32)state->inventory.selected_item - 6) < 3)
            play = 1;
    }
    else if (chord_pressed(input, 5))
    {
        if ((uint32)state->inventory.selected_item - 2 < 2 || (uint32)state->inventory.selected_item == 0 || (uint32)state->inventory.selected_item == 8)
            code = 148;
        else if ((uint8)((uint32)state->inventory.selected_item - 6) < 2)
            play = 1;
    }
    else if (chord_pressed(input, 6))
    {
        if ((uint32)state->inventory.selected_item == 4 || (uint32)state->inventory.selected_item == 6 || (uint32)state->inventory.selected_item == 7)
            code = 148;
        else if ((uint32)state->inventory.selected_item == 8)
            play = 1;
    }
    else if (chord_pressed(input, 1))
    {
        if ((uint32)state->inventory.selected_item == 9)
            code = 32;
        else if ((uint8)((uint32)state->inventory.selected_item - 6) >= 3)
            code = 142;
        else
            play = 1;
    }
    else if (chord_pressed(input, 2))
    {
        if ((uint32)state->inventory.selected_item == 9)
            code = 36;
        else if ((uint8)((uint32)state->inventory.selected_item - 6) < 3)
            play = 1;
        else
            code = 146;
    }
    if (code)
    {
        state->action = ((uint8)code);
        changed = 1;
    }
    else if (play)
    {
        race_audio_play_positioned_sound(rider->motion.spatial.position.x, rider->motion.spatial.position.z, 78, 0);
    }
    if (changed)
    {
        rider_update_target_event(rider);
        RIDER_BODY_STATE *body = rider->motion.body;
        XASSERT(body);

        body->event_marks = (uint8)0;
    }
}

uint32 rider_update_boost_input(struct RIDER_ACTOR *actor_rider_owner, uint32 delta)
{
    FUNCTION_MARKER(0x80074E6C, "RASHCDG.BIN");
    uint32 flags = actor_rider_owner->motion.state_flags;
    uint32 controls;
    if (flags & 0x200)
    {
        uint32 timer = actor_rider_owner->dynamics.event_time + delta;
        actor_rider_owner->dynamics.event_time = timer;
        if (((sint32)environment_tuning.boost_ticks) < ((sint32)timer))
            flags &= ~0x200;
        actor_rider_owner->motion.state_flags = flags;
    }
    controls = actor_rider_owner->motion.input_flags;
    if (controls & 2)
    {
        if (controls & 4)
        {
            sint8 count = actor_rider_owner->pose.boost_count;
            if (count > 0 && controls & 8)
            {
                actor_rider_owner->dynamics.event_time = 0;
                actor_rider_owner->motion.state_flags |= 0x200;
                actor_rider_owner->pose.boost_count = ((uint8)(count - 1));
                if (rider_has_boost_attachment(actor_rider_owner, 0))
                    effect_spawn_boost(actor_rider_owner, 0, 0);
                if (rider_has_boost_attachment(actor_rider_owner, 1))
                    effect_spawn_boost(actor_rider_owner, 1, 2);
            }
            else
            {
                if (!(controls & 0x800))
                    controls |= 0x1800;
                actor_rider_owner->motion.input_flags = controls;
            }
            actor_rider_owner->motion.input_flags &= ~4;
        }
    }
    else
        actor_rider_owner->motion.state_flags &= ~0x200;
    flags = actor_rider_owner->motion.state_flags;
    if (actor_rider_owner->motion.input_flags & 0x40)
        flags &= ~0x200;
    actor_rider_owner->motion.state_flags = flags;
    return 0xFFFFFDFF;
}

static uint32 steering_ratio(uint32 numerator, uint32 denominator)
{
    uint32 magnitude_ratio = fixed_unsigned_ratio((((sint32)numerator) > 0 ? numerator : 0 - numerator), (((sint32)denominator) > 0 ? denominator : 0 - denominator));
    return ((sint32)numerator) > 0 != ((sint32)denominator) > 0 ? 0 - magnitude_ratio : magnitude_ratio;
}

uint32 rider_update_control_forces(RIDER_ACTOR *primary_rider)
{
    uint32 target_angle_bits;

    sint64 steer_interpolation_product;
    sint64 analog_steer_product;
    sint64 target_lateral_product;
    sint64 target_distance_sq_product;
    sint64 steering_velocity_product;
    sint64 target_forward_product;
    sint64 lean_interpolation_product;
    sint64 lean_weight_product;
    sint64 weighted_lean_product;
    uint32 flags;
    RIDER_PHYSICS *specification;
    uint32 mirrored;
    uint32 input_enabled;
    sint32 speed;
    RIDER_ACTOR *linked;
    sint32 previous;
    uint32 steering = 0;
    uint32 enabled = 1;
    FUNCTION_MARKER(0x80072FB4, "RASHCDG.BIN");
    speed = primary_rider->motion.speed;
    specification = primary_rider->physics;
    mirrored = primary_rider->motion.input_flags >> 27 & 1;
    input_enabled = primary_rider->motion.input_flags >> 20 & 1;
    if (primary_rider->motion.mode_flags & 0x600)
        speed = primary_rider->motion.spatial.speed;
    linked = primary_rider->motion.paired_rider;
    previous = (linked ? linked : primary_rider)->motion.spatial.motion_response.state.accumulator;
    if (!mirrored)
    {
        if (input_enabled)
        {
            uint32 low = specification->response_low_speed;
            sint32 player_scale = pad_control.analog[primary_rider->motion.descriptor.state.tag][PAD_ANALOG_STEER];
            sint32 scale;
            if (speed < ((sint32)low))
                scale = specification->steer_acceleration_low;
            else if (speed > ((sint32)specification->response_high_speed))
                scale = specification->steer_acceleration_high;
            else
            {
                sint32 slope = specification->steer_acceleration_slope;
                uint32 base = specification->steer_acceleration_low;
                scale = (steer_interpolation_product = ((sint64)((sint32)(speed - low))) * slope, ((uint32)(((uint64)steer_interpolation_product) >> 16))) + base;
            }
            steering = (analog_steer_product = ((sint64)scale) * player_scale, ((uint32)(((uint64)analog_steer_product) >> 16)));
        }
        else
            enabled = 0;
    }
    else
    {
        uint32 delta[3];
        uint32 forward = 0;
        uint32 direction = 0;
        uint32 distance = 0;
        sint32 angle;
        uint32 slow;
        unsigned i;
        for (i = 0; i < 3; ++i)
        {
            uint32 target = primary_rider->contact.target_pos.values[4 * i / 4];
            uint32 position = primary_rider->motion.spatial.collision.origin.values[i];
            delta[i] = target - position;
        }

        for (i = 0; i < 3; ++i)
        {
            forward += (target_lateral_product = ((sint64)((sint32)delta[i])) * ((sint32)(((uint32)primary_rider->pose.support_n[2 * i / 2]) << 4)), ((uint32)(((uint64)target_lateral_product) >> 16)));
        }

        for (i = 0; i < 3; ++i)
        {
            distance += (target_distance_sq_product = ((sint64)((sint32)delta[i])) * ((sint32)delta[i]), ((uint32)(((uint64)target_distance_sq_product) >> 16)));
        }

        distance = ((sint32)distance) >> 1;
        if (!(primary_rider->motion.input_flags & 0x40000) && ((sint32)distance) >= 17 && ((sint32)distance) <= 536838143)
        {
            uint32 raw = (steering_velocity_product = ((sint64)((sint32)steering_ratio(forward, distance))) * speed, ((uint32)(((uint64)steering_velocity_product) >> 16)));
            uint32 upper_delta;
            upper_delta = specification->steering_limit - raw;
            steering = raw + (((sint32)(raw + specification->steering_limit)) >> 31 & 0 - specification->steering_limit - raw) + (((sint32)upper_delta) >> 31 & upper_delta);
        }
        for (i = 0; i < 3; ++i)
        {
            direction += (target_forward_product = ((sint64)((sint32)delta[i])) * ((sint32)(((uint32)primary_rider->motion.spatial.direction.values[i]) << 4)), ((uint32)(((uint64)target_forward_product) >> 16)));
        }

        slow = primary_rider->motion.spatial.speed < ((sint32)specification->max_speed) >> 1;
        angle = (target_angle_bits = fixed_atan2_angle(forward, direction), ((sint32)target_angle_bits < 0 ? (0 - target_angle_bits) : target_angle_bits));
        if (((sint32)direction) <= 0 || primary_rider->motion.input_flags & 0x400000 && angle >= 171)
        {
            if (slow)
            {
                steering = specification->steering_limit;
                if (((sint32)forward) < 0)
                    steering = 0 - steering;
            }
            primary_rider->motion.input_flags |= 0x400000;
        }
        else if (primary_rider->motion.input_flags & 0x400000)
            primary_rider->motion.input_flags = (primary_rider->motion.input_flags | 0x01000000) & 0xFFBFFFFF;
    }
    if (enabled)
    {
        uint32 mask = (((sint32)steering) < ((sint32)((uint32)previous))) ? 0x100 : ((((sint32)((uint32)previous)) < ((sint32)steering)) ? 0x200 : 0);
        uint32 equal = mask == 0;
        uint32 changed = 0;
        uint32 clear_mask = 0x300;
        if (mirrored && equal)
            mask = 0x100;
        if (!equal)
            changed = (primary_rider->motion.input_flags & mask) == 0;
        flags = primary_rider->motion.input_flags | mask | changed << 7;
        primary_rider->motion.input_flags = flags;
        if (mask == 0x200)
            clear_mask = 0x100;
        if (mask == 0x100)
            clear_mask -= 0x100;
        primary_rider->motion.input_flags = flags & ~clear_mask;
        flags = primary_rider->motion.input_flags | 0x200000;
    }
    else
        flags = primary_rider->motion.input_flags & 0xFFDFFFFF;
    primary_rider->motion.input_flags = flags;
    flags = primary_rider->motion.input_flags;
    primary_rider->motion.spatial.geometry.vertices[0].x = steering;
    {
        uint32 target = 0x7FFFFFFF;
        if (flags & 0x100)
        {
            if (!(flags & 0x200))
                target = primary_rider->dynamics.bank_angle;
        }
        else if (flags & 0x200)
            target = 0 - ((uint32)primary_rider->dynamics.bank_angle);
        if (target == 0x7FFFFFFF)
            flags = primary_rider->motion.input_flags | 0x8000;
        else
        {
            uint32 low;
            uint32 acceleration;
            if (primary_rider->motion.input_flags & 0x80)
            {
                uint32 physics = primary_rider->motion.state_flags;
                physics = (((sint32)target) > 0) ? (physics | 2) : (physics & 0xFFFFFFFD);
                primary_rider->motion.state_flags = physics;
                primary_rider->motion.input_flags &= 0xFFFFFF7F;
            }
            low = specification->response_low_speed;
            if (speed < ((sint32)low))
                acceleration = 0 - specification->lean_acceleration_low;
            else if (speed > ((sint32)specification->response_high_speed))
                acceleration = 0 - specification->lean_acceleration_high;
            else
            {
                sint32 slope = specification->lean_acceleration_slope;
                uint32 base = specification->lean_acceleration_low;
                acceleration = 0 - base - (lean_interpolation_product = ((sint64)((sint32)(speed - low))) * slope, ((uint32)(((uint64)lean_interpolation_product) >> 16)));
            }
            primary_rider->controls.steer_accel = acceleration;
            if (primary_rider->motion.input_flags & 0x200)
                primary_rider->controls.steer_accel = 0 - primary_rider->controls.steer_accel;
            if (primary_rider->motion.state_flags & 2)
            {
                uint32 offset = specification->steer_speed_offset;
                if (((sint32)(0 - offset)) < ((sint32)target))
                {
                    sint32 slope = specification->steer_speed_slope;
                    sint32 current = primary_rider->controls.steer_accel;
                    sint32 weight = (lean_weight_product = ((sint64)((sint32)(target + offset))) * slope, ((uint32)(((uint64)lean_weight_product) >> 16))) + 65536u;
                    primary_rider->controls.steer_accel = (weighted_lean_product = ((sint64)weight) * current, ((uint32)(((uint64)weighted_lean_product) >> 16)));
                }
            }
            flags = primary_rider->motion.input_flags & 0xFFFF7FFF;
        }
    }
    primary_rider->motion.input_flags = flags;
    return flags;
}

static uint32 update_bank_target(struct RIDER_ACTOR *actor_rider_owner);
static sint32 clamp_symmetric(sint32 value, sint32 limit);
static uint32 integrate_steering_response(struct RIDER_ACTOR *actor_rider_owner, uint32 use_linked, sint32 correction, sint32 delta);

static sint32 update_linked_steering(RIDER_ACTOR *rider, uint32 delta)
{
    XASSERT(rider);

    FUNCTION_MARKER(0x80072C7C, "RASHCDG.BIN");
    RIDER_ACTOR *paired_rider = rider->motion.paired_rider;
    uint32 input_flags;
    const RIDER_PHYSICS *physics;
    uint32 seek_target;
    sint32 target_blend = 0;
    sint32 blend_rate = 0;
    sint32 next_blend;
    XASSERT(paired_rider);

    if (paired_rider->dynamics.control_lock_time)
        return 0;
    input_flags = paired_rider->motion.input_flags;
    physics = rider->physics;
    seek_target = input_flags >> 20 & 1;
    if (!rider->motion.speed)
    {
        input_flags &= ~0x300;
        seek_target = 0;
    }
    if (seek_target)
    {
        uint32 mask;
        target_blend = pad_control.analog[(uint32)rider->motion.descriptor.state.tag + ((cur_session->player_count < 2) ? 1 : 2)][PAD_ANALOG_STEER];
        mask = target_blend < (sint32)((uint32)paired_rider->dynamics.steer_blend) ? 0x100 : (sint32)((uint32)paired_rider->dynamics.steer_blend) < target_blend ? 0x200 : 0;
        input_flags |= mask | (mask && !(input_flags & mask)) << 7;
        if (mask == 0x200)
            input_flags &= ~0x100;
        else if (mask == 0x100)
            input_flags &= ~0x200;
        paired_rider->motion.input_flags = input_flags;
    }
    if (input_flags & 0x100)
        blend_rate = input_flags & 0x200 ? 0 : -((sint32)physics->pitch_rate);
    else if (input_flags & 0x200)
        blend_rate = physics->pitch_rate;
    else if (!seek_target)
    {
        seek_target = 1;
        if ((sint32)((uint32)paired_rider->dynamics.steer_blend) > 0)
            blend_rate = -2 * ((sint32)physics->pitch_rate);
        else if ((sint32)((uint32)paired_rider->dynamics.steer_blend) < 0)
            blend_rate = 2 * ((sint32)physics->pitch_rate);
    }
    next_blend = (sint32)((uint32)paired_rider->dynamics.steer_blend) + (sint32)fixed_mul(blend_rate, delta);
    if (seek_target)
    {
        if ((sint32)((uint32)paired_rider->dynamics.steer_blend) == target_blend || (sint32)((uint32)paired_rider->dynamics.steer_blend) < target_blend && next_blend > target_blend || (sint32)((uint32)paired_rider->dynamics.steer_blend) > target_blend && next_blend < target_blend)
            next_blend = target_blend;
    }
    if (next_blend < -65536)
        next_blend = -65536;
    if (next_blend > 65536)
        next_blend = 65536;
    paired_rider->dynamics.steer_blend = next_blend;
    if (rider->motion.speed <= 32768)
        return 0;
    sint32 weighted_blend = (sint32)fixed_mul(next_blend, physics->pitch_damping);
    return fixed_signed_ratio(weighted_blend, rider->motion.speed);
}

uint32 rider_update_bank_steering(struct RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x80073D74, "RASHCDG.BIN");
    sint32 speed = rider->motion.speed;
    sint32 steer_phase;
    if (!rider->dynamics.bank_angle || speed <= 32768)
    {
        rider->motion.spatial.motion_response.state.accumulator = 0;
        steer_phase = rider->pose.steer_angle / 2;
    }
    else
    {
        const RIDER_PHYSICS *physics = rider->physics;
        sint32 bank_angle = (sint32)((uint32)rider->dynamics.bank_angle) + (sint32)((uint32)rider->dynamics.steer_reference);
        sint32 bank_tangent;
        sint32 lateral_accel;
        sint32 roll_gain = (sint32)fixed_mul(physics->roll_speed_coefficient, speed) + 65536;
        sint32 steer_gain = (sint32)fixed_mul(physics->steer_speed_coefficient, speed) + 65536;
        if (bank_angle < -91505)
            bank_angle = -91505;
        if (bank_angle > 91505)
            bank_angle = 91505;
        bank_tangent = angle_tangent((uint32)((652LL * bank_angle) >> 16));
        lateral_accel = (sint32)fixed_mul(rider->dynamics.gravity.y, bank_tangent) + rider->dynamics.gravity.x;
        sint32 gain_ratio = fixed_signed_ratio(roll_gain, steer_gain);
        sint32 weighted_turn_rate = gain_ratio;
        if (gain_ratio <= 64879)
        {
            sint32 target_turn_rate = fixed_signed_ratio(lateral_accel, (sint32)fixed_mul(65536 - gain_ratio, speed));
            if (target_turn_rate < -(sint32)physics->steering_limit)
                target_turn_rate = -(sint32)physics->steering_limit;
            if (target_turn_rate > (sint32)physics->steering_limit)
                target_turn_rate = physics->steering_limit;
            rider->motion.spatial.motion_response.state.accumulator = target_turn_rate;
            weighted_turn_rate = (sint32)fixed_mul(gain_ratio, target_turn_rate);
        }
        else
            rider->motion.spatial.motion_response.state.accumulator = gain_ratio;
        if ((sint8)rider->motion.model.part_idx >= 2)
            return 0;
        sint32 turn_curvature = fixed_signed_ratio(weighted_turn_rate, speed);
        sint32 steer_angle = (sint32)(((sint64)turn_curvature * (sint32)physics->steering_scale) >> 16);
        if (steer_angle < -51471)
            steer_angle = -51471;
        if (steer_angle > 51471)
            steer_angle = 51471;
        steer_phase = (163 * steer_angle) >> 14;
    }
    rider->pose.steer_angle = (uint16)steer_phase;
    return steer_phase;
}

static void update_steering_list(RIDER_LIST_NODE *list, sint32 delta)
{
    FUNCTION_MARKER(0x80074C84, "RASHCDG.BIN");
    RIDER_LIST_NODE *link = list->prev;
    while (link != list)
    {
        RIDER_ACTOR *rider = link->rider;
        XASSERT(rider);

        RIDER_BODY_STATE *body = rider->motion.body;
        sint32 paired_correction = 0;
        if (rider_body_require(body)->action_flags & 0x10)
            paired_correction = update_linked_steering(rider, delta);
        if (rider->motion.input_flags & 0x80000)
        {
            uint32 use_linked = 0;
            if (rider->motion.paired_rider)
                use_linked = rider->list_node.next != 0;
            integrate_steering_response(rider, use_linked, paired_correction, delta);
        }
        link = link->prev;
    }
}

static void update_control_list(RIDER_LIST_NODE *list, sint32 delta)
{
    FUNCTION_MARKER(0x80073874, "RASHCDG.BIN");
    RIDER_LIST_NODE *link = list->prev;
    while (link != list)
    {
        RIDER_ACTOR *rider = link->rider;
        XASSERT(rider);

        uint32 flags = rider->motion.input_flags;
        uint32 mirrored = flags >> 27 & 1;
        uint32 physics_active = (rider->motion.mode_flags & 0x600) != 0;
        SESSION_STATE *race = cur_session;
        uint32 player = rider->motion.descriptor.state.tag;
        flags &= ~0x100000;
        rider->motion.input_flags = flags;
        if (player < race->player_count && !mirrored)
        {
            PAD_INPUT *record = &pad_latched[player];
            if (record->analog)
            {
                flags |= 0x100000;
                rider->motion.input_flags = flags;
            }
            if (rider_body_require(rider->motion.body)->action_flags & 0x10 && race->pad_count >= 2)
            {
                uint32 index = 3 * (player + (race->player_count < 2 ? 1 : 2));
                RIDER_ACTOR *linked = rider->motion.paired_rider;
                XASSERT(linked);

                uint32 linked_flags = linked->motion.input_flags;
                if (pad_latched[index / 3].analog)
                    linked_flags |= 0x100000;
                else
                    linked_flags &= ~0x100000;
                linked->motion.input_flags = linked_flags;
            }
        }
        flags = rider->motion.input_flags & ~0x80000;
        rider->motion.input_flags = flags;
        if ((physics_active || rider->motion.state_flags & 0x40) && rider->motion.mode_flags & 0x1FF)
            goto next_actor;
        if (rider->dynamics.control_lock_time)
        {
            rider_update_bank_steering(rider);
            goto next_actor;
        }
        if (mirrored && flags >> 13 & 1)
        {
            RIDER_PHYSICS *specification = rider->physics;
            if (flags & 0x4000)
            {
                sint32 side = vector3_dot((rider->motion.spatial.collision.basis.values + 6), &rider->pose.steer_dir[0]);
                uint32 forward = vector3_dot(rider->motion.spatial.collision.basis.values, &rider->pose.steer_dir[0]);
                sint32 angle = (sint32)(((sint64)25736 * ((sint32)fixed_atan2_angle(forward, (uint32)-side))) >> 8);
                sint32 difference = (angle > 0 ? 102943 : -102943) - angle;
                sint32 divisor = specification->steering_limit;
                rider->dynamics.effect_time = fixed_signed_ratio((difference < 0 ? (0 - ((uint32)difference)) : (uint32)difference), divisor);
                rider->motion.spatial.motion_response.state.accumulator = ((difference < 0) ? (0 - ((uint32)divisor)) : ((uint32)divisor));
                rider->motion.input_flags &= ~0x4000;
            }
            {
                sint32 remaining = rider->dynamics.effect_time;
                sint32 steering = 0;
                flags = rider->motion.input_flags;
                if (remaining <= 0)
                    flags &= ~0x2000;
                else
                    steering = rider->motion.spatial.motion_response.state.accumulator;
                rider->motion.input_flags = flags;
                rider->motion.spatial.motion_response.state.accumulator = steering;
                if (rider->motion.paired_rider)
                    rider->motion.paired_rider->motion.spatial.motion_response.state.accumulator = steering;
                rider->dynamics.effect_time = remaining - delta;
                update_bank_target(rider);
            }
            goto next_actor;
        }
        {
            RIDER_BODY_STATE *specification = rider->motion.body;
            sint32 speed = (physics_active ? (uint32)rider->motion.spatial.speed : (uint32)rider->motion.speed);
            if (speed > 0 || rider_body_require(specification)->mode < 2 && (flags & 0x42) == 2)
            {
                if (flags & 0x2000 && !(flags & 0x300))
                {
                    if (((sint32)vector3_dot(&rider->pose.steer_dir[0], rider->motion.spatial.collision.basis.values)) <= 0)
                        flags |= 0x100;
                    else
                        flags |= 0x200;
                    flags &= ~0x2000;
                    rider->motion.input_flags = flags;
                }
                rider_update_control_forces(rider);
                rider->motion.input_flags |= 0x80000;
            }
            else if (!(rider->motion.state_flags & 0x18000000) || !(flags & 0x300))
            {
                RIDER_ACTOR *linked = rider->motion.paired_rider;
                rider->motion.spatial.motion_response.state.accumulator /= 2;
                rider->dynamics.bank_angle /= 2;
                rider->dynamics.steer_blend /= 2;
                rider->dynamics.steer_angle = rider->dynamics.steer_reference;
                rider->pose.steer_angle = ((uint16)(rider->pose.steer_angle / 2));
                rider->dynamics.heading_angle /= 2;
                rider->controls.pitch_angle = (sint32)rider->controls.pitch_angle / 2;
                if (linked)
                    linked->motion.spatial.motion_response.state.accumulator /= 2;
            }
        }
    next_actor:
        link = link->prev;
    }
}

static void prepare_pool(sint32 delta)
{
    sint32 remaining = (*actor_pools[0].last_idx);
    uint32 rider_index = 0;
    while (remaining >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && rider_index < actor_pool_state[0].capacity && rider_index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[rider_index];
        if (rider->motion.input_flags & 0x8000000)
        {
            uint32 state = rider->motion.state_flags;
            rider->motion.state_flags = state & 0xF7FFFFFF;
            if (state & 0x200)
                rider->speed.target_speed = rider->physics->max_speed << 1;
        }
        if (rider->events.control_timer)
        {
            uint32 step = (uint32)fixed_mul(delta, rider->contact.blend_rate);
            uint32 phase = rider->contact.blend_phase;
            uint32 excess, axis, timer_step, next;
            sint32 timer;
            if (((sint16)rider->events.control_timer) < 0)
                phase -= step;
            else
                phase += step;
            excess = 0x10000 - phase;
            phase = (phase & ~((sint32)phase >> 31)) + (excess & (sint32)excess >> 31);
            rider->contact.blend_phase = phase;
            for (axis = 0; axis < 3; ++axis)
            {
                uint32 blend_offset = (uint32)(((sint64)rider->contact.blend_delta.values[4 * axis / 4] * (sint32)phase) >> 16);
                rider->contact.target_pos.values[4 * axis / 4] += blend_offset;
            }
            timer_step = (sint32)(((uint32)delta << 8) + 0x8000) >> 16;
            timer = ((sint16)rider->events.control_timer);
            if (timer < 0)
            {
                next = timer + timer_step;
                if ((sint32)next > 0)
                    next = 0;
            }
            else if ((sint32)(timer - timer_step) > 0)
                next = rider->events.control_timer - timer_step;
            else
            {
                uint32 queued = rider_event_count(&rider->events);
                XASSERT(queued <= RIDER_EVENT_CAPACITY);

                const RIDER_EVENT *packet = queued ? rider_event_at(&rider->events, queued - 1) : NULL;
                uint32 kind;
                if (packet)
                    kind = packet->code;
                if (packet && (kind == 3 || kind == 4 && timer == 1 || kind - 5 < 13))
                    next = 1;
                else
                {
                    uint32 magnitude = vector3_length(rider->contact.blend_delta.values);
                    if ((sint32)magnitude < 16)
                    {
                        rider->contact.blend_phase = 0;
                        next = 0;
                    }
                    else
                    {
                        rider->contact.blend_rate = fixed_unsigned_ratio(163840, magnitude);
                        next = (sint32)(0 - ((fixed_unsigned_ratio(magnitude, 163840) << 8) + 0x8000)) >> 16;
                    }
                }
            }
            rider->events.control_timer = (uint16)next;
        }
        if (rider->motion.mode_flags & 0x8001800)
            rider_update_motion_list(rider);
        --remaining;
        ++rider_index;
    }
}

static void prepare_riders(void)
{
    RIDER_LIST_NODE *link = rider_lists.heads[1].prev;
    while (link != &rider_lists.heads[1])
    {
        RIDER_ACTOR *rider = link->rider;
        ACTOR_SPATIAL *spatial = &rider->motion.spatial;
        RIDER_PHYSICS *specification = rider->physics;
        uint32 lateral = rider->dynamics.heading_angle, linked = (rider->motion.paired_rider != NULL) != 0;
        sint32 absolute = lateral + ((sint32)lateral >> 31) ^ (sint32)lateral >> 31;
        uint32 stale = 0;
        sint32 threshold;
        uint32 flags;
        uint32 state;
        uint32 fast;
        if (rider->motion.state_flags & 4)
            stale = rider->dynamics.angular_limit >> 31;
        threshold = specification->slide_speed_threshold;
        if (linked && (sint32)lateral > 0)
            threshold /= 2;
        fast = absolute >= threshold;
        flags = rider->motion.input_flags;
        flags |= (flags & 0x8000000 && ((sint32)specification->ground_traction_min) < absolute) ? 16 : 0;
        state = rider->motion.state_flags;
        rider->motion.input_flags = flags;
        if (!(state & 0x400) && flags & 0x300 && (fast || stale) && !(flags & 0x20000000))
        {
            state = rider->motion.mode_flags;
            state = spatial->road_position.direction < 0 ? state | 0x400000 : state & 0xFFBFFFFF;
            rider->motion.mode_flags = state;
            rider->dynamics.angular_limit = 0;
            if (linked && ((sint32)((uint32)rider->dynamics.heading_angle)) > 0)
                state = rider->motion.mode_flags | 0x820;
            else
            {
                uint32 extra = 0;
                if (rider->motion.state_flags & 0x400 || stale && !rider->controls.brake_command || fast && (((sint32)((uint32)rider->dynamics.heading_angle)) < 0 && rider->motion.input_flags & 0x100 || ((sint32)((uint32)rider->dynamics.heading_angle)) > 0 && rider->motion.input_flags & 0x200))
                    extra = 1;
                state = rider->motion.mode_flags | 0x800 | 32 + (extra << 5);
            }
            rider->motion.mode_flags = state;
            threshold = rider->motion.speed;
            if (threshold < 65536)
                threshold = 65536;
            rider->motion.speed = threshold;
        }
        if (!rider->controls.pitch_angle && !rider->controls.pitch.motion.rate && !rider->controls.pitch.motion.accel)
        {
            state = rider->motion.mode_flags;
            if (!(state & 0x7FF) && rider_body_require(rider->motion.body)->mode >= 2)
                rider->motion.mode_flags = state | 0x880;
        }
        {
            uint32 grip = environment_tuning.surface_grip[(uint32)((sint32)((sint8)spatial->collision.material))];
            rider->dynamics.rolling_force = 0;
            rider->dynamics.friction_force = 0;
            if (!(rider->motion.state_flags & 0x400))
            {
                sint32 force;
                uint32 coefficient;
                force = 0 - (uint32)(((sint64)(sint32)grip * ((sint32)rider->motion.speed_sq)) >> 16);
                if (((rider->motion.input_flags & 0x8000000) ? 0 : 117188) >= rider->motion.speed)
                    force = 0;
                coefficient = specification->steer_damping;
                if ((uint32)rider->motion.descriptor.state.tag < cur_session->player_count && ((sint8)game_options.session_setting))
                {
                    RIDER_ACTOR *other = rider_actor_roots.players[(uint32)rider->motion.descriptor.state.tag == 0];
                    XASSERT(other != NULL);
                    if (other && ((sint32)(((uint32)other->motion.spatial.race_progress) + 49152)) < spatial->race_progress)
                        coefficient -= specification->steer_response;
                }
                rider->dynamics.friction_force = ((uint32)(((sint64)force * (sint32)coefficient) >> 16));
                lateral = rider->dynamics.heading_angle;
                rider->dynamics.rolling_force = ((uint32)(((sint64)force * (sint32)specification->steer_gain) >> 16));
                if (lateral)
                {
                    absolute = lateral + ((sint32)lateral >> 31) ^ (sint32)lateral >> 31;
                    coefficient = (uint32)(((sint64)((sint32)specification->steer_restore) * absolute) >> 16) + 65536;
                    grip = (uint32)(((sint64)((sint32)rider->dynamics.rolling_force) * (sint32)coefficient) >> 16);
                    rider->dynamics.friction_force = ((uint32)(((sint64)((sint32)rider->dynamics.friction_force) * (sint32)coefficient) >> 16));
                    rider->dynamics.rolling_force = grip;
                }
            }
        }
        rider->dynamics.net_drag = rider->dynamics.base_drag + rider->dynamics.friction_force;
        rider->dynamics.brake_load = ((uint32)(((sint64)((sint32)specification->brake_force_scale) * rider->dynamics.gravity.y) >> 16));
        flags = rider->motion.input_flags;
        if (flags & 0x20)
        {
            if (spatial->collision.basis.values[7] < 0)
                threshold = 2343777;
            else if (spatial->collision.basis.values[7] >= 3851)
                threshold = 1757832;
            else
            {
                threshold = (uint32)(((sint64)((((uint32)spatial->collision.basis.values[7] << 12) / 3850) << 4) * -585945) >> 16) + 2343777;
            }
            rider->motion.state_flags = (threshold < rider->motion.speed && !linked ? rider->motion.state_flags | 0x80 : rider->motion.state_flags & 0xFFFFFF7F);
        }
        else
        {
            state = rider->motion.state_flags;
            if (!(flags & 0x40))
                state &= 0xFFFFFF7F;
            rider->motion.state_flags = state;
        }
        {
            uint32 divisor = (((sint32)specification->brake_force_divisor) >> 1) + ((sint32)(specification->brake_force_divisor - 2) >> 31);
            sint32 inverse = divisor ? 0x80000000 / divisor : 0xFFFFFFFF;
            uint32 brake_limit = (uint32)(((sint64)((sint32)rider->dynamics.brake_load) * inverse) >> 16), bonus = 0;
            rider->controls.brake_limit = brake_limit;
            if (rider->motion.state_flags & 0x80 && rider->motion.speed < ((sint32)specification->lean_angle_offset))
                bonus = 13106;
            brake_limit += bonus - 6553;
            rider->controls.brake_limit = brake_limit;
            if ((sint32)brake_limit < 0)
                brake_limit = 0;
            rider->controls.brake_limit = brake_limit;
        }
        link = link->prev;
    }
}

static void update_controls(sint32 delta)
{
    RIDER_LIST_NODE *link = rider_lists.heads[1].prev;
    while (link != &rider_lists.heads[1])
    {
        RIDER_ACTOR *rider = link->rider;
        ACTOR_SPATIAL *spatial = &rider->motion.spatial;
        uint32 cooldown = rider->dynamics.control_lock_time;
        if (cooldown)
        {
            if ((sint32)cooldown > 0)
            {
                cooldown -= delta;
                rider->dynamics.control_lock_time = cooldown;
                if ((sint32)cooldown < 0)
                    cooldown = 0;
                rider->dynamics.control_lock_time = cooldown;
            }
            rider->controls.brake_command = 0;
            rider->controls.drive_command = 0;
        }
        else
        {
            uint32 flags = rider->motion.input_flags, mirrored = flags >> 27 & 1;
            uint32 assisted = flags >> 20 & 1;
            RIDER_PHYSICS *specification = rider->physics;
            uint32 command = 0, throttle = 0, brake = 0, accelerating, braking;
            if (!mirrored)
            {
                if (assisted)
                {
                    sint32 scale = pad_control.analog[rider->motion.descriptor.state.tag][PAD_ANALOG_DRIVE];
                    command = 0 - (uint32)(((sint64)(sint32)(scale < 0 ? rider->controls.drive_limit : rider->controls.brake_limit) * scale) >> 16);
                }
            }
            else if (rider->motion.state_flags & 0x80000)
                command = 0 - rider->controls.brake_limit;
            else
            {
                sint32 bound = 0x7FFF0000;
                if ((sint32)rider->speed.target_distance > 0)
                {
                    uint32 difference = rider->speed.target_speed_sq - rider->motion.speed_sq;
                    uint32 divisor = (rider->controls.brake_limit - rider->dynamics.base_drag) << 1;
                    int positive = (sint32)difference > 0, positive_divisor = (sint32)divisor > 0;
                    uint32 quotient = fixed_unsigned_ratio(positive ? difference : 0 - difference, positive_divisor ? divisor : 0 - divisor);
                    bound = positive == positive_divisor ? rider->speed.target_distance + quotient : rider->speed.target_distance - quotient;
                }
                if (bound > 0x20000)
                {
                    uint32 difference = rider->speed.target_speed - rider->motion.speed, divisor = delta;
                    uint32 drag = rider->dynamics.net_drag, desired;
                    int positive = (sint32)difference > 0, positive_divisor = delta > 0;
                    desired = fixed_unsigned_ratio(positive ? difference : 0 - difference, positive_divisor ? divisor : 0 - divisor);
                    if (positive != positive_divisor)
                        desired = 0 - desired;
                    command = desired - drag;
                    if ((sint32)command >= 0)
                    {
                        if ((sint32)command > (sint32)specification->engine_force_scale)
                            command = specification->engine_force_scale;
                    }
                    else
                    {
                        uint32 limit = 0 - rider->controls.brake_limit;
                        command += rider->dynamics.friction_force;
                        if ((sint32)command <= (sint32)limit)
                            command = limit;
                    }
                }
                else if (bound <= 0)
                {
                    command = 0 - rider->controls.brake_limit;
                    rider->motion.state_flags |= 0x80000;
                }
            }
            if (mirrored)
            {
                if ((sint32)command < 0)
                {
                    brake = 0 - command;
                    rider->controls.drive_command = 0;
                    flags = rider->motion.input_flags;
                    if ((sint32)brake < ((sint32)rider->controls.brake_command))
                        flags &= 0xFFFFFFBF;
                    else
                        flags |= (flags & 0x40) ? 0x40 : 0x60;
                    rider->motion.input_flags = flags;
                    rider->motion.input_flags &= 0xFFFFFFFD;
                }
                else if ((sint32)command > 0)
                {
                    throttle = command;
                    flags = rider->motion.input_flags;
                    rider->controls.brake_command = 0;
                    rider->motion.input_flags = flags & 0xFFFFFFBF;
                    if (flags & 0x10)
                    {
                        uint32 limit = rider_physics_drive_limit(specification, rider->dynamics.gravity.y, rider->dynamics.steer_angle, environment_tuning.surface_drive[(uint32)((sint32)((sint8)spatial->collision.material))]);
                        if ((sint32)throttle > (sint32)limit)
                            throttle = limit;
                        rider->motion.input_flags &= 0xFFFFFFEF;
                    }
                    flags = rider->motion.input_flags;
                    if ((sint32)throttle >= ((sint32)rider->controls.drive_command))
                        flags |= (flags & 2) ? 2 : 3;
                    else
                        flags &= 0xFFFFFFFD;
                    rider->motion.input_flags = flags;
                }
                else
                    rider->motion.input_flags &= 0xFFFFFFBD;
            }
            else if (assisted)
            {
                if ((sint32)command < 0)
                {
                    brake = 0 - command;
                    flags = rider->motion.input_flags;
                    rider->controls.drive_command = 0;
                    rider->motion.input_flags = (flags | 0x40) & 0xFFFFFFFD;
                }
                else if ((sint32)command > 0)
                {
                    throttle = command;
                    flags = rider->motion.input_flags;
                    rider->controls.brake_command = 0;
                    rider->motion.input_flags = flags & 0xFFFFFFBF | 2;
                }
                else
                    rider->motion.input_flags &= 0xFFFFFFBD;
            }
            flags = rider->motion.input_flags;
            accelerating = flags >> 1 & 1;
            braking = flags >> 6 & 1;
            if (!mirrored)
            {
                if ((rider->motion.paired_rider != NULL) && rider->list_node.next)
                    rider_begin_paired_recovery(rider);
                rider_update_boost_input(rider, delta);
                if (rider_actor_roots.secondary)
                {
                    RIDER_ACTOR *other = rider_actor_roots.players[((uint16)rider->motion.descriptor.state.tag) == 0];
                    XASSERT(other != NULL);
                    XASSERT(other);

                    if (!(other->motion.mode_flags & 0x10000000))
                    {
                        sint32 dx = spatial->position.x - other->motion.spatial.position.x;
                        sint32 dz = spatial->position.z - other->motion.spatial.position.z;
                        sint32 x = (dx >> 16) + (dx >> 31) ^ dx >> 31;
                        sint32 z = (dz >> 16) + (dz >> 31) ^ dz >> 31;
                        sint32 distance;
                        sint32 side;
                        uint32 threshold;
                        if (x < z)
                        {
                            sint32 exchange = x;
                            x = z;
                            z = exchange;
                        }
                        side = z + (uint32)(z >> 1);
                        distance = x - (uint32)(x >> 5) - (x >> 7) + (side >> 2) + (side >> 6);
                        threshold = environment_tuning.linked_default_range;
                        threshold += -((sint8)game_options.session_setting) & environment_tuning.linked_range - threshold;
                        if (rider->motion.mode_flags & 0x10000000)
                        {
                            if (((sint32)threshold) < distance || !(flags & 2) || flags & 0x40 || spatial->speed < ((sint32)fixed_mul(environment_tuning.linked_self_min_speed, specification->max_speed)) || other->motion.spatial.speed < ((sint32)fixed_mul(environment_tuning.linked_peer_min_speed, other->physics->max_speed)) || other->motion.mode_flags & 0x7EC || distance < 5 && other->motion.input_flags & 0x40)
                                rider->motion.mode_flags &= 0xEFFFFFFF;
                        }
                        else if (distance < ((sint32)threshold) && ((sint32)vector3_dot(spatial->direction.values, other->motion.spatial.direction.values)) > 45875)
                        {
                            uint32 dot = 0;
                            dot += (uint32)((((sint64)(other->motion.spatial.collision.origin.x - spatial->collision.origin.x)) * (spatial->direction.x * 16)) >> 16);
                            dot += (uint32)((((sint64)(other->motion.spatial.collision.origin.y - spatial->collision.origin.y)) * (spatial->direction.y * 16)) >> 16);
                            dot += (uint32)((((sint64)(other->motion.spatial.collision.origin.z - spatial->collision.origin.z)) * (spatial->direction.z * 16)) >> 16);
                            if (((sint32)dot) > 0 && flags & 2 && !(flags & 0x40) && !(spatial->surface_contact.state.flags & 1) && rider->motion.descriptor.state.tag < cur_session->player_count && !collision_state.pending_player_interactions[rider->motion.descriptor.state.tag] && spatial->speed < ((sint32)((uint32)other->motion.spatial.speed + 585944)) && ((sint32)fixed_mul(environment_tuning.linked_self_min_speed, specification->max_speed)) < spatial->speed && ((sint32)fixed_mul(environment_tuning.linked_peer_min_speed, other->physics->max_speed)) < other->motion.spatial.speed)
                                rider->motion.mode_flags |= 0x10000000;
                        }
                        if (spatial->race_progress <= 1228799 || other->motion.spatial.race_progress <= 1228799)
                            rider->motion.mode_flags &= 0xEFFFFFFF;
                    }
                    if (rider->motion.mode_flags & 0x10000000)
                    {
                        uint32 dot = 0, pull, damping, desired, lower, upper, phase;
                        dot += (uint32)((((sint64)(other->motion.spatial.collision.origin.x - spatial->collision.origin.x)) * (spatial->direction.x * 16)) >> 16);
                        dot += (uint32)((((sint64)(other->motion.spatial.collision.origin.y - spatial->collision.origin.y)) * (spatial->direction.y * 16)) >> 16);
                        dot += (uint32)((((sint64)(other->motion.spatial.collision.origin.z - spatial->collision.origin.z)) * (spatial->direction.z * 16)) >> 16);
                        pull = (uint32)fixed_mul(environment_tuning.linked_pull, dot);
                        damping = (uint32)fixed_mul(environment_tuning.linked_damping, rider->motion.speed - (uint32)other->motion.speed);
                        desired = pull - damping;
                        lower = 0 - rider->controls.brake_limit;
                        desired += (sint32)(desired - lower) >> 31 & lower - desired;
                        desired += (sint32)(rider->controls.drive_limit - (pull - damping)) >> 31 & rider->controls.drive_limit - (pull - damping);
                        phase = (uint32)fixed_mul(desired, delta);
                        desired = rider->motion.speed + phase;
                        rider->speed.target_speed = desired;
                        upper = rider->physics->max_speed - (desired - 585944);
                        rider->motion.input_flags |= 0x1000000;
                        rider->speed.target_speed = (desired & ~((sint32)desired >> 31)) + (upper & (sint32)upper >> 31);
                    }
                }
            }
            if (assisted)
            {
                rider->controls.drive_command = throttle;
                rider->controls.brake_command = brake;
            }
            else
            {
                uint32 current;
                uint32 step;
                uint32 next;
                step = (uint32)(((sint64)(sint32)((uint32)(((sint64)((sint32)(accelerating ? specification->throttle_rise_rate : specification->throttle_fall_rate)) * ((sint32)rider->controls.drive_limit)) >> 16)) * delta) >> 16);
                current = rider->controls.drive_command;
                next = accelerating ? current + step : current - step;
                if (mirrored && (accelerating ? (sint32)current <= (sint32)throttle && (sint32)throttle < (sint32)next : (sint32)next < (sint32)throttle && (sint32)current >= (sint32)throttle))
                    next = throttle;
                if (!accelerating)
                {
                    rider->controls.drive_command = next;
                    if ((sint32)next < 0)
                        next = 0;
                }
                rider->controls.drive_command = next;
                step = (uint32)(((sint64)(sint32)((uint32)(((sint64)((sint32)(braking ? specification->brake_rise_rate : specification->brake_fall_rate)) * ((sint32)rider->controls.brake_limit)) >> 16)) * delta) >> 16);
                current = rider->controls.brake_command;
                next = braking ? current + step : current - step;
                if (mirrored && (braking ? (sint32)current <= (sint32)brake && (sint32)brake < (sint32)next : (sint32)next < (sint32)brake && (sint32)current >= (sint32)brake))
                    next = brake;
                if (!braking)
                {
                    rider->controls.brake_command = next;
                    if ((sint32)next < 0)
                        next = 0;
                }
                rider->controls.brake_command = next;
            }
            {
                uint32 moving = spatial->speed;
                rider->dynamics.brake_slip = (spatial->speed ? (0 - braking) & 0xFFFF0000 : 0);
                rider->dynamics.drive_slip = (moving ? (0 - accelerating) & 0xFFFF0000 : 0);
            }
            if (!accelerating && (!mirrored || !rider->controls.drive_command))
            {
                uint32 difference = rider->dynamics.rolling_force - rider->dynamics.friction_force;
                uint32 friction = rider->dynamics.rolling_force, drag = rider->dynamics.net_drag;
                rider->dynamics.friction_force = friction;
                rider->dynamics.net_drag = drag + difference;
            }
            if ((sint32)(0 - rider->dynamics.friction_force) >= ((sint32)rider->controls.brake_command))
                rider->controls.brake_command = 0;
            else
            {
                rider->dynamics.friction_force = 0;
                rider->dynamics.net_drag = rider->dynamics.base_drag;
            }
        }
        link = link->prev;
    }
}

static void update_physics(sint32 delta)
{
    RIDER_LIST_NODE *link = rider_lists.heads[1].prev;
    while (link != &rider_lists.heads[1])
    {
        RIDER_ACTOR *rider = link->rider;
        ACTOR_SPATIAL *spatial = &rider->motion.spatial;
        RIDER_PHYSICS *specification = rider->physics;
        RIDER_BODY_STATE *body = rider->motion.body;
        uint32 throttle;
        uint32 brake;
        sint32 grip;
        uint32 steer_mag;
        uint32 slip;
        uint32 traction;
        uint32 drive;
        uint32 brake_force;
        uint32 target_pitch = 0;
        uint32 pitch_transition = 0;
        uint32 grip_load, lateral_grip, longitudinal_grip, heading_rate, side_gravity;
        sint32 pitch_origin;
        uint32 lean_command;
        sint32 acceleration;
        uint32 integrated_speed;
        uint32 slope_blend;
        uint32 grip_mag;
        sint32 heading_mag;
        uint32 normalization_divisor;
        uint32 traction_load;
        uint32 drive_slip;
        uint32 brake_slip;
        uint32 inv_grip_sq, contact_flags, motion_flags, prev_speed, skidding, stopping;
        int eligible = 0, shallow_bank;
        if (!(spatial->surface_contact.state.flags & 1))
            eligible = 1;
        else
        {
            const ROAD_PIECE *piece = spatial->route.state.piece_ref;
            XASSERT(piece != NULL);
            XASSERT(piece);

            if ((sint32)(vector3_dot(spatial->direction.values, piece->normal) ^ spatial->route.state.lateral) < 0)
                eligible = 1;
        }
        throttle = rider->controls.drive_limit;
        if (((sint32)rider->controls.drive_command) < (sint32)throttle)
            throttle = rider->controls.drive_command;
        brake = rider->controls.brake_limit;
        rider->controls.drive_command = throttle;
        if (((sint32)rider->controls.brake_command) < (sint32)brake)
            brake = rider->controls.brake_command;
        grip = environment_tuning.surface_drive[(uint32)((sint32)((sint8)spatial->collision.material))];
        rider->controls.brake_command = brake;
        if (rider->dynamics.brake_slip || rider->dynamics.drive_slip)
        {
            uint32 grip_load_sq, lateral_grip_sq, longitudinal_grip_sq;
            grip_load = (uint32)fixed_mul(grip, rider->dynamics.gravity.y);
            grip_load_sq = (uint32)fixed_mul(grip_load, grip_load);
            grip_mag = (sint32)grip_load_sq < 0 ? 0 - grip_load_sq : grip_load_sq;
            normalization_divisor = ((sint32)grip_mag >> 1) + ((sint32)(grip_mag - 2) >> 31);
            inv_grip_sq = normalization_divisor ? 0x80000000 / normalization_divisor : 0xFFFFFFFF;
            if ((sint32)grip_load_sq < 0)
                inv_grip_sq = 0 - inv_grip_sq;
            lateral_grip = (uint32)fixed_mul(rider->dynamics.steer_angle, specification->lateral_grip_scale);
            lateral_grip_sq = (uint32)fixed_mul(lateral_grip, lateral_grip);
            if (rider->dynamics.drive_slip)
            {
                longitudinal_grip = (uint32)fixed_mul(throttle, specification->drive_grip_scale);
                longitudinal_grip_sq = (uint32)fixed_mul(longitudinal_grip, longitudinal_grip);
                rider->dynamics.drive_slip = ((uint32)fixed_mul(lateral_grip_sq + longitudinal_grip_sq, inv_grip_sq));
            }
            else
            {
                longitudinal_grip = (uint32)fixed_mul(brake, specification->brake_grip_scale);
                longitudinal_grip_sq = (uint32)fixed_mul(longitudinal_grip, longitudinal_grip);
                rider->dynamics.brake_slip = ((uint32)fixed_mul(lateral_grip_sq + longitudinal_grip_sq, inv_grip_sq));
            }
        }
        steer_mag = rider->dynamics.steer_angle;
        steer_mag = steer_mag + ((sint32)steer_mag >> 31) ^ (sint32)steer_mag >> 31;
        grip_load = (uint32)fixed_mul(grip, rider->dynamics.gravity.y);
        {
            int positive = (sint32)grip_load > 0;
            int positive_coefficient = (sint32)specification->lateral_grip_scale > 0;
            grip_load = (uint32)fixed_mul(grip, rider->dynamics.gravity.y);
            slip = fixed_unsigned_ratio(positive ? grip_load : 0 - grip_load, positive_coefficient ? specification->lateral_grip_scale : 0 - specification->lateral_grip_scale);
            if (positive != positive_coefficient)
                slip = 0 - slip;
            slip -= steer_mag;
        }
        if ((sint32)rider->controls.pitch_angle >= 11439)
            traction = 0x10000;
        else if ((sint32)rider->controls.pitch_angle < -11438)
            traction = 0xFFFF0000;
        else if (rider->motion.speed)
        {
            traction = (uint32)(((sint64)(sint32)(rider->controls.drive_command - rider->controls.brake_command + rider->dynamics.friction_force) * (sint32)((uint32)(((sint64)((sint16)rcos((((((uint32)rider->dynamics.bank_angle) * 163) >> 13 & 0x1FFE) + 1) >> 1) * 16) * ((sint32)specification->brake_force_divisor)) >> 16))) >> 16);
            if ((sint32)traction > 0)
            {
                traction_load = (uint32)(((sint64)((sint32)specification->traction_load_scale) * rider->dynamics.gravity.y) >> 16);
                traction = (sint32)traction_load > 0 ? fixed_unsigned_ratio(traction, traction_load) : 0 - fixed_unsigned_ratio(traction, 0 - traction_load);
                if ((sint32)traction <= 65535)
                    rider->motion.state_flags &= 0xFFFFFEFF;
            }
            else if ((sint32)traction < 0)
            {
                traction = (sint32)rider->dynamics.brake_load > 0 ? 0 - fixed_unsigned_ratio(0 - traction, rider->dynamics.brake_load) : fixed_unsigned_ratio(0 - traction, 0 - rider->dynamics.brake_load);
            }
        }
        else
            traction = 0;
        drive = (((sint32)rider->controls.pitch_angle) >= 0 || rider->motion.state_flags & 0x200000) ? rider->controls.drive_command : 0;
        brake_force = rider->controls.brake_command;
        shallow_bank = (sint32)(((uint32)rider->dynamics.bank_angle) + ((sint32)((uint32)rider->dynamics.bank_angle) >> 31) ^ (sint32)((uint32)rider->dynamics.bank_angle) >> 31) < 22876;
        if (shallow_bank && (sint32)slip <= 0)
        {
            uint32 heading = fixed_atan2_angle(0 - ((uint32)rider->dynamics.gravity.x), rider->dynamics.gravity.z) * 25736;
            uint32 difference, adjusted;
            int increasing;
            heading = (sint32)heading >> 8;
            difference = heading - rider->dynamics.heading_angle;
            if ((sint32)difference > 205887)
                heading -= 411774;
            else if ((sint32)difference < -205887)
                heading += 411774;
            increasing = (sint32)heading >= ((sint32)((uint32)rider->dynamics.heading_angle));
            adjusted = heading + (increasing ? (uint32)-91505 : 91505);
            if (rider->motion.speed > 327680)
            {
                uint32 speed = (uint32)rider->motion.speed - 327680;
                uint32 numerator;
                numerator = (uint32)fixed_mul(adjusted, speed) + heading;
                adjusted = ((sint32)((uint32)fixed_mul(adjusted, speed) + heading) > 0) ? fixed_unsigned_ratio(numerator, speed + 1) : 0 - fixed_unsigned_ratio(0 - numerator, speed + 1);
            }
            difference = heading - adjusted;
            rider->dynamics.roll_angle = difference + ((sint32)difference >> 31) ^ (sint32)difference >> 31;
            rider->dynamics.heading_target = adjusted;
            rider->dynamics.heading_accel = 0;
            if (increasing && ((sint32)((uint32)rider->dynamics.heading_angle)) < (sint32)adjusted || !increasing && (sint32)adjusted < ((sint32)((uint32)rider->dynamics.heading_angle)))
            {
                heading_rate = 643207 - rider->dynamics.gravity.y;
                rider->dynamics.heading_rate = (increasing ? heading_rate : 0 - heading_rate);
            }
            else
                rider->dynamics.heading_rate = 0;
            if (rider->motion.speed && (sint32)(heading + ((sint32)heading >> 31) ^ (sint32)heading >> 31) > 91505)
                rider->dynamics.side_gravity = ((sint16)((643207 - rider->dynamics.gravity.y) >> 1));
            else
                rider->dynamics.side_gravity = 0;
            side_gravity = rider->dynamics.side_gravity;
            if ((sint32)((uint32)spatial->motion_response.state.accumulator + ((sint32)(uint32)spatial->motion_response.state.accumulator >> 31) ^ (sint32)(uint32)spatial->motion_response.state.accumulator >> 31) >= (sint32)side_gravity)
                side_gravity = 0;
            else if (((sint32)((uint32)rider->dynamics.heading_target)) >= 0)
                side_gravity = 0 - side_gravity;
            rider->dynamics.side_gravity = side_gravity;
            rider->dynamics.drive_slip = 0x10000;
            rider->dynamics.brake_slip = 0x10000;
            rider->motion.state_flags = rider->motion.state_flags & 0xFFFFFBE3 | 0x400;
        }
        else if (rider->motion.state_flags & 0x400)
        {
            rider->dynamics.side_gravity = 0;
            heading_mag = rider->dynamics.heading_angle;
            heading_mag = (uint32)heading_mag + (heading_mag >> 31) ^ heading_mag >> 31;
            if (!rider->dynamics.heading_rate || !rider->motion.speed || heading_mag < ((sint32)((uint32)rider->dynamics.roll_angle)))
            {
                uint16 direction[3] = {((sint32)((uint16)spatial->collision.basis.values[6])), ((sint32)((uint16)spatial->collision.basis.values[7])), ((sint32)((uint16)spatial->collision.basis.values[8]))};
                uint16 side[3] = {((sint32)((uint16)spatial->collision.basis.values[0])), ((sint32)((uint16)spatial->collision.basis.values[1])), ((sint32)((uint16)spatial->collision.basis.values[2]))};
                rider->dynamics.heading_rate = 0;
                rider->dynamics.heading_angle = 0;
                rider->dynamics.drive_slip = 0;
                rider->dynamics.brake_slip = 0;
                spatial->direction.x = direction[0];
                spatial->direction.y = direction[1];
                spatial->direction.z = direction[2];
                rider->pose.support_n[0] = side[0];
                rider->pose.support_n[1] = side[1];
                rider->pose.support_n[2] = side[2];
                rider->dynamics.net_drag = 0 - (uint32)(((sint64)(sint32)slip * 655360) >> 16);
            }
        }
        else
        {
            throttle = rider->controls.drive_command;
            rider->dynamics.side_gravity = 0;
            if ((sint32)throttle > 0 && !rider->controls.brake_command)
            {
                if (((sint32)rider->dynamics.drive_slip) > 65536)
                {
                    motion_flags = rider->motion.state_flags;
                    rider->motion.state_flags = motion_flags & 0xFFFFFFFB;
                    if (!(motion_flags & 8))
                    {
                        rider->motion.state_flags = motion_flags & 0xFFFFFFEB | 0x10;
                        vector3_add_scaled(spatial->collision.origin.values, (spatial->collision.basis.values + 6), spatial->collision.half_length, &rider->pose.pivot_pos.values[0]);
                    }
                    rider->motion.state_flags |= 8;
                    throttle = rider->controls.drive_command;
                    drive_slip = rider->dynamics.drive_slip;
                    drive = fixed_unsigned_ratio((sint32)throttle > 0 ? throttle : 0 - throttle, (sint32)drive_slip > 0 ? drive_slip : 0 - drive_slip);
                    if ((sint32)throttle > 0 != (sint32)drive_slip > 0)
                        drive = 0 - drive;
                    if (((sint32)rider->dynamics.net_drag) < (sint32)(0 - drive) && eligible && shallow_bank)
                        drive += 0x8000 - drive - rider->dynamics.net_drag;
                }
                else
                    rider->motion.state_flags &= 0xFFFFFFF3;
            }
            else if (((sint32)rider->dynamics.brake_slip) > 65536)
            {
                motion_flags = rider->motion.state_flags;
                rider->motion.state_flags = motion_flags & 0xFFFFFFF7;
                rider->motion.state_flags = ((motion_flags & 4) ? motion_flags & 0xFFFFFFF7 | 4 : motion_flags & 0xFFFFFFE7 | 0x14);
                if (!(rider->motion.input_flags & 0x8000000))
                {
                    brake = rider->controls.brake_command;
                    brake_slip = rider->dynamics.brake_slip;
                    brake_force = fixed_unsigned_ratio((sint32)brake > 0 ? brake : 0 - brake, (sint32)brake_slip > 0 ? brake_slip : 0 - brake_slip);
                    if ((sint32)brake > 0 != (sint32)brake_slip > 0)
                        brake_force = 0 - brake_force;
                }
            }
            else
                rider->motion.state_flags &= 0xFFFFFFF3;
        }
        motion_flags = rider->motion.state_flags;
        {
            uint32 mode = rider->motion.input_flags >> 11 & 1;
            if ((sint32)rider->controls.pitch_angle >= 0 && ((sint32)traction > 65535 && !rider->controls.pitch_angle && !(motion_flags & 0x920) || mode && rider->motion.input_flags & 0x1000 && rider->motion.speed > 146486 || motion_flags & 0x20 && rider->motion.input_flags & 1 && !(rider->motion.input_flags & 0x8000000)))
            {
                target_pitch = (mode ? specification->air_roll_rate : specification->ground_roll_rate);
                if (spatial->collision.basis.values[7] >= 3548)
                    target_pitch = 0;
                else if (spatial->collision.basis.values[7] >= -2047)
                {
                    target_pitch = (uint32)(((sint64)(sint32)target_pitch * (sint32)((uint32)(((sint64)(56754 - spatial->collision.basis.values[7] * 16) * 47976) >> 16))) >> 16);
                }
                if (target_pitch)
                {
                    pitch_transition = 1;
                    rider->motion.state_flags |= 0x100;
                    if (!mode)
                    {
                        int positive = (sint32)drive > 0, positive_traction = (sint32)traction > 0;
                        drive = fixed_unsigned_ratio(positive ? drive : 0 - drive, positive_traction ? traction : 0 - traction);
                        if (positive != positive_traction)
                            drive = 0 - drive;
                    }
                    brake_force = 0;
                    rider->motion.state_flags = rider->motion.state_flags & 0xFFFFF7DF | 0x20;
                }
                if (!rider->controls.pitch_angle && (sint32)target_pitch > 0)
                    actor_play_action(22, body ? &body->model : NULL, 8);
                rider->motion.input_flags &= 0xFFFFEFFE;
            }
            else if ((sint32)traction <= -65536 && !rider->controls.pitch_angle && !(rider->motion.state_flags & 0x40) && (sint32)steer_mag < 17157 && rider->motion.speed < ((sint32)specification->lean_angle_offset))
            {
                if (spatial->collision.basis.values[7] >= 3548)
                    target_pitch = 0 - specification->lean_response_rate;
                else if (spatial->collision.basis.values[7] >= -2047)
                {
                    target_pitch = 0 - (uint32)(((sint64)(sint32)(3431 - specification->lean_response_rate) * (sint32)((uint32)(((sint64)(56754 - spatial->collision.basis.values[7] * 16) * 47976) >> 16))) >> 16) - specification->lean_response_rate;
                }
                if (target_pitch)
                {
                    pitch_transition = 1;
                    drive = 0;
                    rider->motion.state_flags |= 0x40;
                }
            }
        }
        lean_command = traction + ((sint32)(traction + 65536) >> 31 & 0xFFFF0000 - traction);
        lean_command += (sint32)(65536 - traction) >> 31 & 65536 - traction;
        rider->controls.lean_input = lean_command;
        acceleration = 0;
        if (rider->motion.speed > 0 || (sint32)drive > 0 || rider->motion.state_flags & 0x400)
            acceleration = drive - brake_force + rider->dynamics.net_drag;
        spatial->motion_response.state.parameter = acceleration;
        if ((rider->motion.input_flags & 0x42) == 0x42 && acceleration > -458752)
            spatial->motion_response.state.parameter = -458752;
        prev_speed = rider->motion.speed;
        skidding = rider->motion.state_flags >> 10 & 1;
        stopping = rider->motion.state_flags >> 12 & 1;
        if (rider->motion.input_flags & 0x1000000)
        {
            rider->motion.speed = rider->speed.target_speed;
            rider->motion.input_flags &= 0xFEFFFFFF;
        }
        else
        {
            integrated_speed = prev_speed + (uint32)((((sint64)spatial->motion_response.state.parameter) * delta) >> 16);
            rider->motion.speed = integrated_speed;
            if ((sint32)integrated_speed < 0)
                integrated_speed = 0;
            rider->motion.speed = integrated_speed;
            if (!integrated_speed || stopping)
            {
                if (rider->motion.input_flags & 0x300 && !(rider->motion.input_flags & 0x40))
                    rider->motion.speed = prev_speed;
                else if (stopping && !skidding)
                {
                    spatial->motion_response.state.parameter = 0;
                    rider->motion.speed = 0;
                    rider->pose.gear = (uint8)0;
                }
            }
        }
        contact_flags = spatial->surface_contact.state.flags;
        rider->motion.state_flags &= 0xFFFFCFFF;
        if (contact_flags & 1 && spatial->direction.y < -2048)
        {
            slope_blend = (uint32)fixed_mul(246375, spatial->direction.y * 16);
            rider->motion.speed = rider_response_blend_limit(rider->motion.speed, ((sint32)rider->physics->max_speed) >> 1, slope_blend + 188723);
        }
        motion_flags = rider->motion.state_flags | (uint32)(!skidding && !stopping && (sint32)prev_speed > 0 && !rider->motion.speed) << 13;
        rider->motion.state_flags = motion_flags;
        if (!(motion_flags & 0x200000) && pitch_transition)
        {
            uint32 difference = rider->controls.pitch_angle - target_pitch;
            if ((sint32)difference >= -655 && (sint32)difference <= 655)
            {
                rider->controls.pitch_angle = target_pitch;
                rider->controls.pitch.motion.accel = 0;
                rider->controls.pitch.motion.rate = 0;
            }
            else
            {
                int decreasing = (sint32)difference > 0;
                rider->controls.pitch.motion.accel = (decreasing ? fixed_unsigned_ratio(0x20000, difference) : 0 - fixed_unsigned_ratio(0x20000, 0 - difference));
                pitch_origin = rider->controls.pitch_angle;
                rider->controls.pitch.motion.ticks = 0;
                rider->controls.pitch.motion.rate = (decreasing ? 0xFFFE0000 : 0x20000);
                rider->controls.pitch.motion.origin = pitch_origin;
                if (!pitch_origin)
                    pitch_origin = decreasing ? -16 : 16;
                rider->controls.pitch_angle = pitch_origin;
            }
        }
        link = link->prev;
    }
}

static void update_dynamics(sint32 delta)
{
    RIDER_LIST_NODE *link = rider_lists.heads[1].prev;
    while (link != &rider_lists.heads[1])
    {
        RIDER_ACTOR *rider = link->rider;
        ACTOR_SPATIAL *spatial = &rider->motion.spatial;
        RIDER_PHYSICS *specification = rider->physics;
        uint32 state = rider->motion.state_flags;
        int oscillating = 0;
        if (rider->motion.speed <= 0 || state & 0x400)
            rider->motion.state_flags &= 0xFFF7FFFF;
        else
        {
            if (state & 8)
            {
                if ((sint32)(uint32)rider->dynamics.heading_angle >= 0 && ((sint32)specification->speed_drag_scale) < ((sint32)((uint32)rider->dynamics.bank_angle)))
                    oscillating = 1;
                else if ((sint32)(uint32)rider->dynamics.heading_angle <= 0 && ((sint32)((uint32)rider->dynamics.bank_angle)) < (sint32)(0 - specification->speed_drag_scale))
                    oscillating = 1;
            }
            if (oscillating)
            {
                sint32 amplitude;
                uint32 threshold;
                sint32 half;
                if ((rider->motion.paired_rider != NULL) && ((sint32)((uint32)rider->dynamics.steer_angle)) > 0)
                {
                    amplitude = ((sint32)specification->slide_response_scale) / 2;
                    threshold = ((sint32)specification->slide_speed_threshold) / 2;
                }
                else
                {
                    amplitude = specification->slide_response_scale;
                    threshold = specification->slide_speed_threshold;
                }
                if (rider->motion.state_flags & 0x10)
                {
                    uint32 speed_steer_product = (uint32)fixed_mul(rider->motion.speed, rider->dynamics.steer_angle);
                    uint32 command_heading_accel = (uint32)fixed_mul(amplitude, speed_steer_product);
                    rider->dynamics.heading_accel = command_heading_accel;
                    rider->dynamics.heading_rate = 0;
                    rider->dynamics.heading_angle = ((sint32)(rider->dynamics.heading_angle ^ command_heading_accel) < 0 ? 0 : (uint32)rider->dynamics.heading_angle);
                }
                half = (sint32)threshold >> 1;
                sint32 heading_accel = rider->dynamics.heading_accel;
                if ((sint32)((uint32)rider->dynamics.heading_angle) <= (sint32)(0 - (uint32)half) && heading_accel < 0 || (sint32)((uint32)rider->dynamics.heading_angle) >= half && heading_accel > 0)
                    heading_accel = 0 - (uint32)heading_accel;
                rider->dynamics.heading_accel = heading_accel;
                uint32 next_heading_rate = (uint32)fixed_mul(heading_accel, delta);
                next_heading_rate += rider->dynamics.heading_rate;
                rider->dynamics.heading_rate = next_heading_rate;
                if ((sint32)(uint32)rider->dynamics.heading_angle > 0 && (sint32)next_heading_rate < 0 || (sint32)(uint32)rider->dynamics.heading_angle < 0 && (sint32)next_heading_rate > 0)
                {
                    rider->dynamics.heading_rate = 0;
                    rider->dynamics.heading_angle = ((sint32)(uint32)rider->dynamics.heading_angle > 0 ? threshold : 0 - threshold);
                }
                uint32 heading_delta = (uint32)fixed_mul(rider->dynamics.heading_rate, delta);
                rider->dynamics.heading_angle += heading_delta;
            }
            else
            {
                uint32 heading_angle = rider->dynamics.heading_angle - (uint32)(((sint64)(sint32)(((uint32)rider->dynamics.heading_angle) * 5) * delta) >> 16);
                rider->dynamics.heading_accel = 0;
                rider->dynamics.heading_rate = 0;
                rider->dynamics.heading_angle = ((sint32)(heading_angle + ((sint32)heading_angle >> 31) ^ (sint32)heading_angle >> 31) < 655 ? 0 : heading_angle);
                if (!(rider->motion.input_flags & 0x8000000))
                {
                    state = rider->motion.state_flags;
                    if ((state & 12) == 4)
                    {
                        if (!(state & 0x10) && rider->motion.input_flags & 0x40 && rider->motion.input_flags & 0x300 && !(state & 2))
                            rider->dynamics.angular_limit -= delta;
                        else
                        {
                            sint32 motion_speed = rider->motion.speed;
                            uint32 low_speed = specification->response_low_speed;
                            if (motion_speed < (sint32)low_speed)
                                rider->dynamics.angular_limit = specification->angular_speed_limit;
                            else if (((sint32)specification->response_high_speed) < motion_speed)
                                rider->dynamics.angular_limit = specification->angular_force_limit;
                            else
                            {
                                uint32 angular_limit_delta = (uint32)fixed_mul(motion_speed - low_speed, specification->angular_velocity_scale);
                                rider->dynamics.angular_limit = specification->angular_speed_limit + angular_limit_delta;
                            }
                            if (spatial->surface_contact.state.flags & 1)
                                rider->dynamics.angular_limit = ((uint32)fixed_mul(specification->angular_target_scale, rider->dynamics.angular_limit));
                        }
                    }
                }
            }
            uint32 braking_response = specification->braking_response;
            uint32 heading_magnitude = ((uint32)rider->dynamics.heading_angle) + ((sint32)((uint32)rider->dynamics.heading_angle) >> 31) ^ (sint32)((uint32)rider->dynamics.heading_angle) >> 31;
            sint32 wheelspin_response;
            if ((sint32)heading_magnitude >= (sint32)braking_response)
                wheelspin_response = specification->wheelspin_response;
            else
            {
                int positive = (sint32)heading_magnitude > 0, positive_divisor = (sint32)braking_response > 0;
                uint32 response_ratio = fixed_unsigned_ratio(positive ? heading_magnitude : 0 - heading_magnitude, positive_divisor ? braking_response : 0 - braking_response);
                if (positive != positive_divisor)
                    response_ratio = 0 - response_ratio;
                wheelspin_response = (uint32)(((sint64)((sint32)specification->wheelspin_response) * (sint32)response_ratio) >> 16);
            }
            rider->dynamics.side_gravity = ((uint32)((((sint64)spatial->motion_response.state.accumulator) * wheelspin_response) >> 16));
        }
        state = rider->motion.state_flags & 0xFFFFFFEF;
        rider->motion.state_flags = state;
        if (state & 0x1000000)
        {
            uint32 lock_time = rider->dynamics.control_lock_time;
            if ((sint32)lock_time < 65)
            {
                rider->dynamics.steer_rate = 0;
                rider->dynamics.steer_accel = 0;
                rider->dynamics.control_lock_time = 0;
            }
            else
            {
                uint32 steer_rate = rider->dynamics.steer_rate;
                uint32 steer_accel = (sint32)steer_rate > 0 ? 0 - fixed_unsigned_ratio(steer_rate, lock_time) : fixed_unsigned_ratio(0 - steer_rate, lock_time);
                rider->dynamics.steer_accel = steer_accel;
                rider->dynamics.effect_time = 0;
                rider->dynamics.steer_origin = rider->dynamics.bank_angle;
                sint32 bank_delta = (uint32)fixed_mul(rider->dynamics.steer_rate, rider->dynamics.control_lock_time);
                rider->dynamics.bank_target = ((uint32)rider->dynamics.bank_angle) + (bank_delta >> 1);
            }
            rider->motion.state_flags &= 0xFEFFFFFF;
        }
        uint32 steer_accel = rider->dynamics.steer_accel;
        if (steer_accel)
        {
            if ((sint32)(rider->dynamics.steer_rate ^ steer_accel) < 0 && (sint32)(((uint32)rider->dynamics.bank_angle) + ((sint32)((uint32)rider->dynamics.bank_angle) >> 31) ^ (sint32)((uint32)rider->dynamics.bank_angle) >> 31) < ((sint32)specification->pitch_limit))
            {
                uint32 elapsed;
                uint32 steer_rate_delta = (uint32)fixed_mul(steer_accel, delta);
                elapsed = rider->dynamics.effect_time + delta;
                rider->dynamics.steer_rate += steer_rate_delta;
                rider->dynamics.effect_time = elapsed;
                sint32 accel_elapsed = (uint32)fixed_mul(rider->dynamics.steer_accel, elapsed);
                uint32 bank_displacement = (uint32)fixed_mul(rider->dynamics.effect_time, ((uint32)rider->dynamics.steer_rate) - accel_elapsed / 2);
                rider->dynamics.bank_angle = rider->dynamics.steer_origin + bank_displacement;
            }
            else
            {
                rider->dynamics.control_lock_time = 0;
                rider->dynamics.steer_accel = 0;
                rider->dynamics.steer_rate = 0;
                rider->dynamics.bank_angle = rider->dynamics.bank_target;
            }
            uint32 bank_limit = specification->pitch_limit;
            uint32 bank_angle = rider->dynamics.bank_angle;
            bank_angle += (sint32)(bank_angle + bank_limit) >> 31 & 0 - bank_limit - bank_angle;
            {
                bank_angle += (sint32)(bank_limit - rider->dynamics.bank_angle) >> 31 & bank_limit - rider->dynamics.bank_angle;
            }
            rider->dynamics.bank_angle = bank_angle;
        }
        link = link->prev;
    }
}

static void update_movement(sint32 delta)
{
    sint32 remaining;
    uint32 index;
    rider_movement_queue.count = 0;
    remaining = *actor_pools[0].last_idx;
    index = 0;
    while (remaining >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && index < actor_pool_state[0].capacity && index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[index];
        if ((uint16)rider->motion.spatial.participation_flags.word)
        {
            RIDER_ACTOR *linked = rider->motion.paired_rider;
            rider->motion.spatial.previous_position = rider->motion.spatial.position;
            if (linked)
            {
                linked->motion.spatial.previous_position.x = linked->motion.spatial.position.x;
                linked = rider->motion.paired_rider;
                linked->motion.spatial.previous_position.y = linked->motion.spatial.position.y;
                linked = rider->motion.paired_rider;
                linked->motion.spatial.previous_position.z = linked->motion.spatial.position.z;
            }
            rider_update_motion_response(rider, delta);
        }
        --remaining;
        ++index;
    }
    rider_update_pair_routes();
    rider_update_road_surfaces();
    rider_update_environment_flags();
    rider_update_race_progress();
    for (uint32 index = 0; index < rider_movement_queue.count; ++index)
    {
        RIDER_ACTOR *rider = rider_movement_queue.riders[index];
        const sint32 *position = (rider->motion.mode_flags & 0x600) ? rider->motion.spatial.position.values : rider->motion.spatial.collision.origin.values;
        rider_project_motion_on_surface(rider, position);
    }
    for (uint32 index = 0; index < rider_movement_queue.count; ++index)
    {
        rider_update_ground_orientation(rider_movement_queue.riders[index]);
    }
    remaining = *actor_pools[0].last_idx;
    index = 0;
    while (remaining >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && index < actor_pool_state[0].capacity && index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[index];
        if ((uint16)rider->motion.spatial.participation_flags.word)
            rider_update_wheel_pose(rider, delta);
        --remaining;
        ++index;
    }
    rider_refresh_pool_participation();
    rider_refresh_pool_bodies();
}

uint32 race_step_rider_motion(sint32 delta)
{
    uint32 count;
    uint32 index = 0;
    CAMERA *record;
    FUNCTION_MARKER(0x80075EE0, "RASHCDG.BIN");
    prepare_pool(delta);
    update_control_list(&rider_lists.heads[1], delta);
    update_control_list(&rider_lists.heads[2], delta);
    update_steering_list(&rider_lists.heads[1], delta);
    update_steering_list(&rider_lists.heads[2], delta);
    prepare_riders();
    update_controls(delta);
    update_physics(delta);
    update_dynamics(delta);
    update_movement(delta);
    if (!cur_session->player_count)
        return 0x800D0000;
    do
    {
        XASSERT(index < CAMERA_COUNT);

        record = &cameras[index];
        RIDER_ACTOR *actor = rider_actor_roots.players[index];
        XASSERT(actor);

        RIDER_BODY_STATE *body = actor->motion.body;
        XASSERT(body);

        uint32 driving = body->mode < 3;
        if (driving)
        {
            sint32 distance = (uint32)fixed_mul(actor->motion.spatial.speed, delta);
            session_state.race_timing.travel_distance[index] += distance >> 8;
        }
        body = actor->motion.body;
        XASSERT(body);

        if (body->flags & 0x80000 && record->mode != 6)
        {
            if ((sint32)record->director.play_ticks > 196608 || driving && (sint32)actor->motion.model.view_distance[index] >= 4801)
                rider_begin_finish(actor, 10);
            else
                record->director.play_ticks += delta;
        }
        count = cur_session->player_count;
        ++index;
    } while (index < count);
    return 0;
}

static uint32 update_bank_target(struct RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x80074170, "RASHCDG.BIN");
    const RIDER_PHYSICS *physics = rider->physics;
    sint32 roll_gain = (uint32)(((sint64)(sint32)physics->roll_speed_coefficient * rider->motion.speed) >> 16) + 65536;
    sint32 steer_gain = (uint32)(((sint64)(sint32)physics->steer_speed_coefficient * rider->motion.speed) >> 16) + 65536;
    uint32 gain_ratio_mag = fixed_unsigned_ratio(roll_gain > 0 ? (uint32)roll_gain : 0 - (uint32)roll_gain, steer_gain > 0 ? (uint32)steer_gain : 0 - (uint32)steer_gain);
    sint32 bank_tangent;
    sint32 weighted_turn_rate = (sint32)(((sint64)(sint32)((roll_gain > 0 != steer_gain > 0) ? 0 - gain_ratio_mag : gain_ratio_mag) * (sint32)((uint32)rider->motion.spatial.motion_response.state.accumulator)) >> 16);
    sint32 lateral_accel;
    uint32 tangent_mag;
    uint32 atan_quadrant;
    uint32 bank_phase;
    uint32 bank_target;
    uint32 bank_lower_delta;
    uint32 bank_upper_delta;
    uint32 clamped_bank;
    if (rider->motion.speed >= 6554)
    {
        uint32 divisor = (rider->motion.speed >> 1) + ((sint32)((uint32)rider->motion.speed - 2) >> 31);
        uint32 steer_angle = (uint32)(((sint64)((sint32)(((sint64)weighted_turn_rate * ((sint32)(divisor ? 0x80000000 / divisor : 0xFFFFFFFF))) >> 16)) * (sint32)physics->steering_scale) >> 16);
        uint32 steer_lower_delta = steer_angle + physics->angular_turn_limit;
        uint32 steer_upper_delta = physics->angular_turn_limit - steer_angle;
        rider->pose.steer_angle = ((uint16)((163 * (steer_angle + ((sint32)steer_lower_delta >> 31 & (0 - steer_lower_delta)) + ((sint32)steer_upper_delta >> 31 & steer_upper_delta))) >> 14));
    }
    lateral_accel = (uint32)(((sint64)(sint32)(rider->motion.spatial.motion_response.state.accumulator - (uint32)weighted_turn_rate) * rider->motion.speed) >> 16) - rider->dynamics.gravity.x;
    sint32 up_gravity = rider->dynamics.gravity.y;
    uint32 gravity_ratio_mag = fixed_unsigned_ratio(lateral_accel > 0 ? (uint32)lateral_accel : 0 - (uint32)lateral_accel, up_gravity > 0 ? (uint32)up_gravity : 0 - (uint32)up_gravity);
    bank_tangent = (lateral_accel > 0 != up_gravity > 0) ? 0 - gravity_ratio_mag : gravity_ratio_mag;
    atan_quadrant = bank_tangent >> 31 & 2;
    tangent_mag = (bank_tangent >> 31) + (uint32)bank_tangent ^ bank_tangent >> 31;
    if ((sint32)tangent_mag > 65536)
    {
        uint32 divisor = ((sint32)tangent_mag >> 1) + ((sint32)(tangent_mag - 2) >> 31);
        atan_quadrant |= 1;
        tangent_mag = divisor ? 0x80000000 / divisor : 0xFFFFFFFF;
    }
    bank_phase = fixed_atan_unit_angle(tangent_mag);
    if (atan_quadrant == 1)
        bank_phase = 1024 - bank_phase;
    else if (atan_quadrant == 2)
        bank_phase = 0 - bank_phase;
    else if (atan_quadrant == 3)
        bank_phase -= 1024;
    bank_target = ((sint32)(25736 * bank_phase) >> 8) - ((uint32)rider->dynamics.steer_reference);
    rider->dynamics.bank_angle = bank_target;
    bank_lower_delta = bank_target + physics->pitch_limit;
    bank_upper_delta = physics->pitch_limit - bank_target;
    clamped_bank = bank_target + ((sint32)bank_lower_delta >> 31 & (0 - bank_lower_delta)) + ((sint32)bank_upper_delta >> 31 & bank_upper_delta);
    if (clamped_bank != bank_target)
    {
        rider->dynamics.bank_angle = clamped_bank;
        return rider_update_bank_steering(rider);
    }
    return bank_target;
}

static sint32 clamp_symmetric(sint32 value, sint32 limit)
{
    if (value < -limit)
        return -limit;
    if (value > limit)
        return limit;
    return value;
}

static uint32 integrate_steering_response(struct RIDER_ACTOR *rider, uint32 use_linked, sint32 correction, sint32 delta)
{
    sint32 quarter_turn_angle;
    uint32 quarter_turn_idx;
    sint32 half_turn_angle;
    uint32 half_turn_idx;

    sint32 required_steer_accel;

    FUNCTION_MARKER(0x80074570, "RASHCDG.BIN");
    uint32 flags = rider->motion.input_flags;
    RIDER_PHYSICS *specification = rider->physics;
    uint32 physics_active = (rider->motion.mode_flags & 0x600) != 0;
    sint32 speed = (physics_active ? (uint32)rider->motion.spatial.speed : (uint32)rider->motion.speed);
    uint32 mirrored = flags >> 27 & 1;
    if ((flags & 0x108000) == 0x8000)
    {
        sint32 phase;
        sint32 next;
        uint32 roll_lock;
        uint32 paired_response;
        if (flags & 0x80)
        {
            rider->dynamics.lean_bias = ((flags & 0x10000) ? 0 : 0 - specification->extra_lean_limit);
            rider->controls.steer_accel = 0;
            flags &= ~0x80;
            rider->motion.input_flags = flags;
            rider->motion.state_flags &= ~2;
        }
        phase = rider->dynamics.lean_bias;
        next = phase + delta;
        if (phase < 0)
        {
            if (next > 0)
                next = 0;
            rider->dynamics.lean_bias = next;
        }
        else if (rider->dynamics.bank_angle)
        {
            if (!phase)
            {
                sint32 divisor;
                sint32 yaw = rider->dynamics.bank_angle;
                if (speed < (sint32)specification->response_low_speed)
                    divisor = specification->turn_response_low;
                else if (speed <= (sint32)specification->response_high_speed)
                    divisor = ((sint32)specification->turn_response_low) + (sint32)fixed_mul(speed - (sint32)specification->response_low_speed, specification->turn_response_slope);
                else
                    divisor = specification->turn_response_high;
                rider->dynamics.bank_target = yaw;
                phase = fixed_signed_ratio(yaw < 0 ? (sint32)(0 - (uint32)yaw) : yaw, divisor);
                rider->dynamics.effect_duration = phase;
                if (phase < 9830)
                {
                    flags |= 0x20000;
                    rider->motion.input_flags = flags;
                }
            }
            next = ((sint32)rider->dynamics.lean_bias) + delta;
            rider->dynamics.lean_bias = next;
            if (next >= ((sint32)rider->dynamics.effect_duration))
                rider->dynamics.bank_angle = 0;
            else
            {
                sint32 ratio = fixed_signed_ratio(next, rider->dynamics.effect_duration);
                sint32 base;
                sint32 weight;
                flags = rider->motion.input_flags;
                if (flags & 0x20000)
                {
                    base = rider->dynamics.bank_target;
                    weight = 65536 - ratio;
                }
                else if (flags & 0x10000)
                {
                    base = rider->dynamics.bank_target;
                    weight = (quarter_turn_angle = (sint32)fixed_mul(102943, ratio), quarter_turn_idx = ((uint32)(163 * quarter_turn_angle) >> 13 & 0x1FFE) + 1, ((sint32)(sint16)rcos(quarter_turn_idx >> 1) << 4));
                }
                else
                {
                    base = ((sint32)((uint32)rider->dynamics.bank_target)) >> 1;
                    weight = (half_turn_angle = (sint32)fixed_mul(205887, ratio), half_turn_idx = ((uint32)(163 * half_turn_angle) >> 13 & 0x1FFE) + 1, ((sint32)(sint16)rcos(half_turn_idx >> 1) << 4)) + 65536;
                }
                rider->dynamics.bank_angle = ((uint32)fixed_mul(base, weight));
            }
        }
        rider_update_bank_steering(rider);
        roll_lock = ((sint16)specification->roll_lock);
        if (specification->roll_lock)
            rider->motion.spatial.motion_response.state.accumulator = 0;
        if (use_linked)
        {
            paired_response = rider->motion.spatial.motion_response.state.accumulator;
            XASSERT(rider->motion.paired_rider);

            rider->motion.paired_rider->motion.spatial.motion_response.state.accumulator = paired_response;
        }
        if (correction)
        {
            sint32 corrected_response = ((sint32)((uint32)rider->motion.spatial.motion_response.state.accumulator)) + correction;
            corrected_response = clamp_symmetric(corrected_response, specification->steering_limit);
            rider->motion.spatial.motion_response.state.accumulator = corrected_response;
            return update_bank_target(rider);
        }
        return use_linked ? paired_response : roll_lock;
    }
    else
    {
        XASSERT(!use_linked || rider->motion.paired_rider);

        sint32 previous = (use_linked ? (uint32)rider->motion.paired_rider->motion.spatial.motion_response.state.accumulator : (uint32)rider->motion.spatial.motion_response.state.accumulator);
        sint32 limit;
        sint32 integrated;
        flags &= 0xFFFCFFFF;
        rider->motion.input_flags = flags;
        if (rider->controls.pitch_angle || physics_active)
        {
            sint32 scale = specification->steer_force_scale;
            sint32 minimum;
            rider->controls.steer_accel = ((uint32)fixed_mul(rider->controls.steer_accel, scale));
            minimum = (sint32)fixed_mul(specification->steering_limit, scale);
            limit = (previous < 0 ? (0 - ((uint32)previous)) : (uint32)previous);
            if (limit < minimum)
                limit = minimum;
        }
        else
        {
            limit = specification->steering_limit;
            if (use_linked && previous > 0)
                rider->controls.steer_accel = ((uint32)fixed_mul(rider->controls.steer_accel, specification->steer_force_bias));
        }
        if ((rider->motion.state_flags & 6) == 4)
            rider->controls.steer_accel = ((uint32)fixed_mul(rider->controls.steer_accel, specification->steer_force_gain));
        integrated = previous + (sint32)fixed_mul(rider->controls.steer_accel, delta);
        if (flags & 0x200000)
        {
            if (previous < rider->motion.spatial.geometry.vertices[0].x && integrated >= rider->motion.spatial.geometry.vertices[0].x || previous >= rider->motion.spatial.geometry.vertices[0].x && integrated <= rider->motion.spatial.geometry.vertices[0].x)
                integrated = rider->motion.spatial.geometry.vertices[0].x;
        }
        if (mirrored)
        {
            sint32 target = rider->motion.spatial.geometry.vertices[0].x;
            flags = rider->motion.input_flags;
            if (flags & 0x1000000)
            {
                integrated = target;
                flags &= ~0x1000000;
                rider->motion.input_flags = flags;
            }
            if (flags & 0x400000)
                rider->speed.target_speed = 327680;
            else if (integrated != target && ((uint32)((sint32)(target < 0 ? (0 - ((uint32)target)) : (uint32)target))) >= 26215 && !(rider->descriptor->flags & 1))
            {
                sint32 ratio = (required_steer_accel = fixed_signed_ratio(target - previous, delta), (uint32)((sint32)(required_steer_accel < 0 ? (0 - ((uint32)required_steer_accel)) : (uint32)required_steer_accel)));
                sint32 minimum = specification->response_low_speed;
                sint32 lower = specification->lean_acceleration_low;
                if (ratio > lower)
                    rider->speed.target_speed = minimum;
                else if (ratio > (sint32)specification->lean_acceleration_high)
                    rider->speed.target_speed = minimum + fixed_signed_ratio(ratio - lower, specification->lean_acceleration_slope);
                if (((sint32)rider->speed.target_speed) < ((sint32)specification->max_speed) >> 1)
                    rider->speed.target_speed = ((sint32)specification->max_speed) >> 1;
            }
        }
        if (use_linked)
        {
            XASSERT(rider->motion.paired_rider);

            rider->motion.paired_rider->motion.spatial.motion_response.state.accumulator = integrated;
        }
        integrated = clamp_symmetric(integrated + correction, limit);
        rider->motion.spatial.motion_response.state.accumulator = integrated;
        return update_bank_target(rider);
    }
}

uint32 rider_begin_mode_transition(struct RIDER_ACTOR *actor_rider_owner)
{
    FUNCTION_MARKER(0x800723FC, "RASHCDG.BIN");
    uint32 flags = actor_rider_owner->motion.mode_flags;
    RIDER_BODY_STATE *secondary = actor_rider_owner->motion.body;
    uint32 angle;
    uint32 rate;
    uint32 target;
    sint32 scale;
    uint32 sign;
    uint32 dot;
    RIDER_ACTOR *linked;
    actor_rider_owner->dynamics.side_gravity = 0;
    actor_rider_owner->motion.state_flags &= 0xC0018200;
    if (flags & 0x40)
    {
        angle = actor_rider_owner->dynamics.steer_angle;
        actor_rider_owner->dynamics.effect_time = 0;
        actor_rider_owner->dynamics.heading_accel = 0;
        actor_rider_owner->dynamics.steer_origin = angle;
        target = ((sint32)angle) > 0 ? 0x1921F : 0 - 0x1921Fu;
        if (actor_rider_owner->motion.mode_flags & 0x18000)
        {
            actor_rider_owner->controls.steer_accel = 0;
            scale = 0x1AAAA;
            rate = (uint32)rider_ai_tuning.steer_reactions[RIDER_STEER_TRANSITION_REACTION].rate << 10;
            if (rate < 0x3333)
                rate = 0x3333;
            sign = actor_rider_owner->motion.mode_flags >> 15 & 1;
            if (sign && ((sint32)angle) > 0 || !sign && ((sint32)angle) < 0)
            {
                if (((sint32)angle) < 0)
                    rate = 0 - rate;
            }
            else if (!angle)
                rate = ((0 - sign) & 2 * rate) - rate;
            else if (((sint32)angle) > 0)
                rate = 0 - rate;
            actor_rider_owner->dynamics.steer_rate = rate;
            actor_rider_owner->dynamics.steer_accel = (((sint32)rate) < 0 ? 0xFFFF0000 : 0x10000);
            actor_rider_owner->dynamics.heading_rate = 0;
            actor_rider_owner->dynamics.heading_target = target;
        }
        else
        {
            scale = 0x35555;
            actor_rider_owner->dynamics.steer_accel = ((uint32)fixed_mul(2 * (target - angle), 0xB1C71));
            actor_rider_owner->dynamics.steer_rate = 0;
            if (actor_rider_owner->motion.mode_flags & 0x20000)
            {
                actor_rider_owner->dynamics.heading_target = target;
                actor_rider_owner->dynamics.heading_rate = ((uint32)fixed_mul(target - actor_rider_owner->dynamics.heading_angle, 0x35555));
            }
        }
        actor_rider_owner->controls.steer_accel = 0 - ((uint32)fixed_mul(actor_rider_owner->motion.spatial.motion_response.state.accumulator, scale));
        actor_rider_owner->controls.pitch.motion.rate = 0 - ((uint32)fixed_mul(actor_rider_owner->controls.pitch_angle, scale));
    }
    else if (flags & 0x20)
    {
        angle = actor_rider_owner->dynamics.heading_angle;
        target = 0x1921F;
        if (actor_rider_owner->motion.paired_rider && ((sint32)angle) > 0)
            target += angle - 0x138C3;
        if (((sint32)angle) < 0 || !angle && ((sint32)((uint32)actor_rider_owner->dynamics.steer_angle)) <= 0)
            target = 0 - target;
        actor_rider_owner->dynamics.heading_target = target;
        rate = actor_rider_owner->dynamics.heading_rate;
        if (((sint32)(rate ^ target)) < 0)
            rate = 0 - rate;
        sign = ((sint32)target) > 0;
        if (!rate)
            rate = (sign << 18) - 0x20000;
        rate *= 4;
        if (((sint32)rate) < 0)
        {
            if (((sint32)rate) > -0x20000)
                rate = 0xFFFE0000;
        }
        else if (rate < 0x20000)
            rate = 0x20000;
        uint32 heading_angle = angle + ((sint32)(angle + 0x1921F) >> 31 & 0u - 0x1921F - angle);
        heading_angle += (sint32)(0x1921F - angle) >> 31 & 0x1921F - angle;
        actor_rider_owner->dynamics.heading_angle = heading_angle;
        uint32 heading_sign = ((!31) ? heading_angle : (heading_angle >> ((uint32)31) | ((heading_angle & 0x80000000) ? (0xFFFFFFFF << 1) : 0)));
        if (((sint32)(heading_angle + heading_sign ^ heading_sign)) > 0x1921E)
            rate = 0;
        actor_rider_owner->dynamics.heading_rate = rate;
        actor_rider_owner->dynamics.heading_accel = 0;
        if (!actor_rider_owner->dynamics.bank_angle || actor_rider_owner->motion.paired_rider && ((sint32)((uint32)actor_rider_owner->dynamics.bank_angle)) > 0)
            actor_rider_owner->dynamics.bank_angle = (sign ? 0x41 : 0 - 0x41u);
        actor_rider_owner->motion.mode_flags &= 0xFFFDFFFF;
    }
    else if (flags & 0x80)
    {
        sign = ((!31) ? (uint32)actor_rider_owner->dynamics.bank_angle : ((uint32)actor_rider_owner->dynamics.bank_angle >> ((uint32)31) | ((actor_rider_owner->dynamics.bank_angle & 0x80000000) ? (0xFFFFFFFF << 1) : 0)));
        actor_rider_owner->dynamics.effect_time = (((sint32)(actor_rider_owner->dynamics.bank_angle + sign ^ sign)) > 0x8000 ? 0xCCC : 0);
        actor_rider_owner->dynamics.heading_accel = 0;
        actor_rider_owner->dynamics.heading_target = 0;
        actor_rider_owner->dynamics.heading_rate = 0 - ((uint32)actor_rider_owner->dynamics.heading_angle);
        XASSERT(secondary);

        if (secondary->mode < 2)
        {
            secondary->spatial.movement.launch_dir.x = actor_rider_owner->motion.spatial.direction.x;
            secondary->spatial.movement.launch_dir.y = actor_rider_owner->motion.spatial.direction.y;
            uint32 direction_z = (uint16)actor_rider_owner->motion.spatial.direction.z;
            secondary->flags |= 0x208000;
            secondary->spatial.movement.launch_dir.z = (uint16)direction_z;
        }
    }
    else if (flags & 0x100)
    {
        actor_rider_owner->dynamics.heading_accel = 0;
        const ROAD_PIECE *piece = actor_rider_owner->motion.spatial.route.state.piece_ref;
        XASSERT(piece);

        dot = vector3_dot(actor_rider_owner->motion.spatial.collision.basis.values + 6, piece->normal);
        if (actor_rider_owner->motion.mode_flags & 0x400000)
            dot = 0 - dot;
        actor_rider_owner->dynamics.heading_rate = (((sint32)dot) > 0 ? 0xFFFFC000 : 0x4000);
        actor_rider_owner->controls.pitch_angle = 0;
        actor_rider_owner->controls.pitch.motion.rate = 0;
        actor_rider_owner->controls.pitch.motion.accel = 0;
        linked = actor_rider_owner->motion.paired_rider;
        actor_rider_owner->dynamics.steer_angle = (((sint32)(uint32)actor_rider_owner->dynamics.steer_angle) > 0 ? 0x1921F : 0 - 0x1921Fu);
        actor_rider_owner->dynamics.steer_rate = 0;
        actor_rider_owner->dynamics.steer_accel = 0;
        actor_rider_owner->dynamics.bank_rate = 0;
        actor_rider_owner->motion.spatial.motion_response.state.accumulator = 0;
        actor_rider_owner->controls.steer_accel = 0;
        if (linked)
            linked->motion.spatial.motion_response.state.accumulator = 0;
        actor_rider_owner->dynamics.event_time = 0;
        actor_rider_owner->controls.engine_rpm = 0;
        actor_rider_owner->dynamics.effect_time = 0x30000;
        vector3_scale_short(actor_rider_owner->motion.spatial.speed, actor_rider_owner->motion.spatial.direction.values, actor_rider_owner->motion.spatial.movement.values);
        actor_rider_owner->motion.mode_flags &= 0xEFFFFFFF;
    }
    uint32 mode_flags = actor_rider_owner->motion.mode_flags & 0xFFFFF7FF;
    actor_rider_owner->motion.mode_flags = mode_flags;
    return mode_flags;
}

uint32 rider_update_steering_dynamics(RIDER_ACTOR *primary_rider)
{
    FUNCTION_MARKER(0x80071D24, "RASHCDG.BIN");
    sint32 movement_speed = primary_rider->motion.spatial.speed;
    uint32 pitch_phase;
    uint32 yaw_phase;
    uint32 bank_phase;
    sint32 sign;
    uint32 vertical_speed_sq;
    uint32 response_divisor;
    uint32 positive_speed_sq;
    uint32 positive_divisor;
    uint32 dot;
    RIDER_BODY_STATE *steering_body;
    unsigned i;
    uint32 diagonal[3];
    uint32 direction[3];
    uint32 product[3];
    uint16 angles[3];
    sint16 matrix[9];
    uint16 copied[6];
    primary_rider->dynamics.steer_rate = 0;
    primary_rider->dynamics.body_offset = 0;
    primary_rider->controls.pitch.motion.rate = 0;
    primary_rider->controls.pitch.motion.accel = 0;
    primary_rider->dynamics.bank_rate = 0;
    primary_rider->dynamics.heading_accel = 0;
    primary_rider->controls.steer_accel = 0;
    primary_rider->dynamics.side_gravity = 0;
    primary_rider->dynamics.surface_offset = 0;
    primary_rider->controls.lean_input = 0;
    primary_rider->dynamics.heading_rate = 0;
    vector3_scale_short(movement_speed, primary_rider->motion.spatial.direction.values, primary_rider->motion.spatial.movement.values);
    if (primary_rider->motion.mode_flags & 0x400)
    {
        pitch_phase = fixed_asin_angle(0 - (((uint32)primary_rider->motion.spatial.world_basis.values[7]) << 4));
        if ((uint16)rcos(pitch_phase & 4095))
        {
            yaw_phase = fixed_atan2_angle(((uint32)primary_rider->motion.spatial.world_basis.values[6]) << 4, ((uint32)primary_rider->motion.spatial.world_basis.values[8]) << 4);
            bank_phase = fixed_atan2_angle(((uint32)primary_rider->motion.spatial.world_basis.values[1]) << 4, ((uint32)primary_rider->motion.spatial.world_basis.values[4]) << 4);
        }
        else
        {
            yaw_phase = fixed_atan2_angle(((uint32)primary_rider->motion.spatial.collision.basis.values[6]) << 4, ((uint32)primary_rider->motion.spatial.collision.basis.values[8]) << 4);
            bank_phase = ((sint32)(652 * ((uint32)primary_rider->dynamics.bank_angle))) >> 16;
        }
        sign = ((sint32)bank_phase) >> 31;
        if (((sint32)(bank_phase + sign ^ sign)) > 0x400)
        {
            pitch_phase = ((((sint32)pitch_phase) < 0) ? 0xFFFFF800 : 0x800) - pitch_phase;
            yaw_phase += (((sint32)yaw_phase) > 0) ? 0xFFFFF800 : 0x800;
            bank_phase += (((sint32)bank_phase) > 0) ? 0xFFFFF800 : 0x800;
        }
        primary_rider->controls.pitch_angle = ((sint32)(25736 * pitch_phase)) >> 8;
        primary_rider->dynamics.yaw_angle = ((sint32)(25736 * yaw_phase)) >> 8;
        primary_rider->dynamics.bank_angle = ((sint32)(25736 * bank_phase)) >> 8;
        uint32 vertical_direction = ((uint32)primary_rider->motion.spatial.direction.y) << 4;
        sign = ((sint32)vertical_direction) >> 31;
        sint32 vertical_magnitude = vertical_direction + sign ^ sign;
        response_divisor = 0x1E0000;
        if (vertical_magnitude <= 0xB4FC)
            response_divisor = ((uint32)fixed_mul(vertical_magnitude, 0x279A9D)) + 0x20000;
        sint32 vertical_speed_sign_sample = primary_rider->motion.spatial.movement.y;
        positive_speed_sq = ((sint32)((uint32)fixed_mul(vertical_speed_sign_sample, vertical_speed_sign_sample))) > 0;
        positive_divisor = ((sint32)response_divisor) > 0;
        sint32 vertical_speed = primary_rider->motion.spatial.movement.y;
        vertical_speed_sq = (uint32)fixed_mul(vertical_speed, vertical_speed);
        uint32 response_parameter = fixed_unsigned_ratio(positive_speed_sq ? vertical_speed_sq : (0 - vertical_speed_sq), positive_divisor ? response_divisor : (0 - response_divisor));
        if (positive_speed_sq != positive_divisor)
            response_parameter = 0 - response_parameter;
        primary_rider->motion.spatial.motion_response.state.parameter = response_parameter;
        if (((sint32)response_parameter) <= 0x9D086)
            primary_rider->motion.spatial.motion_response.state.parameter = 0x9D087;
    }
    else
    {
        primary_rider->controls.engine_rpm = 0;
        primary_rider->dynamics.rolling_force = 0;
        angles[0] = (uint16) - (((sint32)(652 * primary_rider->controls.pitch_angle)) >> 16);
        angles[1] = 0;
        angles[2] = (uint16) - (((sint32)(652 * ((uint32)primary_rider->dynamics.steer_angle))) >> 16);
        SVECTOR sdk_angles = {(sint16)angles[0], (sint16)angles[1], (sint16)angles[2], 0};
        MATRIX sdk_matrix;
        gte_rot_matrix_scalar(&sdk_angles, &sdk_matrix);
        memcpy(matrix, sdk_matrix.m, sizeof(sdk_matrix.m));
        matrix_multiply_gte(matrix, primary_rider->motion.spatial.collision.basis.values, primary_rider->motion.spatial.world_basis.values);
        dot = vector3_dot((primary_rider->motion.spatial.world_basis.values + 6), primary_rider->pose.basis.side.values);
        sign = ((sint32)dot) >> 31;
        if (((sint32)(dot + sign ^ sign)) > 0xF0A3)
        {
            for (i = 0; i < 3; ++i)
            {
                copied[i] = primary_rider->motion.spatial.world_basis.values[(6 + 2 * i) / 2];
            }

            for (i = 0; i < 3; ++i)
            {
                primary_rider->pose.basis.up.values[i] = copied[i];
            }
        }
        else
        {
            diagonal[0] = primary_rider->motion.spatial.world_basis.values[6];
            diagonal[1] = primary_rider->motion.spatial.world_basis.values[7];
            xport_gte_write_control(0, diagonal[0]);
            diagonal[2] = primary_rider->motion.spatial.world_basis.values[8];
            xport_gte_write_control(2, diagonal[1]);
            xport_gte_write_control(4, diagonal[2]);
            direction[0] = primary_rider->pose.basis.side.x;
            direction[1] = primary_rider->pose.basis.side.y;
            direction[2] = primary_rider->pose.basis.side.z;
            xport_gte_write_data(9, direction[0]);
            xport_gte_write_data(10, direction[1]);
            xport_gte_write_data(11, direction[2]);
            xport_gte_execute(0x178000C);
            product[0] = xport_gte_read_data(9);
            product[1] = xport_gte_read_data(10);
            product[2] = xport_gte_read_data(11);
            primary_rider->pose.basis.up.x = ((uint16)product[0]);
            primary_rider->pose.basis.up.y = ((uint16)product[1]);
            primary_rider->pose.basis.up.z = ((uint16)product[2]);
            vector3_normalize(primary_rider->pose.basis.up.values);
        }
        diagonal[0] = primary_rider->pose.basis.side.x;
        diagonal[1] = primary_rider->pose.basis.side.y;
        xport_gte_write_control(0, diagonal[0]);
        diagonal[2] = primary_rider->pose.basis.side.z;
        xport_gte_write_control(2, diagonal[1]);
        xport_gte_write_control(4, diagonal[2]);
        direction[0] = primary_rider->pose.basis.up.x;
        direction[1] = primary_rider->pose.basis.up.y;
        direction[2] = primary_rider->pose.basis.up.z;
        xport_gte_write_data(9, direction[0]);
        xport_gte_write_data(10, direction[1]);
        xport_gte_write_data(11, direction[2]);
        xport_gte_execute(0x178000C);
        product[0] = xport_gte_read_data(9);
        product[1] = xport_gte_read_data(10);
        product[2] = xport_gte_read_data(11);
        primary_rider->pose.basis.forward.x = ((uint16)product[0]);
        primary_rider->pose.basis.forward.y = ((uint16)product[1]);
        primary_rider->pose.basis.forward.z = ((uint16)product[2]);
        uint32 yaw_phase = fixed_asin_angle(dot);
        for (i = 0; i < 3; ++i)
        {
            copied[i] = primary_rider->pose.basis.forward.values[i];
        }

        for (i = 0; i < 3; ++i)
        {
            copied[i + 3] = primary_rider->pose.basis.up.values[i];
        }

        primary_rider->dynamics.yaw_angle = ((sint32)(25736 * yaw_phase)) >> 8;
        primary_rider->controls.pitch_angle = 0;
        for (i = 0; i < 3; ++i)
        {
            primary_rider->controls.pitch.basis.row2.values[i] = copied[i];
        }

        for (i = 0; i < 3; ++i)
        {
            primary_rider->controls.pitch.basis.row1.values[i] = copied[i + 3];
        }

        primary_rider->dynamics.roll_angle = ((sint32)(25736 * (0x400 - fixed_asin_angle(vector3_dot((primary_rider->motion.spatial.world_basis.values + 3), primary_rider->pose.basis.up.values))))) >> 8;
        steering_body = primary_rider->motion.body;
        rider_body_require(steering_body);
        uint32 body_flags = steering_body->flags;
        if (steering_body->mode < 2)
            body_flags |= 0x18000;
        steering_body->flags = body_flags;
        RIDER_BODY_STATE *action_body = primary_rider->motion.body;
        rider_body_require(action_body);
        if (action_body->action_flags & 16)
        {
            XASSERT(primary_rider->motion.paired_rider);

            steering_body = primary_rider->motion.paired_rider->motion.body;
            rider_body_require(steering_body);
            uint32 paired_body_flags = steering_body->flags;
            if (steering_body->mode < 2)
                paired_body_flags |= 0x18000;
            steering_body->flags = paired_body_flags;
        }
        primary_rider->dynamics.effect_time = 0;
    }
    for (i = 0; i < 3; ++i)
    {
        sint64 placement = ((sint64)(primary_rider->motion.spatial.world_basis.values[(6 + 2 * i) / 2] * 16)) * -0x570A;
        primary_rider->pose.pivot_pos.values[4 * i / 4] = ((uint32)(((uint64)placement) >> 16)) + ((4 * i <= 8) ? (uint32)primary_rider->motion.spatial.position.values[4 * i / 4] : (uint32)primary_rider->motion.spatial.position.values[4 * i / 4]);
    }

    if (primary_rider->motion.paired_rider && primary_rider->list_node.next)
        vector3_add_scaled(&primary_rider->pose.pivot_pos.values[0], primary_rider->motion.spatial.world_basis.values, 2 * primary_rider->motion.spatial.collision.half_width, &primary_rider->pose.pivot_pos.values[0]);
    primary_rider->motion.mode_flags &= 0xEFC7F7FF;
    rider_update_contact_motion(primary_rider);
    uint32 state_flags = primary_rider->motion.state_flags;
    steering_body = primary_rider->motion.body;
    rider_body_require(steering_body);
    primary_rider->motion.state_flags = state_flags & 0xE7CE0383;
    uint32 body_flags = steering_body->flags & 0xFFFFDFFF;
    steering_body->flags = body_flags;
    return body_flags;
}

void rider_update_motion_response(RIDER_ACTOR *rider, uint32 delta)
{
    FUNCTION_MARKER(0x8007F0BC, "RASHCDG.BIN");
    uint32 flags = rider->motion.mode_flags;
    uint32 speed = rider->motion.speed;
    uint32 road_local;
    uint32 inhibit;
    uint32 special;
    uint32 normal;
    sint32 rotation_delta;
    uint32 rate;
    const RIDER_SUPPORT *contact;
    uint32 sum;
    sint32 index;
    uint32 cosine;
    unsigned i;
    unsigned j;
    if (!((flags & 0x600) ? (uint32)rider->motion.spatial.speed : speed) && !(rider->motion.state_flags & 0x8000) && !(flags & 15) && !rider->motion.spatial.motion_response.state.accumulator && !rider->dynamics.heading_angle)
        return;
    if (flags & 0x600)
    {
        if (rider->motion.mode_flags & 0x800)
        {
            rider_update_steering_dynamics(rider);
            rider->motion.mode_flags |= 0x08000000;
            rider->motion.state_flags |= 0x00800000;
        }
        vector3_add_scaled_wide(&rider->pose.pivot_pos.values[0], rider->motion.spatial.movement.values, delta, &rider->pose.pivot_pos.values[0]);
        vector3_add_scaled(&rider->pose.pivot_pos.values[0], (rider->motion.spatial.world_basis.values + 3), 0x570A, rider->motion.spatial.position.values);
        if (rider->motion.paired_rider && rider->list_node.next)
            vector3_add_scaled(rider->motion.spatial.position.values, rider->motion.spatial.world_basis.values, 0 - 2 * rider->motion.spatial.collision.half_width, rider->motion.spatial.position.values);
    }
    else
    {
        for (i = 0; i < 3; ++i)
        {
            rider_pose_set_motion_delta(&rider->pose, 4 * i / 4, rider->motion.spatial.position.values[i] - (uint32)rider->motion.spatial.collision.origin.values[i]);
        }

        vector3_scale_short(speed, rider->motion.spatial.direction.values, rider->motion.spatial.movement.values);
        if (rider->motion.mode_flags & 0x800 && rider->motion.mode_flags & 0x1E0)
        {
            rider_begin_mode_transition(rider);
            rider->motion.mode_flags |= 0x08000000;
        }
        flags = rider->motion.state_flags;
        road_local = flags >> 18 & 1;
        if (rider->motion.mode_flags & 15 || flags & 8)
        {
            vector3_add_scaled_wide(&rider->pose.pivot_pos.values[0], rider->motion.spatial.movement.values, delta, &rider->pose.pivot_pos.values[0]);
            vector3_add_scaled(&rider->pose.pivot_pos.values[0], (rider->motion.spatial.collision.basis.values + 6), 0 - rider->motion.spatial.collision.half_length, rider->motion.spatial.collision.origin.values);
        }
        else if (road_local)
        {
            for (j = 0; j < 2; ++j)
            {
                contact = &rider->pose.contact_ref;
                int valid = contact->kind == RIDER_SUPPORT_ACTOR && contact->source.actor.descriptor && contact->source.actor.spatial;
                XASSERT(valid);

                sum = 0;
                for (i = 0; i < 3; ++i)
                {
                    sum += (uint32)fixed_mul(rider->motion.spatial.movement.values[i], ((uint32)contact->source.actor.spatial->world_basis.values[6 * j + i]) << 4);
                }

                uint32 contact_delta = (uint32)fixed_mul(sum, delta);
                rider->dynamics.contact_projection[4 * j / 4] += contact_delta;
            }
        }
        else
            vector3_add_scaled_wide(rider->motion.spatial.collision.origin.values, rider->motion.spatial.movement.values, delta, rider->motion.spatial.collision.origin.values);
        flags = rider->motion.mode_flags;
        inhibit = flags >> 14 & 1;
        for (i = 0; i < 3; ++i)
        {
            rider->motion.spatial.position.values[i] = rider->motion.spatial.collision.origin.values[i] + rider_pose_motion_delta(&rider->pose, 4 * i / 4);
        }

        special = (flags & 31 || rider->motion.state_flags & 0x3400) && !inhibit;
        normal = !(rider->motion.mode_flags & 0x600) && rider->motion.speed || inhibit || road_local || rider->motion.spatial.motion_response.state.accumulator || rider->dynamics.heading_angle;
        rotation_delta = delta;
        if (rider->motion.mode_flags & 15 && !inhibit)
        {
            uint32 effect_time = rider->dynamics.effect_time + delta;
            rider->dynamics.effect_time = effect_time;
            if (((sint32)rider->dynamics.effect_duration) < ((sint32)effect_time))
                rotation_delta = delta + rider->dynamics.effect_duration - effect_time;
        }
        if (special)
        {
            rate = rider->dynamics.side_gravity;
            if (!rate)
                rate = rider->motion.spatial.motion_response.state.accumulator;
            if (rate)
            {
                index = (163 * ((uint32)fixed_mul(rate, rotation_delta))) >> 14 & 4095;
                cosine = ((uint32)((sint16)rcos(index))) << 4;
                vector3_combine_short((rider->motion.spatial.collision.basis.values + 6), rider->motion.spatial.collision.basis.values, (rider->motion.spatial.collision.basis.values + 6), cosine, ((uint32)((sint16)rsin(index))) << 4);
            }
        }
        else if (normal)
        {
            if (((sint32)rider->controls.drive_command) <= 0 && rider->motion.speed < 0x3334 && !(rider->motion.input_flags & 0x300))
                rider->motion.speed = 0;
            if (rider->motion.spatial.motion_response.state.accumulator || rider->dynamics.heading_angle || road_local)
            {
                index = (163 * (((uint32)fixed_mul(rider->motion.spatial.motion_response.state.accumulator + rider->dynamics.side_gravity, delta)) + rider->dynamics.heading_angle)) >> 14 & 4095;
                cosine = ((uint32)((sint16)rcos(index))) << 4;
                vector3_combine_short(rider->motion.spatial.direction.values, &rider->pose.support_n[0], (rider->motion.spatial.collision.basis.values + 6), cosine, ((uint32)((sint16)rsin(index))) << 4);
            }
        }
        vector3_add_scaled(rider->motion.spatial.collision.origin.values, (rider->motion.spatial.collision.basis.values + 6), 0 - rider->motion.spatial.collision.half_length, rider->motion.spatial.collision.origin.values);
    }
    rider_movement_queue.riders[rider_movement_queue.count++] = rider;
}

uint32 rider_publish_paired_motion_response(struct RIDER_ACTOR *actor_rider_owner)
{
    FUNCTION_MARKER(0x8007F08C, "RASHCDG.BIN");
    uint32 input_flags = actor_rider_owner->motion.input_flags;
    RIDER_ACTOR *linked = actor_rider_owner->motion.paired_rider;
    input_flags &= 0xff7fffff;
    actor_rider_owner->motion.input_flags = input_flags;
    if (linked)
    {
        uint32 motion_response = actor_rider_owner->motion.spatial.motion_response.state.accumulator;
        linked->motion.spatial.motion_response.state.accumulator = motion_response;
        return motion_response;
    }
    return input_flags;
}

uint32 rider_response_blend_limit(sint32 speed_limit, sint32 target_speed, sint32 phase)
{
    FUNCTION_MARKER(0x80074FB4, "RASHCDG.BIN");
    sint32 weight = (phase < 0 ? 0 : phase) + (phase > 65536 ? 65536 - phase : 0);
    sint32 weighted_target;
    sint32 weighted_limit;
    weighted_target = (sint32)fixed_mul(target_speed, weight);
    if (weighted_target >= speed_limit)
        return speed_limit;
    weighted_limit = (sint32)fixed_mul(speed_limit, weight);
    return (weighted_target >= weighted_limit ? weighted_target : weighted_limit);
}

uint32 rider_pose_motion_delta(const RIDER_POSE *pose, uint32 axis)
{
    return pose->motion_delta_halves[2 * axis] | (uint32)pose->motion_delta_halves[2 * axis + 1] << 16;
}

void rider_pose_set_motion_delta(RIDER_POSE *pose, uint32 axis, uint32 motion_delta)
{
    pose->motion_delta_halves[2 * axis] = (uint16)motion_delta;
    pose->motion_delta_halves[2 * axis + 1] = (uint16)(motion_delta >> 16);
}

static uint32 adjust_pitch_from_contact(RIDER_ACTOR *rider, const sint16 normal[3], uint32 distance)
{
    FUNCTION_MARKER(0x80075628, "RASHCDG.BIN");
    uint32 queried, trigger = 0, speed, dot, modified, angles[2], sign;
    uint32 target;
    uint32 offset;
    sint32 x;
    sint32 z;
    uint32 y;
    uint32 sum;
    uint32 numerator;
    uint32 ratio;
    sint32 scale;
    if (rider->motion.state_flags & 0x61D800 || rider->motion.mode_flags & 0x7FF)
        return 0;
    queried = rider->motion.spatial.surface_contact.state.flags & 1;
    if ((sint32)distance > 32768 && rider->motion.spatial.speed > 732430 || rider->motion.spatial.collision.material == 4)
    {
        trigger = 1;
        queried = 1;
    }
    else if (queried)
    {
        dot = vector3_dot(normal, rider->motion.spatial.direction.values);
        if ((sint32)dot <= 0)
        {
            uint32 projected_y = (uint32)fixed_mul(dot, (uint32)normal[1] << 4);
            modified = (rider->motion.spatial.direction.y - (uint32)((sint32)(projected_y << 12) >> 16)) << 4;
            /* Inline MIPS uses the same table/interpolation as 8001FF3C */
            angles[0] = fixed_asin_angle((uint32)rider->motion.spatial.direction.y << 4);
            angles[1] = fixed_asin_angle(modified);
            XASSERT(rider->physics != NULL);
            XASSERT(rider->physics);

            trigger = (sint32)(angles[1] - angles[0]) >= (sint32)rider->physics->impact_angle_threshold;
        }
    }
    else if (rider->pose.ground_ref.kind != RIDER_SUPPORT_NONE)
    {
        const ROAD_PIECE *piece = rider->motion.spatial.route.state.piece_ref;
        XASSERT(piece != NULL);
        XASSERT(piece);

        dot = vector3_dot(piece->tangent, rider->motion.spatial.direction.values);
        const RIDER_SUPPORT *ground = &rider->pose.ground_ref;
        XASSERT(ground->kind == RIDER_SUPPORT_PIECE && ground->source.piece != NULL);
        XASSERT(!(ground->kind != RIDER_SUPPORT_PIECE || !ground->source.piece));

        if ((sint32)((uint32)ground->source.piece->support_direction ^ rider->motion.spatial.road_position.direction) >= 0)
        {
            sign = (sint32)(uint32)ground->source.piece->support_direction >> 31;
            if ((sint32)(ground->source.piece->support_direction + sign ^ sign) < ((sint16)((uint32)rider->motion.spatial.speed >> 16)))
            {
                sign = (sint32)dot >> 31;
                trigger = (sint32)(dot + sign ^ sign) > 46333;
            }
        }
    }
    if (!trigger)
        return 0;
    rider->motion.mode_flags |= 0xC00;
    if (queried)
        return 1;
    speed = rider->motion.spatial.speed;
    target = (uint32)rider->motion.spatial.direction.y << 4;
    if ((sint32)speed <= 3515664)
    {
        offset = (sint32)speed > 2343776 ? (uint32)((sint32)(uint32)fixed_mul(80629, 3515665 - speed) >> 16) : 22;
        uint32 pitch_phase_x4 = (offset + 1024 - fixed_asin_angle(target) & 4095) * 4;
        target = (uint32)(sint16)rcos(pitch_phase_x4 >> 2) << 4;
    }
    target >>= 4;
    speed = rider->motion.speed;
    if ((sint32)speed > 29032446)
    {
        uint32 vertical_limit = (0 - fixed_unsigned_ratio(29032446, speed)) >> 4;
        if ((sint32)(vertical_limit << 16) < (sint32)(target << 16))
            vertical_limit = target;
        target = vertical_limit;
    }
    y = (sint32)(target << 16) >> 16;
    if (y == (uint32)rider->motion.spatial.direction.y)
        return 1;
    x = rider->motion.spatial.direction.x * 16;
    z = rider->motion.spatial.direction.z * 16;
    rider->motion.spatial.direction.y = (uint16)target;
    y <<= 4;
    sum = (uint32)fixed_mul(x, x) + (uint32)fixed_mul(z, z);
    if ((sint32)sum < 6)
    {
        x = 0;
        z = 655;
        sum = 6;
    }
    numerator = 65536 - (uint32)fixed_mul(y, y);
    ratio = (sint32)numerator > 0 ? fixed_unsigned_ratio(numerator, sum) : 0 - fixed_unsigned_ratio(0 - numerator, sum);
    scale = fixed_sqrt12(ratio) << 2;
    rider->motion.spatial.direction.x = (uint16)((sint32)(uint32)fixed_mul(scale, x) >> 4);
    rider->motion.spatial.direction.z = (uint16)((sint32)(uint32)fixed_mul(scale, z) >> 4);
    return 1;
}

static uint32 begin_steer_from_contact(RIDER_ACTOR *rider, const sint16 normal[3])
{
    FUNCTION_MARKER(0x80075B08, "RASHCDG.BIN");
    XASSERT(rider != NULL);
    XASSERT(rider);

    if (rider->motion.mode_flags & 0x60F || rider->motion.state_flags & 0x400 || normal[1] >= 2633 || (sint32)(((sint32)((rider->motion.spatial.direction.x * (uint32)normal[0]) << 4) >> 16) + (uint32)((sint32)((rider->motion.spatial.direction.z * (uint32)normal[2]) << 4) >> 16)) <= 0)
        return 0;
    rider->pose.steer_dir[0] = (uint16)-normal[0];
    rider->pose.steer_dir[1] = 0;
    rider->pose.steer_dir[2] = (uint16)-normal[2];
    vector3_normalize(rider->pose.steer_dir);
    rider->motion.state_flags |= 0x400000;
    return 1;
}

uint32 rider_update_wheel_pose(RIDER_ACTOR *rider, uint32 delta)
{
    XASSERT(rider);

    FUNCTION_MARKER(0x800807F0, "RASHCDG.BIN");
    uint32 linked = rider->motion.paired_rider != 0;
    uint32 step;
    uint32 wheel0_rotation;
    uint32 wheel1_rotation;
    RIDER_ACTOR *other;
    if (((sint8)rider->motion.model.part_idx) < 2)
    {
        step = ((sint32)(2608 * ((uint32)fixed_mul(rider->motion.spatial.speed, delta)))) >> 16;
        if (rider->motion.mode_flags & 0x7FF)
        {
            uint32 wheel_bias = ((sint16)rider->pose.wheel_bias);
            if (((sint32)wheel_bias) >= 23)
                rider->pose.wheel_bias = ((uint16)(wheel_bias - 34));
            else if (!wheel_bias)
                rider->pose.wheel_bias = ((uint16)step);
            step = rider->pose.wheel_bias;
            rider->pose.wheel_angle[0] = ((uint16)(rider->pose.wheel_angle[0] - step));
            rider->pose.wheel_angle[1] = ((uint16)(rider->pose.wheel_angle[1] - step));
            if (linked)
            {
                other = rider->motion.paired_rider;
                other->pose.wheel_angle[0] = ((uint16)(other->pose.wheel_angle[0] - step));
            }
        }
        else
        {
            wheel0_rotation = rider->pose.wheel_angle[0];
            wheel1_rotation = rider->pose.wheel_angle[1];
            if (rider->motion.state_flags & 0x08000000)
            {
                wheel0_rotation -= step;
                wheel1_rotation -= 170;
            }
            else
            {
                wheel0_rotation -= (((sint32)rider->controls.pitch_angle) > 0) ? 22 : step;
                wheel1_rotation -= (((sint32)rider->controls.pitch_angle) < 0) ? 22 : step;
            }
            rider->pose.wheel_angle[0] = ((uint16)wheel0_rotation);
            rider->pose.wheel_angle[1] = ((uint16)wheel1_rotation);
            if (linked)
            {
                sint32 bank_angle = rider->dynamics.bank_angle;
                if (bank_angle < 0)
                {
                    uint32 rate = ((sint16)rider->pose.wheel_bias);
                    if (((sint32)rate) >= 23)
                        rider->pose.wheel_bias = ((uint16)(rate - 34));
                    else if (!rate)
                        rider->pose.wheel_bias = ((uint16)step);
                    step = rider->pose.wheel_bias;
                }
                other = rider->motion.paired_rider;
                other->pose.wheel_angle[0] = ((uint16)(other->pose.wheel_angle[0] - step));
                if (bank_angle >= 0)
                    rider->pose.wheel_bias = (uint16)0;
                while (((sint32)((uint32)((sint16)rider->motion.paired_rider->pose.wheel_angle[0]))) < -4096)
                {
                    other = rider->motion.paired_rider;
                    other->pose.wheel_angle[0] = ((uint16)(other->pose.wheel_angle[0] + 4096));
                }
            }
        }
        uint32 wheel0_angle = ((sint16)rider->pose.wheel_angle[0]);
        while (((sint32)wheel0_angle) < -4096)
        {
            wheel0_angle = ((sint16)(wheel0_angle + 4096));
            rider->pose.wheel_angle[0] = ((uint16)wheel0_angle);
        }

        uint32 wheel1_angle = ((sint16)rider->pose.wheel_angle[1]);
        while (((sint32)wheel1_angle) < -4096)
        {
            wheel1_angle = ((sint16)(wheel1_angle + 4096));
            rider->pose.wheel_angle[1] = ((uint16)wheel1_angle);
        }
    }
    actor_update_bounds(&rider->motion.spatial, &rider->motion.descriptor, &rider->motion);
    if (linked)
    {
        RIDER_ACTOR *basis_partner = rider->motion.paired_rider;
        memory_copy_halfwords(9, rider->motion.spatial.world_basis.values, basis_partner->motion.spatial.world_basis.values);
        other = rider->motion.paired_rider;
        vector3_add_scaled(rider->motion.spatial.position.values, rider->motion.spatial.world_basis.values, rider->motion.spatial.collision.half_width + other->motion.spatial.collision.half_width, other->motion.spatial.position.values);
        actor_update_bounds(&rider->motion.paired_rider->motion.spatial, &rider->motion.paired_rider->motion.descriptor, &rider->motion.paired_rider->motion);
    }
    uint32 heading = fixed_atan2_angle(((uint32)rider->motion.spatial.collision.basis.values[6]) << 4, ((uint32)rider->motion.spatial.collision.basis.values[8]) << 4);
    rider->motion.spatial.collision.heading = heading;
    rider->motion.spatial.collision.heading_cosine = ((uint32)((sint16)rcos(heading & 4095))) << 4;
    uint32 heading_sine = ((uint32)((sint16)rsin(rider->motion.spatial.collision.heading & 4095))) << 4;
    rider->motion.spatial.collision.heading_sine = heading_sine;
    return heading_sine;
}

uint32 rider_update_ground_orientation(RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x8007FA4C, "RASHCDG.BIN");
    XASSERT((rider->motion.descriptor.state.tag >> 5) == 0);
    uint32 special = (rider->motion.mode_flags & 0x600) != 0;
    uint32 distance = rider->motion.spatial.geometry.vertices[5].y;
    uint32 flags = rider->motion.state_flags;
    uint32 mode = rider->motion.mode_flags;
    uint32 queried;
    uint32 allowed;
    uint32 reply = 0;
    uint32 vector[3];
    VEC3 cross;
    uint32 axis[3];
    uint32 i;
    uint32 dot;
    uint32 ratio;
    uint32 scale;
    RIDER_ACTOR *linked;
    uint32 x;
    uint32 y;
    uint32 z;
    uint32 correction;
    uint32 denominator;
    uint32 numerator_positive;
    uint32 denominator_positive;
    uint32 sign;
    uint32 magnitude[3];
    uint32 maximum;
    uint32 bit;
    uint32 shift;
    uint32 sum;
    uint32 entry;
    uint32 normalized[3];
    uint32 diagonal[3];
    uint32 direction[3];
    uint32 product[3];
    uint64 squared;
    sint16 average[3];
    uint16 captured[3];
    int use_actor_normal = 0;
    int orientation_done = 0;
    rider->motion.state_flags = flags & 0xFFBFFFFF;
    if (!(mode & 0x600))
    {
        flags = rider->motion.spatial.surface_contact.state.flags;
        queried = flags & 1;
        allowed = (mode & 0x80000F) == 0;
        if (flags & 64 && allowed)
            reply = (queried && ((sint32)distance) < 0) ? begin_steer_from_contact(rider, rider->motion.spatial.geometry.surface.support_normal.values) : adjust_pitch_from_contact(rider, rider->motion.spatial.geometry.surface.support_normal.values, rider->motion.spatial.geometry.vertices[5].y);
        distance = 0;
        if (reply)
            goto finish;
        vector[0] = rider->motion.spatial.geometry.surface.probe_origin.x - rider->motion.spatial.geometry.vertices[4].x;
        vector[1] = rider->motion.spatial.geometry.surface.probe_origin.y - rider->motion.spatial.geometry.vertices[4].y;
        vector[2] = rider->motion.spatial.geometry.surface.probe_origin.z - rider->motion.spatial.geometry.vertices[4].z;

        dot = 0;
        dot += (uint32)(((uint64)(((sint64)((sint32)vector[0])) * (rider->motion.spatial.geometry.surface.probe_normal.x * 16))) >> 16);
        dot += (uint32)(((uint64)(((sint64)((sint32)vector[1])) * (rider->motion.spatial.geometry.surface.probe_normal.y * 16))) >> 16);
        dot += (uint32)(((uint64)(((sint64)((sint32)vector[2])) * (rider->motion.spatial.geometry.surface.probe_normal.z * 16))) >> 16);

        if (rider->motion.state_flags & 0x02000000 && allowed)
            reply = (queried && ((sint32)dot) < 0) ? begin_steer_from_contact(rider, rider->motion.spatial.geometry.surface.probe_normal.values) : adjust_pitch_from_contact(rider, rider->motion.spatial.geometry.surface.probe_normal.values, dot);
        if (reply)
            goto finish;
        captured[0] = rider->motion.spatial.geometry.surface.support_normal.x;
        captured[1] = rider->motion.spatial.geometry.surface.support_normal.y;
        captured[2] = rider->motion.spatial.geometry.surface.support_normal.z;

        for (i = 0; i < 3; ++i)
        {
            rider->motion.spatial.collision.basis.values[3 + i] = captured[i];
        }

        for (i = 0; i < 3; ++i)
        {
            average[i] = (uint16)((((sint32)((uint32)rider->motion.spatial.geometry.surface.probe_normal.values[i])) + ((sint32)((uint32)rider->motion.spatial.collision.basis.values[3 + i]))) / 2);
        }

        denominator = vector3_dot(average, rider->motion.spatial.geometry.surface.probe_normal.values);
        numerator_positive = ((sint32)dot) > 0;
        denominator_positive = ((sint32)denominator) > 0;
        ratio = fixed_unsigned_ratio(numerator_positive ? dot : (0 - dot), denominator_positive ? denominator : (0 - denominator));
        if (numerator_positive != denominator_positive)
            ratio = 0 - ratio;
        for (i = 0; i < 3; ++i)
        {
            sint64 placement = ((sint64)(average[i] * 16)) * ((sint32)ratio);
            rider->pose.pivot_pos.values[4 * i / 4] = ((uint32)(((uint64)placement) >> 16)) + rider->motion.spatial.geometry.vertices[4].values[i];
        }

        for (i = 0; i < 3; ++i)
        {
            vector[i] = rider->pose.pivot_pos.values[4 * i / 4] - rider->motion.spatial.collision.origin.values[i];
        }

        sign = ((sint32)vector[0]) >> 31;
        magnitude[0] = vector[0] + sign ^ sign;
        sign = ((sint32)vector[1]) >> 31;
        magnitude[1] = vector[1] + sign ^ sign;
        sign = ((sint32)vector[2]) >> 31;
        magnitude[2] = vector[2] + sign ^ sign;

        maximum = (((sint32)magnitude[1]) < ((sint32)magnitude[0])) ? magnitude[0] : magnitude[1];
        if (((sint32)magnitude[2]) >= ((sint32)maximum))
            maximum = magnitude[2];
        bit = 0;
        if (maximum)
        {
            xport_gte_write_data(30, maximum);
            bit = 31 - xport_gte_read_data(31);
        }
        if (((sint32)bit) < 21)
        {
            shift = 20 - bit & 31;
            normalized[0] = vector[0] << shift;
            normalized[1] = vector[1] << shift;
            normalized[2] = vector[2] << shift;
        }
        else
        {
            shift = bit - 20 & 31;
            normalized[0] = ((sint32)vector[0]) >> shift;
            normalized[1] = ((sint32)vector[1]) >> shift;
            normalized[2] = ((sint32)vector[2]) >> shift;
        }
        sum = 0;
        sum += (uint32)(((uint64)(((sint64)((sint32)normalized[0])) * ((sint32)normalized[0]))) >> 16);
        sum += (uint32)(((uint64)(((sint64)((sint32)normalized[1])) * ((sint32)normalized[1]))) >> 16);
        sum += (uint32)(((uint64)(((sint64)((sint32)normalized[2])) * ((sint32)normalized[2]))) >> 16);

        if (((sint32)sum) > 0)
        {
            xport_gte_write_data(30, sum);
            shift = xport_gte_read_data(31);
            shift = 22 - (shift & 0xFFFFFFFE);
            if (((sint32)shift) <= 0)
                shift = 0;
            uint32 normalization_index = sum >> (shift & 31);
            XASSERT(fixed_normalization.ready && (normalization_index < FIXED_NORMALIZATION_COUNT));
            XASSERT(!(!fixed_normalization.ready || normalization_index >= FIXED_NORMALIZATION_COUNT));

            entry = fixed_normalization.entries[normalization_index];
            scale = ((sint32)((entry >> 5) << (entry & 31))) >> (shift >> 1 & 31);
            for (i = 0; i < 3; ++i)
            {
                sint64 component = ((sint64)((sint32)normalized[i])) * ((sint32)scale);
                vector[i] = (uint32)(((uint64)component) >> 16);
            }
        }
        rider->motion.spatial.collision.basis.values[6] = ((uint16)(((sint32)vector[0]) >> 4));
        scale = rider->motion.spatial.collision.half_length;
        for (i = 1; i < 3; ++i)
        {
            rider->motion.spatial.collision.basis.values[6 + i] = ((uint16)(((sint32)vector[i]) >> 4));
        }

        for (i = 0; i < 3; ++i)
        {
            sint64 placement = ((sint64)(rider->motion.spatial.collision.basis.values[6 + i] * 16)) * ((sint32)scale);
            rider->motion.spatial.collision.origin.values[i] = ((uint32)(((uint64)placement) >> 16)) + rider->motion.spatial.collision.origin.values[i];
        }

        linked = rider->motion.paired_rider;
        if (linked && rider->list_node.next)
        {
            XASSERT((linked->motion.descriptor.state.tag >> 5) == 0);
            for (i = 0; i < 3; ++i)
            {
                average[i] = (uint16)((((sint32)((uint32)linked->pose.support_n[2 * i / 2])) + ((sint32)((uint32)rider->motion.spatial.collision.basis.values[3 + i]))) / 2);
            }

            reply = vector3_dot(average, &linked->pose.support_n[0]);
            for (i = 0; i < 3; ++i)
            {
                vector[i] = linked->motion.spatial.position.values[i] - linked->pose.pivot_pos.values[4 * i / 4];
            }

            dot = 0;
            for (i = 0; i < 3; ++i)
            {
                dot += (uint32)(((uint64)(((sint64)((sint32)vector[i])) * (linked->pose.support_n[2 * i / 2] * 16))) >> 16);
            }

            numerator_positive = ((sint32)dot) > 0;
            denominator_positive = ((sint32)reply) > 0;
            ratio = fixed_unsigned_ratio(numerator_positive ? dot : (0 - dot), denominator_positive ? reply : (0 - reply));
            if (numerator_positive == denominator_positive)
                ratio = 0 - ratio;
            vector3_add_scaled(linked->motion.spatial.position.values, average, ratio, linked->motion.spatial.position.values);
            vector[0] = linked->motion.spatial.position.x - rider->motion.spatial.collision.origin.x;
            vector[1] = linked->motion.spatial.position.y - rider->motion.spatial.collision.origin.y;
            vector[2] = linked->motion.spatial.position.z - rider->motion.spatial.collision.origin.z;

            axis[1] = ((uint32)rider->motion.spatial.collision.basis.values[7]) << 4;
            axis[0] = ((uint32)rider->motion.spatial.collision.basis.values[6]) << 4;
            axis[2] = ((uint32)rider->motion.spatial.collision.basis.values[8]) << 4;
            cross.x = ((uint32)fixed_mul(axis[1], vector[2])) - ((uint32)fixed_mul(axis[2], vector[1]));
            cross.y = ((uint32)fixed_mul(axis[2], vector[0])) - ((uint32)fixed_mul(axis[0], vector[2]));
            cross.z = ((uint32)fixed_mul(axis[0], vector[1])) - ((uint32)fixed_mul(axis[1], vector[0]));
            vector3_normalize_wide(cross.values);
            use_actor_normal = 1;
            if (cross.y >= 9841)
            {
                for (i = 0; i < 3; ++i)
                {
                    rider->motion.spatial.collision.basis.values[3 + i] = ((uint16)(cross.values[i] >> 4));
                }

                diagonal[0] = rider->motion.spatial.collision.basis.values[3];
                diagonal[1] = rider->motion.spatial.collision.basis.values[4];
                xport_gte_write_control(0, diagonal[0]);
                diagonal[2] = rider->motion.spatial.collision.basis.values[5];
                xport_gte_write_control(2, diagonal[1]);
                xport_gte_write_control(4, diagonal[2]);
                direction[0] = rider->motion.spatial.collision.basis.values[6];
                direction[1] = rider->motion.spatial.collision.basis.values[7];
                direction[2] = rider->motion.spatial.collision.basis.values[8];
                xport_gte_write_data(9, direction[0]);
                xport_gte_write_data(10, direction[1]);
                xport_gte_write_data(11, direction[2]);
                xport_gte_execute(0x178000C);
                product[0] = xport_gte_read_data(9);
                product[1] = xport_gte_read_data(10);
                product[2] = xport_gte_read_data(11);
                rider->motion.spatial.collision.basis.values[0] = ((uint16)product[0]);
                rider->motion.spatial.collision.basis.values[1] = ((uint16)product[1]);
                rider->motion.spatial.collision.basis.values[2] = ((uint16)product[2]);
                orientation_done = 1;
            }
        }
        if (!orientation_done)
        {
            diagonal[0] = use_actor_normal ? ((uint32)((sint32)((sint16)rider->motion.spatial.collision.basis.values[3]))) : ((uint32)((sint32)((sint16)average[0])));
            diagonal[1] = use_actor_normal ? ((uint32)((sint32)((sint16)rider->motion.spatial.collision.basis.values[4]))) : ((uint32)((sint32)((sint16)average[1])));
            xport_gte_write_control(0, diagonal[0]);
            diagonal[2] = use_actor_normal ? ((uint32)((sint32)((sint16)rider->motion.spatial.collision.basis.values[5]))) : ((uint32)((sint32)((sint16)average[2])));
            xport_gte_write_control(2, diagonal[1]);
            xport_gte_write_control(4, diagonal[2]);
            direction[0] = rider->motion.spatial.collision.basis.values[6];
            direction[1] = rider->motion.spatial.collision.basis.values[7];
            direction[2] = rider->motion.spatial.collision.basis.values[8];
            xport_gte_write_data(9, direction[0]);
            xport_gte_write_data(10, direction[1]);
            xport_gte_write_data(11, direction[2]);
            xport_gte_execute(0x178000C);
            product[0] = xport_gte_read_data(9);
            product[1] = xport_gte_read_data(10);
            product[2] = xport_gte_read_data(11);
            rider->motion.spatial.collision.basis.values[0] = ((uint16)product[0]);
            rider->motion.spatial.collision.basis.values[1] = ((uint16)product[1]);
            rider->motion.spatial.collision.basis.values[2] = ((uint16)product[2]);
            for (i = 0; i < 3; ++i)
            {
                direction[i] = rider->motion.spatial.collision.basis.values[i];
            }

            for (i = 0; i < 3; ++i)
            {
                xport_gte_write_data(9 + i, direction[i]);
            }

            xport_gte_execute(0xA00428);
            product[0] = xport_gte_read_data(25);
            product[1] = xport_gte_read_data(26);
            product[2] = xport_gte_read_data(27);
            squared = ((uint64)product[0]) + product[1] + product[2];
            /* Preserve the original signed ADD overflow boundary */
            XASSERT(!(squared > 0x7FFFFFFF));

            sum = (uint32)squared;
            xport_gte_write_data(30, sum);
            shift = xport_gte_read_data(31);
            shift = 22 - (shift & 0xFFFFFFFE);
            if (((sint32)shift) <= 0)
                shift = 0;
            uint32 normalization_index = ((sint32)sum) >> (shift & 31);
            XASSERT(fixed_normalization.ready && (normalization_index < FIXED_NORMALIZATION_COUNT));
            XASSERT(!(!fixed_normalization.ready || normalization_index >= FIXED_NORMALIZATION_COUNT));

            entry = fixed_normalization.entries[normalization_index];
            scale = ((sint32)((entry >> 5) << (entry & 31))) >> (shift >> 1 & 31);
            for (i = 0; i < 3; ++i)
            {
                sint32 component = direction[i] * scale;
                rider->motion.spatial.collision.basis.values[i] = ((uint16)(component >> 12));
            }

            diagonal[0] = rider->motion.spatial.collision.basis.values[6];
            diagonal[1] = rider->motion.spatial.collision.basis.values[7];
            xport_gte_write_control(0, diagonal[0]);
            diagonal[2] = rider->motion.spatial.collision.basis.values[8];
            xport_gte_write_control(2, diagonal[1]);
            xport_gte_write_control(4, diagonal[2]);
            direction[0] = rider->motion.spatial.collision.basis.values[0];
            direction[1] = rider->motion.spatial.collision.basis.values[1];
            direction[2] = rider->motion.spatial.collision.basis.values[2];
            xport_gte_write_data(9, direction[0]);
            xport_gte_write_data(10, direction[1]);
            xport_gte_write_data(11, direction[2]);
            xport_gte_execute(0x178000C);
            product[0] = xport_gte_read_data(9);
            product[1] = xport_gte_read_data(10);
            product[2] = xport_gte_read_data(11);
            rider->motion.spatial.collision.basis.values[3] = ((uint16)product[0]);
            rider->motion.spatial.collision.basis.values[4] = ((uint16)product[1]);
            rider->motion.spatial.collision.basis.values[5] = ((uint16)product[2]);
        }
    }
finish:
    flags = rider->motion.state_flags;

    if (flags & 0x04000000)
    {
        mode = rider->motion.mode_flags;
        if (mode & 0x400)
        {
            const RIDER_SUPPORT *ground = &rider->pose.ground_ref;
            if (ground->kind != RIDER_SUPPORT_NONE)
            {
                XASSERT(ground->kind == RIDER_SUPPORT_PIECE && ground->source.piece != NULL);
                XASSERT(!(ground->kind != RIDER_SUPPORT_PIECE || !ground->source.piece));

                mode = (sint32)((uint32)(sint16)ground->source.piece->support_direction ^ rider->motion.spatial.road_position.direction) < 0 ? mode & 0xDFFFFFFF : mode | 0x20000000;
                rider->motion.mode_flags = mode;
            }
            rider->dynamics.roll_angle = ((rider->motion.mode_flags & 0x20000000) ? 6553 : 0);
        }
        flags = rider->motion.state_flags;
        rider->pose.ground_ref = (RIDER_SUPPORT){0};
        rider->motion.state_flags = flags & 0xFBFFFFFF;
    }
    if (special)
    {
        reply = rider->dynamics.surface_offset;
        if (((sint32)distance) < ((sint32)reply))
            distance = reply;
        flags = rider->motion.state_flags & 0xFF7FFFFF;
        rider->dynamics.surface_offset = distance;
        rider->motion.state_flags = flags;
        if (((sint32)vector3_dot((rider->motion.spatial.collision.basis.values + 3), rider->motion.spatial.direction.values)) < 0)
            flags |= 0x800000;
        rider->motion.state_flags = flags;
        return flags;
    }
    flags = rider->motion.state_flags;
    if (flags & 0x400000)
    {
        x = rider->motion.spatial.previous_position.x;
        y = rider->motion.spatial.previous_position.y;
        z = rider->motion.spatial.previous_position.z;
        correction = (rider->motion.input_flags >> 27 ^ 1) & 1;
        reply = x - rider_pose_motion_delta(&rider->pose, 0);
        rider->motion.spatial.position.x = x;
        rider->motion.spatial.position.y = y;
        rider->motion.spatial.collision.origin.x = reply;
        rider->motion.spatial.position.z = z;
        y -= rider_pose_motion_delta(&rider->pose, 1);
        z -= rider_pose_motion_delta(&rider->pose, 2);
        rider->motion.spatial.collision.origin.y = y;
        rider->motion.spatial.collision.origin.z = z;
        return road_update_actor(&rider->motion.spatial, &rider->motion.descriptor, &rider->motion.model.flags, &rider->motion.model, correction);
    }
    if (flags & 0x40000)
    {
        const RIDER_SUPPORT *contact = &rider->pose.contact_ref;
        XASSERT(contact->kind == RIDER_SUPPORT_ACTOR && contact->source.actor.spatial != NULL);
        XASSERT(!(contact->kind != RIDER_SUPPORT_ACTOR || !contact->source.actor.spatial));

        vector3_combine(contact->source.actor.spatial->world_basis.values, contact->source.actor.spatial->world_basis.values + 6, rider->motion.spatial.collision.origin.values, rider->dynamics.contact_projection[0], rider->dynamics.contact_projection[1]);
        for (i = 0; i < 3; ++i)
        {
            contact = &rider->pose.contact_ref;
            XASSERT(contact->kind == RIDER_SUPPORT_ACTOR && contact->source.actor.spatial != NULL);
            XASSERT(!(contact->kind != RIDER_SUPPORT_ACTOR || !contact->source.actor.spatial));

            rider->motion.spatial.collision.origin.values[i] += (uint32)contact->source.actor.spatial->position.values[i];
        }
    }
    if (rider->motion.mode_flags & 0x600)
    {
        rider_update_steering_dynamics(rider);
        rider->motion.mode_flags |= 0x08000000;
        reply = rider->motion.state_flags | 0x800000;
        rider->motion.state_flags = reply;
        return reply;
    }
    x = rider->motion.spatial.collision.origin.x + rider_pose_motion_delta(&rider->pose, 0);
    y = rider_pose_motion_delta(&rider->pose, 1);
    z = rider_pose_motion_delta(&rider->pose, 2);
    rider->motion.spatial.position.x = x;
    reply = rider->motion.spatial.collision.origin.y + y;
    z += rider->motion.spatial.collision.origin.z;
    rider->motion.spatial.position.y = reply;
    rider->motion.spatial.position.z = z;
    return reply;
}

static uint32 update_outcome_motion(RIDER_ACTOR *rider, uint32 delta);

uint32 rider_update_follow_speed(RIDER_ACTOR *rider, RIDER_ACTOR *other, sint32 delta)
{
    sint32 limit = rider_ai_tuning.interaction[19];
    uint32 players;
    sint32 magnitude;
    sint32 offset;
    FUNCTION_MARKER(0x800C0E98, "RASHCDG.BIN");
    if (limit < delta)
    {
        uint32 following_speed = other->motion.spatial.speed - race_rules.following_speed_margin[cur_session->difficulty];
        rider->speed.target_speed = following_speed;
        return following_speed;
    }
    if (delta < -limit)
    {
        uint32 max_speed = rider->physics->max_speed;
        uint32 flags = rider->motion.state_flags;
        players = cur_session->player_count;
        if (other->motion.descriptor.state.tag < players)
            flags |= 0x200;
        rider->speed.target_speed = max_speed;
        rider->motion.state_flags = flags;
        return other->motion.descriptor.state.tag < players;
    }
    magnitude = (delta < 0 ? (0 - ((uint32)delta)) : (uint32)delta);
    if (magnitude < ((sint32)rider_ai_tuning.interaction[8]) && other->motion.descriptor.state.tag < rider->motion.descriptor.state.tag && other->motion.input_flags & 0x08000000)
    {
        uint32 queued = rider_event_count(&other->events);
        XASSERT(queued <= RIDER_EVENT_CAPACITY);

        const RIDER_EVENT *record = queued ? rider_event_at(&other->events, queued - 1) : NULL;
        if (record && record->arg == rider->motion.descriptor.state.tag)
        {
            uint32 type = record->code;
            if (type >= 14 && type < 17)
                return type < 17;
        }
    }
    offset = (magnitude < ((sint32)rider_ai_tuning.interaction[8]) || magnitude / 2 > 0x10000 ? magnitude / 2 - 0x10000 : 0) + 0x10000;
    if (delta >= 0)
        offset = -offset;
    rider->speed.target_speed = (uint32)other->motion.spatial.speed + offset;
    return rider->speed.target_speed;
}

uint32 rider_update_route_target(RIDER_ACTOR *rider)
{
    sint32 speed;
    FUNCTION_MARKER(0x800BD388, "RASHCDG.BIN");
    if (!(rider->motion.input_flags & 0x08000000) || !(rider->motion.spatial.surface_contact.state.flags & 1))
        return 0;
    if (rider->motion.speed <= 147455)
    {
        const ROAD_PIECE *piece = rider->motion.spatial.route.state.piece_ref;
        XASSERT(piece);

        vector3_add_scaled(piece->origin.values, piece->tangent, rider->motion.spatial.route.state.progress, rider->contact.target_pos.values);
        rider->contact.side_speed = (uint16)0;
        rider->speed.flags |= (uint8)0x40;
        return 1;
    }
    if (!(rider->motion.spatial.surface_contact.state.flags & 0x10))
        return 0;
    speed = rider->motion.spatial.route.state.lateral;
    {
        sint32 threshold = (rider->motion.spatial.surface_contact.state.flags >> 8 & 0xFFF) << 16;
        sint32 magnitude = (speed < 0 ? (0 - ((uint32)speed)) : (uint32)speed);
        sint32 response;
        if (threshold < 0)
            threshold += 7;
        threshold >>= 3;
        if (threshold >= magnitude || magnitude >= threshold + 0x50000)
            return 0;
        response = threshold + 0x10000;
        if (speed < 0)
            response = 0u - response;
        response -= (uint32)((sint16)rider->contact.side_speed) << 5;
        vector3_add_scaled(rider->contact.target_pos.values, rider->contact.target_dir.values, response, rider->contact.target_pos.values);
        rider->events.control_timer = (uint16)0;
        rider->contact.side_speed = ((sint16)(rider->contact.side_speed + (response >> 5)));
        rider->speed.target_speed = (8 * cur_session->difficulty + 24) << 16;
    }
    return 1;
}

static uint32 update_outcome_motion(RIDER_ACTOR *rider, uint32 delta)
{
    uint32 outcome_flags = session_state.race_control.outcome_flags;
    RIDER_STATE *descriptor = rider->descriptor;
    uint32 type = descriptor->kind_flags & 0x0F;
    SESSION_STATE *race = cur_session;
    uint32 difficulty = race->difficulty;
    FUNCTION_MARKER(0x80096820, "RASHCDG.BIN");
    switch (outcome_flags)
    {
        case 1:
        {
            const uint32 *table;
            uint32 active = 0;
            sint32 remaining;
            sint32 index;
            uint32 slot;
            session_state.race_control.outcome_ticks = 0;
            race_audio_play_cue(4);
            if (type != 2)
            {
                table = session_state.race_control.alternate_spawn_side ? race_rules.alternate_rider_start_speed : race_rules.pursuit_rider_start_speed;
                rider->speed.target_speed = table[difficulty];
                return 0;
            }
            descriptor->rank = ((uint8)rider_compute_race_rank(rider, 0));
            remaining = (*actor_pools[0].last_idx);
            slot = 0;
            for (index = remaining; index >= 0; --index, ++slot)
            {
                XASSERT(slot < RIDER_ACTOR_LIMIT && slot < actor_pool_state[0].capacity && actor_pool_state[0].allocation.reservation);

                RIDER_ACTOR *other = &rider_actors[slot];
                if ((sint16)other->motion.spatial.participation_flags.word)
                {
                    RIDER_BODY_STATE *secondary = other->motion.body;
                    XASSERT(secondary);

                    if (secondary->mode - 3 < 2)
                        ++active;
                }
            }
            if (descriptor->rank < (uint32)(((sint32)actor_pool_state[0].active_count) - (sint32)(active + 1) - ((sint32)race_rules.pursuit_finish_rank_offset[difficulty])))
            {
                table = session_state.race_control.alternate_spawn_side ? race_rules.alternate_player_start_speed : race_rules.pursuit_player_start_speed;
                rider->speed.target_speed = table[difficulty];
                return 0;
            }
            if (rider->motion.body->mode < 3 && !(rider->motion.model.flags & 0x08000000))
            {
                effect_spawn_sprite_set(&rider->motion.model);
                audio_stream_mute(0);
            }
            {
                RACE_INTERSECTION_LINK contact;
                if (road_intersection_find_link(rider->motion.spatial.intersection, ((uint16)rider->motion.spatial.road_position.route_key), &contact))
                {
                    ACTOR_DIRECTION route_tangent;
                    const ROAD_PIECE *piece = rider->motion.spatial.route.state.piece_ref;
                    XASSERT(piece != NULL);
                    XASSERT(piece);

                    route_tangent.x = piece->tangent[0];
                    route_tangent.y = piece->tangent[1];
                    route_tangent.z = piece->tangent[2];
                    sint32 alignment_sign_sample;
                    sint32 alignment_sample;
                    if (contact.direction < 0)
                    {
                        route_tangent.x = (sint16)-route_tangent.x;
                        route_tangent.z = (sint16)-route_tangent.z;
                    }
                    alignment_sign_sample = vector3_dot((rider->motion.spatial.world_basis.values + 6), route_tangent.values);
                    alignment_sample = vector3_dot((rider->motion.spatial.world_basis.values + 6), route_tangent.values);
                    if (((sint32)((uint32)((alignment_sign_sample >> 31) + alignment_sample) ^ (uint32)((sint32)vector3_dot((rider->motion.spatial.world_basis.values + 6), route_tangent.values) >> 31))) <= 62258)
                    {
                        table = session_state.race_control.alternate_spawn_side ? race_rules.alternate_player_start_speed : race_rules.pursuit_player_start_speed;
                        rider->speed.target_speed = table[difficulty];
                        if (!session_state.race_control.demo_mode)
                            return 0;
                    }
                }
            }
            session_state.race_timing.mission_start_ticks = race->race_ticks;
            break;
        }
        case 2:
            if (type == 2)
            {
                RACE_HUD_BLINK *record = race_hud.blink[rider->motion.descriptor.state.tag];
                record[3].anchor_tick = race->race_ticks;
                session_state.race_control.outcome_ticks = 0;
                record[3].toggle_count = 0;
                uint32 queued = rider_event_count(&rider->events);
                XASSERT(queued <= RIDER_EVENT_CAPACITY);

                if (queued && rider_event_at(&rider->events, queued - 1)->code >= 3)
                {
                    session_state.race_control.outcome_flags = session_state.race_control.outcome_flags & 0xFFFFFFF9 | 4;
                    return 0;
                }
            }
            break;
        case 4:
            if (type == 2)
            {
                uint32 timer = session_state.race_control.outcome_ticks + delta;
                uint32 position = (uint8)(descriptor->rank + 4);
                uint32 near_front = position < 2;
                session_state.race_control.outcome_ticks = timer;
                if (timer >= 20001 && position >= 2 && rider->motion.descriptor.state.geometry_kind >= 0x12)
                    race_audio_play_cue(1);
                if (timer < race_rules.outcome_speed_blend_ticks[difficulty] >> 1)
                    return 0;
                session_state.race_control.outcome_flags &= 0xFFFFFFFB;
                if (near_front)
                {
                    race_audio_play_cue((descriptor->rank == 252 ? 0 : 2));
                    session_state.race_control.outcome_flags |= 0x10;
                }
                else
                {
                    RACE_HUD_BLINK *record = race_hud.blink[rider->motion.descriptor.state.tag];
                    session_state.race_control.outcome_flags |= 8;
                    session_state.race_control.outcome_ticks = 0;
                    record[3].anchor_tick = race->race_ticks;
                }
                return 0;
            }
            break;
        case 8:
            if (type == 2)
            {
                uint32 timer = session_state.race_control.outcome_ticks + delta;
                session_state.race_control.outcome_ticks = timer;
                if (timer > race_rules.outcome_speed_blend_ticks[difficulty] >> 1)
                {
                    session_state.race_control.outcome_ticks = 0;
                    session_state.race_control.outcome_flags &= 0xFFFFFFF7;
                }
                return 0;
            }
            break;
        case 16:
            if (type == 2)
                return 0;
            break;
        default:
            break;
    }
    if (type == 2)
        session_state.race_control.outcome_flags &= 0xFFFFFFF8;
    if (!session_state.race_control.demo_mode && !descriptor->finish_ticks)
    {
        uint32 camera_idx = rider->motion.descriptor.state.tag;
        XASSERT(camera_idx < CAMERA_COUNT);

        CAMERA *record = &cameras[camera_idx];
        if (!record->director.active && !(record->flags & 0x2008))
        {
            uint32 queued = rider_event_count(&rider->events);
            XASSERT(queued <= RIDER_EVENT_CAPACITY);

            const RIDER_EVENT *contact = queued ? rider_event_at(&rider->events, queued - 1) : NULL;
            if (rider->motion.spatial.speed <= 439457 || !(contact && contact->code == 3 && contact->arg >> 5 == 3) && !((uint16)(rider->motion.spatial.road_position.route_key >> 16)))
            {
                rider->motion.input_flags &= 0xD7FFFFFF;
                return 1;
            }
        }
    }
    return 1;
}

uint32 rider_compute_target_speed(RIDER_ACTOR *rider, uint32 delta)
{
    SESSION_STATE *session = cur_session;
    XASSERT(rider);

    uint32 queued = rider_event_count(&rider->events);
    XASSERT(queued <= RIDER_EVENT_CAPACITY);

    const RIDER_EVENT *contact = queued ? rider_event_at(&rider->events, queued - 1) : NULL;
    RIDER_ACTOR *pace_rider = rider_actor_roots.primary;
    RIDER_STATE *descriptor;
    uint32 rider_kind;
    uint32 difficulty;
    RIDER_PHYSICS *physics;
    sint32 rank_delta;
    uint32 tuning_idx;
    uint32 ramp_duration;
    sint32 relative_progress;
    sint32 speed;

    FUNCTION_MARKER(0x80095BF8, "RASHCDG.BIN");
    if (session->player_count == 2)
    {
        RIDER_ACTOR *primary_rider = pace_rider;
        RIDER_ACTOR *secondary_rider = rider_actor_roots.secondary;
        RIDER_STATE *primary_state = primary_rider->descriptor;
        RIDER_STATE *secondary_state = secondary_rider->descriptor;
        if (primary_state->finish_ticks || primary_state->rank >= 0xF8)
            pace_rider = secondary_rider;
        else if (secondary_state->finish_ticks || secondary_state->rank >= 0xF8)
            pace_rider = primary_rider;
        else
        {
            uint32 ahead_player_idx = (sint32)((uint32)primary_rider->motion.spatial.race_progress) < (sint32)((uint32)secondary_rider->motion.spatial.race_progress);
            sint32 gap = primary_state->rank - secondary_state->rank;
            pace_rider = rider_actor_roots.players[(ahead_player_idx ^ (rider->descriptor->rank < rider_actor_roots.players[ahead_player_idx]->descriptor->rank - (gap < 0 ? -gap : gap) / 2))];
        }
    }
    descriptor = rider->descriptor;
    rider_kind = descriptor->kind_flags & 15;
    difficulty = session->difficulty;
    physics = rider->physics;
    if (rider_kind == 2)
    {
        sint32 elapsed;
        if (!(rider->speed.flags & 16))
            return 0;
        if (session->mission_phase >= 4)
            return race_rules.pursuit_player_start_speed[difficulty];
        elapsed = (sint32)(session->race_ticks - ((uint32)descriptor->spawn_tick_hi << 8)) / 300;
        elapsed -= (uint32)((sint16)(race_rules.police_speed_decay_delay_q16[difficulty] >> 16));
        if (elapsed > 0)
        {
            sint32 divisor = ((sint16)(race_rules.police_speed_decay_interval_q16[difficulty] >> 16));
            sint32 adjusted = (sint32)(police_riders.defaults.max_speed * (128 - ((uint32)(divisor ? (sint32)((sint64)elapsed / divisor) : -1) + 1) * race_rules.police_speed_decay_step[difficulty])) / 128;
            sint32 floor = race_rules.rider_respawn_speed[difficulty];
            if (adjusted < floor)
                adjusted = floor;
            if (adjusted < (sint32)physics->max_speed)
                physics->max_speed = adjusted;
        }
        relative_progress = (sint32)(rider->motion.spatial.race_progress - ((uint32)pace_rider->motion.spatial.race_progress)) >> 12;
        speed = physics->max_speed;
        if (((sint16)rider->motion.spatial.participation_flags.parts.active_flags) && relative_progress >= -63 && relative_progress < 12)
            rider->motion.spatial.participation_flags.parts.active_flags = (uint16)(rider->motion.spatial.participation_flags.parts.active_flags | 2);
        if (contact && contact->code == 4 && relative_progress < 0 && contact->arg >> 5)
            return race_rules.rider_respawn_speed[session->difficulty];
        return speed;
    }
    if (session->mission_phase == 1 && mission_placements.first_passing_actor)
        return mission_placements.first_passing_actor->spatial.speed;
    if (session->mission_phase == 3 && rider_kind == (uint32)(rider_actor_roots.primary->descriptor->kind_flags & 15))
        return 0;
    rank_delta = pace_rider->descriptor->rank - descriptor->rank;
    if ((rank_delta < 0 ? -rank_delta : rank_delta) > (sint32)actor_pool_state[0].active_count)
        return physics->max_speed;
    if (session->race_mode & 1 && session_state.race_control.outcome_flags & 1)
        return (session_state.race_control.alternate_spawn_side ? race_rules.alternate_rider_start_speed : race_rules.pursuit_rider_start_speed)[difficulty];
    tuning_idx = ((uint32)session->race_mode & 4) ? difficulty + 6 : difficulty + ((0 - ((uint32)session->race_mode & 1)) & 3);
    ramp_duration = race_rules.rider_speed_ramp_duration_q16[tuning_idx];
    if ((sint32)session->race_ticks < (sint32)((uint32)((sint32)(300 * ramp_duration) >> 16) + 300))
    {
        sint32 timer;
        descriptor->flags = (uint8)(descriptor->flags | 1);
        timer = rider->dynamics.event_time;
        if (timer > 0)
        {
            timer -= delta;
            if (timer > 0)
                rider->dynamics.event_time = timer;
            else
            {
                rider->dynamics.event_time = 0;
                rider->motion.state_flags &= 0xFFFFFDFF;
            }
        }
        else
        {
            sint32 half_rank = (descriptor->rank - 1) / 2;
            uint32 interval = race_rules.rider_speed_ramp_interval_q16[tuning_idx];
            if ((half_rank + 1) * ((sint32)(300 * interval) >> 16) < (sint32)session->race_ticks && !(descriptor->flags & 2))
            {
                rider->motion.state_flags |= 0x200;
                rider->dynamics.event_time = ramp_duration - half_rank * 2 * interval;
                descriptor->flags = (uint8)(descriptor->flags | 2);
            }
        }
        return physics->max_speed;
    }
    descriptor->flags = (uint8)(descriptor->flags & 0xFE);
    if (rider->motion.spatial.race_progress <= 0)
        return 0xA0000;
    relative_progress = (sint32)(rider->motion.spatial.race_progress - ((uint32)pace_rider->motion.spatial.race_progress)) >> 12;
    speed = physics->max_speed;
    if (session->race_mode == 44 && descriptor->flags & 16)
        return (sint32)(descriptor->collision_speed_scale * (uint32)speed) / 128;
    if (descriptor->flags & 8)
    {
        uint32 pace_speed = (uint32)pace_rider->motion.spatial.speed + 0xA0000;
        uint32 flags = rider->motion.state_flags;
        if (relative_progress > 0)
            pace_speed -= 0xC0000;
        if ((sint32)((uint32)speed - 0x20000) < (sint32)pace_speed)
            flags |= 0x200;
        rider->motion.state_flags = flags;
        return pace_speed;
    }
    if (((sint16)rider->motion.spatial.participation_flags.parts.active_flags) && relative_progress >= -63 && relative_progress < 12)
    {
        sint32 product = descriptor->collision_speed_scale * (uint32)speed;
        rider->speed.flags = (uint8)(rider->speed.flags | 8);
        rider->motion.spatial.participation_flags.parts.active_flags = (uint16)(rider->motion.spatial.participation_flags.parts.active_flags | 2);
        return product / 128;
    }
    if (rider->speed.flags & 8)
    {
        sint32 phase;
        sint32 band;
        sint32 extent;
        sint32 direction;
        sint32 gap;
        sint32 numerator;
        const sint8 *coefficients;

        if (session_state.race_control.speed_bias_cache_tick != session->race_ticks)
        {
            sint32 progress = ((sint32)(((uint32)pace_rider->motion.spatial.race_progress) + 4096) >> 12) * 4;
            session_state.race_control.speed_bias_cache_tick = session->race_ticks;
            session_state.race_control.speed_bias_phase = 3 - (uint32)(session_state.race_control.initial_progress ? (sint32)((sint64)progress / (sint32)session_state.race_control.initial_progress) : (progress < 0 ? 1 : -1));
        }
        phase = session_state.race_control.speed_bias_phase;
        phase = phase >= 2 ? phase - 1 : 0;
        if (phase >= RIDER_SPEED_BIAS_PHASE_COUNT)
            phase = RIDER_SPEED_BIAS_PHASE_COUNT - 1;
        band = (pace_rider->descriptor->rank - 1) / 3;
        if (band >= RIDER_SPEED_BIAS_BAND_COUNT)
            band = RIDER_SPEED_BIAS_BAND_COUNT - 1;
        extent = rank_delta < 0 ? (sint32)(actor_pool_state[0].first_free - pace_rider->descriptor->rank) : (sint32)pace_rider->descriptor->rank;
        direction = rank_delta < 0 ? 3 : 0;
        gap = rank_delta < 0 ? -rank_delta : rank_delta;
        coefficients = rider_ai_tuning.speed_bias[phase][band];
        numerator = (uint32)(sint32)coefficients[direction] * (uint32)(gap - 1) + (uint32)(sint32)coefficients[direction ^ 1] * ((uint32)extent - (uint32)gap + 1);
        rider->speed.flags = (uint8)(rider->speed.flags & 0xF7);
        rider->speed.speed_bias = ((uint8)(extent ? (sint32)((sint64)numerator / extent) : (numerator < 0 ? 1 : -1)));
    }
    speed = (sint32)(physics->max_speed * (((sint8)rider->speed.speed_bias) + 128)) / 128;
    if (!((sint16)rider->motion.spatial.participation_flags.parts.active_flags))
        return (uint32)fixed_mul(speed, rider_kind_tuning[rider->descriptor->kind_flags & 15].speed_scale);
    return speed;
}

uint32 rider_update_target_speed(RIDER_ACTOR *rider, uint32 delta)
{
    RIDER_PHYSICS *dynamics;
    SESSION_STATE *race;
    uint32 target;
    uint32 current;
    uint32 target_reduced;
    FUNCTION_MARKER(0x800954A0, "RASHCDG.BIN");
    dynamics = rider->physics;
    if (rider->motion.input_flags & 0x08000000)
    {
        ROAD_ROUTE track;
        sint32 sign;
        uint32 direction;
        const ROAD_PIECE *piece;
        sint32 magnitude;
        rider->speed.target_speed = dynamics->max_speed;
        sign = rider->motion.spatial.route.state.lateral >> 31;
        magnitude = ((rider->motion.spatial.route.state.lateral + (uint32)sign ^ sign) << 1) + ((uint32)fixed_mul(dynamics->lateral_speed_response, rider->motion.spatial.speed));
        if (magnitude < 0xF0000)
            magnitude = 0xF0000;
        if (magnitude > 0x500000)
            magnitude = 0x500000;
        if (rider->descriptor->flags & 0x80)
            direction = 0u - rider->motion.spatial.road_position.direction;
        else
            direction = rider->motion.spatial.road_position.direction;
        road_project_curve(&rider->motion.descriptor, magnitude, rider->motion.spatial.route.state.progress, direction, &rider->motion.spatial.route, rider->contact.target_pos.values, &track);
        piece = track.state.piece_ref;
        XASSERT(piece);

        rider->contact.side_speed = ((uint16)(((sint32)vector3_dot_offset(rider->contact.target_pos.values, piece->normal, piece->origin.values)) >> 5));
        piece = track.state.piece_ref;
        rider->contact.target_dir.x = piece->normal[0];
        piece = track.state.piece_ref;
        rider->contact.target_dir.y = piece->normal[1];
        piece = track.state.piece_ref;
        rider->contact.target_dir.z = piece->normal[2];
    }
    race = cur_session;
    if (rider->motion.descriptor.state.tag >= race->player_count)
        target = rider_compute_target_speed(rider, delta);
    else
    {
        rider->motion.spatial.participation_flags.parts.active_flags = (uint16)(rider->motion.spatial.participation_flags.parts.active_flags | 2);
        if (!(rider->motion.input_flags & 0x08000000))
            return 0;
        if (race->race_mode & 1)
        {
            CAMERA *player;
            uint32 player_idx;
            uint32 desired;
            if (!update_outcome_motion(rider, delta))
                return 0x800D0000;
            player_idx = rider->motion.descriptor.state.tag;
            XASSERT(player_idx < CAMERA_COUNT);

            player = &cameras[player_idx];
            desired = player->sel_mode;
            if (player->mode != desired)
            {
                camera_request_mode(player, desired);
                player_idx = rider->motion.descriptor.state.tag;
                XASSERT(player_idx < CAMERA_COUNT);

                player = &cameras[player_idx];
                camera_reset_follow(player);
            }
        }
        {
            uint32 product = rider->descriptor->collision_speed_scale * dynamics->max_speed;
            if (((sint32)product) < 0)
                product += 127;
            target = ((sint32)product) >> 7;
        }
    }
    current = rider->speed.target_speed;
    target_reduced = ((sint32)target) < ((sint32)current);
    if (target_reduced)
        current = target;
    rider->speed.target_speed = current;
    return target_reduced;
}
