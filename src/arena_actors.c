#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "actors.h"
#include "geometry.h"
#include "model.h"
#include "common.h"
#include "track_map.h"
#include "arena_actors.h"
#include "rider.h"
#include "scene_resources.h"
#include "road_route.h"
#include "session.h"
#include "environment.h"
#include "collision.h"
#include "race_audio.h"
#include "psx.h"

static void claim_road_slot(uint32 slot, uint32 pool);
static uint32 arena_update_world_basis(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, const ARENA_CONTACT_MOTION *contact_motion);

enum
{
    ARENA_FORWARD_ACTOR_STRIDE = 596,
    ARENA_REVERSE_ACTOR_STRIDE = 452,
    ARENA_INTERSECTION_OFFSET = 428
};

ARENA_ACTOR arena_forward_actors[ARENA_FORWARD_ACTOR_COUNT];
ARENA_ACTOR arena_reverse_actors[ARENA_REVERSE_ACTOR_COUNT];

static uint32 set_placement_basis(const SCENE_PLACEMENT *config, ACTOR_SPATIAL *spatial);
static void rotate_contact_vectors(sint16 left[3], sint16 right[3], sint32 angle);
static void rebuild_contact_basis(ACTOR_SPATIAL *spatial);
static uint32 find_penetrating_contact_point(const VEC3 *points, const sint16 normal[3], const sint32 *origin, uint32 *distance);

static uint32 set_placement_basis(const SCENE_PLACEMENT *config, ACTOR_SPATIAL *spatial)
{
    uint32 flags = config->orientation_flags_le;
    uint32 orientation_override = flags & 2;
    uint32 i;
    sint16 *basis = spatial->world_basis.values;
    FUNCTION_MARKER(0x800A3F14, "RASHCDG.BIN");
    if (flags & 1)
    {
        const ROAD_PIECE *piece = spatial->route.state.piece_ref;
        XASSERT(piece);

        for (i = 0; i < 3; ++i)
        {
            basis[i] = piece->normal[i];
        }
        for (i = 0; i < 3; ++i)
        {
            basis[3 + i] = piece->side_axis[i];
        }
        for (i = 0; i < 3; ++i)
        {
            basis[6 + i] = piece->tangent[i];
        }
        for (i = 0; i < 3; ++i)
        {
            basis[3 + i] = (uint16)-basis[3 + i];
        }
    }
    else
    {
        for (i = 0; i < 9; ++i)
        {
            basis[i] = (i == 0 || i == 4 || i == 8) ? 0x1000 : 0;
        }
    }
    if (flags & 2)
    {
        for (i = 0; i < 3; ++i)
        {
            basis[6 + i] = config->orientation_le[i];
        }
        if (flags & 1)
        {
            vector3_cross_short_saturated(basis + 3, basis + 6, basis);
            return vector3_normalize(basis);
        }
        basis[0] = config->orientation_le[2];
        uint32 basis_axis0_z = -(uint16)config->orientation_le[0];
        basis[2] = (uint16)basis_axis0_z;
        return basis_axis0_z;
    }
    return orientation_override;
}

uint32 arena_actor_init_from_placement(const SCENE_PLACEMENT *config, ARENA_ACTOR *arena, uint32 kind, const RIDER_ACTOR *src_rider)
{
    ROAD_ROUTE route_geometry;
    ROAD_POSITION initial_position;
    const ROAD_BLOCK *road_block;
    uint32 placement_failed = 1;
    FUNCTION_MARKER(0x800A07D0, "RASHCDG.BIN");
    XASSERT(arena && ((kind == 4u) || (kind == 5u)));

    claim_road_slot(arena->descriptor.state.tag & 31, kind);
    ACTOR_SPATIAL *spatial = &arena->spatial;
    spatial->surface_contact.state.flags = 0;
    initial_position.route_key = config->route_key_le;
    initial_position.direction = ((sint16)config->direction_le);
    initial_position.progress = config->progress_le;
    road_block = road_select_actor_block(NULL, NULL, &initial_position);
    uint32 route_geometry_found = 0;
    if (road_block)
    {
        route_geometry_found = road_route_from_block_position(road_block, &initial_position, &route_geometry);
    }
    if (road_block && route_geometry_found)
    {
        ROAD_ROUTE *actor_route = &spatial->route;
        const ROAD_PIECE *piece;
        uint32 active_flags;
        *actor_route = route_geometry;
        spatial->position.x = config->position_le[0];
        spatial->position.y = config->position_le[1];
        spatial->position.z = config->position_le[2];
        piece = spatial->route.state.piece_ref;
        road_piece_coordinates(spatial->position.values, piece, (uint32 *)&spatial->route.state.lateral, (uint32 *)&spatial->route.state.progress);
        model_select_geometry(&arena->model, 6, config->selector_le, 0);
        {
            uint32 collision_dimensions[3];
            uint32 shape_type;
            uint32 dimensions_status = model_get_dimensions(&arena->model, config->selector_le, collision_dimensions);
            XASSERT(dimensions_status == 0);
            XASSERT(!(dimensions_status));

            shape_type = arena->descriptor.state.tag >> 5;
            if (shape_type - 1 < 2)
            {
                spatial->collision.height = collision_dimensions[0] << 1;
                spatial->collision.half_length = collision_dimensions[1];
                spatial->collision.half_width = collision_dimensions[2];
            }
            else
            {
                spatial->collision.half_width = collision_dimensions[0];
                spatial->collision.height = collision_dimensions[1] << 1;
                spatial->collision.half_length = collision_dimensions[2];
                if (!shape_type)
                {
                    uint32 shape_height = spatial->collision.height;
                    if (arena->descriptor.state.geometry_kind >= 18)
                    {
                        spatial->collision.height = (sint32)(11 * shape_height) / 16;
                    }
                    else
                    {
                        shape_height = ((sint32)((2u * (arena->descriptor.state.geometry_kind < 9 || cur_session->difficulty == 2) + 9) * shape_height)) / 8;
                        spatial->collision.height = shape_height;
                        if (arena->descriptor.state.tag < cur_session->player_count)
                            spatial->collision.height = shape_height - 4096;
                    }
                }
            }
        }
        set_placement_basis(config, spatial);
        {
            const sint16 route_direction[3] = {(uint16)spatial->world_basis.values[6], (uint16)spatial->world_basis.values[7], (uint16)spatial->world_basis.values[8]};
            const ROAD_ROUTE route_snapshot = *actor_route;
            ROAD_POSITION updated_position = spatial->road_position;
            road_route_update_position(route_direction, &route_snapshot, &updated_position);
            spatial->road_position = updated_position;
        }
        spatial->road_position.direction = initial_position.direction;
        road_sync_intersection(spatial, (&arena->descriptor), 0, src_rider ? &src_rider->motion.spatial.intersection : NULL);
        spatial->race_progress = road_compute_distance(spatial, (&arena->descriptor));
        arena->descriptor.state.geometry_kind = config->selector_le;
        spatial->participation_flags.parts.placement_flags = config->participation_flags_le;
        active_flags = actor_update_road_presence(spatial, (&arena->descriptor));
        spatial->participation_flags.parts.active_flags = (uint16)active_flags;
        if (active_flags << 16 != 0)
        {
            uint32 lateral_offset;
            uint32 heading_angle;
            road_refresh_contact(spatial, (&arena->descriptor), 1, 0, 0xFFFFFFFF);
            placement_failed = 0;
            piece = spatial->route.state.piece_ref;
            lateral_offset = vector3_dot_offset(spatial->position.values, piece->side_axis, piece->origin.values);
            vector3_add_scaled(spatial->position.values, piece->side_axis, 0 - lateral_offset, spatial->position.values);
            actor_update_bounds(spatial, (&arena->descriptor), NULL);
            heading_angle = fixed_atan2_angle(((uint32)spatial->world_basis.values[6]) << 4, ((uint32)spatial->world_basis.values[8]) << 4);
            spatial->collision.heading = heading_angle;
            spatial->collision.heading_cosine = ((uint32)((sint16)rcos(heading_angle & 0xFFF))) << 4;
            arena->descriptor.state.scene_id = 0xFFFFFFFF;
            spatial->collision.heading_sine = ((uint32)((sint16)rsin(heading_angle & 0xFFF))) << 4;
        }
    }
    if (placement_failed)
        actor_pool_release((&arena->descriptor), kind);
    return placement_failed ^ 1;
}

uint32 arena_forward_spawn_from_placement(const SCENE_PLACEMENT *config, const RIDER_ACTOR *src_rider)
{
    ARENA_ACTOR *arena = NULL;
    uint32 current = actor_pool_state[4].first_free;
    uint32 maximum = actor_pool_state[4].last_idx;
    FUNCTION_MARKER(0x800A2630, "RASHCDG.BIN");
    if (((sint32)current) < ((sint32)maximum) || actor_arena.free_bytes >= 596)
    {
        XASSERT((uint32)current < ARENA_FORWARD_ACTOR_COUNT && actor_pool_state[4].allocation.arena);

        uint32 next = current + 1;
        uint32 secondary = actor_arena.first_transform;
        uint32 secondary_next = secondary + 1;
        while (((sint32)next) < ((sint32)(maximum + 1)))
        {
            XASSERT((uint32)next < ARENA_FORWARD_ACTOR_COUNT);

            if (!arena_forward_actors[next].descriptor.state.tag)
                break;
            ++next;
        }

        actor_pool_state[4].first_free = next;
        arena = &arena_forward_actors[current];
        arena->descriptor.state.tag = (uint16)(current + 128);
        MODEL_TRANSFORM_RANGE shared = model_transform_shared_range(0);
        while (((sint32)secondary_next) < 18 && model_transform_piece(&shared, secondary_next))
        {
            ++secondary_next;
        }

        actor_arena.first_transform = secondary_next;
        arena->model.transforms = model_transform_shared_range(secondary);
        actor_pool_state[4].active_count += 1;
        if (((sint32)maximum) < ((sint32)current))
        {
            actor_pool_state[4].last_idx = current;
            actor_arena.free_bytes -= 596;
        }
    }
    if (!arena || !arena_actor_init_from_placement(config, arena, 4, src_rider))
        return 0;
    {
        ACTOR_SPATIAL *spatial = &arena->spatial;
        ARENA_CONTACT_MOTION *contact_motion = &arena->contact_motion;
        sint32 scale = ((uint32)fixed_mul(spatial->collision.height, ((uint32)fixed_mul(spatial->collision.half_length, spatial->collision.half_width)))) << 9;
        uint32 i;
        if (scale > 0x800000)
            scale = 0x800000;
        spatial->mass = scale;
        spatial->collision.origin = spatial->position;
        for (i = 0; i < 9; ++i)
        {
            spatial->collision.basis.values[i] = spatial->world_basis.values[i];
        }

        spatial->speed = 0;
        contact_motion->flags = 0;
        contact_motion->phase = 0;
        spatial->direction.x = spatial->world_basis.values[6];
        spatial->direction.y = spatial->world_basis.values[7];
        spatial->direction.z = spatial->world_basis.values[8];
        road_refresh_selection(spatial, 1, 0xFFFFFFFF);
        quaternion_from_matrix(spatial->world_basis.values, &contact_motion->rotation.blend.cur);
    }
    return 1;
}

void arena_step_forward_motion(sint32 delta)
{
    FUNCTION_MARKER(0x800A2898, "RASHCDG.BIN");
    sint32 count = (*actor_pools[4].last_idx);
    uint32 index = 0;
    while ((count--) >= 0)
    {
        XASSERT(index < ARENA_FORWARD_ACTOR_COUNT && actor_pool_state[4].allocation.arena);

        ARENA_ACTOR *road_arena = &arena_forward_actors[index];
        ACTOR_SPATIAL *spatial = &road_arena->spatial;
        ARENA_CONTACT_MOTION *contact_motion = &road_arena->contact_motion;
        if (road_arena->descriptor.state.tag)
        {
            if (((uint16)spatial->participation_flags.word) && spatial->speed > 0)
            {
                uint32 alternate = contact_motion->flags >> 1 & 1;
                sint32 *position = alternate ? contact_motion->position.values : spatial->collision.origin.values;
                uint32 collision;
                spatial->previous_position = spatial->position;
                vector3_add_scaled_wide(position, spatial->movement.values, delta, position);
                if (alternate)
                    vector3_add_scaled(contact_motion->position.values, (spatial->world_basis.values + 3), ((sint32)spatial->collision.height) >> 1, spatial->position.values);
                else
                {
                    spatial->position = spatial->collision.origin;
                }
                collision = road_refresh_actor(&road_arena->spatial, &road_arena->descriptor, &road_arena->model.flags, &road_arena->model);
                if (collision || alternate)
                {
                    actor_update_surface_origin(&road_arena->spatial, road_arena->model.view_distance);
                }
                if (!alternate)
                {
                    if (collision)
                    {
                        spatial->position = spatial->collision.origin;
                        contact_motion->flags |= 0x80;
                    }
                    if (contact_motion->flags & 4)
                        vector3_add_scaled(spatial->collision.origin.values, (spatial->collision.basis.values + 3), 0 - spatial->collision.half_length, spatial->position.values);
                }
                actor_update_bounds(spatial, &road_arena->descriptor, NULL);
            }
            {
                uint32 active = actor_update_road_presence(spatial, &road_arena->descriptor);
                spatial->participation_flags.word = spatial->participation_flags.word & 0xFFFF0000 | (uint16)active;
                if (!(active << 16))
                    actor_pool_release(&road_arena->descriptor, 4);
            }
        }
        ++index;
    }
}

void arena_update_forward_dynamics(sint32 delta)
{
    sint32 remaining = (*actor_pools[4].last_idx);
    uint32 actor_idx = 0;
    uint32 flags;
    uint32 speed_mag;
    sint32 drag;
    sint32 spin_s;
    sint32 spin_c;
    uint32 speed_denominator;
    uint32 speed_reciprocal;
    QUAT quaternion;
    uint16 angles[3];
    sint16 matrix[9];
    uint32 axis;
    int skip_contact_axis1_normalization;
    FUNCTION_MARKER(0x800A2A64, "RASHCDG.BIN");
    while (remaining >= 0)
    {
        XASSERT(actor_idx < ARENA_FORWARD_ACTOR_COUNT && actor_pool_state[4].allocation.arena);

        ARENA_ACTOR *arena = &arena_forward_actors[actor_idx];
        ACTOR_SPATIAL *spatial = &arena->spatial;
        ARENA_CONTACT_MOTION *contact_motion = &arena->contact_motion;
        if (!arena->descriptor.state.tag)
            goto next_object;
        if (contact_motion->flags & 0x100)
        {
            vector3_add_scaled(spatial->position.values, (spatial->world_basis.values + 3), -(((sint32)spatial->collision.height) >> 1), contact_motion->position.values);
            road_refresh_actor(&arena->spatial, &arena->descriptor, &arena->model.flags, &arena->model);
            actor_update_surface_origin(&arena->spatial, arena->model.view_distance);
            flags = contact_motion->flags;
            if (!(flags & 2))
            {
                if (flags & 4)
                    vector3_add_scaled(spatial->collision.origin.values, (spatial->collision.basis.values + 3), 0 - spatial->collision.half_length, spatial->position.values);
                else
                {
                    memcpy(spatial->position.values, spatial->collision.origin.values, sizeof(spatial->position.values));
                }
            }
            contact_motion->flags &= 0xFFFFFEFF;
        }
        if (contact_motion->flags & 1)
        {
            uint32 contact_alignment = vector3_dot((spatial->world_basis.values + 6), contact_motion->rotation.contact.basis);
            sint32 alignment_sign = ((sint32)contact_alignment) >> 31;
            if (((sint32)(contact_alignment + alignment_sign ^ alignment_sign)) <= 61603)
            {
                for (axis = 0; axis < 3; ++axis)
                {
                    xport_gte_write_control(2 * axis, spatial->world_basis.values[6 + axis]);
                }

                for (axis = 0; axis < 3; ++axis)
                {
                    xport_gte_write_data(9 + axis, contact_motion->rotation.contact.basis[axis]);
                }

                xport_gte_execute(0x178000C);
                uint32 contact_axis1_x = xport_gte_read_data(9);
                uint32 contact_axis1_y = xport_gte_read_data(10);
                uint32 contact_axis1_z = xport_gte_read_data(11);
                contact_motion->rotation.contact.basis[3] = (uint16)contact_axis1_x;
                contact_motion->rotation.contact.basis[4] = (uint16)contact_axis1_y;
                contact_motion->rotation.contact.basis[5] = (uint16)contact_axis1_z;
                vector3_normalize(contact_motion->rotation.contact.basis + 3);
            }
            else
            {
                memcpy(contact_motion->rotation.contact.basis + 3, spatial->world_basis.values + 3, 3 * sizeof(uint16));
            }
            for (axis = 0; axis < 3; ++axis)
            {
                xport_gte_write_control(2 * axis, contact_motion->rotation.contact.basis[axis]);
            }

            for (axis = 0; axis < 3; ++axis)
            {
                xport_gte_write_data(9 + axis, contact_motion->rotation.contact.basis[3 + axis]);
            }

            xport_gte_execute(0x178000C);
            uint32 contact_axis2_x = xport_gte_read_data(9);
            uint32 contact_axis2_y = xport_gte_read_data(10);
            uint32 contact_axis2_z = xport_gte_read_data(11);
            contact_motion->rotation.contact.basis[6] = (uint16)contact_axis2_x;
            contact_motion->rotation.contact.basis[7] = (uint16)contact_axis2_y;
            contact_motion->rotation.contact.basis[8] = (uint16)contact_axis2_z;
            sint32 yaw_angle_scaled = 25736 * fixed_asin_angle(contact_alignment);
            contact_motion->angle_y = yaw_angle_scaled >> 8;
            contact_motion->phase = 0;
            memcpy(spatial->collision.basis.values + 6, contact_motion->rotation.contact.basis + 6, 3 * sizeof(uint16));
            memcpy(spatial->collision.basis.values, contact_motion->rotation.contact.basis + 3, 3 * sizeof(uint16));

            uint32 roll_alignment = vector3_dot((spatial->world_basis.values + 3), contact_motion->rotation.contact.basis + 3);
            sint32 roll_angle_scaled = 25736 * (1024 - fixed_asin_angle(roll_alignment));
            contact_motion->angle_z = roll_angle_scaled >> 8;
            vector3_scale_short(spatial->speed, spatial->direction.values, spatial->movement.values);
            vector3_add_scaled(spatial->position.values, (spatial->world_basis.values + 3), -(((sint32)spatial->collision.height) >> 1), contact_motion->position.values);
            contact_motion->flags = contact_motion->flags & 0xFFFFFFDE | 4;
        }
        flags = contact_motion->flags;
        if (flags & 2)
        {
            if (flags & 8)
            {
                uint32 yaw_rate = contact_motion->rate_y;
                skip_contact_axis1_normalization = 1;
                if (yaw_rate)
                {
                    uint32 yaw_step = (uint32)fixed_mul(yaw_rate, delta);
                    uint32 next_yaw = yaw_step + contact_motion->angle_y;
                    if (((sint32)next_yaw) <= 0 && ((sint32)contact_motion->angle_y) >= 0 || ((sint32)next_yaw) >= 0 && ((sint32)contact_motion->angle_y) <= 0)
                    {
                        contact_motion->angle_y = 0;
                        contact_motion->rate_y = 0;
                    }
                    else
                        contact_motion->angle_y = next_yaw;
                }
                sint32 cross_up_alignment = vector3_dot(contact_motion->rotation.contact.basis + 3, (spatial->collision.basis.values + 3));
                flags = contact_motion->flags;
                if (!(flags & 0x20))
                {
                    if ((flags & 0x40) ? (cross_up_alignment < 0) : (cross_up_alignment > 0))
                        goto no_drag;
                    contact_motion->flags = flags | 0x20;
                    if (arena->descriptor.state.geometry_kind != 2)
                        spatial->motion_response.state.accumulator = 0;
                    contact_motion->phase = 0;
                }
                uint32 contact_up_alignment = vector3_dot(contact_motion->rotation.contact.basis, (spatial->collision.basis.values + 3));
                int contact_forward_reversed = vector3_dot(contact_motion->rotation.contact.basis + 6, (spatial->collision.basis.values + 3)) >> 31;
                sint32 alignment_sign = ((sint32)contact_up_alignment) >> 31;
                if (((sint32)(contact_up_alignment + alignment_sign ^ alignment_sign)) < 6554)
                {
                    for (axis = 0; axis < 3; ++axis)
                    {
                        xport_gte_write_control(2 * axis, contact_motion->rotation.contact.basis[3 + axis]);
                    }

                    for (axis = 0; axis < 3; ++axis)
                    {
                        xport_gte_write_data(9 + axis, spatial->collision.basis.values[3 + axis]);
                    }

                    xport_gte_execute(0x178000C);
                    uint32 contact_axis0_x = xport_gte_read_data(9);
                    uint32 contact_axis0_y = xport_gte_read_data(10);
                    uint32 contact_axis0_z = xport_gte_read_data(11);
                    contact_motion->rotation.contact.basis[0] = (uint16)contact_axis0_x;
                    contact_motion->rotation.contact.basis[1] = (uint16)contact_axis0_y;
                    contact_motion->rotation.contact.basis[2] = (uint16)contact_axis0_z;
                    if (contact_forward_reversed)
                    {
                        contact_motion->rotation.contact.basis[0] = (uint16)-contact_motion->rotation.contact.basis[0];
                        contact_motion->rotation.contact.basis[2] = (uint16)-contact_motion->rotation.contact.basis[2];
                        contact_motion->rotation.contact.basis[1] = (uint16)-contact_motion->rotation.contact.basis[1];
                    }
                }
                else
                {
                    VEC3 projected_contact_axis;
                    vector3_add_scaled_short(contact_motion->rotation.contact.basis, (spatial->collision.basis.values + 3), 0 - contact_up_alignment, projected_contact_axis.values);
                    for (axis = 0; axis < 3; ++axis)
                    {
                        contact_motion->rotation.contact.basis[axis] = (uint16)(projected_contact_axis.values[axis] >> 4);
                    }

                    skip_contact_axis1_normalization = 0;
                }
                vector3_normalize(contact_motion->rotation.contact.basis);
                for (axis = 0; axis < 3; ++axis)
                {
                    xport_gte_write_control(2 * axis, spatial->collision.basis.values[3 + axis]);
                }

                for (axis = 0; axis < 3; ++axis)
                {
                    xport_gte_write_data(9 + axis, contact_motion->rotation.contact.basis[axis]);
                }

                xport_gte_execute(0x178000C);
                uint32 contact_axis1_x = xport_gte_read_data(9);
                uint32 contact_axis1_y = xport_gte_read_data(10);
                uint32 contact_axis1_z = xport_gte_read_data(11);
                contact_motion->rotation.contact.basis[3] = (uint16)contact_axis1_x;
                contact_motion->rotation.contact.basis[4] = (uint16)contact_axis1_y;
                contact_motion->rotation.contact.basis[5] = (uint16)contact_axis1_z;
                if (!skip_contact_axis1_normalization)
                    vector3_normalize(contact_motion->rotation.contact.basis + 3);
                for (axis = 0; axis < 3; ++axis)
                {
                    xport_gte_write_control(2 * axis, contact_motion->rotation.contact.basis[axis]);
                }

                for (axis = 0; axis < 3; ++axis)
                {
                    xport_gte_write_data(9 + axis, contact_motion->rotation.contact.basis[3 + axis]);
                }

                xport_gte_execute(0x178000C);
                uint32 contact_axis2_x = xport_gte_read_data(9);
                uint32 contact_axis2_y = xport_gte_read_data(10);
                uint32 contact_axis2_z = xport_gte_read_data(11);
                contact_motion->rotation.contact.basis[6] = (uint16)contact_axis2_x;
                contact_motion->rotation.contact.basis[7] = (uint16)contact_axis2_y;
                contact_motion->rotation.contact.basis[8] = (uint16)contact_axis2_z;
                if (contact_forward_reversed)
                {
                    contact_motion->rotation.contact.basis[6] = (uint16)-contact_motion->rotation.contact.basis[6];
                    contact_motion->rotation.contact.basis[7] = (uint16)-contact_motion->rotation.contact.basis[7];
                    contact_motion->rotation.contact.basis[8] = (uint16)-contact_motion->rotation.contact.basis[8];
                    contact_motion->rotation.contact.basis[3] = (uint16)-contact_motion->rotation.contact.basis[3];
                    contact_motion->rotation.contact.basis[4] = (uint16)-contact_motion->rotation.contact.basis[4];
                    contact_motion->rotation.contact.basis[5] = (uint16)-contact_motion->rotation.contact.basis[5];
                }
            no_drag:
                drag = 0;

                if (!spatial->motion_response.state.accumulator && !contact_motion->rate_y && skip_contact_axis1_normalization)
                    contact_motion->flags |= 0x10;
            }
            else
            {
                if (contact_motion->rotation.contact.hold_ticks)
                {
                    uint32 hold_step = delta;
                    if (delta >= contact_motion->rotation.contact.hold_ticks)
                    {
                        hold_step = contact_motion->rotation.contact.hold_ticks;
                        contact_motion->rotation.contact.hold_ticks = (uint16)0;
                    }
                    else
                        contact_motion->rotation.contact.hold_ticks = (uint16)((uint32)contact_motion->rotation.contact.hold_ticks - delta);
                    uint32 yaw_rate = contact_motion->rate_y;
                    if (yaw_rate)
                    {
                        uint32 yaw_step = (uint32)fixed_mul(yaw_rate, hold_step);
                        contact_motion->angle_y += yaw_step;
                    }
                    uint32 roll_rate = contact_motion->rate_z;
                    if (roll_rate)
                    {
                        uint32 roll_step = (uint32)fixed_mul(roll_rate, hold_step);
                        contact_motion->angle_z += roll_step;
                    }
                }
                spatial->motion_response.state.accumulator = ((uint32)fixed_mul(65208, spatial->motion_response.state.accumulator));
                drag = (uint32)fixed_mul(environment_tuning.body_drag, delta);
            }
            uint32 spin_rate = spatial->motion_response.state.accumulator;
            if (spin_rate)
            {
                uint32 spin_phase = ((uint32)fixed_mul(spin_rate, delta)) + contact_motion->phase;
                contact_motion->phase = spin_phase;
                if (((sint32)spin_phase) > 411773)
                    contact_motion->phase = spin_phase - 411774;
                else if (((sint32)spin_phase) <= -411774)
                    contact_motion->phase = spin_phase + 411774;
                if (contact_motion->flags & 0x20)
                {
                    if ((sint32)contact_motion->phase >= 22876)
                    {
                        contact_motion->phase = 22876;
                        spatial->motion_response.state.accumulator = 0;
                    }
                }
                else
                {
                    sint32 spin_angle = (163 * contact_motion->phase) >> 14 & 4095;
                    spin_c = rcos(spin_angle) * 16;
                    spin_s = rsin(spin_angle) * 16;
                    vector3_combine_short((spatial->collision.basis.values + 6), spatial->collision.basis.values, contact_motion->rotation.contact.basis + 6, spin_c, spin_s);
                    vector3_combine_short((spatial->collision.basis.values + 6), spatial->collision.basis.values, contact_motion->rotation.contact.basis + 3, -spin_s, spin_c);
                }
            }
            uint32 pitch_angle = contact_motion->flags & 0x20;
            if (pitch_angle && contact_motion->phase)
                pitch_angle = ((sint32)(652 * contact_motion->phase)) >> 16;
            else
                pitch_angle = 0;
            angles[0] = (uint16)(0 - pitch_angle);
            angles[1] = (uint16)(0 - ((652 * contact_motion->angle_y) >> 16));
            angles[2] = (uint16)(0 - ((652 * contact_motion->angle_z) >> 16));
            SVECTOR sdk_angles = {(sint16)angles[0], (sint16)angles[1], (sint16)angles[2], 0};
            MATRIX sdk_matrix;
            gte_rot_matrix_scalar(&sdk_angles, &sdk_matrix);
            memcpy(matrix, sdk_matrix.m, sizeof(sdk_matrix.m));
            matrix_multiply_gte(matrix, contact_motion->rotation.contact.basis, spatial->world_basis.values);

            uint32 drag_x = (uint32)fixed_mul(drag, spatial->movement.x);
            spatial->movement.x -= drag_x;
            uint32 drag_y = (uint32)fixed_mul(drag, spatial->movement.y);
            drag_y -= (uint32)fixed_mul(643207, delta);
            spatial->movement.y -= drag_y;
            uint32 drag_z = (uint32)fixed_mul(drag, spatial->movement.z);
            spatial->movement.z -= drag_z;
            uint32 speed = vector3_length(spatial->movement.values);
            spatial->speed = speed;
            if (speed)
            {
                int speed_negative = ((sint32)speed) < 0;
                speed_mag = speed_negative ? (0 - speed) : speed;
                speed_denominator = (((sint32)speed_mag) >> 1) + (((sint32)(speed_mag - 2)) >> 31);
                speed_reciprocal = speed_denominator ? (0x80000000 / speed_denominator) : 0xFFFFFFFF;
                if (speed_negative)
                    speed_reciprocal = 0 - speed_reciprocal;
                vector3_scale_to_short(speed_reciprocal, spatial->movement.values, spatial->direction.values);
            }
            spatial->motion_response.state.parameter += ((uint32)delta);
        }
        else if (flags & 0x200)
        {
            uint32 blend_rate = spatial->motion_response.state.accumulator;
            if (blend_rate)
            {
                uint32 blend_phase = ((uint32)fixed_mul(blend_rate, delta)) + contact_motion->phase;
                contact_motion->phase = blend_phase;
                if (((sint32)blend_phase) > 65535)
                {
                    quaternion = contact_motion->rotation.blend.target;

                    flags = contact_motion->flags;
                    spatial->motion_response.state.accumulator = 0;
                    contact_motion->flags = flags | 0x1800;
                }
                else
                {
                    sint32 blend_weight = (sint16)((sint32)blend_phase >> 2);
                    for (axis = 0; axis < 4; ++axis)
                    {
                        sint32 cur_component = ((16384 - blend_weight) * contact_motion->rotation.contact.basis[axis]) >> 14;
                        sint32 target_product = (contact_motion->flags & 0x40 ? (sint16)-blend_weight : blend_weight) * contact_motion->rotation.blend.target.v[axis];
                        quaternion.v[axis] = (sint16)(cur_component + (target_product >> 14));
                    }

                    quaternion_normalize(&quaternion);
                    if ((sint32)contact_motion->phase >= spatial->motion_response.state.parameter)
                    {
                        flags = contact_motion->flags;
                        spatial->motion_response.state.accumulator = 0;
                        contact_motion->flags = flags | 0x1000;
                    }
                }
                quaternion_to_transposed_matrix(&quaternion, spatial->world_basis.values);
                actor_update_bounds(spatial, (&arena->descriptor), NULL);
            }
            flags = contact_motion->flags;
            if (flags & 0x400)
                contact_motion->flags = flags & 0xFFFFFBFF;
            else if (!spatial->motion_response.state.accumulator)
                contact_motion->flags = flags & 0xFFFFFDFF;
        }
        else if (spatial->speed < 13108)
        {
            spatial->motion_response.state.accumulator = 0;
            spatial->speed = 0;
            spatial->movement.z = 0;
            spatial->movement.y = 0;
            spatial->movement.x = 0;
        }
        else
        {
            uint32 contact_ticks = spatial->motion_response.state.parameter - ((uint32)delta);
            spatial->motion_response.state.parameter = contact_ticks;
            if (((sint32)contact_ticks) < 0)
                contact_ticks = 0;
            spatial->motion_response.state.parameter = contact_ticks;
            uint32 surface_drag_mask = (((sint16)spatial->collision.basis.values[4]) >= 3548) ? 0xFFFFFFFF : 0;
            spatial->motion_response.state.parameter = (surface_drag_mask & contact_ticks - 65536) + 65536;
            VEC3 slope_motion;
            vector3_combine((spatial->collision.basis.values + 6), spatial->collision.basis.values, slope_motion.values, ((uint32)fixed_mul(((uint32)spatial->collision.basis.values[7]) << 4, 643207)), ((uint32)fixed_mul(((uint32)spatial->collision.basis.values[1]) << 4, 643207)));
            vector3_combine_wide(slope_motion.values, spatial->movement.values, slope_motion.values, ((uint32)fixed_mul(spatial->motion_response.state.parameter, delta)), ((uint32)fixed_mul(surface_drag_mask & 0xFFFF0000, delta)));
            spatial->movement.x += (uint32)slope_motion.x;
            spatial->movement.y += (uint32)slope_motion.y;
            spatial->movement.z += (uint32)slope_motion.z;

            uint32 speed = vector3_length(spatial->movement.values);
            contact_ticks = spatial->motion_response.state.parameter;
            spatial->speed = speed;
            spatial->motion_response.state.parameter = ((((sint32)contact_ticks) > 0) ? (contact_ticks - delta) : 0);
            int speed_negative = spatial->speed < 0;
            speed_mag = speed_negative ? (0 - (uint32)spatial->speed) : (uint32)spatial->speed;
            speed_denominator = (((sint32)speed_mag) >> 1) + (((sint32)(speed_mag - 2)) >> 31);
            speed_reciprocal = speed_denominator ? (0x80000000 / speed_denominator) : 0xFFFFFFFF;
            if (speed_negative)
                speed_reciprocal = 0 - speed_reciprocal;
            vector3_scale_to_short(speed_reciprocal, spatial->movement.values, spatial->direction.values);
            if (contact_motion->flags & 0x80)
            {
                for (axis = 0; axis < 3; ++axis)
                {
                    xport_gte_write_control(2 * axis, spatial->collision.basis.values[axis]);
                }

                for (axis = 0; axis < 3; ++axis)
                {
                    xport_gte_write_data(9 + axis, spatial->collision.basis.values[3 + axis]);
                }

                xport_gte_execute(0x178000C);
                uint32 surface_axis2_x = xport_gte_read_data(9);
                uint32 surface_axis2_y = xport_gte_read_data(10);
                uint32 surface_axis2_z = xport_gte_read_data(11);
                spatial->collision.basis.values[6] = (uint16)surface_axis2_x;
                spatial->collision.basis.values[7] = (uint16)surface_axis2_y;
                spatial->collision.basis.values[8] = (uint16)surface_axis2_z;
                vector3_normalize((spatial->collision.basis.values + 6));
                for (axis = 0; axis < 3; ++axis)
                {
                    xport_gte_write_control(2 * axis, spatial->collision.basis.values[3 + axis]);
                }

                for (axis = 0; axis < 3; ++axis)
                {
                    xport_gte_write_data(9 + axis, spatial->collision.basis.values[6 + axis]);
                }

                xport_gte_execute(0x178000C);
                uint32 surface_axis0_x = xport_gte_read_data(9);
                uint32 surface_axis0_y = xport_gte_read_data(10);
                uint32 surface_axis0_z = xport_gte_read_data(11);
                spatial->collision.basis.values[0] = (uint16)surface_axis0_x;
                spatial->collision.basis.values[1] = (uint16)surface_axis0_y;
                spatial->collision.basis.values[2] = (uint16)surface_axis0_z;
                contact_motion->flags &= 0xFFFFFF7F;
            }
            arena_update_world_basis(spatial, (&arena->descriptor), contact_motion);
        }
        uint32 heading = fixed_atan2_angle(((uint32)spatial->direction.x) << 4, ((uint32)spatial->direction.z) << 4);
        spatial->collision.heading = heading;
        sint32 heading_idx = spatial->collision.heading & 4095;
        spatial->collision.heading_cosine = ((uint32)((sint16)rcos(heading & 4095))) << 4;
        spatial->collision.heading_sine = ((uint32)((sint16)rsin(heading_idx))) << 4;
    next_object:
        --remaining;
        ++actor_idx;
    }

    return;
}

static void claim_road_slot(uint32 slot, uint32 pool)
{
    /* Preserve overlap of the original 8344-byte reservation intervals */
    const uint32 reverse_origin = 8344u - ARENA_REVERSE_ACTOR_STRIDE;
    XASSERT(pool == 4 || pool == 5);

    if (pool == 4)
    {
        XASSERT(slot < ARENA_FORWARD_ACTOR_COUNT);

        const uint32 start = slot * ARENA_FORWARD_ACTOR_STRIDE;
        for (uint32 i = 0; i < ARENA_REVERSE_ACTOR_COUNT; ++i)
        {
            if (reverse_origin - i * ARENA_REVERSE_ACTOR_STRIDE + ARENA_INTERSECTION_OFFSET - start < ARENA_FORWARD_ACTOR_STRIDE)
                arena_reverse_actors[i].spatial.intersection = (ROAD_INTERSECTION_REFERENCE){0};
        }
    }
    else
    {
        XASSERT(slot < ARENA_REVERSE_ACTOR_COUNT);

        const uint32 start = reverse_origin - slot * ARENA_REVERSE_ACTOR_STRIDE;
        for (uint32 i = 0; i < ARENA_FORWARD_ACTOR_COUNT; ++i)
        {
            if (i * ARENA_FORWARD_ACTOR_STRIDE + ARENA_INTERSECTION_OFFSET - start < ARENA_REVERSE_ACTOR_STRIDE)
                arena_forward_actors[i].spatial.intersection = (ROAD_INTERSECTION_REFERENCE){0};
        }
    }
}

void arena_actor_reset_intersections(void)
{
    for (uint32 i = 0; i < ARENA_FORWARD_ACTOR_COUNT; ++i)
    {
        arena_forward_actors[i].spatial.intersection = (ROAD_INTERSECTION_REFERENCE){0};
    }
    for (uint32 i = 0; i < ARENA_REVERSE_ACTOR_COUNT; ++i)
    {
        arena_reverse_actors[i].spatial.intersection = (ROAD_INTERSECTION_REFERENCE){0};
    }
}

void arena_update_reverse_presence(void)
{
    FUNCTION_MARKER(0x8009ACA4, "RASHCDG.BIN");
    sint32 count = *actor_pools[5].last_idx;
    uint32 slot = 0;
    while (count-- >= 0)
    {
        XASSERT(slot < ARENA_REVERSE_ACTOR_COUNT && actor_pool_state[5].allocation.arena);

        ARENA_ACTOR *actor = &arena_reverse_actors[slot];
        if (actor->descriptor.state.tag && actor->descriptor.state.tag >> 5 == 5)
        {
            uint32 active = actor_update_road_presence(&actor->spatial, &actor->descriptor);
            actor->spatial.participation_flags.word = actor->spatial.participation_flags.word & 0xFFFF0000 | (uint16)active;
            if (!(active << 16))
                actor_pool_release(&actor->descriptor, 5);
        }
        ++slot;
    }
}

static void rotate_contact_vectors(sint16 left[3], sint16 right[3], sint32 angle)
{
    sint32 angle_idx = angle & 4095;
    sint32 sine = rsin(angle_idx) * 16;
    sint32 cosine = rcos(angle_idx) * 16;
    sint16 rotated_left[3];
    sint16 rotated_right[3];
    uint32 i;

    for (i = 0; i < 3; ++i)
    {
        sint32 left_component = left[i] * 16;
        sint32 right_component = right[i] * 16;
        sint32 left_cosine = fixed_mul(cosine, left_component);
        sint32 right_negative_sine = fixed_mul(-sine, right_component);
        sint32 left_sine = fixed_mul(sine, left_component);
        sint32 right_cosine = fixed_mul(cosine, right_component);

        rotated_left[i] = (sint16)((left_cosine + right_negative_sine) >> 4);
        rotated_right[i] = (sint16)((left_sine + right_cosine) >> 4);
    }
    for (i = 0; i < 3; ++i)
    {
        left[i] = rotated_left[i];
        right[i] = rotated_right[i];
    }
}

void arena_start_turn_response(ARENA_ACTOR *arena, const sint16 *travel_dir, const sint16 *support_n, const sint16 *surface_up, sint32 impact_speed)
{
    sint16 matrix[9];
    sint32 quarter_turn = 1024;
    sint32 heading_alignment;
    uint32 i;
    uint32 quat_alignment = 0;
    uint32 flags;
    sint32 blend_rate;
    sint32 stop_phase;

    FUNCTION_MARKER(0x800B3838, "RASHCDG.BIN");
    XASSERT(arena);

    ARENA_CONTACT_MOTION *contact_motion = &arena->contact_motion;
    ACTOR_SPATIAL *spatial = &arena->spatial;
#ifdef _DEBUG
    /* Diagnose a turn replacing pending contact-basis initialization */
    XASSERT((contact_motion->flags & 3) != 3);
#endif
    heading_alignment = vector3_dot(spatial->world_basis.values + 6, travel_dir);
    for (i = 0; i < 3; ++i)
    {
        sint16 travel_component = travel_dir[i];
        sint16 normal_component = support_n[i];
        sint16 up_component = surface_up[i];

        matrix[i] = heading_alignment <= 0 ? (sint16)(0u - (uint16)normal_component) : normal_component;
        matrix[3 + i] = up_component;
        matrix[6 + i] = heading_alignment <= 0 ? (sint16)(0u - (uint16)travel_component) : travel_component;
    }
    if (heading_alignment > 0)
        quarter_turn = -1024;
    rotate_contact_vectors(matrix, matrix + 6, random_next() % 0x2AA - 341);
    flags = contact_motion->flags | 0x200;
    contact_motion->flags = flags;
    rotate_contact_vectors(matrix + 3, matrix + 6, -quarter_turn);
    quaternion_from_matrix(matrix, &contact_motion->rotation.blend.target);

    for (i = 0; i < 4; ++i)
    {
        quat_alignment += contact_motion->rotation.blend.target.v[i] * contact_motion->rotation.blend.cur.v[i];
    }
    flags &= ~0x40;
    contact_motion->flags = flags;
    if (((sint32)((uint32)(((sint32)quat_alignment) >> 14) << 2)) < 0)
        contact_motion->flags = flags | 0x40;

    blend_rate = (sint32)fixed_mul(6443, impact_speed - 65918u);
    spatial->motion_response.state.parameter = blend_rate;
    spatial->motion_response.state.accumulator = ((uint32)blend_rate) << 1;
    stop_phase = blend_rate + contact_motion->phase;
    spatial->motion_response.state.parameter = stop_phase;
    if (stop_phase > 49152)
    {
        spatial->motion_response.state.parameter = 0x10000;
        return;
    }
}

static uint32 arena_update_world_basis(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, const ARENA_CONTACT_MOTION *contact_motion)
{
    uint32 mask;
    uint32 type;
    FUNCTION_MARKER(0x800A40D4, "RASHCDG.BIN");
    XASSERT((spatial && descriptor) && contact_motion);

    if (!(contact_motion->flags & 4))
        return memory_copy_halfwords(9, spatial->collision.basis.values, spatial->world_basis.values);
    mask = 0 - (((uint32)spatial->world_basis.values[7]) >> 31);
    spatial->world_basis.values[0] = spatial->collision.basis.values[0];
    spatial->world_basis.values[1] = spatial->collision.basis.values[1];
    spatial->world_basis.values[2] = spatial->collision.basis.values[2];
    spatial->world_basis.values[6] = (uint16)(spatial->collision.basis.values[3] + (mask & -spatial->collision.basis.values[3] - spatial->collision.basis.values[3]));
    spatial->world_basis.values[7] = (uint16)(spatial->collision.basis.values[4] + (mask & -spatial->collision.basis.values[4] - spatial->collision.basis.values[4]));
    spatial->world_basis.values[3] = (uint16)((mask & 2 * spatial->collision.basis.values[6]) - spatial->collision.basis.values[6]);
    spatial->world_basis.values[4] = (uint16)((mask & 2 * spatial->collision.basis.values[7]) - spatial->collision.basis.values[7]);
    type = descriptor->state.geometry_kind;
    spatial->world_basis.values[8] = (uint16)(spatial->collision.basis.values[5] + (mask & -spatial->collision.basis.values[5] - spatial->collision.basis.values[5]));
    spatial->world_basis.values[5] = (uint16)((mask & 2 * spatial->collision.basis.values[8]) - spatial->collision.basis.values[8]);
    if (type == 2)
        return vector3_rotate_pair_short((spatial->world_basis.values + 6), (spatial->world_basis.values + 3), (mask & 454) - 227);
    return 2;
}

uint32 arena_resolve_actor_bounds(const ACTOR_SPATIAL *bounds, ARENA_ACTOR *arena)
{
    uint32 face, depth;
    sint32 corner[3];
    VEC3 translation;
    sint16 normal[3];
    FUNCTION_MARKER(0x800B2D88, "RASHCDG.BIN");
    XASSERT(arena);

    uint32 visible = actor_update_camera_visibility(&arena->spatial, arena->model.view_distance, 0x280000, 0x380000);
    if (!visible)
        return visible;
    XASSERT(bounds);

    uint32 contact_vertex_idx = collision_find_box_vertex(arena->spatial.geometry.vertices, bounds->world_basis.values, bounds->geometry.vertices, 16, &face, &depth);
    if (contact_vertex_idx == 8)
        return contact_vertex_idx;
    collision_box_face_basis(bounds->geometry.vertices, bounds->world_basis.values, face, normal, corner);
    vector3_scale_short(depth + 0x2000, normal, translation.values);
    actor_translate_bounds(&arena->model, NULL, translation.values, 1);
    return arena_apply_actor_contact(arena, bounds, normal);
}

static void rebuild_contact_basis(ACTOR_SPATIAL *spatial)
{
    static const sint16 identity[9] = {4096, 0, 0, 0, 4096, 0, 0, 0, 4096};
    uint32 i;
    FUNCTION_MARKER(0x800A3CBC, "RASHCDG.BIN");
    vector3_cross_short_saturated(spatial->world_basis.values, (spatial->collision.basis.values + 3), (spatial->collision.basis.values + 6));
    if (vector3_normalize((spatial->collision.basis.values + 6)))
    {
        vector3_cross_short_saturated((spatial->collision.basis.values + 3), (spatial->collision.basis.values + 6), spatial->collision.basis.values);
        return;
    }
    vector3_cross_short_saturated((spatial->collision.basis.values + 3), (spatial->world_basis.values + 6), spatial->collision.basis.values);
    if (!vector3_normalize(spatial->collision.basis.values))
    {
        for (i = 0; i < 9; ++i)
        {
            spatial->world_basis.values[i] = identity[i];
        }

        for (i = 0; i < 9; ++i)
        {
            spatial->collision.basis.values[i] = identity[i];
        }
    }
    vector3_cross_short_saturated(spatial->collision.basis.values, (spatial->collision.basis.values + 3), (spatial->collision.basis.values + 6));
    return;
}

static uint32 find_penetrating_contact_point(const VEC3 *points, const sint16 normal[3], const sint32 *origin, uint32 *distance)
{
    uint32 contact_vertex_idx = 8;
    sint32 min_plane_distance = 0;
    uint32 vertex_idx;

    for (vertex_idx = 0; vertex_idx < 8; ++vertex_idx)
    {
        sint32 plane_distance = vector3_dot_offset(points[vertex_idx].values, normal, origin);

        if (plane_distance < min_plane_distance)
        {
            min_plane_distance = plane_distance;
            contact_vertex_idx = vertex_idx;
        }
    }
    if (contact_vertex_idx != 8)
        *distance = 0u - min_plane_distance;
    return contact_vertex_idx;
}

uint32 arena_apply_plane_contact(ARENA_ACTOR *arena, const sint32 origin[3], const sint16 normal[3], uint32 mode)
{
    uint32 distance = 0;
    uint32 proceed = 1;
    uint32 flags;
    FUNCTION_MARKER(0x800B3344, "RASHCDG.BIN");
    XASSERT(arena);

    ARENA_CONTACT_MOTION *contact_motion = &arena->contact_motion;
    if (origin && find_penetrating_contact_point(arena->spatial.geometry.vertices, normal, origin, &distance) >= 8)
        return 0;
    if (mode)
    {
        VEC3 translation;
        vector3_scale_short(distance, normal, translation.values);
        actor_translate_bounds(&arena->model, NULL, translation.values, 1);
    }
    if (mode == 1)
    {
        flags = contact_motion->flags;
        if (((sint32)((uint32)arena->spatial.motion_response.state.parameter)) <= 0x7FFF || flags & 8)
        {
            sint32 projection = vector3_dot(arena->spatial.direction.values, normal);
            if (projection < -58982)
                projection = -58982;
            if (flags & 0x10)
            {
                contact_motion->flags = flags & 0xFFFFFFF5;
                rebuild_contact_basis(&arena->spatial);
                arena->spatial.motion_response.state.parameter = 0x30000;
            }
            else
            {
                if (!(flags & 8))
                {
                    sint32 velocity = arena->spatial.motion_response.state.accumulator;
                    if (((sint32)vector3_dot(contact_motion->rotation.contact.basis + 3, (arena->spatial.collision.basis.values + 3))) < 0)
                        flags |= 0x40;
                    if (contact_motion->angle_y)
                    {
                        sint32 response = ((sint32)((velocity < 0) ? (0 - ((uint32)velocity)) : ((uint32)velocity))) / 4;
                        if (response < 0x20000)
                            response = 0x20000;
                        if (((sint32)contact_motion->angle_y) > 0)
                            response = -response;
                        contact_motion->rate_y = response;
                        if (velocity <= 0)
                        {
                            if (velocity > -327680)
                                velocity = -327680;
                        }
                        else if (velocity < 327680)
                        {
                            velocity = 327680;
                        }
                        arena->spatial.motion_response.state.accumulator = velocity;
                    }
                    else
                    {
                        contact_motion->rate_y = 0;
                    }
                    flags |= 8;
                    contact_motion->flags = flags;
                }
                projection /= 2;
            }
            vector3_add_scaled_short(arena->spatial.direction.values, normal, -projection, arena->spatial.movement.values);
            arena->spatial.direction.x = ((sint16)(arena->spatial.movement.x >> 4));
            arena->spatial.direction.y = ((sint16)(arena->spatial.movement.y >> 4));
            arena->spatial.direction.z = ((sint16)(arena->spatial.movement.z >> 4));

            vector3_normalize(arena->spatial.direction.values);
            vector3_scale_short(arena->spatial.speed, arena->spatial.direction.values, arena->spatial.movement.values);
            proceed = 0;
        }
        else
        {
            arena->spatial.motion_response.state.parameter = 0;
        }
    }
    if (proceed)
    {
        if ((sint32)collision_reflect_motion(normal, arena->spatial.direction.values, &arena->spatial.speed, arena->spatial.movement.values, 5, (mode == 1) ? 0 : 393216, 0) >= 0)
        {
            sint32 velocity;
            sint32 bound;
            sint32 target;
            sint32 cross;
            contact_motion->rotation.contact.hold_ticks = (uint16)0x8000;
            contact_motion->rate_y = (random_next() % 0xB2B8 - 22876) << 1;
            contact_motion->rate_z = (random_next() % 0xB2B8 - 22876) << 1;
            velocity = (sint32)fixed_mul(arena->spatial.motion_response.state.accumulator, random_next() % 0x2667 + 0xCCCC);
            if (velocity > 655360)
                velocity = 655360;
            arena->spatial.motion_response.state.accumulator = velocity;
            bound = (arena->spatial.speed > 0x9FFFF) ? 0xA0000 : (arena->spatial.speed / 3);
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
            arena->spatial.motion_response.state.accumulator = velocity;
            cross = contact_motion->rotation.contact.basis[0] * arena->spatial.direction.z - contact_motion->rotation.contact.basis[2] * arena->spatial.direction.x;
            if (cross < 0 && velocity > 0 || cross > 0 && velocity < 0)
                arena->spatial.motion_response.state.accumulator = 0u - velocity;
        }
        race_audio_play_positioned_sound(arena->spatial.position.x, arena->spatial.position.z, race_audio_contact_sound(arena->descriptor.state.geometry_kind) + 14, 0);
    }
    return 1;
}

uint32 arena_apply_actor_contact(ARENA_ACTOR *arena, const ACTOR_SPATIAL *other, const sint16 normal[3])
{
    sint32 other_speed;
    uint32 contact_sound;

    FUNCTION_MARKER(0x800B2F94, "RASHCDG.BIN");
    uintptr arena_offset = (uintptr)arena - (uintptr)arena_forward_actors;
    int valid = arena && (uintptr)arena >= (uintptr)arena_forward_actors && arena_offset < sizeof(arena_forward_actors) && arena_offset % sizeof(*arena) == 0;
    XASSERT(valid);

    ARENA_CONTACT_MOTION *contact_motion = &arena->contact_motion;
    if (contact_motion->flags & 2)
        return arena_apply_plane_contact(arena, NULL, normal, 0);

    XASSERT(other);

    other_speed = other->speed;
    arena->spatial.speed = (uint32)fixed_mul(72089, other_speed);
    if (other_speed <= 327680)
    {
        arena->spatial.direction.x = other->direction.x;
        arena->spatial.direction.y = other->direction.y;
        arena->spatial.direction.z = other->direction.z;
        vector3_scale_short(arena->spatial.speed, arena->spatial.direction.values, arena->spatial.movement.values);
    }
    else
    {
        sint32 perturbation = (sint16)(random_next() % 0x2CA - 357);
        sint32 other_x = other->direction.x;
        sint32 other_y = other->direction.y;
        sint32 other_z = other->direction.z;
        sint32 angle;
        uint32 kind;
        sint32 cosine;
        sint32 magnitude = 406454;
        sint32 velocity;
        sint32 direction;

        arena->spatial.direction.x = (uint16)(other_x + ((perturbation * other_z) >> 12));
        arena->spatial.direction.y = (uint16)other_y;
        arena->spatial.direction.z = (uint16)(other_z - ((perturbation * other_x) >> 12));
        angle = fixed_asin_angle(other_y * 16);
        kind = (geometry_model_header(geometry_model_require(arena->model.geometry)).flags & 0xF80u) >> 7;
        cosine = (sint16)(uint16)rcos((sint32)(1479 - angle + ((kind == 2 || kind == 5) ? 57 : 0) - ((kind == 1 || kind == 4) ? 57 : 0) & 4095u));
        if (kind == 2 || kind == 5)
            magnitude = (uint32)magnitude + 0x15439;
        if (kind == 1 || kind == 4)
            magnitude += 0xFFFE3A5E;
        vector3_adjust_vertical_direction(arena->spatial.direction.values, arena->spatial.speed, cosine, magnitude);

        velocity = other_speed / 3;
        if (velocity > 655360)
            velocity = 655360;
        arena->spatial.motion_response.state.accumulator = velocity;
        direction = (sint16)(random_next() % 0x2CA - 357);
        contact_motion->rotation.contact.basis[0] = (uint16)((sint16)arena->spatial.direction.z + ((direction * (sint16)arena->spatial.direction.x) >> 12));
        contact_motion->rotation.contact.basis[1] = (uint16)(random_next() % 0x2CA - 357);
        contact_motion->rotation.contact.basis[2] = (uint16)(((direction * (sint16)arena->spatial.direction.z) >> 12) - (sint16)arena->spatial.direction.x);
        contact_motion->rotation.contact.hold_ticks = (uint16)0;
        vector3_normalize(contact_motion->rotation.contact.basis);
        contact_motion->flags |= 3;
    }

    contact_sound = race_audio_contact_sound(arena->descriptor.state.geometry_kind);
    race_audio_play_positioned_sound(arena->spatial.position.x, arena->spatial.position.z, contact_sound, 0);
    return 1;
}

void arena_reset_descriptors(void)
{
    uint32 index;
    for (index = 0; index < ARENA_FORWARD_ACTOR_COUNT; ++index)
    {
        memset(&arena_forward_actors[index].descriptor, 0, sizeof(arena_forward_actors[index].descriptor));
    }
    for (index = 0; index < ARENA_REVERSE_ACTOR_COUNT; ++index)
    {
        memset(&arena_reverse_actors[index].descriptor, 0, sizeof(arena_reverse_actors[index].descriptor));
    }
}
