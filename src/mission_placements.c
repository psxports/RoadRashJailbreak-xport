#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "actors.h"
#include "animation.h"
#include "common.h"
#include "arena_actors.h"
#include "mission_placements.h"
#include "session.h"
#include "resource_io.h"
#include "effects.h"
#include "rider.h"
#include "rider_body.h"
#include "passing_actors.h"
#include "scene_resources.h"
#include "track_map.h"
#include "road_route.h"
#include "model.h"
#include "race.h"
#include "camera.h"
#include "psx.h"

MISSION_PLACEMENT_STATE mission_placements;

uint32 mission_placements_load(const char *configuration_path)
{
    char path[128];
    char *extension;
    uint8 *file_data = NULL;
    HEAP_BLOCK *file_reservation;
    uint32 file_bytes, file_offset = 0, group_counts[5];
    uint32 stage_idx, group_idx, stage_count, entry_idx, group_entry_idx;
    MISSION_PLACEMENT *placements;
    sint32 length;
    FUNCTION_MARKER(0x80068740, "RASHCDI.BIN");
    free(mission_placements.stages[1].entries);
    mission_placements.stages[1].entries = NULL;
    free(mission_placements.stages[0].entries);
    mission_placements.stages[0].entries = NULL;
    mission_placements.stages[1].reservation_ref = NULL;
    mission_placements.stages[0].reservation_ref = NULL;
    mission_placements.stages[1].count = 0;
    mission_placements.stages[0].count = 0;
    if (cur_session->race_mode != 44)
        return 44;
    length = snprintf(path, sizeof(path), "%s", configuration_path);
    XASSERT(!(length < 0 || (uint32)length >= sizeof(path)));

    extension = strchr(path, '.');
    XASSERT(!(!extension || extension - path < 3));

    extension -= 3;
    extension[0] = 'J';
    extension[1] = 'B';
    extension[2] = 'A';
    DEBUG_FPRINTF(stdout, "Opening %s to read escape scene positions\n", path);
    {
        uint32 file_handle = data_file_open(path);
        file_reservation = 0;
        file_bytes = UINT32_MAX;
        if (file_handle != UINT32_MAX)
        {
            DATA_FILE *file_record = &data_files[file_handle];
            file_reservation = heap_alloc(file_record->size, 0);
            if (file_reservation)
            {
                file_data = malloc(file_record->size ? file_record->size : 1);
                XASSERT(file_data);

                file_bytes = data_file_read(file_handle, file_data, file_record->size);
            }
        }
        data_file_close(file_handle);
    }
    XASSERT((sint32)file_bytes >= 0 && file_reservation && file_bytes);
    heap_release(file_reservation);
    for (stage_idx = 0; stage_idx < 2; ++stage_idx)
    {
        extension[2] = (char)('A' + stage_idx);
        stage_count = 0;
        XASSERT(!(file_offset > file_bytes || file_bytes - file_offset < 20));

        for (group_idx = 0; group_idx < 5; ++group_idx)
        {
            memcpy(&group_counts[group_idx], file_data + file_offset, sizeof(group_counts[group_idx]));
            file_offset += 4;
            XASSERT(!((sint32)group_counts[group_idx] < 0 || group_counts[group_idx] > 357913941 - stage_count));

            stage_count += group_counts[group_idx];
            mission_placements.stages[stage_idx].count += group_counts[group_idx];
        }
        XASSERT(!(file_offset > file_bytes || stage_count > (file_bytes - file_offset) / 12));

        if (stage_count)
        {
            HEAP_BLOCK *stage_reservation = heap_alloc(12 * stage_count, 0);
            XASSERT(stage_reservation);

            mission_placements.stages[stage_idx].reservation_ref = stage_reservation;
            XASSERT(!((uintptr)stage_count > (uintptr)-1 / sizeof(*placements)));

            placements = malloc((uintptr)stage_count * sizeof(*placements));
            XASSERT(placements);

            mission_placements.stages[stage_idx].entries = placements;
            memset(placements, 0, (uintptr)mission_placements.stages[stage_idx].count * sizeof(*placements));
        }
        entry_idx = 0;
        for (group_idx = 0; group_idx < 5; ++group_idx)
        {
            for (group_entry_idx = 0; group_entry_idx < group_counts[group_idx]; ++group_entry_idx)
            {
                placements = mission_placements.stages[stage_idx].entries;
                memcpy(&placements[entry_idx].attributes, file_data + file_offset, sizeof(placements[entry_idx].attributes));
                file_offset += 4;
                placements = mission_placements.stages[stage_idx].entries;
                memcpy(&placements[entry_idx].lateral, file_data + file_offset, sizeof(placements[entry_idx].lateral));
                file_offset += 4;
                placements = mission_placements.stages[stage_idx].entries;
                memcpy(&placements[entry_idx].progress, file_data + file_offset, sizeof(placements[entry_idx].progress));
                file_offset += 4;
                ++entry_idx;
            }
        }
    }
    free(file_data);
    return 0;
}

uint32 mission_placements_release(void)
{
    HEAP_BLOCK *reservation;
    FUNCTION_MARKER(0x800686B8, "RASHCDI.BIN");
    if (cur_session->race_mode != 44)
        return 44;
    reservation = mission_placements.stages[1].reservation_ref;
    if (reservation)
        heap_release(reservation);
    reservation = mission_placements.stages[0].reservation_ref;
    if (reservation)
        heap_release(reservation);
    free(mission_placements.stages[1].entries);
    mission_placements.stages[1].entries = NULL;
    free(mission_placements.stages[0].entries);
    mission_placements.stages[0].entries = NULL;
    mission_placements.stages[1].reservation_ref = NULL;
    mission_placements.stages[0].reservation_ref = NULL;
    mission_placements.stages[1].count = 0;
    mission_placements.stages[0].count = 0;
    return 0x8005B208;
}

static void update_heading(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor)
{
    uint32 angle;
    sint32 angle_idx;
    actor_update_bounds(spatial, descriptor, NULL);
    angle = fixed_atan2_angle(spatial->world_basis.values[6], spatial->world_basis.values[8]);
    spatial->collision.heading = angle;
    angle_idx = angle & 0xFFF;
    spatial->collision.heading_cosine = (uint32)((sint16)rcos(angle_idx)) << 4;
    spatial->collision.heading_sine = (uint32)((sint16)rsin(angle_idx)) << 4;
}

static uint32 apply_stage(uint32 group)
{
    ROAD_POSITION placement_position;
    ROAD_ROUTE geometry;
    sint16 matrix[9];
    MISSION_PLACEMENT *list = mission_placements.stages[group].entries;
    sint32 count = mission_placements.stages[group].count;
    RIDER_ACTOR *primary = rider_actor_roots.primary;
    uint32 player_count = actor_pool_state[0].active_count;
    uint32 remaining[2];
    uint32 actor_index = 0;
    uint32 options = 1;
    sint32 entry_index;
    FUNCTION_MARKER(0x800C9420, "RASHCDG.BIN");
    remaining[0] = (uint16)actor_pool_state[1].active_count;
    remaining[1] = remaining[0];
    mission_placements.first_passing_actor = NULL;
    if (count <= 0)
        return 0x800D0000;
    XASSERT(primary != NULL);
    XASSERT(primary);

    for (entry_index = 0; entry_index < count; ++entry_index)
    {
        MISSION_PLACEMENT *entry = &list[entry_index];
        uint32 kind = entry->attributes >> 12 & 15;
        sint32 selector = ((sint32)entry->attributes) >> 16;
        sint32 angle = -((((sint32)(entry->attributes << 20)) >> 8) / 360);
        if (((sint32)((uint32)primary->motion.spatial.road_position.direction)) < 0)
        {
            entry->progress = 0 - entry->progress;
            entry->lateral = 0 - entry->lateral;
            angle = (angle + 2048) % 4096;
        }
        if (kind == 0)
        {
            uint32 wanted = (primary->descriptor->kind_flags & 15) == 0;
            uint32 candidate_kind = 2;
            if (actor_index < player_count)
            {
                do
                {
                    uint32 candidate_idx = actor_index + 1;
                    if (candidate_kind == wanted)
                        break;
                    XASSERT(actor_pool_state[0].allocation.reservation && candidate_idx < actor_pool_state[0].capacity && candidate_idx < RIDER_ACTOR_LIMIT);

                    candidate_kind = rider_actors[candidate_idx].descriptor->kind_flags & 15;
                    ++actor_index;
                } while (actor_index < player_count);
            }
            {
                XASSERT(actor_pool_state[0].allocation.reservation && actor_index < actor_pool_state[0].capacity && actor_index < RIDER_ACTOR_LIMIT);

                RIDER_ACTOR *selected_rider = &rider_actors[actor_index];
                RIDER_BODY_STATE *secondary_body;
                if (!mission_placements.leader)
                    mission_placements.leader = selected_rider;
                if (!group)
                    selected_rider->physics->max_speed = 0x00141DDD;
                selected_rider->motion.spatial.road_position.route_key = race_rules_checkpoint_route(1);
                selected_rider->motion.spatial.road_position.progress = (race_rules_checkpoint_progress(1) << 16) + entry->progress;
                selected_rider->motion.spatial.road_position.direction = primary->motion.spatial.road_position.direction;
                selected_rider->motion.spatial.collision.heading = angle;
                selected_rider->motion.spatial.participation_flags.word = selected_rider->motion.spatial.participation_flags.word & 0xFFFF0000 | 1;
                selected_rider->motion.spatial.route.state.lateral = entry->lateral;
                rider_activate_participation(selected_rider);
                if (group)
                {
                    secondary_body = selected_rider->motion.body;
                    rider_body_require(secondary_body);
                    rider_event_at(&selected_rider->events, 1)->arg = (uint16)224;
                    rider_event_set_count(&selected_rider->events, (uint8)2);
                    rider_event_at(&selected_rider->events, 1)->code = (uint16)0;
                    secondary_body->mode = 4;
                }
            }
        }
        else if (kind == 1)
        {
            uint32 current_kind = primary->descriptor->kind_flags & 15;
            uint32 high_group = selector >= 17;
            uint32 desired = current_kind ? (high_group ? 0 : current_kind) : high_group;
            uint32 side = high_group ? 0 : 1;
            const ROAD_PIECE *source;
            uint32 event;
            const ROAD_BLOCK *segment;
            uint32 candidate_kind = 2;
            while (remaining[side] > 0 && candidate_kind != desired)
            {
                --remaining[side];
                XASSERT(actor_pool_state[0].allocation.reservation && remaining[side] < actor_pool_state[0].capacity && remaining[side] < RIDER_ACTOR_LIMIT);

                candidate_kind = rider_actors[remaining[side]].descriptor->kind_flags & 15;
            }

            XASSERT(actor_pool_state[0].allocation.reservation && remaining[side] < actor_pool_state[0].capacity && remaining[side] < RIDER_ACTOR_LIMIT);

            RIDER_ACTOR *placed_rider = &rider_actors[remaining[side]];
            RIDER_BODY_STATE *placed_body = placed_rider->motion.body;
            rider_body_require(placed_body);
            if (placed_rider->motion.paired_rider != NULL)
            {
                RIDER_ACTOR *linked = primary->motion.paired_rider;
                XASSERT(linked);

                RIDER_BODY_STATE *linked_body = linked->motion.body;
                rider_body_require(linked_body);
                linked_body->action_flags |= 0x60;
                RIDER_BODY_STATE *primary_body = primary->motion.body;
                rider_body_require(primary_body);
                primary_body->action_flags |= 0x10;
            }
            if (((sint8)placed_body->model.transform_mode) == 1)
                model_detach_child(&placed_rider->motion.model, &placed_body->model, (placed_rider->motion.paired_rider != NULL) != 0);
            placed_body->model.transform_mode = 3;
            placement_position.route_key = race_rules_checkpoint_route(1);
            placement_position.direction = primary->motion.spatial.road_position.direction;
            placement_position.progress = (race_rules_checkpoint_progress(1) << 16) + entry->progress;
            placed_body->spatial.road_position.route_key = placement_position.route_key;
            placed_body->spatial.road_position.direction = placement_position.direction;
            placed_body->spatial.road_position.progress = placement_position.progress;
            placed_body->spatial.route.state.lateral = entry->lateral;
            segment = road_select_actor_block(NULL, NULL, &placement_position);
            uint32 geometry_result = 0;
            if (segment)
            {
                geometry_result = road_route_from_block_position(segment, &placement_position, &geometry);
            }
            if (!segment || !geometry_result)
                goto next_entry;
            placed_body->spatial.route = geometry;
            source = geometry.state.piece_ref;
            XASSERT(source != NULL);
            XASSERT(source);

            vector3_add_scaled(source->origin.values, source->tangent, geometry.state.progress, placed_body->spatial.position.values);
            vector3_add_scaled(placed_body->spatial.position.values, source->normal, entry->lateral, placed_body->spatial.position.values);
            placed_body->spatial.collision.origin.y = 0;
            placed_body->spatial.world_basis.values[3] = ((uint16)-source->side_axis[0]);
            placed_body->spatial.world_basis.values[4] = ((uint16)-source->side_axis[1]);
            placed_body->spatial.world_basis.values[5] = ((uint16)-source->side_axis[2]);
            placed_body->spatial.world_basis.values[6] = source->tangent[0];
            placed_body->spatial.world_basis.values[7] = source->tangent[1];
            placed_body->spatial.world_basis.values[8] = source->tangent[2];
            placed_body->spatial.world_basis.values[0] = source->normal[0];
            placed_body->spatial.world_basis.values[1] = source->normal[1];
            placed_body->spatial.world_basis.values[2] = source->normal[2];
            {
                const sint16 rotation_axis[3] = {(uint16)source->side_axis[0], (uint16)source->side_axis[1], (uint16)source->side_axis[2]};
                sint16 rotation_matrix[9];
                uint32 rotation_index;
                matrix_from_axis_angle(rotation_axis, angle, rotation_matrix);
                for (rotation_index = 0; rotation_index < 9; ++rotation_index)
                {
                    matrix[rotation_index] = rotation_matrix[rotation_index];
                }
            }
            matrix_multiply_gte(placed_body->spatial.world_basis.values, matrix, placed_body->spatial.world_basis.values);
            placed_body->spatial.direction.x = placed_body->spatial.world_basis.values[6];
            placed_body->spatial.direction.y = placed_body->spatial.world_basis.values[7];
            placed_body->spatial.direction.z = placed_body->spatial.world_basis.values[8];
            memory_copy_halfwords(9, placed_body->spatial.world_basis.values, placed_body->spatial.collision.basis.values);
            update_heading(&placed_body->spatial, &placed_body->descriptor);
            placed_body->spatial.participation_flags.word = placed_body->spatial.participation_flags.word & 0xFFFF0000 | 1;
            road_refresh_actor(&placed_body->spatial, &placed_body->descriptor, &placed_body->model.flags, &placed_body->model);
            if (desired == current_kind)
            {
                event = (((uint16)placed_body->descriptor.state.tag) & 2) ? 65 : 66;
                if (placed_body->descriptor.state.tag & 2 && !(placed_body->action_flags & 0x40))
                {
                    XASSERT(placed_body->rider);

                    RIDER_STATE *descriptor = placed_body->rider->descriptor;
                    descriptor->inventory.selected_item = (uint8)5;
                    descriptor->inventory.selected_amount = (uint8)0;
                    rider_item_attach(placed_body, 0);
                    event = 65;
                }
                model_select_material(&placed_body->model, 151);
                placed_body->model.flags = placed_body->model.flags & 0xFFFC0FFF | 0x00029000;
            }
            else
            {
                XASSERT(placed_body->rider);

                RIDER_STATE *descriptor = placed_body->rider->descriptor;
                descriptor->inventory.selected_item = (uint8)2;
                descriptor->inventory.selected_amount = (uint8)0;
                rider_item_attach(placed_body, 0);
                event = 64;
            }
            rider_event_at(&placed_rider->events, 1)->arg = (uint16)224;
            rider_event_at(&placed_rider->events, 1)->code = (uint16)0;
            rider_event_set_count(&placed_rider->events, (uint8)2);
            options |= 0x800 | (((3 * ((uint32)runtime_frame_sample() & 0xFF)) >> 7) + 5) << 16;
            actor_play_action(event, &placed_body->model, options);
        }
        else if (kind == 3)
        {
            /* Passing and arena inputs occupy separate original stack slots */
            SCENE_PASSING_PLACEMENT passing_spec = {0};
            PASSING_ACTOR_STATE *passing;
            const ROAD_PIECE *source;
            passing_spec.placement.route_key_le = race_rules_checkpoint_route(1);
            passing_spec.placement.progress_le = (race_rules_checkpoint_progress(1) << 16) + entry->progress;
            passing_spec.placement.selector_le = (uint16)selector;
            passing_spec.placement.direction_le = ((uint16)primary->motion.spatial.road_position.direction);
            passing_spec.turn_le = (uint16)(3 - 2 * (entry_index & 1));
            passing = passing_actor_spawn_from_placement(&passing_spec, primary);
            if (!passing)
                goto next_entry;
            if (!group)
            {
                passing->spatial.motion_response.state.parameter = 0x00026666;
                passing->spatial.speed = 0;
                if (!mission_placements.first_passing_actor)
                    mission_placements.first_passing_actor = passing;
                goto next_entry;
            }
            source = passing->spatial.route.state.piece_ref;
            passing->spatial.motion_response.state.parameter = 0;
            passing->spatial.speed = 0;
            XASSERT(source != NULL);
            XASSERT(source);

            vector3_add_scaled(source->origin.values, source->tangent, passing->spatial.route.state.progress, passing->spatial.position.values);
            vector3_add_scaled(passing->spatial.position.values, source->normal, entry->lateral, passing->spatial.position.values);
            {
                const sint16 rotation_axis[3] = {(uint16)source->side_axis[0], (uint16)source->side_axis[1], (uint16)source->side_axis[2]};
                sint16 rotation_matrix[9];
                uint32 rotation_index;
                matrix_from_axis_angle(rotation_axis, angle, rotation_matrix);
                for (rotation_index = 0; rotation_index < 9; ++rotation_index)
                {
                    matrix[rotation_index] = rotation_matrix[rotation_index];
                }
            }
            matrix_multiply_gte(passing->spatial.world_basis.values, matrix, passing->spatial.world_basis.values);
            passing->spatial.direction.x = passing->spatial.world_basis.values[6];
            passing->spatial.direction.y = passing->spatial.world_basis.values[7];
            passing->spatial.direction.z = passing->spatial.world_basis.values[8];
            update_heading(&passing->spatial, &passing->descriptor);
        }
        else if (kind == 4)
        {
            const ROAD_BLOCK *segment;
            const ROAD_PIECE *source;
            SCENE_PLACEMENT specification = {0};
            specification.route_key_le = race_rules_checkpoint_route(1);
            specification.progress_le = (race_rules_checkpoint_progress(1) << 16) + entry->progress;
            specification.selector_le = (uint16)selector;
            specification.orientation_flags_le = 3;
            specification.direction_le = ((uint16)primary->motion.spatial.road_position.direction);
            specification.participation_flags_le = (uint16)selector;
            placement_position.route_key = specification.route_key_le;
            placement_position.direction = ((sint16)specification.direction_le);
            placement_position.progress = specification.progress_le;
            segment = road_select_actor_block(NULL, NULL, &placement_position);
            uint32 geometry_result = 0;
            if (segment)
            {
                geometry_result = road_route_from_block_position(segment, &placement_position, &geometry);
            }
            if (segment && geometry_result)
            {
                source = geometry.state.piece_ref;
                XASSERT(source != NULL);
                XASSERT(source);

                vector3_add_scaled(source->origin.values, source->tangent, geometry.state.progress, specification.position_le);
                vector3_add_scaled(specification.position_le, source->normal, entry->lateral, specification.position_le);
                {
                    const sint16 rotation_axis[3] = {(uint16)source->side_axis[0], (uint16)source->side_axis[1], (uint16)source->side_axis[2]};
                    sint16 rotation_matrix[9];
                    uint32 rotation_index;
                    matrix_from_axis_angle(rotation_axis, angle, rotation_matrix);
                    for (rotation_index = 0; rotation_index < 9; ++rotation_index)
                    {
                        matrix[rotation_index] = rotation_matrix[rotation_index];
                    }
                }
                vector3_rotate_short(source->tangent, matrix, specification.orientation_le);
                arena_forward_spawn_from_placement(&specification, primary);
            }
        }
    next_entry:;
    }

    return 0;
}

uint32 mission_update_race_phase(void)
{
    SESSION_STATE *race = cur_session;
    RIDER_ACTOR *primary = rider_actor_roots.primary;
    XASSERT(primary);

    RIDER_STATE *descriptor = primary->descriptor;
    RIDER_EVENT event = {0};
    uint32 time_expired;
    sint32 spawn_progress_offset = (sint8)race_rules.mission_offset * 65536;
    FUNCTION_MARKER(0x800C8D5C, "RASHCDG.BIN");
    switch (race->mission_phase)
    {
        case 1:
        {
            uint32 race_ticks = race->race_ticks;
            primary->dynamics.event_time = 0;
            primary->motion.state_flags &= 0xFFFFFDFF;
            time_expired = ((sint32)session_state.race_timing.time_limit_ticks) < ((sint32)race_ticks);
            if (time_expired)
            {
                descriptor->finish_ticks = race_ticks;
                descriptor->rank = (uint8)0xFA;
            }
            apply_stage(time_expired ^ 1);
            if (time_expired)
            {
                primary = rider_actor_roots.primary;
                XASSERT(primary);
                uint32 player = primary->motion.descriptor.state.tag;
                XASSERT(player < CAMERA_COUNT);

                CAMERA *camera = &cameras[player];
                const RIDER_ACTOR *leader = mission_placements.leader;
                camera->director.scene_idx = 6;
                camera_director_set_actor(camera, leader ? (&leader->motion.spatial) : (NULL));
                camera->effect_flags |= 0x12;
                camera_request_mode(camera, 12);
                primary = rider_actor_roots.primary;
                XASSERT(primary);
                primary->motion.input_flags |= 0x20000000;
            }
            return time_expired;
        }

        case 2:
        {
            const RIDER_EVENT *contact;
            primary->dynamics.event_time = 0;
            primary->speed.target_speed = 0;
            primary->motion.input_flags |= 0x28000000;
            primary->motion.state_flags &= 0xFFFFFDFF;
            uint32 queued = rider_event_count(&primary->events);
            XASSERT(queued <= RIDER_EVENT_CAPACITY);

            if (!queued)
                return 0;
            contact = rider_event_at(&primary->events, queued - 1);
            if (!contact->code)
                return 0;
            if ((uint32)contact->code == 18)
                return 1;
            rider_events_clear(&primary->events);
            event.code = (uint16)2;
            event.arg = (uint16)224;
            rider_event_enqueue(primary, &event, 0);
            primary = rider_actor_roots.primary;
            XASSERT(primary);
            descriptor = primary->descriptor;
            descriptor->collision_speed_scale = (uint8)64;
            const ROAD_PIECE *exit_piece = primary->motion.spatial.route.state.piece_ref;
            XASSERT(exit_piece);

            vector3_add_scaled(exit_piece->origin.values, exit_piece->tangent, primary->motion.spatial.route.state.progress, mission_placements.exit_camera_position.values);
            {
                primary = rider_actor_roots.primary;
                XASSERT(primary);
                uint32 player = primary->motion.descriptor.state.tag;
                XASSERT(player < CAMERA_COUNT);

                CAMERA *camera = &cameras[player];
                const RIDER_ACTOR *paired = rider_actor_roots.primary->motion.paired_rider;
                const RIDER_BODY_STATE *linked_body = paired ? paired->motion.body : (NULL);
                camera->director.scene_idx = 3;
                camera->director.target.position = linked_body ? linked_body->spatial.position.values : (NULL);
                camera->effect_flags |= 0x12;
                camera->director.target.participation = linked_body ? (&linked_body->spatial.participation_flags.word) : (NULL);
                camera_request_mode(camera, 12);
            }
            return 0;
        }

        case 3:
        {
            sint32 direction = (race_rules_checkpoint_progress(4) < race_rules_checkpoint_progress(3)) ? (-1) : 1;
            uint32 kind = descriptor->kind_flags & 15;
            sint32 count = (*actor_pools[0].last_idx);
            uint32 rider_index = 0;
            primary->motion.input_flags &= 0xD7FFFFFF;
            descriptor->collision_speed_scale = race_rules.collision_speed_scale;
            race_rules.police_enabled = 1;
            mission_placements.travel_direction = direction;
            if (direction < 0)
                spawn_progress_offset = -spawn_progress_offset;
            while (count >= 0)
            {
                XASSERT(actor_pool_state[0].allocation.reservation && rider_index < actor_pool_state[0].capacity && rider_index < RIDER_ACTOR_LIMIT);

                RIDER_ACTOR *selected_rider = &rider_actors[rider_index];
                RIDER_STATE *actor_descriptor = selected_rider->descriptor;
                if (((uint32)(actor_descriptor->kind_flags & 15)) == kind && selected_rider != rider_actor_roots.primary)
                {
                    direction = mission_placements.travel_direction;
                    selected_rider->motion.spatial.road_position.route_key = race_rules_checkpoint_route(3);
                    selected_rider->motion.spatial.road_position.direction = direction;
                    selected_rider->speed.target_speed = 0;
                    selected_rider->motion.spatial.speed = 0;
                    selected_rider->motion.spatial.road_position.progress = (race_rules_checkpoint_progress(3) << 16) + ((uint32)spawn_progress_offset);
                    actor_descriptor->collision_speed_scale = race_rules.collision_speed_scale;
                    selected_rider->dynamics.event_time = 0;
                    selected_rider->motion.state_flags &= 0xFFFFFDFF;
                    spawn_progress_offset += (direction < 0) ? (-393216) : 393216;
                    rider_restore_participation(selected_rider, 1);
                    RIDER_BODY_STATE *secondary_body = selected_rider->motion.body;
                    rider_body_require(secondary_body);
                    rider_event_at(&selected_rider->events, 0)->code = (uint16)1;
                    uint32 variant = secondary_body->descriptor.state.geometry_kind;
                    XASSERT(variant < sizeof(body_initial_materials));

                    model_select_material(&secondary_body->model, body_initial_materials[variant]);
                    secondary_body->model.flags = secondary_body->model.flags & 0xFFFC0FFF | (kind ? 4 : 8) << 12;
                }
                --count;
                ++rider_index;
            }

            return 0;
        }

        case 4:
        {
            sint32 count = (*actor_pools[0].last_idx);
            uint32 rider_index = 0;
            uint32 kind = descriptor->kind_flags & 15;
            race_rules.police_enabled = 0;
            race_rules.traffic_enabled = 0;
            primary->motion.input_flags |= 0x28000000;
            while (count >= 0)
            {
                XASSERT(actor_pool_state[0].allocation.reservation && rider_index < actor_pool_state[0].capacity && rider_index < RIDER_ACTOR_LIMIT);

                RIDER_ACTOR *selected_rider = &rider_actors[rider_index];
                if (((uint32)(selected_rider->descriptor->kind_flags & 15)) != kind)
                {
                    rider_events_clear(&selected_rider->events);
                    event.code = (uint16)2;
                    event.arg = (uint16)224;
                    rider_event_enqueue(selected_rider, &event, 1);
                }
                --count;
                ++rider_index;
            }

            primary = rider_actor_roots.primary;
            XASSERT(primary);
            uint32 player = primary->motion.descriptor.state.tag;
            XASSERT(player < CAMERA_COUNT);

            camera_request_mode(&cameras[player], 10);
            return 0;
        }

        case 5:
            descriptor->finish_ticks = race->race_ticks;
            descriptor->rank = (uint8)0xF9;
            cameras[0].effect_flags |= 0x14;
            return 0;

        default:
            return 0;
    }
}
