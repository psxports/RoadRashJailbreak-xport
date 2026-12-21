#include "runtime.h"
#include <string.h>
#include <stdlib.h>

#include "animation.h"
#include "actors.h"
#include "track_map.h"
#include "rider.h"
#include "common.h"
#include "rider_body.h"
#include "xport.h"
#include "mission_placements.h"
#include "race.h"
#include "session.h"
#include "road_route.h"
#include "environment.h"
#include "race_audio.h"
#include "collision.h"
#include "psx.h"

static uint32 finish_mode_transition(RIDER_ACTOR *rider);
static void update_engine_list(RIDER_LIST_NODE *list, sint32 delta);
static uint32 update_recovery_list(RIDER_LIST_NODE *list);
static sint32 slip_ratio(uint32 magnitude, uint32 low, uint32 high);
static void update_orientation_list(RIDER_LIST_NODE *list);
static uint32 choose_inactive_exit(const ACTOR_SPATIAL *spatial, uint32 id);
static void advance_inactive_route(RIDER_ACTOR *rider, sint32 delta);
static uint32 update_inactive_motion(RIDER_ACTOR *rider, uint32 delta);

static void clear_runtime(RIDER_MOTION *state)
{
    state->descriptor = (ACTOR_DESCRIPTOR){0};
    state->animation_instance = NULL;
    state->body = 0;
    state->paired_rider = 0;
    state->spatial = (ACTOR_SPATIAL){0};
    state->ahead_piece = NULL;
    state->impact_state = 0;
    state->input_flags = 0;
    state->state_flags = 0;
    state->mode_flags = 0;
    state->speed = 0;
    state->speed_sq = 0;
}

void rider_motion_reset_all(void)
{
    uint32 index;
    for (index = 0; index < RIDER_ACTOR_LIMIT; ++index)
    {
        clear_runtime(&rider_actors[index].motion);
    }
}

static uint32 rider_update_stationary_motion(struct RIDER_ACTOR *rider, sint32 delta)
{
    FUNCTION_MARKER(0x80075BE4u, "RASHCDG.BIN");
    RIDER_PHYSICS *specification = rider->physics;
    uint32 peak_power_idx = 0, power_idx, target_rpm;
    sint32 product;
    uint32 quotient;
    uint32 random;
    sint32 maximum = 0;
    sint64 scaled;
    for (power_idx = 0; power_idx < 29; ++power_idx)
    {
        sint32 candidate = specification->power_curve[power_idx];
        if (maximum < candidate)
        {
            peak_power_idx = power_idx;
            maximum = candidate;
        }
    }
    target_rpm = specification->rpm_min + peak_power_idx * specification->rpm_step;
    uint32 rpm_delta = (uint32)fixed_mul(655360000, delta);
    uint32 engine_rpm = rider->controls.engine_rpm + rpm_delta;
    rider->controls.engine_rpm = engine_rpm;
    if ((sint32)engine_rpm < (sint32)target_rpm)
        target_rpm = engine_rpm;
    rider->controls.engine_rpm = target_rpm;
    if (rider->motion.input_flags & 0x300)
    {
        uint32 steer_sign = 0 - (rider->motion.input_flags >> 8 & 1);
        uint32 bank_delta = (uint32)fixed_mul((steer_sign & 0xFFFF79F6) + 17157, delta);
        uint32 next_bank_angle = rider->dynamics.bank_angle + bank_delta;
        uint32 bank_upper = 17157 - next_bank_angle;
        rider->dynamics.bank_angle = next_bank_angle + ((sint32)(next_bank_angle + 17157) >> 31 & 0 - 17157u - next_bank_angle) + ((sint32)bank_upper >> 31 & bank_upper);

        uint32 response_delta = (uint32)fixed_mul(steer_sign & 0xFFFE0000 | 0x10000, delta);
        uint32 response = rider->motion.spatial.motion_response.state.accumulator + response_delta;
        uint32 response_upper = 65536 - response;
        rider->motion.spatial.motion_response.state.accumulator = response + ((sint32)(response + 65536) >> 31 & 0 - 65536u - response) + ((sint32)response_upper >> 31 & response_upper);

        uint32 heading_delta = (uint32)fixed_mul((steer_sign & 0xFFFF999A) + 13107, delta);
        uint32 heading_angle = rider->dynamics.heading_angle + heading_delta;
        uint32 heading_upper = 13107 - heading_angle;
        rider->dynamics.heading_angle = heading_angle + ((sint32)(heading_angle + 13107) >> 31 & 0 - 13107u - heading_angle) + ((sint32)heading_upper >> 31 & heading_upper);
        product = (uint32)rider->dynamics.bank_angle * 341;
        scaled = product * INT64_C(0x3D1DD3BF);
        rider->pose.steer_angle = (uint16)(((sint32)(scaled >> 44)) - (product >> 31));
    }
    sint32 bank_sign = (sint32)(uint32)rider->dynamics.bank_angle >> 31;
    if ((sint32)(rider->dynamics.bank_angle + (uint32)bank_sign ^ bank_sign) < 1143)
    {
        random = random_next();
        quotient = (uint32)(((random >> 1) * UINT64_C(0x72AC755D)) >> 41);
        rider->dynamics.bank_angle = ((uint32)rider->dynamics.bank_angle) - 1143 + (random - quotient * 2286);
    }
    random = random_next();
    quotient = (uint32)(((random >> 1) * UINT64_C(0x72AC755D)) >> 41);
    rider->dynamics.drive_slip = 0x20000;
    uint32 pitch_angle = rider->controls.pitch_angle - 1143;
    rider->motion.speed = 0;
    rider->motion.state_flags |= 0x08000000;
    pitch_angle += random - quotient * 2286;
    uint32 pitch_upper = 5719 - pitch_angle;
    uint32 pitch_upper_correction = (sint32)pitch_upper >> 31 & pitch_upper;
    rider->controls.pitch_angle = pitch_angle + ((sint32)(pitch_angle + 5719) >> 31 & 0 - 5719u - pitch_angle) + pitch_upper_correction;
    return pitch_upper_correction;
}

void rider_update_pair_route(RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x80037104, "SLUS_010.53");
    ACTOR_SPATIAL *spatial = &rider->motion.spatial;
    ROAD_ROUTE record = {0};
    uint32 use_position, scale, flags;
    RIDER_ACTOR *paired;
    const sint32 *origin;

    record.state.block_ref = spatial->route.state.block_ref;
    record.state.route_ref = spatial->route.state.route_ref;
    record.state.segment_ref = spatial->route.state.segment_ref;
    record.state.piece_ref = spatial->route.state.piece_ref;
    use_position = (rider->motion.mode_flags & 0x600) != 0;
    scale = spatial->collision.half_length;
    origin = use_position ? spatial->position.values : spatial->collision.origin.values;
    if (!use_position)
        scale <<= 1;
    vector3_add_scaled(origin, spatial->collision.basis.values + 6, scale, spatial->geometry.vertices[4].values);
    road_route_update_piece(&rider->motion.spatial, &rider->motion.descriptor, &record, spatial->geometry.vertices[4].values);
    paired = rider->motion.paired_rider;
    rider->motion.ahead_piece = record.state.piece_ref;
    if (!paired)
        return;
    if (!rider->list_node.next)
        return;
    if (use_position)
        origin = spatial->position.values;
    else
    {
        vector3_add_scaled(spatial->collision.origin.values, spatial->collision.basis.values + 6, spatial->collision.half_length, paired->motion.spatial.collision.origin.values);
        origin = paired->motion.spatial.collision.origin.values;
    }
    vector3_add_scaled(origin, spatial->collision.basis.values, spatial->collision.half_width + paired->motion.spatial.collision.half_width, paired->motion.spatial.position.values);
    if (rider->motion.input_flags & 0x08000000)
        flags = paired->motion.spatial.surface_contact.state.flags & ~32;
    else
    {
        road_correct_route(&paired->motion.spatial, &paired->motion.descriptor);
        flags = paired->motion.spatial.surface_contact.state.flags | 32;
    }
    paired->motion.spatial.surface_contact.state.flags = flags;
    road_follow_position(&paired->motion.spatial, &paired->motion.descriptor);
}

uint32 rider_update_pair_routes(void)
{
    FUNCTION_MARKER(0x80037338, "SLUS_010.53");
    uint32 flags;
    for (uint32 index = 0; index < rider_movement_queue.count; ++index)
    {
        RIDER_ACTOR *rider = rider_movement_queue.riders[index];
        if (rider->pose.ground_ref.kind)
        {
            rider->motion.spatial.surface_contact.state.flags &= 0xffffff7f;
            rider->motion.state_flags &= 0xfbffffff;
        }
        else
        {
            rider->motion.spatial.surface_contact.state.flags |= 0x80;
            rider->motion.state_flags |= 0x04000000;
        }
        if (rider->motion.input_flags & 0x08000000)
            flags = rider->motion.spatial.surface_contact.state.flags & 0xffffffdf;
        else
        {
            road_correct_route(&rider->motion.spatial, &rider->motion.descriptor);
            flags = rider->motion.spatial.surface_contact.state.flags | 0x20;
        }
        rider->motion.spatial.surface_contact.state.flags = flags;
        road_follow_position(&rider->motion.spatial, &rider->motion.descriptor);
        if (rider->motion.state_flags & 0x40000)
        {
            const RIDER_SUPPORT *contact = &rider->pose.contact_ref;
            int valid = contact->kind == RIDER_SUPPORT_ACTOR && contact->source.actor.descriptor && contact->source.actor.spatial;
            XASSERT(valid);

            rider->motion.spatial.road_position.direction = contact->source.actor.spatial->road_position.direction;
        }
        rider_update_pair_route(rider);
    }

    return 0;
}

uint32 rider_update_environment_flags(void)
{
    FUNCTION_MARKER(0x8003AE24, "SLUS_010.53");
    RIDER_STATE *descriptor;
    uint32 route_key;
    RACE_INTERSECTION_LINK link;
    if (!rider_movement_queue.count)
        return 0x800D0000;
    for (uint32 index = 0; index < rider_movement_queue.count; ++index)
    {
        RIDER_ACTOR *rider = rider_movement_queue.riders[index];
        XASSERT(rider);

        road_sync_intersection(&rider->motion.spatial, &rider->motion.descriptor, 1, NULL);
        if (rider->motion.paired_rider)
            rider->motion.paired_rider->motion.spatial.intersection = rider->motion.spatial.intersection;
        descriptor = rider->descriptor;
        descriptor->flags = ((uint8)(descriptor->flags & 127));
        if (((uint32)((sint16)race_layout.intersection_count)) != 0xffffffff && rider->motion.body->mode < 3 && (rider->motion.descriptor.state.tag < cur_session->player_count || (rider->descriptor->kind_flags & 15) != 2))
        {
            route_key = rider->motion.spatial.road_position.route_key;
            if (!(route_key >> 16))
            {
                if (road_intersection_find_link(rider->motion.spatial.intersection, route_key & 65535, &link) && (link.direction ^ rider->motion.spatial.road_position.direction) & 0x80000000)
                {
                    descriptor = rider->descriptor;
                    descriptor->flags = ((uint8)(descriptor->flags | 128));
                }
            }
        }
        road_update_environment_flags(&rider->motion.model.flags, &rider->motion.descriptor, &rider->motion.spatial, &rider->motion.model);
    }

    return 0;
}

uint32 rider_update_race_progress(void)
{
    FUNCTION_MARKER(0x8003B520, "SLUS_010.53");
    sint32 prev_progress;
    sint32 race_progress;
    sint32 limit;
    RIDER_STATE *descriptor;
    RIDER_ACTOR *linked;
    for (uint32 index = 0; index < rider_movement_queue.count; ++index)
    {
        RIDER_ACTOR *rider = rider_movement_queue.riders[index];
        XASSERT(rider);

        prev_progress = rider->motion.spatial.race_progress;
        race_progress = road_compute_distance(&rider->motion.spatial, &rider->motion.descriptor);
        rider->motion.spatial.race_progress = race_progress;
        limit = 0x649581;
        while (race_progress < limit)
        {
            descriptor = rider->descriptor;
            if (descriptor->event_marks & 1)
                break;
            if (limit < prev_progress)
                descriptor->event_marks = ((uint8)(descriptor->event_marks | 1));
            else
                limit += 0xFFE6DAA0;
            race_progress = rider->motion.spatial.race_progress;
        }

        linked = rider->motion.paired_rider;
        if (linked)
            linked->motion.spatial.race_progress = rider->motion.spatial.race_progress;
    }

    return 0;
}

uint32 rider_update_road_surfaces(void)
{
    FUNCTION_MARKER(0x8003E150, "SLUS_010.53");
    RIDER_ACTOR *linked;
    for (uint32 index = 0; index < rider_movement_queue.count; ++index)
    {
        RIDER_ACTOR *rider = rider_movement_queue.riders[index];
        XASSERT(rider);

        road_update_surface(&rider->motion.spatial, &rider->motion.descriptor);
        linked = rider->motion.paired_rider;
        if (linked)
            road_update_surface(&linked->motion.spatial, &linked->motion.descriptor);
        if (rider->motion.mode_flags & 0x800)
            rider->motion.spatial.surface_contact.state.flags |= 0x40;
    }

    return 0;
}

uint32 rider_has_road_link(const RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x8003B8F4, "SLUS_010.53");
    if (!rider)
        return 0;
    const ACTOR_SPATIAL *spatial = &rider->motion.spatial;
    ROAD_INTERSECTION_REFERENCE intersection = spatial->intersection;
    if (!intersection.record)
        return 0;
    uint32 id = spatial->road_position.route_key;
    if (id >> 16 == 1)
        return (id & 65535) == intersection.record->id;
    return road_intersection_find_link(intersection, id & 65535, NULL) != 0;
}

static uint32 finish_mode_transition(RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x80072994, "RASHCDG.BIN");
    RIDER_BODY_STATE *linked = rider->motion.body;
    uint32 flags;
    uint32 mode_flags;
    rider->motion.state_flags &= 0xC0018200;
    XASSERT(linked);

    if (linked->action_flags & 0x10)
    {
        RIDER_ACTOR *paired = rider->motion.paired_rider;
        XASSERT(paired && paired->motion.body);

        rider_body_resolve_pending_launch(paired->motion.body);
    }
    rider_body_resolve_pending_launch(linked);
    flags = rider->motion.mode_flags & 0xFFFC7F1F;
    rider->dynamics.effect_time = 0;
    rider->motion.mode_flags = flags;
    if (flags & 0x10)
    {
        rider->dynamics.heading_target = 0;
        rider->dynamics.heading_rate = 0;
        rider->dynamics.heading_accel = ((sint32)((uint32)rider->dynamics.heading_angle) > 0 ? -196608 : 196608);
        rider->dynamics.bank_target = 0;
        rider->dynamics.heading_target = rider->dynamics.heading_angle;
        rider->dynamics.bank_rate = ((sint32)((uint32)rider->dynamics.bank_angle) > 0 ? -65536 : 65536);
        if (flags & 0x600)
            flags &= ~0x10;
        rider->motion.mode_flags = flags;
    }
    else if (flags & 0xF)
    {
        if (flags & 2 && linked->mode >= 2)
        {
            flags = flags & 0xFFFFFFF9 | 4;
            rider->motion.mode_flags = flags;
        }
        if (flags & 0x600)
            rider->dynamics.side_gravity = rider->motion.spatial.motion_response.state.accumulator;
        else
        {
            vector3_add_scaled(rider->motion.spatial.collision.origin.values, rider->motion.spatial.collision.basis.values + 6, rider->motion.spatial.collision.half_length, rider->pose.pivot_pos.values);
            if (rider->motion.impact_state && rider->motion.spatial.motion_response.state.accumulator)
            {
                vector3_rotate_pair_short(rider->motion.spatial.collision.basis.values + 6, rider->motion.spatial.collision.basis.values, -(sint32)(((sint64)652 * (sint32)fixed_mul(rider->motion.spatial.motion_response.state.accumulator, rider->motion.impact_state)) >> 16));
            }
            if (!(rider->motion.mode_flags & 0xC))
                rider->dynamics.effect_time = rider->motion.impact_state;
        }
        rider->dynamics.steer_rate = 0;
        rider->dynamics.steer_accel = 0;
        rider->dynamics.heading_rate = 0;
        rider->dynamics.heading_accel = 0;
        rider->controls.steer_accel = 0;
    }
    mode_flags = rider->motion.mode_flags & 0xFFFFEFFF;
    rider->motion.mode_flags = mode_flags;
    return mode_flags;
}

uint32 rider_update_motion_list(RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x80071BCC, "RASHCDG.BIN");
    RIDER_LIST_NODE *list;
    uint32 flags;
    if (!(sint16)rider->motion.spatial.participation_flags.word)
        list = (&rider_lists.heads[0]);
    else
    {
        flags = rider->motion.mode_flags;
        if (flags & 0x600)
        {
            uint32 state = flags & 0x1FF;
            if (flags & 0x800)
            {
                rider_update_steering_dynamics(rider);
                flags = rider->motion.mode_flags;
                state = flags & 0x1FF;
            }
            if (state && flags & 0x1000)
                finish_mode_transition(rider);
            list = (rider->motion.mode_flags & 0x400) ? (&rider_lists.heads[2]) : (&rider_lists.heads[4]);
        }
        else if (flags & 0x1FF)
        {
            if (flags & 0x800)
                rider_begin_mode_transition(rider);
            if (rider->motion.mode_flags & 0x1000)
                finish_mode_transition(rider);
            list = (&rider_lists.heads[3]);
        }
        else
        {
            rider_publish_paired_motion_response(rider);
            list = (&rider_lists.heads[1]);
        }
    }
    RIDER_LIST_NODE *node = &rider->list_node;
    node->next->prev = node->prev;
    node->prev->next = node->next;
    list->prev->next = node;
    node->prev = list->prev;
    list->prev = node;
    node->next = list;
    flags = rider->motion.mode_flags & 0xF7FFFFFF;
    rider->motion.mode_flags = flags;
    return flags;
}

uint32 rider_update_displacement_motion(RIDER_ACTOR *rider)
{
    VEC3 vector;
    RIDER_ACTOR *linked;
    sint32 length;
    sint32 root;
    sint32 reciprocal;
    FUNCTION_MARKER(0x800A8FE8, "RASHCDG.BIN");
    XASSERT(rider != NULL);
    XASSERT(rider);

    if (!(rider->motion.mode_flags & 0x01000000))
        return 0;
    rider->motion.mode_flags &= 0xFEFFFFFF;
    vector.x = rider->motion.spatial.position.x - rider->motion.spatial.previous_position.x;
    vector.y = rider->motion.spatial.position.y - rider->motion.spatial.previous_position.y;
    vector.z = rider->motion.spatial.position.z - rider->motion.spatial.previous_position.z;
    length = vector3_length_sq(vector.values);
    if (length < 132)
        return 0;
    if (!(rider->motion.mode_flags & 0x02000000))
    {
        rider->contact.cached_dir = rider->motion.spatial.direction;
        rider->contact.cached_speed = rider->motion.spatial.speed;
        rider->motion.mode_flags |= 0x02000000;
    }
    root = fixed_sqrt12(length) << 2;
    rider->motion.spatial.speed = fixed_signed_ratio(root, collision_state.time_step);
    if (root < 0)
    {
        uint32 magnitude = -root;
        uint32 denominator = (magnitude >> 1) + (((sint32)magnitude - 2) >> 31);
        reciprocal = denominator ? -(sint32)(0x80000000 / denominator) : 0;
    }
    else
    {
        uint32 denominator = ((uint32)root >> 1) + (uint32)(((sint32)(uint32)root - 2) >> 31);
        reciprocal = denominator ? (sint32)(0x80000000 / denominator) : 0;
    }
    vector3_scale_to_short(reciprocal, vector.values, rider->motion.spatial.direction.values);
    linked = rider->motion.paired_rider;
    if (linked && rider->list_node.next)
    {
        rider->motion.mode_flags |= 0x01000000;
        rider_update_displacement_motion(linked);
    }
    return 1;
}

static void update_engine_list(RIDER_LIST_NODE *list, sint32 delta)
{
    FUNCTION_MARKER(0x80079B20, "RASHCDG.BIN");
    RIDER_LIST_NODE *node = list->prev;
    while (node != list)
    {
        RIDER_ACTOR *rider = node->rider;
        ACTOR_SPATIAL *spatial = &rider->motion.spatial;
        sint32 gear;
        RIDER_PHYSICS *specification = rider->physics;
        uint32 gear_ratio = specification->gear_ratios[(uint32)(sint32)((sint8)rider->pose.gear)];
        uint32 state_flags;
        uint32 rpm_offset;
        uint32 curve_index;
        uint32 curve_fraction;
        sint32 curve_power;
        uint32 rpm;
        uint32 power;
        uint32 candidate_rpm;
        uint32 candidate_power;
        sint32 candidate_ratio;
        uint32 pitch_accel, pitch_rate, pitch_angle;
        int has_pitch_motion = (uint32)rider->controls.pitch.motion.rate != 0;
        int reconsider_gear = 0;
        int pitch_rate_crossed = 0;
        if (!has_pitch_motion)
            has_pitch_motion = ((uint32)rider->controls.pitch.motion.accel) != 0;
        if (rider->motion.speed >= 13107 || (rider->motion.input_flags & 0x42) != 0x42 || rider->motion.mode_flags & 0x7FF || rider_body_require(rider->motion.body)->mode >= 2 || rider->motion.state_flags & 0x40000 || has_pitch_motion || rider->motion.input_flags & 0x08000000)
        {
            state_flags = rider->motion.state_flags;
            if (state_flags & 0x08000000)
            {
                state_flags &= 0xF7FFFFFF;
                rider->motion.state_flags = state_flags;
                if (!has_pitch_motion || ((sint32)rider->controls.pitch_angle) >= 0)
                {
                    if (rider->motion.input_flags & 2)
                        rider->motion.state_flags = state_flags | 0x10000000;
                    rider->dynamics.drive_slip = 0;
                    rider->controls.pitch_angle = 0;
                }
            }
            else
                rider->motion.state_flags = state_flags & 0xF7FFFFFF;
        }
        else
            rider_update_stationary_motion(rider, delta);

        if (!(rider->motion.state_flags & 0x08000000))
        {
            uint32 input_flags = rider->motion.input_flags;
            if ((sint32)rider->controls.engine_rpm >= (sint32)specification->rpm_max)
                input_flags |= 0x00800000;
            rider->motion.input_flags = input_flags;
            if (input_flags & 0x00800000)
            {
                int airborne = (rider->motion.mode_flags & 0x600) != 0;
                sint32 rpm_rate = -655360000;
                if (airborne)
                {
                    if (input_flags & 2)
                        rpm_rate = 655360000;
                    else if (!(input_flags & 0x40))
                        rpm_rate = -6553600;
                }
                uint32 next_rpm = rider->controls.engine_rpm + (uint32)fixed_mul(rpm_rate, delta);
                rider->controls.engine_rpm = next_rpm;
                if (airborne)
                {
                    uint32 rpm_headroom = specification->rpm_max - next_rpm;
                    rider->controls.engine_rpm = next_rpm + ((sint32)(next_rpm - specification->rpm_min) >> 31 & specification->rpm_min - next_rpm) + ((sint32)rpm_headroom >> 31 & rpm_headroom);
                }
                else
                {
                    if ((sint32)next_rpm < (sint32)specification->rpm_max)
                    {
                        reconsider_gear = 1;
                        input_flags = rider->motion.input_flags;
                        rider->controls.engine_rpm = specification->rpm_max - 6553;
                        rider->motion.input_flags = input_flags & 0xFF7FFFFF;
                    }
                }
                uint32 engine_rpm = rider->controls.engine_rpm;
                uint32 coupled_speed = fixed_unsigned_ratio((sint32)engine_rpm > 0 ? engine_rpm : (0 - engine_rpm), (sint32)gear_ratio > 0 ? gear_ratio : (0 - gear_ratio));
                if ((sint32)engine_rpm > 0 != (sint32)gear_ratio > 0)
                    coupled_speed = 0 - coupled_speed;
                rider->motion.speed = coupled_speed;
                goto evaluate_power;
            }
            if (!(input_flags & 2))
                rider->motion.state_flags &= 0xEFFFFFFF;
            else if (rider->motion.speed < 13107)
            {
                state_flags = rider->motion.state_flags;
                if (state_flags & 0x10000000)
                    rider->motion.state_flags = state_flags | 1;
                else
                {
                    if ((sint32)rider->dynamics.net_drag < 0)
                    {
                        uint32 opposing_drag = (uint32)((uint64)((sint64)(sint32)(0 - rider->dynamics.net_drag) * 72089) >> 16);
                        uint32 required_curve_power = fixed_unsigned_ratio((sint32)opposing_drag > 0 ? opposing_drag : (0 - opposing_drag), (sint32)gear_ratio > 0 ? gear_ratio : (0 - gear_ratio));
                        if ((sint32)opposing_drag > 0 != (sint32)gear_ratio > 0)
                            required_curve_power = 0 - required_curve_power;
                        curve_index = 0;
                        rpm = specification->rpm_min;

                        while ((sint32)required_curve_power >= ((sint32)rider_physics_curve(specification, curve_index)))
                        {
                            uint32 rpm_step = specification->rpm_step;
                            ++curve_index;
                            rpm += rpm_step;

                            if (curve_index >= 29)
                                break;
                        }
                        if (curve_index >= 29)
                            rider->controls.engine_rpm = 0;
                        else if (!curve_index)
                            rider->controls.engine_rpm = rpm;
                        else
                        {
                            uint32 upper_curve_power = specification->power_curve[curve_index];
                            uint32 power_to_upper = upper_curve_power - required_curve_power;
                            uint32 power_span = upper_curve_power - specification->power_curve[curve_index - 1];
                            uint32 upper_fraction = fixed_unsigned_ratio((sint32)power_to_upper > 0 ? power_to_upper : (0 - power_to_upper), (sint32)power_span > 0 ? power_span : (0 - power_span));
                            if ((sint32)power_to_upper > 0 != (sint32)power_span > 0)
                                upper_fraction = 0 - upper_fraction;
                            rider->controls.engine_rpm = rpm - (uint32)((uint64)((sint64)(sint32)upper_fraction * (sint32)specification->rpm_step) >> 16);
                        }
                        rider->motion.state_flags |= 1;
                    }
                }
            }
            if (!(rider->motion.state_flags & 1))
            {
                rider->controls.engine_rpm = (uint32)((uint64)((sint64)rider->motion.speed * (sint32)gear_ratio) >> 16);
                reconsider_gear = 1;
            }
            else
            {
                uint32 engine_rpm = rider->controls.engine_rpm;
                sint32 wheel_speed = rider->motion.speed;
                uint32 coupled_speed = fixed_unsigned_ratio((sint32)engine_rpm > 0 ? engine_rpm : 0 - engine_rpm, (sint32)gear_ratio > 0 ? gear_ratio : 0 - gear_ratio);
                if ((sint32)engine_rpm > 0 != (sint32)gear_ratio > 0)
                    coupled_speed = 0 - coupled_speed;
                if (wheel_speed >= (sint32)coupled_speed || !(rider->motion.input_flags & 2))
                {
                    rider->motion.state_flags &= 0xEFFFFFFE;
                    reconsider_gear = 1;
                }
                else
                    reconsider_gear = 1;
            }
        }
    evaluate_power:
        rpm = rider->controls.engine_rpm;
        curve_power = 0;
        if ((sint32)rpm < ((sint32)specification->rpm_max))
        {
            rpm_offset = rpm - specification->rpm_min;
            if ((sint32)rpm_offset < 6553)
                curve_power = specification->power_curve[0];
            else
            {
                curve_index = specification->rpm_step ? (uint32)((sint32)rpm_offset / (sint32)specification->rpm_step) : 0xFFFFFFFF;
                curve_fraction = fixed_unsigned_ratio(rpm_offset, (sint32)specification->rpm_step > 0 ? specification->rpm_step : 0 - specification->rpm_step);
                if ((sint32)specification->rpm_step <= 0)
                    curve_fraction = 0 - curve_fraction;
                curve_fraction -= curve_index << 16;

                if ((sint32)curve_fraction < 65)
                    curve_power = rider_physics_curve(specification, curve_index);
                else
                {
                    uint32 upper_curve_power = rider_physics_curve(specification, curve_index + 1);
                    uint32 power_gap = upper_curve_power - rider_physics_curve(specification, curve_index);
                    if ((sint32)power_gap < 6)
                        curve_power = upper_curve_power;
                    else
                    {
                        sint32 curve_power_delta = (uint32)fixed_mul(curve_fraction, power_gap << 10);
                        curve_power = rider_physics_curve(specification, curve_index) + curve_power_delta / 1024;
                    }
                }
            }
        }
        power = (uint32)((uint64)((sint64)(sint32)gear_ratio * curve_power) >> 16);
        if (reconsider_gear)
        {
            gear = ((sint8)rider->pose.gear);
            if (gear > 0)
            {
                candidate_ratio = specification->gear_ratios[(uint32)(gear - 1)];
                candidate_rpm = (uint32)fixed_mul(rider->motion.speed, candidate_ratio);
                curve_power = 0;
                if ((sint32)candidate_rpm < ((sint32)specification->rpm_max))
                {
                    rpm_offset = candidate_rpm - specification->rpm_min;
                    if ((sint32)rpm_offset < 6553)
                        curve_power = specification->power_curve[0];
                    else
                    {
                        curve_index = specification->rpm_step ? (uint32)((sint32)rpm_offset / (sint32)specification->rpm_step) : 0xFFFFFFFF;
                        curve_fraction = fixed_unsigned_ratio(rpm_offset, (sint32)specification->rpm_step > 0 ? specification->rpm_step : 0 - specification->rpm_step);
                        if ((sint32)specification->rpm_step <= 0)
                            curve_fraction = 0 - curve_fraction;
                        curve_fraction -= curve_index << 16;

                        if ((sint32)curve_fraction < 65)
                            curve_power = rider_physics_curve(specification, curve_index);
                        else
                        {
                            uint32 upper_curve_power = rider_physics_curve(specification, curve_index + 1);
                            uint32 power_gap = upper_curve_power - rider_physics_curve(specification, curve_index);
                            if ((sint32)power_gap < 6)
                                curve_power = upper_curve_power;
                            else
                            {
                                sint32 curve_power_delta = (uint32)fixed_mul(curve_fraction, power_gap << 10);
                                curve_power = rider_physics_curve(specification, curve_index) + curve_power_delta / 1024;
                            }
                        }
                    }
                }
                candidate_power = (uint32)fixed_mul(candidate_ratio, curve_power);
                if ((sint32)power < (sint32)candidate_power)
                {
                    power = candidate_power;
                    rider->controls.engine_rpm = candidate_rpm;
                    rider->pose.gear = (uint8)(rider->pose.gear - 1);
                }
            }
            gear = ((sint8)rider->pose.gear);
            if (gear < specification->gear_count - 1)
            {
                candidate_ratio = specification->gear_ratios[(uint32)(gear + 1)];
                candidate_rpm = (uint32)((uint64)((sint64)rider->motion.speed * candidate_ratio) >> 16);
                curve_power = 0;
                if ((sint32)candidate_rpm < ((sint32)specification->rpm_max))
                {
                    rpm_offset = candidate_rpm - specification->rpm_min;
                    if ((sint32)rpm_offset < 6553)
                        curve_power = specification->power_curve[0];
                    else
                    {
                        curve_index = specification->rpm_step ? (uint32)((sint32)rpm_offset / (sint32)specification->rpm_step) : 0xFFFFFFFF;
                        curve_fraction = fixed_unsigned_ratio(rpm_offset, (sint32)specification->rpm_step > 0 ? specification->rpm_step : 0 - specification->rpm_step);
                        if ((sint32)specification->rpm_step <= 0)
                            curve_fraction = 0 - curve_fraction;
                        curve_fraction -= curve_index << 16;

                        if ((sint32)curve_fraction < 65)
                            curve_power = rider_physics_curve(specification, curve_index);
                        else
                        {
                            uint32 upper_curve_power = rider_physics_curve(specification, curve_index + 1);
                            uint32 power_gap = upper_curve_power - rider_physics_curve(specification, curve_index);
                            if ((sint32)power_gap < 6)
                                curve_power = upper_curve_power;
                            else
                            {
                                sint32 curve_power_delta = (uint32)fixed_mul(curve_fraction, power_gap << 10);
                                curve_power = rider_physics_curve(specification, curve_index) + curve_power_delta / 1024;
                            }
                        }
                    }
                }
                candidate_power = (uint32)((uint64)((sint64)candidate_ratio * curve_power) >> 16);
                if ((sint32)power < (sint32)candidate_power && rider->motion.input_flags & 2)
                {
                    power = candidate_power;
                    rider->controls.engine_rpm = candidate_rpm;
                    rider->pose.gear = (uint8)(rider->pose.gear + 1);
                }
            }
        }
        rider->controls.drive_limit = power;
        if (rider->motion.state_flags & 0x200)
            rider->controls.drive_limit = ((uint32)fixed_mul(specification->boost_power_scale, power));
        if (rider->motion.mode_flags & 0x600)
            goto next_actor;
        if (rider->motion.state_flags & 0x200000)
        {
            rider->controls.pitch.motion.rate = 0;
            rider->controls.pitch.motion.accel = 0;
            rider->motion.state_flags &= 0xFFFFB79F;
            rider->motion.input_flags &= 0xFFFFF7FF;
            goto integrate_pitch;
        }
        pitch_accel = rider->controls.pitch.motion.accel;
        if (pitch_accel)
        {
            uint32 pitch_rate_step = (uint32)fixed_mul(pitch_accel, delta);
            pitch_rate = rider->controls.pitch.motion.rate;
            sint32 next_pitch_rate = pitch_rate + pitch_rate_step;
            pitch_rate_crossed = next_pitch_rate <= 0 && (sint32)pitch_rate > 0 || next_pitch_rate >= 0 && (sint32)pitch_rate < 0;
            if (!rider->controls.pitch_angle)
                pitch_rate_crossed = 0;
            rider->controls.pitch.motion.rate = next_pitch_rate;
        }
        else if (rider->controls.pitch_angle)
            pitch_rate_crossed = ((uint32)rider->controls.pitch.motion.rate) == 0;
        if (!rider->controls.pitch_angle && !rider->controls.pitch.motion.rate)
        {
            rider->controls.pitch.motion.accel = 0;
            rider->motion.state_flags &= 0xFFFFF7FF;
        }
    integrate_pitch:
        if (rider->controls.pitch.motion.rate || rider->controls.pitch.motion.accel)
        {
            uint32 next_pitch_angle;
            pitch_accel = rider->controls.pitch.motion.accel;
            if (pitch_accel)
            {
                uint32 pitch_time = rider->controls.pitch.motion.ticks + delta;
                rider->controls.pitch.motion.ticks = pitch_time;
                sint32 accel_rate_step = (uint32)fixed_mul(pitch_accel, pitch_time);
                pitch_time = rider->controls.pitch.motion.ticks;
                uint32 pitch_angle_step = (uint32)fixed_mul(pitch_time, ((uint32)rider->controls.pitch.motion.rate) - accel_rate_step / 2);
                next_pitch_angle = rider->controls.pitch.motion.origin + pitch_angle_step;
            }
            else
            {
                uint32 pitch_angle_step = (uint32)fixed_mul(rider->controls.pitch.motion.rate, delta);
                next_pitch_angle = rider->controls.pitch_angle + pitch_angle_step;
            }
            if ((sint32)next_pitch_angle <= 0 && (sint32)rider->controls.pitch_angle > 0 || (sint32)next_pitch_angle >= 0 && (sint32)rider->controls.pitch_angle < 0)
            {
                sint32 sound_x = spatial->position.x;
                sint32 sound_z = spatial->position.z;
                rider->controls.pitch.motion.accel = 0;
                rider->controls.pitch.motion.rate = 0;
                rider->controls.pitch_angle = 0;
                rider->motion.state_flags &= 0xFFFFBF9F;
                rider->motion.input_flags &= 0xFFFFF7FF;
                race_audio_play_positioned_sound(sound_x, sound_z, 54, 0);
            }
            else
                rider->controls.pitch_angle = next_pitch_angle;
            pitch_angle = rider->controls.pitch_angle;
            if (pitch_angle)
            {
                pitch_rate = rider->controls.pitch.motion.rate;
                if ((sint32)(pitch_angle ^ pitch_rate) >= 0 && !(rider->motion.mode_flags & 0xC))
                {
                    pitch_accel = rider->controls.pitch.motion.accel;
                    if (!pitch_accel)
                        rider->controls.pitch.motion.rate = 0 - pitch_rate;
                    else if ((sint32)(pitch_accel ^ pitch_rate) >= 0)
                        rider->controls.pitch.motion.accel = 0 - pitch_accel;
                }
            }
        }
        if (rider->controls.pitch_angle && (sint32)(pitch_rate = rider->controls.pitch.motion.rate) < 0)
        {
            uint32 pitch_speed_delta = (uint32)fixed_mul(pitch_rate, spatial->collision.half_length);
            spatial->speed = rider->motion.speed - pitch_speed_delta;
        }
        else
            spatial->speed = rider->motion.speed;
        state_flags = rider->motion.state_flags;
        if (state_flags & 0x40)
        {
            if (pitch_rate_crossed)
            {
                if (rider->motion.speed > 58594 && ((sint32)rider->controls.brake_command) > 0)
                {
                    rider->controls.pitch.motion.rate = 0;
                    rider->controls.pitch.motion.accel = 0;
                }
                else
                {
                    pitch_angle = rider->controls.pitch_angle;
                    uint32 return_accel = fixed_unsigned_ratio(0x80000, (sint32)pitch_angle > 0 ? pitch_angle : (0 - pitch_angle));
                    if ((sint32)pitch_angle > 0)
                        return_accel = 0 - return_accel;
                    uint32 accel_headroom = 32768000 - return_accel;
                    rider->controls.pitch.motion.accel = return_accel + ((sint32)(return_accel + 32768000) >> 31 & 0 - 32768000u - return_accel) + ((sint32)accel_headroom >> 31 & accel_headroom);
                    rider->controls.pitch.motion.ticks = 0;
                    rider->controls.pitch.motion.origin = rider->controls.pitch_angle;
                }
            }
        }
        else if (state_flags & 0x20)
        {
            if (!pitch_rate_crossed && (((sint32)((uint32)rider->controls.pitch.motion.rate)) < 0 || rider->controls.drive_command && rider->motion.speed > 146485))
            {
                if (((sint32)rider->controls.brake_command) > 0)
                {
                    rider->controls.pitch.motion.accel = 0;
                    rider->controls.pitch.motion.rate = 0xFFFE0000;
                }
            }
            else
            {
                pitch_angle = rider->controls.pitch_angle;
                uint32 return_accel = fixed_unsigned_ratio(0x20000, (sint32)pitch_angle > 0 ? pitch_angle : (0 - pitch_angle));
                if ((sint32)pitch_angle > 0)
                    return_accel = 0 - return_accel;
                uint32 accel_headroom = 32768000 - return_accel;
                rider->controls.pitch.motion.accel = return_accel + ((sint32)(return_accel + 32768000) >> 31 & 0 - 32768000u - return_accel) + ((sint32)accel_headroom >> 31 & accel_headroom);
                rider->controls.pitch.motion.ticks = 0;
                rider->controls.pitch.motion.rate = 0;
                rider->controls.pitch.motion.origin = rider->controls.pitch_angle;
            }
        }
        if (!(rider->motion.state_flags & 0x400))
        {
            if (!(rider->motion.mode_flags & 0x7FF) || rider->motion.mode_flags & 0x800)
                goto smooth_ground_pitch;
        }
        uint32 heading_accel = rider->dynamics.heading_accel;
        if (heading_accel)
        {
            uint32 next_heading_rate = rider->dynamics.heading_rate + (uint32)fixed_mul(heading_accel, delta);
            rider->dynamics.heading_rate = next_heading_rate;
            rider->dynamics.effect_time += delta;
        }
        uint32 heading_rate = rider->dynamics.heading_rate;
        if (heading_rate)
        {
            uint32 next_heading_angle;
            uint32 heading_endpoint;
            heading_accel = rider->dynamics.heading_accel;
            if (heading_accel)
            {
                sint32 accel_rate_step = (uint32)fixed_mul(heading_accel, rider->dynamics.effect_time);
                uint32 heading_step = (uint32)fixed_mul(rider->dynamics.effect_time, ((uint32)rider->dynamics.heading_rate) - accel_rate_step / 2);
                next_heading_angle = rider->dynamics.heading_target + heading_step;
                heading_endpoint = rider->motion.mode_flags & 0x20000 ? ((sint32)((uint32)rider->dynamics.steer_angle) > 0 ? 102943 : 0 - 102943u) : 0;
            }
            else
            {
                next_heading_angle = rider->dynamics.heading_angle + (uint32)fixed_mul(heading_rate, delta);
                heading_endpoint = rider->dynamics.heading_target;
            }
            uint32 retain_heading_mask = 0;
            if ((sint32)next_heading_angle >= (sint32)heading_endpoint && (sint32)heading_endpoint < (sint32)((uint32)rider->dynamics.heading_angle))
                retain_heading_mask = 0xFFFFFFFF;
            else if ((sint32)heading_endpoint >= (sint32)next_heading_angle && (sint32)((uint32)rider->dynamics.heading_angle) < (sint32)heading_endpoint)
                retain_heading_mask = 0xFFFFFFFF;
            rider->dynamics.heading_angle = heading_endpoint + (retain_heading_mask & next_heading_angle - heading_endpoint);
            heading_rate = rider->dynamics.heading_rate;
            heading_accel = rider->dynamics.heading_accel;
            rider->dynamics.heading_rate = retain_heading_mask & heading_rate;
            rider->dynamics.heading_accel = retain_heading_mask & heading_accel;
        }
    smooth_ground_pitch:
        if (((sint8)rider->motion.model.part_idx) < 2)
        {
            uint32 ground_pitch_target = fixed_asin_angle((uint32)spatial->collision.basis.values[7] << 4);
            rider->pose.ground_pitch = (uint16)(rider->pose.ground_pitch + ((sint32)(uint32)((uint64)((sint64)(sint32)(uint32)((uint64)((sint64)(sint32)((ground_pitch_target - (sint16)rider->pose.ground_pitch) << 16) * 498073) >> 16) * delta) >> 16) >> 16));
        }
    next_actor:
        node = node->prev;
    }
}

static uint32 update_recovery_list(RIDER_LIST_NODE *list)
{
    RIDER_LIST_NODE *node;
    FUNCTION_MARKER(0x80078DB4, "RASHCDG.BIN");
    for (node = list->prev; node != list; node = node->prev)
    {
        RIDER_ACTOR *rider = node->rider;
        ACTOR_SPATIAL *spatial = &rider->motion.spatial;
        uint32 flags = rider->motion.mode_flags;
        RIDER_BODY_STATE *secondary = rider->motion.body;
        sint32 sign = spatial->road_position.direction >> 31;
        uint32 linked_mode;
        uint32 primary;
        RIDER_ACTOR *linked;
        uint32 mask;
        sint32 random_offset;
        if (((sint32)(spatial->road_position.direction + (uint32)sign ^ sign)) >= 3)
            flags ^= 0x00400000;
        rider->motion.mode_flags = flags;
        if (flags & 0x10)
        {
            if (rider->dynamics.heading_angle)
                continue;
            rider->motion.mode_flags = flags & ~0x10;
            uint32 attached_or_paired = rider_body_require(secondary)->mode < 2 || rider->motion.paired_rider && node->next;
            rider->motion.mode_flags |= ((0 - attached_or_paired) & 0x07FFF780) + 0x880;
            continue;
        }
        if (!(flags & 15))
            continue;
        flags = rider->motion.mode_flags;
        rider->controls.brake_command = 0;
        rider->controls.drive_command = 0;
        linked_mode = (flags & 0x600) != 0;
        rider->motion.input_flags &= 0xF8000000;
        primary = flags & 1;
        sint32 response = 0;
        if (((sint32)rider->dynamics.effect_time) < ((sint32)rider->dynamics.effect_duration))
            response = spatial->motion_response.state.accumulator;
        spatial->motion_response.state.accumulator = response;
        const sint16 *direction_source = linked_mode ? (spatial->world_basis.values + 6) : (spatial->collision.basis.values + 6);
        if (primary && (rider->motion.mode_flags & 0x2000 || ((sint32)vector3_dot(rider->pose.steer_dir, direction_source)) >= 0))
        {
            if (linked_mode)
            {
                uint32 dir_x = ((uint32)direction_source[0]) << 4;
                uint32 dir_z = ((uint32)direction_source[2]) << 4;
                uint32 dir_y = ((uint32)spatial->direction.y) << 4;
                uint32 horizontal_sq = (uint32)fixed_mul(dir_x, dir_x);
                horizontal_sq += (uint32)fixed_mul(dir_z, dir_z);
                if (((sint32)horizontal_sq) < 6)
                {
                    dir_x = 0;
                    dir_z = 655;
                    horizontal_sq = 6;
                }
                uint32 horizontal_limit = 0x10000 - ((uint32)fixed_mul(dir_y, dir_y));
                uint32 horizontal_ratio;
                if (((sint32)horizontal_limit) > 0)
                {
                    horizontal_limit = 0x10000 - ((uint32)fixed_mul(dir_y, dir_y));
                    horizontal_ratio = (((sint32)horizontal_sq) > 0) ? fixed_unsigned_ratio(horizontal_limit, horizontal_sq) : (0 - fixed_unsigned_ratio(horizontal_limit, 0 - horizontal_sq));
                }
                else
                {
                    horizontal_limit = ((uint32)fixed_mul(dir_y, dir_y)) - 0x10000;
                    horizontal_ratio = (((sint32)horizontal_sq) > 0) ? (0 - fixed_unsigned_ratio(horizontal_limit, horizontal_sq)) : fixed_unsigned_ratio(horizontal_limit, 0 - horizontal_sq);
                }
                uint32 horizontal_scale = fixed_sqrt12(horizontal_ratio) << 2;
                spatial->direction.x = ((uint16)(((sint32)((uint32)fixed_mul(horizontal_scale, dir_x))) >> 4));
                spatial->direction.z = ((uint16)(((sint32)((uint32)fixed_mul(horizontal_scale, dir_z))) >> 4));
                vector3_scale_short(spatial->speed, spatial->direction.values, spatial->movement.values);
            }
            else
            {
                uint16 axis_x = spatial->collision.basis.values[0];
                uint16 axis_z = spatial->collision.basis.values[2];
                spatial->direction.x = direction_source[0];
                spatial->direction.y = direction_source[1];
                uint32 direction_z = (uint16)direction_source[2];
                rider->pose.support_n[1] = spatial->collision.basis.values[1];
                rider->pose.support_n[0] = axis_x;
                rider->pose.support_n[2] = axis_z;
                spatial->direction.z = ((uint16)direction_z);
            }
            rider->motion.mode_flags |= 0x2000;
        }
        flags = rider->motion.mode_flags;
        if (flags & 8 || flags & 4 && rider_body_require(secondary)->mode < 2)
        {
            if (rider_body_require(secondary)->mode < 2)
            {
                uint32 pitch_angle = rider->controls.pitch_angle;
                if (((sint32)pitch_angle) < -45752)
                    pitch_angle = -45752;
                rider->controls.pitch_angle = pitch_angle;
                if (!linked_mode && ((sint32)pitch_angle) < 0 || ((sint32)rider->dynamics.effect_duration) < ((sint32)rider->dynamics.effect_time))
                {
                    uint32 body_flags = secondary->flags;
                    if (rider_body_require(secondary)->mode < 2)
                        body_flags |= 0x8000;
                    secondary->flags = body_flags;
                    if (rider_body_require(rider->motion.body)->action_flags & 0x10)
                    {
                        RIDER_ACTOR *paired = rider->motion.paired_rider;
                        XASSERT(paired);

                        RIDER_BODY_STATE *paired_body = paired->motion.body;
                        XASSERT(paired_body);

                        if (paired_body->mode < 2)
                            paired_body->flags |= 0x8000;
                    }
                }
            }
            flags = rider->motion.mode_flags;
            if (!(flags & 8) && (!linked_mode || !(flags & 4)))
                continue;
            if ((linked_mode || ((sint32)rider->controls.pitch_angle) >= -57190) && ((sint32)rider->dynamics.effect_duration) >= ((sint32)rider->dynamics.effect_time))
                continue;
            if (linked_mode)
            {
                if (rider->motion.mode_flags & 4)
                {
                    sint32 response_speed = spatial->speed;
                    if (response_speed < 0x20000)
                        response_speed = 0x20000;
                    uint32 basis_y = (uint16)spatial->collision.basis.values[1];
                    uint32 basis_z = (uint16)spatial->collision.basis.values[2];
                    spatial->motion_response.state.accumulator = response_speed;
                    rider->pose.basis.side.x = spatial->collision.basis.values[0];
                    rider->pose.basis.side.y = ((uint16)basis_y);
                    rider->pose.basis.side.z = ((uint16)basis_z);
                    goto recovery_finish;
                }
            }
            else
            {
                vector3_add_scaled(spatial->collision.origin.values, (spatial->collision.basis.values + 3), 0 - (spatial->collision.half_length << 1), spatial->position.values);
                vector3_add_scaled(spatial->position.values, (spatial->collision.basis.values + 6), spatial->collision.half_length, spatial->position.values);
            }
            sint32 recovery_speed = (uint32)fixed_mul(0xE666, secondary->spatial.speed);
            spatial->speed = recovery_speed;
            if (recovery_speed < 0xA0000)
                recovery_speed = 0xA0000;
            spatial->speed = recovery_speed;
            random_offset = (sint16)(random_next() % 284 - 142);
            random_offset = (sint16)((random_offset > 0) ? (random_offset + 142) : (random_offset - 142));
            sint32 direction_x_offset = random_offset * ((uint32)rider->pose.basis.forward.z);
            sint32 direction_z_offset = random_offset * ((uint32)rider->pose.basis.forward.x);
            spatial->direction.y = rider->pose.basis.forward.y;
            spatial->direction.x = ((uint16)(rider->pose.basis.forward.x + (direction_x_offset >> 12)));
            spatial->direction.z = ((uint16)(rider->pose.basis.forward.z - (direction_z_offset >> 12)));
            uint32 direction_pitch = fixed_asin_angle(((uint32)spatial->direction.y) << 4);
            uint32 vertical_direction = (uint16)rcos(0x4E3 - direction_pitch & 0xFFF);
            uint32 direction_speed = spatial->speed;
            if (((sint32)direction_speed) > 580648)
            {
                uint32 vertical_limit = (((sint32)direction_speed) > 0) ? (0 - fixed_unsigned_ratio(580648, direction_speed)) : fixed_unsigned_ratio(580648, 0 - direction_speed);
                vertical_limit >>= 4;
                if (((sint32)(vertical_limit << 16)) < ((sint32)(vertical_direction << 16)))
                    vertical_limit = vertical_direction;
                vertical_direction = vertical_limit;
            }
            if (spatial->direction.y != ((sint16)vertical_direction))
            {
                uint32 dir_x = ((uint32)spatial->direction.x) << 4;
                uint32 dir_z = ((uint32)spatial->direction.z) << 4;
                uint32 dir_y = ((uint32)((sint16)vertical_direction)) << 4;
                spatial->direction.y = ((uint16)vertical_direction);
                uint32 horizontal_sq = (uint32)fixed_mul(dir_x, dir_x);
                horizontal_sq += (uint32)fixed_mul(dir_z, dir_z);
                if (((sint32)horizontal_sq) < 6)
                {
                    dir_x = 0;
                    dir_z = 655;
                    horizontal_sq = 6;
                }
                uint32 horizontal_limit = 0x10000 - ((uint32)fixed_mul(dir_y, dir_y));
                uint32 horizontal_ratio;
                if (((sint32)horizontal_limit) > 0)
                {
                    horizontal_limit = 0x10000 - ((uint32)fixed_mul(dir_y, dir_y));
                    horizontal_ratio = (((sint32)horizontal_sq) > 0) ? fixed_unsigned_ratio(horizontal_limit, horizontal_sq) : (0 - fixed_unsigned_ratio(horizontal_limit, 0 - horizontal_sq));
                }
                else
                {
                    horizontal_limit = ((uint32)fixed_mul(dir_y, dir_y)) - 0x10000;
                    horizontal_ratio = (((sint32)horizontal_sq) > 0) ? (0 - fixed_unsigned_ratio(horizontal_limit, horizontal_sq)) : fixed_unsigned_ratio(horizontal_limit, 0 - horizontal_sq);
                }
                uint32 horizontal_scale = fixed_sqrt12(horizontal_ratio) << 2;
                spatial->direction.x = ((uint16)(((sint32)((uint32)fixed_mul(horizontal_scale, dir_x))) >> 4));
                spatial->direction.z = ((uint16)(((sint32)((uint32)fixed_mul(horizontal_scale, dir_z))) >> 4));
            }
            sint32 response_speed = spatial->speed;
            if (response_speed > 0xA0000)
                response_speed = 0xA0000;
            spatial->motion_response.state.accumulator = response_speed;
            random_offset = (sint16)(random_next() % 714 - 357);
            rider->pose.basis.side.x = ((uint16)(spatial->direction.z + (((sint32)(random_offset * ((uint32)spatial->direction.x))) >> 12)));
            sint32 side_z_offset = random_offset * ((uint32)spatial->direction.z);
            rider->dynamics.effect_duration = 0;
            uint32 direction_x = (uint16)spatial->direction.x;
            rider->pose.basis.side.y = ((uint16)(random_next() % 714 - 357));
            rider->pose.basis.side.z = ((uint16)((side_z_offset >> 12) - direction_x));
            vector3_normalize(rider->pose.basis.side.values);
        recovery_finish:
            flags = rider->motion.mode_flags;

            linked = rider->motion.paired_rider;
            rider->motion.mode_flags = flags & 0xFFF00200 | 0x40A00;
            if (linked && node->next)
                linked->motion.mode_flags |= 0x40000;
            uint32 pitch_angle = rider->controls.pitch_angle;
            if (((sint32)pitch_angle) < -57190)
                pitch_angle = -57190;
            rider->controls.pitch_angle = pitch_angle;
            continue;
        }
        if (primary)
            goto finish_motion;
        if (!linked_mode && ((sint32)((uint32)rider->controls.pitch.motion.rate)) < 0 && ((sint32)rider->controls.pitch_angle) <= 0)
            continue;
        if (linked_mode || rider_body_require(secondary)->mode < 2)
            goto finish_motion;
        uint32 steer_sign = ((sint32)(uint32)rider->dynamics.steer_angle) >> 31;
        if ((rider->dynamics.steer_angle + steer_sign ^ steer_sign) == 0x1921F)
            goto finish_motion;
        if (rider->dynamics.steer_accel || rider->motion.mode_flags & 0x4000)
            continue;
        uint32 pitch_recovery_ratio = 0x8000;
        uint32 pitch_rate = rider->controls.pitch.motion.rate;
        if (((sint32)pitch_rate) >= 66)
        {
            uint32 pitch_accel = rider->controls.pitch.motion.accel;
            if (((sint32)pitch_accel) > 0)
                pitch_recovery_ratio = (((sint32)pitch_rate) > 0) ? (0 - fixed_unsigned_ratio(pitch_accel, pitch_rate)) : fixed_unsigned_ratio(pitch_accel, 0 - pitch_rate);
            else
                pitch_recovery_ratio = (((sint32)pitch_rate) > 0) ? fixed_unsigned_ratio(0 - pitch_accel, pitch_rate) : (0 - fixed_unsigned_ratio(0 - pitch_accel, 0 - pitch_rate));
        }
        if (((sint32)pitch_recovery_ratio) < 0x8000)
            pitch_recovery_ratio = 0x8000;
        linked = rider->motion.paired_rider;
        rider->dynamics.steer_accel = ((((sint32)((uint32)rider->dynamics.steer_angle)) > 0) ? 0x1921F : 0xFFFE6DE1);
        if (linked && node->next)
            rider->dynamics.steer_accel = 0xFFFE6DE1;
        uint32 doubled_steer_delta = (rider->dynamics.steer_accel - ((uint32)rider->dynamics.steer_angle)) << 1;
        uint32 steer_accel;
        if (((sint32)doubled_steer_delta) > 0)
            steer_accel = (((sint32)pitch_recovery_ratio) > 0) ? fixed_unsigned_ratio(doubled_steer_delta, pitch_recovery_ratio) : (0 - fixed_unsigned_ratio(doubled_steer_delta, 0 - pitch_recovery_ratio));
        else
            steer_accel = (((sint32)pitch_recovery_ratio) > 0) ? (0 - fixed_unsigned_ratio(0 - doubled_steer_delta, pitch_recovery_ratio)) : fixed_unsigned_ratio(0 - doubled_steer_delta, 0 - pitch_recovery_ratio);
        uint32 remaining_time = rider->dynamics.effect_duration - rider->dynamics.effect_time;
        sint32 steer_origin = rider->dynamics.steer_angle;
        rider->dynamics.steer_accel = steer_accel;
        rider->dynamics.steer_rate = 0;
        rider->motion.speed = 0;
        spatial->motion_response.state.accumulator = 0;
        rider->dynamics.effect_duration = remaining_time;
        rider->dynamics.steer_origin = steer_origin;
        if (((sint32)remaining_time) < 0)
            remaining_time = 0;
        rider->dynamics.effect_duration = remaining_time;
        rider->dynamics.effect_time = 0;
        rider->dynamics.heading_target = 0;
        uint32 support_dot = vector3_dot((spatial->collision.basis.values + 6), &rider->pose.support_n[0]);
        uint32 forward_dot = vector3_dot((spatial->collision.basis.values + 6), spatial->direction.values);
        uint32 heading_angle = ((sint32)(fixed_atan2_angle(support_dot, forward_dot) * 25736)) >> 8;
        rider->dynamics.heading_angle = heading_angle;
        uint32 heading_rate;
        if (((sint32)heading_angle) > 0)
            heading_rate = (((sint32)pitch_recovery_ratio) > 0) ? (0 - fixed_unsigned_ratio(heading_angle, pitch_recovery_ratio)) : fixed_unsigned_ratio(heading_angle, 0 - pitch_recovery_ratio);
        else
            heading_rate = (((sint32)pitch_recovery_ratio) > 0) ? fixed_unsigned_ratio(0 - heading_angle, pitch_recovery_ratio) : (0 - fixed_unsigned_ratio(0 - heading_angle, 0 - pitch_recovery_ratio));
        rider->dynamics.heading_rate = heading_rate;
        rider->motion.mode_flags |= 0x4000;
        continue;
    finish_motion:
        if (((sint32)rider->dynamics.effect_time) < ((sint32)rider->dynamics.effect_duration))
            continue;

        if (!primary && !linked_mode && ((sint32)rider->controls.pitch_angle) < 0)
            continue;
        mask = 0 - primary;
        rider->controls.pitch.motion.rate &= mask;
        rider->dynamics.heading_target = 0;
        rider->dynamics.heading_angle = 0;
        rider->controls.pitch.motion.accel &= mask;
        rider->controls.pitch_angle &= mask;
        if (primary)
        {
            rider_update_bank_steering(rider);
            uint32 detached_body = rider_body_require(secondary)->mode >= 2 && !rider->motion.paired_rider;
            rider->motion.mode_flags |= (0 - detached_body) & 0x880;
        }
        else
        {
            sint32 launch_speed = (rider->motion.input_flags & 0x300) ? 0x1C9C4 : 0;
            spatial->motion_response.state.accumulator = 0;
            uint32 forward_x = (uint16)spatial->collision.basis.values[6];
            uint32 forward_y = (uint16)spatial->collision.basis.values[7];
            uint32 forward_z = (uint16)spatial->collision.basis.values[8];
            uint32 support_x = (uint16)spatial->collision.basis.values[0];
            uint32 support_y = (uint16)spatial->collision.basis.values[1];
            uint32 support_z = (uint16)spatial->collision.basis.values[2];
            rider->motion.speed = launch_speed;
            spatial->direction.x = ((uint16)forward_x);
            spatial->direction.y = ((uint16)forward_y);
            spatial->direction.z = ((uint16)forward_z);
            rider->pose.support_n[0] = ((uint16)support_x);
            rider->pose.support_n[1] = ((uint16)support_y);
            rider->pose.support_n[2] = ((uint16)support_z);
            if (rider_body_require(secondary)->mode < 2)
            {
                uint32 launch_input_flags = rider->motion.input_flags;
                if ((launch_input_flags & 0x08002000) == 0x08000000)
                    launch_input_flags |= 0x6000;
                rider->motion.input_flags = launch_input_flags;
            }
            else
            {
                uint32 sound_sample = runtime_frame_sample() & 255;
                race_audio_play_positioned_sound(spatial->position.x, spatial->position.z, ((sound_sample * 5) >> 8) + 50, 0);
                rider->motion.mode_flags |= 0x900;
            }
        }
        uint32 input_flags = rider->motion.input_flags;
        if (rider_body_require(secondary)->mode < 2)
            input_flags |= 0x10080;
        rider->motion.input_flags = input_flags;
        flags = rider->motion.mode_flags;
        uint32 mode_flags = flags & 0xFFFF9FF0;
        rider->motion.mode_flags = mode_flags;
        if (!(flags & 0x600))
            mode_flags |= 0x08000000;
        rider->motion.mode_flags = mode_flags;
        rider->pose.ground_ref = (RIDER_SUPPORT){0};
    }

    return 0;
}

static sint32 slip_ratio(uint32 magnitude, uint32 low, uint32 high)
{
    uint32 distance;
    uint32 span;

    if (magnitude < low)
        return 0;
    distance = magnitude - low;
    if (magnitude >= high)
        return 0x10000;
    span = high - low;
    if (((sint32)distance) <= 0)
    {
        distance = low - magnitude;
        if (((sint32)span) <= 0)
            return fixed_unsigned_ratio(distance, low - high);
        return -((sint32)fixed_unsigned_ratio(distance, span));
    }
    if (((sint32)span) > 0)
        return fixed_unsigned_ratio(distance, span);
    return -((sint32)fixed_unsigned_ratio(distance, low - high));
}

static void update_orientation_list(RIDER_LIST_NODE *list)
{
    RIDER_LIST_NODE *node = list->prev;

    FUNCTION_MARKER(0x8007AC04, "RASHCDG.BIN");
    while (node != list)
    {
        RIDER_ACTOR *rider = node->rider;
        ACTOR_SPATIAL *spatial = &rider->motion.spatial;
        uint32 state_flags = rider->motion.state_flags;
        uint32 mode_flags;
        sint32 heading_s = 0;
        sint32 heading_c = 0x10000;
        sint32 steer_reference;
        sint32 longitudinal_gravity;
        sint32 roll_angle;
        sint32 pitch;
        RIDER_PHYSICS *specification;
        sint16 matrix[9];

        if (state_flags & 0x3000)
        {
            rider->dynamics.heading_angle = 0;
            rider->pose.ground_ref = (RIDER_SUPPORT){0};
        }
        if (rider->dynamics.heading_angle)
        {
            sint32 index = (163 * ((uint32)rider->dynamics.heading_angle)) >> 14 & 0xFFF;
            heading_s = rsin(index) * 16;
            heading_c = rcos(index) * 16;
        }
        state_flags = rider->motion.state_flags;
        mode_flags = rider->motion.mode_flags;
        {
            uint32 constrained = mode_flags & 0x1F || state_flags & 0x3400;
            if ((!(mode_flags & 0x600) && rider->motion.speed || state_flags & 0x40000 || spatial->motion_response.state.accumulator || rider->dynamics.heading_angle) && !constrained || constrained && !(mode_flags & 15) || mode_flags & 0x4000)
            {
                if (heading_s || heading_c < 0)
                {
                    vector3_combine_short((spatial->collision.basis.values + 6), spatial->collision.basis.values, spatial->direction.values, heading_c, -heading_s);
                    if (!vector3_normalize(spatial->direction.values))
                        actor_reset_spatial_basis(&rider->motion.spatial);
                    vector3_cross_short_saturated((spatial->collision.basis.values + 3), spatial->direction.values, &rider->pose.support_n[0]);
                }
                else
                {
                    memcpy(spatial->direction.values, spatial->collision.basis.values + 6, sizeof(spatial->direction.values));
                    memcpy(rider->pose.support_n, spatial->collision.basis.values, sizeof(rider->pose.support_n));
                    rider->motion.state_flags = state_flags & ~0x400;
                }
            }
        }
        rider->dynamics.gravity.x = 157 * spatial->collision.basis.values[1];
        rider->dynamics.gravity.y = 157 * spatial->collision.basis.values[4];
        rider->dynamics.gravity.z = 157 * spatial->collision.basis.values[7];
        longitudinal_gravity = rider->dynamics.gravity.z;
        if (rider->dynamics.heading_angle)
        {
            longitudinal_gravity = (sint32)(((sint64)longitudinal_gravity * heading_c) >> 16) - (sint32)(((sint64)rider->dynamics.gravity.x * heading_s) >> 16);
        }
        rider->dynamics.base_drag = longitudinal_gravity;
        steer_reference = -((sint32)(25736 * fixed_atan2_angle(rider->dynamics.gravity.x, rider->dynamics.gravity.y)) >> 8);
        rider->dynamics.steer_reference = steer_reference;
        specification = rider->physics;
        if (rider->motion.mode_flags & 0x14C)
        {
            sint32 steer_angle = rider->dynamics.steer_angle;
            sint32 slip_weight = 0;
            sint32 slip_correction;
            if (spatial->motion_response.state.accumulator && (spatial->motion_response.state.accumulator ^ ((uint32)steer_angle)) < 0x80000000)
            {
                slip_weight = slip_ratio((steer_angle < 0 ? (0 - ((uint32)steer_angle)) : (uint32)steer_angle), specification->rolling_resistance, specification->aero_resistance);
                slip_correction = ((sint32)(((sint64)slip_weight * ((sint32)specification->drag_force)) >> 16));
                steer_angle = steer_angle > 0 ? steer_angle + slip_correction : steer_angle - slip_correction;
            }
            rider->dynamics.steer_blend = slip_weight;
            rider->dynamics.bank_angle = steer_angle - steer_reference;
        }
        else
        {
            sint32 steer_angle = ((sint32)((uint32)rider->dynamics.bank_angle)) + steer_reference;
            sint32 slip_weight = 0;
            sint32 slip_correction = 0;
            if (spatial->motion_response.state.accumulator && (spatial->motion_response.state.accumulator ^ ((uint32)steer_angle)) < 0x80000000)
            {
                uint32 rolling_threshold = specification->rolling_resistance;
                uint32 drag_threshold = specification->aero_resistance + specification->drag_force;
                slip_weight = slip_ratio((steer_angle < 0 ? (0 - ((uint32)steer_angle)) : (uint32)steer_angle), rolling_threshold, drag_threshold);
                slip_correction = ((sint32)(((sint64)slip_weight * ((sint32)specification->drag_force)) >> 16));
            }
            rider->dynamics.steer_blend = slip_weight;
            steer_angle = steer_angle <= 0 ? steer_angle + slip_correction : steer_angle - slip_correction;
            rider->dynamics.steer_angle = steer_angle;
        }
        pitch = (sint32)(652 * rider->controls.pitch_angle) >> 16;
        mode_flags = rider->motion.mode_flags;
        if (!(rider->motion.paired_rider != NULL) || mode_flags & 0xEC)
            roll_angle = rider->dynamics.steer_angle;
        else if (mode_flags & 0x100)
            roll_angle = ((sint32)((uint32)rider->dynamics.steer_angle)) > 0 ? 183010 : -102943;
        else
        {
            sint32 negative_bank_bit = (sint32)((uint32)rider->dynamics.bank_angle) < 0 ? 1 : 0;
            roll_angle = negative_bank_bit & rider->dynamics.bank_angle;
            if ((sint32)((uint32)rider->dynamics.bank_angle) < (sint32)((uint32)rider->dynamics.steer_angle))
                roll_angle = negative_bank_bit & rider->dynamics.steer_angle;
        }
        if (rider->motion.descriptor.state.tag >= cur_session->player_count || session_state.race_control.demo_mode)
        {
            sint32 bank_target = roll_angle - steer_reference;
            sint32 filtered_bank_angle;
            if (mode_flags & 0x7FF)
                filtered_bank_angle = (((sint32)rider->dynamics.bank_filter) + 3 * bank_target) / 4;
            else if (!rider->dynamics.steer_accel && ((sint16)rider->events.control_timer))
                filtered_bank_angle = (3 * ((sint32)rider->dynamics.bank_filter) + bank_target) / 4;
            else
                filtered_bank_angle = (((sint32)rider->dynamics.bank_filter) + bank_target) / 2;
            rider->dynamics.bank_filter = filtered_bank_angle;
            roll_angle = filtered_bank_angle + steer_reference;
        }
        SVECTOR sdk_angles = {(sint16)-pitch, 0, (sint16) - ((sint32)((uint32)652 * roll_angle) >> 16), 0};
        MATRIX sdk_matrix;
        gte_rot_matrix_scalar(&sdk_angles, &sdk_matrix);
        memcpy(matrix, sdk_matrix.m, sizeof(sdk_matrix.m));
        state_flags = rider->motion.state_flags;
        if (state_flags & 0x200000 || mode_flags & 0x100 && rider->dynamics.body_offset)
        {
            vector3_add_scaled(spatial->collision.origin.values, (spatial->collision.basis.values + 3), rider->dynamics.body_offset, rider->motion.spatial.position.values);
        }
        else if (pitch)
        {
            sint32 scale = spatial->collision.half_length;
            sint32 index = pitch & 0xFFF;
            sint32 up_offset;
            sint32 forward_offset;
            unsigned i;
            if (pitch > 0)
                scale = -scale;
            scale = 3 * scale / 4;
            up_offset = (sint32)fixed_mul(scale, rsin(index) * 16);
            forward_offset = (sint32)fixed_mul(scale, 0x10000 - rcos(index) * 16);
            for (i = 0; i < 3; ++i)
            {
                sint32 position = spatial->collision.origin.values[i];
                position += (sint32)(((sint64)(spatial->world_basis.values[3 + i] * 16) * up_offset) >> 16);
                position += (sint32)(((sint64)(spatial->collision.basis.values[6 + i] * 16) * forward_offset) >> 16);
                spatial->position.values[i] = position;
            }
        }
        else
        {
            memcpy(spatial->position.values, spatial->collision.origin.values, sizeof(spatial->position.values));
        }
        rider->motion.speed_sq = ((sint32)(((sint64)rider->motion.speed * rider->motion.speed) >> 16));
        matrix_multiply_gte(matrix, spatial->collision.basis.values, spatial->world_basis.values);
        node = node->prev;
    }
}

static uint32 choose_inactive_exit(const ACTOR_SPATIAL *spatial, uint32 id)
{
    FUNCTION_MARKER(0x8003A3CC, "SLUS_010.53");
    uint32 count, index = 0, random;
    if ((uint32)((sint16)race_layout.intersection_count) == UINT32_MAX)
        return UINT32_MAX;
    ROAD_INTERSECTION_REFERENCE table = road_intersection_find_connected(spatial->intersection, id);
    if (!road_intersection_present(table))
        return UINT32_MAX;
    count = road_intersection_road_count(table);
    if (((sint32)count) >= 2)
    {
        random = random_next();
        count = road_intersection_road_count(table);
        index = count ? random % count : random;
    }
    return road_intersection_road(table, index);
}

static void advance_inactive_route(RIDER_ACTOR *rider, sint32 delta)
{
    uint32 remaining = delta;
    uint32 route, resolved, position, sign;
    RACE_INTERSECTION_LINK segment;
    ACTOR_SPATIAL *spatial;
    sint32 next;
    FUNCTION_MARKER(0x80097518, "RASHCDG.BIN");
    if (!rider || delta <= 0)
        return;
    spatial = &rider->motion.spatial;
    if ((sint16)spatial->participation_flags.word)
        return;
    do
    {
        road_sync_intersection(spatial, &rider->motion.descriptor, 1, NULL);
        route = spatial->road_position.route_key;
        if (route >> 16 == 1)
        {
            resolved = choose_inactive_exit(spatial, route & 0xFFFF);
            if (resolved == 0xFFFFFFFF)
                return;
            if (!road_intersection_find_link(spatial->intersection, resolved, &segment))
                return;
            spatial->road_position.route_key = resolved & 0xFFFF;
            spatial->road_position.direction = segment.direction;
            spatial->road_position.progress = (segment.direction <= 0 ? segment.length : 0);
        }
        else
        {
            if (!road_intersection_find_link(spatial->intersection, route & 0xFFFF, &segment))
                return;
        }
        next = -1;
        if (segment.direction > 0)
        {
            position = spatial->road_position.progress + remaining;
            spatial->road_position.progress = position;
            remaining = 0;
            if (((sint32)segment.length) < ((sint32)position))
            {
                next = segment.next_junction;
                remaining = position - segment.length;
                if (next == -1)
                    spatial->road_position.progress = segment.length;
            }
        }
        else
        {
            position = spatial->road_position.progress - remaining;
            spatial->road_position.progress = position;
            if (((sint32)position) >= 0)
                remaining = 0;
            else
            {
                next = segment.previous_junction;
                sign = ((sint32)position) >> 31;
                remaining = position + sign ^ sign;
                if (next == -1)
                    spatial->road_position.progress = 0;
            }
        }
        if (next != -1)
        {
            spatial->road_position.route_key = ((uint16)next) | 0x10000;
            spatial->road_position.progress = 0;
        }
    } while (((sint32)remaining) > 0);
}

static uint32 update_inactive_motion(RIDER_ACTOR *rider, uint32 delta)
{
    uint32 target;

    FUNCTION_MARKER(0x80095724, "RASHCDG.BIN");
    if (!rider)
        return 0;
    if ((sint16)rider->motion.spatial.participation_flags.word)
    {
        if (!session_state.race_control.inactive_motion_participation_seen)
            session_state.race_control.inactive_motion_participation_seen = 1;
        return session_state.race_control.inactive_motion_participation_seen;
    }
    rider->motion.mode_flags &= ~0x800;
    if (((sint16)race_layout.intersection_count) == -1 || (rider->descriptor->kind_flags & 15) == 2 && !(rider->speed.flags & 0x10) || rider->descriptor->flags & 0x10 || rider->descriptor->finish_ticks || rider->motion.body->mode >= 3)
        return 0;
    target = rider_compute_target_speed(rider, delta);
    rider->speed.target_speed = target;
    rider->motion.spatial.speed = target;
    advance_inactive_route(rider, ((uint32)fixed_mul(delta, target)));
    target = road_compute_distance(&rider->motion.spatial, &rider->motion.descriptor);
    rider->motion.spatial.race_progress = target;
    return target;
}

void rider_motion_update_all(sint32 delta)
{
    uint32 rider_index = 0;
    sint32 remaining = (*actor_pools[0].last_idx);
    RIDER_LIST_NODE *node;
    FUNCTION_MARKER(0x8007B840, "RASHCDG.BIN");
    while (remaining >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && rider_index < actor_pool_state[0].capacity && rider_index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[rider_index];
        const uint32 *contact_positions[2] = {0};
        const sint16 *contact_normals[2] = {0};
        uint32 inner_distance = 0;
        uint32 outer_distance = 0;
        uint32 distance = 0;
        sint32 lateral_pos;
        const ROAD_PIECE *road_piece;
        uint32 reach;
        uint32 penalty;
        int airborne;
        int contact = 0;
        unsigned plane;
        if (rider->motion.mode_flags & 0x02000000)
        {
            rider->motion.spatial.direction = rider->contact.cached_dir;
            rider->motion.spatial.speed = rider->contact.cached_speed;
        }
        if (rider->motion.mode_flags & 0x08001800)
            rider_update_motion_list(rider);
        if (!((sint16)((uint16)(rider->motion.spatial.participation_flags.word >> 0))))
            goto next_active_actor;
        airborne = (rider->motion.mode_flags & 0x600) != 0;
        if (!(rider_body_require(rider->motion.body)->flags & 0x80000))
        {
            uint32 identity = rider->motion.descriptor.state.tag;
            penalty = (rider->motion.mode_flags & 0x1FF) ? 131072 : 0;
            if (identity < cur_session->player_count)
            {
                COLLISION_PLAYER_BARRIER *marker = &collision_player_barriers[identity];
                if (marker->active && marker->road_key == rider->motion.spatial.road_position.route_key)
                {
                    if (!airborne)
                    {
                        inner_distance = 0 - penalty;
                        outer_distance = -327680;
                    }
                    contact_positions[1] = marker->position;
                    contact_normals[1] = marker->normal;
                }
            }
            lateral_pos = rider->motion.spatial.route.state.lateral;
            if (rider->speed.flags & 0x40)
                rider->motion.model.flags |= 0x200;
            if (rider->motion.spatial.surface_contact.state.flags & 1 && rider->motion.spatial.surface_contact.state.first_surface_ref && !(rider->motion.model.flags & 0x200))
            {
                road_piece = rider->motion.spatial.route.state.piece_ref;
                XASSERT(road_piece != NULL);
                XASSERT(road_piece);

                reach = road_piece->barrier_reach[1];
                if (lateral_pos > 0)
                    reach = road_piece->barrier_reach[0];
                if (reach)
                {
                    sint32 lateral_alignment = vector3_dot(rider->motion.spatial.direction.values, road_piece->normal);
                    if (airborne)
                        outer_distance = reach << 15;
                    else
                    {
                        inner_distance = reach << 15;
                        outer_distance = inner_distance - 327680;
                        inner_distance -= penalty;
                    }
                    distance = lateral_pos < 0 ? (0 - ((uint32)lateral_pos)) : (uint32)lateral_pos;
                    road_piece = rider->motion.spatial.route.state.piece_ref;
                    XASSERT(road_piece != NULL);
                    XASSERT(road_piece);

                    if (road_piece->barrier_reach[0] << 15 < lateral_pos && lateral_alignment > 0)
                        contact = 1;
                    else if (lateral_pos < -(road_piece->barrier_reach[1] << 15) && lateral_alignment < 0)
                        contact = 1;
                }
                else
                {
                    const ROAD_JUNCTION_BARRIER *junction_barrier = road_find_junction_barrier(&rider->motion.spatial);
                    if (junction_barrier)
                    {
                        if (!airborne)
                        {
                            inner_distance = 0 - penalty;
                            outer_distance = -196608;
                        }
                        contact_positions[0] = junction_barrier->position;
                        contact_normals[0] = junction_barrier->normal;
                    }
                }
            }
            for (plane = 0; plane < 2; ++plane)
            {
                const uint32 *position = contact_positions[plane];
                const sint16 *normal = contact_normals[plane];
                if (position && !contact)
                {
                    if (((sint32)vector3_dot(rider->motion.spatial.direction.values, normal)) <= 0)
                    {
                        distance = ((uint32)fixed_mul(((uint32)normal[0]) << 4, position[0] - rider->motion.spatial.position.x)) + ((uint32)fixed_mul(((uint32)normal[2]) << 4, position[2] - rider->motion.spatial.position.z));
                        contact = ((sint32)outer_distance) < ((sint32)distance);
                    }
                    else
                        distance = 0;
                }
            }

            if (contact && (!airborne || !(rider->motion.mode_flags & 15)))
            {
                const sint16 *normal = contact_normals[0] ? contact_normals[0] : contact_normals[1];
                if (normal)
                {
                    rider->pose.steer_dir[0] = normal[0];
                    rider->pose.steer_dir[1] = normal[1];
                    rider->pose.steer_dir[2] = normal[2];
                }
                else
                {
                    road_piece = rider->motion.spatial.route.state.piece_ref;
                    XASSERT(road_piece != NULL);
                    XASSERT(road_piece);

                    normal = road_piece->normal;
                    rider->pose.steer_dir[0] = normal[0];
                    rider->pose.steer_dir[1] = normal[1];
                    rider->pose.steer_dir[2] = normal[2];
                    if (lateral_pos > 0)
                    {
                        rider->pose.steer_dir[0] = ((uint16)-rider->pose.steer_dir[0]);
                        rider->pose.steer_dir[2] = ((uint16)-rider->pose.steer_dir[2]);
                        rider->pose.steer_dir[1] = ((uint16)-rider->pose.steer_dir[1]);
                    }
                }
                if (airborne)
                {
                    if (rider_apply_contact_normal(rider, (RIDER_SUPPORT){.kind = RIDER_SUPPORT_ACTOR, .source.actor = {&rider->motion.descriptor, &rider->motion.spatial}}, &rider->pose.steer_dir[0], 3))
                    {
                        race_audio_play_positioned_sound(rider->motion.spatial.position.x, rider->motion.spatial.position.z, ((sint16)((uint16)(rider->motion.spatial.participation_flags.word >> 16))), 0);
                        if (rider->motion.mode_flags & 0x1000)
                            finish_mode_transition(rider);
                    }
                }
                else
                {
                    if (((sint32)inner_distance) < ((sint32)distance))
                    {
                        rider->motion.speed = 0;
                        rider->motion.input_flags |= 0x2000;
                    }
                    else
                    {
                        uint32 numerator = inner_distance - distance;
                        uint32 denominator = inner_distance - outer_distance;
                        int numerator_positive = ((sint32)numerator) > 0;
                        int denominator_positive = ((sint32)denominator) > 0;
                        uint32 phase = fixed_unsigned_ratio(numerator_positive ? numerator : (0 - numerator), denominator_positive ? denominator : (0 - denominator));
                        if (numerator_positive != denominator_positive)
                            phase = 0 - phase;
                        rider->motion.speed = rider_response_blend_limit(rider->motion.speed, ((sint32)rider->physics->max_speed) >> 1, phase);
                        rider->dynamics.heading_angle = ((uint32)fixed_mul(rider->dynamics.heading_angle, phase));
                        rider->dynamics.brake_slip = ((((sint32)rider->dynamics.brake_slip) > 65535) ? 62259 : rider->dynamics.brake_slip);
                        rider->dynamics.drive_slip = ((((sint32)rider->dynamics.drive_slip) > 65535) ? 62259 : rider->dynamics.drive_slip);
                    }
                    uint32 input_flags = rider->motion.input_flags;
                    if (input_flags & 0x08000000 || !rider->motion.spatial.speed)
                    {
                        if (!(input_flags & 0x2000))
                            input_flags |= 0x6000;
                        rider->motion.input_flags = input_flags;
                    }
                }
            }
        }
        if ((rider->motion.state_flags & 0x18000) == 0x8000)
        {
            uint32 preserve = rider->motion.mode_flags >> 10 & 1;
            if (rider->pose.contact_ref.kind)
            {
                if (rider->motion.state_flags & 0x20000 && !preserve)
                    rider_turn_to_direction(rider, 1);
                rider_update_contact_motion(rider);
                if (preserve)
                    rider->pose.ground_ref = rider->pose.contact_ref;
                else
                    rider->pose.contact_ref = (RIDER_SUPPORT){0};
            }
            rider->dynamics.side_gravity = 0;
            rider->dynamics.body_offset = 0;
            rider->controls.pitch_angle = 0;
            rider->motion.state_flags &= 0xFFD97FFF;
        }
        if (rider->motion.mode_flags & 0x00800000)
        {
            road_update_actor(&rider->motion.spatial, &rider->motion.descriptor, &rider->motion.model.flags, &rider->motion.model, (rider->motion.input_flags >> 27 ^ 1) & 1);
            rider_project_motion_on_surface(rider, rider->motion.spatial.position.values);
            if (rider->motion.mode_flags & 0x04000000)
            {
                uint32 steer_alignment = vector3_dot((rider->motion.spatial.collision.basis.values + 3), rider->motion.spatial.world_basis.values);
                uint32 steer_angle_scaled = fixed_asin_angle(steer_alignment);
                steer_angle_scaled *= 25736;
                rider->dynamics.steer_angle = (sint32)steer_angle_scaled >> 8;
                rider->dynamics.heading_angle = 0;
                memcpy(rider->motion.spatial.direction.values, rider->motion.spatial.collision.basis.values + 6, sizeof(rider->motion.spatial.direction.values));
                memcpy(rider->pose.support_n, rider->motion.spatial.collision.basis.values, sizeof(rider->pose.support_n));
                uint32 pitch_alignment = vector3_dot((rider->motion.spatial.world_basis.values + 3), (rider->motion.spatial.collision.basis.values + 6));
                sint32 pitch_angle_scaled = 25736 * fixed_asin_angle(pitch_alignment);
                sint32 side_gravity = rider->motion.spatial.collision.basis.values[1];
                rider->controls.pitch_angle = pitch_angle_scaled >> 8;
                sint32 up_gravity = rider->motion.spatial.collision.basis.values[4];
                side_gravity *= 157;
                rider->dynamics.gravity.x = side_gravity;
                up_gravity *= 157;
                rider->dynamics.gravity.y = up_gravity;
                rider->dynamics.gravity.z = rider->motion.spatial.collision.basis.values[7] * 157;
                sint32 steer_reference_scaled = 25736 * fixed_atan2_angle(side_gravity, up_gravity);
                rider->dynamics.steer_reference = -(steer_reference_scaled >> 8);
                rider_update_bank_steering(rider);
                sint32 pitch_angle = rider->controls.pitch_angle;
                rider->motion.state_flags |= 0x800;
                sint32 pitch_rate = pitch_angle > 0 ? -262144 : 0;
                if (pitch_angle < 0)
                    pitch_rate += 262144;
                rider->controls.pitch.motion.rate = pitch_rate;
                rider->controls.pitch.motion.accel = 0;
            }
            if (airborne)
            {
                for (unsigned axis = 0; axis < 3; ++axis)
                {
                    sint32 normal = rider->motion.spatial.world_basis.values[3 + axis];
                    sint32 position_component = rider->motion.spatial.position.values[axis];
                    rider->pose.pivot_pos.values[axis] = ((uint32)((((sint64)normal) * -356512) >> 16)) + position_component;
                }

                if (((rider->motion.paired_rider != NULL)) && rider->list_node.next)
                    vector3_add_scaled(&rider->pose.pivot_pos.values[0], rider->motion.spatial.world_basis.values, 2 * rider->motion.spatial.collision.half_width, &rider->pose.pivot_pos.values[0]);
            }
            else
            {
                if (!(rider->motion.mode_flags & 0x100))
                {
                    uint32 ground_pitch_angle = rider->controls.pitch_angle;
                    if (ground_pitch_angle)
                        actor_apply_banked_position(&rider->motion.spatial, (sint32)(652 * ground_pitch_angle) >> 16);
                    else
                    {
                        memcpy(rider->motion.spatial.position.values, rider->motion.spatial.collision.origin.values, sizeof(rider->motion.spatial.position.values));
                    }
                }
                vector3_add_scaled(rider->motion.spatial.collision.origin.values, (rider->motion.spatial.collision.basis.values + 6), rider->motion.spatial.collision.half_length, &rider->pose.pivot_pos.values[0]);
            }
            {
                RIDER_ACTOR *paired = rider->motion.paired_rider;
                if (paired)
                    vector3_add_scaled(rider->motion.spatial.position.values, rider->motion.spatial.world_basis.values, rider->motion.spatial.collision.half_width + paired->motion.spatial.collision.half_width, paired->motion.spatial.position.values);
            }
            if (((sint8)rider->motion.model.part_idx) < 2)
                rider->pose.ground_pitch = ((uint16)fixed_asin_angle(((uint32)rider->motion.spatial.collision.basis.values[7]) << 4));
            rider->motion.mode_flags &= 0xFA7FFFFF;
        }
        rider->motion.state_flags &= 0xFFFEFFFF;
    next_active_actor:
        --remaining;
        ++rider_index;
    }

    node = (&rider_lists.heads[2]);
    for (;;)
    {
        uint32 speed_sq;
        uint32 speed;
        sint32 drag;
        sint32 roll;
        sint32 pitch;
        sint32 yaw;
        sint32 roll_sine;
        sint32 roll_cosine;
        sint32 pitch_sine;
        sint32 pitch_cosine;
        sint32 yaw_sine;
        sint32 yaw_cosine;
        sint32 roll_pitch_sine;
        sint32 pitch_sine_roll_cosine;
        sint32 rotation_q16[3][3];
        node = node->prev;
        if (node == (&rider_lists.heads[2]))
            break;
        RIDER_ACTOR *rider = node->rider;
        drag = (uint32)((((sint64)((sint32)environment_tuning.rider_drag)) * delta) >> 16);
        if (!(rider->motion.state_flags & 0x100000))
        {
            rider->motion.spatial.movement.x -= ((uint32)((((sint64)drag) * rider->motion.spatial.movement.x) >> 16));
            rider->motion.spatial.movement.y -= ((uint32)((((sint64)drag) * rider->motion.spatial.movement.y) >> 16)) - ((uint32)((((sint64)rider->motion.spatial.motion_response.state.parameter) * delta) >> 16));
            rider->motion.spatial.movement.z -= ((uint32)((((sint64)drag) * rider->motion.spatial.movement.z) >> 16));
        }
        speed_sq = ((uint32)((((sint64)rider->motion.spatial.movement.z) * rider->motion.spatial.movement.z) >> 16)) + ((uint32)((((sint64)rider->motion.spatial.movement.y) * rider->motion.spatial.movement.y) >> 16)) + ((uint32)((((sint64)rider->motion.spatial.movement.x) * rider->motion.spatial.movement.x) >> 16));
        rider->motion.speed_sq = speed_sq;
        speed = 4 * fixed_sqrt12(speed_sq);
        rider->motion.spatial.speed = speed;
        rider->motion.speed = speed;
        if (speed)
        {
            uint32 magnitude = (((sint32)speed) < 0) ? (0 - speed) : speed;
            uint32 divisor = (((sint32)magnitude) >> 1) + (((sint32)(magnitude - 2)) >> 31);
            uint32 reciprocal = divisor ? (0x80000000 / divisor) : 0xFFFFFFFF;
            if (((sint32)speed) < 0)
                reciprocal = 0 - reciprocal;
            vector3_scale_to_short(reciprocal, rider->motion.spatial.movement.values, rider->motion.spatial.direction.values);
        }
        if (rider->controls.pitch.motion.accel)
        {
            uint32 next_pitch_rate = (uint32)(((sint64)(sint32)(uint32)rider->controls.pitch.motion.accel * delta) >> 16) + rider->controls.pitch.motion.rate;
            sint32 accel_before_rate_write = rider->controls.pitch.motion.accel;
            sint32 retained_pitch_accel = rider->controls.pitch.motion.accel;
            rider->controls.pitch.motion.rate = next_pitch_rate;
            uint32 pitch_rate_mask = (sint32)(next_pitch_rate ^ accel_before_rate_write) < 0 ? 0xFFFFFFFF : 0;
            rider->controls.pitch.motion.rate = pitch_rate_mask & next_pitch_rate;
            rider->controls.pitch.motion.accel = pitch_rate_mask & retained_pitch_accel;
        }
        else
            rider->controls.pitch.motion.rate = rider->physics->assisted_turn_rate;
        uint32 next_pitch_angle = (uint32)(((sint64)(sint32)((uint32)rider->controls.pitch.motion.rate) * delta) >> 16) + rider->controls.pitch_angle;
        rider->controls.pitch_angle = next_pitch_angle + ((sint32)(next_pitch_angle + 80067) >> 31 & -80067 - next_pitch_angle) + ((sint32)(80067 - next_pitch_angle) >> 31 & 80067 - next_pitch_angle);
        if (rider->motion.mode_flags & 15 && !(rider->motion.mode_flags & 0x4000))
        {
            uint32 step = delta;
            uint32 elapsed = rider->dynamics.effect_time;
            uint32 duration = rider->dynamics.effect_duration;
            elapsed += delta;
            rider->dynamics.effect_time = elapsed;
            if (((sint32)duration) < ((sint32)elapsed))
                step += duration - elapsed;
            rider->dynamics.yaw_angle += ((uint32)((((sint64)((sint32)rider->dynamics.side_gravity)) * ((sint32)step)) >> 16));
        }
        if (rider->dynamics.bank_rate)
        {
            uint32 next_bank_angle = (uint32)(((sint64)(sint32)(uint32)rider->dynamics.bank_rate * delta) >> 16) + rider->dynamics.bank_angle;
            rider->dynamics.steer_blend = 0;
            rider->dynamics.bank_angle = next_bank_angle;
            uint32 bank_crossing_mask = (sint32)(next_bank_angle ^ rider->dynamics.bank_rate) < 0 ? 0xFFFFFFFF : 0;
            rider->dynamics.bank_angle = bank_crossing_mask & next_bank_angle;
            rider->dynamics.bank_rate = bank_crossing_mask & rider->dynamics.bank_rate;
        }
        uint32 roll_angle = rider->dynamics.bank_angle;
        if (rider->motion.paired_rider != NULL)
        {
            uint32 retain_negative_roll = (sint32)roll_angle < 0 ? ((uint32)rider->dynamics.steer_angle) >> 31 : 0;
            if ((sint32)roll_angle < (sint32)(uint32)rider->dynamics.steer_angle)
                roll_angle = rider->dynamics.steer_angle;
            roll_angle &= 0 - retain_negative_roll;
        }
        roll = (sint32)(652 * roll_angle) >> 16 & 4095;
        pitch = (163 * rider->controls.pitch_angle) >> 14 & 4095;
        roll_sine = rsin(roll) * 16;
        pitch_sine = rsin(pitch) * 16;
        yaw = (163 * ((uint32)rider->dynamics.yaw_angle)) >> 14 & 4095;
        pitch_cosine = rcos(pitch) * 16;
        yaw_sine = rsin(yaw) * 16;
        yaw_cosine = rcos(yaw) * 16;
        roll_cosine = rcos(roll) * 16;
        roll_pitch_sine = fixed_mul(roll_sine, pitch_sine);
        pitch_sine_roll_cosine = fixed_mul(pitch_sine, roll_cosine);
        rotation_q16[0][0] = fixed_mul(roll_cosine, yaw_cosine) + fixed_mul(roll_pitch_sine, yaw_sine);
        rotation_q16[0][1] = fixed_mul(roll_sine, pitch_cosine);
        rotation_q16[0][2] = fixed_mul(roll_pitch_sine, yaw_cosine) - fixed_mul(roll_cosine, yaw_sine);
        rotation_q16[1][0] = fixed_mul(pitch_sine_roll_cosine, yaw_sine) - fixed_mul(roll_sine, yaw_cosine);
        rotation_q16[1][1] = fixed_mul(roll_cosine, pitch_cosine);
        rotation_q16[1][2] = fixed_mul(roll_sine, yaw_sine) + fixed_mul(pitch_sine_roll_cosine, yaw_cosine);
        rotation_q16[2][0] = fixed_mul(pitch_cosine, yaw_sine);
        rotation_q16[2][1] = -pitch_sine;
        rotation_q16[2][2] = fixed_mul(pitch_cosine, yaw_cosine);
        for (unsigned basis_idx = 0; basis_idx < 7; ++basis_idx)
        {
            rider->motion.spatial.world_basis.matrix.m[basis_idx / 3][basis_idx % 3] = rotation_q16[basis_idx / 3][basis_idx % 3] >> 4;
        }

        rider->motion.spatial.world_basis.matrix.m[2][2] = rotation_q16[2][2] >> 4;
        rider->motion.spatial.world_basis.matrix.m[2][1] = rotation_q16[2][1] >> 4;
        actor_rebuild_collision_basis(&rider->motion.spatial);
        uint32 input_flags = rider->motion.input_flags;
        if (((sint32)rider->dynamics.surface_offset) > 196608)
            input_flags |= 0x800000;
        rider->motion.input_flags = input_flags;
        if (((sint32)rider->dynamics.surface_offset) > 196608)
        {
            RIDER_BODY_STATE *surface_body = rider->motion.body;
            XASSERT(surface_body != NULL);
            XASSERT(surface_body);

            if (!(surface_body->flags & 0x2000))
            {
                surface_body->flags |= 0x2000;
                actor_play_action(2, rider->motion.body ? &rider->motion.body->model : NULL, 10);
            }
        }
        if (!(rider->motion.input_flags & 0x08000000))
        {
            if (((rider->motion.paired_rider != NULL)) && rider->list_node.next)
                rider_begin_paired_recovery(rider);
            rider_update_boost_input(rider, delta);
        }
    }

    update_engine_list(&rider_lists.heads[2], delta);
    update_engine_list(&rider_lists.heads[1], delta);
    update_engine_list(&rider_lists.heads[3], delta);
    node = rider_lists.heads[3].prev;
    while (node != (&rider_lists.heads[3]))
    {
        RIDER_BODY_STATE *body;
        uint32 mode_flags;
        uint32 speed;
        int passenger;
        int steep_slope;
        unsigned axis;
        RIDER_ACTOR *rider = node->rider;
        body = rider->motion.body;
        XASSERT(body != NULL);
        XASSERT(body);

        passenger = (body->action_flags & 16) != 0;
        mode_flags = rider->motion.mode_flags;
        if (mode_flags & 0x100)
        {
            if (!((uint16)body->action_selection) && !animation_instance_is_complete(body->animation_instance))
            {
                ANIMATION_INSTANCE *animation;
                rider->dynamics.body_offset = 0;
                rider->motion.speed = 0;
                rider->pose.gear = (uint8)0;
                animation = body->animation_instance;
                ANIMATION_RESOURCE *resource = animation->resource;
                uint32 clip_id = animation->commands[animation->command_index].clip;
                const ANIMATION_CLIP *clip = animation_resource_clip(resource, clip_id);
                uint32 frame_q16 = animation->clock.frame << 16;
                uint32 last_frame_q16 = ((uint32)((sint16)(clip->frame_count - 1))) << 16;
                int frame_positive = ((sint32)frame_q16) > 0;
                int last_frame_positive = ((sint32)last_frame_q16) > 0;
                uint32 animation_fraction = fixed_unsigned_ratio(frame_positive ? frame_q16 : (0 - frame_q16), last_frame_positive ? last_frame_q16 : (0 - last_frame_q16));
                if (frame_positive != last_frame_positive)
                    animation_fraction = 0 - animation_fraction;
                animation_fraction = (~(((sint32)animation_fraction) >> 31) & animation_fraction) + (((sint32)(65536 - animation_fraction)) >> 31 & 65536 - animation_fraction);
                rider->dynamics.steer_angle = ((uint32)fixed_mul(animation_fraction, rider->dynamics.steer_reference));
                rider->dynamics.body_offset = ((uint32)fixed_mul(65536 - animation_fraction, ((sint32)rider->motion.spatial.collision.half_width) / -2));
                rider->motion.mode_flags &= 0xFFFFDFFF;
                goto ground_idle;
            }
            if (body->mode < 2)
                goto ground_idle;
            uint32 body_offset_limit = (sint32)rider->motion.spatial.collision.half_width / -2;
            uint32 next_body_offset = rider->dynamics.body_offset + 6553;
            rider->dynamics.body_offset = next_body_offset;
            if ((sint32)next_body_offset < (sint32)body_offset_limit)
                body_offset_limit = next_body_offset;
            steep_slope = rider->motion.spatial.collision.basis.values[4] < 3547;
            rider->dynamics.body_offset = body_offset_limit;
            VEC3 slope_acceleration, motion_delta;
            vector3_combine((rider->motion.spatial.collision.basis.values + 6), rider->motion.spatial.collision.basis.values, slope_acceleration.values, rider->dynamics.gravity.z, rider->dynamics.gravity.x);
            if (!rider->motion.speed && steep_slope)
            {
                uint32 slope_alignment = 0;
                for (axis = 0; axis < 3; ++axis)
                {
                    slope_alignment += (uint32)(((sint64)slope_acceleration.values[axis] * (rider->pose.steer_dir[axis] * 16)) >> 16);
                }

                if ((sint32)slope_alignment > 0)
                    rider->motion.speed = 65536;
            }
            mode_flags = rider->motion.mode_flags;
            if (mode_flags & 0x2000)
            {
                uint32 slope_alignment = 0;
                for (axis = 0; axis < 3; ++axis)
                {
                    slope_alignment += (uint32)(((sint64)slope_acceleration.values[axis] * (rider->pose.steer_dir[axis] * 16)) >> 16);
                }

                if ((sint32)slope_alignment > 0)
                    rider->motion.mode_flags = mode_flags & 0xFFFFDFFF;
                if (rider->motion.mode_flags & 0x2000)
                {
                    rider->motion.speed = 0;
                    goto ground_idle;
                }
            }
            vector3_scale_short(rider->motion.spatial.speed, rider->motion.spatial.direction.values, rider->motion.spatial.movement.values);
            uint32 drag_ticks = rider->dynamics.effect_time - delta;
            rider->dynamics.effect_time = drag_ticks;
            int apply_body_drag = body->mode == 4;
            if (((sint32)drag_ticks) < 0)
                drag_ticks = 0;
            rider->dynamics.effect_time = (apply_body_drag ? drag_ticks : 0);
            if (steep_slope)
            {
                rider->dynamics.effect_time = 65536;
                rider->dynamics.net_drag = 0;
            }
            else
            {
                rider->dynamics.net_drag = ((0 - (uint32)(apply_body_drag && rider->motion.descriptor.state.tag >= cur_session->player_count)) & 0xFFFD8000) - 32768;
            }
            uint32 surface_accel_weight = (uint32)fixed_mul(rider->dynamics.effect_time, delta);
            vector3_combine_wide(slope_acceleration.values, rider->motion.spatial.movement.values, motion_delta.values, surface_accel_weight, (uint32)fixed_mul(rider->dynamics.net_drag, delta));
            sint32 next_velocity_x = rider->motion.spatial.movement.x + motion_delta.x;
            rider->motion.spatial.movement.x = next_velocity_x;
            rider->motion.spatial.movement.y += (uint32)motion_delta.y;
            rider->motion.spatial.movement.z += (uint32)motion_delta.z;
            uint32 prev_speed = rider->motion.speed;
            uint32 speed_sq = (uint32)(((sint64)rider->motion.spatial.movement.z * rider->motion.spatial.movement.z) >> 16) + (uint32)(((sint64)rider->motion.spatial.movement.y * rider->motion.spatial.movement.y) >> 16) + ((uint32)(((sint64)next_velocity_x * next_velocity_x) >> 16));
            rider->motion.speed_sq = speed_sq;
            speed = 4 * fixed_sqrt12(speed_sq);
            rider->motion.spatial.speed = speed;
            uint32 speed_delta = speed - prev_speed;
            rider->motion.speed = speed;
            int speed_increasing = (sint32)speed_delta > 0;
            int time_positive = delta > 0;
            uint32 speed_accel = fixed_unsigned_ratio(speed_increasing ? speed_delta : (0 - speed_delta), time_positive ? (uint32)delta : (0 - ((uint32)delta)));
            if (speed_increasing != time_positive)
                speed_accel = 0 - speed_accel;
            rider->motion.spatial.motion_response.state.parameter = speed_accel;
            if (rider->motion.spatial.speed)
            {
                uint32 magnitude = (rider->motion.spatial.speed < 0) ? (0 - (uint32)rider->motion.spatial.speed) : (uint32)rider->motion.spatial.speed;
                uint32 divisor = (((sint32)magnitude) >> 1) + (((sint32)(magnitude - 2)) >> 31);
                uint32 reciprocal = divisor ? (0x80000000 / divisor) : 0xFFFFFFFF;
                if (rider->motion.spatial.speed < 0)
                    reciprocal = 0 - reciprocal;
                vector3_scale_to_short(reciprocal, rider->motion.spatial.movement.values, rider->motion.spatial.direction.values);
            }
            sint32 road_up_y = rider->motion.spatial.collision.basis.values[4];
            xport_gte_write_control(0, rider->motion.spatial.collision.basis.values[3]);
            sint32 road_up_z = rider->motion.spatial.collision.basis.values[5];
            xport_gte_write_control(2, road_up_y);
            xport_gte_write_control(4, road_up_z);
            sint32 travel_y = rider->motion.spatial.direction.y;
            sint32 travel_z = rider->motion.spatial.direction.z;
            xport_gte_write_data(9, rider->motion.spatial.direction.x);
            xport_gte_write_data(10, travel_y);
            xport_gte_write_data(11, travel_z);
            xport_gte_execute(0x178000C);
            uint32 support_x = xport_gte_read_data(9);
            uint32 support_y = xport_gte_read_data(10);
            uint32 support_z = xport_gte_read_data(11);
            rider->pose.support_n[0] = (uint16)support_x;
            rider->pose.support_n[1] = (uint16)support_y;
            rider->pose.support_n[2] = (uint16)support_z;
            if (!vector3_normalize(&rider->pose.support_n[0]))
            {
                rider->pose.support_n[0] = rider->motion.spatial.world_basis.values[0];
                rider->pose.support_n[1] = rider->motion.spatial.world_basis.values[1];
                rider->pose.support_n[2] = rider->motion.spatial.world_basis.values[2];
            }
            uint32 side_projection = vector3_dot((rider->motion.spatial.collision.basis.values + 6), &rider->pose.support_n[0]);
            uint32 forward_projection = vector3_dot((rider->motion.spatial.collision.basis.values + 6), rider->motion.spatial.direction.values);
            sint32 heading_scaled = 25736 * fixed_atan2_angle(side_projection, forward_projection);
            sint32 heading_angle = heading_scaled >> 8;
            rider->dynamics.heading_angle = heading_angle;
            rider->dynamics.heading_target = heading_angle + 205887;
            goto ground_idle;
        }
        if (!(mode_flags & 15) && rider->motion.speed > 0)
        {
            uint32 base_friction = (uint32)fixed_mul(rider->physics->steer_gain, rider->motion.speed_sq);
            base_friction = 0 - ((uint32)fixed_mul(environment_tuning.surface_grip[(uint32)((sint32)((sint8)rider->motion.spatial.collision.material))], base_friction));
            mode_flags = rider->motion.mode_flags;
            rider->dynamics.friction_force = base_friction;
            if (mode_flags & 0x80)
            {
                uint32 friction_scale = 10;
                if ((sint32)rider->dynamics.effect_time >= -196608)
                    friction_scale = ((sint32)rider->dynamics.effect_time >= 0) ? 6 : ((uint32)(6 - (sint32)rider->dynamics.effect_time / 49152));
                rider->dynamics.friction_force *= friction_scale;
            }
            else if (mode_flags & 16)
            {
                sint32 heading_angle = rider->dynamics.heading_angle;
                sint32 heading_sign = heading_angle >> 31;
                rider->dynamics.friction_force = (uint32)fixed_mul(100 * ((uint32)heading_angle + heading_sign ^ heading_sign) + 65536, base_friction);
            }
            rider->dynamics.net_drag = rider->dynamics.base_drag + rider->dynamics.friction_force;
            rider->motion.spatial.motion_response.state.parameter = rider->dynamics.net_drag;
            sint32 next_speed = rider->motion.speed + ((uint32)fixed_mul(rider->dynamics.net_drag, delta));
            rider->motion.speed = next_speed;
            if (next_speed < 146486)
                next_speed = 146486;
            rider->motion.speed = next_speed;
            if (rider->motion.spatial.surface_contact.state.flags & 1 && rider->motion.spatial.direction.y < -2048)
            {
                rider->motion.speed = rider_response_blend_limit(rider->motion.speed, ((sint32)rider->physics->max_speed) >> 1, ((uint32)fixed_mul(246375, rider->motion.spatial.direction.y * 16)) + 188723);
            }
        }
        rider->motion.state_flags &= 0xFFFFCFFF;
        if (rider->motion.mode_flags & 0x80)
        {
            if (((rider->motion.paired_rider != NULL)) && rider->list_node.next)
                goto next_ground_actor;
            if (!(rider->motion.input_flags & 0x04000000) && rider->motion.speed > 327679)
            {
                sint32 bank_sign = ((sint32)(uint32)rider->dynamics.bank_angle) >> 31;
                if (((sint32)rider->dynamics.effect_time) <= 0 || ((sint32)((uint32)rider->dynamics.bank_angle + bank_sign ^ bank_sign)) <= 52428)
                {
                    speed = rider->motion.speed;
                    if (((sint32)speed) > 1114111)
                    {
                        rider->dynamics.effect_time -= delta;
                        goto next_ground_actor;
                    }
                    uint32 wobble_rate = (((sint32)speed) > 327679) ? (((uint32)fixed_mul(-3276, speed - 1114112)) + 26214) : 65536;
                    uint32 wobble_ticks = rider->dynamics.effect_time;
                    if (((sint32)wobble_ticks) < 0)
                        rider->dynamics.effect_time = 0;
                    else
                    {
                        uint32 wobble_divisor = (((sint32)wobble_rate) >> 1) + (((sint32)(wobble_rate - 2)) >> 31);
                        uint32 wobble_period = wobble_divisor ? (0x80000000 / wobble_divisor) : 0xFFFFFFFF;
                        uint32 next_wobble_ticks = wobble_ticks + delta;
                        rider->dynamics.effect_time = next_wobble_ticks;
                        if (((sint32)next_wobble_ticks) >= ((sint32)(3 * wobble_period)))
                            rider->dynamics.effect_time = next_wobble_ticks - wobble_period;
                    }
                    uint32 wobble_wave = (uint32)fixed_mul(65536, ((sint16)rsin((((uint32)fixed_mul(wobble_rate, rider->dynamics.effect_time)) >> 2 & 0x3FFC) >> 2)) * 16);
                    uint32 bank_wave = (uint32)fixed_mul(((rider->motion.speed > 327679) ? (((uint32)fixed_mul(-3822, (uint32)rider->motion.speed - 1114112)) + 6553) : 52428), wobble_wave);
                    wobble_ticks = rider->dynamics.effect_time;
                    if (((sint32)wobble_ticks) > 65535)
                    {
                        rider->motion.spatial.motion_response.state.accumulator = wobble_wave;
                        rider->dynamics.bank_angle = bank_wave;
                    }
                    else
                    {
                        uint32 blended_pitch_rate = (uint32)fixed_mul(65536 - wobble_ticks, rider->motion.spatial.motion_response.state.accumulator);
                        blended_pitch_rate += (uint32)fixed_mul(rider->dynamics.effect_time, wobble_wave);
                        rider->motion.spatial.motion_response.state.accumulator = blended_pitch_rate;
                        uint32 blended_bank_angle = (uint32)fixed_mul(65536 - rider->dynamics.effect_time, rider->dynamics.bank_angle);
                        blended_bank_angle += (uint32)fixed_mul(rider->dynamics.effect_time, bank_wave);
                        rider->dynamics.bank_angle = blended_bank_angle;
                    }
                    goto next_ground_actor;
                }
            }
            if (body->mode >= 2)
            {
                rider->motion.input_flags &= 0xFBFFFFFF;
                rider->motion.mode_flags = rider->motion.mode_flags & 0xFFFFFF7F | 0x200840;
            }
            goto next_ground_actor;
        }
        uint32 steer_accel = rider->dynamics.steer_accel;
        if (steer_accel)
            rider->dynamics.steer_rate = rider->dynamics.steer_rate + (uint32)fixed_mul(steer_accel, delta);
        uint32 steer_rate = rider->dynamics.steer_rate;
        if (steer_rate)
        {
            uint32 next_steer_angle;
            if (rider->dynamics.steer_accel)
            {
                rider->dynamics.effect_time += delta;
                next_steer_angle = rider->dynamics.steer_origin + ((uint32)fixed_mul(rider->dynamics.effect_time, ((uint32)rider->dynamics.steer_rate) - ((sint32)((uint32)fixed_mul(rider->dynamics.steer_accel, rider->dynamics.effect_time))) / 2));
            }
            else
                next_steer_angle = rider->dynamics.steer_angle + (uint32)fixed_mul(steer_rate, delta);
            rider->dynamics.steer_angle = next_steer_angle;
            sint32 steer_sign = (sint32)(uint32)rider->dynamics.steer_angle >> 31;
            if ((sint32)((uint32)rider->dynamics.steer_angle + steer_sign ^ steer_sign) > 102942)
            {
                rider->dynamics.steer_angle = (sint32)(uint32)rider->dynamics.steer_angle > 0 ? 102943 : (uint32)-102943;
                rider->dynamics.steer_accel = 0;
                rider->dynamics.steer_rate = 0;
            }
            rider->dynamics.steer_blend = 0;
        }
        else
        {
            uint32 bank_rate = rider->dynamics.bank_rate;
            if (bank_rate)
            {
                uint32 next_bank_angle = rider->dynamics.bank_angle + (uint32)fixed_mul(bank_rate, delta);
                uint32 bank_target_mask = (((sint32)next_bank_angle) >= ((sint32)((uint32)rider->dynamics.bank_target)) && ((sint32)((uint32)rider->dynamics.bank_target)) < ((sint32)((uint32)rider->dynamics.bank_angle)) || ((sint32)((uint32)rider->dynamics.bank_target)) >= ((sint32)next_bank_angle) && ((sint32)((uint32)rider->dynamics.bank_angle)) < ((sint32)((uint32)rider->dynamics.bank_target))) ? 0xFFFFFFFF : 0;
                rider->dynamics.steer_blend = 0;
                rider->dynamics.bank_angle = rider->dynamics.bank_target + (bank_target_mask & next_bank_angle - rider->dynamics.bank_target);
                rider->dynamics.bank_rate = bank_target_mask & rider->dynamics.bank_rate;
            }
        }
        uint32 control_steer_accel = rider->controls.steer_accel;
        if (control_steer_accel)
        {
            sint32 prev_heading_rate = rider->motion.spatial.motion_response.state.accumulator;
            sint32 next_heading_rate = prev_heading_rate + (uint32)fixed_mul(control_steer_accel, delta);
            if (next_heading_rate < 0 && prev_heading_rate >= 0 || next_heading_rate > 0 && prev_heading_rate <= 0)
            {
                rider->controls.steer_accel = 0;
                rider->motion.spatial.motion_response.state.accumulator = 0;
            }
            else
                rider->motion.spatial.motion_response.state.accumulator = next_heading_rate;
            rider->motion.spatial.motion_response.state.accumulator = rider->motion.spatial.motion_response.state.accumulator + (((sint32)(rider->motion.spatial.motion_response.state.accumulator + rider->physics->steering_limit)) >> 31 & 0 - rider->physics->steering_limit - rider->motion.spatial.motion_response.state.accumulator) + (((sint32)(rider->physics->steering_limit - rider->motion.spatial.motion_response.state.accumulator)) >> 31 & rider->physics->steering_limit - rider->motion.spatial.motion_response.state.accumulator);
        }
        mode_flags = rider->motion.mode_flags;
        if (mode_flags & 0x40)
        {
            uint32 steering_angle = rider->dynamics.steer_angle;
            if (mode_flags & 0x18000 && ((sint32)(rider->dynamics.steer_rate ^ steering_angle)) >= 0)
            {
                uint32 heading_accel = (((sint32)steering_angle) < 0) ? ((uint32)-163840) : 163840;
                if (((uint32)rider->dynamics.heading_accel) != heading_accel)
                {
                    rider->dynamics.effect_time = 0;
                    rider->dynamics.heading_target = rider->dynamics.heading_angle;
                }
                rider->dynamics.heading_accel = heading_accel;
                rider->motion.mode_flags |= 0x20000;
            }
            else
                rider->dynamics.heading_accel = 0;
            steering_angle = rider->dynamics.steer_angle;
            sint32 steering_sign = (sint32)steering_angle >> 31;
            uint32 steer_mag = steering_angle + steering_sign ^ steering_sign;
            if ((sint32)steer_mag > 45752 || rider->motion.mode_flags & 0x200000)
            {
                uint32 body_flags = body->flags;
                if (body->mode < 2)
                    body_flags |= 0x8000;
                body->flags = body_flags;
                if (passenger)
                {
                    RIDER_ACTOR *paired = rider->motion.paired_rider;
                    XASSERT(paired != NULL);
                    XASSERT(paired);

                    RIDER_BODY_STATE *paired_body = paired->motion.body;
                    XASSERT(paired_body != NULL);
                    XASSERT(paired_body);

                    uint32 paired_body_flags = paired_body->flags;
                    if (paired_body->mode < 2)
                        paired_body_flags |= 0x8000;
                    paired_body->flags = paired_body_flags;
                }
            }
            if (steer_mag == 102943)
            {
                rider->motion.mode_flags = rider->motion.mode_flags & 0xFFDC7FBF | 0x900;
                uint32 sound_random = runtime_frame_sample() & 255;
                race_audio_play_positioned_sound(rider->motion.spatial.position.x, rider->motion.spatial.position.z, ((5 * sound_random) >> 8) + 50, 0);
            }
            goto next_ground_actor;
        }
        if (!(mode_flags & 0x20))
            goto next_ground_actor;
        int paired_pull = ((rider->motion.paired_rider != NULL)) && rider->list_node.next && ((sint32)((uint32)rider->dynamics.heading_angle)) > 0;
        if (paired_pull)
        {
            uint32 heading_target = rider->dynamics.heading_target;
            uint32 heading_angle = rider->dynamics.heading_angle;
            uint32 heading_delta = heading_target - heading_angle;
            uint32 bank_fraction;
            if (((sint32)heading_delta) > 0)
                bank_fraction = fixed_unsigned_ratio(heading_delta, 22876) - 65536;
            else
                bank_fraction = -65536 - fixed_unsigned_ratio(heading_angle - heading_target, 22876);
            rider->dynamics.bank_angle = ((uint32)fixed_mul(bank_fraction, 34314));
            if (((uint32)rider->dynamics.heading_angle) != ((uint32)rider->dynamics.heading_target))
                goto next_ground_actor;
            goto ground_skid_start;
        }
        if (rider->dynamics.bank_angle)
        {
            if ((((uint32)rider->dynamics.heading_angle) == ((uint32)rider->dynamics.heading_target) || !rider->motion.speed) && !(rider->motion.mode_flags & 0x20000))
            {
                rider->dynamics.bank_target = 0;
                rider->dynamics.bank_rate = ((((sint32)((uint32)rider->dynamics.bank_angle)) > 0) ? ((uint32)-294912) : 294912);
                rider->controls.steer_accel = ((((sint32)(uint32)rider->motion.spatial.motion_response.state.accumulator) > 0) ? ((uint32)-196608) : 196608);
                rider->motion.mode_flags |= 0x20000;
            }
            goto ground_skid_finish;
        }
    ground_skid_start:;

        rider->motion.spatial.motion_response.state.accumulator = ((((sint32)((uint32)rider->dynamics.heading_angle)) > 0) ? 524288 : ((uint32)-524288));
        rider->dynamics.effect_duration = 0;
        rider->pose.basis.side.x = rider->motion.spatial.collision.basis.values[6];
        rider->pose.basis.side.y = rider->motion.spatial.collision.basis.values[7];
        rider->pose.basis.side.z = rider->motion.spatial.collision.basis.values[8];
        uint32 pitch_angle = fixed_asin_angle((uint32)rider->motion.spatial.direction.y << 4);
        sint16 target_dir_y = rcos(1251 - pitch_angle & 4095);
        speed = rider->motion.speed;
        if ((sint32)speed > 493551)
        {
            sint16 speed_limit_y = (0 - fixed_unsigned_ratio(493551, speed)) >> 4;
            if (speed_limit_y < target_dir_y)
                speed_limit_y = target_dir_y;
            target_dir_y = speed_limit_y;
        }
        if (rider->motion.spatial.direction.y != target_dir_y)
        {
            sint32 direction_x = rider->motion.spatial.direction.x * 16;
            sint32 direction_z = rider->motion.spatial.direction.z * 16;
            sint32 direction_y = target_dir_y * 16;
            rider->motion.spatial.direction.y = target_dir_y;
            sint32 horizontal_len_sq = fixed_mul(direction_x, direction_x) + fixed_mul(direction_z, direction_z);
            if (horizontal_len_sq < 6)
            {
                direction_x = 0;
                direction_z = 655;
                horizontal_len_sq = 6;
            }
            int target_positive = 65536 - fixed_mul(direction_y, direction_y) > 0;
            int length_positive = horizontal_len_sq > 0;
            sint32 horizontal_target_sq = 65536 - fixed_mul(direction_y, direction_y);
            uint32 horizontal_scale_sq = fixed_unsigned_ratio(target_positive ? horizontal_target_sq : -horizontal_target_sq, length_positive ? horizontal_len_sq : -horizontal_len_sq);
            if (target_positive != length_positive)
                horizontal_scale_sq = 0 - horizontal_scale_sq;
            uint32 horizontal_scale = 4 * fixed_sqrt12(horizontal_scale_sq);
            rider->motion.spatial.direction.x = (uint16)((sint32)((uint32)fixed_mul(horizontal_scale, direction_x)) >> 4);
            rider->motion.spatial.direction.z = (uint16)((sint32)((uint32)fixed_mul(horizontal_scale, direction_z)) >> 4);
        }
        rider->motion.mode_flags = rider->motion.mode_flags & 0xFFFFFFDF | 0x40A00;
    ground_skid_finish:
        if (!paired_pull)
        {
            if (rider->motion.mode_flags & 0x200 || ((uint32)rider->dynamics.bank_angle) <= 34313 || ((sint32)((uint32)rider->dynamics.bank_angle)) > -34314 && ((sint32)((uint32)rider->dynamics.bank_angle)) < 0)
            {
                if (body->mode < 2)
                    body->flags |= 0x8000;
                if (passenger)
                {
                    RIDER_ACTOR *paired = rider->motion.paired_rider;
                    XASSERT(paired != NULL);
                    XASSERT(paired);

                    RIDER_BODY_STATE *paired_body = paired->motion.body;
                    XASSERT(paired_body != NULL);
                    XASSERT(paired_body);

                    if (paired_body->mode < 2)
                        paired_body->flags |= 0x8000;
                }
            }
        }

        goto next_ground_actor;
    ground_idle:
        if (!rider->motion.speed)
        {
            rider->dynamics.heading_rate = 0;
            rider->dynamics.effect_time = 0;
            if (rider->dynamics.heading_angle)
            {
                memcpy(rider->motion.spatial.direction.values, rider->motion.spatial.collision.basis.values + 6, sizeof(rider->motion.spatial.direction.values));
                sint32 road_up_y = rider->motion.spatial.collision.basis.values[4];
                xport_gte_write_control(0, rider->motion.spatial.collision.basis.values[3]);
                sint32 road_up_z = rider->motion.spatial.collision.basis.values[5];
                xport_gte_write_control(2, road_up_y);
                xport_gte_write_control(4, road_up_z);
                sint32 travel_y = rider->motion.spatial.direction.y;
                sint32 travel_z = rider->motion.spatial.direction.z;
                xport_gte_write_data(9, rider->motion.spatial.direction.x);
                xport_gte_write_data(10, travel_y);
                xport_gte_write_data(11, travel_z);
                xport_gte_execute(0x178000C);
                uint32 support_x = xport_gte_read_data(9);
                uint32 support_y = xport_gte_read_data(10);
                uint32 support_z = xport_gte_read_data(11);
                rider->pose.support_n[0] = (uint16)support_x;
                rider->pose.support_n[1] = (uint16)support_y;
                rider->pose.support_n[2] = (uint16)support_z;
                if (!vector3_normalize(&rider->pose.support_n[0]))
                {
                    rider->pose.support_n[0] = rider->motion.spatial.world_basis.values[0];
                    rider->pose.support_n[1] = rider->motion.spatial.world_basis.values[1];
                    rider->pose.support_n[2] = rider->motion.spatial.world_basis.values[2];
                }
                rider->dynamics.heading_angle = 0;
            }
        }

    next_ground_actor:
        node = node->prev;
    }

    update_recovery_list(&rider_lists.heads[3]);
    update_recovery_list(&rider_lists.heads[2]);
    remaining = (*actor_pools[0].last_idx);
    rider_index = 0;
    while (remaining >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && rider_index < actor_pool_state[0].capacity && rider_index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[rider_index];
        RIDER_BODY_STATE *body;
        RIDER_BODY_STATE *linked;
        if (rider->motion.mode_flags & 0x08001800)
            rider_update_motion_list(rider);
        body = rider->motion.body;
        XASSERT(body != NULL);
        XASSERT(body);

        if (body->mode >= 2 && ((sint16)body->spatial.participation_flags.word))
            rider_body_update(body, delta);
        if (rider_body_require(rider->motion.body)->action_flags & 16)
        {
            RIDER_ACTOR *paired = rider->motion.paired_rider;
            XASSERT(paired != NULL);
            XASSERT(paired);

            linked = paired->motion.body;
            XASSERT(linked != NULL);
            XASSERT(linked);

            if (linked->mode >= 2 && ((sint16)linked->spatial.participation_flags.word))
                rider_body_update(linked, delta);
        }
        --remaining;
        ++rider_index;
    }

    update_orientation_list(&rider_lists.heads[1]);
    update_orientation_list(&rider_lists.heads[3]);
    node = (&rider_lists.heads[4]);
    for (;;)
    {
        uint32 speed_sq;
        uint32 speed;
        sint32 old_speed;
        sint32 drag;
        sint32 roll_sine;
        sint32 roll_cosine;
        sint32 pitch_sine;
        sint32 pitch_cosine;
        sint32 yaw_sine;
        sint32 yaw_cosine;
        sint32 roll_pitch_sine;
        sint32 pitch_sine_roll_cosine;
        sint32 rotation_q16[3][3];
        sint32 roll;
        sint32 yaw;
        VEC3 projected_side;
        sint16 packed_rotation_q12[9];
        int crossed;
        int orthogonal = 1;
        unsigned axis;
        node = node->prev;
        if (node == (&rider_lists.heads[4]))
            break;
        RIDER_ACTOR *rider = node->rider;
        if (rider->motion.mode_flags & 0x80000)
        {
            uint32 bank_rate = rider->dynamics.bank_rate;
            if (bank_rate)
            {
                uint32 roll_limit = 102943;
                sint32 next_roll_angle = rider->dynamics.roll_angle + (uint32)fixed_mul(bank_rate, delta);
                rider->dynamics.roll_angle = next_roll_angle;
                if (rider->motion.paired_rider != NULL && next_roll_angle > 0)
                    roll_limit = 183010;
                uint32 roll_angle = rider->dynamics.roll_angle;
                roll_angle += ((sint32)(roll_angle + roll_limit) >> 31 & 0 - roll_limit - roll_angle) + ((sint32)(roll_limit - roll_angle) >> 31 & roll_limit - roll_angle);
                rider->dynamics.roll_angle = roll_angle;
                sint32 roll_sign = (sint32)roll_angle >> 31;
                if ((roll_angle + roll_sign ^ roll_sign) == roll_limit)
                    rider->dynamics.bank_rate = 0;
            }
            sint32 forward_up_alignment = vector3_dot(rider->pose.basis.forward.values, (rider->motion.spatial.collision.basis.values + 3));
            crossed = rider->motion.mode_flags & 0x100000 ? forward_up_alignment >= 0 : forward_up_alignment <= 0;
            if (crossed && ((sint32)vector3_dot(rider->pose.basis.up.values, (rider->motion.spatial.collision.basis.values + 3))) < 0)
            {
                rider->motion.mode_flags = ((rider->motion.mode_flags & 0x100000) ? (rider->motion.mode_flags & 0xFFEFFFFF) : (rider->motion.mode_flags | 0x100000));
                crossed = 0;
            }
            if (!rider->motion.spatial.motion_response.state.accumulator || crossed)
            {
                rider->motion.spatial.motion_response.state.accumulator = 0;
                uint32 side_up_alignment = vector3_dot(rider->pose.basis.side.values, (rider->motion.spatial.collision.basis.values + 3));
                sint32 alignment_sign = (sint32)side_up_alignment >> 31;
                if ((sint32)(side_up_alignment + alignment_sign ^ alignment_sign) < 6554)
                {
                    sint32 road_up_y = rider->motion.spatial.collision.basis.values[4];
                    xport_gte_write_control(0, rider->motion.spatial.collision.basis.values[3]);
                    sint32 road_up_z = rider->motion.spatial.collision.basis.values[5];
                    xport_gte_write_control(2, road_up_y);
                    xport_gte_write_control(4, road_up_z);
                    sint32 pose_forward_y = rider->pose.basis.forward.y;
                    sint32 pose_forward_z = rider->pose.basis.forward.z;
                    xport_gte_write_data(9, rider->pose.basis.forward.x);
                    xport_gte_write_data(10, pose_forward_y);
                    xport_gte_write_data(11, pose_forward_z);
                    xport_gte_execute(0x178000C);
                    uint32 side_x = xport_gte_read_data(9);
                    uint32 side_y = xport_gte_read_data(10);
                    uint32 side_z = xport_gte_read_data(11);
                    rider->pose.basis.side.x = (uint16)side_x;
                    rider->pose.basis.side.y = (uint16)side_y;
                    rider->pose.basis.side.z = (uint16)side_z;
                }
                else
                {
                    vector3_add_scaled_short(rider->pose.basis.side.values, (rider->motion.spatial.collision.basis.values + 3), 0 - side_up_alignment, projected_side.values);
                    rider->pose.basis.side.x = ((uint16)(projected_side.x >> 4));
                    rider->pose.basis.side.y = ((uint16)(projected_side.y >> 4));
                    orthogonal = 0;
                    rider->pose.basis.side.z = ((uint16)(projected_side.z >> 4));
                }
                vector3_normalize(rider->pose.basis.side.values);
                sint32 pose_side_y = rider->pose.basis.side.y;
                xport_gte_write_control(0, rider->pose.basis.side.x);
                sint32 pose_side_z = rider->pose.basis.side.z;
                xport_gte_write_control(2, pose_side_y);
                xport_gte_write_control(4, pose_side_z);
                sint32 road_up_y = rider->motion.spatial.collision.basis.values[4];
                sint32 road_up_z = rider->motion.spatial.collision.basis.values[5];
                xport_gte_write_data(9, rider->motion.spatial.collision.basis.values[3]);
                xport_gte_write_data(10, road_up_y);
                xport_gte_write_data(11, road_up_z);
                xport_gte_execute(0x178000C);
                uint32 forward_x = xport_gte_read_data(9);
                uint32 forward_y = xport_gte_read_data(10);
                uint32 forward_z = xport_gte_read_data(11);
                rider->pose.basis.forward.x = (uint16)forward_x;
                rider->pose.basis.forward.y = (uint16)forward_y;
                rider->pose.basis.forward.z = (uint16)forward_z;
                if (orthogonal)
                {
                    rider->pose.basis.up.x = rider->motion.spatial.collision.basis.values[3];
                    rider->pose.basis.up.y = rider->motion.spatial.collision.basis.values[4];
                    rider->pose.basis.up.z = rider->motion.spatial.collision.basis.values[5];
                }
                else
                {
                    vector3_normalize(rider->pose.basis.forward.values);
                    sint32 normalized_forward_y = rider->pose.basis.forward.y;
                    xport_gte_write_control(0, rider->pose.basis.forward.x);
                    sint32 normalized_forward_z = rider->pose.basis.forward.z;
                    xport_gte_write_control(2, normalized_forward_y);
                    xport_gte_write_control(4, normalized_forward_z);
                    sint32 source_side_y = rider->pose.basis.side.y;
                    sint32 source_side_z = rider->pose.basis.side.z;
                    xport_gte_write_data(9, rider->pose.basis.side.x);
                    xport_gte_write_data(10, source_side_y);
                    xport_gte_write_data(11, source_side_z);
                    xport_gte_execute(0x178000C);
                    uint32 up_x = xport_gte_read_data(9);
                    uint32 up_y = xport_gte_read_data(10);
                    uint32 up_z = xport_gte_read_data(11);
                    rider->pose.basis.up.x = (uint16)up_x;
                    rider->pose.basis.up.y = (uint16)up_y;
                    rider->pose.basis.up.z = (uint16)up_z;
                }
            }
            if (!rider->motion.spatial.motion_response.state.accumulator && !rider->dynamics.bank_rate && orthogonal)
                rider->motion.mode_flags |= 0x200000;
            drag = 0;
        }
        else
        {
            uint32 effect_duration = rider->dynamics.effect_duration;
            if (effect_duration)
            {
                uint32 step = delta;
                uint32 effect_elapsed = rider->dynamics.effect_time + delta;
                rider->dynamics.effect_time = effect_elapsed;
                if ((sint32)effect_duration < (sint32)effect_elapsed)
                {
                    step -= effect_elapsed - effect_duration;
                    rider->dynamics.effect_duration = 0;
                }
                uint32 yaw_rate = rider->dynamics.steer_rate;
                if (yaw_rate)
                    rider->dynamics.yaw_angle = rider->dynamics.yaw_angle + (uint32)fixed_mul(yaw_rate, step);
                uint32 roll_rate = rider->dynamics.bank_rate;
                if (roll_rate)
                    rider->dynamics.roll_angle = rider->dynamics.roll_angle + (uint32)fixed_mul(roll_rate, step);
            }
            rider->motion.spatial.motion_response.state.accumulator = ((uint32)fixed_mul(65208, rider->motion.spatial.motion_response.state.accumulator));
            drag = (uint32)fixed_mul(environment_tuning.body_drag, delta);
        }
        uint32 pitch_rate = rider->motion.spatial.motion_response.state.accumulator;
        if (pitch_rate)
        {
            uint32 next_pitch_angle = rider->controls.pitch_angle + (uint32)fixed_mul(pitch_rate, delta);
            rider->controls.pitch_angle = next_pitch_angle;
            if ((sint32)next_pitch_angle > 411773)
                rider->controls.pitch_angle = next_pitch_angle - 411774;
            else if ((sint32)next_pitch_angle <= -411774)
                rider->controls.pitch_angle = next_pitch_angle + 411774;
            sint32 pitch_idx = (163 * rider->controls.pitch_angle) >> 14 & 4095;
            sint32 pitch_c = rcos(pitch_idx) * 16;
            sint32 pitch_s = rsin(pitch_idx) * 16;
            vector3_combine_short(rider->controls.pitch.basis.row2.values, rider->controls.pitch.basis.row1.values, rider->pose.basis.forward.values, pitch_c, pitch_s);
            vector3_combine_short(rider->controls.pitch.basis.row2.values, rider->controls.pitch.basis.row1.values, rider->pose.basis.up.values, -pitch_s, pitch_c);
        }
        pitch_sine = rsin(0) * 16;
        roll = (163 * ((uint32)rider->dynamics.roll_angle)) >> 14 & 4095;
        yaw = (163 * ((uint32)rider->dynamics.yaw_angle)) >> 14 & 4095;
        roll_sine = rsin(roll) * 16;
        pitch_cosine = rcos(0) * 16;
        yaw_sine = rsin(yaw) * 16;
        yaw_cosine = rcos(yaw) * 16;
        roll_cosine = rcos(roll) * 16;
        roll_pitch_sine = fixed_mul(roll_sine, pitch_sine);
        pitch_sine_roll_cosine = fixed_mul(pitch_sine, roll_cosine);
        rotation_q16[0][0] = fixed_mul(roll_cosine, yaw_cosine) + fixed_mul(roll_pitch_sine, yaw_sine);
        rotation_q16[0][1] = fixed_mul(roll_sine, pitch_cosine);
        rotation_q16[0][2] = fixed_mul(roll_pitch_sine, yaw_cosine) - fixed_mul(roll_cosine, yaw_sine);
        rotation_q16[1][0] = fixed_mul(pitch_sine_roll_cosine, yaw_sine) - fixed_mul(roll_sine, yaw_cosine);
        rotation_q16[1][1] = fixed_mul(roll_cosine, pitch_cosine);
        rotation_q16[1][2] = fixed_mul(roll_sine, yaw_sine) + fixed_mul(pitch_sine_roll_cosine, yaw_cosine);
        rotation_q16[2][0] = fixed_mul(pitch_cosine, yaw_sine);
        rotation_q16[2][1] = -pitch_sine;
        rotation_q16[2][2] = fixed_mul(pitch_cosine, yaw_cosine);
        for (axis = 0; axis < 9; ++axis)
        {
            packed_rotation_q12[axis] = (uint16)(rotation_q16[axis / 3][axis % 3] >> 4);
        }

        matrix_multiply_gte(packed_rotation_q12, rider->pose.basis_coefficients, rider->motion.spatial.world_basis.values);

        if (!(rider->motion.state_flags & 0x100000))
        {
            uint32 drag_x = (uint32)fixed_mul(drag, rider->motion.spatial.movement.x);
            rider->motion.spatial.movement.x -= drag_x;
            uint32 drag_y = (uint32)fixed_mul(drag, rider->motion.spatial.movement.y);
            drag_y -= (uint32)fixed_mul(643207, delta);
            rider->motion.spatial.movement.y -= drag_y;
            uint32 drag_z = (uint32)fixed_mul(drag, rider->motion.spatial.movement.z);
            rider->motion.spatial.movement.z -= drag_z;
        }
        old_speed = rider->motion.spatial.speed;
        speed_sq = ((uint32)((((sint64)rider->motion.spatial.movement.z) * rider->motion.spatial.movement.z) >> 16)) + ((uint32)((((sint64)rider->motion.spatial.movement.y) * rider->motion.spatial.movement.y) >> 16)) + ((uint32)((((sint64)rider->motion.spatial.movement.x) * rider->motion.spatial.movement.x) >> 16));
        rider->motion.speed_sq = speed_sq;
        speed = 4 * fixed_sqrt12(speed_sq);
        rider->motion.spatial.speed = speed;
        rider->motion.speed = speed;
        if (speed)
        {
            uint32 magnitude = (((sint32)speed) < 0) ? (0 - speed) : speed;
            uint32 divisor = (((sint32)magnitude) >> 1) + (((sint32)(magnitude - 2)) >> 31);
            uint32 reciprocal = divisor ? (0x80000000 / divisor) : 0xFFFFFFFF;
            if (((sint32)speed) < 0)
                reciprocal = 0 - reciprocal;
            vector3_scale_to_short(reciprocal, rider->motion.spatial.movement.values, rider->motion.spatial.direction.values);
        }
        if (old_speed > 585943 && rider->motion.spatial.speed <= 585943)
        {
            rider->motion.spatial.speed = 585944;
            vector3_scale_short(585944, rider->motion.spatial.direction.values, rider->motion.spatial.movement.values);
        }
        rider->dynamics.rolling_force += delta;
        actor_rebuild_collision_basis(&rider->motion.spatial);
    }

    node = rider_lists.heads[0].prev;
    while (node != (&rider_lists.heads[0]))
    {
        update_inactive_motion(node->rider, delta);
        node = node->prev;
    }

    return;
}

uint32 rider_begin_paired_recovery(struct RIDER_ACTOR *actor_rider_owner)
{
    FUNCTION_MARKER(0x80074D58, "RASHCDG.BIN");
    RIDER_ACTOR *linked = actor_rider_owner->motion.paired_rider;
    uint32 recovery_requested = actor_rider_owner->motion.input_flags & 0x400;
    if (recovery_requested)
    {
        XASSERT(linked);

        RIDER_BODY_STATE *state = linked->motion.body;
        XASSERT(state);

        uint32 body_attached = state->mode < 2;
        if (body_attached)
        {
            linked->motion.mode_flags |= 8;
            state->spatial.movement.launch_dir.x = actor_rider_owner->motion.spatial.direction.x;
            state->spatial.movement.launch_dir.y = actor_rider_owner->motion.spatial.direction.y;
            state->spatial.movement.launch_dir.z = actor_rider_owner->motion.spatial.direction.z;
            state->flags |= 0x200000;
            state->spatial.speed = (uint32)actor_rider_owner->motion.spatial.speed + 878916;
            rider_body_begin_recovery(state);
            linked->motion.mode_flags &= ~8;
            if (!actor_rider_owner->controls.pitch_angle)
            {
                actor_rider_owner->controls.pitch.motion.accel = 3003949;
                actor_rider_owner->controls.pitch.motion.ticks = 0;
                actor_rider_owner->controls.pitch.motion.rate = 0xFFF80000;
                actor_rider_owner->controls.pitch.motion.origin = 0;
            }
            uint32 input_flags = actor_rider_owner->motion.input_flags & 0xFFFFFBFF;
            actor_rider_owner->motion.input_flags = input_flags;
            return input_flags;
        }
        return body_attached;
    }
    return recovery_requested;
}

void rider_update_route_dir(void)
{
    RIDER_ACTOR *rider = rider_actor_roots.primary;
    XASSERT(rider);

    uint32 flags = rider->motion.input_flags;
    sint32 side = rider->motion.spatial.road_position.direction ^ mission_placements.travel_direction;
    FUNCTION_MARKER(0x800C92F8, "RASHCDG.BIN");
    if (side < 0 && !(flags & 0x08000000))
    {
        const ROAD_PIECE *piece = rider->motion.spatial.route.state.piece_ref;
        XASSERT(piece);

        if ((sint32)vector3_dot(piece->tangent, rider->motion.spatial.collision.basis.values + 6) < -46333)
        {
            rider->dynamics.event_time = 0;
            rider->motion.input_flags = flags | 0x28000000;
            rider->motion.state_flags &= 0xFFFFFDFF;
        }
        return;
    }
    if (side >= 0 && flags & 0x08000000)
    {
        sint32 boundary = (race_rules_checkpoint_progress(1) - 25u) << 16;
        if (((sint32)rider->motion.spatial.road_position.progress) < boundary)
        {
            const ROAD_PIECE *piece = rider->motion.spatial.route.state.piece_ref;
            XASSERT(piece);

            if ((sint32)vector3_dot(piece->tangent, rider->motion.spatial.collision.basis.values + 6) > 62914)
                rider->motion.input_flags = flags & 0xD7FFFFFF;
        }
    }
}

uint32 rider_reset_motion(struct RIDER_ACTOR *object_rider_owner)
{
    FUNCTION_MARKER(0x8002090C, "SLUS_010.53");
    RIDER_PHYSICS *config = object_rider_owner->physics;
    uint32 brake_force;
    uint32 positive_force;
    uint32 positive_divisor;
    uint32 forward_y;
    uint32 gravity_x;
    uint32 gravity_y;
    RIDER_ACTOR *linked;
    if (object_rider_owner->pose.contact_ref.kind)
        rider_update_contact_motion(object_rider_owner);
    object_rider_owner->dynamics.contact_projection[1] = 0;
    object_rider_owner->dynamics.contact_projection[0] = 0;
    object_rider_owner->dynamics.body_offset = 0;
    object_rider_owner->dynamics.surface_offset = 0;
    object_rider_owner->dynamics.net_drag = 0;
    object_rider_owner->dynamics.base_drag = 0;
    object_rider_owner->dynamics.rolling_force = 0;
    object_rider_owner->dynamics.friction_force = 0;
    object_rider_owner->dynamics.brake_load = 0;
    object_rider_owner->dynamics.effect_duration = 0;
    object_rider_owner->dynamics.effect_time = 0;
    object_rider_owner->dynamics.control_lock_time = 0;
    object_rider_owner->dynamics.angular_limit = 0;
    object_rider_owner->dynamics.lean_bias = 0;
    object_rider_owner->dynamics.event_time = 0;
    object_rider_owner->dynamics.brake_slip = 0;
    object_rider_owner->dynamics.drive_slip = 0;
    object_rider_owner->dynamics.heading_target = 0;
    object_rider_owner->dynamics.heading_angle = 0;
    object_rider_owner->dynamics.heading_rate = 0;
    object_rider_owner->dynamics.heading_accel = 0;
    object_rider_owner->dynamics.yaw_angle = 0;
    object_rider_owner->dynamics.steer_rate = 0;
    object_rider_owner->dynamics.steer_accel = 0;
    object_rider_owner->dynamics.steer_blend = 0;
    object_rider_owner->dynamics.bank_target = 0;
    object_rider_owner->dynamics.bank_angle = 0;
    object_rider_owner->motion.input_flags &= 0xF8000000;
    object_rider_owner->motion.state_flags &= 0xC0000000;
    object_rider_owner->motion.mode_flags &= 0xF7B00000;
    object_rider_owner->dynamics.bank_rate = 0;
    object_rider_owner->controls.pitch_angle = 0;
    object_rider_owner->controls.pitch.motion.rate = 0;
    object_rider_owner->controls.pitch.motion.accel = 0;
    object_rider_owner->controls.steer_accel = 0;
    object_rider_owner->dynamics.side_gravity = 0;
    object_rider_owner->motion.spatial.motion_response.state.accumulator = 0;
    object_rider_owner->controls.lean_input = 0;
    object_rider_owner->controls.engine_rpm = 0;
    object_rider_owner->controls.brake_command = 0;
    object_rider_owner->controls.drive_command = 0;
    object_rider_owner->motion.speed_sq = 0;
    object_rider_owner->motion.speed = 0;
    object_rider_owner->motion.spatial.motion_response.state.parameter = 0;
    positive_force = ((sint32)((uint32)fixed_mul(config->brake_force_scale, 643207))) > 0;
    positive_divisor = ((sint32)config->brake_force_divisor) > 0;
    brake_force = (uint32)fixed_mul(config->brake_force_scale, 643207);
    uint32 brake_limit = fixed_unsigned_ratio(positive_force ? brake_force : 0 - brake_force, positive_divisor ? config->brake_force_divisor : 0 - config->brake_force_divisor);
    if (positive_force != positive_divisor)
        brake_limit = 0 - brake_limit;
    object_rider_owner->controls.brake_limit = brake_limit;
    uint32 drive_limit = config->engine_force_scale;
    forward_y = object_rider_owner->motion.spatial.collision.basis.values[7];
    object_rider_owner->pose.gear = (uint8)0;
    object_rider_owner->pose.ground_ref = (RIDER_SUPPORT){0};
    object_rider_owner->dynamics.roll_angle = 0;
    object_rider_owner->pose.lean_angle = 0;
    object_rider_owner->pose.lean_rate = 0;
    object_rider_owner->pose.ground_pitch = 0;
    object_rider_owner->pose.wheel_bias = 0;
    object_rider_owner->pose.wheel_angle[1] = 0;
    object_rider_owner->pose.wheel_angle[0] = 0;
    object_rider_owner->pose.steer_angle = 0;
    object_rider_owner->controls.drive_limit = drive_limit;
    uint32 ground_pitch = fixed_asin_angle(forward_y << 4);
    gravity_x = object_rider_owner->motion.spatial.collision.basis.values[1];
    object_rider_owner->pose.ground_pitch = (uint16)ground_pitch;
    gravity_x *= 157;
    gravity_y = object_rider_owner->motion.spatial.collision.basis.values[4];
    object_rider_owner->dynamics.gravity.x = gravity_x;
    gravity_y *= 157;
    object_rider_owner->dynamics.gravity.y = gravity_y;
    object_rider_owner->dynamics.gravity.z = object_rider_owner->motion.spatial.collision.basis.values[7] * 157;
    uint32 gravity_angle = fixed_atan2_angle(gravity_x, gravity_y);
    linked = object_rider_owner->motion.paired_rider;
    object_rider_owner->dynamics.steer_reference = -((sint32)(gravity_angle * 25736) >> 8);
    if (linked && object_rider_owner->list_node.next)
        linked->motion.spatial.motion_response.state.accumulator = 0;
    uint32 steer_angle = object_rider_owner->dynamics.steer_reference + ((uint32)object_rider_owner->dynamics.bank_angle);
    object_rider_owner->dynamics.steer_angle = steer_angle;
    return steer_angle;
}

uint32 rider_reset_road_basis(RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x8007EC30, "RASHCDG.BIN");
    XASSERT(rider);

    const ROAD_PIECE *piece = rider->motion.spatial.route.state.piece_ref;
    RIDER_ACTOR *linked;
    uint32 direction_snapshot[3];
    uint32 basis_snapshot[9];
    uint32 i;
    uint32 up_axis[3];
    uint32 forward_axis[3];
    uint32 side_axis[3];
    direction_snapshot[0] = (uint16)rider->motion.spatial.direction.x;
    direction_snapshot[1] = (uint16)rider->motion.spatial.direction.y;
    direction_snapshot[2] = (uint16)rider->motion.spatial.direction.z;

    for (i = 0; i < 3; ++i)
    {
        rider->motion.spatial.collision.basis.values[6 + i] = (uint16)direction_snapshot[i];
    }

    XASSERT(piece != NULL);
    XASSERT(piece);

    for (i = 0; i < 3; ++i)
    {
        rider->motion.spatial.collision.basis.values[3 + i] = (uint16)-piece->side_axis[i];
    }

    up_axis[0] = rider->motion.spatial.collision.basis.values[3];
    up_axis[1] = rider->motion.spatial.collision.basis.values[4];
    xport_gte_write_control(0, up_axis[0]);
    up_axis[2] = rider->motion.spatial.collision.basis.values[5];
    xport_gte_write_control(2, up_axis[1]);
    xport_gte_write_control(4, up_axis[2]);
    forward_axis[0] = rider->motion.spatial.collision.basis.values[6];
    forward_axis[1] = rider->motion.spatial.collision.basis.values[7];
    forward_axis[2] = rider->motion.spatial.collision.basis.values[8];
    xport_gte_write_data(9, forward_axis[0]);
    xport_gte_write_data(10, forward_axis[1]);
    xport_gte_write_data(11, forward_axis[2]);
    xport_gte_execute(0x178000C);
    side_axis[0] = xport_gte_read_data(9);
    side_axis[1] = xport_gte_read_data(10);
    side_axis[2] = xport_gte_read_data(11);
    rider->motion.spatial.collision.basis.values[0] = ((uint16)side_axis[0]);
    rider->motion.spatial.collision.basis.values[1] = ((uint16)side_axis[1]);
    rider->motion.spatial.collision.basis.values[2] = ((uint16)side_axis[2]);
    for (i = 0; i < 9; ++i)
    {
        basis_snapshot[i] = (uint16)rider->motion.spatial.collision.basis.values[i];
    }

    linked = rider->motion.paired_rider;
    rider->dynamics.heading_angle = 0;
    rider->controls.pitch_angle = 0;
    rider->dynamics.bank_angle = 0;
    rider->dynamics.steer_blend = 0;
    rider->motion.spatial.motion_response.state.accumulator = 0;
    for (i = 0; i < 9; ++i)
    {
        rider->motion.spatial.world_basis.values[i] = (uint16)basis_snapshot[i];
    }

    for (i = 0; i < 3; ++i)
    {
        rider->pose.support_n[i] = (uint16)basis_snapshot[i];
    }

    if (linked)
        linked->motion.spatial.motion_response.state.accumulator = 0;
    return basis_snapshot[0];
}

uint32 rider_align_road_heading(RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x80096564, "RASHCDG.BIN");
    XASSERT(rider);

    uint32 flip = 0;
    ACTOR_SPATIAL *selected_spatial;
    RIDER_BODY_STATE *secondary;
    uint32 id;
    sint32 dot;
    VEC3 vector;
    uint32 i;
    ROAD_INTERSECTION_REFERENCE route;
    const TRACK_MAP_JUNCTION_LINK *point;
    const TRACK_MAP_JUNCTION *lookup;
    uint32 diagonal[3];
    uint32 direction[3];
    uint32 product[3];
    RACE_INTERSECTION_LINK link;
    if (rider_has_road_link(rider))
    {
        secondary = rider->motion.body;
        rider_body_require(secondary);
        selected_spatial = (secondary->mode >= 3) ? (&secondary->spatial) : (&rider->motion.spatial);
        id = selected_spatial->road_position.route_key;
        if (!(id >> 16))
        {
            const ROAD_PIECE *piece = selected_spatial->route.state.piece_ref;
            XASSERT(piece != NULL);
            XASSERT(piece);

            dot = vector3_dot(piece->tangent, rider->motion.spatial.collision.basis.values + 6);
            if (road_intersection_find_link(selected_spatial->intersection, ((uint16)selected_spatial->road_position.route_key), &link) && link.direction < 0 && dot > 0)
                flip = 1;
        }
        else
        {
            route = road_intersection_find(id & 65535);
            const ROAD_BLOCK *block = selected_spatial->route.state.block_ref;
            XASSERT(block && block->file);

            lookup = track_map_find_bit(block->file->road_id);
            if (road_intersection_present(route) && lookup)
            {
                point = track_map_find_junction_link(lookup, road_intersection_road(route, 0));
                if (point)
                {
                    vector.x = point->position.x - selected_spatial->position.x;
                    vector.y = point->position.y - selected_spatial->position.y;
                    vector.z = point->position.z - selected_spatial->position.z;

                    vector3_normalize_wide(vector.values);
                    for (i = 0; i < 3; ++i)
                    {
                        rider->motion.spatial.collision.basis.values[6 + i] = ((uint16)(vector.values[i] >> 4));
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
                    vector3_normalize(rider->motion.spatial.collision.basis.values);
                    diagonal[0] = rider->motion.spatial.collision.basis.values[0];
                    diagonal[1] = rider->motion.spatial.collision.basis.values[1];
                    xport_gte_write_control(0, diagonal[0]);
                    diagonal[2] = rider->motion.spatial.collision.basis.values[2];
                    xport_gte_write_control(2, diagonal[1]);
                    xport_gte_write_control(4, diagonal[2]);
                    direction[0] = rider->motion.spatial.collision.basis.values[3];
                    direction[1] = rider->motion.spatial.collision.basis.values[4];
                    direction[2] = rider->motion.spatial.collision.basis.values[5];
                    xport_gte_write_data(9, direction[0]);
                    xport_gte_write_data(10, direction[1]);
                    xport_gte_write_data(11, direction[2]);
                    xport_gte_execute(0x178000C);
                    product[0] = xport_gte_read_data(9);
                    product[1] = xport_gte_read_data(10);
                    product[2] = xport_gte_read_data(11);
                    rider->motion.spatial.collision.basis.values[6] = ((uint16)product[0]);
                    rider->motion.spatial.collision.basis.values[7] = ((uint16)product[1]);
                    rider->motion.spatial.collision.basis.values[8] = ((uint16)product[2]);
                }
            }
        }
    }
    else if (rider->motion.mode_flags & 0x400000)
        flip = 1;
    if (flip)
    {
        for (i = 0; i < 3; ++i)
        {
            rider->motion.spatial.collision.basis.values[6 + i] = (uint16)-rider->motion.spatial.collision.basis.values[6 + i];
        }

        for (i = 0; i < 3; ++i)
        {
            rider->motion.spatial.collision.basis.values[i] = (uint16)-rider->motion.spatial.collision.basis.values[i];
        }
    }
    return road_route_update_position((rider->motion.spatial.collision.basis.values + 6), &rider->motion.spatial.route, &rider->motion.spatial.road_position);
}
