#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "race_hud.h"
#include "geometry.h"
#include "track_map.h"
#include "rider.h"
#include "arena_actors.h"
#include "common.h"
#include "actors.h"
#include "passing_actors.h"
#include "ambient_actors.h"
#include "model.h"
#include "environment.h"
#include "traffic.h"
#include "effects.h"
#include "collision.h"
#include "animation.h"
#include "camera.h"
#include "rider_body.h"
#include "render.h"
#include "session.h"
#include "audio.h"
#include "resource_io.h"
#include "scene_resources.h"
#include "psx.h"
#include "runtime.h"
#include "xport.h"
#include "road_route.h"
#include "race_audio.h"
#include "input.h"
#include "menu_entries.h"
#include "menu.h"
#include "menu_render.h"
#include "video.h"
#include "menu_assets.h"
#include "menu_input.h"
#include "font.h"
#include "race_ui.h"
#include "save.h"
#include "race.h"
#include "audio_stream.h"
#include "resource_stream.h"

static uint32 rider_apply_body_impact(const struct RIDER_BODY_STATE *source, struct RIDER_ACTOR *primary);
static uint32 rider_begin_control_recovery(struct RIDER_ACTOR *primary_rider);
static uint32 rider_apply_vertical_response(struct RIDER_ACTOR *rider, const sint32 *speed_ptr);

static const uint32 arena_feedback_magnitudes[ARENA_FORWARD_ACTOR_COUNT] = {0x16BB5C, 0x16BB20, 0x16BB5C, 0x16BA60, 0x16A21C, 0x16A260, 0x16A35C, 0x169B20, 0x169B5C, 0x169A60, 0x169A1C, 0x16A260, 0x16A35C, 0x16A320};

static uint32 mix_contact_speeds(sint32 weight0, sint32 weight1, sint32 speed0, sint32 speed1, sint32 *speed0_ret, sint32 *speed1_ret);
static sint32 feedback_clamp_ratio(sint32 scale, sint32 value, sint32 divisor, sint32 factor);
static uint32 set_contact_direction(struct RIDER_ACTOR *rider, sint16 *dir, sint32 *speed_ret, const sint16 *contact_dir, sint32 response_speed);
static uint32 apply_vertical_response_state(RIDER_ACTOR *rider, const sint32 *speed_ptr, SESSION_STATE *state);
static sint32 motion_floor_shift(sint64 value, uint32 shift);
static uint32 normalization_leading_sign(uint32 value);
static void normalize_contact_xz(sint16 vector[3]);
static sint32 response_ratio(sint32 numerator, sint32 denominator);
static sint16 response_cross_component(sint64 value);
static void response_cross(const sint16 *left, const sint16 *right, sint16 *output);
static void store_response_short(sint16 short_response[3], const sint32 response[3]);
static void copy_response_short(sint16 *output, const sint16 input[3]);
static uint32 start_contact_response(struct RIDER_ACTOR *actor_rider_owner, sint16 *vector, sint32 *speed_io, RIDER_SUPPORT surface, const sint16 normal[3], sint32 bias, sint32 angle, sint32 comparison, sint32 minimum_speed, sint32 angle_adjustment, uint32 suppress_special);
static sint32 surface_floor_shift(sint64 value, uint32 shift);
static sint32 sweep_surface_segment(const VEC3 *front_pos, const VEC3 *rear_pos, const sint16 segment_dir[3], const sint16 segment_plane_n[3], sint32 segment_len, const sint32 surface_origin[3], const sint32 surface_corner0[3], const sint32 surface_corner1[3], const sint32 surface_corner2[3], const sint16 surface_u_axis[3], const sint16 surface_v_axis[3], sint32 surface_u_extent, sint32 surface_v_extent, sint32 *side_ret, sint32 *contact_offset_ret);
static void scale_surface_short(uint32 scale, const sint16 direction[3], VEC3 *output);
static uint32 select_surface_mode(uint32 special, sint32 surface_flags, uint32 embedded, uint32 simple_type, sint32 collision_mode, uint32 options);
static uint32 apply_surface_contact(struct RIDER_ACTOR *actor_rider_owner, RIDER_SUPPORT surface, sint16 normal[3], sint32 collision_mode, uint32 options, sint32 translation[3]);

static void contact_copy(sint16 output[3], const sint16 input[3])
{
    unsigned axis;
    for (axis = 0; axis < 3; ++axis)
    {
        output[axis] = input[axis];
    }
}

static void contact_negate(sint16 vector[3])
{
    uint16 x;
    uint16 z = vector[2];
    vector[0] = ((uint16)-vector[0]);
    x = vector[1];
    vector[2] = ((uint16)-z);
    vector[1] = ((uint16)-x);
}

static sint32 project_contact_vector(const VEC3 *vector, const sint16 normal[3])
{
    uint32 sum = 0;
    unsigned axis;
    for (axis = 0; axis < 3; ++axis)
    {
        sum += (uint32)((uint64)((sint64)vector->values[axis] * (normal[axis] * 16)) >> 16);
    }
    return sum;
}

static sint32 contact_ratio(sint32 numerator, sint32 denominator)
{
    uint32 magnitude_ratio = fixed_unsigned_ratio(numerator > 0 ? (uint32)numerator : 0 - (uint32)numerator, denominator > 0 ? (uint32)denominator : 0 - (uint32)denominator);
    return (numerator > 0 == denominator > 0 ? magnitude_ratio : 0 - magnitude_ratio);
}

static sint32 contact_angle(struct RIDER_ACTOR *rider, const sint16 *direction, const sint16 normal[3])
{
    uint32 dir_proj = vector3_dot(direction, normal);
    sint32 support_proj = vector3_dot(&rider->pose.support_n[0], normal);
    sint32 angle = ((sint32)(25736 * fixed_atan2_angle(support_proj, 0 - dir_proj))) >> 8;
    return (angle > 0 ? 102943 : (0 - 102943u)) - angle;
}

typedef struct PAIR_CONTACT_SLOT
{
    RIDER_ACTOR *rider;
    sint16 *dir;
    sint32 *speed;
    ACTOR_DIRECTION response_n;
    sint32 reaction;
    sint32 angle;
    sint32 angle_limit;
    sint32 approach_speed;
    sint32 response_speed;
    uint32 angle_adjust;
    uint32 negative_forward_face;
    uint32 positive_forward_face;
    uint32 reverse_support_n;
    uint32 mode_flags;
} PAIR_CONTACT_SLOT;

static void swap_contact_receivers(PAIR_CONTACT_SLOT slots[2])
{
    /* Exchange only receiver loans; response state retains its slot identity */
    RIDER_ACTOR *rider = slots[0].rider;
    slots[0].rider = slots[1].rider;
    slots[1].rider = rider;
    sint16 *dir = slots[0].dir;
    slots[0].dir = slots[1].dir;
    slots[1].dir = dir;
    sint32 *speed = slots[0].speed;
    slots[0].speed = slots[1].speed;
    slots[1].speed = speed;
}

static void contact_faces(uint32 face, uint32 *negative_forward_face, uint32 *positive_forward_face, uint32 *reverse_support_n)
{
    uint32 face_idx = face & 255;
    if (face & 0x200)
    {
        *negative_forward_face = face_idx == 3;
        *positive_forward_face = face_idx == 1;
        *reverse_support_n = face_idx == 2;
    }
    else
    {
        *negative_forward_face = face_idx >> 1 & 1;
        *positive_forward_face = face_idx < 8 && !(face & 2);
        *reverse_support_n = face & 1 ^ (face & 2) >> 1;
    }
}

static void contact_cross(sint16 output[3], const sint16 left[3], const sint16 right[3])
{
    unsigned axis;
    for (axis = 0; axis < 3; ++axis)
    {
        xport_gte_write_control(axis * 2, left[axis]);
    }
    for (axis = 0; axis < 3; ++axis)
    {
        xport_gte_write_data(9 + axis, right[axis]);
    }
    xport_gte_execute(0x178000C);
    for (axis = 0; axis < 3; ++axis)
    {
        output[axis] = (uint16)xport_gte_read_data(9 + axis);
    }
}

uint32 rider_resolve_pair_response(RIDER_ACTOR *actor, RIDER_ACTOR *other, uint32 actor_face, uint32 other_face, sint16 normal[3])
{
    PAIR_CONTACT_SLOT slots[2];
    VEC3 pos_delta, relative_vel;
    unsigned index;
    int general = 1, knockdown = -1, reverse = 0, both_players;
    FUNCTION_MARKER(0x80081D7C, "RASHCDG.BIN");
    slots[0].rider = actor;
    slots[1].rider = other;
    slots[0].reaction = slots[1].reaction = 0;
    slots[0].angle_adjust = slots[1].angle_adjust = 1143;
    for (index = 0; index < 2; ++index)
    {
        RIDER_ACTOR *current = slots[index].rider;
        XASSERT(current);

        current->motion.state_flags &= ~0x4000;
        if (!(current->motion.mode_flags & 0x02000000))
        {
            current->contact.cached_dir = current->motion.spatial.direction;
            current->contact.cached_speed = current->motion.spatial.speed;
            current->motion.mode_flags |= 0x02000000;
        }
        slots[index].dir = current->contact.cached_dir.values;
        slots[index].speed = &current->contact.cached_speed;
    }
    both_players = actor->motion.descriptor.state.tag < cur_session->player_count && other->motion.descriptor.state.tag < cur_session->player_count;
    slots[0].mode_flags = actor->motion.mode_flags;
    slots[1].mode_flags = other->motion.mode_flags;
    if ((slots[0].mode_flags | slots[1].mode_flags) & 0x200)
    {
        general = 0;
        if (slots[0].mode_flags & slots[1].mode_flags & 0x200)
        {
            sint32 minimum = (sint32)fixed_mul(52428, (*slots[0].speed));
            if (((sint32)collision_reflect_motion(normal, slots[0].dir, slots[0].speed, slots[0].rider->motion.spatial.movement.values, 5, minimum, 0)) >= 0)
                rider_begin_control_recovery(slots[0].rider);
            contact_negate(normal);
            minimum = (sint32)fixed_mul(52428, (*slots[1].speed));
            if (((sint32)collision_reflect_motion(normal, slots[1].dir, slots[1].speed, slots[1].rider->motion.spatial.movement.values, 5, minimum, 0)) >= 0)
                rider_begin_control_recovery(slots[1].rider);
        }
        else
        {
            unsigned active = (slots[0].mode_flags & 0x200) ? 0 : 1;
            unsigned passive = 1 - active;
            RIDER_ACTOR *current = slots[active].rider, *target = slots[passive].rider;
            sint32 minimum;
            if (active)
                contact_negate(normal);
            minimum = (sint32)fixed_mul(52428, (*slots[active].speed));
            if (((sint32)collision_reflect_motion(normal, slots[active].dir, slots[active].speed, current->motion.spatial.movement.values, 5, minimum, 0)) >= 0)
                rider_begin_control_recovery(current);
            slots[passive].mode_flags = target->motion.mode_flags;
            if (slots[passive].mode_flags & 0x400)
            {
                pos_delta.x = current->motion.spatial.position.x - target->motion.spatial.position.x;
                pos_delta.y = current->motion.spatial.position.y - target->motion.spatial.position.y;
                pos_delta.z = current->motion.spatial.position.z - target->motion.spatial.position.z;
                if (project_contact_vector(&pos_delta, current->motion.spatial.direction.values) >= 0 || current->motion.input_flags & 0x20000000)
                {
                    contact_negate(normal);
                    rider_apply_contact_normal(target, (RIDER_SUPPORT){.kind = RIDER_SUPPORT_ACTOR, .source.actor = {&current->motion.descriptor, &current->motion.spatial}}, normal, 5);
                }
                else
                {
                    sint32 speed;
                    target->motion.mode_flags &= ~0x400;
                    target->motion.mode_flags |= 0xA00;
                    contact_copy(target->motion.spatial.direction.values, current->motion.spatial.direction.values);
                    speed = (sint32)fixed_mul(52428, current->motion.spatial.speed);
                    target->motion.spatial.speed = ((speed < 1638400) ? 1638400 : ((uint32)speed));
                    target->pose.basis.side.x = target->motion.spatial.direction.z;
                    target->pose.basis.side.y = (uint16)0;
                    target->pose.basis.side.z = ((uint16)-target->motion.spatial.direction.x);
                    target->motion.spatial.motion_response.state.accumulator = 327680;
                    target->dynamics.effect_duration = 0;
                }
            }
            else if (!(slots[passive].mode_flags & 0x7FF) && (both_players || target->motion.descriptor.state.tag >= cur_session->player_count) && !(target->motion.input_flags & 0x20000000))
            {
                target->motion.mode_flags = slots[passive].mode_flags | 0x200840;
                knockdown = passive;
            }
        }
    }
    else if ((slots[0].mode_flags | slots[1].mode_flags) & 0x400)
    {
        sint32 height;
        pos_delta.x = other->motion.spatial.position.x - actor->motion.spatial.position.x;
        pos_delta.y = other->motion.spatial.position.y - actor->motion.spatial.position.y;
        pos_delta.z = other->motion.spatial.position.z - actor->motion.spatial.position.z;
        height = project_contact_vector(&pos_delta, (actor->motion.spatial.world_basis.values + 3));
        if (((sint32)actor->motion.spatial.collision.height) / 2 < (height < 0 ? ((sint32)(0 - (uint32)height)) : height))
        {
            unsigned lower = height > 0 ? 0 : 1;
            unsigned upper = 1 - lower;
            RIDER_ACTOR *current = slots[upper].rider;
            if (current->motion.mode_flags & 0x400)
            {
                sint32 minimum = (sint32)fixed_mul(52428, (*slots[upper].speed));
                collision_reflect_motion((slots[lower].rider->motion.spatial.collision.basis.values + 3), slots[upper].dir, slots[upper].speed, current->motion.spatial.movement.values, 0, minimum, 0);
            }
            else if (!(current->motion.mode_flags & 0x7FF) && (both_players || current->motion.descriptor.state.tag >= cur_session->player_count) && !(current->motion.input_flags & 0x20000000))
            {
                knockdown = upper;
                current->motion.mode_flags |= 0x200840;
                slots[lower].rider->pose.ground_ref = (RIDER_SUPPORT){
                    .kind = RIDER_SUPPORT_ACTOR, .source.actor = {&current->motion.descriptor, &current->motion.spatial}
                };
            }
            general = 0;
        }
    }
    if (!general)
    {
        if (knockdown >= 0)
            rider_play_voice(slots[knockdown].rider, 1);
        return 1;
    }
    for (index = 0; index < 2; ++index)
    {
        vector3_scale_short((*slots[index].speed), slots[index].dir, slots[index].rider->motion.spatial.movement.values);
    }
    relative_vel.x = slots[0].rider->motion.spatial.movement.x - (uint32)slots[1].rider->motion.spatial.movement.x;
    relative_vel.y = slots[0].rider->motion.spatial.movement.y - (uint32)slots[1].rider->motion.spatial.movement.y;
    relative_vel.z = slots[0].rider->motion.spatial.movement.z - (uint32)slots[1].rider->motion.spatial.movement.z;
    slots[0].angle = contact_angle(slots[0].rider, slots[0].dir, normal);
    slots[0].angle_limit = ((sint32)((uint32)slots[0].angle ^ ((uint32)slots[0].rider->motion.spatial.motion_response.state.accumulator))) < 0 ? 74348 : 62910;
    contact_faces(actor_face, &slots[0].negative_forward_face, &slots[0].positive_forward_face, &slots[0].reverse_support_n);
    contact_faces(other_face, &slots[1].negative_forward_face, &slots[1].positive_forward_face, &slots[1].reverse_support_n);
    if (((slots[0].negative_forward_face | slots[0].positive_forward_face) & (slots[1].negative_forward_face | slots[1].positive_forward_face) & ~(slots[1].positive_forward_face & slots[0].positive_forward_face)) != 0)
    {
        if (slots[0].negative_forward_face & slots[1].positive_forward_face)
            swap_contact_receivers(slots);
        else if (!(slots[0].positive_forward_face & slots[1].negative_forward_face))
        {
            sint32 difference;
            unsigned special = 0;
            slots[0].approach_speed = project_contact_vector(&relative_vel, slots[1].dir);
            slots[1].approach_speed = 0u - project_contact_vector(&relative_vel, slots[0].dir);
            difference = ((uint32)(*slots[1].speed)) - ((uint32)(*slots[0].speed));
            if (difference < -655360)
            {
                sint32 approach_speed = slots[0].approach_speed;
                special = 1;
                swap_contact_receivers(slots);
                slots[0].approach_speed = slots[1].approach_speed;
                slots[1].approach_speed = approach_speed;
            }
            else if (difference > 655360)
                special = 1;
            contact_copy(slots[1].response_n.values, slots[0].dir);
            contact_copy(slots[0].response_n.values, slots[1].dir);
            for (index = 0; index < 2; ++index)
            {
                if (index < special)
                    slots[index].reaction = 16 + 16 * (slots[index].approach_speed < -1464860 && !(slots[index].rider->motion.input_flags & 0x20000000));
                else
                {
                    slots[index].reaction = slots[index].approach_speed < -3222693 ? 8 : slots[index].approach_speed < -1757832 ? 4 : 2;
                    if (slots[index].rider->motion.input_flags & 0x20000000)
                        slots[index].reaction = 2;
                }
            }
            goto apply_reactions;
        }
        if ((*slots[0].speed) < (*slots[1].speed))
        {
            contact_copy(slots[1].response_n.values, slots[0].dir);
            contact_copy(slots[0].response_n.values, slots[1].dir);
            contact_negate(slots[0].response_n.values);
            contact_negate(slots[1].response_n.values);
            reverse = 1;
            slots[0].reaction = slots[1].reaction = -1;
        }
    }
    else if ((slots[0].angle < 0 ? (sint32)(0 - ((uint32)slots[0].angle)) : slots[0].angle) > slots[0].angle_limit)
    {
        unsigned receiving, striking;
        int outside;
        contact_copy(slots[0].response_n.values, normal);
        contact_copy(slots[1].response_n.values, normal);
        contact_negate(slots[1].response_n.values);
        slots[0].approach_speed = project_contact_vector(&relative_vel, normal);
        slots[1].approach_speed = 0u - slots[0].approach_speed;
        striking = slots[0].approach_speed > 0 || ((sint32)(((uint32)(*slots[1].speed)) - ((uint32)(*slots[0].speed)))) > 878916 ? 1 : 0;
        receiving = 1 - striking;
        slots[receiving].reaction = slots[striking].approach_speed < -1464860 ? 32 : 16;
        if (slots[receiving].rider->motion.input_flags & 0x20000000)
            slots[receiving].reaction = 16;
        /* The original reads an unwritten second angle and threshold on this branch */
        if (striking == 1)
        {
            slots[1].angle = contact_angle(slots[1].rider, slots[1].dir, slots[1].response_n.values);
            slots[1].angle_limit = ((sint32)((uint32)slots[1].angle ^ ((uint32)slots[1].rider->motion.spatial.motion_response.state.accumulator))) < 0 ? 74348 : 62910;
        }
        outside = slots[striking].angle < -slots[striking].angle_limit || slots[striking].angle > slots[striking].angle_limit;
        slots[striking].reaction = !outside ? 1 : slots[striking].approach_speed < -3222693 ? 8 : slots[striking].approach_speed < -1757832 ? 4 : 0;
        if (slots[striking].rider->motion.input_flags & 0x20000000 && slots[striking].reaction != 1)
            slots[striking].reaction = 0;
        if (!slots[striking].reaction)
            slots[striking].reaction = -1;
    }
    else if (!rider_support_is_actor(&actor->pose.ground_ref, &other->motion.descriptor) && !rider_support_is_actor(&other->pose.ground_ref, &actor->motion.descriptor))
    {
        if ((*slots[0].speed) <= 0x10000 && (*slots[1].speed) <= 0x10000)
        {
            for (index = 0; index < 2; ++index)
            {
                contact_copy(slots[index].response_n.values, &slots[index].rider->pose.support_n[0]);
                if (slots[index].reverse_support_n)
                    contact_negate(slots[index].response_n.values);
            }
        }
        else
        {
            sint32 weight_ratio = contact_ratio(slots[1].rider->motion.spatial.mass, slots[0].rider->motion.spatial.mass);
            VEC3 combined_vel;
            uint32 vel_len;
            uint32 divisor;
            uint32 reciprocal;
            vector3_add_scaled_wide(slots[0].rider->motion.spatial.movement.values, slots[1].rider->motion.spatial.movement.values, weight_ratio, combined_vel.values);
            while ((combined_vel.x < 0 ? -combined_vel.x : combined_vel.x) > 5931008 || (combined_vel.y < 0 ? -combined_vel.y : combined_vel.y) > 5931008 || (combined_vel.z < 0 ? -combined_vel.z : combined_vel.z) > 5931008)
            {
                combined_vel.x >>= 1;
                combined_vel.y >>= 1;
                combined_vel.z >>= 1;
            }
            vel_len = vector3_length(combined_vel.values);
            if ((sint32)vel_len < 0)
            {
                divisor = ((sint32)(0 - vel_len) >> 1) + ((sint32)(0 - vel_len - 2) >> 31);
                reciprocal = 0 - (divisor ? 0x80000000 / divisor : UINT32_MAX);
            }
            else
            {
                divisor = ((sint32)vel_len >> 1) + ((sint32)(vel_len - 2) >> 31);
                reciprocal = divisor ? 0x80000000 / divisor : UINT32_MAX;
            }
            vector3_scale_to_short(reciprocal, combined_vel.values, slots[0].response_n.values);
            contact_cross(slots[1].response_n.values, slots[0].response_n.values, slots[0].rider->motion.spatial.collision.basis.values + 3);
            contact_copy(slots[0].response_n.values, slots[1].response_n.values);
            if (((sint32)vector3_dot(slots[0].response_n.values, slots[0].dir)) > 0)
                contact_negate(slots[0].response_n.values);
            else
                contact_negate(slots[1].response_n.values);
        }
        slots[0].reaction = slots[1].reaction = 1;
        slots[0].approach_speed = project_contact_vector(&relative_vel, slots[0].response_n.values);
        slots[1].approach_speed = 0u - project_contact_vector(&relative_vel, slots[1].response_n.values);
        if (actor_face & 0x200 && other_face & 0x200)
            slots[0].angle_adjust = slots[1].angle_adjust = 0;
    }
apply_reactions:
    if (!(slots[0].reaction | slots[1].reaction))
        return slots[0].reaction;
    for (index = 0; index < 2; ++index)
    {
        slots[index].angle = contact_angle(slots[index].rider, slots[index].dir, slots[index].response_n.values);
        slots[index].angle_limit = ((sint32)((uint32)slots[index].angle ^ ((uint32)slots[index].rider->motion.spatial.motion_response.state.accumulator))) < 0 ? 74348 : 62910;
        if (slots[index].rider->motion.mode_flags & 0x100)
            slots[index].reaction = 16;
    }
    {
        unsigned order[2] = {0, 1};
        if (slots[0].reaction >= 16 || slots[1].reaction >= 16 || reverse)
        {
            uint32 inertia_sum = slots[0].rider->motion.spatial.mass + slots[1].rider->motion.spatial.mass;
            uint32 divisor = ((sint32)inertia_sum >> 1) + ((sint32)(inertia_sum - 2) >> 31);
            sint32 reciprocal = divisor ? 0x80000000 / divisor : UINT32_MAX;
            sint32 dir_alignment = vector3_dot(slots[0].dir, slots[1].dir);
            sint32 projected_speed, weight0, weight1;
            order[0] = slots[1].reaction >= 16;
            order[1] = !order[0];
            projected_speed = (sint32)fixed_mul((*slots[order[0]].speed), dir_alignment);
            weight0 = (sint32)fixed_mul(slots[order[0]].rider->motion.spatial.mass, reciprocal);
            weight1 = (sint32)fixed_mul(slots[order[1]].rider->motion.spatial.mass, reciprocal);
            if (projected_speed < 0)
                projected_speed = 0;
            mix_contact_speeds(weight0, weight1, projected_speed, (*slots[order[1]].speed), &slots[order[0]].response_speed, &slots[order[1]].response_speed);
        }
        else
        {
            slots[0].response_speed = (*slots[0].speed);
            slots[1].response_speed = (*slots[1].speed);
        }
        for (index = 0; index < 2; ++index)
        {
            unsigned selected = order[index], opposite = !selected;
            RIDER_ACTOR *current = slots[selected].rider;
            uint32 current_flags;
            if (current->motion.mode_flags & 0x80)
            {
                slots[selected].angle_adjust = 11438;
                current->motion.input_flags |= 0x04000000;
            }
            if (!slots[selected].reaction)
                continue;
            current_flags = current->motion.mode_flags;
            if (current_flags & 0xF)
            {
                current_flags &= 0xFFF007F0;
                current->motion.mode_flags = current_flags;
                current->pose.ground_ref = (RIDER_SUPPORT){0};
                current->motion.mode_flags = current_flags | 0x08000000;
            }
            if (slots[selected].reaction == -1)
                current->motion.state_flags |= 0x4000;
            else
                current->motion.mode_flags |= slots[selected].reaction;
            if (slots[selected].reaction >= 16)
                slots[selected].reaction = set_contact_direction(current, slots[selected].dir, slots[selected].speed, slots[opposite].dir, slots[selected].response_speed);
            else
            {
                /* The -1 response sets actor+564 bit 4000 and never consumes bias */
                sint32 bias = slots[selected].reaction == -1 ? 0 : (sint32)fixed_mul(slots[selected].approach_speed, 2443);
                slots[selected].reaction = start_contact_response(current, slots[selected].dir, slots[selected].speed, (RIDER_SUPPORT){.kind = RIDER_SUPPORT_ACTOR, .source.actor = {&slots[opposite].rider->motion.descriptor, &slots[opposite].rider->motion.spatial}}, slots[selected].response_n.values, bias, slots[selected].angle, slots[selected].angle_limit, slots[selected].response_speed, slots[selected].angle_adjust, 0);
            }
            current->motion.mode_flags = current->motion.mode_flags | ((current->motion.mode_flags & 0x1F) ? 0x1000 : ((current->motion.mode_flags & 0x220) != 0) << 11);
        }
    }
    return slots[0].reaction | slots[1].reaction;
}

typedef struct CONTACT_SECTION_VECTOR
{
    sint32 lateral, vertical;
} CONTACT_SECTION_VECTOR;

static sint32 section_plane_distance(const CONTACT_SECTION_VECTOR *point, const CONTACT_SECTION_VECTOR *origin, const CONTACT_SECTION_VECTOR *normal)
{
    sint32 lateral_delta = point->lateral - (uint32)origin->lateral;
    sint32 vertical_delta = point->vertical - (uint32)origin->vertical;
    return (uint32)fixed_mul(lateral_delta, normal->lateral) + (uint32)fixed_mul(vertical_delta, normal->vertical);
}

static sint32 scale_section_separation(sint32 separation)
{
    uint32 product = ((uint32)separation << 2) + separation;
    if ((sint32)product < 0)
        product += 3;
    return (sint32)product >> 2;
}

RIDER_ACTOR *actor_project_pair_contact(RIDER_ACTOR *actor, RIDER_ACTOR *other, uint32 paired_mask, uint32 heading_delta, sint32 forward_offset, sint32 lateral_offset, uint32 *actor_face, uint32 *other_face, sint32 translation[3])
{
    RIDER_ACTOR *section_riders[2];
    CONTACT_SECTION_VECTOR local_section[4];
    CONTACT_SECTION_VECTOR projected_section[4];
    CONTACT_SECTION_VECTOR edge_normals[4];
    sint32 edge_distances[4];
    VEC3 lateral_translation;
    VEC3 vertical_translation;
    uint32 *section_faces[2];
    uint32 *reference_face;
    uint32 *test_face;
    const CONTACT_SECTION_VECTOR *reference_vertices;
    const CONTACT_SECTION_VECTOR *test_vertices;
    RIDER_ACTOR *reference_rider = NULL;
    RIDER_ACTOR *test_rider = NULL;
    CONTACT_SECTION_VECTOR contact_point = {131, 131};
    uint32 half_width;
    uint32 height;
    uint32 selected_vertex = 0;
    uint32 selected_edge = 0;
    sint32 lateral_response;
    sint32 vertical_response;
    uint32 orientation;
    uint32 pass;
    uint32 vertex;
    uint32 edge;
    uint32 axis;
    int found = 0;
    const sint32 *corner;
    FUNCTION_MARKER(0x800AA474, "RASHCDG.BIN");
    if (paired_mask & 2)
        other = other->motion.paired_rider;
    else if (paired_mask & 1)
        actor = actor->motion.paired_rider;
    orientation = lateral_offset < 1;
    if ((sint32)heading_delta >= 2049)
        orientation ^= 1;
    if (forward_offset > 0 && orientation == 1 || forward_offset <= 0 && orientation == 0)
    {
        section_riders[0] = actor;
        section_riders[1] = other;
        section_faces[0] = actor_face;
        section_faces[1] = other_face;
    }
    else
    {
        section_riders[0] = other;
        section_riders[1] = actor;
        section_faces[0] = other_face;
        section_faces[1] = actor_face;
    }
    half_width = section_riders[0]->motion.spatial.collision.half_width;
    height = section_riders[0]->motion.spatial.collision.height;
    local_section[0] = (CONTACT_SECTION_VECTOR){(0 - half_width), 0};
    local_section[1] = (CONTACT_SECTION_VECTOR){half_width, 0};
    local_section[2] = (CONTACT_SECTION_VECTOR){half_width, (0 - height)};
    local_section[3] = (CONTACT_SECTION_VECTOR){(0 - half_width), (0 - height)};
    for (vertex = 0; vertex < 4; ++vertex)
    {
        static const uint32 corners[2][4] = {
            {3, 2, 6, 7},
            {0, 1, 5, 4},
        };
        corner = section_riders[1]->motion.spatial.geometry.vertices[corners[orientation][vertex]].values;
        projected_section[vertex].lateral = vector3_dot_offset(corner, section_riders[0]->motion.spatial.world_basis.values, section_riders[0]->motion.spatial.position.values);
        projected_section[vertex].vertical = vector3_dot_offset(corner, section_riders[0]->motion.spatial.world_basis.values + 3, section_riders[0]->motion.spatial.position.values);
    }

    for (pass = 0; pass < 2; ++pass)
    {
        uint32 inside_vertex_mask = 0;
        int rotated_edges = 0;
        if (!pass)
        {
            reference_rider = section_riders[0];
            test_rider = section_riders[1];
            reference_vertices = local_section;
            test_vertices = projected_section;
            reference_face = section_faces[0];
            test_face = section_faces[1];
            edge_normals[0] = (CONTACT_SECTION_VECTOR){0x10000, 0};
            edge_normals[1] = (CONTACT_SECTION_VECTOR){0, -0x10000};
            edge_normals[2] = (CONTACT_SECTION_VECTOR){-0x10000, 0};
            edge_normals[3] = (CONTACT_SECTION_VECTOR){0, 0x10000};
        }
        else
        {
            CONTACT_SECTION_VECTOR previous_vertex = projected_section[3];
            reference_rider = section_riders[1];
            test_rider = section_riders[0];
            reference_vertices = projected_section;
            test_vertices = local_section;
            reference_face = section_faces[1];
            test_face = section_faces[0];
            for (edge = 0; edge < 4; ++edge)
            {
                edge_normals[edge].lateral = projected_section[edge].vertical - (uint32)previous_vertex.vertical;
                edge_normals[edge].vertical = previous_vertex.lateral - (uint32)projected_section[edge].lateral;
                uint32 length_sq = (uint32)fixed_mul(edge_normals[edge].lateral, edge_normals[edge].lateral);
                length_sq += (uint32)fixed_mul(edge_normals[edge].vertical, edge_normals[edge].vertical);
                if ((sint32)length_sq < 17)
                {
                    *other_face = 0;
                    *actor_face = 0;
                    return 0;
                }
                sint32 edge_length = fixed_sqrt12(length_sq) << 2;
                uint32 length_mag = edge_length < 0 ? (0 - ((uint32)edge_length)) : (uint32)edge_length;
                uint32 normalization_divisor = ((sint32)length_mag >> 1) + ((sint32)(length_mag - 2) >> 31);
                uint32 reciprocal = normalization_divisor ? 0x80000000 / normalization_divisor : UINT32_MAX;
                if (edge_length < 0)
                    reciprocal = 0 - reciprocal;
                edge_normals[edge].lateral = (uint32)fixed_mul(reciprocal, edge_normals[edge].lateral);
                edge_normals[edge].vertical = (uint32)fixed_mul(reciprocal, edge_normals[edge].vertical);
                previous_vertex = projected_section[edge];
            }

            rotated_edges = edge_normals[0].lateral < 1024;
        }
        for (vertex = 0; vertex < 4; ++vertex)
        {
            for (edge = 0; edge < 4; ++edge)
            {
                edge_distances[edge] = section_plane_distance(&test_vertices[vertex], &reference_vertices[edge], &edge_normals[edge]);
                if ((sint32)((uint32)edge_distances[edge] + 1024) < 0)
                    break;
            }

            if (edge == 4)
            {
                inside_vertex_mask = 1u << vertex;
                break;
            }
        }

        if (inside_vertex_mask)
        {
            CONTACT_SECTION_VECTOR shifted_point;
            uint32 face_code;
            int on_positive_side = (sint32)vector3_dot_offset(test_rider->motion.spatial.previous_position.values, reference_rider->motion.spatial.collision.basis.values, reference_rider->motion.spatial.previous_position.values) >= 0;
            if (on_positive_side)
            {
                selected_vertex = inside_vertex_mask & 1 ? 0 : 3;
                face_code = rotated_edges ? (edge_normals[0].vertical < 0 ? 4 : 5) : 2;
                shifted_point.lateral = (uint32)test_vertices[selected_vertex].lateral + 0x80000;
            }
            else
            {
                selected_vertex = inside_vertex_mask & 2 ? 1 : 2;
                face_code = rotated_edges ? (edge_normals[0].vertical < 0 ? 5 : 4) : 0;
                shifted_point.lateral = (uint32)test_vertices[selected_vertex].lateral - 0x80000;
            }
            shifted_point.vertical = test_vertices[selected_vertex].vertical;
            /* Decode face codes before indexing four edges */
            selected_edge = face_code == 4 ? 1 : face_code == 5 ? 3 : face_code;
            sint32 shifted_distance = section_plane_distance(&shifted_point, &reference_vertices[selected_edge], &edge_normals[selected_edge]);
            sint32 plane_distance_delta = edge_distances[selected_edge] - (uint32)shifted_distance;
            if (plane_distance_delta < 131 && shifted_distance < 131)
                found = 1;
            else
            {
                sint32 intersection_weight = contact_ratio(0 - ((uint32)shifted_distance), plane_distance_delta);
                if (intersection_weight >= -15)
                {
                    contact_point.lateral = (uint32)fixed_mul(0x10000u - intersection_weight, shifted_point.lateral);
                    contact_point.lateral += (uint32)fixed_mul(intersection_weight, test_vertices[selected_vertex].lateral);
                    contact_point.vertical = (uint32)fixed_mul(0x10000u - intersection_weight, shifted_point.vertical);
                    contact_point.vertical += (uint32)fixed_mul(intersection_weight, test_vertices[selected_vertex].vertical);
                    found = 1;
                }
            }
        }
        if (found)
            break;
    }

    if (!found)
    {
        *other_face = 0;
        *actor_face = 0;
        return 0;
    }
    *test_face = selected_vertex | 0x100;
    *reference_face = (selected_edge == 1 ? 4 : selected_edge == 3 ? 5 : selected_edge) | 0x200;
    if (selected_edge == 0 || selected_edge == 2)
        *test_face = selected_edge ^ 2 | 0x200;
    lateral_response = scale_section_separation(contact_point.lateral - (uint32)test_vertices[selected_vertex].lateral);
    vertical_response = scale_section_separation(contact_point.vertical - (uint32)test_vertices[selected_vertex].vertical);
    vector3_scale_short(lateral_response, section_riders[0]->motion.spatial.world_basis.values, lateral_translation.values);
    vector3_scale_short(vertical_response, section_riders[0]->motion.spatial.world_basis.values + 3, vertical_translation.values);
    for (axis = 0; axis < 3; ++axis)
    {
        translation[axis] = lateral_translation.values[axis] + vertical_translation.values[axis];
    }

    return test_rider;
}

static uint32 rider_apply_surface_response(RIDER_ACTOR *rider, const ACTOR_SPATIAL *surface_spatial, const ACTOR_DESCRIPTOR *surface_descriptor, uint32 actor_face, uint32 surface_face, sint32 translation[3])
{
    XASSERT(surface_spatial);

    XASSERT(surface_descriptor);

    sint16 normal[3] = {0, 0, 0};
    uint32 mode = 6;
    uint32 options = 0;
    sint32 dot;
    FUNCTION_MARKER(0x800AF224, "RASHCDG.BIN");
    XASSERT(rider);

    if (actor_face)
    {
        if (actor_face & 0x100)
        {
            collision_box_face_basis(surface_spatial->geometry.vertices, surface_spatial->world_basis.values, surface_face & 255, normal, NULL);
            dot = vector3_dot(rider->motion.spatial.direction.values, normal);
            mode = (dot < -56754) ? 3 : ((dot > 56754) ? 1 : (2 * (actor_face & 1) ^ actor_face & 2));
        }
        else
        {
            mode = actor_face & 255;
            if (surface_face & 0x200)
                collision_box_face_basis(surface_spatial->geometry.vertices, surface_spatial->world_basis.values, surface_face & 255, normal, NULL);
            else
            {
                collision_box_face_basis(rider->motion.spatial.geometry.vertices, rider->motion.spatial.collision.basis.values, mode, normal, NULL);
                normal[0] = (uint16)-normal[0];
                normal[1] = (uint16)-normal[1];
                normal[2] = (uint16)-normal[2];
            }
        }
        options = 1;
    }
    else if (!(rider->motion.state_flags & 0x8000) || !rider_support_is_actor(&rider->pose.contact_ref, surface_descriptor))
        return actor_face;
    if (((sint32)surface_spatial->collision.height) > ((sint32)(rider->motion.spatial.collision.height << 1)))
        options |= 4;
    return apply_surface_contact(rider, (RIDER_SUPPORT){.kind = RIDER_SUPPORT_ACTOR, .source.actor = {surface_descriptor, surface_spatial}}, normal, mode, options, translation);
}

uint32 rider_resolve_passing_contact(RIDER_ACTOR *rider, PASSING_ACTOR_STATE *obstacle, uint32 actor_face, uint32 other_face, sint32 translation[3])
{
    uint32 mode = 6;
    uint32 alignment;
    uint32 magnitude;
    uint32 sign;
    uint32 axis;
    uint32 sound;
    uint32 aligned_relative_speed;
    uint32 lateral_dot;
    uint32 longitudinal_dot;
    uint32 trail_allowed;
    sint16 normal[3];
    uint32 delta[3];
    sint32 dot;
    sint32 damage;
    uint32 cosine;
    FUNCTION_MARKER(0x800AC958, "RASHCDG.BIN");
    XASSERT(obstacle);

    XASSERT(rider);

    /* Initialize the plane normal missing from the original non-box branch */
    for (axis = 0; axis < 3; ++axis)
    {
        normal[axis] = rider->motion.spatial.collision.basis.values[axis];
    }

    if (rider_apply_surface_response(rider, &obstacle->spatial, &obstacle->descriptor, actor_face, other_face, translation))
    {
        if (other_face & 0x200)
        {
            collision_box_face_basis(obstacle->spatial.geometry.vertices, obstacle->spatial.world_basis.values, other_face & 255, normal, NULL);
            dot = vector3_dot(rider->motion.spatial.direction.values, normal);
            mode = (dot > 56754) ? 1 : ((dot < -56754) ? 3 : (2 * (((sint16)rider->motion.spatial.direction.x) * ((sint16)normal[2]) >= ((sint16)rider->motion.spatial.direction.z) * ((sint16)normal[0]))));
        }
        else
            mode = 2 * (((sint32)vector3_dot_offset_xz(obstacle->spatial.position.values, rider->motion.spatial.collision.basis.values, rider->motion.spatial.collision.origin.values)) > 0);
        if (mode & 5)
        {
            alignment = (uint32)fixed_mul(rider->motion.spatial.collision.heading_cosine, obstacle->spatial.collision.heading_cosine);
            alignment += (uint32)fixed_mul(rider->motion.spatial.collision.heading_sine, obstacle->spatial.collision.heading_sine);
        }
        else
        {
            alignment = 0 - ((uint32)fixed_mul(rider->motion.spatial.collision.heading_cosine, normal[2] * 16));
            alignment -= (uint32)fixed_mul(rider->motion.spatial.collision.heading_sine, normal[0] * 16);
        }
        aligned_relative_speed = (uint32)fixed_mul(alignment, rider->motion.spatial.speed - (uint32)obstacle->spatial.speed);
        sign = ((sint32)aligned_relative_speed) >> 31;
        magnitude = aligned_relative_speed + sign ^ sign;
        damage = rider_apply_collision_damage(rider, magnitude, 327680, 0x10000, mode);
        if (rider->motion.spatial.speed > 65918 || obstacle->spatial.speed > 65918)
        {
            sound = 48;
            if (damage < 3 && !(rider->motion.state_flags & 0x8000))
                sound = (damage < 2) ? ((((uint32)runtime_frame_sample() & 255) >> 6) + 50) : 18;
            race_audio_play_positioned_sound(obstacle->spatial.position.x, obstacle->spatial.position.z, sound, 0);
            if (rider->motion.descriptor.state.tag < cur_session->player_count && rider_body_require(rider->motion.body)->mode < 2 && !session_state.race_control.demo_mode)
            {
                uint32 feedback_speed = (rider->motion.mode_flags & 0x20D) ? (uint32)rider->motion.spatial.speed : magnitude;
                rider_collision_feedback(rider, NULL, feedback_speed, 1464860, 1);
            }
        }
        if (rider->motion.mode_flags & 0x20E && (!(other_face & 0x200) || (other_face & 255) == 1 || (other_face & 255) == 3))
        {
            obstacle->spatial.motion_response.state.parameter = 0;
            if (rider->motion.mode_flags & 2 && (other_face & 255) == 1)
            {
                sint32 obstacle_speed = obstacle->spatial.speed - magnitude;
                obstacle->spatial.speed = obstacle_speed;
                if (obstacle_speed < 0)
                    obstacle_speed = 0;
                obstacle->spatial.speed = obstacle_speed;
            }
            else
            {
                obstacle->spatial.speed = 0;
                obstacle->control.state.behavior_flags = (uint8)(obstacle->control.state.behavior_flags | 16);
            }
        }
    }
    if ((rider->motion.state_flags & 0x28000) == 0x8000)
    {
        if (!rider->controls.pitch_angle && rider->dynamics.body_offset)
        {
            if (rider->motion.state_flags & 0x40000)
            {
                if (rider->motion.spatial.motion_response.state.accumulator)
                {
                    lateral_dot = vector3_dot(rider->motion.spatial.direction.values, obstacle->spatial.world_basis.values);
                    longitudinal_dot = vector3_dot(rider->motion.spatial.direction.values, (obstacle->spatial.world_basis.values + 6));
                    rider->dynamics.yaw_angle = fixed_atan2_angle(lateral_dot, longitudinal_dot);
                }
                else
                {
                    sint32 yaw_idx = rider->dynamics.yaw_angle & 4095;
                    cosine = ((sint16)rcos(yaw_idx)) * 16;
                    vector3_combine_short((obstacle->spatial.world_basis.values + 6), obstacle->spatial.world_basis.values, (rider->motion.spatial.collision.basis.values + 6), cosine, ((sint16)rsin(yaw_idx)) * 16);
                    xport_gte_write_control(0, rider->motion.spatial.collision.basis.values[3]);
                    xport_gte_write_control(2, rider->motion.spatial.collision.basis.values[4]);
                    xport_gte_write_control(4, rider->motion.spatial.collision.basis.values[5]);
                    for (axis = 0; axis < 3; ++axis)
                    {
                        xport_gte_write_data(9 + axis, rider->motion.spatial.collision.basis.values[6 + axis]);
                    }

                    xport_gte_execute(0x178000C);
                    for (axis = 0; axis < 3; ++axis)
                    {
                        rider->motion.spatial.collision.basis.values[axis] = (uint16)xport_gte_read_data(9 + axis);
                    }

                    vector3_normalize(rider->motion.spatial.collision.basis.values);
                }
            }
            else
            {
                dot = vector3_dot(obstacle->spatial.direction.values, rider->motion.spatial.direction.values);
                sint32 relative_rider_speed = rider->motion.speed - ((uint32)fixed_mul(obstacle->spatial.speed, dot));
                rider->motion.speed = relative_rider_speed;
                if (relative_rider_speed < 146486)
                    relative_rider_speed = 146486;
                rider->motion.speed = relative_rider_speed;
                rider->motion.spatial.speed = relative_rider_speed;
                delta[0] = rider->motion.spatial.collision.origin.x - obstacle->spatial.position.x;
                delta[1] = rider->motion.spatial.collision.origin.y - obstacle->spatial.position.y;
                delta[2] = rider->motion.spatial.collision.origin.z - obstacle->spatial.position.z;

                for (uint32 projection_axis = 0; projection_axis < 2; ++projection_axis)
                {
                    uint32 projection = 0;
                    for (axis = 0; axis < 3; ++axis)
                    {
                        projection += (uint32)(((uint64)(((sint64)((sint32)delta[axis])) * (obstacle->spatial.world_basis.values[6 * projection_axis + axis] * 16))) >> 16);
                    }

                    rider->dynamics.contact_projection[4 * projection_axis / 4] = projection;
                }

                lateral_dot = vector3_dot(rider->motion.spatial.direction.values, obstacle->spatial.world_basis.values);
                longitudinal_dot = vector3_dot(rider->motion.spatial.direction.values, (obstacle->spatial.world_basis.values + 6));
                rider->dynamics.yaw_angle = fixed_atan2_angle(lateral_dot, longitudinal_dot);
                rider->motion.state_flags |= 0x40000;
            }
        }
        else if (rider->motion.state_flags & 0x40000)
        {
            dot = vector3_dot(obstacle->spatial.direction.values, rider->motion.spatial.direction.values);
            sint32 restored_rider_speed = rider->motion.speed + ((uint32)fixed_mul(obstacle->spatial.speed, dot));
            rider->motion.speed = restored_rider_speed;
            if (restored_rider_speed < 146486)
                restored_rider_speed = 146486;
            rider->motion.speed = restored_rider_speed;
            rider->motion.spatial.speed = restored_rider_speed;
            vector3_scale_short(restored_rider_speed, rider->motion.spatial.direction.values, rider->motion.spatial.movement.values);
            rider->motion.state_flags &= 0xFFFBFFFF;
        }
    }
    trail_allowed = (rider->motion.model.flags >> 25 & 3) < 2;
    if (!trail_allowed)
        return trail_allowed;
    if (!mode)
        return effect_spawn_trail(rider, 4);
    if (mode == 2)
        return effect_spawn_trail(rider, 3);
    return 2;
}

uint32 rider_resolve_surface_impact(RIDER_ACTOR *rider, const ACTOR_SPATIAL *surface_spatial, const ACTOR_DESCRIPTOR *surface_descriptor, uint32 actor_face, uint32 surface_face, sint32 translation[3], sint16 normal[3])
{
    XASSERT(surface_spatial);

    uint32 surface_response_applied;
    uint32 impact_speed;
    sint32 mode;
    sint32 sign;
    sint32 dot;
    FUNCTION_MARKER(0x800B11B4, "RASHCDG.BIN");
    XASSERT(rider);

    surface_response_applied = rider_apply_surface_response(rider, surface_spatial, surface_descriptor, actor_face, surface_face, translation);
    if (!surface_response_applied)
        return surface_response_applied;
    dot = vector3_dot(rider->motion.spatial.direction.values, normal);
    if (dot > 56754)
        mode = 1;
    else if (dot < -56754)
        mode = 3;
    else
        mode = 2 * (rider->motion.spatial.direction.x * normal[2] >= rider->motion.spatial.direction.z * normal[0]);
    impact_speed = (uint32)fixed_mul(0 - ((uint32)dot), rider->motion.spatial.speed);
    sign = ((sint32)impact_speed) >> 31;
    return rider_apply_collision_damage(rider, impact_speed + sign ^ sign, surface_spatial->mass, rider->motion.spatial.mass, mode);
}

void rider_resolve_box_surface_contact(RIDER_ACTOR *rider, const ACTOR_SPATIAL *surface_spatial, const ACTOR_DESCRIPTOR *surface_descriptor)
{
    XASSERT(rider);

    XASSERT(surface_spatial && surface_descriptor);

    uint32 forced = 0;
    RIDER_ACTOR *linked;
    uint32 excluded;
    uint32 face;
    uint32 depth = 0;
    uint32 vertex;
    uint32 contact;
    uint32 follow;
    VEC3 translation;
    uint32 axis;
    uint32 count;
    uint32 merged_count;
    COLLISION_CONTACT *entry;
    sint16 normal[3];
    sint32 ratio = 0;
    sint32 approach;
    sint32 projected;
    FUNCTION_MARKER(0x800B0D8C, "RASHCDG.BIN");
    if (surface_descriptor->state.tag >> 5 == 6 && ((sint32)surface_spatial->collision.height) > 0x20000 && surface_descriptor->state.geometry_kind != 1)
        collision_register_surface(&rider->motion.spatial, rider->motion.model.view_distance, surface_descriptor);
    if (rider_support_is_actor(&rider->pose.contact_ref, surface_descriptor))
        forced = ((uint8)(rider->motion.state_flags >> 8)) >> 7;
    if (rider_support_is_actor(&rider->pose.ground_ref, surface_descriptor) && !forced)
        return;
    rider_update_displacement_motion(rider);
    excluded = (rider->motion.mode_flags & 0x600) ? 16 : 48;
    for (;;)
    {
        XASSERT(rider);

        vertex = collision_find_box_vertex(rider->motion.spatial.geometry.vertices, surface_spatial->world_basis.values, surface_spatial->geometry.vertices, excluded, &face, &depth);
        contact = (vertex == 8) ? 0 : (vertex | 0x100);
        linked = rider->motion.paired_rider;
        follow = linked && rider->list_node.next && !forced && (vertex == 8 || (vertex & 1) != (vertex & 2) >> 1);
        if (contact)
        {
            collision_box_face_basis(surface_spatial->geometry.vertices, surface_spatial->world_basis.values, face, normal, NULL);
            vector3_scale_short(depth + 0x2000, normal, translation.values);
            if (rider->motion.descriptor.state.tag < cur_session->player_count && rider->motion.spatial.speed >= 132)
            {
                approach = 0 - vector3_dot(normal, rider->motion.spatial.direction.values);
                if (approach > 0)
                {
                    projected = (sint32)fixed_mul(approach, rider->motion.spatial.speed);
                    if (projected >= 132 && ((sint32)depth) < projected)
                    {
                        if (((sint32)depth) > 0)
                            ratio = fixed_unsigned_ratio(depth, projected);
                        else
                            ratio = 0 - fixed_unsigned_ratio(0 - depth, projected);
                    }
                    if (ratio >= ((sint32)collision_state.time_step))
                        ratio = collision_state.time_step;
                    rider->motion.impact_state = ((((uint32)ratio) < rider->motion.impact_state) ? rider->motion.impact_state : ((uint32)ratio));
                }
            }
        }
        if (forced)
        {
            translation.x = 0;
            normal[0] = 0;
            translation.y = 0;
            normal[1] = 0;
            translation.z = 0;
            normal[2] = 0;
        }
        if (contact || forced)
        {
            if (!forced && (((uint16)rider->motion.spatial.participation_flags.word) & 4 || rider->motion.paired_rider) && ((sint32)collision_state.contact_count) < 8)
            {
                count = collision_state.contact_count;
                XASSERT(count < 8);
                linked = rider->motion.paired_rider;
                /* Keep the primary actor when the original redirect has no link */
                if (!rider->list_node.next && linked)
                {
                    follow = 2;
                    rider = linked;
                }
                entry = collision_state.contacts + count;
                entry->actor_id = rider->motion.descriptor.state.tag;
                entry->other_id = surface_descriptor->state.tag;
                for (axis = 0; axis < 3; ++axis)
                {
                    entry->normal[axis] = normal[axis];
                }

                entry->translation.x = translation.x;
                entry->translation.y = translation.y;
                entry->faces = contact | (face | 0x200) << 16;
                entry->depth = depth;
                entry->translation.z = translation.z;
                if (follow == 2)
                {
                    merged_count = collision_merge_contact(entry);
                    collision_state.contact_count += merged_count;
                }
                else
                    collision_state.contact_count = count + 1;
            }
            else
            {
                follow = 0;
                rider_resolve_surface_impact(rider, surface_spatial, surface_descriptor, contact, face | 0x200, translation.values, normal);
            }
        }
        if (follow != 1)
            return;
        rider = rider->motion.paired_rider;
    }
}

uint32 actor_resolve_airborne_contact(RIDER_BODY_STATE *body, AMBIENT_ACTOR_STATE *ambient)
{
    sint16 normal[3];
    uint16 direction[3];
    uint32 depth;
    VEC3 translation;
    uint32 tag;
    RIDER_BODY_STATE *contact_body;
    uint32 response_count;
    uint32 player_contact_flags;
    uint32 material_only;
    sint32 sign;
    ANIMATION_INSTANCE *animation;
    uint32 event;
    uint32 axis;
    uint32 projection;
    CAMERA *entity;
    uint32 last;
    sint32 dot;
    FUNCTION_MARKER(0x800B208C, "RASHCDG.BIN");
    XASSERT((body != NULL) != (ambient != NULL));

    ACTOR_SPATIAL *spatial = body ? (&body->spatial) : (&ambient->spatial);
    const ACTOR_DESCRIPTOR *descriptor = body ? (&body->descriptor) : (&ambient->descriptor);
    uint32 *flags_owner = body ? (&body->flags) : (&ambient->flags);
    const uint32 *action_selection = body ? (&body->action_selection) : (&ambient->action_selection);
    ANIMATION_INSTANCE *const *animation_reference = body ? (&body->animation_instance) : (&ambient->animation_instance);
    for (axis = 0; axis < 3; ++axis)
    {
        normal[axis] = (uint16)-spatial->collision.basis.values[3 + axis];
    }

    if (actor_find_penetrating_vertex(spatial->geometry.vertices, normal, spatial->collision.origin.values, &depth, NULL) >= 8)
        return 0;
    tag = descriptor->state.tag;
    contact_body = (tag >> 5 == 1) ? body : (NULL);
    XASSERT(((tag >> 5) != 1) || contact_body);

    if (tag >> 5 == 1 && ((sint32)(tag & 31)) < ((sint32)cur_session->player_count) || tag >> 5 == 1 && contact_body->action_flags & 32)
        effect_spawn_burst(body ? &body->model : &ambient->model, 3, 300, 1);
    material_only = ((sint8)spatial->collision.material) == 4 || (*flags_owner) & 0x04000000;
    if (material_only)
    {
        sign = ((sint32)depth) >> 31;
        if (((sint32)(depth + sign ^ sign)) > 327680)
        {
            spatial->movement.z = 0;
            spatial->movement.y = 0;
            spatial->movement.x = 0;
            *flags_owner = ((*flags_owner) | 0x04000000) & 0xBFFFFFFF;
        }
        player_contact_flags = 0;
        if ((uint32)descriptor->state.tag >> 5 == 1 && (descriptor->state.tag & 31) < ((sint32)cur_session->player_count))
        {
            player_contact_flags = (*flags_owner) | 0x80000;
            *flags_owner = player_contact_flags;
        }
        goto finish;
    }
    vector3_scale_short(depth, normal, translation.values);
    actor_translate_bounds(body ? &body->model : &ambient->model, NULL, translation.values, 1);
    if (normal[1] >= -2632)
    {
        if (actor_resolve_normal_contact(spatial, descriptor, normal, 0x80000) == 2 && ((uint16)(*action_selection)) != 43)
            actor_play_action(43, body ? &body->model : &ambient->model, 3);
        goto sound;
    }
    if (((sint8)spatial->collision.response) <= 0 && spatial->speed > 439457)
    {
        actor_resolve_normal_contact(spatial, descriptor, normal, 0);
        goto sound;
    }
    projection = 0;
    for (axis = 0; axis < 3; ++axis)
    {
        projection += (uint32)((((sint64)(spatial->collision.origin.values[axis] - spatial->position.values[axis])) * (16 * spatial->collision.basis.values[3 + axis])) >> 16);
    }

    spatial->collision.origin.y = projection;
    if (((sint32)projection) < 0)
        projection = 0;
    spatial->collision.origin.y = projection;
    tag = descriptor->state.tag;
    if (tag >> 5 == 1 && ((sint32)(tag & 31)) < ((sint32)cur_session->player_count) && !(spatial->surface_contact.state.flags & 1) && road_blend_next_normal(spatial->route.state.progress, spatial->route.state.lateral, &spatial->route, (spatial->world_basis.values + 3)) == 1)
    {
        spatial->world_basis.values[3] = (uint16)-spatial->world_basis.values[3];
        spatial->world_basis.values[5] = (uint16)-spatial->world_basis.values[5];
        spatial->world_basis.values[4] = (uint16)-spatial->world_basis.values[4];
    }
    actor_rebuild_collision_basis(spatial);
    dot = vector3_dot((spatial->collision.basis.values + 6), spatial->direction.values);
    for (axis = 0; axis < 3; ++axis)
    {
        direction[axis] = spatial->collision.basis.values[6 + axis];
    }

    spatial->direction.x = direction[0];
    spatial->direction.y = direction[1];
    spatial->direction.z = direction[2];

    if (dot < 0)
    {
        spatial->direction.x = (uint16)-direction[0];
        spatial->direction.y = (uint16)-direction[1];
        spatial->direction.z = (uint16)-direction[2];
    }

    event = (uint16)(*action_selection);
    if (event == 46)
    {
        uint32 random = random_next() % 3;
        event = (random == 0) ? 53 : ((random == 1) ? 52 : 54);
    }
    else if (event == 47)
        event = 58;
    else if (event == 43)
        event = 45;
    if (event == 48)
        (*animation_reference)->clock.period = 4;
    else if (event == 49)
    {
        (*animation_reference)->clock.period = 8;
        animation = *animation_reference;
        ANIMATION_COMMAND *command = animation->commands + animation->command_index;
        const ANIMATION_CLIP *sequence = animation_resource_clip(animation->resource, command->clip);
        last = ((sint16)(sequence->frame_count - 1));
        const ANIMATION_EVENT *extra = animation_event_lookup(49);
        animation_instance_play_range(animation, animation_action_at(49)->clip_idx, 0, ((sint16)((uint16)animation->clock.frame)), last, 0, extra);
        actor_publish_action(49, body ? &body->model : &ambient->model, 0);
    }
    else
        actor_play_action(event, body ? &body->model : &ambient->model, 2);
    if (contact_body)
        contact_body->recovery.response.time_left = 196608;
    else
        spatial->motion_response.state.accumulator = 196608;
    vector3_scale_short(spatial->speed, spatial->direction.values, spatial->movement.values);
    spatial->collision.response = (uint8)0;
    *flags_owner &= 0xBFFFFFFF;
    if ((uint32)descriptor->state.tag >> 5 == 1 && (descriptor->state.tag & 31) < ((sint32)cur_session->player_count))
    {
        XASSERT(contact_body && contact_body->rider);

        uint32 camera_index = contact_body->rider->motion.descriptor.state.tag;
        XASSERT(camera_index < CAMERA_COUNT);

        entity = &cameras[camera_index];
        entity->flags &= 0xFFFFFF7F;
    }
    goto feedback;
sound:
    race_audio_play_positioned_sound(spatial->position.x, spatial->position.z, 55, 0);

feedback:
    if (contact_body)
    {
        if (((uint32)descriptor->state.tag >> 5 == 1 && (descriptor->state.tag & 31) < ((sint32)cur_session->player_count) || (contact_body->action_flags & 0x60) == 32) && !session_state.race_control.demo_mode)
            rider_collision_feedback(contact_body->rider, contact_body, spatial->speed, 0x165A1C, 2);
    }

    response_count = spatial->collision.response + 1;
    spatial->collision.response = (uint8)response_count;
finish:
    if (contact_body)
    {
        uint32 camera_pending = (*flags_owner) & 0x80000;
        if (camera_pending)
        {
            XASSERT(contact_body && contact_body->rider);

            uint32 camera_index = contact_body->rider->motion.descriptor.state.tag;
            XASSERT(camera_index < CAMERA_COUNT);

            entity = &cameras[camera_index];
            uint32 play_ticks = entity->director.play_ticks;
            if (((sint32)play_ticks) < 0)
                entity->director.play_ticks = 0;
            return play_ticks;
        }
        return camera_pending;
    }

    return material_only ? player_contact_flags : response_count;
}

uint32 rider_resolve_vertical_contact(RIDER_ACTOR *rider)
{
    sint16 normal[3];
    uint32 depth;
    uint32 paired_depth;
    uint32 vertex;
    uint32 axis;
    uint32 camera_pending;
    sint32 sign;
    VEC3 translation;
    uint32 projection;
    sint32 speed;
    sint32 magnitude;
    RIDER_ACTOR *linked;
    sint32 response;
    uint32 side;
    uint32 forward;
    FUNCTION_MARKER(0x800B1978, "RASHCDG.BIN");
    for (axis = 0; axis < 3; ++axis)
    {
        normal[axis] = (uint16)-rider->motion.spatial.collision.basis.values[3 + axis];
    }
    vertex = actor_find_penetrating_vertex(rider->motion.spatial.geometry.vertices, normal, rider->motion.spatial.collision.origin.values, &depth, NULL);
    linked = rider->motion.paired_rider;
    if (linked && (vertex == 8 || (vertex & 1) != (vertex & 2) >> 1))
    {
        uint32 paired_vertex = actor_find_penetrating_vertex(linked->motion.spatial.geometry.vertices, normal, rider->motion.spatial.collision.origin.values, &paired_depth, NULL);
        if (paired_vertex < 8)
        {
            vertex = paired_vertex;
            depth = paired_depth;
        }
    }
    if (vertex >= 8 || rider->motion.mode_flags & 0x400 && !(((sint32)((uint32)rider->dynamics.roll_angle)) < (sint32)depth))
        return 0;
    if ((sint8)rider->motion.spatial.collision.material == 4 || rider->motion.state_flags & 0x100000)
    {
        sign = (sint32)depth >> 31;
        if ((sint32)(depth + sign ^ sign) > 327680)
        {
            rider->motion.spatial.movement.z = 0;
            rider->motion.spatial.movement.y = 0;
            rider->motion.spatial.movement.x = 0;
            rider->motion.state_flags |= 0x100000;
        }
        if (rider->motion.descriptor.state.tag < cur_session->player_count)
        {
            RIDER_BODY_STATE *body = rider->motion.body;
            rider_body_require(body);
            body->flags |= 0x80000;
        }
        goto finish;
    }
    rider->motion.state_flags &= 0xFFEFFFFF;
    vector3_scale_short(depth, normal, translation.values);
    actor_translate_bounds(&rider->motion.model, NULL, translation.values, 1);
    if (!(rider->motion.mode_flags & 0x02000000))
    {
        uint16 x = rider->motion.spatial.direction.x, y = rider->motion.spatial.direction.y, z = rider->motion.spatial.direction.z;
        rider->contact.cached_dir.x = x;
        rider->contact.cached_dir.y = y;
        rider->contact.cached_dir.z = z;
        rider->contact.cached_speed = rider->motion.spatial.speed;
        rider->motion.mode_flags |= 0x02000000;
    }
    if (rider->motion.state_flags & 0x8000)
        goto finish;
    if (rider->motion.mode_flags & 0x400)
        rider_apply_vertical_response(rider, &rider->contact.cached_speed);
    else if (rider->motion.mode_flags & 0x200)
    {
        if (((sint32)rider->dynamics.rolling_force) <= 32767 || rider->motion.mode_flags & 0x80000)
        {
            response = vector3_dot(rider->contact.cached_dir.values, normal);
            if (response < -58982)
                response = -58982;
            if (rider->motion.mode_flags & 0x200000)
            {
                rider->controls.pitch_angle = 0;
                rider->dynamics.heading_target = 0;
                rider->controls.pitch.motion.ticks = 0;
                rider->controls.pitch.motion.origin = 0;
                rider->controls.pitch.motion.accel = 0;
                rider->controls.pitch.motion.rate = 0;
                rider->dynamics.bank_rate = 0;
                projection = 0;
                for (axis = 0; axis < 3; ++axis)
                {
                    projection += (uint32)(((sint64)(rider->motion.spatial.position.values[axis] - rider->motion.spatial.collision.origin.values[axis]) * (16 * rider->motion.spatial.collision.basis.values[3 + axis])) >> 16);
                }
                rider->dynamics.body_offset = projection;
                if ((sint32)projection > 0)
                    projection = 0;
                rider->dynamics.body_offset = projection;
                for (axis = 0; axis < 3; ++axis)
                {
                    xport_gte_write_control(2 * axis, rider->motion.spatial.collision.basis.values[3 + axis]);
                }
                for (axis = 0; axis < 3; ++axis)
                {
                    xport_gte_write_data(9 + axis, rider->contact.cached_dir.values[2 * axis / 2]);
                }
                xport_gte_execute(0x178000C);
                for (axis = 0; axis < 3; ++axis)
                {
                    rider->pose.support_n[2 * axis / 2] = (uint16)xport_gte_read_data(9 + axis);
                }
                linked = rider->motion.paired_rider;
                rider->motion.spatial.motion_response.state.accumulator = 0;
                if (linked)
                    linked->motion.spatial.motion_response.state.accumulator = 0;
                side = vector3_dot((rider->motion.spatial.collision.basis.values + 6), &rider->pose.support_n[0]);
                forward = vector3_dot((rider->motion.spatial.collision.basis.values + 6), rider->motion.spatial.direction.values);
                rider->dynamics.heading_angle = (sint32)(25736 * fixed_atan2_angle(side, forward)) >> 8;
                rider->dynamics.steer_angle = (((sint32)((uint32)rider->dynamics.roll_angle)) > 0 ? 102943 : (uint32)-102943);
                rider->motion.mode_flags = rider->motion.mode_flags & 0xFFC7FDFF | 0x900;
            }
            else
            {
                if (!(rider->motion.mode_flags & 0x80000))
                {
                    rider->motion.mode_flags &= 0xFFCFFFFF;
                    if ((sint32)vector3_dot(rider->pose.basis.forward.values, (rider->motion.spatial.collision.basis.values + 3)) < 0)
                        rider->motion.mode_flags |= 0x100000;
                    sign = (sint32)(uint32)rider->motion.spatial.motion_response.state.accumulator >> 31;
                    magnitude = (sint32)(rider->motion.spatial.motion_response.state.accumulator + (uint32)sign ^ sign) / 4;
                    rider->dynamics.bank_rate = magnitude;
                    if (magnitude < 131072)
                        magnitude = 131072;
                    rider->dynamics.bank_rate = magnitude;
                    if ((sint32)(((uint32)rider->dynamics.yaw_angle) ^ rider->motion.spatial.motion_response.state.accumulator) >= 0)
                        rider->dynamics.bank_rate = 0 - (uint32)magnitude;
                    speed = rider->motion.spatial.motion_response.state.accumulator;
                    if (speed <= 0)
                    {
                        if (speed > -327680)
                            speed = -327680;
                    }
                    else if (speed < 327680)
                        speed = 327680;
                    rider->motion.spatial.motion_response.state.accumulator = speed;
                    rider->motion.mode_flags |= 0x80000;
                }
                response /= 2;
            }
            vector3_add_scaled_short(rider->contact.cached_dir.values, normal, 0 - (uint32)response, rider->motion.spatial.movement.values);
            rider->contact.cached_dir.x = (uint16)((uint32)rider->motion.spatial.movement.x >> 4);
            rider->contact.cached_dir.y = (uint16)((uint32)rider->motion.spatial.movement.y >> 4);
            rider->contact.cached_dir.z = (uint16)((uint32)rider->motion.spatial.movement.z >> 4);
            vector3_normalize(rider->contact.cached_dir.values);
            vector3_scale_short(rider->contact.cached_speed, rider->contact.cached_dir.values, rider->motion.spatial.movement.values);
        }
        else
        {
            sint32 contact;
            race_audio_play_positioned_sound(rider->motion.spatial.position.x, rider->motion.spatial.position.z, 17, 0);
            contact = collision_reflect_motion(normal, rider->contact.cached_dir.values, &rider->contact.cached_speed, rider->motion.spatial.movement.values, 3, rider->contact.cached_speed > 585943 ? 585944 : 0, 0);
            if (contact >= 0 && ((sint32)rider->dynamics.rolling_force) <= 131071)
                rider_begin_control_recovery(rider);
            rider->dynamics.rolling_force = 0;
        }
    }
    rider_update_contact_motion(rider);
    rider->pose.contact_ref = (RIDER_SUPPORT){0};
    rider->pose.ground_ref = (RIDER_SUPPORT){0};
finish:
    camera_pending = rider_body_require(rider->motion.body)->flags & 0x80000;
    if (camera_pending)
    {
        uint32 camera_idx = rider->motion.descriptor.state.tag;
        XASSERT(camera_idx < CAMERA_COUNT);

        CAMERA *camera = &cameras[camera_idx];
        uint32 play_ticks = camera->director.play_ticks;
        if ((sint32)play_ticks < 0)
            camera->director.play_ticks = 0;
        return play_ticks;
    }
    return camera_pending;
}

uint32 rider_resolve_surface_plane_contact(RIDER_ACTOR *rider, const ACTOR_SPATIAL *contact_spatial, const ACTOR_DESCRIPTOR *contact_descriptor, sint16 normal[3], uint32 mode, uint32 force, sint32 translation[3])
{
    uint32 longitudinal = (mode & 5) == 1;
    VEC3 point;
    uint32 extent;
    uint32 previous_contact = 0;
    uint32 contact_applied;
    sint32 speed;
    sint32 ratio;
    FUNCTION_MARKER(0x800AF0A0, "RASHCDG.BIN");
    XASSERT(rider);

    extent = rider->motion.spatial.collision.half_width;
    if (longitudinal)
        extent += rider->motion.spatial.collision.half_length - rider->motion.spatial.collision.half_width;
    if (mode < 2)
        extent = 0 - extent;
    vector3_add_scaled(rider->motion.spatial.position.values, rider->motion.spatial.world_basis.values + (longitudinal ? 6 : 0), extent, point.values);
    XASSERT(contact_descriptor && contact_spatial);

    if (rider_support_is_actor(&rider->pose.contact_ref, contact_descriptor))
        previous_contact = ((uint8)(rider->motion.state_flags >> 8)) >> 7;
    speed = rider->motion.spatial.speed;
    contact_applied = apply_surface_contact(rider, (RIDER_SUPPORT){.kind = RIDER_SUPPORT_ACTOR, .source.actor = {contact_descriptor, contact_spatial}}, normal, mode, force ? 1 : 3, translation);
    if (contact_applied)
    {
        uint32 keep_speed = 0;
        if (!previous_contact && rider->motion.state_flags & 0x8000)
            keep_speed = rider_support_is_actor(&rider->pose.contact_ref, contact_descriptor);
        ratio = (contact_descriptor->state.tag >> 5 == 6) ? 196608 : 32768;
        return rider_apply_collision_damage(rider, (longitudinal || keep_speed) ? speed : (speed >> 2), ratio, 65536, mode);
    }
    return contact_applied;
}

/* The IDA 800A77B8 chunk continues with v0 from the preceding queue load */
void rider_resolve_dynamic_actor_contact(RIDER_ACTOR *primary, RIDER_BODY_STATE *other_body, AMBIENT_ACTOR_STATE *other_ambient)
{
    XASSERT(primary);

    XASSERT((other_body != NULL) != (other_ambient != NULL));

    MODEL_BINDING *other_model = other_body ? &other_body->model : &other_ambient->model;
    ACTOR_SPATIAL *other_spatial = other_body ? (&other_body->spatial) : (&other_ambient->spatial);
    const ACTOR_DESCRIPTOR *other_descriptor = other_body ? (&other_body->descriptor) : (&other_ambient->descriptor);
    uint32 force = 0;
    uint32 power = 0;
    RIDER_BODY_STATE *opponent_body = NULL;
    uint32 same_rider = 0;
    uint32 tag;
    const ACTOR_DESCRIPTOR *owner;
    uint32 actor_face = 0;
    uint32 other_face = 0;
    VEC3 translation = {.values = {0}};
    VEC3 delta;
    VEC3 velocity;
    sint16 normal[3];
    uint32 axis;
    uint32 flags;
    uint32 contact;
    uint32 selected;
    sint32 minimum;
    uint32 old_extent;
    uint32 extent;
    uint32 projection;
    uint32 sign;
    uint32 angle;
    uint32 adjusted;
    uint32 relative;
    uint32 quotient;
    uint32 difference;
    sint32 severity;
    uint32 alignment;
    MODEL_BINDING *target;
    sint32 index;
    FUNCTION_MARKER(0x800AD04C, "RASHCDG.BIN");
    if (rider_support_is_actor(&primary->pose.contact_ref, other_descriptor))
        force = ((uint8)(primary->motion.state_flags >> 8)) >> 7;
    tag = other_descriptor->state.tag;
    if (tag >> 5 == 1 && (actor_pool_state[1].allocation.reservation || tag & 31))
    {
        uint32 body_index = tag & 31;
        XASSERT(body_index < RIDER_ACTOR_LIMIT);

        opponent_body = &rider_body_states[body_index];
    }
    if (opponent_body)
    {
        const RIDER_BODY_STATE *own_body = rider_body_require(primary->motion.body);
        tag = opponent_body->descriptor.state.tag;
        if (own_body->descriptor.state.tag == tag)
            same_rider = 1;
        else if (own_body->action_flags & 16)
        {
            RIDER_ACTOR *paired = primary->motion.paired_rider;
            XASSERT(paired);

            if (rider_body_require(paired->motion.body)->descriptor.state.tag == tag)
                same_rider = 1;
        }
        if (((opponent_body->mode == 2) ? 2 : (primary->motion.mode_flags & 0xEC)) && same_rider)
            return;
    }
    if (rider_support_is_actor(&primary->pose.ground_ref, other_descriptor) && !force)
        return;
    /* The original sticky-contact path can otherwise read an unwritten stack normal */
    for (axis = 0; axis < 3; ++axis)
    {
        normal[axis] = primary->motion.spatial.collision.basis.values[axis];
    }

    contact = rider_update_displacement_motion(primary);
    if (actor_update_camera_visibility(&primary->motion.spatial, primary->motion.model.view_distance, 1310720, 1835008))
    {
        {
            ACTOR_SWEEP_RESULT contact = actor_sweep_pair(primary, other_spatial, other_descriptor, NULL, &actor_face, &other_face, translation.values, &power);
            owner = contact.rider ? &contact.rider->motion.descriptor : (contact.other ? other_descriptor : NULL);
        }
        if (owner && primary->motion.paired_rider && owner == &primary->motion.paired_rider->motion.descriptor)
            owner = &primary->motion.descriptor;
        XASSERT(!owner || owner == &primary->motion.descriptor || owner == other_descriptor);

        if (((sint32)power) > 0)
        {
            vector3_scale_short(((uint32)fixed_mul(primary->motion.spatial.speed, power)), primary->motion.spatial.direction.values, velocity.values);
            actor_translate_bounds(&primary->motion.model, NULL, velocity.values, 1);
            actor_translate_bounds(other_model, NULL, velocity.values, 1);
            power = (power < primary->motion.impact_state) ? primary->motion.impact_state : power;
            primary->motion.impact_state = power;
        }
    }
    else
    {
        if (contact)
        {
            angle = fixed_atan2_angle(16 * primary->motion.spatial.direction.x, 16 * primary->motion.spatial.direction.z);
            primary->motion.spatial.collision.heading = angle;
            primary->motion.spatial.collision.heading_cosine = 16 * ((sint16)rcos(angle & 0xFFF));
            primary->motion.spatial.collision.heading_sine = 16 * ((sint16)rsin(primary->motion.spatial.collision.heading & 0xFFF));
        }
        owner = actor_overlap_bounds(&primary->motion.spatial, other_spatial->geometry.vertices, &other_spatial->collision.heading, &actor_face, &other_face, translation.values) ? other_descriptor : NULL;
    }
    if (owner)
    {
        target = &primary->motion.model;
        if (owner->state.tag == primary->motion.descriptor.state.tag)
            target = other_model;
        selected = (((uint16)owner->state.tag) == ((uint16)primary->motion.descriptor.state.tag)) ? other_face : actor_face;
        collision_box_face_basis(((target == &primary->motion.model) ? (&primary->motion.spatial) : other_spatial)->geometry.vertices, ((target == &primary->motion.model) ? (&primary->motion.spatial) : other_spatial)->world_basis.values, selected & 255, normal, NULL);
        if (target == other_model)
        {
            normal[0] = (uint16)-normal[0];
            normal[2] = (uint16)-normal[2];
            normal[1] = (uint16)-normal[1];
        }
    }
    contact = other_face;
    if (other_face && opponent_body && same_rider)
    {
        uint32 ignore_contact = !primary->motion.spatial.speed && ((uint32)(((uint16)opponent_body->action_selection) - 72)) < 2 || primary->motion.mode_flags & 0xE0 || opponent_body->flags & 0x40000000 && primary->motion.mode_flags & 0x600;
        if (!ignore_contact && cur_session->mission_phase == 2)
        {
            RIDER_ACTOR *root = rider_actor_roots.primary;
            XASSERT(root && root->motion.paired_rider);

            ignore_contact = opponent_body == root->motion.paired_rider->motion.body;
        }
        if (ignore_contact)
        {
            other_face = 0;
            contact = 0;
        }
    }
    if (contact || force)
    {
        if (!(primary->motion.mode_flags & 0x02000000))
        {
            uint16 x = primary->motion.spatial.direction.x;
            uint16 y = primary->motion.spatial.direction.y;
            uint16 z = primary->motion.spatial.direction.z;
            flags = primary->motion.mode_flags | 0x02000000;
            power = primary->motion.spatial.speed;
            primary->contact.cached_dir.x = x;
            primary->contact.cached_dir.y = y;
            primary->contact.cached_dir.z = z;
            primary->contact.cached_speed = power;
            primary->motion.mode_flags = flags;
        }
        for (axis = 0; axis < 3; ++axis)
        {
            delta.values[axis] = (other_ambient ? (uint32)other_ambient->spatial.position.values[axis] : ((other_body && 4 * axis <= 8) ? (uint32)other_body->spatial.position.values[axis] : (uint32)other_spatial->position.values[axis])) - (uint32)primary->motion.spatial.position.values[axis];
        }

        vector3_scale_short(other_spatial->speed, other_spatial->direction.values, velocity.values);
        velocity.x -= (uint32)primary->motion.spatial.movement.x;
        velocity.y -= (uint32)primary->motion.spatial.movement.y;
        velocity.z -= (uint32)primary->motion.spatial.movement.z;

        contact = force || !((other_body ? other_body->flags : other_ambient->flags) & 0x20000000) || ((sint32)vector3_dot_wide(delta.values, velocity.values)) < 0;
        if (contact)
        {
            if (!force && (other_body ? other_body->flags : other_ambient->flags) & 0x40000000)
            {
                if (opponent_body && !(opponent_body->flags & 32) && !(primary->motion.input_flags & 0x20000000))
                {
                    projection = 0;
                    for (axis = 0; axis < 3; ++axis)
                    {
                        projection += (uint32)((((sint64)delta.values[axis]) * (16 * primary->motion.spatial.collision.basis.values[3 + axis])) >> 16);
                    }

                    if (((sint32)projection) < -49152)
                        rider_apply_body_impact(opponent_body, primary);
                }
            }
            else
            {
                selected = 7;
                minimum = other_spatial->geometry.vertices[7].y;
                for (index = 6; index >= 0; --index)
                {
                    power = other_spatial->geometry.vertices[index].y;
                    if (((sint32)power) < minimum)
                    {
                        selected = index;
                        minimum = power;
                    }
                }

                old_extent = other_spatial->collision.half_length;
                other_spatial->collision.half_length = other_spatial->collision.height;
                for (axis = 0; axis < 3; ++axis)
                {
                    delta.values[axis] = (uint32)other_spatial->geometry.vertices[selected].values[axis] - (other_ambient ? (uint32)other_ambient->spatial.position.values[axis] : ((other_body && 4 * axis <= 8) ? (uint32)other_body->spatial.position.values[axis] : (uint32)other_spatial->position.values[axis]));
                }

                projection = 0;
                for (axis = 0; axis < 3; ++axis)
                {
                    projection += (uint32)((((sint64)delta.values[axis]) * (16 * primary->motion.spatial.collision.basis.values[3 + axis])) >> 16);
                }

                sign = ((sint32)projection) >> 31;
                extent = projection + sign ^ sign;
                other_spatial->collision.height = projection;
                if (((sint32)extent) < 19660)
                    extent = 19660;
                other_spatial->collision.height = extent;
                contact = rider_apply_surface_response(primary, other_spatial, other_descriptor, actor_face, other_face, NULL);
                power = other_spatial->collision.half_length;
                other_spatial->collision.half_length = old_extent;
                other_spatial->collision.height = power;
                force = 0;
                if (rider_support_is_actor(&primary->pose.contact_ref, other_descriptor))
                    force = ((uint8)(primary->motion.state_flags >> 8)) >> 7;
            }
            if (contact)
            {
                alignment = (uint32)fixed_mul(primary->motion.spatial.collision.heading_cosine, other_spatial->collision.heading_cosine);
                alignment += (uint32)fixed_mul(primary->motion.spatial.collision.heading_sine, other_spatial->collision.heading_sine);
                power = (uint32)fixed_mul(alignment, other_spatial->speed);
                relative = primary->motion.spatial.speed - power;
                sign = ((sint32)relative) >> 31;
                relative = relative + sign ^ sign;
                quotient = ((sint32)relative) >> 17;
                adjusted = relative;
                if (((sint32)relative) < 0)
                {
                    adjusted += 0x1FFFF;
                    quotient = ((sint32)adjusted) >> 17;
                }
                difference = 4 - quotient;
                severity = (~(((sint32)adjusted) >> 31) & quotient) + (((sint32)difference) >> 31 & difference);
                if (actor_apply_impact_response(other_body, other_ambient, normal, primary->contact.cached_speed, primary->contact.cached_dir.values, other_model == &primary->motion.model, force) && severity > 0)
                {
                    race_audio_play_positioned_sound(other_ambient ? other_ambient->spatial.position.x : (other_body ? other_body->spatial.position.x : other_spatial->position.x), other_ambient ? other_ambient->spatial.position.z : (other_body ? other_body->spatial.position.z : other_spatial->position.z), 19, 0);
                    if (primary->motion.descriptor.state.tag < cur_session->player_count && rider_body_require(primary->motion.body)->mode < 2 && !session_state.race_control.demo_mode)
                        rider_collision_feedback(primary, NULL, primary->motion.spatial.speed, 0x23C361, 2);
                    if (other_descriptor->state.tag < 64)
                    {
                        XASSERT(opponent_body && opponent_body->rider);

                        rider_play_voice(opponent_body->rider, 1);
                    }
                    else
                        actor_play_collision_sound(other_ambient ? other_ambient->spatial.position.x : (other_body ? other_body->spatial.position.x : other_spatial->position.x), other_ambient ? other_ambient->spatial.position.z : (other_body ? other_body->spatial.position.z : other_spatial->position.z), other_model, 1);
                }
            }
        }
    }
    if (other_face && (!contact || !force))
    {
        uint32 action = (uint16)(other_body ? other_body->action_selection : other_ambient->action_selection);
        int has_action_class = other_body || action < AMBIENT_ANIMATION_FIRST;
        if (!has_action_class)
        {
            XASSERT(action - AMBIENT_ANIMATION_FIRST < AMBIENT_ANIMATION_COUNT);
        }
        if (!has_action_class || animation_action_kind(action) != 5)
        {
            XASSERT(owner);

            target = owner == &primary->motion.descriptor ? &primary->motion.model : other_model;
            if (owner->state.tag == primary->motion.descriptor.state.tag)
            {
                target = other_model;
                translation.x = -translation.x;
                translation.z = -translation.z;
                translation.y = -translation.y;
            }
            actor_translate_bounds(target, NULL, translation.values, 1);
        }
    }
    return;
}

static uint32 rider_apply_body_impact(const RIDER_BODY_STATE *source, RIDER_ACTOR *primary)
{
    RIDER_ACTOR *injured[2] = {NULL, NULL};
    RIDER_ACTOR *target;
    RIDER_BODY_STATE *body;
    uint32 linked;
    uint32 slot;
    sint32 sign;
    uint32 positive;
    uint32 stats;
    uint32 durability_loss;
    RIDER_STATE *controller;
    sint32 dot, remaining;
    FUNCTION_MARKER(0x800C29F0, "RASHCDG.BIN");
    rider_body_require(source);
    XASSERT(primary);

    dot = vector3_dot(primary->motion.spatial.world_basis.values + 6, source->spatial.direction.values);
    linked = primary->motion.paired_rider != NULL;
    sign = dot >> 31;
    if ((sint32)(dot + (uint32)sign ^ sign) <= 56754)
    {
        dot = vector3_dot(primary->motion.spatial.world_basis.values, source->spatial.direction.values);
        positive = dot > 0;
        target = dot <= 0 && linked ? primary->motion.paired_rider : primary;
        XASSERT(target);

        body = target->motion.body;
        rider_body_require(body);
        if (body->mode < 2)
        {
            if (linked)
            {
                body->flags &= 0xFFF9FFFF;
                body = target->motion.body;
                rider_body_require(body);
                body->flags |= 0x8000 | (positive << 17) + 0x20000;
            }
            else
            {
                body->flags |= 0x8000;
                target->motion.mode_flags |= 0x840 | ((0 - positive) & 0xFFFF8000) + 0x10000;
            }
            injured[0] = target;
        }
    }
    else
    {
        positive = dot > 0;
        if (!positive)
            primary->motion.mode_flags |= 0x880;
        for (slot = 0; slot < (uint32)(linked ? 2 : 1); ++slot)
        {
            target = slot ? primary->motion.paired_rider : primary;
            XASSERT(target);

            body = target->motion.body;
            rider_body_require(body);
            if (body->mode >= 2)
                continue;
            body->spatial.movement.launch_dir.x = primary->contact.cached_dir.x;
            body->spatial.movement.launch_dir.y = primary->contact.cached_dir.y;
            body->spatial.movement.launch_dir.z = primary->contact.cached_dir.z;
            if (positive)
                body->spatial.speed = (uint32)fixed_mul(78643, source->spatial.speed);
            body = target->motion.body;
            rider_body_require(body);
            body->flags |= positive ? 0x204000 : 0x208000;
            injured[slot] = target;
        }
        if (positive && !primary->controls.pitch_angle)
        {
            primary->controls.pitch.motion.accel = 3003949;
            primary->controls.pitch.motion.ticks = 0;
            primary->controls.pitch.motion.rate = (uint32)-524288;
        }
    }
    for (slot = 0; slot < 2; ++slot)
    {
        if (!injured[slot])
            continue;
        rider_increment_stat(source->rider, 1, 0);
        rider_increment_stat(injured[slot], 1, 1);
        RIDER_ACTOR *source_rider = source->rider;
        XASSERT(source_rider);

        if ((uint32)source_rider->motion.descriptor.state.tag < cur_session->player_count)
        {
            stats = 1 - source_rider->motion.descriptor.state.tag;
            stats = source_rider->motion.descriptor.state.tag + (stats & (sint32)stats >> 31);
            race_hud.blink[stats][4].toggle_count = 1;
        }
    }
    controller = primary->descriptor;
    durability_loss = controller->base_durability >> 3;
    remaining = controller->durability - (sint32)durability_loss;
    if (remaining < 0)
        remaining = 0;
    controller->durability = (uint8)remaining;
    return durability_loss;
}

typedef union CONTACT_XZ_VECTOR
{
    struct
    {
        sint32 x, z;
    };

    uint32 words[2];
} CONTACT_XZ_VECTOR;

uint32 rider_resolve_tilted_surface_contact(RIDER_ACTOR *rider, const ACTOR_SPATIAL *surface_spatial, sint32 radius, sint32 translation[3], uint32 *power)
{
    XASSERT(rider);

    XASSERT(surface_spatial);

    CONTACT_XZ_VECTOR sweep_points[8];
    CONTACT_XZ_VECTOR plane_normals[8];
    sint32 plane_distances[8];
    uint32 vertex_order[6];
    VEC3 sweep_delta;
    CONTACT_XZ_VECTOR lateral_axis;
    CONTACT_XZ_VECTOR longitudinal_axis;
    CONTACT_XZ_VECTOR vertical_axis;
    CONTACT_XZ_VECTOR motion_dir;
    sint32 inverted;
    sint32 nonnegative_bank;
    sint32 tilt_phase;
    sint32 tilt_threshold;
    sint32 sweep_start;
    sint32 contact_plane_base;
    sint32 contact_mode;
    sint32 vertex_idx;
    sint32 sweep_idx;
    sint32 plane_idx;
    sint32 prev_vertex_idx;
    sint32 vertex_order_idx;
    sint32 contact_plane_idx;
    sint32 biased_plane_idx;
    sint32 min_plane_distance = 0;
    sint32 depth;
    sint32 plane_alignment;
    sint32 candidate_travel;
    uint32 lateral_plane_slot;
    uint32 vertical_plane_slot;
    uint32 motion_plane_slot;
    FUNCTION_MARKER(0x800ADC74, "RASHCDG.BIN");
    inverted = rider->motion.spatial.geometry.vertices[0].y < rider->motion.spatial.geometry.vertices[3].y;
    nonnegative_bank = ((sint32)((uint32)rider->dynamics.bank_angle)) >= 0;
    vertex_order[0] = 4 * inverted + 3;
    vertex_order[1] = 4 * inverted + 2;
    vertex_order[2] = inverted + 1;
    if (nonnegative_bank)
        vertex_order[2] ^= 7;
    for (vertex_idx = 0; vertex_idx < 3; ++vertex_idx)
    {
        vertex_order[vertex_idx + 3] = vertex_order[vertex_idx] ^ 6;
    }

    tilt_phase = ((sint32)(652 * ((uint32)rider->dynamics.heading_angle))) >> 16;
    if ((rider->motion.spatial.collision.basis.values[4] < 0 ? -rider->motion.spatial.collision.basis.values[4] : (sint32)rider->motion.spatial.collision.basis.values[4]) < 4033)
    {
        lateral_axis.x = 16 * rider->motion.spatial.world_basis.values[0];
        lateral_axis.z = 16 * rider->motion.spatial.world_basis.values[2];
        longitudinal_axis.x = 16 * rider->motion.spatial.world_basis.values[6];
        longitudinal_axis.z = 16 * rider->motion.spatial.world_basis.values[8];
        vector2_normalize(lateral_axis.words);
        vector2_normalize(longitudinal_axis.words);
    }
    else
    {
        lateral_axis.x = 16 * rider->motion.spatial.collision.basis.values[0];
        lateral_axis.z = 16 * rider->motion.spatial.collision.basis.values[2];
        longitudinal_axis.x = 16 * rider->motion.spatial.collision.basis.values[6];
        longitudinal_axis.z = 16 * rider->motion.spatial.collision.basis.values[8];
    }
    vertical_axis.x = 16 * rider->motion.spatial.world_basis.values[3];
    vertical_axis.z = 16 * rider->motion.spatial.world_basis.values[5];
    motion_dir.x = 16 * rider->motion.spatial.direction.x;
    motion_dir.z = 16 * rider->motion.spatial.direction.z;
    vector2_normalize(motion_dir.words);
    tilt_threshold = 0;
    if (vector2_normalize(vertical_axis.words))
        tilt_threshold = 1024 - fixed_asin_angle(vector2_dot(lateral_axis.words, vertical_axis.words));
    tilt_threshold = tilt_threshold + ((0 - ((uint32)inverted)) & 2048 - 2 * ((uint32)tilt_threshold)) - 1024;
    if (inverted == nonnegative_bank)
    {
        contact_plane_base = 7;
        if (tilt_phase < 0)
        {
            contact_plane_base = 1;
            contact_mode = 2;
            if (tilt_phase < tilt_threshold)
            {
                sweep_start = 3;
                lateral_plane_slot = 1;
                vertical_plane_slot = 2;
                motion_plane_slot = 3;
            }
            else
            {
                sweep_start = 2;
                lateral_plane_slot = 1;
                vertical_plane_slot = 3;
                motion_plane_slot = 2;
            }
        }
        else
        {
            sweep_start = 1;
            contact_mode = 3;
            lateral_plane_slot = 2;
            vertical_plane_slot = 3;
            motion_plane_slot = 1;
        }
    }
    else
    {
        contact_plane_base = 0;
        if (tilt_phase <= 0)
        {
            sweep_start = 3;
            contact_plane_base = 2;
            contact_mode = 2;
            lateral_plane_slot = 2;
            vertical_plane_slot = 1;
            motion_plane_slot = 3;
        }
        else
        {
            contact_mode = 3;
            if (tilt_phase < tilt_threshold)
            {
                sweep_start = 2;
                lateral_plane_slot = 3;
                vertical_plane_slot = 1;
                motion_plane_slot = 2;
            }
            else
            {
                sweep_start = 1;
                lateral_plane_slot = 3;
                vertical_plane_slot = 2;
                motion_plane_slot = 1;
            }
        }
    }
    vector3_scale_short(0 - ((uint32)fixed_mul(collision_state.time_step, rider->motion.spatial.speed)), rider->motion.spatial.direction.values, sweep_delta.values);
    sweep_points[sweep_start].x = rider->motion.spatial.geometry.vertices[vertex_order[sweep_start]].x;
    sweep_points[sweep_start].z = rider->motion.spatial.geometry.vertices[vertex_order[sweep_start]].z;
    prev_vertex_idx = sweep_start;
    for (sweep_idx = sweep_start + 1; sweep_idx <= sweep_start + 3; ++sweep_idx)
    {
        sweep_points[sweep_idx].x = rider->motion.spatial.geometry.vertices[vertex_order[prev_vertex_idx]].x + sweep_delta.x;
        sweep_points[sweep_idx].z = rider->motion.spatial.geometry.vertices[vertex_order[prev_vertex_idx]].z + sweep_delta.z;
        prev_vertex_idx = sweep_idx;
    }

    vertex_order_idx = prev_vertex_idx % 6;
    sweep_points[sweep_start + 4].x = rider->motion.spatial.geometry.vertices[vertex_order[vertex_order_idx]].x + sweep_delta.x;
    sweep_points[sweep_start + 4].z = rider->motion.spatial.geometry.vertices[vertex_order[vertex_order_idx]].z + sweep_delta.z;
    for (sweep_idx = 5; sweep_idx < 8; ++sweep_idx)
    {
        sweep_points[(sweep_start + sweep_idx) % 8].x = rider->motion.spatial.geometry.vertices[vertex_order[vertex_order_idx]].x;
        sweep_points[(sweep_start + sweep_idx) % 8].z = rider->motion.spatial.geometry.vertices[vertex_order[vertex_order_idx]].z;
        if (sweep_idx != 7)
            vertex_order_idx = (vertex_order_idx + 1) % 6;
    }

    contact_plane_idx = vertex_order_idx;
    plane_normals[0].x = 0 - ((uint32)longitudinal_axis.x);
    plane_normals[0].z = 0 - ((uint32)longitudinal_axis.z);
    plane_normals[4].x = longitudinal_axis.x;
    plane_normals[4].z = longitudinal_axis.z;
    plane_normals[lateral_plane_slot].x = 0 - ((uint32)lateral_axis.x);
    plane_normals[lateral_plane_slot].z = 0 - ((uint32)lateral_axis.z);
    plane_normals[lateral_plane_slot + 4].x = lateral_axis.x;
    plane_normals[lateral_plane_slot + 4].z = lateral_axis.z;
    plane_normals[vertical_plane_slot].x = inverted ? vertical_axis.z : (0 - ((uint32)vertical_axis.z));
    plane_normals[vertical_plane_slot].z = inverted ? (0 - ((uint32)vertical_axis.x)) : vertical_axis.x;
    plane_normals[vertical_plane_slot + 4].x = 0 - ((uint32)plane_normals[vertical_plane_slot].x);
    plane_normals[vertical_plane_slot + 4].z = 0 - ((uint32)plane_normals[vertical_plane_slot].z);
    plane_normals[motion_plane_slot].x = 0 - ((uint32)motion_dir.z);
    plane_normals[motion_plane_slot].z = motion_dir.x;
    plane_normals[motion_plane_slot + 4].x = motion_dir.z;
    plane_normals[motion_plane_slot + 4].z = 0 - ((uint32)motion_dir.x);
    for (plane_idx = 0; plane_idx < 8; ++plane_idx)
    {
        plane_distances[plane_idx] = (uint32)fixed_mul(plane_normals[plane_idx].x, surface_spatial->position.x - sweep_points[plane_idx].x);
        plane_distances[plane_idx] += (uint32)fixed_mul(plane_normals[plane_idx].z, surface_spatial->position.z - sweep_points[plane_idx].z);
        if (plane_distances[plane_idx] < ((sint32)(0 - ((uint32)radius))))
            return 6;
    }

    for (plane_idx = (sweep_start + 5) % 8; plane_idx != sweep_start; plane_idx = (plane_idx + 1) % 8)
    {
        if (plane_distances[plane_idx] < min_plane_distance)
        {
            min_plane_distance = plane_distances[plane_idx];
            contact_plane_idx = plane_idx;
        }
    }

    if (min_plane_distance < 0)
    {
        depth = radius + ((uint32)min_plane_distance);
        translation[0] = (uint32)fixed_mul(plane_normals[contact_plane_idx].x, depth);
        translation[2] = (uint32)fixed_mul(plane_normals[contact_plane_idx].z, depth);
    }
    else
    {
        sint32 min_travel = 1310720;
        biased_plane_idx = (contact_plane_base + 2 - contact_mode + 8) % 8;
        sint32 biased_distance = plane_distances[biased_plane_idx] - 9830u;
        plane_distances[biased_plane_idx] = biased_distance < 0 ? 0 : biased_distance;
        for (plane_idx = (sweep_start + 5) % 8; plane_idx != sweep_start; plane_idx = (plane_idx + 1) % 8)
        {
            plane_alignment = vector2_dot(plane_normals[plane_idx].words, motion_dir.words);
            uint32 alignment_sign = plane_alignment >> 31;
            uint32 alignment_mag = plane_alignment + alignment_sign ^ alignment_sign;
            candidate_travel = 1310720;
            if (((sint32)alignment_mag) >= 132)
            {
                uint32 distance_bits = plane_distances[plane_idx];
                uint32 distance_sign = ((sint32)distance_bits) >> 31;
                uint32 travel_bits = fixed_unsigned_ratio(distance_bits + distance_sign ^ distance_sign, alignment_mag);
                if (plane_distances[plane_idx] > 0 == plane_alignment >= 0)
                    travel_bits = 0 - travel_bits;
                candidate_travel = travel_bits;
            }
            if (candidate_travel < min_travel && ((sint32)(0 - ((uint32)radius))) < candidate_travel)
            {
                min_travel = candidate_travel;
                contact_plane_idx = plane_idx;
            }
        }

        if (min_travel == 1310720)
            return 6;
        if (contact_plane_idx == biased_plane_idx)
        {
            plane_alignment = vector2_dot(plane_normals[contact_plane_idx].words, motion_dir.words);
            uint32 adjusted_distance_bits = plane_distances[contact_plane_idx] + 9830u;
            uint32 adjusted_distance_sign = ((sint32)adjusted_distance_bits) >> 31;
            uint32 distance_mag = adjusted_distance_bits + adjusted_distance_sign ^ adjusted_distance_sign;
            uint32 travel_divisor = vector2_dot(plane_normals[contact_plane_idx].words, motion_dir.words);
            if (plane_alignment < 0)
                travel_divisor = 0 - travel_divisor;
            uint32 travel_bits = fixed_unsigned_ratio(distance_mag, travel_divisor);
            if (((sint32)adjusted_distance_bits) > 0 == plane_alignment >= 0)
                travel_bits = 0 - travel_bits;
            min_travel = travel_bits;
        }
        depth = radius + ((uint32)min_travel);
        translation[0] = (uint32)fixed_mul(motion_dir.x, 0 - ((uint32)depth));
        translation[2] = (uint32)fixed_mul(motion_dir.z, 0 - ((uint32)depth));
    }
    translation[1] = 0;
    uint32 depth_sign = depth >> 31;
    *power = depth + depth_sign ^ depth_sign;
    if (contact_plane_idx == contact_plane_base || contact_plane_idx == (contact_plane_base + 1) % 8)
        return contact_mode;
    return (contact_mode == 3) ? 0 : 3;
}

void rider_resolve_actor_motion_contact(struct RIDER_ACTOR *actor_rider_owner, const ACTOR_SPATIAL *surface_spatial, const ACTOR_DESCRIPTOR *surface_descriptor)
{
    XASSERT(actor_rider_owner);

    ACTOR_SPATIAL snapshot = {0};
    ACTOR_DESCRIPTOR snapshot_descriptor;
    ACTOR_SPATIAL *other;
    const ACTOR_DESCRIPTOR *other_descriptor;
    RIDER_ACTOR *rider = actor_rider_owner;
    RIDER_ACTOR *other_rider = NULL;
    RIDER_ACTOR *owner;
    XASSERT(surface_spatial && surface_descriptor);

    uint32 force = 0;
    uint32 kind;
    MODEL_BINDING *other_model = NULL;
    uint32 axis;
    uint32 actor_face = 0;
    uint32 other_face = 0;
    uint32 power = 0;
    VEC3 translation = {.values = {0}};
    VEC3 velocity;
    uint32 angle;
    uint32 depth;
    sint32 zone;
    int rotate;
    FUNCTION_MARKER(0x800B09C4, "RASHCDG.BIN");
    if (rider_support_is_actor(&actor_rider_owner->pose.contact_ref, surface_descriptor))
        force = ((uint8)(actor_rider_owner->motion.state_flags >> 8)) >> 7;
    if (rider_support_is_actor(&actor_rider_owner->pose.ground_ref, surface_descriptor) && !force)
        return;
    kind = (uint32)surface_descriptor->state.tag >> 5;
    if (kind < 5)
    {
        uint32 slot = surface_descriptor->state.tag & 31;
        switch (kind)
        {
            case 0:
            {
                XASSERT(actor_pool_state[0].allocation.reservation && slot < RIDER_ACTOR_LIMIT && slot < actor_pool_state[0].capacity);

                RIDER_ACTOR *selected = &rider_actors[slot];
                other = &selected->motion.spatial;
                other_descriptor = &selected->motion.descriptor;
                other_model = &selected->motion.model;
                other_rider = selected;
                break;
            }
            case 1:
            {
                XASSERT(actor_pool_state[1].allocation.reservation && slot < RIDER_ACTOR_LIMIT && slot < actor_pool_state[1].capacity);

                RIDER_BODY_STATE *selected = &rider_body_states[slot];
                other = &selected->spatial;
                other_descriptor = &selected->descriptor;
                other_model = &selected->model;
                break;
            }
            case 2:
            {
                XASSERT(actor_pool_state[2].allocation.reservation && slot < AMBIENT_ACTOR_LIMIT);

                AMBIENT_ACTOR_STATE *selected = &ambient_actor_states[slot];
                other = &selected->spatial;
                other_descriptor = &selected->descriptor;
                other_model = &selected->model;
                break;
            }
            case 3:
            {
                XASSERT(slot < PASSING_ACTOR_LIMIT);

                PASSING_ACTOR_STATE *selected = &passing_actor_states[slot];
                other = &selected->spatial;
                other_descriptor = &selected->descriptor;
                other_model = &selected->model;
                break;
            }
            case 4:
            {
                XASSERT(actor_pool_state[4].allocation.arena && slot < ARENA_FORWARD_ACTOR_COUNT);

                ARENA_ACTOR *selected = &arena_forward_actors[slot];
                other = &selected->spatial;
                other_descriptor = &selected->descriptor;
                other_model = &selected->model;
                break;
            }
            default:
                XASSERT(0);
        }
    }
    else
    {
        {
            snapshot_descriptor = *surface_descriptor;
            snapshot.position = surface_spatial->position;
            snapshot.geometry = surface_spatial->geometry;
            snapshot.collision.heading = surface_spatial->collision.heading;
            snapshot.collision.heading_cosine = surface_spatial->collision.heading_cosine;
            snapshot.collision.heading_sine = surface_spatial->collision.heading_sine;
            snapshot.collision.half_width = surface_spatial->collision.half_width;
            snapshot.collision.half_length = surface_spatial->collision.half_length;
            snapshot.collision.height = surface_spatial->collision.height;
            snapshot.world_basis = surface_spatial->world_basis;
        }
        for (axis = 0; axis < 3; ++axis)
        {
            snapshot.direction.values[axis] = snapshot.world_basis.values[axis + 6];
        }

        /* A stationary snapshot uses its captured position as the previous frame anchor */
        snapshot.previous_position = snapshot.position;
        other = &snapshot;
        other_descriptor = &snapshot_descriptor;
    }
    rotate = rider_update_displacement_motion(actor_rider_owner) != 0;
    if (actor_update_camera_visibility(&actor_rider_owner->motion.spatial, actor_rider_owner->motion.model.view_distance, 1310720, 1835008))
    {
        ACTOR_SWEEP_RESULT contact = actor_sweep_pair(rider, other, other_descriptor, other_rider, &actor_face, &other_face, translation.values, &power);
        owner = contact.rider;
        if (owner && owner == rider->motion.paired_rider)
            owner = rider;
        if (((sint32)power) > 0)
        {
            vector3_scale_short(((uint32)fixed_mul(actor_rider_owner->motion.spatial.speed, power)), actor_rider_owner->motion.spatial.direction.values, velocity.values);
            actor_translate_bounds(&actor_rider_owner->motion.model, NULL, velocity.values, 1);
            if (surface_descriptor->state.tag >> 5 < 5)
            {
                if (kind < 5)
                    actor_translate_bounds(other_model, NULL, velocity.values, 1);
                else
                    actor_translate_vectors(snapshot.position.values, snapshot.geometry.vertices, &snapshot_descriptor.state.tag, NULL, velocity.values);
            }
            power = (power < actor_rider_owner->motion.impact_state) ? actor_rider_owner->motion.impact_state : power;
            actor_rider_owner->motion.impact_state = power;
        }
    }
    else
    {
        if (rotate)
        {
            angle = fixed_atan2_angle(((uint32)actor_rider_owner->motion.spatial.direction.x) << 4, ((uint32)actor_rider_owner->motion.spatial.direction.z) << 4);
            actor_rider_owner->motion.spatial.collision.heading = angle;
            actor_rider_owner->motion.spatial.collision.heading_cosine = ((uint32)((sint16)rcos(angle & 0xFFF))) << 4;
            actor_rider_owner->motion.spatial.collision.heading_sine = ((uint32)((sint16)rsin(actor_rider_owner->motion.spatial.collision.heading & 0xFFF))) << 4;
        }
        owner = actor_overlap_bounds(&rider->motion.spatial, other->geometry.vertices, &other->collision.heading, &actor_face, &other_face, translation.values) ? other_rider : (NULL);
    }
    if (actor_face || force)
    {
        if (owner != rider)
        {
            translation.x = ((sint16) - ((uint16)translation.x));
            translation.y = ((sint16) - ((uint16)translation.y));
            translation.z = ((sint16) - ((uint16)translation.z));
        }
        actor_face = rider_apply_surface_response(actor_rider_owner, surface_spatial, surface_descriptor, actor_face, other_face, translation.values);
    }
    if (!actor_face)
        return;
    depth = surface_spatial->road_position.route_key;
    if (depth == rider->motion.spatial.road_position.route_key && (!(depth >> 16) || surface_spatial->route.state.segment_ref == rider->motion.spatial.route.state.segment_ref))
    {
        depth = surface_spatial->route.state.lateral - ((uint32)rider->motion.spatial.route.state.lateral);
        if (actor_rider_owner->motion.spatial.road_position.direction < 0)
            depth = 0 - depth;
    }
    else
        depth = vector3_dot_offset(surface_spatial->position.values, rider->motion.spatial.world_basis.values, rider->motion.spatial.position.values);
    zone = (((sint32)depth) >= ((sint32)(0 - actor_rider_owner->motion.spatial.collision.half_width))) ? 3 : 0;
    if (((sint32)actor_rider_owner->motion.spatial.collision.half_width) < ((sint32)depth))
        --zone;
    rider_apply_collision_damage(actor_rider_owner, 0, 0, 65536, zone);
    return;
}

static uint32 mix_contact_speeds(sint32 weight0, sint32 weight1, sint32 speed0, sint32 speed1, sint32 *speed0_ret, sint32 *speed1_ret)
{
    sint32 response0;
    sint32 response1;
    uint32 speed1_term;
    FUNCTION_MARKER(0x80083864, "RASHCDG.BIN");
    response0 = (uint32)fixed_mul(weight0 - (uint32)weight1, speed0) + (uint32)fixed_mul((uint32)weight1 << 1, speed1);
    *speed0_ret = response0;
    if (response0 < 0)
        response0 = 0;
    *speed0_ret = response0;
    speed1_term = (uint32)fixed_mul(weight1 - (uint32)weight0, speed1);
    response1 = (uint32)fixed_mul((uint32)weight0 << 1, speed0) + speed1_term;
    *speed1_ret = response1;
    if (response1 < 0)
        response1 = 0;
    *speed1_ret = response1;
    return speed1_term;
}

uint32 rider_turn_to_direction(RIDER_ACTOR *primary_rider, uint32 current)
{
    sint16 *source = primary_rider->motion.spatial.direction.values;
    uint32 tag;
    uint32 type;
    sint32 angle_base = 56;
    sint32 vertical_speed_limit = 435486;
    uint32 flags;
    uint32 angle;
    FUNCTION_MARKER(0x80084BE8, "RASHCDG.BIN");
    vector3_add_scaled(primary_rider->motion.spatial.collision.origin.values, (primary_rider->motion.spatial.collision.basis.values + 3), primary_rider->dynamics.surface_offset, primary_rider->motion.spatial.position.values);
    const RIDER_SUPPORT *contact = &primary_rider->pose.contact_ref;
    if (contact->kind == RIDER_SUPPORT_ACTOR && contact->source.actor.descriptor)
        tag = contact->source.actor.descriptor->state.tag;
    else if (contact->kind == RIDER_SUPPORT_ZONE && contact->source.zone)
        tag = contact->source.zone->parameter;
    else
    {
        XASSERT(0);
    }
    type = tag >> 5;
    if (type == 3)
    {
        angle_base = 170;
        vertical_speed_limit = 725811;
    }
    else if (type == 5)
    {
        uint32 slot = tag & 31;
        XASSERT(slot < ARENA_REVERSE_ACTOR_COUNT && actor_pool_state[5].allocation.arena);

        const GEOMETRY_MODEL *object = arena_reverse_actors[slot].model.geometry;
        uint32 kind = (geometry_model_header(object).flags & 0xF80u) >> 7;
        angle_base = (kind == 8) ? 568 : 455;
        if (kind == 6)
            angle_base -= 114;
        vertical_speed_limit = (kind == 8) ? 725811 : 580648;
        if (kind == 6)
            vertical_speed_limit -= 145162;
    }
    if (!current)
    {
        source = primary_rider->contact.cached_dir.values;
        flags = primary_rider->motion.mode_flags;
        if (!(flags & 0x02000000))
        {
            primary_rider->contact.cached_dir = primary_rider->motion.spatial.direction;
            primary_rider->contact.cached_speed = primary_rider->motion.spatial.speed;
            primary_rider->motion.mode_flags = flags | 0x02000000;
        }
    }
    angle = fixed_asin_angle(((uint32)source[1]) << 4);
    vector3_adjust_vertical_direction(source, primary_rider->motion.speed, (sint16)((uint16)rcos((sint32)((4 * (angle_base + 1024 - angle) & 0x3FFC) >> 2))), vertical_speed_limit);
    flags = primary_rider->motion.mode_flags | 0xC00;
    primary_rider->motion.mode_flags = flags;
    return flags;
}

static sint32 feedback_clamp_ratio(sint32 scale, sint32 impact_speed, sint32 full_scale_speed, sint32 limit_divisor)
{
    sint32 feedback_level = (sint32)((sint64)scale * impact_speed / full_scale_speed);
    sint32 limit = scale / limit_divisor;

    if (feedback_level < 0)
        feedback_level = 0;
    if (feedback_level > limit)
        feedback_level = limit;
    return feedback_level;
}

uint32 rider_collision_feedback(RIDER_ACTOR *rider, const RIDER_BODY_STATE *other, sint32 impact_speed, sint32 full_scale_speed, sint32 limit_divisor)
{
    uint32 motor_level = feedback_clamp_ratio(255, impact_speed, full_scale_speed, limit_divisor);
    sint32 pulse_duration = feedback_clamp_ratio(150, impact_speed, full_scale_speed, limit_divisor);
    SESSION_STATE *session = cur_session;
    uint32 feedback_status = 0;
    FUNCTION_MARKER(0x800B658C, "RASHCDG.BIN");
    if (!other || other->descriptor.state.tag >> 5 == 1 && (uint32)(other->descriptor.state.tag & 31) < session->player_count)
    {
        XASSERT(rider);

        feedback_status = pad_motors_pulse(rider->motion.descriptor.state.tag, pulse_duration, 150, motor_level);
    }
    if (!other || other->action_flags & 0x20)
    {
        XASSERT(rider);

        RIDER_ACTOR *paired_rider = rider->motion.paired_rider;
        if (!paired_rider)
            return 0;
        const RIDER_BODY_STATE *linked_body = rider_body_require(paired_rider->motion.body);
        feedback_status = linked_body->action_flags & 0x40;
        if (!feedback_status)
        {
            int eligible = 0;
            if (paired_rider && rider_body_require(rider->motion.body)->action_flags & 0x10 && linked_body->mode < 2)
                eligible = 1;
            if (other)
                eligible = 1;
            if (eligible)
            {
                RIDER_ACTOR *feedback_rider = rider;
                if (other)
                {
                    RIDER_ACTOR *parent = other->rider;
                    XASSERT(parent);

                    feedback_rider = parent->motion.paired_rider;
                    XASSERT(feedback_rider);
                }
                return pad_motors_pulse(feedback_rider->motion.descriptor.state.tag + 1 + (session->player_count >= 2), pulse_duration, 150, motor_level);
            }
        }
    }
    return feedback_status;
}

static uint32 set_contact_direction(struct RIDER_ACTOR *rider, sint16 *dir, sint32 *speed_ret, const sint16 *contact_dir, sint32 response_speed)
{
    uint32 flags = rider->motion.mode_flags;
    ACTOR_DIRECTION up, response_dir, support_cross;
    sint16 *support_n = rider->pose.support_n;
    RIDER_ACTOR *paired_rider;
    sint32 support_proj;
    sint32 dir_proj;
    uint32 axis;

    FUNCTION_MARKER(0x80080B10, "RASHCDG.BIN");
    if (((sint32)((uint32)rider->motion.spatial.road_position.direction)) < 0)
        flags |= 0x00400000;
    else
        flags &= ~0x00400000;
    rider->motion.mode_flags = flags;
    if (response_speed <= 0x1FFFF)
    {
        flags = flags & 0xF7FFFFCF | 0x08000000;
        rider->motion.mode_flags = flags;
        return 0;
    }
    for (axis = 0; axis < 3; ++axis)
    {
        dir[axis] = contact_dir[axis];
    }
    if (flags & 0x600)
    {
        (*speed_ret) = response_speed;
        vector3_scale_short(response_speed, dir, rider->motion.spatial.movement.values);
        return 1;
    }
    for (axis = 0; axis < 3; ++axis)
    {
        up.values[axis] = rider->motion.spatial.collision.basis.values[3 + axis];
        response_dir.values[axis] = dir[axis];
    }
    support_cross.x = fixed_cross_component(up.y * response_dir.z - up.z * response_dir.y);
    support_cross.y = fixed_cross_component(up.z * response_dir.x - up.x * response_dir.z);
    support_cross.z = fixed_cross_component(up.x * response_dir.y - up.y * response_dir.x);
    for (axis = 0; axis < 3; ++axis)
    {
        support_n[axis] = support_cross.values[axis];
    }
    if (!vector3_normalize(support_n))
        for (axis = 0; axis < 3; ++axis)
        {
            support_n[axis] = rider->motion.spatial.world_basis.values[axis];
        }
    paired_rider = rider->motion.paired_rider;
    rider->motion.speed = response_speed;
    rider->motion.spatial.motion_response.state.accumulator = 0;
    if (paired_rider)
        paired_rider->motion.spatial.motion_response.state.accumulator = 0;
    support_proj = vector3_dot((rider->motion.spatial.collision.basis.values + 6), support_n);
    dir_proj = vector3_dot((rider->motion.spatial.collision.basis.values + 6), rider->motion.spatial.direction.values);
    rider->dynamics.heading_angle = ((uint32)(((sint64)25736 * (sint32)fixed_atan2_angle(support_proj, dir_proj)) >> 8));
    rider->dynamics.heading_rate = 0;
    if (flags & 0x100)
    {
        rider->dynamics.steer_rate = (((sint32)((uint32)rider->dynamics.bank_angle)) > 0 ? 0x00020000 : 0xFFFE0000);
        rider->motion.mode_flags = flags & 0xFFFFFFCF;
    }
    return 1;
}

static uint32 rider_begin_control_recovery(RIDER_ACTOR *primary_rider)
{
    sint32 velocity;
    sint32 bound;
    sint32 target;
    sint32 lateral_cross;
    FUNCTION_MARKER(0x800849D8, "RASHCDG.BIN");
    if (primary_rider->motion.mode_flags & 0x00080000)
        return 0x8000;
    primary_rider->dynamics.effect_time = 0;
    primary_rider->dynamics.effect_duration = 0x8000;
    primary_rider->dynamics.steer_rate = (random_next() % 0xB2B8 - 22876) << 1;
    primary_rider->dynamics.bank_rate = (random_next() % 0xB2B8 - 22876) << 1;
    velocity = (sint32)fixed_mul(primary_rider->motion.spatial.motion_response.state.accumulator, random_next() % 0x6667 + 0xCCCC);
    primary_rider->motion.spatial.motion_response.state.accumulator = velocity;
    bound = (primary_rider->motion.spatial.speed > 0x9FFFF) ? 0xA0000 : (primary_rider->motion.spatial.speed / 3);
    target = 0x18000;
    if (velocity < 0)
    {
        target = -target;
        bound = -bound;
    }
    if (velocity < target)
        velocity = target;
    if (velocity > bound)
        velocity = bound;
    primary_rider->motion.spatial.motion_response.state.accumulator = velocity;
    lateral_cross = primary_rider->pose.basis.side.x * primary_rider->motion.spatial.direction.z - primary_rider->pose.basis.side.z * primary_rider->motion.spatial.direction.x;
    if (lateral_cross < 0 && velocity > 0 || lateral_cross > 0 && velocity < 0)
    {
        velocity = 0u - velocity;
        primary_rider->motion.spatial.motion_response.state.accumulator = velocity;
        return velocity;
    }
    return lateral_cross;
}

static uint32 rider_apply_contact_turn(RIDER_ACTOR *primary_rider, sint32 contact_offset, sint32 direction, sint32 active, sint32 blend)
{
    sint32 doubled = primary_rider->motion.spatial.collision.half_length << 1;
    sint32 ratio;
    sint32 half = contact_offset >> 1;
    sint32 magnitude;
    sint32 pitch_angle;
    FUNCTION_MARKER(0x800AD9BC, "RASHCDG.BIN");
    primary_rider->dynamics.surface_offset = 0u - contact_offset;
    primary_rider->motion.state_flags = primary_rider->motion.state_flags | 0x00218000 | (0u - active) & 0x00020000;
    if (contact_offset > 0)
    {
        ratio = fixed_unsigned_ratio(contact_offset, (doubled > 0) ? ((uint32)doubled) : (0 - ((uint32)doubled)));
    }
    else if (doubled > 0)
    {
        ratio = 0 - fixed_unsigned_ratio(0u - contact_offset, doubled);
    }
    else
    {
        ratio = fixed_unsigned_ratio(0u - contact_offset, 0u - doubled);
    }
    if (ratio > 64880)
    {
        ratio = 64880;
        half = (sint32)fixed_mul(64880, primary_rider->motion.spatial.collision.half_length);
    }
    magnitude = (sint32)((((sint64)25736) * (sint32)fixed_asin_angle(ratio)) >> 8);
    if (blend <= 0x7FFF)
    {
        sint32 table_angle = (sint32)fixed_mul(magnitude, ((sint32)fixed_mul(blend, 0x20000)));
        primary_rider->dynamics.body_offset = 0u - ((sint32)fixed_mul(primary_rider->motion.spatial.collision.half_length, (sint32)((sint16)((uint16)rsin(((163u * table_angle) >> 12 & 0x3FFC) >> 2))) << 4));
        pitch_angle = table_angle;
    }
    else if (blend < 0x10000 && (!active || !direction))
    {
        sint32 scale = (sint32)fixed_mul(0x10000 - blend, 0x20000);
        primary_rider->dynamics.body_offset = ((sint32)fixed_mul(contact_offset - half, scale)) - contact_offset;
        pitch_angle = active ? magnitude : ((sint32)fixed_mul(magnitude, scale));
    }
    else
    {
        primary_rider->dynamics.body_offset = 0u - contact_offset;
        if (active)
        {
            rider_turn_to_direction(primary_rider, 0);
            pitch_angle = magnitude;
            direction = 1;
            primary_rider->motion.state_flags &= 0xFFFEFFFF;
        }
        else
        {
            pitch_angle = 0;
        }
    }
    pitch_angle = ((0u - direction) & ((uint32)pitch_angle) << 1) - pitch_angle;
    if (blend <= 0x7FFF && pitch_angle > 0 && pitch_angle < ((sint32)primary_rider->controls.pitch_angle))
        pitch_angle = primary_rider->controls.pitch_angle;
    primary_rider->controls.pitch_angle = pitch_angle;
    return pitch_angle;
}

static uint32 apply_vertical_response_state(RIDER_ACTOR *rider, const sint32 *speed_ptr, SESSION_STATE *state)
{
    uint32 tag = rider->motion.descriptor.state.tag;
    uint32 quotient = fixed_unsigned_ratio(rider->motion.spatial.movement.y > 0 ? (uint32)rider->motion.spatial.movement.y : 0 - (uint32)rider->motion.spatial.movement.y, 0x80000);
    sint32 signed_quotient = rider->motion.spatial.movement.y > 0 ? (sint32)quotient : ((sint32)(0 - quotient));
    sint32 remainder = 0x30000u - signed_quotient;
    uint32 adjusted = signed_quotient < 0 ? 0 : signed_quotient;
    sint32 dot;
    sint32 scale;
    RIDER_BODY_STATE *body;
    uint32 mode_flags;

    FUNCTION_MARKER(0x800B16FC, "RASHCDG.BIN");
    if (tag < state->player_count)
    {
        XASSERT(tag < CAMERA_COUNT);

        CAMERA *camera = &cameras[tag];

        if (remainder < 0)
            adjusted += remainder;
        camera->contact.height_target = adjusted;
    }

    dot = vector3_dot(rider->motion.spatial.direction.values, (rider->motion.spatial.world_basis.values + 6));
    scale = dot < 0 ? 6553 : 58982;
    rider->motion.speed = ((uint32)fixed_mul(scale, (*speed_ptr)));
    body = rider->motion.body;
    rider->motion.mode_flags &= 0xFFFFFBFF;
    rider_body_require(body);
    body->flags &= 0xFFFFDFFF;
    if (((sint32)rider->dynamics.surface_offset) > 0x30000)
    {
        race_audio_play_positioned_sound(rider->motion.spatial.position.x, rider->motion.spatial.position.z, 54, 0);
        SESSION_STATE *feedback_session = cur_session;
        uint32 feedback_tag = rider->motion.descriptor.state.tag;
        if (feedback_tag < feedback_session->player_count && rider_body_require(rider->motion.body)->mode < 2 && !session_state.race_control.demo_mode)
            rider_collision_feedback(rider, NULL, (*speed_ptr), 1464860, 1);
    }
    mode_flags = rider->motion.mode_flags | 0x0C000000;
    rider->motion.mode_flags = mode_flags;
    return mode_flags;
}

static uint32 rider_apply_vertical_response(RIDER_ACTOR *rider, const sint32 *speed_ptr)
{
    FUNCTION_MARKER(0x800B16F4, "RASHCDG.BIN");
    return apply_vertical_response_state(rider, speed_ptr, cur_session);
}

uint32 rider_apply_collision_damage(struct RIDER_ACTOR *actor_rider_owner, sint32 amount, sint32 ratio, sint32 divisor, sint32 mode)
{
    RIDER_BODY_STATE *linked = actor_rider_owner->motion.body;
    int active = (actor_rider_owner->motion.mode_flags & 0x22C) != 0;
    sint32 clamped;
    sint32 scaled;
    uint32 options = mode ? 10 : 266;

    FUNCTION_MARKER(0x800A9408, "RASHCDG.BIN");
    if (active && divisor != 0x10000)
    {
        uint32 quotient = fixed_unsigned_ratio((ratio > 0 ? (uint32)ratio : 0 - (uint32)ratio), (divisor > 0 ? (uint32)divisor : 0 - (uint32)divisor));

        ratio = ratio > 0 == divisor > 0 ? (sint32)quotient : ((sint32)(0 - quotient));
    }
    scaled = ((sint32)(5 * (uint32)amount)) / ((sint32)actor_rider_owner->physics->max_speed);
    clamped = scaled < 0 ? 0 : scaled;
    if (clamped > 4)
        clamped = 4;

    XASSERT(linked);

    if (linked->mode == 1)
    {
        uint32 cur_action = (uint16)linked->action_selection;
        uint32 queued_action = linked->transitions[0];
        int cur_action_allows_response = cur_action - 26 >= 12 && animation_action_kind(cur_action) != 3;
        int queued_action_allows_response = !linked->transition_count || queued_action - 26 >= 12 && animation_action_kind(queued_action) != 3;

        if (cur_action_allows_response && queued_action_allows_response)
        {
            uint32 state;

            if (mode == 1)
                state = 27;
            else if (mode == 0 || mode == 2)
                state = 26;
            else if (mode == 3)
                state = 28;
            else
                state = 21;
            actor_play_action(state, &linked->model, options);
        }
    }
    if (active)
    {
        RIDER_STATE *controller = actor_rider_owner->descriptor;
        sint32 next = controller->durability - (((sint32)((uint32)((sint64)clamped * ratio))) >> 16);

        if (next > 0)
        {
            uint8 controller_flags = controller->event_marks;

            if (controller->durability & 0x80 && next < 128 || (uint32)controller->durability >= 0x40 && next < 64)
                controller_flags |= 0x40;
            controller->event_marks = controller_flags;
            actor_rider_owner->descriptor->durability = ((uint8)next);
        }
        else
        {
            controller->durability = (uint8)0;
        }
    }
    return clamped;
}

static sint32 motion_floor_shift(sint64 dividend, uint32 shift)
{
    sint64 divisor = INT64_C(1) << shift;

    return (sint32)(dividend / divisor - (dividend < 0 && dividend % divisor != 0));
}

static uint32 normalization_leading_sign(uint32 bits)
{
    uint32 count = 0;

    if (bits & 0x80000000)
        bits = ~bits;
    while (count < 32 && !(bits & 0x80000000))
    {
        ++count;
        bits <<= 1;
    }
    return count;
}

static void normalize_contact_xz(sint16 vector[3])
{
    uint32 squared = (uint32)(vector[0] * vector[0] + (sint64)vector[2] * vector[2]);
    uint32 shift = 22 - (normalization_leading_sign(squared) & ~1);
    uint32 entry;
    sint32 scale;
    uint32 i;

    if (((sint32)shift) <= 0)
        shift = 0;
    uint32 normalization_index = squared >> shift;
    XASSERT(fixed_normalization.ready && normalization_index < FIXED_NORMALIZATION_COUNT);
    XASSERT(!(!fixed_normalization.ready || normalization_index >= FIXED_NORMALIZATION_COUNT));

    entry = fixed_normalization.entries[normalization_index];
    scale = ((entry >> 5) << (entry & 31)) >> (shift >> 1);
    for (i = 0; i < 3; ++i)
    {
        vector[i] = (sint16)motion_floor_shift((sint64)vector[i] * scale, 12);
    }
}

static uint32 rider_respond_to_passing_contact(RIDER_ACTOR *rider, PASSING_ACTOR_STATE *other, sint16 normal[3])
{
    sint32 normal_y;

    VEC3 passing_vel;
    sint32 approach = 0;
    sint32 normal_proj, dir_alignment;
    sint32 support_proj;
    sint32 normal_angle;
    sint32 response_angle;
    sint32 angle_limit;
    sint32 reaction;
    sint32 response_result;
    uint32 mode_flags;
    sint32 response_speed;
    uint32 axis;

    FUNCTION_MARKER(0x80083928, "RASHCDG.BIN");
    XASSERT(other);

    vector3_scale_short(other->spatial.speed, other->spatial.direction.values, passing_vel.values);
    XASSERT(rider);

    rider->motion.state_flags &= ~0x4000;
    if (!(rider->motion.mode_flags & 0x02000000))
    {
        rider->contact.cached_dir = rider->motion.spatial.direction;
        rider->contact.cached_speed = rider->motion.spatial.speed;
        rider->motion.mode_flags |= 0x02000000;
    }
    mode_flags = rider->motion.mode_flags;
    if (mode_flags & 0x200 || mode_flags & 0x400 && (normal_y = normal[1], (normal_y < 0 ? -normal_y : normal_y)) >= 2048)
    {
        response_result = collision_reflect_motion(normal, rider->contact.cached_dir.values, &rider->contact.cached_speed, rider->motion.spatial.movement.values, (mode_flags & 0x200) ? 5 : 0, 0x30000, 0);
        if (response_result >= 0)
            rider_begin_control_recovery(rider);
        return response_result;
    }

    vector3_scale_short(rider->contact.cached_speed, rider->contact.cached_dir.values, rider->motion.spatial.movement.values);
    for (axis = 0; axis < 3; ++axis)
    {
        approach += (uint32)motion_floor_shift((sint64)(rider->motion.spatial.movement.values[axis] - passing_vel.values[axis]) * (16 * normal[axis]), 16);
    }
    normal_proj = vector3_dot(rider->contact.cached_dir.values, normal);
    support_proj = vector3_dot(&rider->pose.support_n[0], normal);
    normal_angle = (sint32)(25736 * fixed_atan2_angle(support_proj, 0u - normal_proj)) >> 8;
    response_angle = (normal_angle <= 0 ? -102943 : 102943) - normal_angle;
    angle_limit = ((sint32)((uint32)response_angle ^ rider->motion.spatial.motion_response.state.accumulator)) < 0 ? 74348 : 62910;
    dir_alignment = vector3_dot(rider->contact.cached_dir.values, other->spatial.direction.values);
    if (approach >= 1)
        return 0;

    if ((response_angle < 0 ? ((sint32)(0 - (uint32)response_angle)) : response_angle) > angle_limit)
    {
        int low_dot = dir_alignment <= 50199;

        reaction = 2 * low_dot + (-(approach < -1171888 && approach >= -2343777) & 4 - 2 * low_dot) + (approach < -2343777 ? 8 - 2 * low_dot : 0);
        if (reaction)
        {
            if (rider->motion.input_flags & 0x20000000)
                reaction = 2;
        }
        else
        {
            reaction = -1;
        }
    }
    else
    {
        sint32 contact_dot = vector3_dot(other->spatial.direction.values, normal);

        reaction = (-(contact_dot > 45875 && approach < -439458 && approach >= -732430) & 0xFu) + (-(contact_dot > 45875 && approach < -732430) & 0x1Fu) + 1;
        if (reaction == 32 && rider->motion.input_flags & 0x20000000)
            reaction = 16;
        else if (reaction == 1)
            reaction = !rider_support_is_actor(&rider->pose.ground_ref, &other->descriptor);
    }
    if (!reaction)
        return 0;

    mode_flags = rider->motion.mode_flags;
    if (mode_flags & 0xF)
    {
        rider->motion.mode_flags = mode_flags & 0xFFF007F0;
        rider->pose.ground_ref = (RIDER_SUPPORT){0};
        rider->motion.mode_flags = mode_flags & 0xF7F007F0 | 0x08000000;
    }
    if (reaction >= 16 || reaction == -1)
    {
        sint32 inertia_sum = rider->motion.spatial.mass + other->spatial.mass;
        uint32 denominator = (inertia_sum >> 1) + ((sint32)((uint32)inertia_sum - 2) >> 31);
        sint32 reciprocal = denominator ? 0x80000000 / denominator : 0xFFFFFFFF;
        sint32 rider_weight = (sint32)fixed_mul(rider->motion.spatial.mass, reciprocal);
        sint32 passing_weight = (sint32)fixed_mul(other->spatial.mass, reciprocal);
        sint32 passing_response_speed;

        mix_contact_speeds(rider_weight, passing_weight, rider->motion.spatial.speed, ((sint32)fixed_mul(other->spatial.speed, (dir_alignment < 0 ? ((sint32)(0 - (uint32)dir_alignment)) : dir_alignment))), &response_speed, &passing_response_speed);
    }
    else
    {
        response_speed = rider->contact.cached_speed;
    }

    if (reaction == -1)
        rider->motion.state_flags |= 0x4000;
    else
        rider->motion.mode_flags |= reaction;
    if (reaction >= 16)
    {
        response_result = set_contact_direction(rider, rider->contact.cached_dir.values, &rider->contact.cached_speed, other->spatial.direction.values, response_speed);
    }
    else
    {
        response_result = start_contact_response(rider, rider->contact.cached_dir.values, &rider->contact.cached_speed, (RIDER_SUPPORT){.kind = RIDER_SUPPORT_ACTOR, .source.actor = {&other->descriptor, &other->spatial}}, normal, (sint32)fixed_mul(approach, 3664), response_angle, angle_limit, response_speed, 1143, 0);
    }
    mode_flags = rider->motion.mode_flags;
    mode_flags |= (mode_flags & 0x1F) ? 0x1000 : ((mode_flags & 0x220) != 0) << 11;
    rider->motion.mode_flags = mode_flags;
    if (mode_flags & 0x130)
        other->control.state.behavior_flags |= 0x10;
    return response_result;
}

uint32 rider_apply_contact_normal(RIDER_ACTOR *primary_rider, RIDER_SUPPORT contact, sint16 normal[3], sint32 mode)
{
    sint32 normal_y;
    uint32 flags;
    sint32 approach = 0;
    sint32 forward_dot = 0;
    sint32 contact_angle;
    sint32 angle_threshold;
    sint32 speed_offset = 0;
    sint32 response_code;
    sint32 reflection_status;
    sint32 contact_response;
    uint32 i;
    FUNCTION_MARKER(0x80083F30, "RASHCDG.BIN");
    primary_rider->motion.state_flags &= ~0x4000;
    if (!(primary_rider->motion.mode_flags & 0x02000000))
    {
        primary_rider->contact.cached_dir = primary_rider->motion.spatial.direction;
        primary_rider->contact.cached_speed = primary_rider->motion.spatial.speed;
        primary_rider->motion.mode_flags |= 0x02000000;
    }
    flags = primary_rider->motion.mode_flags;
    if (flags & 0x200 || flags & 0x400 && (normal_y = normal[1], ((normal_y < 0) ? ((sint32)(0 - ((uint32)normal_y))) : normal_y)) >= 2048)
    {
        reflection_status = collision_reflect_motion(normal, primary_rider->contact.cached_dir.values, &primary_rider->contact.cached_speed, primary_rider->motion.spatial.movement.values, (flags & 0x200) ? 5 : 0, 0x30000, 0);
        if (reflection_status >= 0)
            rider_begin_control_recovery(primary_rider);
        return reflection_status;
    }
    if (mode == 2)
    {
        contact_angle = 0;
    }
    else
    {
        for (i = 0; i < 3; ++i)
        {
            approach = approach + ((uint32)motion_floor_shift(((sint64)primary_rider->motion.spatial.movement.values[4 * i / 4]) * (16 * normal[i]), 16));
        }

        if (mode >= 2)
        {
            if (primary_rider->motion.mode_flags & 0x600)
            {
                sint16 forward[3] = {(sint16)((uint16)primary_rider->motion.spatial.direction.x), 0, (sint16)((uint16)primary_rider->motion.spatial.direction.z)};
                sint16 side[3];
                normalize_contact_xz(forward);
                side[0] = forward[2];
                side[1] = 0;
                side[2] = (sint16)-forward[0];
                forward_dot = vector3_dot(forward, normal);
                contact_angle = motion_floor_shift(((sint64)25736) * ((sint32)fixed_atan2_angle(vector3_dot(side, normal), 0u - forward_dot)), 8);
            }
            else
            {
                forward_dot = vector3_dot(primary_rider->contact.cached_dir.values, normal);
                contact_angle = motion_floor_shift(((sint64)25736) * ((sint32)fixed_atan2_angle(vector3_dot(&primary_rider->pose.support_n[0], normal), 0u - forward_dot)), 8);
            }
            contact_angle = ((contact_angle > 0) ? 102943 : (-102943)) - contact_angle;
            if (contact_angle < -102943)
                contact_angle = -102943;
            if (contact_angle > 102943)
                contact_angle = 102943;
        }
        else
        {
            contact_angle = (mode == 1) ? 11438 : (-11438);
        }
    }
    if (forward_dot >= 1)
        return 0;
    if (mode == 2)
    {
        angle_threshold = 0;
        response_code = -1;
        speed_offset = (sint32)fixed_mul(655, primary_rider->contact.cached_speed);
    }
    else
    {
        sint32 turn_angle;
        angle_threshold = (((sint32)(((uint32)contact_angle) ^ ((uint32)primary_rider->motion.spatial.motion_response.state.accumulator))) < 0) ? 74348 : 62910;
        if (mode < 2)
        {
            sint32 angle_idx;
            sint32 sine_scale;
            sint32 cosine_scale;
            turn_angle = (sint16)motion_floor_shift(((sint64)163) * contact_angle, 14);
            angle_idx = turn_angle & 4095;
            cosine_scale = ((sint16)((uint16)rcos(angle_idx))) * 16;
            if (turn_angle < 0)
                cosine_scale = -cosine_scale;
            sine_scale = ((sint16)((uint16)rsin(angle_idx))) * 16;
            if (turn_angle > 0)
                sine_scale = -sine_scale;
            vector3_combine_short(primary_rider->contact.cached_dir.values, &primary_rider->pose.support_n[0], normal, sine_scale, cosine_scale);
        }
        if (approach > 0)
            approach = 0;
        if (((contact_angle < 0) ? ((sint32)(0 - ((uint32)contact_angle))) : contact_angle) <= angle_threshold)
        {
            response_code = !rider_support_same(&primary_rider->pose.ground_ref, &contact);
        }
        else
        {
            int active = approach < -1171888 && !(primary_rider->motion.input_flags & 0x20000000);
            int severe = mode == 5 && approach < -2343777;
            response_code = ((active && severe) ? 6 : 0) + ((active && !severe) ? 2 : 0) + 2;
        }
    }
    if (!response_code)
        return 0;
    flags = primary_rider->motion.mode_flags;
    if (flags & 0xF)
    {
        primary_rider->motion.mode_flags = flags & 0xFFF007F0;
        primary_rider->pose.ground_ref = (RIDER_SUPPORT){0};
        primary_rider->motion.mode_flags = flags & 0xF7F007F0 | 0x08000000;
    }
    if (response_code == -1)
        primary_rider->motion.state_flags |= 0x4000;
    else
        primary_rider->motion.mode_flags |= response_code;
    contact_response = start_contact_response(primary_rider, primary_rider->contact.cached_dir.values, &primary_rider->contact.cached_speed, contact, normal, (sint32)fixed_mul(approach, 3664), contact_angle, angle_threshold, (uint32)primary_rider->contact.cached_speed - speed_offset, 1143, 1);
    flags = primary_rider->motion.mode_flags;
    if (flags & 0x1F)
    {
        if (mode == 3 && flags & 0xC)
        {
            RIDER_BODY_STATE *contact_body = primary_rider->motion.body;
            rider_body_require(contact_body);
            contact_body->flags |= 0x10000;
            if (contact_body->action_flags & 0x10)
            {
                XASSERT(primary_rider->motion.paired_rider);

                RIDER_BODY_STATE *paired_body = primary_rider->motion.paired_rider->motion.body;
                rider_body_require(paired_body);
                paired_body->flags |= 0x10000;
            }
        }
        flags |= 0x1000;
    }
    else if (flags & 0x220)
    {
        flags |= 0x800;
    }
    primary_rider->motion.mode_flags = flags;
    return contact_response;
}

uint32 rider_resolve_surface_contact(RIDER_ACTOR *rider, sint16 normal[3], uint32 contact_flags, sint32 surface_speed, ROAD_ZONE *surface, sint32 translation[3])
{
    int high_speed = 0;
    uint32 options;
    sint32 dot;
    sint32 mode;
    uint32 original_surface_speed;
    sint32 impact_speed;
    sint32 damage_level;
    sint32 response_mode;
    uint32 trail_reply;
    FUNCTION_MARKER(0x800B12A0, "RASHCDG.BIN");
    XASSERT(rider);

    if (rider_support_is_actor(&rider->pose.contact_ref, &rider->motion.descriptor) && !(rider->motion.state_flags & 0x8000))
        return 0;
    if (!(rider->motion.input_flags & 0x08000000) && !(contact_flags & 0x200) && rider->motion.spatial.surface_contact.state.flags & 0x10)
        high_speed = ((sint32)environment_tuning.collision_speed) < rider->motion.spatial.speed;
    if (high_speed && rider->motion.mode_flags & 0x400)
    {
        sint16 *cached = rider->contact.cached_dir.values;
        uint32 angle;
        if (!(rider->motion.mode_flags & 0x02000000))
        {
            uint32 i;
            for (i = 0; i < 3; ++i)
            {
                cached[2 * i / 2] = rider->motion.spatial.direction.values[i];
            }

            rider->contact.cached_speed = rider->motion.spatial.speed;
            rider->motion.mode_flags |= 0x02000000;
        }
        angle = fixed_asin_angle(((uint32)cached[1]) << 4);
        vector3_adjust_vertical_direction(cached, rider->motion.speed, (sint16)((uint16)rcos(1365 - angle & 4095)), 435486);
        return (uint32)vector3_scale_short(rider->contact.cached_speed, cached, rider->motion.spatial.movement.values);
    }
    options = (high_speed ? 8 : 0) | ((contact_flags & 0x400) ? 1 : 5);
    dot = vector3_dot(rider->motion.spatial.direction.values, normal);
    mode = 3;
    if (dot >= -56754)
    {
        mode = 2 * (rider->motion.spatial.direction.x * normal[2] >= rider->motion.spatial.direction.z * normal[0]);
    }
    XASSERT(surface);

    original_surface_speed = surface->retained_word;
    surface->retained_word = (surface_speed < 0) ? 6553600 : (uint32)surface_speed;
    if (!apply_surface_contact(rider, (RIDER_SUPPORT){.kind = RIDER_SUPPORT_ZONE, .source.zone = surface}, normal, mode, options, translation))
    {
        surface->retained_word = original_surface_speed;
        return dot >> 31;
    }
    impact_speed = (sint32)fixed_mul(((dot < 0) ? ((sint32)(0 - ((uint32)dot))) : dot), rider->motion.spatial.speed);
    if ((contact_flags & 0xF) == 8)
    {
        response_mode = 0;
    }
    else
    {
        response_mode = ((uint32)(((((contact_flags & 0xF) == 2 || contact_flags & 0x400) ? (-1) : 0) & ~1) + 6)) << 16;
    }
    damage_level = rider_apply_collision_damage(rider, impact_speed, response_mode, 0x10000, mode);
    if (rider->motion.spatial.speed > 65918)
    {
        uint32 sound = ((5 * (runtime_frame_sample() & 0xFFu)) >> 8) + 50;
        uint32 kind = contact_flags >> 4 & 0xF;
        int quiet = damage_level < 2;
        if (kind == 1)
            sound = 10;
        else if (kind == 2)
            sound = 11;
        else if (kind == 3)
            sound = 12;
        else if (kind == 4)
            sound = 13;
        race_audio_play_positioned_sound(rider->motion.spatial.position.x, rider->motion.spatial.position.z, sound, 0);
        if (rider->motion.descriptor.state.tag < cur_session->player_count && rider_body_require(rider->motion.body)->mode < 2 && !session_state.race_control.demo_mode)
        {
            rider_collision_feedback(rider, NULL, rider->motion.spatial.speed, 1464860, 1);
        }
        if (!quiet)
            race_audio_play_positioned_sound(rider->motion.spatial.position.x, rider->motion.spatial.position.z, 49, 0);
    }
    trail_reply = 2;
    if (mode == 2)
        trail_reply = effect_spawn_trail(rider, 3);
    else if (!mode)
        trail_reply = effect_spawn_trail(rider, 4);
    surface->retained_word = original_surface_speed;
    return trail_reply;
}

static sint32 response_ratio(sint32 numerator, sint32 denominator)
{
    uint32 ratio = fixed_unsigned_ratio((numerator > 0 ? (uint32)numerator : 0 - (uint32)numerator), (denominator > 0 ? (uint32)denominator : 0 - (uint32)denominator));

    if (numerator > 0 != denominator > 0)
        ratio = 0 - ratio;
    return ratio;
}

static sint16 response_cross_component(sint64 cross_product)
{
    sint64 shifted = cross_product >= 0 ? cross_product / 4096 : -((-cross_product + 4095) / 4096);

    if (shifted > 32767)
        shifted = 32767;
    if (shifted < -32768)
        shifted = -32768;
    return (sint16)shifted;
}

static void response_cross(const sint16 *left, const sint16 *right, sint16 *output)
{
    sint16 a[3];
    sint16 b[3];
    sint16 cross[3];
    uint32 i;

    for (i = 0; i < 3; ++i)
    {
        a[i] = left[2 * i / 2];
        b[i] = right[2 * i / 2];
    }
    cross[0] = response_cross_component(a[1] * b[2] - a[2] * b[1]);
    cross[1] = response_cross_component(a[2] * b[0] - a[0] * b[2]);
    cross[2] = response_cross_component(a[0] * b[1] - a[1] * b[0]);
    for (i = 0; i < 3; ++i)
    {
        output[2 * i / 2] = cross[i];
    }
}

static void store_response_short(sint16 short_response[3], const sint32 response[3])
{
    uint32 i;

    for (i = 0; i < 3; ++i)
    {
        short_response[i] = (uint16)(response[i] >> 4);
    }
}

static void copy_response_short(sint16 *output, const sint16 input[3])
{
    uint32 i;

    for (i = 0; i < 3; ++i)
    {
        output[i] = input[i];
    }
}

static uint32 start_contact_response(struct RIDER_ACTOR *actor_rider_owner, sint16 *vector, sint32 *speed_io, RIDER_SUPPORT surface, const sint16 normal[3], sint32 bias, sint32 angle, sint32 comparison, sint32 minimum_speed, sint32 angle_adjustment, uint32 suppress_special)
{
    const ACTOR_SPATIAL *surface_spatial = surface.kind == RIDER_SUPPORT_ACTOR ? surface.source.actor.spatial : NULL;
    const ACTOR_DESCRIPTOR *surface_descriptor = surface.kind == RIDER_SUPPORT_ACTOR ? surface.source.actor.descriptor : NULL;
    const ROAD_ZONE *surface_zone = surface.kind == RIDER_SUPPORT_ZONE ? surface.source.zone : NULL;
    int valid_surface = surface.kind == RIDER_SUPPORT_ACTOR && surface_spatial && surface_descriptor || surface.kind == RIDER_SUPPORT_ZONE && surface_zone;
    XASSERT(valid_surface);

    uint32 flags = actor_rider_owner->motion.mode_flags;
    uint32 surface_type = (surface_descriptor ? ((uint16)surface_descriptor->state.tag) : surface_zone->parameter) >> 5;
    XASSERT(surface_type == 8 || surface_spatial);

    sint32 speed;
    uint32 response_started = 1;
    uint32 moving;
    uint32 original_flags;
    sint32 angle_magnitude;
    VEC3 response_vector;
    uint32 saved_bit;
    uint32 i;
    FUNCTION_MARKER(0x80080D1C, "RASHCDG.BIN");
    if (((sint32)((uint32)actor_rider_owner->motion.spatial.road_position.direction)) < 0)
        flags |= 0x00400000;
    else
        flags &= ~0x00400000;
    actor_rider_owner->motion.mode_flags = flags;
    if (flags & 0x100)
    {
        if (actor_rider_owner->motion.speed > 292971)
        {
            uint32 dot = vector3_dot(vector, normal);
            uint32 support_dot;
            uint32 direction_dot;
            vector3_add_scaled_short(vector, normal, 0 - (dot << 1), actor_rider_owner->motion.spatial.movement.values);
            for (i = 0; i < 3; ++i)
            {
                vector[2 * i / 2] = (uint16)((uint16)(((sint32)(((&actor_rider_owner->motion.spatial) && 4 * i <= 8) ? (uint32)actor_rider_owner->motion.spatial.movement.values[i] : (uint32)actor_rider_owner->motion.spatial.movement.values[i])) >> 4));
            }

            response_cross((actor_rider_owner->motion.spatial.collision.basis.values + 3), vector, &actor_rider_owner->pose.support_n[0]);
            if (!vector3_normalize(&actor_rider_owner->pose.support_n[0]))
                copy_response_short(&actor_rider_owner->pose.support_n[0], actor_rider_owner->motion.spatial.world_basis.values);
            response_cross(&actor_rider_owner->pose.support_n[0], (actor_rider_owner->motion.spatial.collision.basis.values + 3), vector);
            speed = (sint32)fixed_mul(0x8000, actor_rider_owner->motion.speed);
            *speed_io = speed;
            actor_rider_owner->motion.speed = speed;
            vector3_scale_short(speed, vector, actor_rider_owner->motion.spatial.movement.values);
            support_dot = vector3_dot((actor_rider_owner->motion.spatial.collision.basis.values + 6), &actor_rider_owner->pose.support_n[0]);
            direction_dot = vector3_dot((actor_rider_owner->motion.spatial.collision.basis.values + 6), actor_rider_owner->motion.spatial.direction.values);
            actor_rider_owner->dynamics.heading_angle = ((sint32)(25736 * fixed_atan2_angle(support_dot, direction_dot))) >> 8;
        }
        else
        {
            actor_rider_owner->motion.speed = 0;
        }
        flags = actor_rider_owner->motion.mode_flags & 0xFFFFFFF0;
        if (surface_type == 3 || surface_type == 5 || surface_type == 6)
            flags |= 0x2000;
        actor_rider_owner->motion.mode_flags = flags;
        goto finish;
    }
    moving = (flags & 0x600) != 0;
    original_flags = flags | (!moving & (flags >> 4 & 1)) << 27;
    flags = flags & 0xFFFFEFEF | (!moving & (flags >> 4 & 1)) << 27;
    actor_rider_owner->motion.mode_flags = flags;
    speed = moving ? (*speed_io) : actor_rider_owner->motion.speed;
    if (!moving && speed <= 292971)
    {
        if (original_flags & 2)
            goto low_speed;
        if (actor_rider_owner->motion.state_flags & 0x4000 && minimum_speed < (*speed_io))
            goto low_speed;
    }
    if (actor_rider_owner->motion.state_flags & 0x4000)
    {
        sint32 impulse;
        speed = (minimum_speed < 0x10000) ? 0x10000 : minimum_speed;
        if (moving || !actor_rider_owner->controls.pitch_angle)
        {
            if (speed <= 655360)
            {
                sint32 ratio = response_ratio(speed, 655360);
                impulse = ((sint32)fixed_mul(-163840, ratio)) + 393216u;
            }
            else
            {
                impulse = 229376;
            }
            actor_rider_owner->controls.pitch.motion.accel = ((sint32)fixed_mul(0x40000, impulse));
            actor_rider_owner->controls.pitch.motion.ticks = 0;
            actor_rider_owner->controls.pitch.motion.rate = 0xFFFE0000;
            actor_rider_owner->controls.pitch.motion.origin = actor_rider_owner->controls.pitch_angle;
            if ((*speed_io) < minimum_speed)
            {
                actor_rider_owner->controls.pitch.motion.rate = 0 - ((uint32)actor_rider_owner->controls.pitch.motion.rate);
                actor_rider_owner->controls.pitch.motion.accel = 0 - ((uint32)actor_rider_owner->controls.pitch.motion.accel);
            }
        }
        goto update_speed;
    }
    {
        RIDER_BODY_STATE *owner = actor_rider_owner->motion.body;
        angle_magnitude = ((angle < 0) ? ((sint32)(0 - ((uint32)angle))) : angle);
        XASSERT(owner);

        if (owner->mode < 2)
        {
            owner->spatial.speed = speed;
            copy_response_short(owner->spatial.movement.launch_dir.values, vector);
            owner->flags |= 0x200000;
        }
        if (owner->action_flags & 0x10)
        {
            RIDER_ACTOR *paired = actor_rider_owner->motion.paired_rider;
            XASSERT(paired);

            RIDER_BODY_STATE *linked_owner = paired->motion.body;
            XASSERT(linked_owner);

            if (linked_owner->mode < 2)
            {
                linked_owner->spatial.speed = speed;
                copy_response_short(linked_owner->spatial.movement.launch_dir.values, vector);
                linked_owner->flags |= 0x200000;
            }
        }
    }
    copy_response_short(actor_rider_owner->pose.basis.forward.values, vector);
    saved_bit = actor_rider_owner->motion.mode_flags & 1;
    if (moving && actor_rider_owner->motion.mode_flags & 4)
    {
        for (i = 0; i < 3; ++i)
        {
            response_vector.values[i] = 0 - (((uint32)vector[2 * i / 2]) << 4);
        }
    }
    else if (!moving && !suppress_special && (actor_rider_owner->motion.mode_flags & 0xC) == 4 && (((sint32)actor_rider_owner->controls.pitch_angle) >= 17158 || angle > 57189 && ((sint32)((uint32)actor_rider_owner->dynamics.heading_angle)) < -34314 || angle <= -57190 && ((sint32)((uint32)actor_rider_owner->dynamics.heading_angle)) > 34314))
    {
        uint32 dot;
        actor_rider_owner->motion.spatial.motion_response.state.accumulator = -524288;
        actor_rider_owner->pose.basis.side.y = (uint16)0;
        actor_rider_owner->dynamics.effect_duration = 0;
        actor_rider_owner->motion.mode_flags = actor_rider_owner->motion.mode_flags & 0xFFF00600 | 0x200;
        actor_rider_owner->pose.basis.side.z = ((uint16)-actor_rider_owner->motion.spatial.direction.x);
        actor_rider_owner->pose.basis.side.x = actor_rider_owner->motion.spatial.direction.z;
        dot = vector3_dot(vector, normal);
        vector3_add_scaled_short(vector, normal, 0 - (dot << 1), response_vector.values);
        speed = 327680;
        *speed_io = speed;
        goto store_vector;
    }
    else
    {
        sint32 vector_x = (sint16)(*vector);
        if (((sint32)(((uint32)(normal[2] * vector_x)) - ((uint32)(normal[0] * ((sint16)vector[2]))))) <= 0)
        {
            response_vector.x = -16 * normal[2];
            response_vector.z = 16 * normal[0];
        }
        else
        {
            response_vector.x = 16 * normal[2];
            response_vector.z = -16 * normal[0];
        }
        response_vector.y = (moving && vector[1] > 0) ? (16 * vector[1]) : 0;
    }
    flags = actor_rider_owner->motion.mode_flags;
    if (angle >= 0)
        flags &= ~0x00100000;
    else
        flags |= 0x00100000;
    actor_rider_owner->motion.mode_flags = flags;
store_vector:
    store_response_short(vector, response_vector.values);

    if (!moving)
    {
        response_cross((actor_rider_owner->motion.spatial.collision.basis.values + 3), vector, &actor_rider_owner->pose.support_n[0]);
        if (!vector3_normalize(&actor_rider_owner->pose.support_n[0]))
            copy_response_short(&actor_rider_owner->pose.support_n[0], actor_rider_owner->motion.spatial.world_basis.values);
        response_cross(&actor_rider_owner->pose.support_n[0], (actor_rider_owner->motion.spatial.collision.basis.values + 3), vector);
    }
    actor_rider_owner->pose.ground_ref = surface;
    if (actor_rider_owner->motion.mode_flags & 0x200)
        goto update_speed;
    if (saved_bit)
    {
        sint32 ratio = response_ratio(angle_magnitude, comparison);
        sint32 lower;
        uint32 reciprocal;
        speed = (sint32)fixed_mul(((sint32)fixed_mul(-1311, ratio)) + 65208u, speed);
        {
            uint32 above = 655360 - ((uint32)speed);
            uint32 magnitude;
            uint32 denominator;
            above &= ((sint32)above) >> 31;
            lower = speed + (((sint32)(((uint32)speed) - 0x20000)) >> 31 & 0x20000 - ((uint32)speed)) + above;
            magnitude = (lower < 0) ? (0 - ((uint32)lower)) : ((uint32)lower);
            denominator = (((sint32)magnitude) >> 1) + (((sint32)(magnitude - 2)) >> 31);
            reciprocal = (sint32)(denominator ? (0x80000000 / denominator) : 0xFFFFFFFF);
            if (lower < 0)
                reciprocal = 0 - reciprocal;
        }
        actor_rider_owner->dynamics.effect_duration = reciprocal;
        actor_rider_owner->motion.spatial.motion_response.state.accumulator = ((sint32)fixed_mul(((angle <= 0) ? ((sint32)(((uint32)angle) - ((uint32)angle_adjustment))) : ((sint32)(((uint32)angle) + ((uint32)angle_adjustment)))), lower));
        if (surface_type == 8 || surface_type == 6 && ((sint32)surface_spatial->collision.half_width) > 0x10000 && ((sint32)surface_spatial->collision.half_length) > 0x10000 && ((sint32)surface_spatial->collision.height) > 0x10000)
        {
            if (((sint32)(actor_rider_owner->motion.spatial.motion_response.state.accumulator ^ ((uint32)actor_rider_owner->dynamics.bank_angle))) < 0)
            {
                sint32 scale = (sint32)fixed_mul(((((sint32)((uint32)actor_rider_owner->dynamics.bank_angle)) < 0) ? ((sint32)(0 - ((uint32)((sint32)((uint32)actor_rider_owner->dynamics.bank_angle))))) : ((sint32)((uint32)actor_rider_owner->dynamics.bank_angle))), lower);
                actor_rider_owner->dynamics.bank_target = 0;
                actor_rider_owner->dynamics.bank_rate = scale;
                if (scale < 0x10000)
                    scale = 0x10000;
                actor_rider_owner->dynamics.bank_rate = scale;
                actor_rider_owner->dynamics.bank_rate = (((sint32)((uint32)actor_rider_owner->dynamics.bank_angle) < 0) ? ((uint32)scale) : (0 - ((uint32)scale)));
            }
            else
            {
                actor_rider_owner->dynamics.bank_rate = 0;
            }
            goto update_speed;
        }
        else
        {
            int alternate = 0;
            sint32 step = (angle_magnitude < 17157) ? 5719 : 11438;
            sint32 prior = actor_rider_owner->dynamics.bank_angle;
            sint32 target;
            uint32 limit = actor_rider_owner->physics->pitch_limit;
            sint32 scale;
            if (!surface_type)
            {
                uint32 slot = (surface_descriptor ? ((uint16)surface_descriptor->state.tag) : surface_zone->parameter);
                XASSERT(actor_pool_state[0].allocation.reservation && (uint32)slot < actor_pool_state[0].capacity && (uint32)slot < RIDER_ACTOR_LIMIT);

                RIDER_ACTOR *other = &rider_actors[slot];
                if (other->motion.mode_flags & 1 && ((sint32)(((uint32)actor_rider_owner->dynamics.bank_angle) ^ actor_rider_owner->motion.spatial.motion_response.state.accumulator)) < 0)
                    alternate = ((sint32)(actor_rider_owner->dynamics.bank_angle ^ ((uint32)other->dynamics.bank_angle))) < 0;
            }
            if (angle_magnitude > 34314)
                step += 5719;
            target = prior + ((((sint32)((uint32)actor_rider_owner->motion.spatial.motion_response.state.accumulator)) >= 0) ? ((uint32)step) : (0 - ((uint32)step)));
            actor_rider_owner->dynamics.bank_target = target;
            if (alternate && ((sint32)(target ^ ((uint32)prior))) >= 0)
                target = 0;
            actor_rider_owner->dynamics.bank_target = target;
            {
                uint32 above = limit - target;
                above &= ((sint32)above) >> 31;
                target = target + (((sint32)(target + limit)) >> 31 & 0 - limit - target) + above;
            }
            actor_rider_owner->dynamics.bank_target = target;
            scale = (sint32)fixed_mul(((target < 0) ? (0 - ((uint32)target)) : ((uint32)target)) - ((prior < 0) ? (0 - ((uint32)prior)) : ((uint32)prior)), lower);
            actor_rider_owner->dynamics.bank_rate = scale;
            scale = ((scale < 0) ? ((sint32)(0 - ((uint32)scale))) : scale);
            if (scale < 0x10000)
                scale = 0x10000;
            actor_rider_owner->dynamics.bank_rate = scale;
            actor_rider_owner->dynamics.bank_rate = ((prior < target) ? ((uint32)scale) : (0 - ((uint32)scale)));
            goto update_speed;
        }
    }
    else
    {
        sint32 ratio = response_ratio(102943 - ((uint32)angle_magnitude), 102943 - ((uint32)comparison));
        sint32 acceleration;
        speed = (sint32)fixed_mul(((sint32)fixed_mul(6553, ratio)), speed);
        if (moving && speed < 196608)
            speed = 196608;
        acceleration = actor_rider_owner->controls.pitch_angle;
        if (acceleration > 0)
            acceleration = 0;
        actor_rider_owner->controls.pitch_angle = acceleration;
        {
            uint32 input_speed = (*speed_io);
            uint32 negative_speed = 0 - input_speed;
            sint32 half_speed = ((sint32)(negative_speed + (negative_speed >> 31))) >> 1;
            actor_rider_owner->controls.pitch.motion.rate = half_speed;
            if (actor_rider_owner->motion.mode_flags & 8)
            {
                actor_rider_owner->dynamics.effect_duration = 0u - response_ratio(((uint32)((acceleration < 0) ? ((sint32)(0 - ((uint32)acceleration))) : acceleration)) + 57190, half_speed);
                actor_rider_owner->controls.pitch.motion.accel = 0;
            }
            else
            {
                sint32 spring;
                sint32 damping = ((uint32)((acceleration < 0) ? ((sint32)(0 - ((uint32)acceleration))) : acceleration)) + 45752;
                sint32 velocity;
                sint32 reciprocal;
                {
                    uint32 above = -262144 - ((uint32)half_speed);
                    above &= ((sint32)above) >> 31;
                    spring = half_speed + (((sint32)(((uint32)half_speed) + 1310720)) >> 31 & -1310720 - ((uint32)half_speed)) + above;
                }
                actor_rider_owner->controls.pitch.motion.rate = spring;
                actor_rider_owner->controls.pitch.motion.accel = damping;
                if (actor_rider_owner->motion.mode_flags & 4)
                {
                    velocity = damping;
                }
                else
                {
                    uint32 above = 0 - ((uint32)bias);
                    above &= ((sint32)above) >> 31;
                    velocity = 0u - ((sint32)fixed_mul(bias + (((sint32)(((uint32)bias) + 65536)) >> 31 & -65536 - ((uint32)bias)) + above, damping));
                }
                actor_rider_owner->controls.pitch.motion.accel = velocity;
                if (velocity < 11438)
                    velocity = 11438;
                actor_rider_owner->controls.pitch.motion.accel = velocity;
                reciprocal = 0u - response_ratio(((uint32)velocity) << 1, spring);
                actor_rider_owner->dynamics.effect_duration = reciprocal;
                actor_rider_owner->controls.pitch.motion.accel = 0u - response_ratio(spring, reciprocal);
                actor_rider_owner->controls.pitch.motion.ticks = 0;
                actor_rider_owner->controls.pitch.motion.origin = actor_rider_owner->controls.pitch_angle;
                actor_rider_owner->dynamics.effect_duration <<= 1;
            }
        }
        if ((actor_rider_owner->motion.mode_flags & 10) == 2)
        {
            int clear_speed = 0;
            if (surface_type == 3)
                clear_speed = surface_spatial->speed == 0;
            else if (surface_type == 5 || surface_type == 6)
                clear_speed = 1;
            if (clear_speed)
                speed = 0;
        }
        {
            sint32 reciprocal = response_ratio(1143, actor_rider_owner->dynamics.effect_duration);
            if (angle < 0)
                reciprocal = 0u - reciprocal;
            if (actor_rider_owner->motion.mode_flags & 0xC)
                reciprocal = ((uint32)reciprocal) << 2;
            actor_rider_owner->motion.spatial.motion_response.state.accumulator = reciprocal;
        }
        goto update_speed;
    }
low_speed:;

    actor_rider_owner->motion.mode_flags &= 0xFFFFFFFC;
    actor_rider_owner->dynamics.effect_duration = 0;
    if (!(actor_rider_owner->motion.input_flags & 0x300))
        speed = 0;
    actor_rider_owner->motion.state_flags = actor_rider_owner->motion.state_flags & 0xFFFFBFFF | 0x1000;
    {
        uint32 active = 0;
        RIDER_ACTOR *surface_rider = NULL;
        if (!surface_type)
        {
            uint32 slot = (surface_descriptor ? ((uint16)surface_descriptor->state.tag) : surface_zone->parameter);
            XASSERT(actor_pool_state[0].allocation.reservation && (uint32)slot < actor_pool_state[0].capacity && (uint32)slot < RIDER_ACTOR_LIMIT);

            surface_rider = &rider_actors[slot];
        }
        if (surface_type || !(surface_rider->motion.input_flags & 0x2000))
        {
            if ((actor_rider_owner->motion.input_flags & 0x08002000) == 0x08000000)
                active = 1;
        }
        actor_rider_owner->motion.input_flags = actor_rider_owner->motion.input_flags | (active ? 0x6000 : 0);
    }
    response_started = 0;
update_speed:
    if (moving)
    {
        *speed_io = speed;
        vector3_scale_short(speed, vector, actor_rider_owner->motion.spatial.movement.values);
    }
    else
    {
        actor_rider_owner->motion.speed = speed;
    }

finish:
    copy_response_short(&actor_rider_owner->pose.steer_dir[0], normal);

    return response_started;
}

static sint32 surface_floor_shift(sint64 dividend, uint32 shift)
{
    sint64 divisor = INT64_C(1) << shift;

    return (sint32)(dividend / divisor - (dividend < 0 && dividend % divisor != 0));
}

static sint32 sweep_surface_segment(const VEC3 *front_pos, const VEC3 *rear_pos, const sint16 segment_dir[3], const sint16 segment_plane_n[3], sint32 segment_len, const sint32 surface_origin[3], const sint32 surface_corner0[3], const sint32 surface_corner1[3], const sint32 surface_corner2[3], const sint16 surface_u_axis[3], const sint16 surface_v_axis[3], sint32 surface_u_extent, sint32 surface_v_extent, sint32 *side_ret, sint32 *contact_offset_ret)
{
    uint32 u_alignment_mag;
    uint32 u_reciprocal_bits;
    uint32 v_alignment_mag;
    uint32 v_reciprocal_bits;

    sint32 front_u = vector3_dot_offset(surface_origin, surface_u_axis, front_pos->values);
    sint32 front_v = vector3_dot_offset(surface_origin, surface_v_axis, front_pos->values);
    sint32 rear_u = vector3_dot_offset(surface_origin, surface_u_axis, rear_pos->values);
    sint32 rear_v = vector3_dot_offset(surface_origin, surface_v_axis, rear_pos->values);
    uint32 front_u_region = ((uint32)front_u >> 31) + (surface_u_extent < front_u ? 2 : 0);
    uint32 front_v_region = ((uint32)front_v >> 31) + (surface_v_extent < front_v ? 2 : 0);
    uint32 rear_u_region = ((uint32)rear_u >> 31) + (surface_u_extent < rear_u ? 2 : 0);
    uint32 rear_v_region = ((uint32)rear_v >> 31) + (surface_v_extent < rear_v ? 2 : 0);
    sint32 u_alignment;
    sint32 v_alignment;
    sint32 u_front_distance;
    sint32 u_rear_distance;
    sint32 v_front_distance;
    sint32 v_rear_distance;
    sint32 front_distance;
    sint32 rear_distance;
    sint32 front_plane_distance;

    FUNCTION_MARKER(0x800B5EB4, "RASHCDG.BIN");
    *side_ret = 0;
    *contact_offset_ret = 0;
    if (!front_u_region && !front_v_region || !rear_u_region && !rear_v_region)
        goto intersect;
    if (!front_u_region)
    {
        if (front_v_region == rear_v_region)
            return -1;
        if (front_v_region)
            goto region_crossed;
        goto compare_u_regions;
    }
    if (front_v_region)
    {
        if (front_u_region == rear_u_region || front_v_region == rear_v_region)
            return -1;
        goto region_crossed;
    }

compare_u_regions:
    if (front_u_region == rear_u_region)
        return -1;

region_crossed:
    if (!front_u_region && !rear_u_region || !front_v_region && !rear_v_region)
        goto intersect;
    front_plane_distance = vector3_dot_offset(surface_origin, segment_plane_n, front_pos->values);
    if (((sint32)(front_plane_distance ^ (uint32)(sint32)vector3_dot_offset(surface_corner0, segment_plane_n, front_pos->values))) < 0 || ((sint32)(front_plane_distance ^ (uint32)(sint32)vector3_dot_offset(surface_corner1, segment_plane_n, front_pos->values))) < 0 || ((sint32)(front_plane_distance ^ (uint32)(sint32)vector3_dot_offset(surface_corner2, segment_plane_n, front_pos->values))) < 0)
        goto intersect;
    return -1;

intersect:
    u_alignment = vector3_dot(segment_dir, surface_u_axis);
    v_alignment = vector3_dot(segment_dir, surface_v_axis);
    if ((u_alignment < 0 ? ((sint32)(0 - (uint32)u_alignment)) : u_alignment) >= 655)
    {
        if ((v_alignment < 0 ? ((sint32)(0 - (uint32)v_alignment)) : v_alignment) >= 655)
        {
            sint32 u_reciprocal = (u_alignment_mag = u_alignment < 0 ? 0 - (uint32)u_alignment : (uint32)u_alignment, u_reciprocal_bits = 0x80000000 / (u_alignment_mag >> 1), (u_alignment < 0 ? ((sint32)(0 - u_reciprocal_bits)) : ((sint32)u_reciprocal_bits)));
            sint32 v_reciprocal = (v_alignment_mag = v_alignment < 0 ? 0 - (uint32)v_alignment : (uint32)v_alignment, v_reciprocal_bits = 0x80000000 / (v_alignment_mag >> 1), (v_alignment < 0 ? ((sint32)(0 - v_reciprocal_bits)) : ((sint32)v_reciprocal_bits)));

            if (u_reciprocal <= 0)
            {
                u_front_distance = (sint32)fixed_mul(front_u - (uint32)surface_u_extent, u_reciprocal);
                u_rear_distance = 0u - ((sint32)fixed_mul(rear_u, u_reciprocal));
            }
            else
            {
                u_front_distance = (sint32)fixed_mul(front_u, u_reciprocal);
                u_rear_distance = (sint32)fixed_mul(surface_u_extent - (uint32)rear_u, u_reciprocal);
            }
            if (v_reciprocal <= 0)
            {
                v_front_distance = (sint32)fixed_mul(front_v - (uint32)surface_v_extent, v_reciprocal);
                v_rear_distance = 0u - ((sint32)fixed_mul(rear_v, v_reciprocal));
            }
            else
            {
                v_front_distance = (sint32)fixed_mul(front_v, v_reciprocal);
                v_rear_distance = (sint32)fixed_mul(surface_v_extent - (uint32)rear_v, v_reciprocal);
            }
        }
        else
        {
            v_front_distance = u_alignment > 0 ? front_u : (sint32)((uint32)surface_u_extent - (uint32)front_u);
            v_rear_distance = u_alignment > 0 ? (sint32)((uint32)surface_u_extent - (uint32)rear_u) : rear_u;
            u_front_distance = v_front_distance;
            u_rear_distance = v_rear_distance;
        }
    }
    else
    {
        u_front_distance = v_alignment > 0 ? front_v : (sint32)((uint32)surface_v_extent - (uint32)front_v);
        u_rear_distance = v_alignment > 0 ? (sint32)((uint32)surface_v_extent - (uint32)rear_v) : rear_v;
        v_front_distance = u_front_distance;
        v_rear_distance = u_rear_distance;
    }
    front_distance = u_front_distance < v_front_distance ? u_front_distance : v_front_distance;
    rear_distance = u_rear_distance < v_rear_distance ? u_rear_distance : v_rear_distance;
    *side_ret = rear_distance < front_distance;
    *contact_offset_ret = segment_len + (uint32)(front_distance < rear_distance ? front_distance : rear_distance);
    return 1;
}

static void scale_surface_short(uint32 scale, const sint16 direction[3], VEC3 *output)
{
    vector3_scale_short(scale, direction, output->values);
}

static uint32 select_surface_mode(uint32 special, sint32 surface_flags, uint32 embedded, uint32 simple_type, sint32 collision_mode, uint32 options)
{
    if (simple_type || embedded)
        return 2;
    if (options & 2 && (collision_mode & 5) == 0)
        return collision_mode != 2;
    if (options & 4)
        return 3;
    return 5 - (special && surface_flags & 0x200);
}

static uint32 apply_surface_contact(struct RIDER_ACTOR *actor_rider_owner, RIDER_SUPPORT surface, sint16 normal[3], sint32 collision_mode, uint32 options, sint32 translation[3])
{
    const ACTOR_SPATIAL *surface_spatial = surface.kind == RIDER_SUPPORT_ACTOR ? surface.source.actor.spatial : NULL;
    const ACTOR_DESCRIPTOR *surface_descriptor = surface.kind == RIDER_SUPPORT_ACTOR ? surface.source.actor.descriptor : NULL;
    ROAD_ZONE *surface_zone = surface.kind == RIDER_SUPPORT_ZONE ? surface.source.zone : NULL;
    int valid_surface = surface.kind == RIDER_SUPPORT_ACTOR && surface_spatial && surface_descriptor || surface.kind == RIDER_SUPPORT_ZONE && surface_zone;
    XASSERT(valid_surface);

    sint32 plane_response;
    sint32 normal_y;
    sint32 speed = actor_rider_owner->motion.speed;
    uint32 type = (surface_descriptor ? ((uint16)surface_descriptor->state.tag) : surface_zone->parameter) >> 5;
    uint32 special = type == 8;
    sint32 feedback_magnitude = 0x165A1C;
    ARENA_CONTACT_MOTION *contact_motion = NULL;
    ARENA_ACTOR *arena = NULL;
    PASSING_ACTOR_STATE *passing = NULL;
    uint32 surface_slot = 0;
    sint32 surface_flags = 0;
    sint32 contact_offset;
    int special_subtype = 0;
    int simple_type = type == 1 || type == 2;
    int sticky = (actor_rider_owner->motion.state_flags & 0x8000) != 0;
    int previous_surface = rider_support_same(&actor_rider_owner->pose.ground_ref, &surface);
    int active_surface = rider_support_same(&actor_rider_owner->pose.contact_ref, &surface);
    int sticky_active = sticky && active_surface;
    int candidate = sticky_active;
    int has_response = (actor_rider_owner->motion.mode_flags & 0xE) != 0;
    int low_speed;
    int moving_side = (actor_rider_owner->motion.mode_flags & 0x400) != 0;
    int embedded_state = 0;
    int accept = 0;
    int apply_linked = 0;
    int relative_speed = 0;
    int high_speed;
    int collision = 0;
    int collision_side = 0;
    int collision_position = 0;
    int contact_applied;
    sint16 *collision_normal = normal;
    sint16 inverse_normal[3];
    FUNCTION_MARKER(0x800AF3B0, "RASHCDG.BIN");
    if (actor_rider_owner->motion.mode_flags & 0x600)
        speed = actor_rider_owner->motion.spatial.speed;
    if (special)
    {
        special_subtype = (((sint16)(surface_descriptor ? ((uint16)surface_descriptor->state.attributes) : surface_zone->flags)) & 0xFu) == 1;
        surface_flags = (sint16)(surface_descriptor ? ((uint16)surface_descriptor->state.attributes) : surface_zone->flags);
        contact_offset = (surface_descriptor ? surface_descriptor->state.scene_id : surface_zone->retained_word);
    }
    else
    {
        XASSERT(surface_spatial && surface_descriptor);

        surface_slot = surface_descriptor->state.tag & 31;
        if (type == 4)
        {
            XASSERT(surface_slot < ARENA_FORWARD_ACTOR_COUNT && actor_pool_state[4].allocation.arena);

            arena = &arena_forward_actors[surface_slot];
            contact_motion = &arena->contact_motion;
            feedback_magnitude = arena_feedback_magnitudes[surface_slot];
        }
        if (type == 3)
        {
            XASSERT(surface_slot < PASSING_ACTOR_LIMIT);

            passing = &passing_actor_states[surface_slot];
        }
        contact_offset = surface_spatial->collision.height;
    }
    if (speed <= 65917 && !sticky_active && passing)
    {
        XASSERT(passing);
    }
    low_speed = speed <= 65917 && !sticky_active && (!passing || !passing->spatial.speed);
    if (low_speed)
    {
        if (!simple_type && !(arena != NULL) && !(actor_rider_owner->motion.input_flags & 0x300))
            actor_rider_owner->motion.speed = 0;
        apply_linked = (arena != NULL) != 0;
        goto post_contact;
    }
    if ((arena != NULL))
    {
        uint32 kind = (geometry_model_header(arena->model.geometry).flags & 0xF80u) >> 7;
        if (kind - 3 < 3)
        {
            if (!(contact_motion->flags & 4) && speed <= 732429)
            {
                if (contact_motion->flags & 0x800)
                {
                    candidate = 1;
                }
                else
                {
                    embedded_state = -1;
                    if (!(contact_motion->flags & 0x200))
                    {
                        arena_start_turn_response(arena, actor_rider_owner->motion.spatial.direction.values, &actor_rider_owner->pose.support_n[0], (actor_rider_owner->motion.spatial.collision.basis.values + 3), speed);
                        race_audio_play_positioned_sound(surface_spatial ? (uint32)surface_spatial->position.x : (uint32)surface_zone->endpoints[0].y, surface_spatial ? (uint32)surface_spatial->position.z : (uint32)surface_zone->endpoints[1].x, race_audio_contact_sound((sint32)(surface_descriptor ? surface_descriptor->state.geometry_kind : (uint32)surface_zone->endpoints[0].x)), 0);
                        embedded_state = 1;
                    }
                    contact_motion->flags |= 0x400;
                }
            }
        }
    }
    accept = embedded_state > 0;
    if (embedded_state)
        goto embedded_done;
    if (!(arena != NULL))
    {
        if (candidate || sticky)
            goto acceptance_done;
        if (moving_side)
        {
            if ((type == 5 || type == 6) && !previous_surface)
                candidate = contact_offset < ((sint32)environment_tuning.collision_pitch_max);
            goto acceptance_done;
        }
        if (actor_rider_owner->motion.mode_flags & 0x7FF)
        {
            candidate = 0;
            goto acceptance_done;
        }
        if (type)
        {
            if (special)
            {
                if (options & 8)
                {
                    candidate = 1;
                    goto acceptance_done;
                }
                else if (!special_subtype)
                    goto acceptance_done;
            }
            {
                sint32 acceleration = actor_rider_owner->controls.pitch_angle;
                sint32 range = environment_tuning.collision_pitch_max - environment_tuning.collision_pitch_min;
                if (acceleration < 0)
                    acceleration = 0;
                if (contact_offset >= ((sint32)(environment_tuning.collision_pitch_min + ((sint32)fixed_mul(acceleration, range)))))
                    goto acceptance_done;
            }
        }
        candidate = 1;
    }
    else
    {
        sint32 alignment = vector3_dot((arena->spatial.world_basis.values + 3), (arena->spatial.collision.basis.values + 3));
        uint32 state = contact_motion->flags;
        uint32 kind = (geometry_model_header(arena->model.geometry).flags & 0xF80u) >> 7;
        if (candidate || !sticky && !(actor_rider_owner->motion.mode_flags & 0x7FF) && !(state & 2) && (arena->descriptor.state.geometry_kind == 30 && ((alignment < 0) ? ((sint32)(0 - ((uint32)alignment))) : alignment) < 6553 || kind - 3 < 3 && state & 4))
            candidate = 1;
        else
            candidate = 0;
    }
acceptance_done:
    high_speed = ((sint32)environment_tuning.collision_speed) < speed && !(actor_rider_owner->motion.mode_flags & 0x7FF) && !(actor_rider_owner->motion.state_flags & 0x4000) && !active_surface;

    if (sticky_active)
        high_speed |= actor_rider_owner->motion.state_flags >> 17 & 1;
    else if (passing)
    {
        XASSERT(passing);

        sint32 alignment = vector3_dot(passing->spatial.direction.values, actor_rider_owner->motion.spatial.direction.values);
        relative_speed = speed - ((uint32)((sint32)fixed_mul(passing->spatial.speed, alignment)));
        high_speed = 2 * ((sint32)environment_tuning.collision_speed) < relative_speed;
    }
    if (!candidate)
        goto no_candidate;
    if (special_subtype)
    {
        sticky = 1;
        goto candidate_done;
    }
    if (moving_side)
    {
        rider_apply_vertical_response(actor_rider_owner, &actor_rider_owner->motion.speed);
        high_speed = 0;
        actor_rider_owner->motion.state_flags &= ~0x20000;
    }
    {
        VEC3 half_axis;
        VEC3 front_pos;
        VEC3 rear_pos;
        uint32 i;
        scale_surface_short(actor_rider_owner->motion.spatial.collision.half_length, (actor_rider_owner->motion.spatial.collision.basis.values + 6), &half_axis);
        for (i = 0; i < 3; ++i)
        {
            sint32 origin_component = actor_rider_owner->motion.spatial.collision.origin.values[i];
            front_pos.values[i] = origin_component + half_axis.values[i];
            rear_pos.values[i] = origin_component - half_axis.values[i];
        }

        if (type != 8)
        {
            const sint32 *surface_origin;
            const sint32 *surface_corner0;
            const sint32 *surface_corner1;
            const sint32 *surface_corner2;
            const sint16 *surface_u_axis;
            const sint16 *surface_v_axis;
            sint16 local_axis[3];
            sint32 surface_u_extent = surface_spatial->collision.half_width << 1;
            sint32 surface_v_extent;
            surface_u_axis = NULL;
            surface_v_axis = NULL;
            if (type == 4 || type == 1 || type == 2)
            {
                surface_v_extent = ((uint32)((sint32)surface_spatial->collision.half_length << 1)) + ((type == 1 || type == 2) ? (surface_spatial->collision.height - ((sint32)surface_spatial->collision.half_length << 1)) : 0);
                surface_v_axis = (surface_spatial->world_basis.values + 3);
                if (surface_spatial->world_basis.values[7] >= 0)
                {
                    surface_origin = surface_spatial->geometry.vertices[1].values;
                    surface_corner0 = surface_spatial->geometry.vertices[0].values;
                    surface_corner1 = surface_spatial->geometry.vertices[4].values;
                    surface_corner2 = surface_spatial->geometry.vertices[5].values;
                    surface_u_axis = surface_spatial->world_basis.values;
                }
                else
                {
                    surface_origin = surface_spatial->geometry.vertices[6].values;
                    surface_corner0 = surface_spatial->geometry.vertices[7].values;
                    surface_corner1 = surface_spatial->geometry.vertices[3].values;
                    surface_corner2 = surface_spatial->geometry.vertices[2].values;
                    local_axis[0] = (sint16)-surface_spatial->world_basis.values[3];
                    local_axis[1] = (sint16)-surface_spatial->world_basis.values[4];
                    local_axis[2] = (sint16)-surface_spatial->world_basis.values[5];
                    surface_u_axis = local_axis;
                }
            }
            else if (!type)
            {
                surface_v_extent = surface_spatial->collision.half_width;
                surface_v_axis = (surface_spatial->world_basis.values + 6);
                if (surface_spatial->world_basis.values[1] > 0)
                {
                    surface_origin = surface_spatial->geometry.vertices[6].values;
                    surface_corner0 = surface_spatial->geometry.vertices[2].values;
                    surface_corner1 = surface_spatial->geometry.vertices[1].values;
                    surface_corner2 = surface_spatial->geometry.vertices[5].values;
                    local_axis[0] = (sint16)-surface_spatial->world_basis.values[3];
                    local_axis[1] = (sint16)-surface_spatial->world_basis.values[4];
                    local_axis[2] = (sint16)-surface_spatial->world_basis.values[5];
                    surface_u_axis = local_axis;
                }
                else
                {
                    surface_origin = surface_spatial->geometry.vertices[3].values;
                    surface_corner0 = surface_spatial->geometry.vertices[7].values;
                    surface_corner1 = surface_spatial->geometry.vertices[4].values;
                    surface_corner2 = surface_spatial->geometry.vertices[0].values;
                    surface_u_axis = (surface_spatial->world_basis.values + 3);
                }
            }
            else
            {
                surface_origin = surface_spatial->geometry.vertices[2].values;
                surface_corner0 = surface_spatial->geometry.vertices[3].values;
                surface_corner1 = surface_spatial->geometry.vertices[0].values;
                surface_corner2 = surface_spatial->geometry.vertices[1].values;
                surface_u_axis = surface_spatial->world_basis.values;
                surface_v_axis = (surface_spatial->world_basis.values + 6);
                surface_v_extent = surface_spatial->collision.height;
            }
            collision = sweep_surface_segment(&front_pos, &rear_pos, (actor_rider_owner->motion.spatial.collision.basis.values + 6), actor_rider_owner->motion.spatial.collision.basis.values, actor_rider_owner->motion.spatial.collision.half_length << 1, surface_origin, surface_corner0, surface_corner1, surface_corner2, surface_u_axis, surface_v_axis, surface_u_extent, surface_v_extent, &collision_side, &collision_position);
        }
        else
        {
            sint32 front_plane_distance = 0;
            sint32 rear_plane_distance = 0;
            for (i = 0; i < 3; ++i)
            {
                uint32 surface_point = ((surface_descriptor && surface_spatial) ? ((i == 0) ? surface_descriptor->state.geometry_kind : (uint32)surface_spatial->position.values[i - 1]) : (uint32)surface_zone->endpoints[0].values[i]);
                sint32 component = normal[i] * 16;
                front_plane_distance = front_plane_distance + ((uint32)surface_floor_shift(((sint64)((sint32)(front_pos.values[i] - surface_point))) * component, 16));
                rear_plane_distance = rear_plane_distance + ((uint32)surface_floor_shift(((sint64)((sint32)(rear_pos.values[i] - surface_point))) * component, 16));
            }

            if (front_plane_distance > 0 && rear_plane_distance >= 0 || front_plane_distance <= 0 && rear_plane_distance <= 0)
            {
                collision = -1;
                collision_side = front_plane_distance <= 0;
                collision_position = (front_plane_distance <= 0) ? 0x10000 : 0;
            }
            else
            {
                sint32 dot = vector3_dot((actor_rider_owner->motion.spatial.collision.basis.values + 6), normal);
                collision_side = front_plane_distance <= 0;
                collision_position = (plane_response = (sint32)fixed_mul(dot, (front_plane_distance > 0) ? rear_plane_distance : front_plane_distance), ((plane_response < 0) ? ((sint32)(0 - ((uint32)plane_response))) : plane_response));
                collision = 1;
            }
        }
    }
    if (collision < 0 && (high_speed || options & 1))
    {
        collision_side = (options & 1) != 0;
        XASSERT((options & 1u) || surface_spatial);

        collision_position = (options & 1) ? 0 : ((sint32)surface_spatial->collision.half_length);
        collision = 1;
    }
candidate_done:
    if (collision > 0 || special_subtype)
    {
        actor_rider_owner->pose.contact_ref = surface;
        if (!type)
        {
            XASSERT(surface_slot < RIDER_ACTOR_LIMIT && surface_slot < actor_pool_state[0].capacity && actor_pool_state[0].allocation.reservation);

            RIDER_ACTOR *other = &rider_actors[surface_slot];
            other->motion.input_flags |= 0x02000000;
        }
        if (!sticky && passing)
        {
            sint32 adjusted = (relative_speed < 0) ? 0 : relative_speed;
            if (!high_speed)
            {
                speed -= ((uint32)(adjusted >> 1));
            }
            else
            {
                sint32 denominator = environment_tuning.collision_speed << 2;
                sint32 difference = adjusted - (environment_tuning.collision_speed << 1);
                uint32 quotient = fixed_unsigned_ratio(((difference > 0) ? ((uint32)difference) : (0 - ((uint32)difference))), ((denominator > 0) ? ((uint32)denominator) : (0 - ((uint32)denominator))));
                sint32 normalized = ((difference > 0 == denominator > 0) ? quotient : (0 - quotient));
                uint32 upper_delta = 0x10000 - ((uint32)normalized);
                speed = (sint32)fixed_mul(((sint32)fixed_mul((normalized & ~(normalized >> 31)) + (upper_delta & ((sint32)upper_delta) >> 31), -9830)) + 58982u, actor_rider_owner->motion.speed);
            }
            actor_rider_owner->motion.spatial.speed = speed;
            actor_rider_owner->motion.speed = speed;
        }
        rider_apply_contact_turn(actor_rider_owner, contact_offset, collision_side, high_speed, collision_position);
        if (actor_rider_owner->motion.mode_flags & 0x400)
            actor_rider_owner->pose.ground_ref = actor_rider_owner->pose.contact_ref;
        translation = 0;
        accept = 0;
        goto post_contact;
    }

    accept = 0;
    if (collision)
        goto embedded_done;
no_candidate:
    accept = type || !moving_side || !previous_surface;

    if ((arena != NULL))
        apply_linked = 1;
embedded_done:
post_contact:
    if (apply_linked)
    {
        VEC3 stationary_translation = {
            .values = {0, 0, 0}
        };
        uint16 translation_y;
        uint16 translation_z;
        /* Use zero displacement when stationary contact has no translation */
        if (!translation)
            translation = stationary_translation.values;
        translation_y = (uint16)translation[1];
        translation[0] = ((sint16) - ((uint16)translation[0]));
        translation_z = (uint16)translation[2];
        translation[1] = ((sint16)-translation_y);
        translation[2] = ((sint16)-translation_z);
        /* Retain the incoming contact normal when stationary contact skips selection */
        inverse_normal[0] = normal[0];
        inverse_normal[1] = normal[1];
        inverse_normal[2] = normal[2];
        actor_translate_bounds(&arena->model, NULL, translation, 1);
        accept = 0;
        translation = 0;
        if (!arena->spatial.speed || actor_select_contact_axis(&actor_rider_owner->motion.spatial, &arena->spatial, inverse_normal))
            accept = 1;
        if (accept)
        {
            accept = 0;
            if (arena_apply_actor_contact(arena, &actor_rider_owner->motion.spatial, inverse_normal))
                accept = !low_speed;
        }
    }

    if (!moving_side || (normal_y = normal[1], ((normal_y < 0) ? ((sint32)(0 - ((uint32)normal_y))) : normal_y)) >= 2048 || type && contact_offset > 0x7FFF)
    {
        if (translation)
            actor_translate_bounds(&actor_rider_owner->motion.model, NULL, translation, 1);
    }
    else
    {
        uint32 i;
        for (i = 0; i < 3; ++i)
        {
            inverse_normal[i] = (uint16)(0 - (((&actor_rider_owner->motion.spatial) && 6 + 2 * i <= 16) ? ((uint16)actor_rider_owner->motion.spatial.collision.basis.values[3 + i]) : ((uint16)actor_rider_owner->motion.spatial.collision.basis.values[3 + i])));
        }

        collision_normal = inverse_normal;
    }
    if (!accept || has_response)
    {
        contact_applied = 0;
        if (!sticky_active && actor_rider_owner->motion.state_flags & 0x8000)
            contact_applied = rider_support_same(&actor_rider_owner->pose.contact_ref, &surface);
    }
    else if (passing)
    {
        contact_applied = rider_respond_to_passing_contact(actor_rider_owner, passing, collision_normal);
    }
    else
    {
        contact_applied = rider_apply_contact_normal(actor_rider_owner, surface, collision_normal, (sint32)select_surface_mode(special, surface_flags, (arena != NULL), simple_type, collision_mode, options));
    }
    if (!special)
    {
        if (!simple_type && embedded_state >= 0)
        {
            if (!contact_applied)
                return 0;
            if (!passing && !low_speed)
            {
                if (!apply_linked)
                    race_audio_play_positioned_sound(surface_spatial ? (uint32)surface_spatial->position.x : (uint32)surface_zone->endpoints[0].y, surface_spatial ? (uint32)surface_spatial->position.z : (uint32)surface_zone->endpoints[1].x, (sint16)((uint16)(surface_spatial->participation_flags.word >> 16)), 0);
                if (actor_rider_owner->motion.descriptor.state.tag < cur_session->player_count && rider_body_require(actor_rider_owner->motion.body)->mode < 2 && !session_state.race_control.demo_mode)
                    rider_collision_feedback(actor_rider_owner, NULL, speed, feedback_magnitude, (arena != NULL) ? 2 : 1);
            }
        }
        return 1;
    }
    return contact_applied;
}

void rider_apply_contact_blend(RIDER_ACTOR *rider, const VEC3 *target, const ACTOR_DIRECTION *direction, const sint32 *magnitude, uint32 slow_blend)
{
    sint32 requested_magnitude;

    sint32 blend_distance;
    sint32 blend_duration;
    FUNCTION_MARKER(0x80093CAC, "RASHCDG.BIN");
    if (!target && (!direction || !magnitude))
        return;
    XASSERT(rider != NULL);
    XASSERT(rider);

    if (target)
    {
        rider->contact.blend_delta.x = target->x - rider->contact.target_pos.x;
        rider->contact.blend_delta.y = target->y - rider->contact.target_pos.y;
        rider->contact.blend_delta.z = target->z - rider->contact.target_pos.z;
    }
    else
    {
        if (!direction || !magnitude)
            return;
        vector3_scale_short((uint32)*magnitude, direction->values, rider->contact.blend_delta.values);
    }
    if (((sint16)rider->events.control_timer) > 0)
        return;
    blend_distance = magnitude ? (sint32)(requested_magnitude = ((uint32)(*magnitude)), (uint32)((sint32)(requested_magnitude < 0 ? (0 - ((uint32)requested_magnitude)) : (uint32)requested_magnitude))) : ((sint32)vector3_length(rider->contact.blend_delta.values));
    if (blend_distance < 131)
        return;
    if (slow_blend)
    {
        rider->contact.blend_rate = fixed_unsigned_ratio(0x10000, blend_distance);
        blend_duration = (sint32)fixed_unsigned_ratio(blend_distance, 0x10000) + 0x8000;
    }
    else
    {
        rider->contact.blend_rate = fixed_unsigned_ratio(0xA0000, blend_distance);
        blend_duration = (sint32)fixed_unsigned_ratio(blend_distance, 0xA0000) + 0x8000;
    }
    if (blend_duration > 0x7FFF00)
        blend_duration = 0x7FFF00;
    rider->events.control_timer = ((sint16)(blend_duration >> 8));
    if (!(sint16)(blend_duration >> 8))
        rider->contact.blend_phase = 0;
}

uint32 rider_update_contact_motion(RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x8002076C, "SLUS_010.53");
    XASSERT(rider);

    const RIDER_SUPPORT *target = &rider->pose.contact_ref;
    uint32 tag;
    uint32 kind;
    uint32 input_flags;
    uint32 geometry_kind;
    uint32 state_flags;
    sint32 restored_speed;
    sint32 dot;
    if (target->kind == RIDER_SUPPORT_NONE)
        return 3;
    if (target->kind == RIDER_SUPPORT_ACTOR && target->source.actor.descriptor)
        tag = target->source.actor.descriptor->state.tag;
    else if (target->kind == RIDER_SUPPORT_ZONE && target->source.zone)
        tag = target->source.zone->parameter;
    else
    {
        XASSERT(0);
    }
    kind = tag >> 5;
    if (kind == 0)
    {
        uint32 slot = tag & 31;
        XASSERT(slot < RIDER_ACTOR_LIMIT && slot < actor_pool_state[0].capacity && actor_pool_state[0].allocation.reservation);

        RIDER_ACTOR *target_rider = &rider_actors[slot];
        input_flags = target_rider->motion.input_flags & 0xFDFFFFFF;
        target_rider->motion.input_flags = input_flags;
        return input_flags;
    }
    if (kind < 3)
        return 1;
    if (kind > 4)
        return 4;
    if (kind == 4)
    {
        uint32 slot = tag & 31;
        XASSERT(slot < ARENA_FORWARD_ACTOR_COUNT && actor_pool_state[4].allocation.arena);

        geometry_kind = (geometry_model_header(arena_forward_actors[slot].model.geometry).flags & 0xF80u) >> 7;
        if (geometry_kind - 3 >= 3)
            return 0;
        ARENA_CONTACT_MOTION *motion = &arena_forward_actors[slot].contact_motion;
        if (motion->flags & 0x200)
            motion->phase = 0x10000;
        return 0x10000;
    }
    state_flags = rider->motion.state_flags & 0x60000;
    if (state_flags != 0x40000)
        return state_flags;
    uint32 slot = tag & 31;
    XASSERT(slot < PASSING_ACTOR_LIMIT);

    const PASSING_ACTOR_STATE *passing = &passing_actor_states[slot];
    dot = vector3_dot(passing->spatial.direction.values, rider->motion.spatial.direction.values);
    restored_speed = rider->motion.speed + (uint32)fixed_mul(passing->spatial.speed, dot);
    rider->motion.speed = restored_speed;
    if (restored_speed < 146486)
        restored_speed = 146486;
    rider->motion.speed = restored_speed;
    rider->motion.spatial.speed = restored_speed;
    return (uint32)vector3_scale_short(restored_speed, rider->motion.spatial.direction.values, rider->motion.spatial.movement.values);
}

uint32 rider_project_motion_on_surface(RIDER_ACTOR *rider, const sint32 position[3])
{
    XASSERT(rider);

    FUNCTION_MARKER(0x8007504C, "RASHCDG.BIN");
    VEC3 primary_contact_point;
    VEC3 secondary_contact_point;
    uint32 plane_offset[3];
    uint32 queried = rider->motion.spatial.surface_contact.state.flags & 1;
    uint32 saved_material = 0;
    uint32 surface_material;
    uint32 listed_rider;
    uint32 steep_paired_normal;
    uint32 plane_component;
    uint32 reply;
    uint32 flags;
    uint32 i;
    uint32 dot = 0;
    const ROAD_PIECE *road;
    const ROAD_PIECE *other_road;
    RIDER_ACTOR *linked;
    sint16 paired_query_normal[3];
    uint16 normal_snapshot[3];
    const sint16 *normal_source;
    const sint32 *plane;
    if (queried)
    {
        plane = primary_contact_point.values;
        normal_source = rider->motion.spatial.geometry.surface.probe_normal.values;
        reply = scene_query_surface_contact(&rider->motion.spatial, rider->motion.model.view_distance, position, primary_contact_point.values, rider->motion.spatial.geometry.surface.probe_normal.values, rider->motion.spatial.collision.surface_result);
        flags = rider->motion.spatial.surface_contact.state.flags;
        if (reply == ((uint32)rider->motion.spatial.collision.surface_result))
            flags &= ~64;
        else
        {
            rider->motion.spatial.collision.surface_result = reply;
            flags |= 64;
        }
        rider->motion.spatial.surface_contact.state.flags = flags;
        saved_material = (uint32)((uint8)(*((const uint8 *)(&rider->motion.spatial.collision.material))));
    }
    else
    {
        road = rider->motion.spatial.route.state.piece_ref;
        reply = 0;
        rider->motion.spatial.collision.surface_result = 0;
        XASSERT(road != NULL);
        XASSERT(road);

        plane = road->origin.values;
        normal_source = road->side_axis;
        *((uint8 *)(&rider->motion.spatial.collision.material)) = (uint8)((uint8)(rider->motion.spatial.surface_contact.state.first_surface_ref ? ((uint32)((uint8)((uint8)rider->motion.spatial.surface_contact.state.band.material))) : 1));
    }
    if (((sint32)reply) >= 0 && ((sint32)((uint32)normal_source[1])) < -615)
    {
        for (i = 0; i < 3; ++i)
        {
            rider->motion.spatial.geometry.surface.support_normal.values[i] = ((uint16)-normal_source[i]);
        }
    }
    else
    {
        for (i = 0; i < 3; ++i)
        {
            normal_snapshot[i] = rider->motion.spatial.collision.basis.values[3 + i];
        }

        plane = rider->motion.spatial.collision.origin.values;
        rider->motion.spatial.geometry.surface.support_normal.x = normal_snapshot[0];
        rider->motion.spatial.geometry.surface.support_normal.y = normal_snapshot[1];
        rider->motion.spatial.geometry.surface.support_normal.z = normal_snapshot[2];

        if (!rider->motion.spatial.speed && ((uint32)rider->descriptor->rank) != 255)
        {
            rider->motion.spatial.speed = 117188;
            vector3_scale_short(117188, rider->motion.spatial.direction.values, rider->motion.spatial.movement.values);
        }
    }
    for (i = 0; i < 3; ++i)
    {
        plane_offset[i] = plane[i] - (uint32)position[i];
    }

    dot += (uint32)(((uint64)(((sint64)((sint32)plane_offset[0])) * (rider->motion.spatial.geometry.surface.support_normal.x * 16))) >> 16);
    dot += (uint32)(((uint64)(((sint64)((sint32)plane_offset[1])) * (rider->motion.spatial.geometry.surface.support_normal.y * 16))) >> 16);
    dot += (uint32)(((uint64)(((sint64)((sint32)plane_offset[2])) * (rider->motion.spatial.geometry.surface.support_normal.z * 16))) >> 16);

    for (i = 0; i < 3; ++i)
    {
        sint64 product = ((sint64)(rider->motion.spatial.geometry.surface.support_normal.values[i] * 16)) * ((sint32)dot);
        rider->motion.spatial.collision.origin.values[i] = ((uint32)(((uint64)product) >> 16)) + position[i];
    }

    rider->motion.spatial.geometry.vertices[5].y = dot;
    if (queried)
    {
        reply = scene_query_surface_contact(&rider->motion.spatial, rider->motion.model.view_distance, rider->motion.spatial.geometry.vertices[4].values, secondary_contact_point.values, rider->motion.spatial.geometry.surface.probe_normal.values, rider->contact.secondary_surface_result);
        flags = rider->motion.state_flags & 0xfdffffff;
        rider->motion.state_flags = flags;
        if (((sint32)reply) < 0)
        {
            normal_snapshot[0] = rider->motion.spatial.geometry.surface.support_normal.x;
            normal_snapshot[1] = rider->motion.spatial.geometry.surface.support_normal.y;
            normal_snapshot[2] = rider->motion.spatial.geometry.surface.support_normal.z;

            rider->motion.spatial.geometry.surface.probe_normal.x = normal_snapshot[0];
            rider->motion.spatial.geometry.surface.probe_normal.y = normal_snapshot[1];
            rider->motion.spatial.geometry.surface.probe_normal.z = normal_snapshot[2];

            for (i = 0; i < 3; ++i)
            {
                rider->motion.spatial.geometry.surface.probe_origin.values[i] = plane[i];
            }
        }
        else
        {
            if (reply != rider->contact.secondary_surface_result)
                rider->motion.state_flags = flags | 0x02000000;
            normal_snapshot[0] = rider->motion.spatial.geometry.surface.probe_normal.x;
            normal_snapshot[2] = rider->motion.spatial.geometry.surface.probe_normal.z;
            rider->motion.spatial.geometry.surface.probe_normal.x = ((uint16)-normal_snapshot[0]);
            normal_snapshot[1] = rider->motion.spatial.geometry.surface.probe_normal.y;
            rider->motion.spatial.geometry.surface.probe_normal.z = ((uint16)-normal_snapshot[2]);
            rider->motion.spatial.geometry.surface.probe_normal.y = ((uint16)-normal_snapshot[1]);
            rider->motion.spatial.geometry.surface.probe_origin = secondary_contact_point;
        }
        surface_material = (uint32)((uint8)(*((const uint8 *)(&rider->motion.spatial.collision.material))));
        rider->contact.secondary_surface_result = reply;
        *((uint8 *)(&rider->motion.spatial.collision.material)) = ((uint8)saved_material);
    }
    else
    {
        road = rider->motion.ahead_piece;
        rider->contact.secondary_surface_result = 0;
        XASSERT(road != NULL);
        XASSERT(road);

        for (i = 0; i < 2; ++i)
        {
            rider->motion.spatial.geometry.surface.probe_normal.values[i] = ((uint16)-road->side_axis[i]);
        }

        normal_snapshot[2] = road->side_axis[2];
        other_road = rider->motion.spatial.route.state.piece_ref;
        rider->motion.spatial.geometry.surface.probe_normal.z = ((uint16)-normal_snapshot[2]);
        rider->motion.spatial.geometry.surface.probe_origin.x = road->origin.x;
        rider->motion.spatial.geometry.surface.probe_origin.y = road->origin.y;
        rider->motion.spatial.geometry.surface.probe_origin.z = road->origin.z;

        flags = rider->motion.state_flags;
        flags = (other_road == road) ? (flags & 0xfdffffff) : (flags | 0x02000000);
        rider->motion.state_flags = flags;
        surface_material = rider->motion.spatial.surface_contact.state.first_surface_ref ? ((uint32)((uint8)((uint8)rider->motion.spatial.surface_contact.state.band.material))) : 1;
    }
    *((uint8 *)(&rider->motion.spatial.collision.response)) = ((uint8)surface_material);
    linked = rider->motion.paired_rider;
    if (!linked)
        return surface_material;
    listed_rider = rider->list_node.next != NULL;
    if (!listed_rider)
        return listed_rider;
    linked->motion.model.view_distance[0] = rider->motion.model.view_distance[0];
    linked->motion.model.view_distance[1] = rider->motion.model.view_distance[1];
    if (linked->motion.spatial.surface_contact.state.flags & 1)
    {
        plane = primary_contact_point.values;
        normal_source = paired_query_normal;
        reply = scene_query_surface_contact(&linked->motion.spatial, linked->motion.model.view_distance, NULL, primary_contact_point.values, paired_query_normal, linked->motion.spatial.collision.surface_result);
        linked->motion.spatial.collision.surface_result = reply;
    }
    else
    {
        reply = 0;
        *((uint8 *)(&linked->motion.spatial.collision.material)) = (uint8)((uint8)(linked->motion.spatial.surface_contact.state.first_surface_ref ? ((uint32)((uint8)((uint8)linked->motion.spatial.surface_contact.state.band.material))) : 1));
        linked->motion.spatial.collision.surface_result = 0;
    }
    if (((sint32)reply) <= 0)
    {
        road = linked->motion.spatial.route.state.piece_ref;
        if (((sint32)reply) < 0)
        {
            if (linked->motion.spatial.speed)
                return 65536;
            linked->motion.spatial.speed = 117188;
            return (uint32)vector3_scale_short(117188, linked->motion.spatial.direction.values, linked->motion.spatial.movement.values);
        }
        XASSERT(road != NULL);
        XASSERT(road);

        plane = road->origin.values;
        normal_source = road->side_axis;
    }
    steep_paired_normal = ((sint32)(uint32)normal_source[1]) < -614;
    if (!steep_paired_normal)
        return steep_paired_normal;
    for (i = 0; i < 3; ++i)
    {
        linked->pose.support_n[2 * i / 2] = ((uint16)-normal_source[i]);
    }

    for (i = 0; i < 3; ++i)
    {
        plane_component = plane[i];
        linked->pose.pivot_pos.values[4 * i / 4] = plane_component;
    }

    return plane_component;
}
