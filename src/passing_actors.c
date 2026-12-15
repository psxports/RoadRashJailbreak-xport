#include <stdlib.h>

#include "collision.h"
#include "model.h"
#include "road_route.h"
#include "arena_actors.h"
#include "common.h"
#include "track_map.h"
#include "effects.h"
#include "psx.h"
#include "race_audio.h"
#include "mission_placements.h"
#include "resource_stream.h"
#include "camera.h"
#include "actors.h"
#include "rider.h"
#include "rider_body.h"
#include "ambient_actors.h"
#include "race.h"
#include "session.h"
#include "scene_resources.h"
#include "geometry.h"
#include "traffic.h"
#include "xport.h"
#include "passing_actors.h"

PASSING_ACTOR_STATE passing_actor_states[PASSING_ACTOR_LIMIT];

static uint32 validate_route(PASSING_ACTOR_STATE *passing)
{
    const TRACK_MAP_BLOCK *map_block;
    FUNCTION_MARKER(0x8009FE90, "RASHCDG.BIN");
    if (!passing || !passing->descriptor.state.tag)
        return 0;
    if (!((sint16)((uint16)passing->spatial.participation_flags.word)))
    {
        actor_pool_release(&passing->descriptor, 3);
        return 0;
    }
    const ROAD_BLOCK *road_block = passing->spatial.route.state.block_ref;
    XASSERT(road_block && road_block->file);

    map_block = track_map_find_btt(road_block->file->road_id);
    if (map_block && map_block->slot && road_block == &map_block->slot->road)
        return 1;
    passing->spatial.participation_flags.word = passing->spatial.participation_flags.word & 0xFFFF0000 | ((uint16)0);
    actor_pool_release(&passing->descriptor, 3);
    return 0;
}

static void clear_runtime(PASSING_ACTOR_STATE *state)
{
    state->descriptor = (ACTOR_DESCRIPTOR){0};
    state->spatial = (ACTOR_SPATIAL){0};
    state->control = (PASSING_ACTOR_CONTROL){0};
}

void passing_actor_clear(PASSING_ACTOR_STATE *state)
{
    if (state)
        clear_runtime(state);
}

void passing_actor_reset_all(void)
{
    uint32 index;
    for (index = 0; index < PASSING_ACTOR_LIMIT; ++index)
    {
        clear_runtime(&passing_actor_states[index]);
    }
}

static uint32 passing_has_geometry_kind_zero(void)
{
    sint32 remaining = *actor_pools[3].last_idx;
    uint32 slot = 0;
    FUNCTION_MARKER(0x8009D9E4, "RASHCDG.BIN");
    while (remaining >= 0)
    {
        XASSERT(slot < PASSING_ACTOR_LIMIT);

        const PASSING_ACTOR_STATE *candidate = &passing_actor_states[slot];
        if (candidate->descriptor.state.tag && !candidate->descriptor.state.geometry_kind)
            return 1;
        --remaining;
        ++slot;
    }
    return 0;
}

sint32 passing_nearest_geometry_kind_zero(const ACTOR_SPATIAL *src, uint32 *stopped_out)
{
    sint32 remaining = *actor_pools[3].last_idx;
    uint32 slot = 0;
    sint32 nearest = 0x03E70000;
    FUNCTION_MARKER(0x8009DA4C, "RASHCDG.BIN");
    while (remaining >= 0)
    {
        XASSERT(slot < PASSING_ACTOR_LIMIT);

        const PASSING_ACTOR_STATE *candidate = &passing_actor_states[slot];
        if (candidate->descriptor.state.tag && !candidate->descriptor.state.geometry_kind)
        {
            XASSERT(src);

            uint32 shifted = (src->race_progress - (uint32)candidate->spatial.race_progress) << 4;
            uint32 sign = 0 - (shifted >> 31);
            sint32 distance = shifted + sign ^ sign;
            if (distance < nearest)
            {
                nearest = distance;
                XASSERT(stopped_out);

                *stopped_out = candidate->spatial.speed < 131;
            }
        }
        --remaining;
        ++slot;
    }
    return nearest == 0x03E70000 ? -65536 : nearest;
}

static uint32 spawn_mode(SESSION_STATE *state)
{
    uint32 mode = state->difficulty;
    uint32 flags = state->race_mode;

    if (flags & 4)
        return mode + 6;
    return mode + ((0 - (flags & 1)) & 3);
}

static uint32 can_spawn_for_player(uint32 player)
{
    FUNCTION_MARKER(0x8008DBA8, "RASHCDG.BIN");
    return ((sint32)actor_pool_state[3].active_count) < ((sint32)session_state.race_control.passing_actor_limits[player]);
}

static sint32 choose_direction(sint32 direction, const ACTOR_SPATIAL *spatial)
{
    FUNCTION_MARKER(0x8003A98C, "SLUS_010.53");
    if (spatial->speed < 131 || random_next() & 1)
        return 0u - direction;
    return direction;
}

static uint32 resolve_spawn_conflict(SCENE_PASSING_PLACEMENT *specification)
{
    uint32 slot = 0;
    sint32 remaining = actor_pool_state[3].last_idx;
    const PASSING_ACTOR_STATE *nearest = NULL;
    sint32 best = 0x03E70000;

    FUNCTION_MARKER(0x8009F578, "RASHCDG.BIN");
    while (remaining >= 0)
    {
        XASSERT(slot < PASSING_ACTOR_LIMIT);

        const PASSING_ACTOR_STATE *passing = &passing_actor_states[slot];
        if (passing->descriptor.state.tag && passing->spatial.road_position.route_key == specification->placement.route_key_le)
        {
            uint32 difference = passing->spatial.road_position.progress - specification->placement.progress_le;
            sint32 sign = ((sint32)difference) >> 31;
            sint32 distance = difference + sign ^ sign;

            if (distance <= 0x000A0000)
                return 1;
            if (passing->control.state.behavior_flags & 0x11 && ((sint32)(passing->spatial.road_position.direction ^ (uint32)((sint16)specification->placement.direction_le))) >= 0 && distance < best)
            {
                best = distance;
                nearest = passing;
            }
        }
        --remaining;
        ++slot;
    }
    if (nearest)
    {
        const ROAD_SURFACE_DATA *record = nearest->spatial.surface_contact.state.first_surface_ref;

        if (!record)
            return 1;
        {
            sint32 kind = nearest->spatial.road_position.direction > 0 ? (sint16)nearest->spatial.surface_contact.state.sides[1].material_word : (sint16)nearest->spatial.surface_contact.state.sides[0].material_word;
            sint32 state = (sint8)nearest->control.state.lane_side;
            sint32 next;

            if (kind == 1)
                return 1;
            if (kind == 2)
            {
                if (state == 2)
                {
                    sint32 sign = nearest->spatial.route.state.lateral >> 31;

                    next = ((sint32)((uint32)nearest->spatial.route.state.lateral + (uint32)sign ^ (uint32)sign)) < ((sint32)record->parameter) ? 3 : 1;
                }
                else
                    next = state == 3 ? 1 : 3;
            }
            else
            {
                next = state + 1;
                if (next >= 4)
                    next = 1;
            }
            specification->turn_le = (uint16)next;
            return 2;
        }
    }
    return 0;
}

static uint32 set_player_limits(uint32 player, const RIDER_ACTOR *rider, uint32 route)
{
    static const struct
    {
        uint8 actor_limit, spawn_delay;
    } route_passing_defaults[] = {
        {9,  4 },
        {6,  4 },
        {8,  4 },
        {10, 3 },
        {8,  4 },
        {13, 3 },
        {8,  5 },
        {9,  5 },
        {12, 3 },
        {11, 3 },
        {13, 3 },
        {16, 3 },
        {10, 3 },
        {9,  4 },
        {8,  4 },
        {8,  4 },
        {12, 4 },
        {8,  4 },
        {8,  4 },
        {8,  4 },
        {10, 3 },
        {6,  6 },
        {6,  10},
        {6,  4 },
        {7,  5 },
        {7,  5 },
        {10, 3 },
        {8,  6 },
        {6,  5 },
        {1,  10},
        {5,  10},
        {2,  9 },
        {5,  8 },
        {4,  8 },
        {0,  16},
        {8,  4 },
        {7,  4 },
    };

    sint32 actor_limit;
    sint32 spawn_delay;
    sint32 difficulty;
    sint32 clamped_limit;
    uint32 route_idx;

    FUNCTION_MARKER(0x8009F478, "RASHCDG.BIN");
    if (!rider->motion.spatial.surface_contact.state.first_surface_ref)
        return 0;
    route &= 0xFFFF;
    route_idx = route < 36 ? route : 36;
    actor_limit = route_passing_defaults[route_idx].actor_limit;
    spawn_delay = route_passing_defaults[route_idx].spawn_delay;
    difficulty = cur_session->difficulty;
    if (difficulty > 0)
    {
        if (difficulty == 1)
        {
            actor_limit -= 2;
            spawn_delay += 2;
        }
        if (difficulty == 2)
        {
            --actor_limit;
            ++spawn_delay;
        }
        if (difficulty == 3)
            ++spawn_delay;
    }
    if (cur_session->race_mode & 0x10)
    {
        --actor_limit;
        spawn_delay += 4;
    }
    if (cur_session->race_mode & 8)
    {
        actor_limit -= 3;
        spawn_delay += 2;
    }
    clamped_limit = actor_limit < 0 ? 0 : actor_limit;
    if (clamped_limit > 15)
        clamped_limit = 15;
    session_state.race_control.passing_actor_limits[player] = clamped_limit;
    if (spawn_delay < 0)
        spawn_delay = 0;
    session_state.race_control.passing_spawn_delays[player] = spawn_delay;
    return spawn_delay;
}

static uint32 update_player_limits(uint32 player)
{
    XASSERT(player < 2);

    const RIDER_ACTOR *rider = rider_actor_roots.players[player];

    FUNCTION_MARKER(0x8009F44C, "RASHCDG.BIN");
    XASSERT(rider);

    uint32 route = rider->motion.spatial.road_position.route_key;

    if (route >> 16)
        return route >> 16;
    return set_player_limits(player, rider, route);
}

static uint32 filter_player_spawns(uint32 active[2], SESSION_STATE *state)
{
    uint32 in_front_of_peer_camera[2] = {0, 0};
    const RIDER_ACTOR *primary_rider = rider_actor_roots.primary;
    const RIDER_ACTOR *secondary_rider = rider_actor_roots.secondary;
    sint32 dx;
    sint32 dz;
    sint32 major_distance;
    sint32 minor_distance;
    sint32 count;
    sint32 index;

    FUNCTION_MARKER(0x8009FF2C, "RASHCDG.BIN");
    if (!(state->race_mode & 0x10))
        return 0;
    XASSERT(primary_rider && secondary_rider);

    dx = (sint16)((uint32)primary_rider->motion.spatial.position.x >> 16) - (sint16)((uint32)secondary_rider->motion.spatial.position.x >> 16);
    dz = (sint16)((uint32)primary_rider->motion.spatial.position.z >> 16) - (sint16)((uint32)secondary_rider->motion.spatial.position.z >> 16);
    if (dx < 0)
        dx = 0u - dx;
    if (dz < 0)
        dz = 0u - dz;
    major_distance = dx >= dz ? dx : dz;
    minor_distance = dx >= dz ? dz : dx;
    minor_distance += minor_distance >> 1;
    if (major_distance - (major_distance >> 5) - (major_distance >> 7) + (minor_distance >> 2) + (minor_distance >> 6) >= 260)
        return 0;

    count = state->player_count;
    for (index = 0; index < count && index < 2; ++index)
    {
        const CAMERA *camera = &cameras[(uint32)index ^ 1];
        const RIDER_ACTOR *rider = rider_actor_roots.players[(uint32)index];
        XASSERT(rider);

        sint32 camera_forward_offset = (sint32)(((sint64)(rider->motion.spatial.position.x - camera->spatial.position.x) * (camera->spatial.world_basis.values[6] * 16)) >> 16);

        camera_forward_offset += (uint32)(sint32)(((sint64)(rider->motion.spatial.position.y - camera->spatial.position.y) * (camera->spatial.world_basis.values[7] * 16)) >> 16);
        camera_forward_offset += (uint32)(sint32)(((sint64)(rider->motion.spatial.position.z - camera->spatial.position.z) * (camera->spatial.world_basis.values[8] * 16)) >> 16);
        in_front_of_peer_camera[index] = camera_forward_offset >= 0;
    }
    if (in_front_of_peer_camera[0] == in_front_of_peer_camera[1])
    {
        for (index = 0; index < count && index < 2; ++index)
        {
            if (active[index])
                active[index] = index + 2u;
        }
    }
    else if (in_front_of_peer_camera[0])
    {
        if (active[0])
            active[0] = 2;
        if (active[1])
            active[1] = 3;
    }
    else
    {
        if (active[1])
            active[1] = 2;
        if (active[0])
            active[0] = 3;
    }
    return 0;
}

static uint32 filter_spawns(uint32 active[2])
{
    FUNCTION_MARKER(0x8009FF24, "RASHCDG.BIN");
    return filter_player_spawns(active, cur_session);
}

static sint32 spawn_direction(const RIDER_ACTOR *rider, uint32 route, sint32 movement, uint32 late, SESSION_STATE *state)
{
    ROAD_INTERSECTION_REFERENCE intersection = rider->motion.spatial.intersection;
    RACE_INTERSECTION_LINK link;
    sint32 direction;

    if (!(rider->motion.spatial.road_position.route_key >> 16))
    {
        if (rider->motion.spatial.road_position.route_key == route)
            direction = ((sint32)(uint32)rider->motion.spatial.road_position.direction) > 0 ? 1 : -1;
        else
        {
            direction = road_intersection_find_link(intersection, route & 0xFFFF, &link) ? link.direction : 1;
        }
        if (movement > 0)
        {
            if (state->race_mode == 44)
            {
                if (random_next() % 100 < 76)
                    direction = 0u - direction;
            }
            else if (late)
                direction = 0u - direction;
            else
                direction = choose_direction(direction, &rider->motion.spatial);
        }
        return direction;
    }
    if (late)
        return 0;
    if (!road_intersection_find_link(intersection, route & 0xFFFF, &link))
        return rider->motion.spatial.road_position.direction;
    direction = link.direction;
    if (road_intersection_has_road(intersection, route & 0xFFFF))
        direction = 0u - direction;
    return direction;
}

static uint32 update_spawns(uint32 delta, uint32 step, uint32 enabled)
{
    sint32 progress_delta;

    ROAD_POSITION spawn_position;
    ROAD_POSITION source_position;
    /* No original producer provides the passing participation flags */
    SCENE_PASSING_PLACEMENT specification = {0};
    uint32 active[2] = {0, 0};
    SESSION_STATE *state;
    uint32 reset = 0;
    uint32 late;
    uint32 mode;
    uint32 scale;
    sint32 count;
    sint32 index;
    sint32 movement = step << 16;

    FUNCTION_MARKER(0x8009D004, "RASHCDG.BIN");
    if (!enabled)
        return 0;
    state = cur_session;
    count = state->player_count;
    for (index = 0; index < count && index < 2; ++index)
    {
        const RIDER_ACTOR *rider = rider_actor_roots.players[(uint32)index];
        XASSERT(rider);

        RIDER_STATE *descriptor = rider->descriptor;

        active[index] = 1;
        update_player_limits(index);
        if (!actor_pool_can_spawn(3) || !can_spawn_for_player(index) || descriptor->finish_ticks || descriptor->flags & 0x40)
            active[index] = 0;
    }
    if (count == 2 && !active[0] && !active[1] || count == 1 && !active[0])
        return 0;

    session_state.race_control.passing_elapsed_ticks += delta;
    mode = spawn_mode(state);
    scale = race_rules.race_activation_delay_q16[mode];
    if ((sint32)(300 * scale) >> 16 >= ((sint32)state->race_ticks))
        return 0;
    late = (sint32)(600 * scale) >> 16 >= ((sint32)state->race_ticks);
    filter_spawns(active);

    for (index = 0; index < count && index < 2; ++index)
    {
        const RIDER_ACTOR *rider;
        uint32 kind;
        uint32 route;
        sint32 direction;
        uint32 conflict;

        if (!active[index])
            continue;
        rider = rider_actor_roots.players[(uint32)index];
        if ((sint32)(session_state.race_control.passing_spawn_delays[(uint32)index] << 16) >= ((sint32)session_state.race_control.passing_elapsed_ticks))
            continue;
        XASSERT(rider);

        kind = active[index];
        if (kind == 1)
        {
            uint32 random = random_next() % 100;
            sint32 probability;

            if (rider->motion.spatial.speed > 1318365)
                probability = (sint16)session_state.race_control.passing_probability[0];
            else if (state->race_mode == 44)
                probability = 90;
            else if (rider->motion.spatial.speed > 327680)
                probability = (sint16)session_state.race_control.passing_probability[1];
            else
                probability = (sint16)session_state.race_control.passing_probability[2];
            if (probability > 100)
                probability = 100;
            if (100 - probability > 0 && (uint32)(100 - probability) >= random)
                movement = 0u - movement;
        }
        else if (kind == 3)
            movement = 0u - movement;
        if (movement < 0)
            movement = 0 - (session_state.race_control.passing_reverse_distance << 16);

        source_position = rider->motion.spatial.road_position;
        road_position_offset(&source_position, &spawn_position, movement);
        route = spawn_position.route_key;
        if (route >> 16)
            continue;
        if (state->race_mode & 0x10 && (route == 11 || route == 12 || route == 20 || route == 26))
            continue;
        direction = spawn_direction(rider, route, movement, late, state);
        if (rider->motion.spatial.road_position.route_key >> 16 && late)
            continue;

        specification.placement.route_key_le = ((sint16)(uint16)route);
        specification.placement.progress_le = spawn_position.progress;
        specification.placement.selector_le = 0xFFFF;
        specification.placement.direction_le = (uint16)direction;
        specification.turn_le = 4;
        conflict = resolve_spawn_conflict(&specification);
        if ((route != rider->motion.spatial.road_position.route_key || (progress_delta = rider->motion.spatial.road_position.progress - spawn_position.progress, (sint32)(progress_delta < 0 ? (0 - ((uint32)progress_delta)) : (uint32)progress_delta)) > 0x00780000) && conflict != 1)
        {
            PASSING_ACTOR_STATE *spawned = passing_actor_spawn_from_placement(&specification, rider);

            if (validate_route(spawned))
                reset = 1;
        }
    }
    if (reset)
        session_state.race_control.passing_elapsed_ticks = 0;
    return 0;
}

uint32 passing_update_spawns(uint32 delta)
{
    FUNCTION_MARKER(0x8009CFF4, "RASHCDG.BIN");
    return update_spawns(delta, session_state.race_control.passing_forward_distance, race_rules.traffic_enabled);
}

static sint32 spawn_offset(sint32 lane_width, sint32 lane_count, sint32 lane_side)
{
    sint8 signed_lane_side = (sint8)lane_side;
    sint32 lane_side_mag = signed_lane_side < 0 ? -signed_lane_side : (sint32)signed_lane_side;
    uint32 lane_idx = 0;
    sint32 lateral_offset;
    FUNCTION_MARKER(0x8009CF1C, "RASHCDG.BIN");
    if (lane_side_mag == 2)
    {
        sint32 middle_lane_idx = (lane_count - 1) / 2;
        lane_idx = middle_lane_idx;
        if (lane_count >= 3)
            lane_idx += random_next() % (lane_count - 1 - middle_lane_idx);
    }
    else if (lane_side_mag == 3)
        lane_idx = lane_count - 1;
    lateral_offset = lane_width * lane_idx + (lane_width >> 1);
    return signed_lane_side < 0 ? ((sint32)(0 - (uint32)lateral_offset)) : lateral_offset;
}

static sint32 lane_offset(const PASSING_ACTOR_STATE *passing)
{
    sint32 endpoint_lane_offset;

    sint32 contact_lane_offset;

    const ROAD_SURFACE_DATA *surface = 0;
    sint32 outer_lane_width = 0;
    sint32 lane_width;
    sint32 lane_count;
    sint32 lane_side;
    FUNCTION_MARKER(0x8009E768, "RASHCDG.BIN");
    if (((uint16)(passing->spatial.road_position.route_key >> 16)))
    {
        uint32 endpoint_dir;
        uint32 *endpoint_dir_out = &endpoint_dir;
        surface = road_find_endpoint_surface(passing->spatial.route.state.block_ref, passing->spatial.route.state.connection_ref->road_ids[1], endpoint_dir_out);
        if (surface)
        {
            lane_width = surface->parameter;
            if (((sint32)endpoint_dir) > 0)
            {
                lane_count = (sint16)surface->profiles[1].material;
                if (((sint16)surface->profiles[1].outer_count) > 0)
                    outer_lane_width = surface->profiles[1].outer_width;
            }
            else
            {
                lane_count = (sint16)surface->profiles[0].material;
                if (((sint16)surface->profiles[0].outer_count) > 0)
                    outer_lane_width = surface->profiles[0].outer_width;
            }
            lane_side = (sint8)passing->control.state.lane_side;
            return (sint32)(((uint32)((sint32)(outer_lane_width < 0 ? (0 - ((uint32)outer_lane_width)) : (uint32)outer_lane_width))) + (endpoint_lane_offset = spawn_offset(lane_width, lane_count, lane_side), (uint32)((sint32)(endpoint_lane_offset < 0 ? (0 - ((uint32)endpoint_lane_offset)) : (uint32)endpoint_lane_offset))));
        }
    }
    else
    {
        surface = passing->spatial.surface_contact.state.first_surface_ref;
        if (surface)
        {
            lane_width = passing->spatial.surface_contact.state.surface_parameter;
            if (((sint32)((uint32)passing->spatial.road_position.direction)) > 0)
            {
                lane_count = (sint16)((uint16)passing->spatial.surface_contact.state.sides[1].material_word);
                if (((sint16)surface->profiles[1].outer_count) > 0)
                    outer_lane_width = surface->profiles[1].outer_width;
            }
            else
            {
                lane_count = (sint16)((uint16)passing->spatial.surface_contact.state.sides[0].material_word);
                lane_width = 0u - lane_width;
                if (((sint16)surface->profiles[0].outer_count) > 0)
                    outer_lane_width = surface->profiles[0].outer_width;
            }
            lane_side = (sint8)passing->control.state.lane_side;
            return (sint32)(((uint32)((sint32)(outer_lane_width < 0 ? (0 - ((uint32)outer_lane_width)) : (uint32)outer_lane_width))) + (contact_lane_offset = spawn_offset(lane_width, lane_count, lane_side), (uint32)((sint32)(contact_lane_offset < 0 ? (0 - ((uint32)contact_lane_offset)) : (uint32)contact_lane_offset))));
        }
    }
    return (((sint32)((uint32)passing->spatial.road_position.direction)) < 0) ? (-117964) : 117964;
}

static PASSING_ACTOR_STATE *create_actor(uint32 enabled, const SCENE_PASSING_PLACEMENT *specification, const RIDER_ACTOR *src_rider)
{
    ROAD_POSITION initial_position;
    ROAD_ROUTE geometry;
    sint32 route_dir;
    const ROAD_BLOCK *segment;
    PASSING_ACTOR_STATE *spawned_actor;
    uint32 slot_idx;
    uint32 next_free;
    const ROAD_PIECE *piece;
    sint32 distance;
    sint32 turn;
    uint32 heading_angle;
    uint32 component;
    FUNCTION_MARKER(0x8009AD50, "RASHCDG.BIN");
    if (!enabled)
        return 0;
    initial_position.route_key = specification->placement.route_key_le;
    initial_position.progress = specification->placement.progress_le;
    route_dir = (sint16)specification->placement.direction_le;
    initial_position.direction = route_dir;
    if (initial_position.route_key >> 16 == 1)
        return 0;
    if (!route_dir)
    {
        route_dir = random_next() & 1;
        if (!route_dir)
            route_dir = -1;
        initial_position.direction = route_dir;
    }
    segment = road_select_actor_block(NULL, NULL, &initial_position);
    if (!segment)
        return 0;
    slot_idx = actor_pool_state[3].first_free;
    if (((sint32)slot_idx) >= 16)
        return 0;
    XASSERT(slot_idx < PASSING_ACTOR_LIMIT);

    next_free = slot_idx + 1;
    while (((sint32)next_free) < 16)
    {
        PASSING_ACTOR_STATE *candidate_state = &passing_actor_states[next_free];
        if (!candidate_state->descriptor.state.tag && candidate_state->model.transforms.records)
            break;
        ++next_free;
    }

    PASSING_ACTOR_STATE *passing = &passing_actor_states[slot_idx];
    spawned_actor = passing;
    actor_pool_state[3].first_free = next_free;
    passing->descriptor.state.tag = ((uint16)(slot_idx + 96));
    actor_pool_state[3].active_count += 1;
    if (((sint32)actor_pool_state[3].last_idx) < ((sint32)slot_idx))
        actor_pool_state[3].last_idx = slot_idx;
    passing->descriptor.state.geometry_kind = specification->placement.selector_le;
    passing->spatial.participation_flags.word = passing->spatial.participation_flags.word & 0xFFFF | ((uint32)specification->placement.participation_flags_le) << 16;
    uint32 route_found = road_route_from_block_position(segment, &initial_position, &geometry);
    if (route_found)
    {
        XASSERT(geometry.state.route_ref);
    }
    if (!route_found || geometry.state.route_ref->flags == 1)
    {
        actor_pool_release(&passing->descriptor, 3);
        return 0;
    }
    passing->spatial.route = geometry;
    piece = passing->spatial.route.state.piece_ref;
    XASSERT(piece);

    passing->spatial.position.x = piece->origin.x;
    passing->spatial.position.y = piece->origin.y;
    passing->spatial.position.z = piece->origin.z;
    vector3_add_scaled(piece->origin.values, piece->tangent, passing->spatial.route.state.progress, passing->spatial.position.values);
    passing->spatial.direction.x = (uint16)0;
    passing->spatial.direction.y = (uint16)0;
    passing->spatial.direction.z = (uint16)0;
    {
        const sint16 route_direction[3] = {(uint16)passing->spatial.direction.x, (uint16)passing->spatial.direction.y, (uint16)passing->spatial.direction.z};
        const ROAD_ROUTE route_record = passing->spatial.route;
        ROAD_POSITION updated_position = passing->spatial.road_position;
        road_route_update_position(route_direction, &route_record, &updated_position);
        passing->spatial.road_position = updated_position;
    }
    {
        XASSERT(src_rider);

        const RIDER_ACTOR *rider = src_rider;
        const RIDER_BODY_STATE *secondary_body = rider_body_require(rider->motion.body);
        uint32 reference_route_key;
        uint32 reference_progress;
        VEC3 reference_position;
        if (secondary_body->mode < 3)
        {
            reference_position = rider->motion.spatial.position;
            reference_route_key = rider->motion.spatial.road_position.route_key;
            reference_progress = rider->motion.spatial.road_position.progress;
        }
        else
        {
            reference_position = secondary_body->spatial.position;
            reference_route_key = secondary_body->spatial.road_position.route_key;
            reference_progress = secondary_body->spatial.road_position.progress;
        }
        if (passing->spatial.road_position.route_key == reference_route_key)
        {
            sint32 delta = reference_progress - passing->spatial.road_position.progress;
            distance = ((sint32)((uint32)((delta >> 31) + delta ^ delta >> 31))) >> 16;
        }
        else
        {
            sint32 dx = (reference_position.x >> 16) - ((sint16)((uint16)((uint32)passing->spatial.position.x >> 16)));
            sint32 dz = (reference_position.z >> 16) - ((sint16)((uint16)((uint32)passing->spatial.position.z >> 16)));
            sint32 major = (dx < 0 ? (0 - ((uint32)dx)) : (uint32)dx);
            sint32 minor = (dz < 0 ? (0 - ((uint32)dz)) : (uint32)dz);
            if (major < minor)
            {
                sint32 swap = major;
                major = minor;
                minor = swap;
            }
            distance = major - (major >> 5) - (major >> 7) + ((minor + (minor >> 1)) >> 2) + ((minor + (minor >> 1)) >> 6);
        }
    }
    {
        if (cur_session->race_mode != 44 && ((sint32)cur_session->race_ticks) > 0 && ((sint32)(((uint32)distance) << 16)) <= 0x77FFFF)
        {
            actor_pool_release(&passing->descriptor, 3);
            return 0;
        }
    }
    passing->spatial.road_position.direction = initial_position.direction;
    turn = (sint16)specification->turn_le;
    if (((sint32)((uint32)((sint32)(turn < 0 ? (0 - ((uint32)turn)) : (uint32)turn)))) == 4)
    {
        sint32 candidate;
        uint32 attempts = 0;
        do
        {
            candidate = random_next() & 3;
            passing->control.state.lane_side = ((uint8)candidate);
            ++attempts;
        } while (candidate == ((sint8)session_state.race_control.last_random_turn) && attempts < 5);
        session_state.race_control.last_random_turn = ((uint8)candidate);
    }
    else
    {
        passing->control.state.lane_side = ((uint8)turn);
    }
    if (!((sint8)passing->control.state.lane_side))
        passing->control.state.lane_side = (uint8)1;
    if (turn < 0)
        passing->control.state.lane_side = ((uint8)-passing->control.state.lane_side);
    road_refresh_contact(&passing->spatial, &passing->descriptor, 1, 0, 0xFFFFFFFF);
    if (passing->spatial.surface_contact.state.first_surface_ref)
    {
        sint32 lane_sign_sample = lane_offset(passing);
        sint32 lane_offset_sample = lane_offset(passing);
        passing->spatial.route.state.lateral = ((uint32)((lane_sign_sample >> 31) + lane_offset_sample ^ lane_offset(passing) >> 31));
    }
    else
    {
        passing->spatial.route.state.lateral = 0x0001CCCC;
    }
    if (route_dir < 0)
        passing->spatial.route.state.lateral = ((uint32) - ((sint32)((uint32)passing->spatial.route.state.lateral)));
    if (((sint8)passing->control.state.lane_side) < 0)
        passing->spatial.route.state.lateral = ((uint32) - ((sint32)((uint32)passing->spatial.route.state.lateral)));
    vector3_add_scaled(passing->spatial.position.values, piece->normal, passing->spatial.route.state.lateral, passing->spatial.position.values);
    road_refresh_selection(&passing->spatial, 1, 0xFFFFFFFF);
    passing->spatial.road_selection.state.side_ref = NULL;
    passing->spatial.road_selection.state.record_ref = NULL;
    passing->spatial.world_basis.values[3] = ((uint16)-piece->side_axis[0]);
    passing->spatial.world_basis.values[4] = ((uint16)-piece->side_axis[1]);
    passing->spatial.world_basis.values[5] = ((uint16)-piece->side_axis[2]);
    for (component = 0; component < 3; ++component)
    {
        passing->spatial.world_basis.values[6 + component] = piece->tangent[component];
        passing->spatial.world_basis.values[component] = piece->normal[component];
    }

    if (route_dir < 0)
    {
        for (component = 0; component < 3; ++component)
        {
            passing->spatial.world_basis.values[component] = ((uint16)-passing->spatial.world_basis.values[component]);
            passing->spatial.world_basis.values[6 + component] = ((uint16)-passing->spatial.world_basis.values[6 + component]);
        }
    }
    road_sync_intersection(&passing->spatial, &passing->descriptor, 0, &src_rider->motion.spatial.intersection);
    passing->spatial.race_progress = road_compute_distance(&passing->spatial, &passing->descriptor);
    passing->descriptor.state.geometry_kind = model_select_geometry(&passing->model, 3, specification->placement.selector_le, 0);
    if (passing->descriptor.state.geometry_kind == 0xFFFF)
    {
        actor_pool_release(&passing->descriptor, 3);
        return 0;
    }
    actor_init_collision_bounds(&passing->spatial, &passing->descriptor, &passing->model, 0);
    actor_update_bounds(&passing->spatial, &passing->descriptor, NULL);
    heading_angle = fixed_atan2_angle(passing->spatial.world_basis.values[6], passing->spatial.world_basis.values[8]);
    passing->spatial.collision.heading = heading_angle;
    passing->spatial.collision.heading_cosine = ((uint32)((sint16)rcos(heading_angle & 0xFFF))) << 4;
    passing->spatial.collision.heading_sine = ((uint32)((sint16)rsin(heading_angle & 0xFFF))) << 4;
    passing->spatial.motion_response.state.parameter = 0x00026666;
    passing->spatial.direction.y = passing->spatial.world_basis.values[7];
    passing->spatial.direction.z = passing->spatial.world_basis.values[8];
    passing->spatial.direction.x = passing->spatial.world_basis.values[6];
    passing->control.state.behavior_flags = (uint8)0;
    passing->control.state.contact_flags = (uint8)0;
    passing->spatial.mass = 0x05500000;
    passing->control.state.stopped_ticks = 0xFFFF0000;
    passing->control.state.rider_index = (uint8)0xFF;
    {
        uint16 participation = (uint16)actor_update_road_presence(&passing->spatial, &passing->descriptor);
        passing->spatial.participation_flags.word = passing->spatial.participation_flags.word & 0xFFFF0000 | participation;
    }
    passing->descriptor.state.scene_id = 0xFFFFFFFF;
    if (!((sint16)((uint16)(passing->spatial.participation_flags.word >> 0))))
    {
        actor_pool_release(&passing->descriptor, 3);
        spawned_actor = NULL;
    }
    if (cur_session->race_mode & 1 && spawned_actor && !passing->descriptor.state.geometry_kind)
        effect_spawn_sprite_set(&passing->model);
    return spawned_actor;
}

PASSING_ACTOR_STATE *passing_actor_spawn_from_placement(const SCENE_PASSING_PLACEMENT *specification, const RIDER_ACTOR *src_rider)
{
    FUNCTION_MARKER(0x8009AD48, "RASHCDG.BIN");
    return create_actor(((sint16)geometry_selection.groups[3].count), specification, src_rider);
}

PASSING_ACTOR_STATE *passing_spawn_obstacle_for_rider(const RIDER_ACTOR *rider, const RIDER_ACTOR *src_rider)
{
    SESSION_STATE *race = cur_session;
    /* The original stack producer leaves participation flags unwritten */
    SCENE_PASSING_PLACEMENT specification = {0};
    const RESOURCE_GRAPH_ROAD *route = NULL;
    uint32 route_id = 0xFFFFFFFF;
    uint32 create = 0;
    sint32 direction;
    uint32 index;
    FUNCTION_MARKER(0x8009D664, "RASHCDG.BIN");
    if (passing_has_geometry_kind_zero() && session_state.race_control.last_pool3_spawn_tick != 0xFFFFFFFF && ((sint32)(race->race_ticks - session_state.race_control.last_pool3_spawn_tick)) < 500)
        return 0;
    if (!actor_pool_can_spawn(3))
    {
        sint32 remaining = (*actor_pools[3].last_idx);
        uint32 slot = 0;
        PASSING_ACTOR_STATE *candidate = NULL;
        while (remaining >= 0)
        {
            XASSERT(slot < PASSING_ACTOR_LIMIT);

            PASSING_ACTOR_STATE *passing = &passing_actor_states[slot];
            if (passing->descriptor.state.tag && passing->descriptor.state.geometry_kind)
            {
                uint32 player;
                for (player = 0; ((sint32)player) < ((sint32)race->player_count); ++player)
                {
                    if (!(passing->model.render_flags >> (player & 31) & 1))
                    {
                        candidate = passing;
                        break;
                    }
                }

                if (candidate)
                    break;
            }
            --remaining;
            ++slot;
        }

        if (candidate)
            actor_pool_release(&candidate->descriptor, 3);
    }
    XASSERT(rider);

    if (rider->motion.spatial.road_position.route_key >> 16 == 1)
    {
        route_id = rider->motion.spatial.road_position.route_key & 0xFFFF;
    }
    else
    {
        sint32 progress;
        direction = -((sint32)((uint32)rider->motion.spatial.road_position.direction));
        if (rider->motion.spatial.speed < 131)
            direction = rider->motion.spatial.road_position.direction;
        route = resource_graph_find_road(rider->motion.spatial.road_position.route_key & 0xFFFF);
        if (route)
        {
            if (direction > 0)
            {
                route_id = route->junctions[1];
                progress = ((sint32)((route->length >> 6) << 16)) - ((sint32)rider->motion.spatial.road_position.progress);
            }
            else
            {
                route_id = route->junctions[0];
                progress = rider->motion.spatial.road_position.progress;
            }
            if (progress > 0x7D0000)
            {
                specification.placement.route_key_le = rider->motion.spatial.road_position.route_key;
                specification.placement.progress_le = (direction > 0) ? (rider->motion.spatial.road_position.progress - 0x7D0000) : (rider->motion.spatial.road_position.progress + 0x7D0000);
                specification.placement.direction_le = (uint16)direction;
                create = 1;
            }
        }
    }
    if (!create && route_id != 0xFFFFFFFF && route)
    {
        const RESOURCE_GRAPH_JUNCTION *alternatives = resource_graph_find_junction(route_id);
        if (alternatives)
        {
            uint32 count = alternatives->link_count;
            const RESOURCE_GRAPH_LINK *entry = alternatives->links;
            uint32 found = 0;
            if (count >= 2)
            {
                if (rider->motion.spatial.road_position.route_key >> 16 == 1)
                {
                    entry += random_next() % count;
                    found = 1;
                }
                else
                {
                    for (index = 0; index < count; ++index, ++entry)
                    {
                        if (entry->road_id != (rider->motion.spatial.road_position.route_key & 0xFFFF))
                        {
                            found = 1;
                            break;
                        }
                    }
                }
                if (found && resource_graph_find_road(entry->road_id))
                {
                    const RESOURCE_GRAPH_ROAD *next_route = resource_graph_find_road(entry->road_id);
                    specification.placement.route_key_le = entry->road_id;
                    if (((sint32)((uint32)entry->direction)) > 0)
                        specification.placement.progress_le = ((next_route->length >> 6) << 16) - 0x780000;
                    else
                        specification.placement.progress_le = 0x780000;
                    specification.placement.direction_le = (uint16)entry->direction;
                    create = 1;
                }
            }
        }
    }
    if (!create)
        return 0;
    specification.turn_le = 4;
    specification.placement.selector_le = (uint16)(geometry_selection.groups[3].count - 1);
    session_state.race_control.last_pool3_spawn_tick = race->race_ticks;
    {
        PASSING_ACTOR_STATE *passing = passing_actor_spawn_from_placement(&specification, rider);
        if (passing)
        {
            passing->spatial.speed = 0x00283BBA;
            XASSERT(src_rider);

            passing->control.state.rider_index = ((uint8)src_rider->motion.descriptor.state.tag);
        }
        return passing;
    }
}

static uint32 peer_occluded(const PASSING_ACTOR_STATE *passing, const ACTOR_SPATIAL *sample, const ACTOR_DESCRIPTOR *descriptor)
{
    SESSION_STATE *race = cur_session;
    uint32 flags[4] = {0, 0, 0, 0};
    sint32 count = race->player_count;
    sint32 index;
    FUNCTION_MARKER(0x8009F700, "RASHCDG.BIN");
    XASSERT(passing && sample && descriptor);

    for (index = 0; index < count && index < 4; ++index)
    {
        XASSERT(((uint32)index) < CAMERA_COUNT);

        const CAMERA *player = &cameras[index];
        sint32 dx = (player->spatial.position.x >> 16) - (passing->spatial.position.x >> 16);
        sint32 dz = ((sint16)(((uint32)player->spatial.position.z) >> 16)) - ((sint16)((uint16)((uint32)passing->spatial.position.z >> 16)));
        sint32 high = (dx < 0 ? (0 - ((uint32)dx)) : (uint32)dx);
        sint32 low = (dz < 0 ? (0 - ((uint32)dz)) : (uint32)dz);
        sint32 actor_x = passing->spatial.position.x - player->spatial.position.x;
        sint32 actor_y = passing->spatial.position.y - player->spatial.position.y;
        sint32 actor_z = passing->spatial.position.z - player->spatial.position.z;
        sint32 sample_x = sample->position.x - player->spatial.position.x;
        sint32 sample_y = sample->position.y - player->spatial.position.y;
        sint32 sample_z = sample->position.z - player->spatial.position.z;
        sint32 axis_x = player->spatial.world_basis.values[6] * 16;
        sint32 axis_y = player->spatial.world_basis.values[7] * 16;
        sint32 axis_z = player->spatial.world_basis.values[8] * 16;
        sint32 actor_dot;
        sint32 sample_dot;
        if (high < low)
        {
            sint32 swap = high;
            high = low;
            low = swap;
        }
        actor_dot = ((uint32)fixed_mul(actor_x, axis_x)) + ((uint32)fixed_mul(actor_y, axis_y)) + ((uint32)fixed_mul(actor_z, axis_z));
        sample_dot = ((uint32)fixed_mul(sample_x, axis_x)) + ((uint32)fixed_mul(sample_y, axis_y)) + ((uint32)fixed_mul(sample_z, axis_z));
        if (high - (high >> 5) - (high >> 7) + ((low + (low >> 1)) >> 2) + ((low + (low >> 1)) >> 6) >= 160 && (actor_dot < 0 && sample_dot < 0 || descriptor->state.tag >> 5 == 3))
            flags[index] = 1;
    }

    if (!(race->race_mode & 0x10))
        return flags[0];
    return flags[0] && flags[1];
}

static void warn_peer(const PASSING_ACTOR_STATE *passing, const ACTOR_DESCRIPTOR *descriptor)
{
    uint32 group;
    uint16 packed;
    FUNCTION_MARKER(0x8009F9EC, "RASHCDG.BIN");
    if (!passing || !descriptor)
        return;
    packed = descriptor->state.tag;
    group = packed >> 5;
    if (group >= 2 || passing->spatial.speed >= 131 || !(passing->control.state.behavior_flags & 0x10))
        return;
    if (!group)
    {
        RIDER_ACTOR *other;
        XASSERT(actor_pool_state[0].allocation.reservation && (uint32)packed < actor_pool_state[0].capacity && (uint32)packed < RIDER_ACTOR_LIMIT);

        other = &rider_actors[packed];
        if (other->descriptor->finish_ticks)
            return;
    }
    if (!(random_next() & 7))
        race_audio_play_positioned_sound(passing->spatial.position.x, passing->spatial.position.z, 99 - (passing->descriptor.state.geometry_kind & 1), 0);
}

static uint32 check_oncoming(const PASSING_ACTOR_STATE *passing)
{
    uint32 players = cur_session->player_count;
    uint32 oncoming_found = 0;
    uint32 index;
    FUNCTION_MARKER(0x8009FCE4, "RASHCDG.BIN");
    XASSERT(passing);

    for (index = 0; index < players; ++index)
    {
        XASSERT(index < ((sizeof(rider_actor_roots.players)) / (sizeof(rider_actor_roots.players[0]))));

        const RIDER_ACTOR *player = rider_actor_roots.players[index];
        XASSERT(player);

        const RIDER_BODY_STATE *body = player->motion.body;
        rider_body_require(body);
        sint32 lateral_distance;
        if (!passing || body->mode >= 3 || player->motion.spatial.speed <= 0x280000 || player->motion.spatial.road_position.route_key != passing->spatial.road_position.route_key)
            continue;
        if (((sint32)(player->motion.spatial.road_position.direction ^ ((uint32)passing->spatial.road_position.direction))) >= 0)
            continue;
        if (player->motion.spatial.road_position.direction > 0 && ((sint32)player->motion.spatial.road_position.progress) >= ((sint32)passing->spatial.road_position.progress) || player->motion.spatial.road_position.direction < 0 && ((sint32)passing->spatial.road_position.progress) >= ((sint32)player->motion.spatial.road_position.progress))
            continue;
        if (player->motion.spatial.road_position.route_key == passing->spatial.road_position.route_key && (!(player->motion.spatial.road_position.route_key >> 16) || player->motion.spatial.route.state.segment_ref == passing->spatial.route.state.segment_ref))
            lateral_distance = player->motion.spatial.route.state.lateral - ((uint32)passing->spatial.route.state.lateral);
        else
            lateral_distance = vector3_dot_offset(player->motion.spatial.position.values, passing->spatial.world_basis.values, passing->spatial.position.values);
        if (((uint32)((sint32)(lateral_distance < 0 ? (0 - ((uint32)lateral_distance)) : (uint32)lateral_distance))) < passing->spatial.collision.half_width)
        {
            oncoming_found = 1;
            race_audio_play_throttled(index, passing->descriptor.state.geometry_kind & 1, passing->spatial.position.x, passing->spatial.position.z);
        }
    }

    return oncoming_found;
}

static uint32 choose_route_player(const ACTOR_SPATIAL *spatial)
{
    sint32 player_progress_delta;

    SESSION_STATE *race = cur_session;
    uint32 player_count = race->player_count;
    const RIDER_ACTOR *primary;
    const RIDER_ACTOR *secondary;
    uint32 player_idx;
    FUNCTION_MARKER(0x800A04B8, "RASHCDG.BIN");
    if (!(race->race_mode & 0x10))
        return 0;
    XASSERT(spatial);

    XASSERT(player_count <= sizeof(rider_actor_roots.players) / sizeof(rider_actor_roots.players[0]));

    primary = rider_actor_roots.primary;
    XASSERT(primary);

    secondary = rider_actor_roots.secondary;
    XASSERT(secondary);

    if (primary->motion.spatial.road_position.route_key == secondary->motion.spatial.road_position.route_key)
    {
        uint32 player_distances[2] = {0, 0};
        if (spatial->road_position.route_key != primary->motion.spatial.road_position.route_key)
            return 0;
        for (player_idx = 0; player_idx < player_count && player_idx < 2; ++player_idx)
        {
            const RIDER_ACTOR *player = rider_actor_roots.players[player_idx];
            XASSERT(player);

            player_distances[player_idx] = (player_progress_delta = spatial->road_position.progress - player->motion.spatial.road_position.progress, (uint32)((sint32)(player_progress_delta < 0 ? (0 - ((uint32)player_progress_delta)) : (uint32)player_progress_delta)));
        }

        return player_distances[1] < player_distances[0];
    }
    for (player_idx = 0; player_idx < player_count; ++player_idx)
    {
        const RIDER_ACTOR *player = rider_actor_roots.players[player_idx];
        XASSERT(player);

        if (spatial->road_position.route_key == player->motion.spatial.road_position.route_key)
            return player_idx;
    }

    return 0;
}

static uint32 update_braking(PASSING_ACTOR_STATE *passing, uint32 delta, uint32 force)
{
    uint32 junction_idx;
    uint32 junction_distance;
    uint8 behavior_flags;
    FUNCTION_MARKER(0x8009B4C0, "RASHCDG.BIN");
    XASSERT(passing);

    if (passing && ((uint16)(passing->spatial.road_position.route_key >> 16)) == 1)
    {
        uint32 behavior_mask = passing->control.state.behavior_flags & 0xBC;
        passing->control.state.behavior_flags = (uint8)behavior_mask;
        return behavior_mask;
    }
    uint32 behavior_mask = passing->control.state.behavior_flags & 0x40;
    if (behavior_mask)
        return behavior_mask;
    if (passing->spatial.speed < 131)
    {
        sint32 timer = passing->control.state.stopped_ticks;
        if (timer >= 0)
        {
            timer += delta;
            uint32 stop_timeout_reached = timer > 0x1FFFF;
            passing->control.state.stopped_ticks = timer;
            if (!stop_timeout_reached)
                return stop_timeout_reached;
            passing->spatial.motion_response.state.parameter = 0x26666;
            behavior_flags = passing->control.state.behavior_flags;
            passing->control.state.stopped_ticks = 0xFFFF0000;
            uint32 updated_behavior_flags = behavior_flags & 0xFC | 0x40;
            passing->control.state.behavior_flags = (uint8)updated_behavior_flags;
            return updated_behavior_flags;
        }
    }
    behavior_flags = passing->control.state.behavior_flags;
    if (behavior_flags & 1)
    {
        junction_distance = road_distance_to_junction(&passing->spatial.road_position, &junction_idx, 1);
        if (passing->spatial.speed < 131)
        {
            passing->control.state.stopped_ticks = 0;
            return junction_distance;
        }
        uint32 near_junction = ((sint32)junction_distance) < ((sint32)(2 * passing->spatial.collision.half_length));
        if (near_junction)
            passing->control.state.stopped_ticks = 0;
        return near_junction;
    }
    if (!force && !(behavior_flags & 2))
    {
        const ROAD_PIECE *road_piece = passing->spatial.route.state.piece_ref;
        XASSERT(road_piece);

        sint32 piece = road_piece->index;
        if (piece)
        {
            const ROAD_SUBRECORD *segment = passing->spatial.route.state.segment_ref;
            XASSERT(segment);

            sint32 last_piece = segment->piece_count - 1;
            if (piece != last_piece)
                return last_piece;
        }
    }
    if (((uint16)(passing->spatial.road_position.route_key >> 16)))
    {
        uint32 updated_behavior_flags = passing->control.state.behavior_flags & 0xFD;
        passing->control.state.behavior_flags = (uint8)updated_behavior_flags;
        return updated_behavior_flags;
    }
    junction_distance = road_distance_to_junction(&passing->spatial.road_position, &junction_idx, 1);
    if (junction_idx == UINT32_MAX)
        return 0xE0000;
    if (((sint32)junction_distance) > 0xEFFFF || passing->spatial.speed < 132)
        return 1;
    {
        sint32 speed = passing->spatial.speed;
        uint32 braking_acceleration;
        uint32 speed_sq;
        uint32 speed_sq_magnitude;
        sint32 double_junction_distance;
        uint32 negated_speed_sq_positive;
        passing->control.state.behavior_flags = (uint8)(passing->control.state.behavior_flags | 0x81);
        negated_speed_sq_positive = ((sint32)(0 - ((uint32)fixed_mul(speed, speed)))) > 0;
        double_junction_distance = junction_distance << 1;
        speed = passing->spatial.speed;
        speed_sq = (uint32)fixed_mul(speed, speed);
        speed_sq_magnitude = negated_speed_sq_positive ? (0 - speed_sq) : speed_sq;
        if (negated_speed_sq_positive)
        {
            if (double_junction_distance > 0)
                braking_acceleration = fixed_unsigned_ratio(speed_sq_magnitude, double_junction_distance);
            else
                braking_acceleration = 0 - fixed_unsigned_ratio(speed_sq_magnitude, 0 - ((uint32)double_junction_distance));
        }
        else
        {
            if (double_junction_distance > 0)
                braking_acceleration = 0 - fixed_unsigned_ratio(speed_sq_magnitude, double_junction_distance);
            else
                braking_acceleration = fixed_unsigned_ratio(speed_sq_magnitude, 0 - ((uint32)double_junction_distance));
        }
        passing->spatial.motion_response.state.parameter = braking_acceleration;
        return braking_acceleration;
    }
}

static const PASSING_ACTOR_STATE *find_ahead(const PASSING_ACTOR_STATE *passing)
{
    sint32 candidate_progress_delta;

    uint32 actor_idx = 0;
    const PASSING_ACTOR_STATE *nearest_ahead = NULL;
    sint32 nearest_distance = -65536;
    sint32 slot_countdown = (*actor_pools[3].last_idx);
    FUNCTION_MARKER(0x8009BA5C, "RASHCDG.BIN");
    XASSERT(passing);

    while (slot_countdown >= 0)
    {
        XASSERT(actor_idx < PASSING_ACTOR_LIMIT);

        const PASSING_ACTOR_STATE *candidate = &passing_actor_states[actor_idx];
        if (candidate->descriptor.state.tag && candidate->spatial.road_position.route_key == passing->spatial.road_position.route_key && ((sint32)(candidate->spatial.road_position.direction ^ ((uint32)passing->spatial.road_position.direction))) >= 0)
        {
            sint32 actor_progress = passing->spatial.road_position.progress;
            sint32 candidate_progress = candidate->spatial.road_position.progress;
            if (passing->spatial.road_position.direction > 0 && actor_progress < candidate_progress || passing->spatial.road_position.direction < 0 && candidate_progress < actor_progress)
            {
                sint32 progress_distance = (candidate_progress_delta = actor_progress - candidate_progress, (uint32)((sint32)(candidate_progress_delta < 0 ? (0 - ((uint32)candidate_progress_delta)) : (uint32)candidate_progress_delta)));
                if (nearest_distance < 0 || progress_distance < nearest_distance)
                {
                    nearest_distance = progress_distance;
                    nearest_ahead = candidate;
                }
            }
        }
        --slot_countdown;
        ++actor_idx;
    }

    return nearest_ahead;
}

static uint32 should_stop_for_target(const PASSING_ACTOR_STATE *passing)
{
    uint32 index = passing->control.state.rider_index;
    const ACTOR_SPATIAL *target;
    sint32 delta;
    FUNCTION_MARKER(0x800A05D4, "RASHCDG.BIN");
    if (((sint32)index) >= ((sint32)actor_pool_state[0].active_count))
        return 0;
    XASSERT(actor_pool_state[0].allocation.reservation && index < actor_pool_state[0].capacity && index < RIDER_ACTOR_LIMIT);

    const RIDER_ACTOR *rider = &rider_actors[index];
    const RIDER_BODY_STATE *body = rider_body_require(rider->motion.body);
    target = body->mode >= 3 ? &body->spatial : &rider->motion.spatial;
    if (passing->spatial.road_position.route_key != target->road_position.route_key)
        return 0;
    delta = target->road_position.progress - passing->spatial.road_position.progress;
    if (passing->spatial.road_position.route_key >> 16 == 1)
        return ((uint32)((sint32)(delta < 0 ? (0 - ((uint32)delta)) : (uint32)delta))) <= 196607;
    if (((sint32)((uint32)delta ^ passing->spatial.road_position.direction)) >= 0)
        return 0;
    if (((uint32)((sint32)(delta < 0 ? (0 - ((uint32)delta)) : (uint32)delta))) > 786432 || ((sint32)passing->spatial.road_position.progress) <= 196607)
        return 1;
    return ((sint32)(road_route_length(&passing->spatial.route) - 196608)) < ((sint32)passing->spatial.road_position.progress);
}

static sint32 estimate_peer_time(const ACTOR_SPATIAL *peer, const ACTOR_DESCRIPTOR *descriptor, const RIDER_ACTOR *candidate_rider, const PASSING_ACTOR_STATE *passing)
{
    sint32 separation;
    sint32 orientation;
    sint32 relative_speed;
    sint32 threshold;
    sint32 sign;
    sint32 orientation_abs;
    uint32 perpendicular;
    sint32 diagonal;
    FUNCTION_MARKER(0x800BF0F8, "RASHCDG.BIN");
    XASSERT(passing);

    XASSERT(peer && descriptor);

    if (peer->road_position.route_key == passing->spatial.road_position.route_key && (!(peer->road_position.route_key >> 16) || peer->route.state.segment_ref == passing->spatial.route.state.segment_ref))
    {
        separation = peer->route.state.lateral - ((uint32)passing->spatial.route.state.lateral);
        if (((sint32)((uint32)passing->spatial.road_position.direction)) < 0)
            separation = 0 - ((uint32)separation);
    }
    else
        separation = vector3_dot_offset(peer->position.values, passing->spatial.world_basis.values, passing->spatial.position.values);
    if (candidate_rider)
    {
        const RIDER_ACTOR *linked = candidate_rider->motion.paired_rider;
        if (linked)
        {
            uint32 same_direction = ((sint32)(peer->road_position.direction ^ ((uint32)passing->spatial.road_position.direction))) >= 0;
            if (same_direction == ((uint32)separation) >> 31)
            {
                uint32 combined_radius = peer->collision.half_width + linked->motion.spatial.collision.half_width;
                separation = (same_direction ? (separation + combined_radius) : (separation - combined_radius));
            }
        }
    }
    sign = separation >> 31;
    separation = separation + ((uint32)sign) ^ sign;
    orientation = vector3_dot((peer->world_basis.values + 6), (passing->spatial.world_basis.values + 6));
    sign = orientation >> 31;
    orientation_abs = orientation + ((uint32)sign) ^ sign;
    perpendicular = orientation_abs < 0x4000;
    diagonal = !perpendicular && orientation_abs <= 0xDDB1;
    {
        sint32 diagonal_extent = 3 * (peer->collision.half_width + peer->collision.half_length);
        diagonal_extent = ((sint32)(((uint32)diagonal_extent) + ((diagonal_extent < 0) ? 3 : 0))) >> 2;
        threshold = peer->collision.half_width + ((0 - (uint32)diagonal) & diagonal_extent - peer->collision.half_width) + ((0 - perpendicular) & peer->collision.half_length - peer->collision.half_width) + passing->spatial.collision.half_width;
    }
    if (separation > threshold)
        return 0x7FFF0000;
    relative_speed = passing->spatial.speed;
    if ((uint32)(descriptor->state.tag >> 5) < 4 && !perpendicular)
        relative_speed = ((orientation >= 0) ? (relative_speed - (uint32)peer->speed) : (relative_speed + (uint32)peer->speed));
    if ((passing->spatial.speed || peer->speed) && relative_speed < 131)
        return 0x7FFF0000;
    separation = vector3_dot_offset(peer->position.values, (passing->spatial.world_basis.values + 6), passing->spatial.position.values);
    if (descriptor->state.tag >> 5)
        separation -= 2 * passing->spatial.collision.half_length + peer->collision.half_length;
    else
        separation -= passing->spatial.collision.half_length;
    if (separation < 0)
    {
        sign = separation >> 31;
        return (((sint32)passing->spatial.collision.half_length) < (sint32)(separation + ((uint32)sign) ^ sign)) ? 0x7FFF0000 : separation;
    }
    if (relative_speed < 132)
        return separation;
    return fixed_unsigned_ratio(separation, relative_speed);
}

static uint32 update_lane(PASSING_ACTOR_STATE *passing, uint32 tick_delta)
{
    sint32 ahead_progress_delta;

    uint32 nearest_id;
    uint32 junction_distance = 0;
    uint32 route_change_ticks;
    uint32 player_index;
    RIDER_ACTOR *player;
    CAMERA *player_camera;
    sint32 facing_dot;
    sint32 player_progress_delta;
    sint16 lane_count;
    FUNCTION_MARKER(0x8009B728, "RASHCDG.BIN");
    XASSERT(passing);

    if (passing->control.state.contact_flags & 1)
        return 0x80060000;
    route_change_ticks = session_state.race_control.route_change_ticks + tick_delta;
    session_state.race_control.route_change_ticks = route_change_ticks;
    if (route_change_ticks <= 0x20000)
        return 0;
    if (((sint32)((uint32)passing->spatial.motion_response.state.parameter)) > 0 && passing->spatial.speed > 0)
        return passing->spatial.speed;
    player_index = choose_route_player(&passing->spatial);
    XASSERT(player_index < ((sizeof(rider_actor_roots.players)) / (sizeof(rider_actor_roots.players[0]))));

    player = rider_actor_roots.players[player_index];
    XASSERT(player);

    XASSERT(player_index < CAMERA_COUNT);

    player_camera = &cameras[player_index];
    facing_dot = ((uint32)fixed_mul(passing->spatial.position.x - player_camera->spatial.position.x, player_camera->spatial.world_basis.values[6] * 16));
    facing_dot = facing_dot + ((uint32)fixed_mul(passing->spatial.position.y - player_camera->spatial.position.y, player_camera->spatial.world_basis.values[7] * 16));
    facing_dot = facing_dot + ((uint32)fixed_mul(passing->spatial.position.z - player_camera->spatial.position.z, player_camera->spatial.world_basis.values[8] * 16));
    if (facing_dot >= 0 && passing->spatial.speed >= 132 && !(passing->spatial.road_position.route_key >> 16) && passing->spatial.road_position.route_key == player->motion.spatial.road_position.route_key && !(passing->control.state.behavior_flags & 0x13))
    {
        player_progress_delta = passing->spatial.road_position.progress - player->motion.spatial.road_position.progress;
        if (((uint32)((sint32)(player_progress_delta < 0 ? (0 - ((uint32)player_progress_delta)) : (uint32)player_progress_delta))) >= 0x280000 && ((uint32)((sint32)(player_progress_delta < 0 ? (0 - ((uint32)player_progress_delta)) : (uint32)player_progress_delta))) <= 0x500000 && passing->spatial.surface_contact.state.first_surface_ref)
        {
            const ROAD_SURFACE_DATA *surface = passing->spatial.surface_contact.state.first_surface_ref;
            lane_count = surface->profiles[(((sint32)((uint32)passing->spatial.road_position.direction)) > 0) ? 1 : 0].material;
            if (lane_count >= 2)
                junction_distance = road_distance_to_junction(&passing->spatial.road_position, &nearest_id, 1);
            if (lane_count >= 2 && junction_distance > 0x640000)
            {
                const PASSING_ACTOR_STATE *nearest = find_ahead(passing);
                if (!nearest || (ahead_progress_delta = nearest->spatial.road_position.progress - passing->spatial.road_position.progress, (uint32)((sint32)(ahead_progress_delta < 0 ? (0 - ((uint32)ahead_progress_delta)) : (uint32)ahead_progress_delta))) > 0x190000)
                {
                    if ((random_next() & 0x64) < 0x28)
                    {
                        uint8 lane_side = passing->control.state.lane_side;
                        if (lane_count >= 3)
                        {
                            if (lane_side == 2)
                                lane_side = (((uint16)((uint16)(passing->spatial.road_position.progress >> 16))) & 1) ? 3 : 1;
                            else
                                lane_side = 2;
                        }
                        else if (lane_side != 2)
                        {
                            lane_side ^= 3;
                        }
                        passing->control.state.lane_side = lane_side;
                        (void)(passing->control.state.contact_flags |= (uint32)3, 1);
                    }
                }
            }
        }
    }
    session_state.race_control.route_change_ticks = 0;
    return 0x80060000;
}

static const ACTOR_SPATIAL *find_contact(PASSING_ACTOR_STATE *passing, const ACTOR_DESCRIPTOR **descriptor_out)
{
    uint16 candidates[16];
    uint16 selected = 224;
    const ACTOR_SPATIAL *selected_peer = NULL;
    const ACTOR_DESCRIPTOR *selected_descriptor = NULL;
    sint32 best_time = 655360;
    uint32 count;
    uint32 index;
    uint8 flags;
    FUNCTION_MARKER(0x800BE7D8, "RASHCDG.BIN");
    XASSERT(passing && descriptor_out);

    *descriptor_out = NULL;
    count = 16;
    collision_query_neighbors(candidates, &count, passing->spatial.position.values, 3955095, 59, passing->descriptor.state.tag);
    for (index = 0; index < count; ++index)
    {
        uint16 candidate = candidates[index];
        uint32 slot = candidate & 31;
        const ACTOR_SPATIAL *peer;
        const ACTOR_DESCRIPTOR *descriptor;
        const RIDER_ACTOR *candidate_rider = NULL;
        switch ((uint32)(candidate >> 5))
        {
            case 0:
                XASSERT(slot < RIDER_ACTOR_LIMIT && slot < actor_pool_state[0].capacity && actor_pool_state[0].allocation.reservation);

                peer = &rider_actors[slot].motion.spatial;
                descriptor = &rider_actors[slot].motion.descriptor;
                candidate_rider = &rider_actors[slot];
                break;
            case 1:
                XASSERT(slot < RIDER_ACTOR_LIMIT && slot < actor_pool_state[1].capacity && actor_pool_state[1].allocation.reservation);

                peer = &rider_body_states[slot].spatial;
                descriptor = &rider_body_states[slot].descriptor;
                break;
            case 2:
                XASSERT(slot < AMBIENT_ACTOR_LIMIT && actor_pool_state[2].allocation.reservation);

                peer = &ambient_actor_states[slot].spatial;
                descriptor = &ambient_actor_states[slot].descriptor;
                break;
            case 3:
                XASSERT(slot < PASSING_ACTOR_LIMIT);

                peer = &passing_actor_states[slot].spatial;
                descriptor = &passing_actor_states[slot].descriptor;
                break;
            case 4:
                XASSERT(slot < ARENA_FORWARD_ACTOR_COUNT && actor_pool_state[4].allocation.arena);

                peer = &arena_forward_actors[slot].spatial;
                descriptor = &arena_forward_actors[slot].descriptor;
                break;
            case 5:
                XASSERT(slot < ARENA_REVERSE_ACTOR_COUNT && actor_pool_state[5].allocation.arena);

                peer = &arena_reverse_actors[slot].spatial;
                descriptor = &arena_reverse_actors[slot].descriptor;
                break;
            case 6:
                /* The estimator expects the ordinary actor layout, not compact storage */
                XASSERT(0);

            default:
                XASSERT(0);
        }
        sint32 candidate_time = estimate_peer_time(peer, descriptor, candidate_rider, passing);
        if (candidate_time < best_time)
        {
            best_time = candidate_time;
            selected = candidate;
            selected_peer = peer;
            selected_descriptor = descriptor;
        }
    }

    flags = passing->control.state.behavior_flags;
    if (selected == 224)
    {
        if (flags & 0x30)
            passing->spatial.motion_response.state.parameter = 0x26666;
        passing->control.state.behavior_flags = (uint8)(flags & 0xCF);
        return 0;
    }
    {
        const ACTOR_SPATIAL *peer = selected_peer;
        const ACTOR_DESCRIPTOR *descriptor = selected_descriptor;
        XASSERT(peer && descriptor);

        if (passing->spatial.speed >= 132)
        {
            sint32 speed = passing->spatial.speed;
            sint32 braking_time = (uint32)best_time - fixed_signed_ratio(2 * passing->spatial.collision.half_length, speed);
            if (braking_time >= 3276)
                passing->spatial.motion_response.state.parameter = 0u - fixed_signed_ratio(speed, braking_time);
            else
            {
                passing->spatial.motion_response.state.parameter = 0;
                passing->spatial.speed = 0;
            }
        }
        if (!(flags & 0x10))
        {
            flags |= 0x80;
            passing->control.state.behavior_flags = flags;
        }
        passing->control.state.behavior_flags = (uint8)(flags | 0x10);
        *descriptor_out = descriptor;
        return peer;
    }
}

void passing_actor_update_all(uint32 delta)
{
    sint32 lateral_error;

    sint32 signed_lateral;

    VEC3 route_point;
    sint32 remaining = (*actor_pools[3].last_idx);
    uint32 slot = 0;
    FUNCTION_MARKER(0x8009A298, "RASHCDG.BIN");
    while (remaining >= 0)
    {
        XASSERT(slot < PASSING_ACTOR_LIMIT);

        PASSING_ACTOR_STATE *passing = &passing_actor_states[slot];
        uint16 participation;
        uint32 player_controlled = 0;
        uint32 movement_flags = 0;
        const ROAD_PIECE *prev_piece;
        const ROAD_PIECE *new_piece;
        sint32 prev_progress;
        uint16 prev_path;
        sint32 travel;
        if (!passing->descriptor.state.tag || !validate_route(passing))
            goto next_actor;
        (participation = ((uint16)actor_update_road_presence(&passing->spatial, &passing->descriptor)), passing->spatial.participation_flags.word = passing->spatial.participation_flags.word & 0xFFFF0000 | participation);
        if (!((sint16)((uint16)passing->spatial.participation_flags.word)))
            goto detach_actor;
        passing->spatial.previous_position = passing->spatial.position;
        if (cur_session->race_mode & 1 && !passing->descriptor.state.geometry_kind)
        {
            player_controlled = 1;
            if (should_stop_for_target(passing))
            {
                passing->spatial.motion_response.state.parameter = 0;
                passing->spatial.speed = 0;
            }
        }
        if (((uint32)(cur_session->mission_phase - 1)) < 2)
        {
            if (passing->descriptor.state.geometry_kind && passing->descriptor.state.geometry_kind != 15)
            {
                RIDER_ACTOR *primary = rider_actor_roots.primary;
                XASSERT(primary);

                if (!primary->descriptor->finish_ticks)
                {
                    sint32 position = passing->spatial.road_position.progress - (((uint32)race_rules_checkpoint_progress(1)) << 16);
                    if (((sint32)(passing->spatial.road_position.direction ^ mission_placements.travel_direction)) < 0)
                    {
                        if (position > 0 && position <= 5898239)
                            passing->spatial.motion_response.state.parameter = -157286;
                    }
                    else if (position > -1310720 && position <= 2621439)
                    {
                        passing->spatial.motion_response.state.parameter = -157286;
                    }
                }
            }
            else if (passing->spatial.speed < 131 && ((sint32)((uint32)passing->spatial.motion_response.state.parameter)) < 131)
            {
                passing->spatial.motion_response.state.parameter = 0;
                passing->spatial.speed = 0;
                goto next_actor;
            }
        }
        {
            sint32 speed = passing->spatial.speed + ((uint32)fixed_mul(passing->spatial.motion_response.state.parameter, delta));
            sint32 maximum = 0x141DDD;
            passing->spatial.speed = speed;
            if (speed < 0)
            {
                passing->spatial.motion_response.state.parameter = 0;
                passing->spatial.speed = 0;
            }
            else if (!player_controlled && passing->control.state.behavior_flags & 8 && speed > 585944)
            {
                passing->spatial.speed = 585944;
                passing->spatial.motion_response.state.parameter = 0;
            }
            else
            {
                if (player_controlled)
                {
                    sint32 target_speed = fixed_signed_ratio(10223616, race_rules.outcome_speed_blend_ticks[cur_session->difficulty]);
                    RIDER_ACTOR *primary = rider_actor_roots.primary;
                    XASSERT(primary);

                    uint32 other_index = (primary->descriptor->kind_flags & 15) != 2;
                    RIDER_ACTOR *other = rider_actor_roots.players[other_index];
                    if (other)
                    {
                        sint32 speed_difference = target_speed - (uint32)other->motion.spatial.speed;
                        maximum = (speed_difference > 0xFFFF) ? speed_difference : 0x10000;
                    }
                }
                if (passing->spatial.speed >= maximum)
                {
                    passing->spatial.speed = maximum;
                    passing->spatial.motion_response.state.parameter = 0;
                }
            }
        }
        prev_piece = passing->spatial.route.state.piece_ref;
        prev_progress = passing->spatial.route.state.progress;
        prev_path = ((uint16)(passing->spatial.road_position.route_key >> 16));
        travel = ((uint32)fixed_mul(delta, passing->spatial.speed));
        new_piece = road_advance_route(&passing->descriptor, &passing->spatial, &passing->spatial.route, travel);
        if (prev_piece == new_piece)
        {
            if (passing->spatial.road_position.direction > 0)
            {
                XASSERT(prev_piece != NULL);
                XASSERT(prev_piece);

                if (travel >= (sint32)(prev_piece->length - prev_progress))
                    goto invalidate_actor;
            }
            else if (passing->spatial.road_position.direction < 0 && travel >= prev_progress)
                goto invalidate_actor;
        }
        else
        {
            XASSERT(new_piece != NULL);
            XASSERT(new_piece);

            sint32 alignment = vector3_dot(new_piece->tangent, passing->spatial.direction.values);
            uint32 index;
            for (index = 0; index < 3; ++index)
            {
                uint16 tangent = new_piece->tangent[index];
                uint16 normal = new_piece->normal[index];
                passing->spatial.world_basis.values[6 + index] = tangent;
                passing->spatial.world_basis.values[index] = normal;
                passing->spatial.direction.values[index] = tangent;
            }

            if (alignment < 0)
            {
                movement_flags |= 2;
                for (index = 0; index < 3; ++index)
                {
                    passing->spatial.world_basis.values[6 + index] = ((uint16)-passing->spatial.world_basis.values[6 + index]);
                    passing->spatial.world_basis.values[index] = ((uint16)-passing->spatial.world_basis.values[index]);
                    passing->spatial.direction.values[index] = ((uint16)-passing->spatial.direction.values[index]);
                }
            }
            for (index = 0; index < 3; ++index)
            {
                passing->spatial.world_basis.values[3 + index] = ((uint16)-new_piece->side_axis[index]);
            }

            {
                uint32 angle = fixed_atan2_angle(passing->spatial.world_basis.values[6] * 16, passing->spatial.world_basis.values[8] * 16);
                sint32 angle_idx = angle & 0xFFF;
                passing->spatial.collision.heading = angle;
                passing->spatial.collision.heading_cosine = ((sint16)rcos(angle_idx)) * 16;
                passing->spatial.collision.heading_sine = ((sint16)rsin(angle_idx)) * 16;
            }
        }
        if (!validate_route(passing))
            goto next_actor;
        {
            const sint16 route_direction[3] = {(uint16)passing->spatial.direction.x, (uint16)passing->spatial.direction.y, (uint16)passing->spatial.direction.z};
            const ROAD_ROUTE route_record = passing->spatial.route;
            ROAD_POSITION updated_position = passing->spatial.road_position;
            road_route_update_position(route_direction, &route_record, &updated_position);
            passing->spatial.road_position = updated_position;
        }
        {
            uint32 hint = road_find_junction_hint(&passing->spatial);
            road_refresh_contact(&passing->spatial, &passing->descriptor, 0, 0, hint);
            road_refresh_selection(&passing->spatial, 0, hint);
        }
        road_update_environment_flags(&passing->model.flags, &passing->descriptor, &passing->spatial, &passing->model);
        road_sync_intersection(&passing->spatial, &passing->descriptor, 1, NULL);
        passing->spatial.race_progress = road_compute_distance(&passing->spatial, &passing->descriptor);
        XASSERT(new_piece != NULL);
        XASSERT(new_piece);

        vector3_add_scaled(new_piece->origin.values, new_piece->tangent, passing->spatial.route.state.progress, route_point.values);
        {
            sint32 lane_sign_sample = lane_offset(passing);
            sint32 lane_offset_sample = lane_offset(passing);
            sint32 lane_mask_sample = lane_offset(passing);
            sint32 target_offset = (lane_sign_sample >> 31) + ((uint32)lane_offset_sample) ^ lane_mask_sample >> 31;
            sint32 lateral_offset = passing->spatial.route.state.lateral;
            if (((sint8)passing->control.state.lane_side) < 0)
                target_offset = -target_offset;
            lateral_offset = (lateral_offset < 0 ? (0 - ((uint32)lateral_offset)) : (uint32)lateral_offset);
            if (target_offset != lateral_offset)
            {
                sint32 speed = passing->spatial.speed;
                sint32 lateral_rate = fixed_signed_ratio(speed, ((passing->control.state.behavior_flags & 0x10 && speed >= 132) ? 327680 : 655360));
                sint32 lateral_step = ((uint32)fixed_mul(delta, lateral_rate));
                uint32 remaining_offset = (lateral_error = target_offset - ((uint32)lateral_offset), (uint32)((sint32)(lateral_error < 0 ? (0 - ((uint32)lateral_error)) : (uint32)lateral_error)));
                if (((uint32)((sint32)(lateral_step < 0 ? (0 - ((uint32)lateral_step)) : (uint32)lateral_step))) > remaining_offset)
                    lateral_step = remaining_offset;
                lateral_offset = (lateral_offset >= target_offset) ? ((sint32)(((uint32)lateral_offset) - ((uint32)lateral_step))) : ((sint32)(((uint32)lateral_offset) + ((uint32)lateral_step)));
                passing->spatial.route.state.lateral = lateral_offset;
                movement_flags |= 2;
                if (passing->control.state.contact_flags & 2 && ((uint32)((sint32)(lateral_step < 0 ? (0 - ((uint32)lateral_step)) : (uint32)lateral_step))) >= 4097)
                    movement_flags |= 4;
            }
            if (!(movement_flags & 4))
                (void)(passing->control.state.contact_flags &= (uint32)0xFD, 1);
            if (movement_flags & 2 || prev_path != ((uint16)(passing->spatial.road_position.route_key >> 16)))
            {
                sint32 route_offset = (signed_lateral = passing->spatial.route.state.lateral, (uint32)((sint32)(signed_lateral < 0 ? (0 - ((uint32)signed_lateral)) : (uint32)signed_lateral)));
                if (((sint32)((uint32)passing->spatial.road_position.direction)) <= 0)
                    route_offset = -route_offset;
                passing->spatial.route.state.lateral = route_offset;
            }
            if (((sint8)passing->control.state.lane_side) < 0)
                passing->spatial.route.state.lateral = 0u - passing->spatial.route.state.lateral;
        }
        vector3_add_scaled(route_point.values, new_piece->normal, passing->spatial.route.state.lateral, passing->spatial.position.values);
        movement_flags |= check_oncoming(passing);
        {
            const ACTOR_DESCRIPTOR *contact_descriptor;
            const ACTOR_SPATIAL *contact = find_contact(passing, &contact_descriptor);
            if (contact && passing->control.state.behavior_flags & 0x10)
            {
                if (!(movement_flags & 1))
                    warn_peer(passing, contact_descriptor);
                if (peer_occluded(passing, contact, contact_descriptor))
                    goto invalidate_actor;
            }
        }
        {
            if (passing->spatial.speed < ((sint32)((0x141DDDu << player_controlled) >> 1)) && !(passing->control.state.behavior_flags & 0x11))
                passing->spatial.motion_response.state.parameter = 0x26666;
        }
        update_braking(passing, delta, prev_piece != new_piece);
        (void)(passing->control.state.behavior_flags &= (uint32)0x7F, 1);
        actor_update_bounds(&passing->spatial, &passing->descriptor, NULL);
        update_lane(passing, delta);
        goto next_actor;
    invalidate_actor:
        passing->spatial.participation_flags.word = passing->spatial.participation_flags.word & 0xFFFF0000 | ((uint16)0);

    detach_actor:
        actor_pool_release(&passing->descriptor, 3);

    next_actor:
        --remaining;

        ++slot;
    }
}
