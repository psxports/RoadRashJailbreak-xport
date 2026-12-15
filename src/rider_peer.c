#include <stdlib.h>
#include <string.h>

#include "rider.h"
#include "track_map.h"
#include "passing_actors.h"
#include "actors.h"
#include "ambient_actors.h"
#include "race.h"
#include "camera.h"
#include "rider_body.h"
#include "audio.h"
#include "xport.h"
#include "common.h"
#include "road_route.h"
#include "session.h"
#include "psx.h"
#include "race_audio.h"
#include "traffic.h"
#include "scene_resources.h"
#include "resource_stream.h"
#include "geometry.h"
#include "animation.h"
#include "effects.h"
#include "collision.h"

POLICE_RIDER_STATE police_riders;

uint32 police_capture_rider_defaults(const RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x800644C8, "RASHCDI.BIN");
    if (!rider)
        return 0x80060000;
    uint32 is_player = rider->motion.descriptor.state.tag < cur_session->player_count;
    if (is_player)
        return is_player;
    uint32 rider_kind = rider->descriptor->kind_flags & 15;
    if (rider_kind != 2)
        return rider_kind;
    police_riders.template_valid = (uint8)1;
    police_riders.defaults.damage_factor = rider->descriptor->damage_factor;
    police_riders.defaults.base_strength = rider->descriptor->base_strength;
    police_riders.defaults.strength = rider->descriptor->strength;
    police_riders.defaults.strength_limit = rider->descriptor->strength_limit;
    police_riders.defaults.reaction_levels = rider->descriptor->reaction_levels;
    police_riders.defaults.behavior_levels = rider->descriptor->behavior_levels;
    police_riders.defaults.base_durability = rider->descriptor->base_durability;
    police_riders.defaults.selected_item = rider->descriptor->inventory.selected_item;
    police_riders.defaults.inventory_mask = rider->descriptor->inventory.inventory_mask;
    uint32 max_speed = rider->physics->max_speed;
    police_riders.target_player_mask = 0;
    police_riders.defaults.max_speed = max_speed;
    return max_speed;
}

RIDER_ACTOR *police_find_inactive_rider(void)
{
    sint32 count = actor_pool_state[0].last_idx;
    uint32 players = cur_session->player_count;
    uint32 index = 0;
    FUNCTION_MARKER(0x80095848, "RASHCDG.BIN");
    while (count >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && index < actor_pool_state[0].capacity && index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[index];
        if (rider->motion.descriptor.state.tag >= players && (rider->descriptor->kind_flags & 15u) == 2 && !(uint16)rider->motion.spatial.participation_flags.word && !(rider->speed.flags & 0x10))
            return rider;
        --count;
        ++index;
    }
    return NULL;
}

uint32 police_mark_packed_targets(uint32 packed)
{
    sint32 count = actor_pool_state[0].active_count;

    FUNCTION_MARKER(0x8009FC80, "RASHCDG.BIN");
    packed &= 0xFFFF;
    while (packed)
    {
        uint32 target_code = packed & 0x1F;
        if (target_code && (sint32)(target_code - 1) < count)
            police_riders.target_player_mask |= 1u << (target_code - 1);
        packed >>= 5;
    }
    return 0;
}

static sint32 spawn_mode(SESSION_STATE *state)
{
    sint32 mode = state->difficulty;

    if (((sint32)police_riders.active_count) > 0)
        mode += 3;
    return mode;
}

static uint32 filter_player_spawns(uint32 active[2])
{
    SESSION_STATE *session = cur_session;
    uint32 index;
    FUNCTION_MARKER(0x800A01CC, "RASHCDG.BIN");
    if (!(session->race_mode & 0x10) || !active[0] || !active[1])
        return 0;
    {
        RIDER_ACTOR *primary_rider = rider_actor_roots.primary;
        RIDER_ACTOR *secondary_rider = rider_actor_roots.secondary;
        XASSERT(primary_rider && secondary_rider);

        sint32 dx = (sint16)((uint32)primary_rider->motion.spatial.position.x >> 16) - (sint16)((uint32)secondary_rider->motion.spatial.position.x >> 16);
        sint32 dz = (sint16)((uint32)primary_rider->motion.spatial.position.z >> 16) - (sint16)((uint32)secondary_rider->motion.spatial.position.z >> 16);
        sint32 major_distance, minor_distance;
        if (dx < 0)
            dx = -dx;
        if (dz < 0)
            dz = -dz;
        major_distance = dx >= dz ? dx : dz;
        minor_distance = dx >= dz ? dz : dx;
        if (major_distance - (major_distance >> 5) - (major_distance >> 7) + ((minor_distance + (minor_distance >> 1)) >> 2) + ((minor_distance + (minor_distance >> 1)) >> 6) >= ((sint32)race_rules.rider_spawn_distance[session->difficulty] >> 1) + 100)
            return 0;
    }
    {
        uint32 in_front_of_peer_camera[2] = {0, 0};
        for (index = 0; index < session->player_count && index < 2; ++index)
        {
            RIDER_ACTOR *player = rider_actor_roots.players[index];
            CAMERA *camera = &cameras[index ^ 1];
            XASSERT(player != NULL);
            XASSERT(player);

            sint64 camera_forward_dot = (sint64)(player->motion.spatial.position.x - camera->spatial.position.x) * (camera->spatial.world_basis.values[6] * 16) + (sint64)(player->motion.spatial.position.y - camera->spatial.position.y) * (camera->spatial.world_basis.values[7] * 16) + (sint64)(player->motion.spatial.position.z - camera->spatial.position.z) * (camera->spatial.world_basis.values[8] * 16);
            in_front_of_peer_camera[index] = (sint32)(camera_forward_dot >> 16) >= 0;
        }
        if (in_front_of_peer_camera[0] == in_front_of_peer_camera[1])
        {
            if ((sint32)vector3_dot(cameras[0].spatial.world_basis.values + 6, cameras[1].spatial.world_basis.values + 6) < 0)
                for (index = 0; index < session->player_count && index < 2; ++index)
                {
                    active[index] = 0;
                }
        }
        else if (in_front_of_peer_camera[0])
            active[0] = 0;
        else
            active[1] = 0;
    }
    return 0;
}

static void place_forced(RIDER_ACTOR *rider, RIDER_ACTOR *spawned, SESSION_STATE *state)
{
    sint32 direction = rider->motion.spatial.road_position.direction > 0 ? 1 : -1;
    uint32 spacing = race_rules.rider_spawn_distance[state->difficulty];
    uint32 position = rider->motion.spatial.road_position.progress;
    const ROAD_ROUTE *route = &rider->motion.spatial.route;
    uint32 limit, difference, nonnegative;
    spawned->motion.spatial.road_position.route_key = rider->motion.spatial.road_position.route_key;
    spawned->motion.spatial.road_position.direction = direction;
    if (direction > 0)
        position += spacing;
    else
        position -= spacing;
    spawned->motion.spatial.road_position.progress = position;
    limit = road_route_length(route);
    nonnegative = ~((sint32)position >> 31) & position;
    difference = road_route_length(route) - position;
    position = nonnegative + ((sint32)(limit - position) >> 31 & difference);
    spawned->motion.spatial.road_position.progress = position;
}

static uint32 apply_rider_defaults(RIDER_ACTOR *rider)
{
    RIDER_STATE *descriptor;
    uint32 attempts;
    uint8 prev_label_id;
    sint32 label_base;

    FUNCTION_MARKER(0x80094184, "RASHCDG.BIN");
    if (!rider)
        return 0;
    descriptor = rider->descriptor;
    if ((descriptor->kind_flags & 0xF) != 2 || !police_riders.template_valid)
        return 0;
    descriptor->damage_factor = police_riders.defaults.damage_factor;
    descriptor->base_strength = police_riders.defaults.base_strength;
    descriptor->strength = police_riders.defaults.strength;
    descriptor->strength_limit = police_riders.defaults.strength_limit;
    descriptor->reaction_levels = police_riders.defaults.reaction_levels;
    descriptor->behavior_levels = police_riders.defaults.behavior_levels;
    descriptor->base_durability = police_riders.defaults.base_durability;
    descriptor->durability = police_riders.defaults.base_durability;
    descriptor->inventory.inventory_mask = police_riders.defaults.inventory_mask;
    descriptor->inventory.selected_item = police_riders.defaults.selected_item;
    descriptor->inventory.selected_amount = (uint8)0;
    descriptor->inventory.packed_amounts = 0;
    rider->physics->max_speed = police_riders.defaults.max_speed;
    label_base = ((sint32)cur_session->difficulty > 0 ? (sint32)cur_session->difficulty : 0) + (2 - (sint32)cur_session->difficulty < 0 ? 2 - (sint32)cur_session->difficulty : 0);
    label_base = 8 * label_base + 66;
    prev_label_id = descriptor->label_id;
    for (attempts = 0; attempts < 8; ++attempts)
    {
        uint8 label_id = (uint8)(label_base + (random_next() & 7));
        descriptor->label_id = label_id;
        if (label_id != prev_label_id)
            break;
    }
    return 0;
}

static void activate_rider(RIDER_ACTOR *primary_rider, SESSION_STATE *state)
{
    RIDER_EVENT event = {0};
    uint32 speed = race_rules.rider_respawn_speed[state->difficulty];
    RIDER_STATE *descriptor;
    rider_reset_motion(primary_rider);
    primary_rider->speed.target_speed = speed;
    primary_rider->motion.spatial.speed = speed;
    apply_rider_defaults(primary_rider);
    primary_rider->motion.spatial.participation_flags.word = primary_rider->motion.spatial.participation_flags.word & 0xffff0000 | ((uint16)1);
    RIDER_BODY_STATE *body = primary_rider->motion.body;
    rider_body_require(body);
    body->mode = 1;
    rider_apply_participation(primary_rider, 0);
    rider_events_clear(&primary_rider->events);
    event.code = (uint16)4;
    event.arg = (uint16)224;
    rider_event_enqueue(primary_rider, &event, 1);
    descriptor = primary_rider->descriptor;
    descriptor->spawn_tick_hi = ((uint16)(((sint32)state->race_ticks) >> 8));
}

uint32 police_update_respawns(uint32 delta, uint32 enabled)
{
    uint32 active[2] = {0, 0};
    SESSION_STATE *state;
    sint32 player_count, index, force = 0;
    FUNCTION_MARKER(0x8009E8A4, "RASHCDG.BIN");
    if (!enabled)
        return 0;
    state = cur_session;
    player_count = state->player_count;
    for (index = 0; index < player_count && index < 2; ++index)
    {
        RIDER_ACTOR *rider = rider_actor_roots.players[index];
        XASSERT(rider != NULL);
        XASSERT(rider);

        if (!rider->descriptor->finish_ticks && !(state->race_mode & 1) && !(rider->descriptor->flags & 0x40))
        {
            const RIDER_BODY_STATE *body = rider->motion.body;
            if ((sint16)rider->motion.spatial.participation_flags.word || rider_body_require(body)->mode >= 3 && (sint16)body->spatial.participation_flags.word)
                active[index] = (sint32)police_riders.total_count > 0;
        }
    }
    filter_player_spawns(active);
    for (index = 0; index < player_count && index < 2; ++index)
    {
        uint32 *cooldown = &session_state.race_control.traffic_cooldown_ticks[index];
        uint32 *timer, state_mode, high_bit, final_position, route_limited, should_consider, threshold;
        uint32 urgent = 0;
        if (!active[index])
        {
            *cooldown = 0xFFFF0000;
            continue;
        }
        RIDER_ACTOR *rider = rider_actor_roots.players[index];
        XASSERT(rider != NULL);
        XASSERT(rider);

        const RIDER_BODY_STATE *body = rider->motion.body;
        RIDER_STATE *descriptor = rider->descriptor;
        route_limited = actor_route_is_blocked(&rider->motion.spatial, &rider->motion.descriptor);
        high_bit = descriptor->flags >> 7;
        final_position = descriptor->rank == 1;
        if (descriptor->rank >= (sint32)(actor_pool_state[0].active_count - police_riders.total_count))
            urgent = rider->motion.spatial.speed <= 1464849;
        if (state->race_mode == 44 && state->mission_phase == 3)
            force = 1;
        timer = &session_state.race_control.traffic_check_ticks[index];
        *timer += delta;
        state_mode = state->difficulty;
        if ((sint32)*timer >= (sint32)race_rules.rider_spawn_interval_ticks[(uint32)spawn_mode(state)])
        {
            uint32 chance = random_next() % 100;
            uint32 limit = race_rules.rider_spawn_probability[(uint32)spawn_mode(state)];
            if (chance < limit)
            {
                uint32 nearest_id;
                sint32 limit_distance = race_rules.rider_spawn_distance[state_mode];
                if (limit_distance < (sint32)road_distance_to_junction(&rider->motion.spatial.road_position, &nearest_id, 1))
                    force = 1;
            }
            *timer = 0;
        }
        should_consider = rider_body_require(body)->mode != 1 || (sint32)race_rules.rider_respawn_speed[state_mode] >= rider->motion.spatial.speed || high_bit || route_limited || final_position || urgent || force;
        if (!should_consider)
        {
            *cooldown = 0xFFFF0000;
            continue;
        }
        if ((sint32)*cooldown >= 0)
            *cooldown += delta;
        else
            *cooldown = 0;
        threshold = race_rules.rider_spawn_interval_ticks[(uint32)spawn_mode(state)];
        if (!force && (sint32)*cooldown <= (sint32)threshold && (!high_bit || (sint32)*cooldown <= (sint32)threshold >> 1) && (!route_limited || (sint32)*cooldown <= (sint32)threshold >> 1))
            continue;
        {
            RIDER_ACTOR *spawned = police_find_inactive_rider();
            if (spawned)
            {
                const ACTOR_SPATIAL *source = &rider->motion.spatial;
                sint32 offset = -((sint32)race_rules.rider_spawn_distance[state_mode] >> 1);
                uint32 linked_route = body->mode >= 3;
                if (linked_route)
                {
                    if ((sint32)(rider->motion.spatial.road_position.direction ^ (uint32)body->spatial.road_position.direction) < 0)
                        offset = (sint32)race_rules.rider_spawn_distance[state_mode] >> 1;
                    source = &body->spatial;
                }
                if (!linked_route && force)
                    place_forced(rider, spawned, state);
                else
                {
                    ROAD_POSITION source_position, destination_position;
                    source_position = source->road_position;
                    destination_position = source_position;
                    road_position_offset(source == &spawned->motion.spatial ? &destination_position : &source_position, &destination_position, offset);
                    spawned->motion.spatial.road_position = destination_position;
                }
                if (!(spawned->motion.spatial.road_position.route_key >> 16))
                    activate_rider(spawned, state);
            }
        }
        *cooldown = 0xFFFF0000;
    }
    return 0;
}

uint32 police_adjust_active_count(uint32 change)
{
    FUNCTION_MARKER(0x8009DAF8, "RASHCDG.BIN");
    uint32 active_count;
    police_riders.active_count = police_riders.active_count + (((sint32)change) > 0 ? 1 : 0xFFFFFFFF);
    active_count = police_riders.active_count;
    if (((sint32)active_count) >= ((sint32)police_riders.total_count))
        active_count = police_riders.total_count;
    police_riders.active_count = active_count;
    if (((sint32)active_count) < 0)
        active_count = 0;
    police_riders.active_count = active_count;
    return active_count;
}

static sint32 road_clearance(const ACTOR_SPATIAL *spatial);
static sint32 candidate_response_score(uint16 packed_id, const RIDER_ACTOR *rider);
static uint32 update_response(RIDER_ACTOR *rider);

static sint32 clamp_peer_axis(sint32 value);
static uint32 packed_rider_list_contains(uint32 value, uint32 packed);
static uint32 peer_can_finish(const RIDER_ACTOR *rider, const RIDER_ACTOR *peer);
static uint32 is_ahead_of_peer(const RIDER_ACTOR *rider, const RIDER_ACTOR *peer);
static uint32 rank_change_feedback(RIDER_ACTOR *primary_rider, uint32 rank);
static uint32 finish_distance_allowed(const RIDER_ACTOR *rider, const RIDER_ACTOR *peer, sint32 peer_distance, sint32 braking_distance);
static uint32 can_finish_peer(RIDER_ACTOR *rider, RIDER_ACTOR *peer);
static uint32 select_event_target(struct RIDER_ACTOR *actor_rider_owner);
static void finish_nearby_peers(RIDER_ACTOR *rider);
static uint32 front_interaction_range(sint32 speed, uint32 mode);
static uint32 rear_interaction_range(sint32 speed, uint32 mode);
static uint32 lateral_interaction_range(sint32 speed, uint32 mode);
static uint32 peer_in_interaction_range(const RIDER_ACTOR *peer, const RIDER_ACTOR *rider);
static void stop_for_finish(RIDER_ACTOR *rider);
static uint32 peer_interaction_flags(RIDER_ACTOR *rider, RIDER_ACTOR *peer);
static uint32 enqueue_peer_action(RIDER_ACTOR *rider, sint32 direction, RIDER_ACTOR *peer);
static uint32 update_traffic_events(RIDER_ACTOR *primary_rider);

static sint32 clamp_peer_axis(sint32 value)
{
    if (value < -15)
        return -15;
    if (value > 15)
        return 15;
    return value;
}

static uint32 rider_update_peer_interactions(uint32 delta)
{
    SESSION_STATE *session = cur_session;
    uint32 player_count = session->player_count;
    sint32 active_count = actor_pool_state[0].active_count;
    uint32 interaction_mask = 0;
    uint32 secondary_ahead = 0;
    uint32 index;
    FUNCTION_MARKER(0x800B8020, "RASHCDG.BIN");
    XASSERT((player_count <= 2) && ((!(active_count > 0)) || (((player_count && actor_pool_state[0].allocation.reservation) && (((uint32)active_count) <= actor_pool_state[0].capacity)) && (((uint32)active_count) <= RIDER_ACTOR_LIMIT))));

    if (player_count == 2)
    {
        const RIDER_ACTOR *primary_rider = rider_actor_roots.primary;
        const RIDER_ACTOR *secondary_rider = rider_actor_roots.secondary;
        XASSERT(primary_rider && secondary_rider);

        sint32 separation = (((sint32)((uint32)primary_rider->motion.spatial.race_progress)) >> 12) - (((sint32)((uint32)secondary_rider->motion.spatial.race_progress)) >> 12);
        uint32 flags = collision_state.split_flags;
        secondary_ahead = ((uint32)separation) >> 31;
        if (!(flags & 1) && ((separation < 0) ? ((sint32)(0 - ((uint32)separation))) : separation) >= 825)
            flags |= 0x11;
        if (((separation < 0) ? ((sint32)(0 - ((uint32)separation))) : separation) < 825 && flags & 1)
            flags = flags & 0xFFFFFFBE | 0x40;
        collision_state.split_flags = flags;
    }
    for (index = 0; index < ((uint32)((active_count > 0) ? active_count : 0)); ++index)
    {
        RIDER_ACTOR *rider = &rider_actors[index];
        uint32 other_index;
        rider->pose.visibility_rank = 0;
        if (rider_ai_tuning.rank_limits[player_count - 1] < session->race_control.rider_visibility_counts[0] && ((uint16)rider->motion.spatial.participation_flags.word) & 0x30)
        {
            for (other_index = 0; other_index < ((uint32)active_count); ++other_index)
            {
                RIDER_ACTOR *other = &rider_actors[other_index];
                if (((uint16)other->motion.spatial.participation_flags.word) & 0x30 && other->pose.visibility_level < rider->pose.visibility_level)
                    rider->pose.visibility_rank = (uint8)(rider->pose.visibility_rank + 1);
            }
        }
    }

    for (index = 0; index < ((uint32)((active_count > 0) ? active_count : 0)); ++index)
    {
        RIDER_ACTOR *rider = &rider_actors[index];
        RIDER_STATE *descriptor;
        uint32 actor_id;
        uint32 prev_rank;
        RIDER_EVENT *event;
        int process_actor = 1;
        descriptor = rider->descriptor;
        if (((uint32)rider->motion.descriptor.state.tag < player_count || (descriptor->kind_flags & 0xF) != 2) && (descriptor->finish_ticks || descriptor->rank >= 0xF8))
            continue;
        if (rider->motion.paired_rider && rider->list_node.next)
            rider = rider->motion.paired_rider;
        for (;;)
        {
            uint32 body_mode;
            uint32 strength;
            uint32 strength_limit;
            XASSERT(rider);

            descriptor = rider->descriptor;
            strength = descriptor->strength;
            strength_limit = descriptor->strength_limit;
            if (strength < strength_limit)
            {
                body_mode = rider_body_require(rider->motion.body)->mode;
                if (body_mode < 3)
                    strength += 2;
                else if (body_mode == 4)
                    strength += 4;
                if (strength > strength_limit)
                    strength = strength_limit;
                descriptor->strength = ((uint8)strength);
            }
            if (rider->list_node.next)
                break;
            rider = rider->motion.paired_rider;
        }

        actor_id = rider->motion.descriptor.state.tag;
        prev_rank = descriptor->rank;
        if (!(session_state.race_control.update_phase & 1))
        {
            descriptor->rank = ((uint8)rider_compute_race_rank(rider, 0));
            rider->speed.flags = ((uint8)(rider->speed.flags | 8));
        }
        descriptor->flags = ((uint8)(descriptor->flags & ~8));
        if (index >= 2 && collision_state.split_flags & 0xF0)
        {
            uint32 flags = collision_state.split_flags;
            uint8 *peer_bias = &descriptor->peer_bias[secondary_ahead ^ 1];
            XASSERT(!(index - 2 >= (sizeof(collision_state.split_bias_delta))));

            if (flags & 0x10)
            {
                sint32 amount = 15 - ((sint8)(*peer_bias));
                if (amount > 8)
                    amount = 8;
                collision_state.split_bias_delta[index - 2] = (uint8)amount;
                *peer_bias = (uint8)((uint8)(((uint8)(*peer_bias)) + ((uint8)amount)));
            }
            if (flags & 0x40)
                *peer_bias = (uint8)((uint8)(((uint8)(*peer_bias)) - collision_state.split_bias_delta[index - 2]));
            descriptor->peer_bias[0] = ((uint8)clamp_peer_axis((sint8)descriptor->peer_bias[0]));
            descriptor->peer_bias[1] = ((uint8)clamp_peer_axis((sint8)descriptor->peer_bias[1]));
        }
        if (!((uint16)rider->motion.spatial.participation_flags.word) || !(actor_id < player_count || (descriptor->kind_flags & 0xF) != 2 || rider->speed.flags & 0x10))
            process_actor = 0;
        if (process_actor && session->race_mode & 1 && actor_id < player_count)
        {
            finish_nearby_peers(rider);
            if (descriptor->finish_ticks)
                process_actor = 0;
        }
        if (process_actor && (rider->motion.input_flags & 0x18000000) == 0x08000000 && session_state.race_control.update_phase)
        {
            sint32 timer = descriptor->reaction_ticks + delta;
            uint32 period = descriptor->reaction_period << 16;
            sint32 steps = period ? ((timer >> 16) / descriptor->reaction_period) : 0;
            uint32 actions;
            sint32 adjustment = 0;
            uint32 bit;
            uint32 other_index;
            descriptor->reaction_ticks = timer;
            uint32 queued = rider_event_count(&rider->events);
            XASSERT(queued <= RIDER_EVENT_CAPACITY);

            event = queued ? rider_event_at(&rider->events, queued - 1) : NULL;
            if (steps)
                rider_levels_step(&descriptor->reaction_levels, steps);
            if (period < ((uint32)timer))
                descriptor->reaction_ticks = timer - period;
            actions = rank_change_feedback(rider, prev_rank) | descriptor->event_marks;
            descriptor->event_marks = ((uint8)0);
            for (bit = 0; bit < 7; ++bit)
            {
                if (actions & 1u << bit)
                    adjustment += ((sint32)(rider_ai_tuning.event_adjustments << (4 * bit))) >> 28;
            }

            if (actions & 0x20 && descriptor->behavior_levels >> 4 >= 2)
                descriptor->behavior_levels = (uint8)((uint8)(((uint8)descriptor->behavior_levels) & 0xF | ((((uint8)descriptor->behavior_levels) >> 4) - 1) << 4));
            if (actions & 0x40)
            {
                uint32 high = descriptor->behavior_levels >> 4;
                if (high >= 3)
                    high -= 2;
                else if (high >= 2)
                    --high;
                descriptor->behavior_levels = ((uint8)(descriptor->behavior_levels & 0xF | high << 4));
            }
            for (other_index = 0; other_index < ((uint32)active_count); ++other_index)
            {
                RIDER_ACTOR *other = &rider_actors[other_index];
                uint32 interactions;
                sint32 other_adjustment = 0;
                uint32 interaction;
                if (other_index == index)
                    continue;
                interactions = peer_interaction_flags(rider, other);
                for (interaction = 0; interaction < 13; ++interaction)
                {
                    if (interactions & 1u << interaction)
                    {
                        uint32 offset = 4 * (interaction / 8);
                        uint32 shift = 4 * (interaction & 7);
                        adjustment += ((sint32)(rider_ai_tuning.self_adjustments[offset / 4] << shift)) >> 28;
                        other_adjustment += ((sint32)(rider_ai_tuning.peer_adjustments[offset / 4] << shift)) >> 28;
                    }
                }

                if (other_adjustment)
                {
                    uint8 *peer_bias = &descriptor->peer_bias[(sint8)rider_state_indices[other->motion.descriptor.state.tag]];
                    *peer_bias = ((uint8)clamp_peer_axis(((sint8)(*peer_bias)) + other_adjustment));
                }
            }

            if (adjustment)
                rider_levels_adjust(&descriptor->reaction_levels, adjustment);
            if (event && ((uint32)(event->code - 10)) < 6 && packed_rider_list_contains(event->arg, rider->contact.contact_ids))
                rider_levels_adjust(&descriptor->behavior_levels, 1);
            if (actor_id >= player_count && (descriptor->kind_flags & 0xF) == 2)
            {
                update_traffic_events(rider);
                continue;
            }
            if (event && ((uint32)(event->code - 3)) < 14 && !descriptor->finish_ticks)
            {
                sint32 position = rider->motion.spatial.race_progress;
                XASSERT(rider_actor_roots.primary);

                sint32 distance = (position - ((sint32)((uint32)rider_actor_roots.primary->motion.spatial.race_progress))) >> 12;
                sint32 nearest = distance;
                if (player_count == 2)
                {
                    XASSERT(rider_actor_roots.secondary);

                    sint32 other_distance = (position - ((sint32)((uint32)rider_actor_roots.secondary->motion.spatial.race_progress))) >> 12;
                    nearest = ((distance < 0) ? ((sint32)(0 - ((uint32)distance))) : distance);
                    if (((other_distance < 0) ? ((sint32)(0 - ((uint32)other_distance))) : other_distance) < nearest)
                        nearest = ((other_distance < 0) ? ((sint32)(0 - ((uint32)other_distance))) : other_distance);
                }
                if (((uint32)(nearest + 63)) >= 75)
                {
                    if (rider->pose.visibility_rank < rider_ai_tuning.rank_limits[player_count - 1])
                        continue;
                }
                else
                {
                    if (event->code != 4 && event->arg < player_count)
                        continue;
                    if (rider->pose.visibility_rank < rider_ai_tuning.rank_limits[player_count - 1] || actor_id < player_count)
                    {
                        interaction_mask |= 1u << index;
                        continue;
                    }
                }
                descriptor->flags = ((uint8)(descriptor->flags | 8));
            }
        }
    }

    if (session->race_mode & 1 && session_state.race_control.outcome_flags & 0x1F)
    {
        for (index = 0; index < player_count; ++index)
        {
            RIDER_ACTOR *player = rider_actor_roots.players[index];
            XASSERT(player);

            if ((player->descriptor->kind_flags & 0xF) == 2 && player->motion.input_flags & 0x08000000)
                interaction_mask = 0;
        }
    }
    for (index = 0; index < ((uint32)((active_count > 0) ? active_count : 0)); ++index)
    {
        RIDER_ACTOR *rider = &rider_actors[index];
        RIDER_STATE *descriptor = rider->descriptor;
        uint32 queued = rider_event_count(&rider->events);
        XASSERT(queued <= RIDER_EVENT_CAPACITY);

        RIDER_EVENT *event = queued ? rider_event_at(&rider->events, queued - 1) : NULL;
        rider->contact.contact_ids = 0;
        descriptor->hit_sources = (uint16)0;
        descriptor->hit_targets = (uint16)0;
        descriptor->last_source = ((uint8)31);
        descriptor->last_target = ((uint8)31);
        if (event)
            event->stamp = (uint16)(event->stamp & 0xBFFF);
    }

    for (index = 0; index < ((uint32)((active_count > 0) ? active_count : 0)); ++index)
    {
        RIDER_ACTOR *rider = &rider_actors[index];
        if (interaction_mask & 1u << index)
        {
            RIDER_STATE *descriptor = rider->descriptor;
            uint32 best_peer_id = 19;
            sint32 best_bias = -15;
            uint32 bias_idx;
            for (bias_idx = 0; bias_idx < 20; ++bias_idx)
            {
                sint32 bias_value = (sint8)descriptor->peer_bias[bias_idx];
                uint32 candidate_id = rider_actor_ids[bias_idx];
                if (best_bias < bias_value && candidate_id != rider->motion.descriptor.state.tag && candidate_id != 31)
                {
                    XASSERT((actor_pool_state[0].allocation.reservation && (candidate_id < actor_pool_state[0].capacity)) && (candidate_id < RIDER_ACTOR_LIMIT));

                    if (peer_in_interaction_range(&rider_actors[candidate_id], rider))
                    {
                        best_bias = bias_value;
                        best_peer_id = candidate_id;
                    }
                }
            }

            if (best_peer_id < actor_pool_state[0].active_count)
            {
                XASSERT((actor_pool_state[0].allocation.reservation && (best_peer_id < actor_pool_state[0].capacity)) && (best_peer_id < RIDER_ACTOR_LIMIT));

                RIDER_ACTOR *other = &rider_actors[best_peer_id];
                uint32 allow = 1;
                uint32 other_id = other->motion.descriptor.state.tag;
                if (other_id < player_count)
                {
                    if ((uint32)session->race_mode != 36 && (uint32)session->race_mode != 44)
                    {
                        uint16 mask = collision_state.pending_player_interactions[other_id];
                        uint32 bit = rider->motion.descriptor.state.tag - 1;
                        mask &= (uint16) ~(1u << (bit & 31));
                        allow = !mask || !(mask & mask - 1);
                        collision_state.pending_player_interactions[other_id] &= (uint16) ~(1u << (bit & 31));
                    }
                }
                if (allow)
                    enqueue_peer_action(rider, best_bias, other);
            }
        }
    }

    for (index = 0; index < player_count; ++index)
    {
        RIDER_ACTOR *player = rider_actor_roots.players[index];
        XASSERT(player);

        uint16 pending = collision_state.pending_player_interactions[index];
        if (session->team_setting[index] == 2)
        {
            RIDER_ACTOR *paired_rider = player->motion.paired_rider;
            if (paired_rider && rider_body_require(paired_rider->motion.body)->mode < 2)
            {
                uint32 candidate_id = 0;
                if (!pending)
                {
                    if (player_count < 2)
                        continue;
                    RIDER_ACTOR *alternate = rider_actor_roots.players[index == 0];
                    XASSERT(alternate);

                    uint32 queued = rider_event_count(&alternate->events);
                    XASSERT(queued <= RIDER_EVENT_CAPACITY);

                    const RIDER_EVENT *prior = queued ? rider_event_at(&alternate->events, queued - 1) : NULL;
                    if (prior && prior->code == 16 && prior->arg == player->motion.descriptor.state.tag)
                        candidate_id = index == 0;
                    else
                        continue;
                }
                else
                {
                    candidate_id = 1;
                    while (pending && !(pending & 1u << (candidate_id - 1)))
                    {
                        ++candidate_id;
                    }
                }
                uint32 paired_queued = rider_event_count(&paired_rider->events);
                XASSERT(paired_queued <= RIDER_EVENT_CAPACITY);

                if (paired_queued && rider_event_at(&paired_rider->events, paired_queued - 1)->code == 16)
                    continue;
                while (candidate_id < 16)
                {
                    XASSERT((actor_pool_state[0].allocation.reservation && (candidate_id < actor_pool_state[0].capacity)) && (candidate_id < RIDER_ACTOR_LIMIT));

                    RIDER_ACTOR *other = &rider_actors[candidate_id];
                    sint32 separation;
                    if (other->motion.spatial.road_position.route_key == player->motion.spatial.road_position.route_key && (!(other->motion.spatial.road_position.route_key >> 16) || other->motion.spatial.route.state.segment_ref == player->motion.spatial.route.state.segment_ref))
                    {
                        separation = other->motion.spatial.route.state.lateral - ((uint32)player->motion.spatial.route.state.lateral);
                        if (((sint32)((uint32)player->motion.spatial.road_position.direction)) < 0)
                            separation = -separation;
                    }
                    else
                        separation = vector3_dot_offset(other->motion.spatial.position.values, player->motion.spatial.world_basis.values, player->motion.spatial.position.values);
                    if (separation > 0)
                    {
                        RIDER_EVENT packet = {0};
                        rider_choose_strategy(paired_rider->descriptor);
                        packet.code = (uint16)16;
                        packet.arg = ((uint16)candidate_id);
                        rider_event_enqueue(paired_rider, &packet, 2);
                        break;
                    }
                    pending &= (uint16) ~(1u << (candidate_id - 1));
                    ++candidate_id;
                    while (pending && !(pending & 1u << (candidate_id - 1)))
                    {
                        ++candidate_id;
                    }

                    if (!pending)
                        break;
                }
            }
        }
    }

    collision_state.pending_player_interactions[1] = 0;
    collision_state.pending_player_interactions[0] = 0;
    collision_state.split_flags &= 0xFFFFFF0F;
    return collision_state.split_flags;
}

uint32 rider_peer_step(uint32 delta)
{
    FUNCTION_MARKER(0x800B8018, "RASHCDG.BIN");
    (void)cur_session;
    return rider_update_peer_interactions(delta);
}

static uint32 packed_rider_list_contains(uint32 rider_tag, uint32 packed)
{
    FUNCTION_MARKER(0x800A8C48, "RASHCDG.BIN");
    while (packed)
    {
        if ((packed & 0x1F) == (rider_tag & 0xFFFF) + 1)
            return 1;
        packed >>= 5;
    }
    return 0;
}

static uint32 peer_can_finish(const RIDER_ACTOR *rider, const RIDER_ACTOR *peer)
{
    const RIDER_STATE *descriptor = peer->descriptor;
    FUNCTION_MARKER(0x8009DB58, "RASHCDG.BIN");
    if (descriptor->finish_ticks)
        return 0;
    const RIDER_BODY_STATE *body = rider->motion.body;
    XASSERT(body);

    return body->mode < 3 && descriptor->rank < 0xF7;
}

static uint32 is_ahead_of_peer(const RIDER_ACTOR *rider, const RIDER_ACTOR *peer)
{
    const RIDER_BODY_STATE *body = peer->motion.body;
    sint32 position;
    FUNCTION_MARKER(0x8009E3F0, "RASHCDG.BIN");
    XASSERT(body);

    position = (body->mode < 3 ? peer->motion.spatial.road_position.progress : body->spatial.road_position.progress);
    if (peer->motion.spatial.road_position.direction <= 0)
        return (sint32)rider->motion.spatial.road_position.progress < position;
    return position < (sint32)rider->motion.spatial.road_position.progress;
}

static uint32 rank_change_feedback(RIDER_ACTOR *primary_rider, uint32 rank)
{
    SESSION_STATE *state = cur_session;
    RIDER_STATE *descriptor;
    FUNCTION_MARKER(0x800BD2A0, "RASHCDG.BIN");
    descriptor = primary_rider->descriptor;
    if (primary_rider->motion.descriptor.state.tag >= state->player_count && (descriptor->kind_flags & 0xF) == 2 || session_state.race_control.update_phase & 1 || (uint32)descriptor->rank > actor_pool_state[0].active_count)
        return 0;
    if ((uint32)descriptor->rank >= 4 && rank < (uint32)descriptor->rank)
        return 2;
    if ((uint32)descriptor->rank < 6 && (uint32)descriptor->rank < rank)
        return 4;
    return 0;
}

static uint32 finish_distance_allowed(const RIDER_ACTOR *rider, const RIDER_ACTOR *peer, sint32 peer_distance, sint32 braking_distance)
{
    const RIDER_BODY_STATE *linked = peer->motion.body;
    XASSERT(linked);

    uint32 linked_mode = linked->mode;
    SESSION_STATE *state = cur_session;
    sint32 delta = peer_distance - braking_distance;
    sint32 magnitude = delta < 0 ? 0 - (uint32)delta : (uint32)delta;

    FUNCTION_MARKER(0x8009DBA0, "RASHCDG.BIN");
    if (linked_mode < 3 && peer->motion.spatial.speed > 585944 || ((sint32)race_rules.stationary_follow_distance[(state->difficulty + (-(state->race_mode & 1) & 3))]) < magnitude || rider->descriptor->finish_ticks)
        return 0;
    if (rider->motion.spatial.speed <= 585944 || linked_mode >= 3 && (uint32)((uint16)linked->action_selection - 72) < 2 && linked->spatial.speed >= rider->motion.spatial.speed)
        return 1;
    return 0;
}

static uint32 can_finish_peer(RIDER_ACTOR *rider, RIDER_ACTOR *peer)
{
    FUNCTION_MARKER(0x80097470, "RASHCDG.BIN");
    if (!peer || peer == rider || !(uint16)peer->motion.spatial.participation_flags.word || !peer_can_finish(rider, peer))
        return 0;
    return finish_distance_allowed(rider, peer, rider_peer_distance(&rider->motion.spatial, peer), 0) != 0;
}

static uint32 select_event_target(struct RIDER_ACTOR *actor_rider_owner)
{
    SESSION_STATE *state = cur_session;
    sint32 slot = ((sint8)rider_event_count(&actor_rider_owner->events));
    uint32 selected = slot ? rider_event_at(&actor_rider_owner->events, slot - 1)->arg : 224;
    RIDER_ACTOR *players[2];
    uint32 active[2] = {0, 0};
    sint32 score[2] = {0, 0};
    uint32 count;
    uint32 index;

    FUNCTION_MARKER(0x8009E178, "RASHCDG.BIN");
    if (selected != 224 && !(selected >> 5))
        return selected;
    if (state->race_mode & 1)
        return state->target_player;
    if (!(state->race_mode & 0x10))
    {
        RIDER_ACTOR *primary = rider_actor_roots.primary;
        XASSERT(primary && primary->descriptor);

        if (selected == primary->motion.descriptor.state.tag)
            return selected;
        if (primary->descriptor->finish_ticks)
            return selected;
        return primary->motion.descriptor.state.tag;
    }
    if (!actor_rider_owner->motion.spatial.participation_flags.parts.active_flags)
        return selected;

    count = state->player_count;
    if (count > 2)
        count = 2;
    for (index = 0; index < count; ++index)
    {
        players[index] = rider_actor_roots.players[index];
        XASSERT(players[index] && players[index]->descriptor);

        active[index] = !players[index]->descriptor->finish_ticks;
    }
    if (!active[0])
        return active[1] ? ((uint16)players[1]->motion.descriptor.state.tag) : selected;
    if (!active[1])
        return players[0]->motion.descriptor.state.tag;

    for (index = 0; index < count; ++index)
    {
        sint32 dx = (sint16)((uint16)((uint32)actor_rider_owner->motion.spatial.position.x >> 16)) - (sint16)((uint16)((uint32)players[index]->motion.spatial.position.values[0] >> 16));
        sint32 dz = (sint16)((uint16)((uint32)actor_rider_owner->motion.spatial.position.z >> 16)) - (sint16)((uint16)((uint32)players[index]->motion.spatial.position.values[2] >> 16));
        sint32 major;
        sint32 minor;
        if (dx < 0)
            dx = -dx;
        if (dz < 0)
            dz = -dz;
        major = dx >= dz ? dx : dz;
        minor = dx >= dz ? dz : dx;
        score[index] = major - (major >> 5) - (major >> 7) + ((minor + (minor >> 1)) >> 2) + ((minor + (minor >> 1)) >> 6);
        if (score[index] > 300)
            score[index] = 300;
    }
    return players[(uint32)(score[1] < score[0])]->motion.descriptor.state.tag;
}

static void finish_nearby_peers(RIDER_ACTOR *rider)
{
    const RIDER_BODY_STATE *body = rider_body_require(rider->motion.body);
    uint32 rider_index;
    sint32 remaining;

    FUNCTION_MARKER(0x80097388, "RASHCDG.BIN");
    if (body->mode >= 3)
        return;
    if (body->flags & 0x40)
        return;
    if (rider->motion.spatial.speed > 585944)
        return;
    if ((uint32)rider->descriptor->rank == 255)
        return;

    rider_index = 0;
    remaining = *actor_pools[0].last_idx;
    while (remaining >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && rider_index < actor_pool_state[0].capacity && rider_index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *peer = &rider_actors[rider_index];
        if (peer != rider && can_finish_peer(rider, peer))
            rider_finish_against_peer(rider, peer, 9);
        ++rider_index;
        --remaining;
    }
}

static uint32 front_interaction_range(sint32 speed, uint32 mode)
{
    sint32 limit = rider_kind_tuning[mode].front_range;
    sint32 front_range = (sint32)fixed_mul((sint32)fixed_mul(3276, speed), limit);

    FUNCTION_MARKER(0x800205C0, "SLUS_010.53");
    if (front_range < 0x300000)
        front_range = 0x300000;
    if (front_range > limit)
        front_range = limit;
    return front_range;
}

static uint32 rear_interaction_range(sint32 speed, uint32 mode)
{
    sint32 limit = rider_kind_tuning[mode].rear_range;
    sint32 rear_range = limit - (sint32)fixed_mul((sint32)fixed_mul(1638, speed), limit);

    FUNCTION_MARKER(0x8002064C, "SLUS_010.53");
    if (rear_range < 0x400000)
        rear_range = 0x400000;
    if (rear_range > limit)
        rear_range = limit;
    return rear_range;
}

static uint32 lateral_interaction_range(sint32 speed, uint32 mode)
{
    sint32 limit = rider_kind_tuning[mode].lateral_range;
    sint32 lateral_range = limit - (sint32)fixed_mul((sint32)fixed_mul(2293, speed), limit);

    FUNCTION_MARKER(0x800206DC, "SLUS_010.53");
    if (lateral_range < 0x190000)
        lateral_range = 0x190000;
    if (lateral_range > limit)
        lateral_range = limit;
    return lateral_range;
}

static uint32 peer_in_interaction_range(const RIDER_ACTOR *peer, const RIDER_ACTOR *rider)
{
    const RIDER_STATE *descriptor = rider->descriptor;
    uint32 mode = descriptor->kind_flags & 0xF;
    sint32 speed = rider->motion.spatial.speed;
    sint32 front = front_interaction_range(speed, mode);
    sint32 rear = -(sint32)rear_interaction_range(speed, mode);
    sint32 longitudinal;
    sint32 lateral;
    uint32 magnitude;
    FUNCTION_MARKER(0x800BEA30, "RASHCDG.BIN");
    if (rider->speed.flags & 1)
    {
        longitudinal = (rider->motion.spatial.race_progress - (uint32)peer->motion.spatial.race_progress) << 4;
        if (descriptor->flags & 0x80)
            longitudinal = -longitudinal;
    }
    else
        longitudinal = vector3_dot_offset(peer->motion.spatial.position.values, rider->motion.spatial.collision.basis.values + 6, rider->motion.spatial.collision.origin.values);
    if (longitudinal > front || longitudinal < rear)
        return 0;
    if (rider->speed.flags & 1 && peer->motion.spatial.road_position.route_key == rider->motion.spatial.road_position.route_key && (!(peer->motion.spatial.road_position.route_key >> 16) || peer->motion.spatial.route.state.segment_ref == rider->motion.spatial.route.state.segment_ref))
        lateral = peer->motion.spatial.route.state.lateral - (uint32)rider->motion.spatial.route.state.lateral;
    else
        lateral = vector3_dot_offset(peer->motion.spatial.position.values, rider->motion.spatial.world_basis.values, rider->motion.spatial.position.values);
    magnitude = lateral < 0 ? 0 - (uint32)lateral : (uint32)lateral;
    return lateral_interaction_range(speed, mode) >= magnitude;
}

static void stop_for_finish(RIDER_ACTOR *rider)
{
    RIDER_BODY_STATE *body = rider->motion.body;
    FUNCTION_MARKER(0x8009E528, "RASHCDG.BIN");
    rider->dynamics.control_lock_time = 0x20000;
    rider->motion.spatial.motion_response.state.parameter = 0;
    rider->motion.speed = 0;
    rider->motion.spatial.speed = 0;
    rider->speed.target_speed = 0;
    rider->motion.spatial.movement.z = 0;
    rider->motion.spatial.movement.y = 0;
    rider->motion.spatial.movement.x = 0;
    XASSERT(body);

    body->spatial.movement.z = 0;
    body->spatial.movement.y = 0;
    body->spatial.movement.x = 0;
    body->spatial.motion_response.state.accumulator = 0;
    body->spatial.motion_response.state.parameter = 0;
    body->spatial.speed = 0;
    body->flags &= 0xFFEFF067;
    rider->descriptor->rank = 0xFE;
    race_audio_start_player_stream();
    const sint32 *position = body->mode >= 3 ? body->spatial.position.values : rider->motion.spatial.collision.origin.values;
    uint32 identity = rider->motion.descriptor.state.tag;
    XASSERT(identity < CAMERA_COUNT);

    CAMERA *camera = &cameras[identity];
    camera->spatial.position.x = position[0];
    camera->spatial.position.y = position[1];
    camera->spatial.position.z = position[2];
    camera->flags |= 6;
    if (!(body->flags & 0x40))
    {
        rider_begin_finish(rider, 9);
        return;
    }
    RIDER_STATE *descriptor = rider->descriptor;
    descriptor->finish_ticks = cur_session->race_ticks;
    return;
}

static uint32 peer_interaction_flags(RIDER_ACTOR *rider, RIDER_ACTOR *peer)
{
    uint32 actor_slot = rider_event_count(&rider->events);
    uint32 other_slot;
    const RIDER_EVENT *actor_event;
    const RIDER_EVENT *other_event = NULL;
    uint32 actor_id;
    uint32 other_id;
    uint32 flags = 0;
    SESSION_STATE *session_addr;

    FUNCTION_MARKER(0x800BCF6C, "RASHCDG.BIN");
    XASSERT(actor_slot <= RIDER_EVENT_CAPACITY);

    if (!actor_slot)
        return 0;
    actor_event = rider_event_at(&rider->events, actor_slot - 1);
    other_slot = rider_event_count(&peer->events);
    XASSERT(other_slot <= RIDER_EVENT_CAPACITY);

    if (other_slot)
        other_event = rider_event_at(&peer->events, other_slot - 1);
    actor_id = rider->motion.descriptor.state.tag;
    other_id = peer->motion.descriptor.state.tag;

    if (packed_rider_list_contains(other_id, rider->descriptor->hit_sources))
        flags = 0x40;
    if (other_event && other_event->code == 16 && other_event->arg == actor_id && other_event->stamp & 0x4000)
    {
        flags |= 1;
        session_addr = cur_session;
        if (other_id < session_addr->player_count && !(peer->motion.input_flags & 0x08000000) && !packed_rider_list_contains(actor_id, peer->descriptor->hit_sources))
            flags &= ~1;
        if (flags & 1 && (actor_event->code != 16 || actor_event->arg != other_id))
            flags |= 2;
    }
    if (rider->descriptor->last_source == other_id)
        flags |= 0x1000;
    if (packed_rider_list_contains(other_id, rider->contact.contact_ids))
        flags |= 0x80;
    if (other_event)
    {
        if (((uint32)other_event->code == 10 || (uint32)other_event->code == 13 || (uint32)other_event->code == 14 || (uint32)other_event->code == 15) && other_event->arg == actor_id && other_event->stamp & 0x4000)
        {
            flags |= 4;
            if ((uint32)actor_event->code - 10 >= 7 || actor_event->arg != other_id)
                flags |= 8;
        }
    }
    if (packed_rider_list_contains(other_id, rider->descriptor->hit_targets))
        flags |= 0x100;
    if ((uint32)actor_event->code == 16)
    {
        if (actor_event->arg == other_id && actor_event->stamp & 0x4000)
            flags |= 0x10;
    }
    if (((uint32)actor_event->code == 10 || (uint32)actor_event->code == 13 || (uint32)actor_event->code == 14 || (uint32)actor_event->code == 15) && actor_event->arg == other_id && actor_event->stamp & 0x4000)
        flags |= 0x20;
    if (rider->descriptor->last_target == other_id)
        flags |= 0x800;
    if (other_event && !other_event->code && other_event->stamp & 0x4000)
        flags |= 0x400;
    return flags;
}

static uint32 enqueue_peer_action(RIDER_ACTOR *rider, sint32 direction, RIDER_ACTOR *peer)
{
    RIDER_STATE *descriptor = rider->descriptor;
    const RIDER_KIND_TUNING *tuning = &rider_kind_tuning[descriptor->kind_flags & 0xF];
    sint32 delta = (rider->motion.spatial.race_progress - (uint32)peer->motion.spatial.race_progress) << 4;
    uint32 group;
    uint32 queued = rider_event_count(&rider->events);
    XASSERT(queued <= RIDER_EVENT_CAPACITY);

    RIDER_EVENT *event = queued ? rider_event_at(&rider->events, queued - 1) : NULL;
    uint16 type;
    RIDER_EVENT packet = {0};

    FUNCTION_MARKER(0x800B8FB0, "RASHCDG.BIN");
    direction = (sint8)direction;
    group = direction >= tuning->relation_thresholds[0];
    group += direction >= tuning->relation_thresholds[1];
    if ((descriptor->reaction_levels & 0xF) >= tuning->reaction_gate)
        group |= 4;

    switch (group)
    {
        case 0:
        case 4:
        {
            uint32 magnitude = delta < 0 ? 0 - (uint32)delta : (uint32)delta;
            if (rider_peer_action_allowed(rider, peer, delta) && magnitude < rider_ai_tuning.interaction[8])
                type = 9;
            else
            {
                if (!rider_peer_lateral_allowed(rider, peer, delta))
                    return 0;
                type = 8;
            }
            break;
        }
        case 1:
        case 2:
        case 5:
            if (!rider_peer_action_allowed(rider, peer, delta))
                return 0;
            type = 16;
            rider_choose_strategy(descriptor);
            break;
        case 6:
        {
            uint32 index;
            uint8 sel_action;
            if (!rider_peer_action_allowed(rider, peer, delta))
                return 0;
            if (peer->motion.descriptor.state.tag < cur_session->player_count)
                rider_play_voice(rider, 0);
            type = 16;
            if (descriptor->inventory.inventory_mask & 0x1FF)
            {
                sel_action = 0x8F;
                descriptor->action = sel_action;
                for (index = 0; index < 8; ++index)
                {
                    uint8 candidate_action = descriptor->strategy_weights[index];
                    if (sel_action < candidate_action)
                    {
                        sel_action = candidate_action;
                        descriptor->action = candidate_action;
                    }
                }
                rider_choose_item(descriptor);
            }
            else
            {
                descriptor->inventory.selected_item = (uint8)9;
                descriptor->inventory.selected_amount = (uint8)0;
                descriptor->action = (uint8)38;
            }
            break;
        }
        default:
            return 0;
    }

    if (event && event->arg == peer->motion.descriptor.state.tag)
    {
        if (event->code == 6)
            return 0;
        if (event->code == 16 && type != 16)
        {
            RIDER_BODY_STATE *linked = rider->motion.body;
            XASSERT(linked);

            if (animation_action_kind(((uint16)linked->action_selection)) == 3)
            {
                uint32 variant = linked->action.group_idx;
                uint32 replacement;
                {
                    FIGHT_GROUP_HEADER header;
                    uint32 field_offset = FIGHT_RECORD_BYTES * variant + (uint32)offsetof(FIGHT_GROUP_HEADER, default_clip);
                    XASSERT(fight_data.file && field_offset <= fight_data.file_bytes && sizeof(header.default_clip) <= fight_data.file_bytes - field_offset);

                    memcpy(&header.default_clip, fight_data.file + field_offset, sizeof(header.default_clip));
                    replacement = header.default_clip;
                }
                actor_play_action(replacement, &linked->model, 2);
            }
        }
        event->code = type;
        return 1;
    }
    packet.code = type;
    packet.arg = peer->motion.descriptor.state.tag;
    return rider_event_enqueue(rider, &packet, 2);
}

static uint32 update_traffic_events(RIDER_ACTOR *primary_rider)
{
    RIDER_BODY_STATE *traffic_body;
    RIDER_STATE *descriptor;
    uint32 selected;
    RIDER_ACTOR *peer;
    SESSION_STATE *state;
    uint32 index;
    sint32 longitudinal;
    sint32 ratio;
    RIDER_EVENT packet = {0};
    FUNCTION_MARKER(0x8009DC90, "RASHCDG.BIN");
    uint32 queued = rider_event_count(&primary_rider->events);
    XASSERT(queued <= RIDER_EVENT_CAPACITY);

    if (!queued)
    {
        packet.code = (uint16)4;
        packet.arg = (uint16)224;
        rider_event_enqueue(primary_rider, &packet, 1);
    }
    traffic_body = primary_rider->motion.body;
    rider_body_require(traffic_body);
    if (traffic_body->mode >= 3 || traffic_body->flags & 0x40)
        return 0;
    state = cur_session;
    if (state->race_mode == 44 && state->mission_phase >= 4)
        return 0;
    for (index = 0; index < state->player_count; ++index)
    {
        XASSERT(index < sizeof(rider_actor_roots.players) / sizeof(rider_actor_roots.players[0]));

        RIDER_ACTOR *player = rider_actor_roots.players[index];
        XASSERT(player);

        if (player->descriptor->rank == 0xFE)
            player->dynamics.control_lock_time = 0x20000;
    }

    descriptor = primary_rider->descriptor;
    police_mark_packed_targets(descriptor->hit_sources);
    selected = select_event_target(primary_rider) & 0xFFFF;
    if (selected == 224 || selected >> 5)
        return 0;
    XASSERT(actor_pool_state[0].allocation.reservation && selected < actor_pool_state[0].capacity && selected < RIDER_ACTOR_LIMIT);

    peer = &rider_actors[selected];
    if (peer == primary_rider)
        return 0;
    longitudinal = rider_peer_distance(&primary_rider->motion.spatial, peer);
    if (!peer_can_finish(primary_rider, peer))
        return 0;
    {
        sint32 numerator = (sint32)fixed_mul(primary_rider->motion.spatial.speed, primary_rider->motion.spatial.speed);
        sint32 denominator = primary_rider->controls.brake_limit * 2;
        sint32 quotient;
        if (!denominator)
            ratio = 0;
        else
        {
            quotient = fixed_unsigned_ratio(((numerator < 0) ? (0 - ((uint32)numerator)) : ((uint32)numerator)), ((denominator < 0) ? (0 - ((uint32)denominator)) : ((uint32)denominator)));
            ratio = (numerator < 0 != denominator < 0) ? (-quotient) : quotient;
        }
    }
    if (finish_distance_allowed(primary_rider, peer, longitudinal, ratio))
    {
        rider_events_clear(&primary_rider->events);
        memset(&packet, 0, sizeof(packet));
        packet.code = (uint16)2;
        packet.arg = (uint16)224;
        rider_event_enqueue(primary_rider, &packet, 1);
        descriptor->finish_ticks = state->race_ticks;
        return 1;
    }
    {
        RIDER_BODY_STATE *other_body = peer->motion.body;
        rider_body_require(other_body);
        uint32 other_mode = other_body->mode;
        sint32 ordering = is_ahead_of_peer(primary_rider, peer);
        uint32 other_ready = other_mode >= 3 || peer->motion.spatial.speed <= 585944;
        uint32 same_road = peer->motion.spatial.road_position.route_key == primary_rider->motion.spatial.road_position.route_key;
        uint32 within = ((sint32)race_rules.stationary_follow_distance[(state->difficulty + (-(state->race_mode & 1) & 3))]) >= longitudinal;
        queued = rider_event_count(&primary_rider->events);
        XASSERT(queued <= RIDER_EVENT_CAPACITY);

        const RIDER_EVENT *last = queued ? rider_event_at(&primary_rider->events, queued - 1) : NULL;
        uint32 previous;
        if (last)
            previous = last->code;
        uint16 event_type = 0;
        if (ordering)
            longitudinal = -longitudinal;
        if (last && previous == 2)
        {
            if (traffic_body->mode < 3 && within && primary_rider->motion.spatial.speed <= 585944 && peer->descriptor->rank != 0xFE && other_ready)
            {
                stop_for_finish(peer);
                return 0;
            }
            if (within)
                return 0;
            rider_events_clear(&primary_rider->events);
            descriptor->finish_ticks = 0;
            selected = 224;
            event_type = 4;
        }
        else if (last && previous == 4)
        {
            if (other_ready || !same_road)
            {
                if (!rider_peer_finish_target_allowed(primary_rider, peer, longitudinal))
                    event_type = 17;
            }
            else if (rider_peer_follow_allowed(primary_rider, peer, longitudinal))
                event_type = 6;
            else if (rider_peer_action_allowed(primary_rider, peer, longitudinal))
            {
                event_type = 16;
                rider_choose_strategy(descriptor);
            }
        }
        if (event_type)
        {
            memset(&packet, 0, sizeof(packet));
            packet.code = event_type;
            packet.arg = ((uint16)selected);
            rider_event_enqueue(primary_rider, &packet, 1);
        }
    }
    return 0;
}

uint32 rider_peer_distance(const ACTOR_SPATIAL *subject, const RIDER_ACTOR *peer)
{
    sint32 x;
    sint32 z;
    sint32 high;
    sint32 low;
    FUNCTION_MARKER(0x8009E444, "RASHCDG.BIN");
    if (!subject || !peer)
        return 0;
    const ACTOR_SPATIAL *reference = &peer->motion.spatial;
    {
        const RIDER_BODY_STATE *state = peer->motion.body;
        XASSERT(state);

        if (state->mode == 3 || state->mode == 4)
            reference = &state->spatial;
    }
    x = ((sint16)(uint16)((uint32)subject->position.x >> 16)) - (reference->position.x >> 16);
    z = ((sint16)(uint16)((uint32)subject->position.z >> 16)) - (reference->position.z >> 16);
    x = x < 0 ? -x : x;
    z = z < 0 ? -z : z;
    high = x >= z ? x : z;
    low = x >= z ? z : x;
    sint32 distance_q16 = (uint32)(high - (high >> 5) - (high >> 7) + ((low + (low >> 1)) >> 2) + ((low + (low >> 1)) >> 6)) << 16;
    return distance_q16 < 0 ? (0 - ((uint32)distance_q16)) : (uint32)distance_q16;
}

static sint32 road_clearance(const ACTOR_SPATIAL *spatial)
{
    XASSERT(spatial != NULL);
    XASSERT(spatial);

    if (!spatial->surface_contact.state.first_surface_ref || (uint16)(spatial->road_position.route_key >> 16))
        return 0x39999;
    return spatial->surface_contact.state.surface_parameter * ((sint16)spatial->surface_contact.state.sides[spatial->route.state.lateral < 0 ? 0 : 1].material_word);
}

uint32 rider_peer_clearance_allowed(const RIDER_ACTOR *rider, const RIDER_ACTOR *peer, sint32 longitudinal_delta)
{
    sint32 clearance;
    SESSION_STATE *state;
    FUNCTION_MARKER(0x800BB448, "RASHCDG.BIN");
    XASSERT(peer != NULL);
    XASSERT(peer);

    if (!(sint16)peer->motion.spatial.participation_flags.word)
        return 0;
    XASSERT(peer->motion.body != NULL);
    XASSERT(peer->motion.body);

    if (peer->motion.body->mode != 1)
        return 0;
    sint32 peer_lateral = peer->motion.spatial.route.state.lateral;
    clearance = (sint32)(peer_lateral < 0 ? (0 - ((uint32)peer_lateral)) : (uint32)peer_lateral) - road_clearance(&peer->motion.spatial);
    XASSERT(rider != NULL);
    XASSERT(rider);

    if (longitudinal_delta < 6 * ((sint32)rider->motion.spatial.collision.half_length) || ((sint32)rider_ai_tuning.interaction[3]) < longitudinal_delta || ((sint32)rider_ai_tuning.interaction[0]) < clearance)
        return 0;
    state = cur_session;
    if (rider->motion.descriptor.state.tag >= state->player_count && (rider->descriptor->kind_flags & 15) == 2)
        return 1;
    return peer->motion.spatial.speed >= (sint32)(race_rules.rider_speed_scale_q7[state->difficulty] * rider->physics->max_speed) / 128;
}

uint32 rider_peer_follow_allowed(const RIDER_ACTOR *rider, const RIDER_ACTOR *peer, sint32 longitudinal_delta)
{
    sint32 clearance;
    FUNCTION_MARKER(0x800BB8FC, "RASHCDG.BIN");
    XASSERT(peer != NULL);
    XASSERT(peer);

    if (!(sint16)peer->motion.spatial.participation_flags.word)
        return 0;
    XASSERT(peer->motion.body != NULL);
    XASSERT(peer->motion.body);

    if (peer->motion.body->mode != 1)
        return 0;
    sint32 peer_lateral = peer->motion.spatial.route.state.lateral;
    clearance = (sint32)(peer_lateral < 0 ? (0 - ((uint32)peer_lateral)) : (uint32)peer_lateral) - road_clearance(&peer->motion.spatial);
    if (longitudinal_delta < ((sint32)rider_ai_tuning.interaction[1]) || ((sint32)rider_ai_tuning.interaction[3]) < longitudinal_delta || ((sint32)rider_ai_tuning.interaction[0]) < clearance)
        return 0;
    XASSERT(rider != NULL);
    XASSERT(rider);

    if (((sint32)rider->physics->max_speed) >= peer->motion.spatial.speed)
        return 1;
    return peer->motion.descriptor.state.tag < cur_session->player_count;
}

uint32 rider_peer_speed_gap_allowed(const RIDER_ACTOR *rider, const RIDER_ACTOR *peer, sint32 longitudinal_delta)
{
    FUNCTION_MARKER(0x800BBBB8, "RASHCDG.BIN");
    XASSERT(peer != NULL);
    XASSERT(peer);

    if (!(sint16)peer->motion.spatial.participation_flags.word)
        return 0;
    XASSERT(peer->motion.body != NULL);
    XASSERT(peer->motion.body);

    if (peer->motion.body->mode != 1)
        return 0;
    XASSERT(rider != NULL);
    XASSERT(rider);

    if (longitudinal_delta < -((sint32)rider_ai_tuning.interaction[4]) || 2 * (rider->motion.spatial.speed - peer->motion.spatial.speed) < longitudinal_delta)
        return 0;
    return 1;
}

uint32 rider_peer_lateral_allowed(const RIDER_ACTOR *rider, const RIDER_ACTOR *peer, sint32 longitudinal_delta)
{
    const RIDER_ACTOR *linked;
    uint32 distance;
    FUNCTION_MARKER(0x800BBD44, "RASHCDG.BIN");
    XASSERT(peer != NULL);
    XASSERT(peer);

    if (!(sint16)peer->motion.spatial.participation_flags.word)
        return 0;
    XASSERT(peer->motion.body != NULL);
    XASSERT(peer->motion.body);

    if (peer->motion.body->mode != 1 || (longitudinal_delta < 0 ? (0 - ((uint32)longitudinal_delta)) : (uint32)longitudinal_delta) >= (uint32)((sint32)rider_ai_tuning.interaction[6]))
        return 0;
    XASSERT(rider != NULL);
    XASSERT(rider);

    sint32 peer_lateral_delta = peer->motion.spatial.route.state.lateral - rider->motion.spatial.route.state.lateral;
    distance = peer_lateral_delta < 0 ? (0 - ((uint32)peer_lateral_delta)) : (uint32)peer_lateral_delta;
    linked = peer->motion.paired_rider;
    if (linked)
    {
        sint32 paired_lateral_delta = linked->motion.spatial.route.state.lateral - rider->motion.spatial.route.state.lateral;
        uint32 linked_distance = paired_lateral_delta < 0 ? (0 - ((uint32)paired_lateral_delta)) : (uint32)paired_lateral_delta;
        if (distance < linked_distance)
            linked_distance = distance;
        distance = linked_distance;
    }
    return distance < (uint32)((sint32)rider_ai_tuning.interaction[7]);
}

uint32 rider_peer_response_shift(RIDER_ACTOR *rider, uint16 other_id, sint32 delta)
{
    SESSION_STATE *state = cur_session;
    uint32 actor_id = rider->motion.descriptor.state.tag;
    RIDER_ACTOR *other = NULL;
    uint32 players = state->player_count;
    FUNCTION_MARKER(0x800BC618, "RASHCDG.BIN");
    if (actor_id < players && collision_state.pending_player_interactions[actor_id])
    {
        uint32 mask = collision_state.pending_player_interactions[actor_id] & 0xFFFFu - (1u << (other_id - 1 & 31));
        if (mask && !(mask & mask - 1))
        {
            uint32 bit = 0;
            uint32 idx;
            while (!(mask >> bit & 1))
            {
                ++bit;
            }
            idx = bit + 1;
            XASSERT(actor_pool_state[0].allocation.reservation && idx < actor_pool_state[0].capacity && idx < RIDER_ACTOR_LIMIT);

            other = &rider_actors[idx];
        }
    }
    else
    {
        uint32 queued = rider_event_count(&rider->events);
        XASSERT(queued <= RIDER_EVENT_CAPACITY);

        const RIDER_EVENT *record = queued ? rider_event_at(&rider->events, queued - 1) : NULL;
        uint32 type, id;
        if (record)
        {
            type = record->code;
            id = record->arg;
        }
        if (record && (type == 6 || type == 7 || type >= 14 && type < 18) && id != other_id)
        {
            XASSERT(actor_pool_state[0].allocation.reservation && id < actor_pool_state[0].capacity && id < RIDER_ACTOR_LIMIT);

            other = &rider_actors[id];
        }
    }
    if (!other)
        return 0;
    sint32 longitudinal_delta = (rider->motion.spatial.race_progress - (uint32)other->motion.spatial.race_progress) << 4;
    if ((sint32)(longitudinal_delta < 0 ? (0 - ((uint32)longitudinal_delta)) : (uint32)longitudinal_delta) > 0x7FFFF)
        return 0;
    {
        return ((((other->motion.spatial.road_position.direction ^ rider->motion.spatial.road_position.direction) >= 0 ? other->motion.spatial.route.state.lateral - rider->motion.spatial.route.state.lateral : other->motion.spatial.route.state.lateral + rider->motion.spatial.route.state.lateral) ^ delta) >> 31) + 1;
    }
}

uint32 rider_peer_finish_target_allowed(const RIDER_ACTOR *rider, const RIDER_ACTOR *peer, sint32 longitudinal_delta)
{
    sint32 magnitude;
    FUNCTION_MARKER(0x800BC120, "RASHCDG.BIN");
    if (!(sint16)peer->motion.spatial.participation_flags.word)
        return 0;
    const RIDER_BODY_STATE *body = peer->motion.body;
    XASSERT(body);

    if (body->mode < 3 && peer->motion.spatial.speed > 585944)
        return 0;
    magnitude = longitudinal_delta < 0 ? (0 - ((uint32)longitudinal_delta)) : (uint32)longitudinal_delta;
    if (((sint32)(rider_ai_tuning.interaction[3] << 1)) < magnitude)
        return 0;
    if (rider->motion.spatial.speed > 585944)
        return 1;
    return ((sint32)race_rules.stationary_follow_distance[(cur_session->difficulty + (-(cur_session->race_mode & 1) & 3u))]) >= magnitude;
}

uint32 rider_peer_action_allowed(const RIDER_ACTOR *rider, const RIDER_ACTOR *other, sint32 longitudinal_delta)
{
    SESSION_STATE *state = cur_session;
    XASSERT(other != NULL);
    XASSERT(other);

    uint32 other_id = other->motion.descriptor.state.tag;
    uint32 players = state->player_count;
    sint32 lateral_separation;
    sint32 limit;
    FUNCTION_MARKER(0x800BC1EC, "RASHCDG.BIN");
    if (!(sint16)other->motion.spatial.participation_flags.word)
        return 0;
    XASSERT(other->motion.body != NULL);
    XASSERT(other->motion.body);

    if (other->motion.body->mode >= 2 || other_id >= players && other->motion.body->mode != 1)
        return 0;
    if (state->mission_phase == 3 && other_id < players)
        return 1;
    limit = rider_ai_tuning.interaction[13];
    if (other_id < players)
        limit = (uint32)limit << 2;
    XASSERT(rider != NULL);
    XASSERT(rider);

    if (other->motion.spatial.road_position.route_key == rider->motion.spatial.road_position.route_key && (!(other->motion.spatial.road_position.route_key >> 16) || other->motion.spatial.route.state.segment_ref == rider->motion.spatial.route.state.segment_ref))
    {
        lateral_separation = other->motion.spatial.route.state.lateral - ((uint32)rider->motion.spatial.route.state.lateral);
        if (((sint32)((uint32)rider->motion.spatial.road_position.direction)) < 0)
            lateral_separation = 0u - lateral_separation;
    }
    else
        lateral_separation = vector3_dot_offset(other->motion.spatial.position.values, rider->motion.spatial.world_basis.values, rider->motion.spatial.position.values);
    if (other->motion.paired_rider && lateral_separation < 0)
        lateral_separation = lateral_separation + other->motion.spatial.collision.half_width + other->motion.paired_rider->motion.spatial.collision.half_width;
    if (((sint32)(lateral_separation < 0 ? (0 - ((uint32)lateral_separation)) : (uint32)lateral_separation)) > limit)
        return 0;
    limit = rider_ai_tuning.interaction[12];
    if (other_id < players)
        limit = (uint32)limit << 2;
    if (((sint32)(longitudinal_delta < 0 ? (0 - ((uint32)longitudinal_delta)) : (uint32)longitudinal_delta)) > limit)
        return 0;
    if (rider->motion.input_flags & 0x08000000)
    {
        sint32 product = rider_kind_tuning[(uint32)(rider->descriptor->kind_flags & 15)].min_target_speed_scale * rider->physics->max_speed;
        if (other->motion.spatial.speed < (product < 0 ? (product + 127) >> 7 : product >> 7))
            return 0;
    }
    if (!(rider->motion.input_flags & 0x08000000) || ((uint16)(other->motion.spatial.road_position.route_key >> 16)) == 1)
        return 1;
    sint32 peer_lateral = other->motion.spatial.route.state.lateral;
    return ((sint32)rider_ai_tuning.interaction[0]) >= ((sint32)((peer_lateral < 0 ? (0 - ((uint32)peer_lateral)) : (uint32)peer_lateral) - road_clearance(&other->motion.spatial)));
}

void rider_apply_peer_contact(RIDER_ACTOR *rider, RIDER_ACTOR *other, sint32 delta)
{
    RIDER_ACTOR *linked;
    const ROAD_PIECE *piece;
    sint32 normal_x_term;
    sint32 normal_z_term;
    FUNCTION_MARKER(0x800BC4FC, "RASHCDG.BIN");
    if (other->motion.descriptor.state.tag >> 5 == 0)
    {
        linked = other->motion.paired_rider;
        if (linked && other->motion.spatial.road_position.direction >= 0 != delta < 0)
        {
            uint32 radius = other->motion.spatial.collision.half_width + linked->motion.spatial.collision.half_width;
            delta = other->motion.spatial.road_position.direction < 0 ? ((sint32)(delta - radius)) : ((sint32)(delta + radius));
        }
    }
    piece = other->motion.spatial.route.state.piece_ref;
    XASSERT(piece != NULL);
    XASSERT(piece);

    normal_x_term = piece->normal[0] * rider->contact.target_dir.x;
    normal_z_term = piece->normal[2] * rider->contact.target_dir.z;
    delta = delta + (uint32)other->motion.spatial.route.state.lateral - ((uint32)((sint16)rider->contact.side_speed) << 5);
    normal_x_term = (sint32)((uint32)normal_x_term << 4) >> 16;
    normal_z_term = (sint32)((uint32)normal_z_term << 4) >> 16;
    if (normal_x_term + normal_z_term < 0)
        delta = 0u - delta;
    rider_apply_contact_blend(rider, NULL, &rider->contact.target_dir, &delta, 1);
}

static sint32 candidate_response_score(uint16 packed_id, const RIDER_ACTOR *rider)
{
    uint32 group = packed_id >> 5;
    uint32 slot = packed_id & 31;
    const ACTOR_SPATIAL *other_spatial = NULL;
    const ACTOR_DESCRIPTOR *other_descriptor = NULL;
    const RIDER_ACTOR *other_rider = NULL;
    uint32 weight_idx;
    uint32 response_weight;
    sint32 lateral_offset;
    sint32 forward_offset;
    sint32 relative_speed;
    FUNCTION_MARKER(0x800BEBA4, "RASHCDG.BIN");
    static const uint8 response_weights[ACTOR_POOL_COUNT] = {16, 72, 72, 6, 144, 240, 2};
    XASSERT(group == 0 || group == 3 || group == 6);

    if (group == 6)
    {
        XASSERT(actor_pool_state[6].allocation.reservation && slot < actor_pool_state[6].capacity && slot < COMPACT_ACTOR_LIMIT);

        const COMPACT_ACTOR *target = &compact_actors[slot];
        other_spatial = &target->spatial;
        other_descriptor = &target->descriptor;
        weight_idx = other_descriptor->state.geometry_kind == 1 ? 4 : 6;
    }
    else
    {
        if (group == 0)
        {
            XASSERT(actor_pool_state[0].allocation.reservation && slot < actor_pool_state[0].capacity && slot < RIDER_ACTOR_LIMIT);

            other_rider = &rider_actors[slot];
            other_spatial = &other_rider->motion.spatial;
            other_descriptor = &other_rider->motion.descriptor;
        }
        else
        {
            XASSERT(slot < PASSING_ACTOR_LIMIT);

            const PASSING_ACTOR_STATE *target = &passing_actor_states[slot];
            other_spatial = &target->spatial;
            other_descriptor = &target->descriptor;
        }
        weight_idx = other_descriptor->state.tag >> 5;
    }
    XASSERT(weight_idx < ACTOR_POOL_COUNT);

    response_weight = response_weights[weight_idx];
    XASSERT(rider != NULL);
    XASSERT(rider);

    if (rider->speed.flags & 1)
    {
        if (other_spatial->road_position.route_key == rider->motion.spatial.road_position.route_key && (!(other_spatial->road_position.route_key >> 16) || other_spatial->route.state.segment_ref == rider->motion.spatial.route.state.segment_ref))
            lateral_offset = other_spatial->route.state.lateral - ((uint32)rider->motion.spatial.route.state.lateral);
        else
            lateral_offset = vector3_dot_offset((&other_spatial->position.values[0]), rider->motion.spatial.world_basis.values, rider->motion.spatial.position.values);
    }
    else
    {
        lateral_offset = ((sint32)((((sint64)(rider->motion.spatial.collision.basis.values[0] * 16)) * (other_spatial->position.x - rider->motion.spatial.collision.origin.x)) >> 16));
        lateral_offset += ((uint32)((sint32)((((sint64)(rider->motion.spatial.collision.basis.values[1] * 16)) * (other_spatial->position.y - rider->motion.spatial.collision.origin.y)) >> 16)));
        lateral_offset += ((uint32)((sint32)((((sint64)(rider->motion.spatial.collision.basis.values[2] * 16)) * (other_spatial->position.z - rider->motion.spatial.collision.origin.z)) >> 16)));
    }
    if (((uint32)((sint32)(lateral_offset < 0 ? (0 - ((uint32)lateral_offset)) : (uint32)lateral_offset))) > 0x20000)
        return 0x7FFF0000;
    if (rider->speed.flags & 1 && ((sint32)((uint32)rider->motion.spatial.race_progress)) > 0x3C000)
    {
        forward_offset = (rider->motion.spatial.race_progress - ((uint32)other_spatial->race_progress)) << 4;
    }
    else
    {
        forward_offset = ((sint32)((((sint64)(rider->motion.spatial.collision.basis.values[6] * 16)) * (other_spatial->position.x - rider->motion.spatial.collision.origin.x)) >> 16));
        forward_offset += ((uint32)((sint32)((((sint64)(rider->motion.spatial.collision.basis.values[7] * 16)) * (other_spatial->position.y - rider->motion.spatial.collision.origin.y)) >> 16)));
        forward_offset += ((uint32)((sint32)((((sint64)(rider->motion.spatial.collision.basis.values[8] * 16)) * (other_spatial->position.z - rider->motion.spatial.collision.origin.z)) >> 16)));
    }
    if (forward_offset < -((sint32)other_spatial->collision.half_length))
        return 0x7FFF0000;
    relative_speed = rider->motion.spatial.speed;
    if (other_descriptor->state.tag >> 5 < 4)
    {
        sint32 alignment_q12 = (sint16)((other_spatial->world_basis.values[6] * rider->motion.spatial.collision.basis.values[6]) >> 12);
        alignment_q12 += (sint16)((other_spatial->world_basis.values[7] * rider->motion.spatial.collision.basis.values[7]) >> 12);
        alignment_q12 += (sint16)((other_spatial->world_basis.values[8] * rider->motion.spatial.collision.basis.values[8]) >> 12);
        sint32 alignment_q16 = alignment_q12 * 16;
        if ((alignment_q16 < 0 ? -alignment_q16 : alignment_q16) >= 0x4000)
        {
            if (alignment_q12 < 0)
                relative_speed = rider->motion.spatial.speed + (uint32)other_spatial->speed;
            else
                relative_speed = rider->motion.spatial.speed - (uint32)other_spatial->speed;
        }
    }
    if (relative_speed < 524 || forward_offset > 0xBF0000)
        return 0x7FFF0000;
    {
        sint32 closing_time = (forward_offset <= 0) ? (-((sint32)fixed_unsigned_ratio((uint32)-forward_offset, relative_speed))) : ((sint32)fixed_unsigned_ratio(forward_offset, relative_speed));
        uint32 score_scale = response_weight << 12;
        uint32 lateral_distance;
        {
            if (other_spatial->road_position.route_key == rider->motion.spatial.road_position.route_key && (!(other_spatial->road_position.route_key >> 16) || other_spatial->route.state.segment_ref == rider->motion.spatial.route.state.segment_ref))
                lateral_offset = other_spatial->route.state.lateral - ((uint32)rider->motion.spatial.route.state.lateral);
            else
                lateral_offset = vector3_dot_offset((&other_spatial->position.values[0]), rider->motion.spatial.world_basis.values, rider->motion.spatial.position.values);
        }
        lateral_distance = (lateral_offset < 0 ? (0 - ((uint32)lateral_offset)) : (uint32)lateral_offset);
        if (lateral_distance > 87162)
        {
            sint32 lateral_weight = 9 * ((uint32)((((uint64)lateral_distance) * lateral_distance) >> 16));
            score_scale = (uint32)((((uint64)score_scale) * ((uint32)((lateral_weight < 0) ? ((lateral_weight + 15) >> 4) : (lateral_weight >> 4)))) >> 16);
        }
        if (!(other_descriptor->state.tag >> 5))
        {
            XASSERT(other_rider && other_rider->motion.body);

            if (other_rider->motion.body->flags & 0x8000)
                return 0x7FFF0000;
        }
        return (sint32)fixed_mul(score_scale, closing_time);
    }
}

static uint32 update_response(RIDER_ACTOR *rider)
{
    sint32 lane_offset_delta;

    uint16 candidates[16];
    uint32 candidate_count;
    RIDER_EVENT event = {0};
    sint32 impulse_magnitude;
    VEC3 target_position;
    uint32 flags = 0;
    uint32 created = 0;
    uint32 packed = 224;
    uint32 group = 7;
    ACTOR_SPATIAL *other_spatial = NULL;
    ACTOR_DESCRIPTOR *other_descriptor = NULL;
    RIDER_ACTOR *other_rider = NULL;
    PASSING_ACTOR_STATE *other_passing = NULL;
    RIDER_EVENT *contact;
    uint32 queued;
    sint32 query_radius;
    sint32 best_score;
    sint32 relative_speed;
    sint32 forward_gap;
    sint32 left;
    sint32 right;
    sint32 obstacle_half_width;
    sint32 steer_clearance;
    uint32 index;
    FUNCTION_MARKER(0x800BD4D4, "RASHCDG.BIN");
    if (!rider)
        return 0;
    if (rider->motion.spatial.speed < 131)
    {
        queued = rider_event_count(&rider->events);
        XASSERT(queued <= RIDER_EVENT_CAPACITY);

        contact = queued ? rider_event_at(&rider->events, queued - 1) : NULL;
        if (contact && contact->code == 3)
            rider_pop_event(rider);
        return 0;
    }
    query_radius = 2 * ((uint32)rider->motion.spatial.speed + 0x141DDD);
    candidate_count = 16;
    collision_query_neighbors(candidates, &candidate_count, rider->motion.spatial.position.values, query_radius, 73, rider->motion.descriptor.state.tag);
    best_score = query_radius;
    if (candidate_count)
    {
        uint8 actor_flags = rider->speed.flags & 0xFE;
        rider->speed.flags = actor_flags;
        if (!(rider->motion.spatial.surface_contact.state.flags & 1))
        {
            const ROAD_PIECE *alignment_piece = rider->motion.spatial.route.state.piece_ref;
            XASSERT(alignment_piece != NULL);
            XASSERT(alignment_piece);

            sint32 alignment = vector3_dot((rider->motion.spatial.collision.basis.values + 6), alignment_piece->tangent);
            if (((uint32)((sint32)(alignment < 0 ? (0 - ((uint32)alignment)) : (uint32)alignment))) > 53739)
                rider->speed.flags = (uint8)(actor_flags | 1);
        }
    }
    for (index = 0; index < candidate_count; ++index)
    {
        uint16 candidate = candidates[index];
        sint32 score = candidate_response_score(candidate, rider);
        if (score < best_score)
        {
            best_score = score;
            packed = candidate;
            group = candidate >> 5;
        }
    }

    queued = rider_event_count(&rider->events);
    XASSERT(queued <= RIDER_EVENT_CAPACITY);

    contact = queued ? rider_event_at(&rider->events, queued - 1) : NULL;
    if (packed == 224)
    {
        if (!contact || contact->code != 3)
            return 0;
        if (rider->speed.flags & 1)
        {
            if (contact->arg >> 5 == 3)
            {
                uint32 previous_slot = contact->arg & 31;
                XASSERT(previous_slot < PASSING_ACTOR_LIMIT);

                PASSING_ACTOR_STATE *previous_actor = &passing_actor_states[previous_slot];
                flags = (uint32)(previous_actor->spatial.participation_flags.parts.active_flags != 0 && ((sint32)(((uint32)previous_actor->spatial.race_progress) - (((sint32)previous_actor->spatial.collision.half_length) >> 4))) < ((sint32)((uint32)rider->motion.spatial.race_progress))) << 5;
            }
        }
        if (!(flags & 0x20))
        {
            rider_pop_event(rider);
            return 0;
        }
        packed = contact->arg;
        group = packed >> 5;
    }
    else if (contact && contact->arg == packed && contact->code >= 5)
    {
        return 0;
    }
    uint32 selected_slot = packed & 31;
    switch (group)
    {
        case 0:
            XASSERT(actor_pool_state[0].allocation.reservation && selected_slot < actor_pool_state[0].capacity && selected_slot < RIDER_ACTOR_LIMIT);

            other_rider = &rider_actors[selected_slot];
            other_spatial = &other_rider->motion.spatial;
            other_descriptor = &other_rider->motion.descriptor;
            XASSERT(other_spatial != NULL && other_descriptor != NULL);
            XASSERT(!(!other_spatial || !other_descriptor));

            sint32 rider_alignment = vector3_dot((other_spatial->collision.basis.values + 6), (rider->motion.spatial.collision.basis.values + 6));
            if (((uint32)((sint32)(rider_alignment < 0 ? (0 - ((uint32)rider_alignment)) : (uint32)rider_alignment))) >= 0x4000)
                relative_speed = (rider_alignment >= 0) ? ((sint32)((uint32)rider->motion.spatial.speed - (uint32)other_spatial->speed)) : ((sint32)((uint32)rider->motion.spatial.speed + (uint32)other_spatial->speed));
            else
                relative_speed = rider->motion.spatial.speed;
            break;

        case 3:
            XASSERT(selected_slot < PASSING_ACTOR_LIMIT);

            other_passing = &passing_actor_states[selected_slot];
            other_spatial = &other_passing->spatial;
            other_descriptor = &other_passing->descriptor;
            XASSERT(other_spatial != NULL && other_descriptor != NULL);
            XASSERT(!(!other_spatial || !other_descriptor));

            sint32 vehicle_alignment = vector3_dot((other_spatial->world_basis.values + 6), (rider->motion.spatial.collision.basis.values + 6));
            if (((uint32)((sint32)(vehicle_alignment < 0 ? (0 - ((uint32)vehicle_alignment)) : (uint32)vehicle_alignment))) >= 0x4000)
                relative_speed = (vehicle_alignment >= 0) ? ((sint32)((uint32)rider->motion.spatial.speed - (uint32)other_spatial->speed)) : ((sint32)((uint32)rider->motion.spatial.speed + (uint32)other_spatial->speed));
            else
                relative_speed = rider->motion.spatial.speed;
            if (rider->motion.spatial.road_position.route_key == other_spatial->road_position.route_key && !(rider->motion.spatial.road_position.route_key >> 16))
            {
                flags |= 2;
                if (other_passing->control.state.contact_flags & 2)
                    flags |= 0x40;
            }
            break;

        case 6:
            XASSERT(actor_pool_state[6].allocation.reservation && selected_slot < actor_pool_state[6].capacity && selected_slot < COMPACT_ACTOR_LIMIT);

            COMPACT_ACTOR *compact_target = &compact_actors[selected_slot];
            other_spatial = &compact_target->spatial;
            other_descriptor = &compact_target->descriptor;
            relative_speed = rider->motion.spatial.speed;
            if (other_descriptor->state.geometry_kind == 1)
                flags |= 0x10;
            break;

        default:
            return 0;
    }

    if (rider->speed.flags & 1 && rider->motion.spatial.road_position.route_key == other_spatial->road_position.route_key)
        forward_gap = 16 * (rider->motion.spatial.race_progress - ((uint32)other_spatial->race_progress)) - rider->motion.spatial.collision.half_length - other_spatial->collision.half_length;
    else
    {
        forward_gap = vector3_dot_offset((&other_spatial->position.values[0]), (rider->motion.spatial.collision.basis.values + 6), rider->motion.spatial.collision.origin.values) - rider->motion.spatial.collision.half_length;
        if (!(flags & 2))
            forward_gap = forward_gap - ((uint32)fixed_mul(46333, other_spatial->collision.half_width + other_spatial->collision.half_length));
    }
    if (forward_gap < ((sint32)rider->motion.spatial.collision.half_length) || ((sint32)(2u * relative_speed)) < forward_gap)
    {
        if (contact && contact->code == 3)
        {
            if (contact->arg != packed)
            {
                rider_pop_event(rider);
                return 0;
            }
            if (rider->speed.flags & 1 && group == 3)
                flags |= 0x20;
            if (!(flags & 0x20))
            {
                rider_pop_event(rider);
                return 0;
            }
        }
        else if (!(flags & 0x20))
        {
            return 0;
        }
    }
    if (!group && relative_speed <= 0x13FFFF)
    {
        const RIDER_EVENT *other_contact;
        uint16 kind = 7;
        sint32 lateral;
        if (contact && contact->code >= 5)
        {
            if (other_spatial->road_position.route_key == rider->motion.spatial.road_position.route_key && (!(other_spatial->road_position.route_key >> 16) || other_spatial->route.state.segment_ref == rider->motion.spatial.route.state.segment_ref))
            {
                lateral = other_spatial->route.state.lateral - ((uint32)rider->motion.spatial.route.state.lateral);
                if (((sint32)((uint32)rider->motion.spatial.road_position.direction)) < 0)
                    lateral = -lateral;
            }
            else
                lateral = vector3_dot_offset(other_spatial->position.values, rider->motion.spatial.world_basis.values, rider->motion.spatial.position.values);
            if (other_rider->motion.paired_rider && lateral < 0)
                lateral = lateral + other_spatial->collision.half_width + other_rider->motion.paired_rider->motion.spatial.collision.half_width;
            if (((uint32)((sint32)(lateral < 0 ? (0 - ((uint32)lateral)) : (uint32)lateral))) > 98304 || forward_gap > 655360)
                return 0;
        }
        uint32 other_queued = rider_event_count(&other_rider->events);
        XASSERT(other_queued <= RIDER_EVENT_CAPACITY);

        other_contact = other_queued ? rider_event_at(&other_rider->events, other_queued - 1) : NULL;
        if ((other_rider->descriptor->kind_flags & 15) == (rider->descriptor->kind_flags & 15))
        {
            if (other_contact && other_contact->code == 10 && rider->motion.descriptor.state.tag == 0)
                kind = 12;
            else if (other_contact && other_contact->arg == rider->motion.descriptor.state.tag)
                kind = 7;
            else if (4 * ((sint32)rider->motion.spatial.collision.half_length) < forward_gap)
                kind = 5;
        }
        if (kind == 7)
        {
            if (!rider_peer_speed_gap_allowed(rider, other_rider, forward_gap))
                return 0;
        }
        else if (kind == 5 && !rider_peer_clearance_allowed(rider, other_rider, forward_gap))
            return 0;
        if (contact && contact->code == 3)
            rider_pop_event(rider);
        event.code = kind;
        event.arg = (uint16)packed;
        rider_event_enqueue(rider, &event, 2);
        if (kind == 7 && other_contact && ((uint16)(other_contact->code - 6)) < 2 && rider_peer_clearance_allowed(rider, other_rider, forward_gap))
        {
            event.code = (uint16)5;
            rider_event_enqueue(rider, &event, 2);
        }
        return 0;
    }
    if (contact && contact->code == 3)
    {
        contact->arg = ((uint16)packed);
        if (!(contact->stamp & 0x8000))
        {
            uint32 phase = 2180 * cur_session->race_ticks;
            if (((sint32)(phase - (((uint32)(contact->stamp & 0x3FFF)) << 16))) > 491520)
                contact->stamp = (uint16)(contact->stamp | 0x8000 | ((uint16)((phase + 0x8000) >> 16 & 0x3FFF)));
        }
    }
    else
    {
        event.code = (uint16)3;
        event.arg = ((uint16)packed);
        rider_event_enqueue(rider, &event, 2);
        created = 1;
        queued = rider_event_count(&rider->events);
        XASSERT(queued && queued <= RIDER_EVENT_CAPACITY);

        contact = rider_event_at(&rider->events, queued - 1);
    }
    if (flags & 2)
    {
        sint32 delta = other_spatial->route.state.lateral - ((uint32)rider->motion.spatial.route.state.lateral);
        if (((sint32)((uint32)rider->motion.spatial.road_position.direction)) < 0)
            delta = -delta;
        obstacle_half_width = other_spatial->collision.half_width;
        left = delta - obstacle_half_width;
        right = delta + obstacle_half_width;
    }
    else
    {
        sint32 heading_x = rider->motion.spatial.collision.heading_cosine;
        sint32 heading_z = 0 - rider->motion.spatial.collision.heading_sine;
        sint32 extra = 0;
        sint32 edge0_x;
        sint32 edge0_z;
        sint32 edge1_x;
        sint32 edge1_z;
        obstacle_half_width = other_spatial->collision.half_width;
        if (flags & 0x10)
            obstacle_half_width = (((sint32)(rider->motion.spatial.position.y - rider->motion.spatial.collision.height)) >= other_spatial->geometry.vertices[5].y) ? other_spatial->geometry.vertices[5].x : obstacle_half_width;
        else if (!(other_descriptor->state.tag >> 5))
        {
            XASSERT(other_rider != NULL);
            XASSERT(other_rider);

            if (other_rider->motion.paired_rider)
                extra = 2 * other_rider->motion.paired_rider->motion.spatial.collision.half_width;
        }
        if (((sint32)(((uint32)fixed_mul(rider->motion.spatial.collision.heading_cosine, other_spatial->collision.heading_cosine)) + ((uint32)fixed_mul(rider->motion.spatial.collision.heading_sine, other_spatial->collision.heading_sine)))) >= 0)
        {
            edge0_x = other_spatial->geometry.vertices[0].x;
            edge0_z = other_spatial->geometry.vertices[0].z;
            edge1_x = edge0_x + ((uint32)fixed_mul(2 * obstacle_half_width + extra, other_spatial->collision.heading_cosine));
            edge1_z = edge0_z - ((uint32)fixed_mul(2 * obstacle_half_width + extra, other_spatial->collision.heading_sine));
        }
        else
        {
            edge0_x = other_spatial->geometry.vertices[2].x + ((uint32)fixed_mul(extra, other_spatial->collision.heading_cosine));
            edge0_z = other_spatial->geometry.vertices[2].z - ((uint32)fixed_mul(extra, other_spatial->collision.heading_sine));
            edge1_x = other_spatial->geometry.vertices[2].x - ((uint32)fixed_mul(2 * obstacle_half_width, other_spatial->collision.heading_cosine));
            edge1_z = other_spatial->geometry.vertices[2].z + ((uint32)fixed_mul(2 * obstacle_half_width, other_spatial->collision.heading_sine));
        }
        left = ((uint32)fixed_mul(heading_x, edge0_x - rider->motion.spatial.position.x)) + ((uint32)fixed_mul(heading_z, edge0_z - rider->motion.spatial.position.z));
        right = ((uint32)fixed_mul(heading_x, edge1_x - rider->motion.spatial.position.x)) + ((uint32)fixed_mul(heading_z, edge1_z - rider->motion.spatial.position.z));
    }
    {
        steer_clearance = ((uint32)fixed_mul(((sint16)rsin(((163 * ((uint32)rider->dynamics.steer_angle)) >> 12 & 0x3FFC) >> 2)) * 16, rider->motion.spatial.collision.height));
        steer_clearance = (steer_clearance < 0 ? (0 - ((uint32)steer_clearance)) : (uint32)steer_clearance);
    }
    if (((sint32)((uint32)rider->dynamics.steer_angle)) < -1143)
        right += ((uint32)steer_clearance);
    else if (((sint32)((uint32)rider->dynamics.steer_angle)) >= 1144)
        left -= ((uint32)steer_clearance);
    {
        sint32 left_abs = (left < 0 ? (0 - ((uint32)left)) : (uint32)left);
        sint32 right_abs = (right < 0 ? (0 - ((uint32)right)) : (uint32)right);
        if (left >= 0 != right < 0)
        {
            if (3 * ((sint32)rider->motion.spatial.collision.half_width) < ((left_abs < right_abs) ? left_abs : right_abs))
            {
                flags |= 0x20;
                if (!(flags & 2))
                    return created;
            }
        }
        if (left_abs < right_abs)
            flags |= 1;
        if (!(contact->stamp & 0x8000))
            flags = flags & ~1 | rider->speed.flags >> 2 & 1;
        if (flags & 2)
        {
            sint32 adjusted = steer_clearance + obstacle_half_width + ((sint32)rider->motion.spatial.collision.half_width);
            sint32 record_side = other_spatial->route.state.lateral;
            sint32 impulse = 0;
            if ((sint32)((uint32)rider->dynamics.steer_angle) < -1143 && !(flags & 1) || (sint32)((uint32)rider->dynamics.steer_angle) >= 1144 && flags & 1)
            {
                flags |= 4;
                adjusted += steer_clearance;
            }
            if (adjusted < ((sint32)(lane_offset_delta = rider->motion.spatial.route.state.lateral - ((uint32)record_side), (uint32)((sint32)(lane_offset_delta < 0 ? (0 - ((uint32)lane_offset_delta)) : (uint32)lane_offset_delta)))))
                flags |= 0x20;
            if (record_side < 0)
                flags |= 8;
            if (((sint16)(uint16)rider->motion.spatial.surface_contact.state.sides[(flags & 8) ? 0 : 1].material_word) >= 2)
                impulse = fixed_signed_ratio((record_side < 0 ? (0 - ((uint32)record_side)) : (uint32)record_side), rider->motion.spatial.surface_contact.state.surface_parameter);
            impulse = rider->motion.spatial.surface_contact.state.surface_parameter * (impulse >> 16);
            if (flags & 8)
                impulse = -impulse;
            if (record_side >= 0 != (((flags ^ 1) & 1 ^ (((sint32)((uint32)rider->motion.spatial.road_position.direction)) > 0)) != 0))
                impulse = impulse + ((flags & 8) ? (0 - rider->motion.spatial.surface_contact.state.surface_parameter) : rider->motion.spatial.surface_contact.state.surface_parameter);
            if (flags & 4)
            {
                impulse = impulse + 2u * (((((sint32)((uint32)rider->dynamics.steer_angle)) >= 0) ^ (((sint32)((uint32)rider->motion.spatial.road_position.direction)) > 0)) ? steer_clearance : (-steer_clearance));
            }
            impulse -= 32u * ((sint16)rider->contact.side_speed);
            const ROAD_PIECE *response_piece = rider->motion.spatial.route.state.piece_ref;
            XASSERT(response_piece != NULL);
            XASSERT(response_piece);

            if (((sint16)((response_piece->normal[0] * rider->contact.target_dir.x) >> 12)) + ((sint16)((response_piece->normal[2] * rider->contact.target_dir.z) >> 12)) < 0)
                impulse = -impulse;
            impulse_magnitude = impulse;
            rider_apply_contact_blend(rider, NULL, &rider->contact.target_dir, &impulse_magnitude, 0);
            rider->events.control_timer = (uint16)1;
        }
        else
        {
            sint32 target_lateral = vector3_dot_offset(rider->contact.target_pos.values, rider->motion.spatial.collision.basis.values, rider->motion.spatial.collision.origin.values);
            sint32 target_forward = vector3_dot_offset(rider->contact.target_pos.values, (rider->motion.spatial.collision.basis.values + 6), rider->motion.spatial.collision.origin.values);
            sint32 scale;
            if (target_lateral < 1 != ((flags & 1) != 0))
            {
                sint32 target_gap_ratio = fixed_signed_ratio((target_lateral < 0 ? (0 - ((uint32)target_lateral)) : (uint32)target_lateral), target_forward);
                sint32 side_gap_ratio;
                if ((flags & 1) ? (right_abs > 0) : (left_abs > 0))
                    side_gap_ratio = fixed_signed_ratio((flags & 1) ? right_abs : left_abs, forward_gap);
                else
                    side_gap_ratio = fixed_signed_ratio((flags & 1) ? (-right_abs) : (-left_abs), forward_gap);
                if (side_gap_ratio < 2 * target_gap_ratio)
                    flags ^= 1;
            }
            if (forward_gap > 196607)
                scale = 2 * ((sint32)rider->motion.spatial.collision.half_width);
            else
                scale = ((uint32)fixed_mul(forward_gap / 4, rider->motion.spatial.collision.half_width));
            if (flags & 1)
                scale = -left_abs - scale;
            else
                scale += right_abs;
            scale = fixed_signed_ratio(((uint32)fixed_mul(scale, target_forward)), forward_gap);
            target_position.x = ((sint32)fixed_mul(target_forward, rider->motion.spatial.collision.heading_sine)) + ((sint32)fixed_mul(scale, rider->motion.spatial.collision.heading_cosine)) + rider->motion.spatial.position.x;
            target_position.y = rider->contact.target_pos.y;
            target_position.z = ((sint32)fixed_mul(target_forward, rider->motion.spatial.collision.heading_cosine)) + ((sint32)fixed_mul(scale, 0 - rider->motion.spatial.collision.heading_sine)) + rider->motion.spatial.position.z;
            rider_apply_contact_blend(rider, &target_position, NULL, NULL, 0);
        }
    }
    rider->speed.flags = (uint8)(rider->speed.flags & 0xFB | ((uint8)(4 * (flags & 1))));
    {
        SESSION_STATE *state = cur_session;
        uint32 mode = state->difficulty;
        sint32 threshold = race_rules.following_separation_limit[mode];
        sint32 ratio;
        if (flags & 0x40)
            threshold *= 2;
        if (flags & 0x20 || forward_gap >= threshold || forward_gap <= 196608)
            return created;
        if (other_descriptor->state.tag >> 5 == 3 && ((sint32)other_spatial->collision.height) <= 104856 && relative_speed > 917504 && forward_gap < threshold - 491520 * (3 - ((sint32)mode)))
        {
            uint16 count = contact->timer;
            rider->motion.input_flags |= 0x800;
            if (((uint32)(count - 1)) < 300)
                contact->timer = (uint16)(count + ((uint16)state->step_ticks));
            else
            {
                contact->timer = (uint16)1;
                rider->motion.input_flags |= 0x1000;
            }
            return created;
        }
        ratio = fixed_signed_ratio(forward_gap - 196608, threshold - 196608);
        rider->speed.target_speed = ((uint32)fixed_mul(rider->speed.target_speed, ratio));
        rider->speed.target_distance = 0;
        rider->speed.target_speed_sq = 0;
        rider->motion.state_flags &= 0xFFF7FFFF;
    }
    return created;
}

uint32 rider_update_peer_responses(uint32 delta, uint32 skip_mask, uint32 active_mask)
{
    sint32 heading_angle;

    sint32 count = actor_pool_state[0].active_count;
    sint32 index;
    FUNCTION_MARKER(0x800BCD48, "RASHCDG.BIN");
    if (count <= 0)
        return 0x80060000;
    for (index = 0; index < count; ++index, count = actor_pool_state[0].active_count)
    {
        uint32 bit = 1u << (index & 31);
        if (skip_mask & bit)
            continue;
        XASSERT(actor_pool_state[0].allocation.reservation && (uint32)index < actor_pool_state[0].capacity && (uint32)index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[index];
        uint32 queued = rider_event_count(&rider->events);
        XASSERT(queued <= RIDER_EVENT_CAPACITY);

        const RIDER_EVENT *contact = queued ? rider_event_at(&rider->events, queued - 1) : NULL;
        uint16 kind;
        if (contact)
            kind = contact->code;
        uint32 flags;
        uint32 created;
        sint32 timer;
        if (!contact || !((sint16)rider->motion.spatial.participation_flags.parts.active_flags) || (rider->motion.input_flags & 0x18000000) != 0x08000000 || rider->descriptor->flags & 1 || kind < 3 || kind >= 18)
            continue;
        created = update_response(rider);
        flags = rider->motion.state_flags;
        if (!(flags & 0x200))
            continue;
        if (!created && (heading_angle = rider->dynamics.heading_angle, (uint32)((sint32)(heading_angle < 0 ? (0 - ((uint32)heading_angle)) : (uint32)heading_angle))) < 2130)
        {
            timer = active_mask & bit ? ((sint32)(rider->dynamics.event_time - delta)) : 49152;
            rider->dynamics.event_time = timer;
        }
        else
        {
            rider->motion.state_flags = flags & 0xFFFFFDFF;
            rider->dynamics.event_time = 0;
            continue;
        }
        if (timer < 0)
        {
            rider->dynamics.event_time = 0;
            rider->motion.state_flags &= 0xFFFFFDFF;
        }
    }
    return 0;
}
