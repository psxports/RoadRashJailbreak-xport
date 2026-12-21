#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>

#include "rider.h"
#include "hd.h"
#include "resource_io.h"
#include "actors.h"
#include "animation.h"
#include "effects.h"
#include "camera.h"
#include "race_audio.h"
#include "audio.h"
#include "runtime.h"
#include "audio_stream.h"
#include "resource_stream.h"
#include "track_map.h"
#include "geometry.h"
#include "psx.h"
#include "common.h"
#include "model.h"
#include "session.h"
#include "collision.h"
#include "xport.h"
#include "rider_body.h"
#include "race.h"
#include "road_route.h"
#include "scene_resources.h"
#include "ambient_actors.h"
#include "traffic.h"
#include "race_hud.h"
#include "mission_placements.h"
#include "passing_actors.h"

RIDER_ACTOR rider_actors[RIDER_ACTOR_LIMIT];
RIDER_MOVEMENT_QUEUE rider_movement_queue;

static void deactivate_participation(RIDER_ACTOR *rider);

void rider_actor_reset_auxiliary(void)
{
    uint32 index;
    rider_movement_queue.count = 0;
    for (index = 0; index < RIDER_ACTOR_LIMIT; ++index)
    {
        rider_actors[index].events = (RIDER_EVENT_QUEUE){0};
    }
    for (index = 0; index < RIDER_ACTOR_LIMIT; ++index)
    {
        rider_actors[index].descriptor = NULL;
    }
    for (index = 0; index < RIDER_ACTOR_LIMIT; ++index)
    {
        rider_actors[index].speed = (RIDER_SPEED_CONTROL){0};
    }
    for (index = 0; index < RIDER_ACTOR_LIMIT; ++index)
    {
        rider_actors[index].contact = (RIDER_CONTACT){0};
    }
    for (index = 0; index < RIDER_ACTOR_LIMIT; ++index)
    {
        rider_actors[index].dynamics = (RIDER_DYNAMICS){0};
    }
    for (index = 0; index < RIDER_ACTOR_LIMIT; ++index)
    {
        rider_actors[index].controls = (RIDER_CONTROLS){0};
    }
    for (index = 0; index < RIDER_ACTOR_LIMIT; ++index)
    {
        rider_actors[index].pose = (RIDER_POSE){0};
    }
}

void rider_actor_reset_physics(void)
{
    uint32 index;
    for (index = 0; index < RIDER_ACTOR_LIMIT; ++index)
    {
        rider_actors[index].physics = NULL;
    }
}

static void rider_reset_pool_events(uint32 event_type)
{
    RIDER_EVENT event = {0};
    RIDER_ACTOR *actor, *linked;
    uint32 slot = 0;
    sint32 remaining;
    FUNCTION_MARKER(0x800901A8, "RASHCDG.BIN");
    remaining = (*actor_pools[0].last_idx);
    if (remaining >= 0)
        do
        {
            XASSERT(slot < RIDER_ACTOR_LIMIT && slot < actor_pool_state[0].capacity);

            actor = &rider_actors[slot];
            rider_events_clear(&actor->events);
            event.code = ((uint16)event_type);
            event.arg = (uint16)224;
            rider_event_enqueue(actor, &event, 1);
            if (rider_body_require(actor->motion.body)->action_flags & 0x10)
            {
                linked = actor->motion.paired_rider;
                XASSERT(linked);

                rider_events_clear(&linked->events);
                linked = actor->motion.paired_rider;
                XASSERT(linked);

                rider_event_enqueue(linked, &event, 1);
            }
            --remaining;
            ++slot;
        } while (remaining >= 0);
    return;
}

void rider_init_pool_velocity(void)
{
    RIDER_ACTOR *actor;
    uint32 slot = 0;
    SESSION_STATE *owner;
    uint32 speed;
    const uint32 *table;
    sint16 direction[3];
    VEC3 velocity;
    sint32 remaining;
    FUNCTION_MARKER(0x800696B8, "RASHCDI.BIN");
    remaining = (*actor_pools[0].last_idx);
    if (remaining < 0)
        return;
    do
    {
        XASSERT(slot < RIDER_ACTOR_LIMIT && slot < actor_pool_state[0].capacity);

        actor = &rider_actors[slot];
        owner = cur_session;
        if (actor->motion.descriptor.state.tag < owner->player_count && (actor->descriptor->kind_flags & 15) == 2)
            speed = session_state.race_control.alternate_spawn_side ? race_rules.alternate_player_start_speed[owner->difficulty] : 0;
        else
        {
            table = session_state.race_control.alternate_spawn_side ? race_rules.alternate_rider_start_speed : race_rules.pursuit_rider_start_speed;
            speed = table[cur_session->difficulty];
        }
        actor->speed.target_speed = speed;
        speed = actor->speed.target_speed;
        actor->motion.spatial.speed = speed;
        actor->motion.speed = speed;
        direction[0] = actor->motion.spatial.direction.x;
        direction[1] = actor->motion.spatial.direction.y;
        direction[2] = actor->motion.spatial.direction.z;
        vector3_scale_short(speed, direction, velocity.values);
        actor->motion.spatial.movement.x = velocity.x;
        actor->motion.spatial.movement.y = velocity.y;
        actor->motion.spatial.movement.z = velocity.z;
        --remaining;
        ++slot;
    } while (remaining >= 0);
    return;
}

uint32 rider_count_kind(uint32 kind, uint32 *attached_out)
{
    uint32 total = 0;
    uint32 attached = 0;
    RIDER_ACTOR *actor;
    uint32 slot = 0;
    sint32 remaining;
    FUNCTION_MARKER(0x80068614, "RASHCDI.BIN");
    remaining = (*actor_pools[0].last_idx);
    while (remaining >= 0)
    {
        XASSERT(slot < RIDER_ACTOR_LIMIT && slot < actor_pool_state[0].capacity);

        actor = &rider_actors[slot];
        if ((uint32)(actor->descriptor->kind_flags & 15) == kind)
        {
            ++total;
            if (((uint16)actor->motion.spatial.participation_flags.word))
                ++attached;
        }
        --remaining;
        ++slot;
    }
    *attached_out = attached;
    return total;
}

void rider_reset_pool_motion(void)
{
    RIDER_ACTOR *actor;
    uint32 slot = 0;
    sint32 remaining;
    FUNCTION_MARKER(0x80067784, "RASHCDI.BIN");
    remaining = (*actor_pools[0].last_idx);
    while (remaining >= 0)
    {
        XASSERT(slot < RIDER_ACTOR_LIMIT && slot < actor_pool_state[0].capacity);

        actor = &rider_actors[slot];
        actor->pose.contact_ref = (RIDER_SUPPORT){0};
        rider_reset_motion(actor);
        --remaining;
        ++slot;
    }
    return;
}

void rider_init_start_event_timers(void)
{
    sint32 remaining = (*actor_pools[0].last_idx);
    uint32 index = 0;
    uint32 eligible = 0;

    FUNCTION_MARKER(0x80090270, "RASHCDG.BIN");
    while (remaining >= 0)
    {
        SESSION_STATE *state = cur_session;
        XASSERT(index < actor_pool_state[0].capacity && index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[index];

        if ((sint16)((uint16)rider->motion.spatial.participation_flags.word) == 0 && rider->motion.descriptor.state.tag >= state->player_count && (rider->descriptor->kind_flags & 15) != 2)
            ++eligible;
        --remaining;
        ++index;
    }

    remaining = (*actor_pools[0].last_idx);
    index = 0;
    while (remaining >= 0)
    {
        SESSION_STATE *state = cur_session;
        XASSERT(index < actor_pool_state[0].capacity && index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[index];
        RIDER_STATE *rider_state = rider->descriptor;

        if ((rider_state->kind_flags & 15) != 2 || rider->motion.descriptor.state.tag < state->player_count)
        {
            if ((sint16)((uint16)rider->motion.spatial.participation_flags.word) != 0)
            {
                sint32 rank = rider_state->rank - (sint32)eligible - 1;
                uint16 start_delay;

                if (rank < 0)
                    rank = 0;
                start_delay = rank / 2 ? (uint16)(4 * (rank / 2)) : 1u;
                rider_event_at(&rider->events, 0)->timer = start_delay;
                if (rider_body_require(rider->motion.body)->action_flags & 0x10)
                {
                    RIDER_ACTOR *linked = rider->motion.paired_rider;
                    XASSERT(linked);

                    uint32 slot = ((sint8)rider_event_count(&linked->events));

                    if (slot)
                        rider_event_at(&linked->events, slot - 1)->timer = start_delay;
                }
            }
            else
            {
                rider_event_at(&rider->events, 0)->timer = (uint16)1;
            }
        }
        --remaining;
        ++index;
    }
    return;
}

uint32 rider_find_nearest(const RIDER_ACTOR *source)
{
    XASSERT(source != NULL);
    XASSERT(source);

    uint32 column_end;
    uint32 row_end;
    uint32 delta_x_bits;

    uint32 delta_z_bits;

    sint32 source_x = source->motion.spatial.position.x;
    sint32 source_z = source->motion.spatial.position.z;
    uint32 source_id = source->motion.descriptor.state.tag;
    uint32 column_origin = (((sint32)(source_x - collision_state.origin_x[0])) >> 21) + 11;
    uint32 row_origin = (((sint32)(source_z - collision_state.origin_z[0])) >> 21) + 11;
    uint32 player_count = cur_session->player_count;
    uint32 search_extent = 1;
    uint32 grid_page;
    uint32 nearest_id = 224;
    sint32 nearest_distance = 0x7FFF0000;
    FUNCTION_MARKER(0x8008B428, "RASHCDG.BIN");
    if (player_count != 1 && (column_origin >= 24 || row_origin >= 24))
    {
        column_origin = (((sint32)(source_x - collision_state.origin_x[1])) >> 21) + 11;
        row_origin = (((sint32)(source_z - collision_state.origin_z[1])) >> 21) + 11;
        row_origin += 24u << (((uint32)(((sint32)row_origin) >> 31)) & 31);
    }
    grid_page = (((sint32)row_origin) >= 24 && ((sint32)row_origin) < ((sint32)(24u << (cur_session->player_count - 1 & 31)))) ? 24 : 0;
    row_origin -= grid_page;
    while (column_origin < 24 || row_origin < 24 || column_origin + search_extent < 24 || row_origin + search_extent < 24)
    {
        uint32 first_column = (((sint32)column_origin) < 0) ? 0 : column_origin;
        uint32 first_row = (((sint32)row_origin) < 0) ? 0 : row_origin;
        sint32 column_limit = (column_end = column_origin + search_extent, ((((sint32)(column_end - 24)) < 0) ? column_end : 24));
        sint32 row_limit = (row_end = row_origin + search_extent, ((((sint32)(row_end - 24)) < 0) ? row_end : 24));
        uint32 row;
        for (row = first_row; ((sint32)row) < row_limit; ++row)
        {
            uint32 column;
            for (column = first_column; ((sint32)column) < column_limit; ++column)
            {
                uint32 link = collision_state.cells[grid_page + row][column];
                if (link != 128)
                {
                    do
                    {
                        XASSERT(link < COLLISION_LINK_COUNT);

                        uint32 encoded = collision_state.links[link].actor_id;
                        if (encoded >> 5 == 0)
                        {
                            uint32 slot = encoded & 31;
                            XASSERT(actor_pool_state[0].allocation.reservation && slot < actor_pool_state[0].capacity && slot < RIDER_ACTOR_LIMIT);

                            const RIDER_ACTOR *candidate = &rider_actors[slot];
                            uint32 identity = candidate->motion.descriptor.state.tag;
                            if (identity != source_id)
                            {
                                uint32 x = candidate->motion.spatial.position.x;
                                uint32 live_source_x = source->motion.spatial.position.x;
                                uint32 z = candidate->motion.spatial.position.z;
                                uint32 live_source_z = source->motion.spatial.position.z;
                                uint32 dx = (delta_x_bits = x - live_source_x, ((sint32)delta_x_bits < 0 ? (0 - delta_x_bits) : delta_x_bits));
                                uint32 dz = (delta_z_bits = z - live_source_z, ((sint32)delta_z_bits < 0 ? (0 - delta_z_bits) : delta_z_bits));
                                sint32 distance = dx + dz - ((sint32)((((sint32)dx) < ((sint32)dz)) ? dx : dz)) / 2;
                                if (distance < nearest_distance)
                                {
                                    nearest_distance = distance;
                                    nearest_id = identity;
                                }
                            }
                        }
                        link = collision_state.links[link].next;
                    } while (link != 128);
                }
            }
        }

        search_extent += 2;
        --column_origin;
        --row_origin;
        if (nearest_id != 224)
            return nearest_id;
    }

    return nearest_id;
}

uint32 rider_setup_load(RIDER_SETUP_TABLE *setup)
{
    char path[128];
    uint32 handle;
    uint32 bytes;
    uint32 close_status;
    sint32 length;
    FUNCTION_MARKER(0x80064B44, "RASHCDI.BIN");
    length = snprintf(path, sizeof(path), "DATA\\LEVEL%d.BI", (sint32)(cur_session->difficulty + 1));
    XASSERT(!(!setup || length < 0 || (uint32)length >= sizeof(path)));

    handle = data_file_open_device(path, data_file_service.default_device);
    XASSERT((sint32)handle >= 0);
    bytes = data_file_read_bytes(handle, setup->records, RIDER_SETUP_FILE_BYTES);
    close_status = data_file_close_handle(handle);
    XASSERT(!(bytes != RIDER_SETUP_FILE_BYTES));

    return close_status;
}

static uint32 rider_apply_setup(RIDER_ACTOR *rider, const RIDER_SETUP_TABLE *resources, uint32 variant)
{
    const RIDER_SETUP_RECORD *record;
    SESSION_STATE *state;
    RIDER_STATE *descriptor;
    uint32 index;
    uint32 reset = 0;
    FUNCTION_MARKER(0x80064C0C, "RASHCDI.BIN");
    state = cur_session;
    if (variant - 2 < 16)
        reset = (uint32)state->race_mode == 34 ? (state->reload_flags & 1) != 0 : 1;
    else if (variant - 2 < 18)
        reset = 1;
    else if (!(state->race_mode & 32) && (uint32)state->race_mode != 1 && (uint32)state->race_mode != 8 || game_options.flags & 8)
        reset = 1;
    else if (!state->difficulty && state->reload_flags & 1)
        reset = 1;
    XASSERT(rider != NULL);
    XASSERT(rider);

    descriptor = rider->descriptor;
    descriptor->label_id = (uint8)0;
    descriptor->attack_reach = 0x10000;
    XASSERT(rider->motion.body != NULL);
    XASSERT(rider->motion.body);

    rider->motion.body->spatial.mass = 0x4B0000;
    descriptor->base_strength = (uint8)128;
    descriptor->damage_factor = (uint8)128;
    descriptor->strength_limit = (uint8)128;
    descriptor->strength = (uint8)128;
    descriptor->reaction_levels = (uint8)255;
    descriptor->behavior_levels = (uint8)112;
    descriptor->reaction_period = (uint8)4;
    descriptor->collision_speed_scale = (uint8)123;
    memset(descriptor->strategy_weights, 32, 8);
    descriptor->action = (uint8)32;
    descriptor->base_durability = (uint8)255;
    descriptor->last_source = (uint8)31;
    descriptor->last_target = (uint8)31;
    if (reset)
    {
        descriptor->inventory.selected_amount = (uint8)0;
        descriptor->inventory.selected_item = (uint8)9;
        descriptor->inventory.inventory_mask = (uint16)1536;
        descriptor->inventory.packed_amounts = 0;
    }
    memset(descriptor->peer_bias, 0, 20);
    if (resources)
    {
        XASSERT(!(variant >= RIDER_SETUP_CAPACITY));

        record = &resources->records[variant];
        if (record->variant == (sint32)variant)
        {
            descriptor->label_id = record->label_id;
            descriptor->kind_flags = record->kind_flags;
            descriptor->reaction_period = record->reaction_period;
            descriptor->attack_reach = record->attack_reach;
            for (index = 0; index < 4; ++index)
            {
                ((uint8 *)&rider->motion.body->spatial.mass)[index] = record->mass_le[index];
            }
            descriptor->damage_factor = record->damage_factor;
            descriptor->base_strength = record->base_strength;
            descriptor->strength_limit = record->strength_limit;
            descriptor->strength = record->strength;
            descriptor->reaction_levels = record->reaction_levels;
            for (index = 0; index < 20; ++index)
            {
                descriptor->peer_bias[index] = record->peer_bias[index];
            }
            if (reset)
                descriptor->inventory.inventory_mask = record->inventory_mask;
            descriptor->base_durability = record->base_durability;
            descriptor->collision_speed_scale = record->collision_speed_scale;
            for (index = 0; index < 8; ++index)
            {
                descriptor->strategy_weights[index] = record->strategy_weights[index];
            }
            descriptor->behavior_levels = record->behavior_levels;
            rider->motion.model.flags = rider->motion.model.flags & 0xFFFC0FFF | (record->rider_material & 63) << 12;
            rider->motion.body->model.flags = rider->motion.body->model.flags & 0xFFFC0FFF | (record->body_material & 63) << 12;
            for (index = 0; index < 4; ++index)
            {
                rider->motion.model.scale = rider->motion.model.scale & ~(0xFFu << (8 * index)) | (uint32)record->rider_scale[index] << (8 * index);
            }
            for (index = 0; index < 4; ++index)
            {
                rider->motion.body->model.scale = rider->motion.body->model.scale & ~(0xFFu << (8 * index)) | (uint32)record->body_scale[index] << (8 * index);
            }
        }
    }
    descriptor->reaction_ticks = 0;
    descriptor->finish_ticks = 0;
    descriptor->rank = (uint8)0;
    descriptor->flags = (uint8)0;
    descriptor->durability = descriptor->base_durability;
    descriptor->strength = descriptor->base_strength;
    descriptor->strength_limit = descriptor->base_strength;
    descriptor->action = descriptor->strategy_weights[0];
    uint32 player_rider = rider->motion.descriptor.state.tag < cur_session->player_count;
    if (player_rider)
        return player_rider;
    uint32 rider_kind = descriptor->kind_flags & 15;
    if (rider_kind == 2)
    {
        uint32 label_id = random_next() & 7;
        descriptor->label_id = (uint8)label_id;
        return label_id;
    }
    return rider_kind;
}

void rider_prepare_relations(RIDER_ACTOR *primary_rider)
{
    SESSION_STATE *state;
    RIDER_STATE *descriptor;
    uint32 kind;
    uint32 peer;
    uint32 index;
    const RIDER_KIND_TUNING *tuning;
    uint32 base_durability;
    sint32 relation;
    sint32 sum;
    FUNCTION_MARKER(0x800650A0, "RASHCDI.BIN");
    state = cur_session;
    descriptor = primary_rider->descriptor;
    if (primary_rider->motion.descriptor.state.tag < state->player_count)
    {
        if (state->race_mode & 1)
            return;
        index = 8 * (descriptor->kind_flags & 15) + 2;
        if (rider_actor_ids[index] == 31)
            return;
        base_durability = rider_states[index].base_durability;
        descriptor->base_durability = (uint8)base_durability;
        descriptor->durability = (uint8)base_durability;
    }
    else
    {
        relation = (state->race_mode & 4) ? 1 : (2 * (state->race_mode & 1));
        index = 0;
        do
        {
            descriptor = primary_rider->descriptor;
            kind = descriptor->kind_flags & 15;
            peer = rider_states[index].kind_flags & 15;
            tuning = &rider_kind_tuning[kind];
            if (kind == peer && cur_session->race_mode == 44)
                descriptor->peer_bias[index] = (uint8)0;
            else if (kind == peer && relation == 1 || kind != peer && peer != 2 && cur_session->race_mode == 44)
                descriptor->peer_bias[index] = (uint8)15;
            else
            {
                sum = ((sint8)descriptor->peer_bias[index]) + ((kind == peer) ? tuning->same_kind_bias : ((peer == 2) ? tuning->special_kind_bias : tuning->other_kind_bias));
                descriptor->peer_bias[index] = (uint8)((sum < -15) ? (-15) : ((sum > 15) ? 15 : sum));
            }
            ++index;
        } while (index < cur_session->player_count);
        if (relation < 2)
            for (index = 2; index < 18; ++index)
            {
                descriptor = primary_rider->descriptor;
                if (cur_session->race_mode == 44)
                    descriptor->peer_bias[index] = (uint8)-15;
                else
                {
                    peer = rider_states[index].kind_flags & 15;
                    tuning = &rider_kind_tuning[kind];
                    sum = ((sint8)descriptor->peer_bias[index]) + tuning->relation_bias[kind == peer][relation];
                    descriptor->peer_bias[index] = (uint8)((sum < -15) ? (-15) : ((sum > 15) ? 15 : sum));
                }
            }
    }
    descriptor = primary_rider->descriptor;
    index = rider_state_indices[primary_rider->motion.descriptor.state.tag];
    descriptor->peer_bias[index] = 128;
    return;
}

uint32 rider_actor_spawn_paired(RIDER_ACTOR *parent, const RIDER_SETUP_TABLE *resources, uint32 variant, sint32 slot)
{
    uint32 index;
    sint32 maximum;
    VEC3 origin;
    VEC3 paired_position;
    ACTOR_DIRECTION direction;
    FUNCTION_MARKER(0x800670FC, "RASHCDI.BIN");
    RIDER_ACTOR *new_actor = rider_actor_claim_slot(slot);
    XASSERT(new_actor);

    parent->motion.paired_rider = new_actor;
    new_actor->motion.paired_rider = parent;
    new_actor->list_node.next = NULL;
    new_actor->physics = parent->physics;
    new_actor->pose.contact_ref = (RIDER_SUPPORT){0};
    new_actor->motion.input_flags = parent->motion.input_flags;
    rider_reset_motion(new_actor);
    RIDER_BODY_STATE *new_body = rider_body_claim_slot(slot);
    XASSERT(new_body);

    new_actor->motion.body = new_body;
    new_body->rider = new_actor;
    new_actor->descriptor = &rider_states[variant];
    rider_state_indices[new_actor->motion.descriptor.state.tag] = (uint8)variant;
    rider_actor_ids[variant] = (uint8)new_actor->motion.descriptor.state.tag;
    rider_apply_setup(new_actor, resources, (parent->descriptor->kind_flags & 15) + 20);
    new_actor->motion.spatial.collision.half_width = 0x7333;
    new_actor->motion.spatial.collision.half_length = 0x8000;
    new_actor->motion.spatial.collision.height = 0x1CCCC;
    new_actor->events.packets[0].code = (uint16)1;
    new_actor->events.packets[0].arg = (uint16)224;
    rider_event_set_count(&new_actor->events, (uint8)1);
    new_actor->motion.spatial.mass = parent->motion.spatial.mass;
    if (cur_session->race_mode == 44)
        new_body->model.scale = 0x10000;
    uint32 clut_base = model_material_rider_clut_base(parent == rider_actor_roots.secondary);
    if (clut_base != 0xFFFFFFFF)
        new_body->model.flags = new_body->model.flags & 0xFFFC0FFF | (clut_base + 2 & 63) << 12;
    new_body->descriptor.state.geometry_kind = model_select_geometry(&new_body->model, 1, 9 * (parent->descriptor->kind_flags & 15) + cur_session->difficulty, 1);
    actor_init_collision_bounds(&new_body->spatial, &new_body->descriptor, &new_body->model, 0);
    new_body->action.group_idx = (uint8)41;
    new_body->mode = 1;
    new_body->action.attachment_slot = -1;
    new_body->attachment_animation = NULL;
    new_body->animation_instance = NULL, 1;
    new_body->action.queue_step = (uint8)0;
    new_body->action_flags = (uint8)0;
    new_body->model.flags |= 0x40000;
    new_body->action_selection = new_body->action_selection & ~0xffff | ((uint32)((uint16)224)) << 0;
    new_body->spatial.participation_flags.parts.active_flags = parent->motion.spatial.participation_flags.parts.active_flags;
    if (cur_session->team_setting[parent->motion.descriptor.state.tag])
    {
        new_body->action_flags = (uint8)(new_body->action_flags | 32);
        XASSERT(parent->motion.body != NULL);
        XASSERT(parent->motion.body);

        parent->motion.body->action_flags = (uint8)(parent->motion.body->action_flags | 16);
        model_attach_child(&parent->motion.model, &new_body->model, 2, 1);
    }
    if (cur_session->team_setting[parent->motion.descriptor.state.tag] == 2)
        new_body->action_flags = (uint8)(new_body->action_flags | 64);
    new_actor->motion.spatial.route = parent->motion.spatial.route;
    new_actor->motion.spatial.road_position = parent->motion.spatial.road_position;

    new_actor->motion.spatial.surface_contact = parent->motion.spatial.surface_contact;
    maximum = actor_pool_state[0].active_count;
    new_actor->motion.spatial.race_progress = parent->motion.spatial.race_progress;
    new_actor->motion.spatial.participation_flags.parts.active_flags = parent->motion.spatial.participation_flags.parts.active_flags;
    if (maximum >= 3)
    {
        index = 2;
        do
        {
            uint32 candidate = index & 0xFFFF;
            XASSERT(candidate < actor_pool_state[0].capacity && candidate < RIDER_ACTOR_LIMIT);

            RIDER_ACTOR *candidate_actor = &rider_actors[candidate];
            ++index;
            if (candidate_actor->motion.descriptor.state.geometry_kind >= 9 != parent->motion.descriptor.state.geometry_kind < 9)
            {
                index = actor_pool_state[0].active_count;
                parent->motion.spatial.collision.half_length = candidate_actor->motion.spatial.collision.half_length;
                parent->motion.spatial.collision.half_width = candidate_actor->motion.spatial.collision.half_width;
                parent->motion.spatial.collision.height = candidate_actor->motion.spatial.collision.height;
            }
        } while (((sint32)index) < maximum);
    }
    else
    {
        parent->motion.spatial.collision.half_length = 0xC000;
        parent->motion.spatial.collision.half_width = 0x4000;
        parent->motion.spatial.collision.height = 0x10000;
    }
    for (index = 0; index < 3; ++index)
    {
        origin.values[index] = parent->motion.spatial.position.values[index];
        direction.values[index] = parent->motion.spatial.world_basis.values[index];
    }

    vector3_add_scaled(origin.values, direction.values, parent->motion.spatial.collision.half_width + new_actor->motion.spatial.collision.half_width, paired_position.values);
    new_actor->motion.spatial.position.x = paired_position.x;
    new_actor->motion.spatial.position.y = paired_position.y;
    new_actor->motion.spatial.position.z = paired_position.z;

    new_actor->motion.spatial.collision.origin = new_actor->motion.spatial.position;

    new_actor->motion.spatial.previous_position = new_actor->motion.spatial.position;

    uint32 parent_half_length = parent->motion.spatial.collision.half_length;
    new_actor->motion.spatial.route.state.lateral = ((((sint32)(uint32)new_actor->motion.spatial.route.state.lateral) > 0) ? (new_actor->motion.spatial.route.state.lateral + parent_half_length) : (new_actor->motion.spatial.route.state.lateral - parent_half_length));
    return parent_half_length;
}

static uint32 select_setup_level(void)
{
    SESSION_STATE *owner;
    uint32 shift;
    uint32 divisor;
    sint32 quotient, limit;
    FUNCTION_MARKER(0x80065648, "RASHCDI.BIN");
    owner = cur_session;
    shift = (uint32)((sint16)owner->difficulty_setting) << 2 & 31;
    divisor = 0x8532 >> shift & 15;
    // Preserve the MIPS DIV result when an out-of-range selection yields zero
    quotient = divisor ? (sint32)owner->event_round / (sint32)divisor : ((sint32)owner->event_round >= 0 ? -1 : 1);
    limit = 0x123 >> shift & 15;
    if (quotient < limit)
        limit = quotient;
    return (0x148 >> shift & 15) - (uint32)limit;
}

static void rider_init_start_orientation(RIDER_ACTOR *rider, const ROAD_PIECE *piece, uint32 direction)
{
    sint16 rotation[9], matrix[9];
    sint16 axis[3];
    uint32 i;
    sint32 angle_scale = 0xA0000;
    FUNCTION_MARKER(0x800656A0, "RASHCDI.BIN");
    XASSERT(rider && piece);

    rider->motion.spatial.world_basis.values[6] = piece->normal[0];
    rider->motion.spatial.world_basis.values[7] = piece->normal[1];
    rider->motion.spatial.world_basis.values[6] = (uint16)-rider->motion.spatial.world_basis.values[6];
    rider->motion.spatial.world_basis.values[8] = piece->normal[2];
    rider->motion.spatial.world_basis.values[8] = (uint16)-rider->motion.spatial.world_basis.values[8];
    rider->motion.spatial.world_basis.values[7] = (uint16)-rider->motion.spatial.world_basis.values[7];
    for (i = 0; i < 3; ++i)
    {
        rider->motion.spatial.world_basis.values[i] = piece->tangent[i];
    }
    rider->motion.spatial.world_basis.values[3] = piece->side_axis[0];
    rider->motion.spatial.world_basis.values[4] = piece->side_axis[1];
    rider->motion.spatial.world_basis.values[3] = (uint16)-rider->motion.spatial.world_basis.values[3];
    rider->motion.spatial.world_basis.values[5] = piece->side_axis[2];
    rider->motion.spatial.world_basis.values[4] = (uint16)-rider->motion.spatial.world_basis.values[4];
    rider->motion.spatial.world_basis.values[5] = (uint16)-rider->motion.spatial.world_basis.values[5];
    if (rider->motion.spatial.route.state.lateral < 0)
    {
        for (i = 0; i < 3; ++i)
        {
            rider->motion.spatial.world_basis.values[6 + i] = (uint16)-rider->motion.spatial.world_basis.values[6 + i];
        }
        for (i = 0; i < 3; ++i)
        {
            rider->motion.spatial.world_basis.values[i] = (uint16)-rider->motion.spatial.world_basis.values[i];
        }
    }
    if ((sint32)direction < 0 && rider->motion.spatial.route.state.lateral < 0 || (sint32)direction >= 0 && rider->motion.spatial.route.state.lateral > 0)
        angle_scale = -0xA0000;
    for (i = 0; i < 3; ++i)
    {
        axis[i] = piece->side_axis[i];
    }
    matrix_from_axis_angle(axis, (uint32)fixed_mul(angle_scale, 11), rotation);
    for (i = 0; i < 9; ++i)
    {
        matrix[i] = rider->motion.spatial.world_basis.values[i];
    }
    matrix_multiply_gte(matrix, rotation, matrix);
    for (i = 0; i < 9; ++i)
    {
        rider->motion.spatial.world_basis.values[i] = matrix[i];
    }
}

static uint32 rider_init_special_start(RIDER_ACTOR *rider)
{
    uint32 random;
    const ROAD_PIECE *piece;
    sint32 lateral;
    const ROAD_SURFACE_DATA *resource;
    SESSION_STATE *owner;
    uint32 orientation_initialized = 0;
    VEC3 position, origin;
    sint16 axis[3];
    uint32 i;
    FUNCTION_MARKER(0x8006581C, "RASHCDI.BIN");
    XASSERT(rider);
    hd_model_history_reset(&rider->motion.model);
    random = random_next();
    XASSERT(rider != NULL);
    XASSERT(rider);

    piece = rider->motion.spatial.route.state.piece_ref;
    if (random & 0x1000 || random >> 21 & 1)
    {
        lateral = rider->motion.spatial.route.state.lateral;
        session_state.race_control.alternate_spawn_side = 0;
    }
    else
    {
        resource = rider->motion.spatial.surface_contact.state.first_surface_ref;
        XASSERT(resource);

        lateral = (sint32)resource->parameter >> 1;
        if (track_map.default_position.direction < 0)
            lateral = resource->profiles[0].outer_width - lateral;
        else
            lateral += resource->profiles[1].outer_width;
        session_state.race_control.alternate_spawn_side = 1;
    }
    XASSERT(piece != NULL);
    XASSERT(piece);

    for (i = 0; i < 3; ++i)
    {
        origin.values[i] = piece->origin.values[i];
        axis[i] = piece->tangent[i];
    }
    vector3_add_scaled(origin.values, axis, rider->motion.spatial.route.state.progress, position.values);
    rider->motion.spatial.position = position;
    for (i = 0; i < 3; ++i)
    {
        axis[i] = piece->normal[i];
    }
    vector3_add_scaled(position.values, axis, lateral, position.values);
    rider->motion.spatial.position = position;
    rider->motion.spatial.route.state.lateral = lateral;
    rider->motion.spatial.collision.origin = position;
    if (!session_state.race_control.alternate_spawn_side)
    {
        orientation_initialized = 1;
        rider_init_start_orientation(rider, piece, track_map.default_position.direction);
    }
    owner = cur_session;
    session_state.race_control.rounds_remaining = owner->round_count;
    police_riders.target_player_mask |= 1u << (owner->target_player & 31);
    return orientation_initialized;
}

RIDER_ACTOR *rider_actor_create(RIDER_PLACEMENT *placement, const RIDER_SETUP_TABLE *resources, uint32 selection, uint32 *mask_out, uint32 flags)
{
    SESSION_STATE *owner;
    RIDER_STATE *descriptor;
    RIDER_PHYSICS *physics;
    uint32 physics_group;
    uint32 model_id;
    uint32 variant;
    uint32 rank;
    uint32 team;
    uint32 parameter_variant;
    uint32 opposing = 0;
    uint32 reference;
    uint32 i;
    uint32 raw_choice;
    uint32 effective_kind;
    uint32 extra;
    ROAD_POSITION road_position;
    VEC3 world_position;
    VEC3 origin;
    ROAD_POSITION spawn_position;
    ROAD_ROUTE route;
    ROAD_ROUTE default_route_snapshot;
    const ROAD_BLOCK *segment;
    const ROAD_PIECE *piece;
    uint32 special_start = 0;
    ACTOR_DIRECTION direction;
    uint8 physics_data[448];
    char path[160] = {0};
    sint32 slot = -1;
    sint32 quotient;
    sint32 length;
    FUNCTION_MARKER(0x80065A94, "RASHCDI.BIN");
    if (flags & 4)
        slot = ((sint32)flags) >> 4;
    RIDER_ACTOR *new_actor = rider_actor_claim_slot(slot);
    if (!new_actor)
        return 0;
    new_actor->list_node.next = &new_actor->list_node;
    if (flags & 1)
    {
        rider_actor_roots.primary = new_actor;
        rider_actor_roots.players[0] = new_actor;
    }
    if (flags & 8)
    {
        rider_actor_roots.secondary = new_actor;
        rider_actor_roots.players[1] = new_actor;
    }
    RIDER_BODY_STATE *new_body = rider_body_claim_slot(slot);
    if (!new_body)
        return 0;
    new_body->rider = new_actor;
    new_actor->motion.body = new_body;
    owner = cur_session;
    if (flags & 9)
    {
        variant = flags >> 3 & 1;
        quotient = ((sint32)owner->rider[variant]) / 9;
        uint32 vehicle_variant = ((sint8)player_profiles[variant].vehicle_variant);
        parameter_variant = (quotient == 2) ? 26 : ((((sint32)vehicle_variant) > 0) ? (2 * (vehicle_variant - 1) + quotient + 22) : ((uint32)quotient));
    }
    else if (selection >= 17)
        parameter_variant = (variant = selection + 1);
    else
    {
        uint32 used_riders = *mask_out;
        XASSERT(!((used_riders & (0x1FF | 0x1FF << 10)) == (0x1FF | 0x1FF << 10)));

        for (;;)
        {
            rank = (selection + 1) >> 1;
            team = selection + 1 & 1;
            while (used_riders & 1u << (rank + 10 * team & 31))
            {
                ++rank;
            }

            if (((sint32)rank) < 9)
                break;
            ++selection;
        }

        *mask_out |= 1u << (rank + 10 * team & 31);
        rider_actor_roots.team[new_actor->motion.descriptor.state.tag] = (uint8)team;
        variant = rank + 8 * team + 1;
        owner = cur_session;
        if ((uint32)owner->race_mode == 33)
            team = rider_actor_roots.primary->motion.descriptor.state.geometry_kind < 9;
        else if (owner->race_mode & 1 && ((sint32)actor_pool_state[0].active_count) >= 3)
        {
            reference = ((rider_actor_roots.primary->descriptor->kind_flags & 15) == 2) ? 1 : (owner->player_count < 2);
            XASSERT(actor_pool_state[0].allocation.reservation && reference < actor_pool_state[0].capacity && reference < RIDER_ACTOR_LIMIT);

            team = rider_actors[reference].descriptor->kind_flags & 15;
        }
        else if (owner->race_mode & 4 && (uint32)owner->race_mode != 44)
            team = rider_actor_roots.primary->descriptor->kind_flags & 15;
        parameter_variant = rank + 8 * team + 1;
    }
    rider_state_indices[new_actor->motion.descriptor.state.tag] = (uint8)variant;
    rider_actor_ids[variant] = (uint8)new_actor->motion.descriptor.state.tag;
    descriptor = &rider_states[variant];
    new_actor->descriptor = descriptor;
    rider_apply_setup(new_actor, resources, parameter_variant);
    if (((uint32)cur_session->race_mode == 33 || (uint32)cur_session->race_mode == 44) && (descriptor->kind_flags & 15) != (rider_actor_roots.primary->descriptor->kind_flags & 15))
    {
        opposing = 1;
        new_actor->motion.model.flags = new_actor->motion.model.flags & 0xFFFC0FFF | (resources->records[18].rider_material & 63) << 12;
        new_actor->motion.body->model.flags = new_actor->motion.body->model.flags & 0xFFFC0FFF | (resources->records[18].body_material & 63) << 12;
        for (i = 0; i < 4; ++i)
        {
            new_actor->motion.model.scale = new_actor->motion.model.scale & ~(0xFFu << (8 * i)) | (uint32)resources->records[18].rider_scale[i] << (8 * i);
        }

        for (i = 0; i < 4; ++i)
        {
            new_actor->motion.body->model.scale = new_actor->motion.body->model.scale & ~(0xFFu << (8 * i)) | (uint32)resources->records[18].body_scale[i] << (8 * i);
        }
    }
    descriptor->label_id = (uint8)rider_label_choose(new_actor);
    if (flags & 9)
    {
        if (!(cur_session->race_mode & 1) || (uint32)cur_session->race_mode == 33)
        {
            uint32 clut_base = model_material_rider_clut_base((flags ^ 1) & 1);
            if (clut_base != 0xFFFFFFFF)
            {
                new_actor->motion.model.flags = new_actor->motion.model.flags & 0xFFFC0FFF | (clut_base & 63) << 12;
                new_actor->motion.body->model.flags = new_actor->motion.body->model.flags & 0xFFFC0FFF | (clut_base + 1 & 63) << 12;
            }
        }
    }
    if (cur_session->race_mode & 8)
    {
        descriptor->inventory.inventory_mask = (uint16)(descriptor->inventory.inventory_mask & 0xFECD);
        if ((uint32)descriptor->inventory.selected_item - 4 < 2 || (uint32)descriptor->inventory.selected_item == 1 || (uint32)descriptor->inventory.selected_item == 8)
        {
            descriptor->inventory.selected_item = (uint8)9;
            descriptor->inventory.selected_amount = (uint8)0;
        }
    }
    if (flags & 9)
    {
        raw_choice = cur_session->rider[!(flags & 1)];
        descriptor->kind_flags = (uint8)(raw_choice / 9);
        rank = select_setup_level();
        descriptor->kind_flags = (uint8)(descriptor->kind_flags | rank << 4);
        if (((sint32)rank) < 2)
            rank = 8;
        if (flags & 8 && (descriptor->kind_flags & 15) == (rider_actor_roots.primary->descriptor->kind_flags & 15))
            rank = (rank == 5 || rank == 2) ? (rank + 1) : (rank - 1);
        *mask_out |= 1u << (rank + 10 * descriptor->kind_flags & 31);
        physics_group = (flags & 8) ? 4 : 3;
        uint32 resource_rider_id = raw_choice;
        if (raw_choice >= 9 && cur_session->race_mode & 8 && cur_session->team_setting[new_actor->motion.descriptor.state.tag] != 1)
            resource_rider_id -= 9;
        length = snprintf(path, sizeof(path), "DATA\\%s", rider_resource_name(0, resource_rider_id));
        XASSERT(!(length < 0 || ((uint32)length) >= (sizeof(path))));

        model_id = raw_choice;
    }
    else
    {
        physics_group = descriptor->kind_flags & 15;
        effective_kind = physics_group + ((0 - opposing) & 2 - physics_group);
        model_id = 9 * effective_kind + 3 * (uint32)(((sint32)effective_kind) < 2 && (uint32)descriptor->kind_flags >> 4 >= 2) + cur_session->difficulty;
    }
    physics = &rider_physics.specs[physics_group];
    new_actor->physics = physics;
    if (!(rider_physics.group_flags & 1u << (physics_group & 31)))
    {
        XASSERT(flags & 9);
        uint32 path_len = (uint32)strlen(path);
        XASSERT(!(path_len + 3 >= (sizeof(path))));

        memcpy(path + path_len, ".ph", 4);
        rider_physics_read_file(path, physics_data);
        rider_physics_decode(physics, physics_data);
    }
    if (flags & 9)
    {
        if (cur_session->race_mode & 1)
            new_actor->motion.input_flags |= 0x8000000;
        if (cur_session->race_mode & 32)
            physics->boost_capacity = (uint8)0;
        uint32 boost_capacity = physics->boost_capacity;
        new_actor->pose.boost_count = (uint8)boost_capacity;
        new_actor->pose.boost_count = (uint8)(boost_capacity + player_profiles[((flags & 8) ? 36 : 0) / 36].capacity_bonus + game_options.result_page);
    }
    else
    {
        uint32 input_flags = new_actor->motion.input_flags | 0x8000000;
        new_actor->motion.input_flags = input_flags;
        if (flags & 4)
            new_actor->motion.input_flags = input_flags | 0x10000000;
    }
    rider_physics.group_flags |= 1u << (physics_group & 31);
    new_actor->motion.descriptor.state.geometry_kind = model_select_geometry(&new_actor->motion.model, 2, model_id, 1);
    actor_init_collision_bounds(&new_actor->motion.spatial, &new_actor->motion.descriptor, &new_actor->motion.model, 0);
    new_actor->motion.animation_instance = NULL, 1;
    new_actor->motion.spatial.mass = physics->mass + new_actor->motion.body->spatial.mass;
    if (new_actor->motion.descriptor.state.tag < cur_session->player_count)
        opposing = 0;
    effective_kind = (descriptor->kind_flags & 15) + ((0 - opposing) & 2 - (descriptor->kind_flags & 15));
    extra = 2 - (0x1112222 >> (32 - 4 * ((uint32)descriptor->kind_flags >> 4) & 31) & 15);
    if (((sint32)effective_kind) >= 2)
        extra = 0;
    new_body->descriptor.state.geometry_kind = model_select_geometry(&new_body->model, 1, 9 * effective_kind + 3 * extra + cur_session->difficulty, 1);
    actor_init_collision_bounds(&new_body->spatial, &new_body->descriptor, &new_body->model, 0);
    model_attach_child(&new_actor->motion.model, &new_body->model, 2, 0);
    if (flags & 1)
    {
        animation_pool.groups[1] = animation_resource_load(&animation_pool, "DATA\\ANIMTBL2.PSX");
        animation_pool.groups[2] = animation_resource_load(&animation_pool, (cur_session->race_mode == 44) ? ("DATA\\ANIMTBJ3.PSX") : ("DATA\\ANIMTBL3.PSX"));
        if (cur_session->race_mode & 8)
        {
            animation_pool.groups[4] = animation_resource_load(&animation_pool, "DATA\\ANIMTBSB.PSX");
            animation_pool.groups[0] = animation_resource_load(&animation_pool, "DATA\\ANIMTBS1.PSX");
            animation_pool.groups[3] = animation_resource_load(&animation_pool, "DATA\\ANIMTBSW.PSX");
            animation_pool.groups[6] = animation_resource_load(&animation_pool, (cur_session->race_mode == 44) ? ("DATA\\ANIMTBLJ.PSX") : ("DATA\\ANIMTBLS.PSX"));
        }
        else
        {
            animation_pool.groups[4] = animation_resource_load(&animation_pool, "DATA\\ANIMTBLB.PSX");
            animation_pool.groups[0] = animation_resource_load(&animation_pool, "DATA\\ANIMTBL1.PSX");
            animation_pool.groups[3] = animation_resource_load(&animation_pool, "DATA\\ANIMTBLW.PSX");
            animation_pool.groups[6] = 0;
        }
        animation_pool.groups[5] = session_state.race_control.extra_actors_enabled ? animation_resource_load(&animation_pool, "DATA\\ANIMTBLP.PSX") : 0;
        for (i = 0; i < 8; ++i)
        {
            model_select_geometry(&attachment_model_bindings[i], 5, 0, 1);
        }

        animation_events_load();
    }
    if (flags & 9 && !(cur_session->race_mode & 1))
        descriptor->flags = (uint8)(descriptor->flags | 0x60);
    if (cur_session->race_mode == 33 && new_actor->motion.descriptor.state.tag < cur_session->player_count)
        descriptor->kind_flags = (uint8)(descriptor->kind_flags & 0xF0 | 2);
    new_actor->events.route_intersection = NULL;
    sint32 progress_sign = ((sint32)(uint32)placement->progress_offset) >> 31;
    if (((sint32)(progress_sign + (uint32)placement->progress_offset ^ progress_sign)) < 131)
        placement->progress_offset = 131;
    track_map_copy_default_route(&route);
    new_actor->motion.spatial.route = route;
    road_position = track_map.default_position;

    new_actor->motion.spatial.road_position = road_position;

    *((uint8 *)(&new_actor->motion.spatial.collision.material)) = (uint8)1;
    road_position_offset(&road_position, &spawn_position, ((uint32)placement->progress_offset) - (((sint32)((uint32)placement->progress_offset)) >> 7) - (((sint32)((uint32)placement->progress_offset)) >> 6));
    segment = road_select_actor_block(NULL, NULL, &spawn_position);
    if (segment)
    {
        if (track_map.default_position.route_key == spawn_position.route_key)
        {
            placement->lateral_offset = 0 - ((uint32)placement->lateral_offset);
            placement->progress_offset = 0 - ((uint32)placement->progress_offset);
        }
        if (placement->reverse_heading == 1)
        {
            placement->lateral_offset = 0 - ((uint32)placement->lateral_offset);
            placement->progress_offset = 0 - ((uint32)placement->progress_offset);
        }
        uint32 route_found = road_route_from_block_position(segment, &spawn_position, &route);
        new_actor->motion.spatial.route = route;
        if (!route_found)
        {
            new_actor->motion.spatial.route.state.progress = 0;
            new_actor->motion.spatial.participation_flags.parts.active_flags = (uint16)0;
            goto inactive_position;
        }
        piece = new_actor->motion.spatial.route.state.piece_ref;
        placement->lateral_offset = ((uint32)placement->lateral_offset) - (((sint32)((uint32)placement->lateral_offset)) >> 7) - (((sint32)((uint32)placement->lateral_offset)) >> 6);
        for (i = 0; i < 3; ++i)
        {
            origin.values[i] = piece->origin.values[i];
            direction.values[i] = piece->tangent[i];
        }

        vector3_add_scaled(origin.values, direction.values, new_actor->motion.spatial.route.state.progress, world_position.values);
        new_actor->motion.spatial.position.x = world_position.x;
        new_actor->motion.spatial.position.y = world_position.y;
        new_actor->motion.spatial.position.z = world_position.z;

        for (i = 0; i < 3; ++i)
        {
            direction.values[i] = piece->normal[i];
        }

        vector3_add_scaled(world_position.values, direction.values, placement->lateral_offset, world_position.values);
        new_actor->motion.spatial.position.x = world_position.x;
        new_actor->motion.spatial.position.y = world_position.y;
        new_actor->motion.spatial.position.z = world_position.z;

        new_actor->motion.spatial.route.state.piece_ref = piece;
        new_actor->motion.spatial.participation_flags.parts.active_flags = (uint16)1;
        new_actor->motion.spatial.route.state.lateral = placement->lateral_offset;
        new_actor->motion.spatial.collision.origin.x = world_position.x;
        new_actor->motion.spatial.previous_position.x = world_position.x;
        new_actor->motion.spatial.collision.origin.y = world_position.y;
        new_actor->motion.spatial.previous_position.y = world_position.y;
        new_actor->motion.spatial.collision.origin.z = world_position.z;
        new_actor->motion.spatial.previous_position.z = world_position.z;

        track_map_copy_default_route(&default_route_snapshot);
        if (cur_session->race_mode & 1 && new_actor->motion.descriptor.state.tag < cur_session->player_count && (descriptor->kind_flags & 15) == 2)
        {
            session_state.race_control.outcome_flags |= 1;
            direction.x = new_actor->motion.spatial.direction.x;
            direction.y = new_actor->motion.spatial.direction.y;
            direction.z = new_actor->motion.spatial.direction.z;
            road_position = new_actor->motion.spatial.road_position;

            road_route_update_position(direction.values, &route, &road_position);
            new_actor->motion.spatial.road_position = road_position;

            road_refresh_contact(&new_actor->motion.spatial, &new_actor->motion.descriptor, 1, 0, 0xFFFFFFFF);
            special_start = rider_init_special_start(new_actor);
        }
        if (!special_start)
        {
            for (i = 0; i < 3; ++i)
            {
                new_actor->motion.spatial.world_basis.values[i] = piece->normal[i];
            }

            for (i = 0; i < 3; ++i)
            {
                new_actor->motion.spatial.world_basis.values[3 + i] = ((uint16)-piece->side_axis[i]);
            }

            for (i = 0; i < 3; ++i)
            {
                new_actor->motion.spatial.world_basis.values[6 + i] = piece->tangent[i];
            }

            for (uint32 reflection_idx = 0; reflection_idx < 2; ++reflection_idx)
            {
                if (reflection_idx == 0 && track_map.default_position.route_key == spawn_position.route_key && track_map.default_position.direction < 0 || reflection_idx == 1 && placement->reverse_heading == 1)
                {
                    for (i = 0; i < 3; ++i)
                    {
                        new_actor->motion.spatial.world_basis.values[6 + i] = ((uint16)-new_actor->motion.spatial.world_basis.values[6 + i]);
                    }

                    for (i = 0; i < 3; ++i)
                    {
                        new_actor->motion.spatial.world_basis.values[i] = ((uint16)-new_actor->motion.spatial.world_basis.values[i]);
                    }
                }
            }
        }
        for (i = 0; i < 9; ++i)
        {
            new_actor->motion.spatial.collision.basis.values[i] = new_actor->motion.spatial.world_basis.values[i];
        }

        uint32 heading = fixed_atan2_angle(((uint32)new_actor->motion.spatial.world_basis.values[6]) << 4, ((uint32)new_actor->motion.spatial.world_basis.values[8]) << 4);
        new_actor->motion.spatial.collision.heading = heading;
        new_actor->motion.spatial.collision.heading_cosine = ((uint32)((sint16)rcos(heading & 4095))) << 4;
        new_actor->motion.spatial.collision.heading_sine = ((uint32)((sint16)rsin(new_actor->motion.spatial.collision.heading & 4095))) << 4;
        for (i = 0; i < 3; ++i)
        {
            origin.values[i] = new_actor->motion.spatial.position.values[i];
            direction.values[i] = new_actor->motion.spatial.collision.basis.values[6 + i];
        }

        vector3_add_scaled(origin.values, direction.values, 2 * new_actor->motion.spatial.collision.half_length, world_position.values);
        for (i = 0; i < 3; ++i)
        {
            new_actor->contact.target_pos.values[4 * i / 4] = world_position.values[i];
        }

        for (i = 0; i < 3; ++i)
        {
            new_actor->motion.spatial.direction.values[i] = new_actor->motion.spatial.world_basis.values[6 + i];
            new_actor->pose.support_n[2 * i / 2] = new_actor->motion.spatial.world_basis.values[i];
            direction.values[i] = new_actor->motion.spatial.direction.values[i];
        }
        road_position = new_actor->motion.spatial.road_position;

        route = new_actor->motion.spatial.route;
        road_route_update_position(direction.values, &route, &road_position);
        new_actor->motion.spatial.road_position = road_position;

        road_refresh_contact(&new_actor->motion.spatial, &new_actor->motion.descriptor, 1, 0, 0xFFFFFFFF);
        road_refresh_selection(&new_actor->motion.spatial, 1, 0xFFFFFFFF);
        goto finish_position;
    }
    new_actor->motion.spatial.road_position = spawn_position;

    new_actor->motion.spatial.participation_flags.parts.active_flags = (uint16)0;
    new_actor->motion.spatial.route = (ROAD_ROUTE){0};
    new_actor->motion.spatial.route.state.progress = 0;
    new_actor->motion.spatial.road_selection.state.side_ref = NULL, 1;
    new_actor->motion.spatial.road_selection.state.record_ref = NULL, 1;
    new_actor->motion.spatial.surface_contact.state.first_surface_ref = NULL, 1;
    new_actor->motion.spatial.surface_contact.state.flags = 0;
inactive_position:
    new_actor->motion.spatial.route.state.lateral = ((uint32)placement->lateral_offset) - (((sint32)((uint32)placement->lateral_offset)) >> 7) - (((sint32)((uint32)placement->lateral_offset)) >> 6);

finish_position:
    new_actor->speed.target_speed = 0;

    road_sync_intersection(&new_actor->motion.spatial, &new_actor->motion.descriptor, 0, NULL);
    new_actor->motion.spatial.race_progress = road_compute_distance(&new_actor->motion.spatial, &new_actor->motion.descriptor);
    new_actor->events.packets[0].code = (uint16)((cur_session->race_mode & 1 && !special_start) ? 4 : 1);
    new_actor->events.packets[0].arg = (uint16)224;
    rider_event_set_count(&new_actor->events, (uint8)1);
    if (new_actor->motion.spatial.participation_flags.parts.active_flags)
    {
        new_body->spatial.route = new_actor->motion.spatial.route;
        new_body->spatial.position.x = new_actor->motion.spatial.position.x;
        new_body->spatial.position.y = new_actor->motion.spatial.position.y;
        new_body->spatial.position.z = new_actor->motion.spatial.position.z;

        new_body->spatial.previous_position = new_body->spatial.position;
    }
    new_body->spatial.participation_flags.parts.active_flags = new_actor->motion.spatial.participation_flags.parts.active_flags;
    for (i = 0; i < 3; ++i)
    {
        new_body->spatial.world_basis.values[6 + i] = new_actor->motion.spatial.world_basis.values[6 + i];
    }

    for (i = 0; i < 3; ++i)
    {
        new_body->spatial.world_basis.values[3 + i] = new_actor->motion.spatial.world_basis.values[3 + i];
    }

    for (i = 0; i < 3; ++i)
    {
        new_body->spatial.world_basis.values[i] = new_actor->motion.spatial.world_basis.values[i];
    }

    new_body->action.attachment_slot = -1;
    new_body->action.group_idx = (uint8)41;
    new_body->action.queue_step = (uint8)0;
    new_body->action_flags = (uint8)0;
    new_body->attachment_animation = NULL;
    new_body->animation_instance = NULL, 1;
    new_body->mode = (cur_session->race_mode & 1) != 0;
    new_body->action_selection = new_body->action_selection & ~0xffff | ((uint32)((uint16)224)) << 0;
    new_actor->motion.descriptor.state.scene_id = 0xFFFFFFFF;
    new_body->descriptor.state.scene_id = 0xFFFFFFFF;
    if (cur_session->race_mode != 33 && (descriptor->kind_flags & 15) == 2 && descriptor->inventory.inventory_mask & 4)
        descriptor->inventory.selected_item = (uint8)2;
    if (new_actor->motion.descriptor.state.tag >= cur_session->player_count && (descriptor->kind_flags & 15) == 2)
    {
        police_capture_rider_defaults(new_actor);
        new_actor->motion.spatial.participation_flags.parts.active_flags = (uint16)0;
        new_actor->speed.flags = (uint8)(new_actor->speed.flags | 0x30);
    }
    race_audio_spatial.voice_tick_hi[new_actor - rider_actors] = (uint16)0;
    return new_actor;
}

uint32 rider_scene_init_animations(void)
{
    sint32 remaining = *actor_pools[0].last_idx;
    uint32 index = 0;
    uint32 demo_mode;
    FUNCTION_MARKER(0x800119C0, "SLUS_010.53");
    while (remaining >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && index < actor_pool_state[0].capacity && index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[index];
        RIDER_BODY_STATE *body = rider->motion.body;
        rider_body_require(body);
        ANIMATION_INSTANCE *animation = animation_instance_allocate(&animation_pool, &body->model);
        body->animation_instance = animation;
        if (animation_pool.groups[0])
            animation_instance_set_resource(animation, animation_pool.groups[0]);
        actor_play_action((body->descriptor.state.tag & 1) ? 4 : 6, &body->model, 1);
        if ((uint16)rider->motion.spatial.participation_flags.word)
        {
            actor_refresh_scene_block(&rider->motion.descriptor, &rider->motion.spatial, &rider->motion.model);
            actor_update_bounds(&rider->motion.spatial, &rider->motion.descriptor, &rider->motion);
        }
        else
            rider_apply_participation(rider, 1);
        if (rider->motion.descriptor.state.geometry_kind - 6 < 3 || rider->motion.descriptor.state.geometry_kind - 15 < 3)
        {
            RIDER_ACTOR *paired = rider->motion.paired_rider;
            XASSERT(paired);

            RIDER_BODY_STATE *secondary = paired->motion.body;
            rider_body_require(secondary);
            animation = animation_instance_allocate(&animation_pool, &secondary->model);
            secondary->animation_instance = animation;
            if (animation_pool.groups[6])
                animation_instance_set_resource(animation, animation_pool.groups[6]);
            if (secondary->action_flags & 0x20)
                actor_play_action(77, &secondary->model, 1);
        }
        --remaining;
        ++index;
    }

    collision_init();
    collision_step(0);
    actor_proximity_rebuild();
    scene_resources_update_spawns();
    if (!(cur_session->race_mode & 1))
        rider_reset_pool_events(1);
    if (session_state.race_control.demo_mode)
    {
        RIDER_ACTOR *rider = rider_actor_roots.primary;
        XASSERT(rider);

        rider->motion.input_flags |= 0x08000000;
        rider_select_physics(0);
    }
    race_audio_players_configure();
    if (cur_session->player_count == 1)
    {
        while (resource_stream_state.playback.mode == 2)
        {
            resource_cache_process_queue();
            music_stream_update();
            game_wait_events();
        }
    }
    else
    {
        race_audio_start_split_screen_voice();
    }
    race_audio_slots_init();
    demo_mode = session_state.race_control.demo_mode;
    if (demo_mode)
        return audio_levels_suspend(0);
    return demo_mode;
}

void rider_apply_participation(RIDER_ACTOR *rider, uint32 previous)
{
    FUNCTION_MARKER(0x80093F94, "RASHCDG.BIN");
    if (!rider)
        return;
    if (((uint32)rider->motion.spatial.participation_flags.parts.active_flags & 1) == (previous & 1))
        return;
    if (rider->motion.spatial.participation_flags.parts.active_flags)
        rider_activate_participation(rider);
    else
        deactivate_participation(rider);
}

void rider_refresh_participation(RIDER_ACTOR *rider, uint32 force)
{
    FUNCTION_MARKER(0x80093ED4, "RASHCDG.BIN");
    uint32 prev_participation;
    uint32 road_present;
    if (!rider->motion.spatial.participation_flags.parts.active_flags && rider->motion.descriptor.state.tag >= cur_session->player_count && (rider->descriptor->kind_flags & 15) == 2 && !(rider->speed.flags & 16))
        return;
    prev_participation = ((sint16)rider->motion.spatial.participation_flags.parts.active_flags);
    road_present = force ? 0 : actor_update_road_presence(&rider->motion.spatial, &rider->motion.descriptor);
    rider->motion.spatial.participation_flags.parts.active_flags = ((uint16)((0 - road_present) & (rider->motion.spatial.participation_flags.parts.active_flags & 2 | 1)));
    rider_apply_participation(rider, prev_participation);
}

void rider_refresh_pool_participation(void)
{
    FUNCTION_MARKER(0x80093E6C, "RASHCDG.BIN");
    uint32 count = (*actor_pools[0].last_idx);
    uint32 rider_index = 0;
    while (((sint32)count) >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && rider_index < actor_pool_state[0].capacity && rider_index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[rider_index];
        rider_refresh_participation(rider, 0);
        --count;
        ++rider_index;
    }
    return;
}

void rider_restore_participation(RIDER_ACTOR *rider, uint32 reset)
{
    FUNCTION_MARKER(0x800903F4, "RASHCDG.BIN");
    XASSERT(rider);
    hd_model_history_reset(&rider->motion.model);

    const ROAD_PIECE *piece;
    RIDER_BODY_STATE *secondary_body;
    RIDER_ACTOR *paired;
    RIDER_BODY_STATE *paired_body;
    uint32 flags;
    SESSION_STATE *global;
    uint32 index;
    uint32 i;
    uint16 axes[6];
    RIDER_EVENT event = {0};
    if (reset)
    {
        if (((uint16)rider->motion.spatial.participation_flags.word))
        {
            piece = rider->motion.spatial.route.state.piece_ref;
            XASSERT(piece != NULL);
            XASSERT(piece);

            vector3_add_scaled(piece->origin.values, piece->tangent, rider->motion.spatial.route.state.progress, rider->motion.spatial.collision.origin.values);
            piece = rider->motion.spatial.route.state.piece_ref;
            rider->motion.spatial.position = rider->motion.spatial.collision.origin;
            XASSERT(piece != NULL);
            XASSERT(piece);

            for (i = 0; i < 3; ++i)
            {
                rider->motion.spatial.direction.values[i] = piece->tangent[i];
            }

            if (rider->motion.mode_flags & 0x00400000)
            {
                rider->motion.spatial.road_position.direction = -2;
                rider->motion.spatial.direction.x = (uint16)-rider->motion.spatial.direction.x;
                rider->motion.spatial.direction.z = (uint16)-rider->motion.spatial.direction.z;
                rider->motion.spatial.direction.y = (uint16)-rider->motion.spatial.direction.y;
            }
            else
                rider->motion.spatial.road_position.direction = 2;
            rider_reset_road_basis(rider);
        }
        rider->motion.spatial.route.state.lateral = 0;
    }
    rider_reset_motion(rider);
    flags = rider->motion.mode_flags;
    secondary_body = rider->motion.body;
    rider_body_require(secondary_body);
    rider->motion.mode_flags = flags | 0x08000000;
    secondary_body->flags &= 0xbfe67fc7;
    secondary_body = rider->motion.body;
    rider_body_require(secondary_body);
    secondary_body->spatial.participation_flags.word = secondary_body->spatial.participation_flags.word & 0xFFFF0000 | ((uint16)rider->motion.spatial.participation_flags.word);
    secondary_body = rider->motion.body;
    rider_body_require(secondary_body);
    if (secondary_body->attachment_animation)
    {
        rider_item_detach(secondary_body);
        secondary_body = rider->motion.body;
        rider_body_require(secondary_body);
        secondary_body->attachment_animation = NULL;
    }
    secondary_body = rider->motion.body;
    rider_body_require(secondary_body);
    model_attach_child(&rider->motion.model, &secondary_body->model, 2, 0);
    secondary_body = rider->motion.body;
    rider_body_require(secondary_body);
    rider->motion.model.transform_mode = 0;
    rider_body_reset_action(secondary_body, 1);
    secondary_body = rider->motion.body;
    rider_body_require(secondary_body);
    if (secondary_body->action_flags & 16 && ((uint32)cur_session->mission_phase) != 1)
    {
        paired = rider->motion.paired_rider;
        XASSERT(paired);

        paired_body = paired->motion.body;
        rider_body_require(paired_body);
        paired_body->spatial.participation_flags.word = paired_body->spatial.participation_flags.word & 0xFFFF0000 | ((uint16)rider->motion.spatial.participation_flags.word);
        paired_body->flags &= 0xbfe67fc7;
        model_attach_child(&rider->motion.model, &paired_body->model, 2, 1);
        rider_body_reset_action(paired_body, 1);
        paired_body->mode = 1;
        paired = rider->motion.paired_rider;
        XASSERT(paired);

        paired->dynamics.control_lock_time = 0;
    }
    rider_events_clear(&rider->events);
    event.code = (uint16)(uint32)((rider->descriptor->finish_ticks || ((uint32)rider->descriptor->rank) >= 248) ? 2 : 4);
    event.arg = (uint16)224;
    rider_event_enqueue(rider, &event, 1);
    if (((uint16)rider->motion.spatial.participation_flags.word))
    {
        rider_align_road_heading(rider);
        for (i = 0; i < 3; ++i)
        {
            axes[i] = rider->motion.spatial.collision.basis.values[6 + i];
        }

        for (i = 0; i < 3; ++i)
        {
            axes[i + 3] = rider->motion.spatial.collision.basis.values[i];
        }

        secondary_body = rider->motion.body;
        rider_body_require(secondary_body);
        for (i = 0; i < 3; ++i)
        {
            rider->motion.spatial.direction.values[i] = axes[i];
        }

        for (i = 0; i < 3; ++i)
        {
            rider->pose.support_n[i] = axes[i + 3];
        }

        if (secondary_body->action_flags & 16 && ((uint32)cur_session->mission_phase) != 1)
        {
            paired = rider->motion.paired_rider;
            XASSERT(paired);

            paired->motion.spatial.route.state.lateral = rider->motion.spatial.route.state.lateral;
            flags = rider->motion.spatial.road_position.direction;
            paired = rider->motion.paired_rider;
            XASSERT(paired);

            paired->motion.spatial.route.state.lateral = ((((sint32)flags) < 0) ? (paired->motion.spatial.route.state.lateral - (rider->motion.spatial.collision.half_width + paired->motion.spatial.collision.half_width)) : (paired->motion.spatial.route.state.lateral + rider->motion.spatial.collision.half_width + paired->motion.spatial.collision.half_width));
            paired = rider->motion.paired_rider;
            XASSERT(paired);

            paired->motion.spatial.road_position.direction = rider->motion.spatial.road_position.direction;
        }
    }
    global = cur_session;
    index = rider->motion.descriptor.state.tag;
    if (index >= global->player_count)
        return;
    XASSERT(index < CAMERA_COUNT);

    CAMERA *player_camera = &cameras[index];
    player_camera->flags &= 0xf5ffff7f;
    if (((uint32)global->race_mode) == 44 && ((uint32)global->mission_phase) == 2)
    {
        player_camera->effect_flags |= 16;
        if (((sint32)player_camera->director.scene_idx) < 5)
        {
            player_camera->director.scene_idx = 5;
            player_camera->director.duration = 0;
        }
        cur_session->team_setting[0] = (uint8)2;
    }
    else
        player_camera->flags = (player_camera->flags | 6) & 0xff807fff;
    camera_reset_follow(player_camera);
    race_audio_player_reset_effects(rider->motion.descriptor.state.tag, 0);
    resource_route_bind_position(rider->motion.descriptor.state.tag, &rider->motion.spatial.road_position);
}

static void deactivate_participation(RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x80093FE4, "RASHCDG.BIN");
    ANIMATION_INSTANCE *animation;
    if (!rider || rider->motion.spatial.participation_flags.parts.active_flags)
        return;
    RIDER_BODY_STATE *secondary_body;
    if (rider->motion.descriptor.state.tag < cur_session->player_count || cur_session->mission_phase - 1 >= 2u)
    {
        rider_reset_motion(rider);
        secondary_body = rider->motion.body;
        XASSERT(secondary_body);

        if (secondary_body->mode >= 3 && secondary_body->spatial.participation_flags.parts.active_flags)
            rider->motion.mode_flags |= 0x100;
        else
        {
            secondary_body->spatial.participation_flags.parts.active_flags = (uint16)0;
            rider_restore_participation(rider, 1);
        }
    }
    animation = rider->motion.animation_instance;
    rider->motion.mode_flags |= 0x08000000;
    if (animation)
    {
        animation->flags = 0;
        animation_pool.active_count -= 1;
        rider->motion.animation_instance = NULL, 1;
    }
    if (rider->motion.descriptor.state.tag >= cur_session->player_count && (rider->descriptor->kind_flags & 15) == 2)
    {
        if (rider->speed.flags & 16)
        {
            rider->speed.flags = ((uint8)(rider->speed.flags & 0xEF));
            rider->motion.spatial.race_progress = session_state.race_control.initial_progress << 12;
            police_adjust_active_count(0xFFFFFFFF);
            if (rider->motion.model.flags & 0x08000000)
            {
                effect_clear_chain(&rider->motion.model);
                effect_reset_sprite_flags(&rider->motion.model);
            }
        }
        rider->speed.flags = ((uint8)(rider->speed.flags & 0xDF));
    }
}

uint32 rider_respawn_at_track_offset(RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x800A0708, "RASHCDG.BIN");
    XASSERT(rider);

    uint32 respawn_speed;
    const ROAD_SURFACE_DATA *record;
    uint32 offset = 0;
    const ROAD_PIECE *piece;
    uint32 scale;
    uint32 x;
    rider_restore_participation(rider, 1);
    respawn_speed = race_rules.rider_respawn_speed[cur_session->difficulty];
    record = rider->motion.spatial.surface_contact.state.first_surface_ref;
    rider->motion.speed = respawn_speed;
    rider->motion.spatial.speed = respawn_speed;
    rider->speed.target_speed = respawn_speed;
    if (record)
    {
        offset = record->profiles[0].outer_width;
        if (((sint32)((uint32)rider->motion.spatial.road_position.direction)) >= 0)
            offset = record->profiles[1].outer_width;
    }
    piece = rider->motion.spatial.route.state.piece_ref;
    scale = offset - 0x8000 + ((0u - rider->motion.spatial.road_position.direction) & 0x10000);
    rider->motion.spatial.route.state.lateral = scale;
    XASSERT(piece != NULL);
    XASSERT(piece);

    vector3_add_scaled(rider->motion.spatial.position.values, piece->normal, scale, rider->motion.spatial.position.values);
    x = rider->motion.spatial.position.x;
    rider->motion.spatial.collision.origin.x = x;
    rider->motion.spatial.collision.origin.y = rider->motion.spatial.position.y;
    rider->motion.spatial.collision.origin.z = rider->motion.spatial.position.z;
    return x;
}

uint32 rider_activate_participation(RIDER_ACTOR *rider)
{
    uint32 finish_rank_shift;
    uint32 steer_angle_product;
    FUNCTION_MARKER(0x8009432C, "RASHCDG.BIN");
    uint32 activation_angle = (uint32)fixed_mul(0x3c0000, 11);
    uint32 activation_flags;
    sint32 saved_lateral = 0;
    RIDER_ACTOR *player = NULL;
    SESSION_STATE *session;
    RIDER_STATE *descriptor;
    uint32 player_count;
    uint32 rank;
    const RIDER_ACTOR *other_player;
    uint32 road_side;
    const ROAD_PIECE *piece;
    RACE_INTERSECTION_LINK road_link;
    int has_road_link;
    uint32 event_code;
    uint32 i;
    uint32 k;
    sint32 speed;
    uint32 player_distances[2];
    sint16 matrix[9];
    uint16 axes[9];
    RIDER_EVENT event = {0};
    if (!rider)
        return activation_angle;
    RIDER_BODY_STATE *secondary_body;
    if (((uint32)cur_session->race_mode) == 44 && !cur_session->mission_phase)
        rider->motion.spatial.participation_flags.parts.active_flags = (uint16)0;
    if (!((uint32)((sint16)rider->motion.spatial.participation_flags.parts.active_flags)))
        return 0x80060000;
    session = cur_session;
    if (session->race_mode & 1 && (uint32)rider->motion.descriptor.state.tag >= session->player_count && ((uint32)rider->descriptor->rank) == 254)
    {
        activation_flags = 61;
        activation_angle = (uint32)fixed_mul(0xa0000, 11);
        rider->motion.input_flags |= 0x20000000;
    }
    else
    {
        session = cur_session;
        uint32 mission_phase = session->mission_phase;
        RIDER_ACTOR *primary = NULL;
        if (mission_phase == 1 || mission_phase >= 3 && rider->motion.descriptor.state.tag >= session->player_count)
        {
            primary = rider_actor_roots.primary;
            XASSERT(primary);
        }
        if (mission_phase == 1)
        {
            activation_flags = primary->descriptor->finish_ticks ? 67 : 123;
            saved_lateral = rider->motion.spatial.route.state.lateral;
            activation_angle = rider->motion.spatial.collision.heading;
            rider->speed.target_speed = 0;
        }
        else if (mission_phase >= 3 && rider->motion.descriptor.state.tag >= session->player_count && (rider->descriptor->kind_flags & 15) == (primary->descriptor->kind_flags & 15u))
        {
            activation_flags = 85;
            descriptor = rider->descriptor;
            descriptor->flags = ((uint8)(descriptor->flags | 16));
            activation_angle = (uint32)fixed_mul(0x9b0000, 11);
        }
        else
        {
            secondary_body = rider->motion.body;
            XASSERT(secondary_body);

            activation_flags = 1;
            if (secondary_body->mode >= 3 && ((sint16)secondary_body->spatial.participation_flags.parts.active_flags))
                activation_flags = 161;
            player_count = cur_session->player_count;
            if (rider->motion.descriptor.state.tag >= player_count)
            {
                if (player_count == 2)
                {
                    const RIDER_ACTOR *player0 = rider_actor_roots.players[0];
                    const RIDER_ACTOR *player1 = rider_actor_roots.players[1];
                    XASSERT(player0 && player1);

                    player = rider_actor_roots.players[player1->motion.spatial.race_progress < player0->motion.spatial.race_progress];
                }
                else
                    player = rider_actor_roots.primary;
                XASSERT(player);

                if (((sint32)actor_pool_state[0].active_count) >= player->descriptor->rank)
                {
                    descriptor = rider->descriptor;
                    if (descriptor->finish_ticks)
                    {
                        player_count = cur_session->player_count;
                        rank = descriptor->rank;
                        if (((sint32)(finish_rank_shift = player_count - 1 & 31, ((!finish_rank_shift) ? ((uint32)8) : (((uint32)8) >> finish_rank_shift | 0)))) < ((sint32)rank))
                            activation_flags = 0;
                        else
                        {
                            const RACE_CHECKPOINT_POSITION *finish = race_layout.has_finish ? &race_layout.finish : NULL;
                            uint32 finish_progress;
                            if (finish)
                                finish_progress = finish->progress;
                            descriptor = rider->descriptor;
                            if (finish)
                                rider->motion.spatial.road_position.progress = finish_progress;
                            rank = descriptor->rank;
                            activation_flags |= 60;
                            rider->motion.input_flags |= 0x20000000;
                            if (finish)
                                rider->motion.spatial.road_position.progress = finish_progress + 196608 * (rank >> 1) * (1 - 2 * (rank & 1));
                        }
                    }
                }
            }
        }
    }
    if (!activation_flags || !road_route_from_position(&rider->motion.spatial.road_position, &rider->motion.spatial.route))
    {
        session = cur_session;
        rider->motion.spatial.participation_flags.parts.active_flags = (uint16)0;
        if ((uint32)rider->motion.descriptor.state.tag < session->player_count)
            return 1;
        goto ai_tail;
    }
    XASSERT(rider->motion.spatial.route.state.route_ref);

    has_road_link = road_intersection_find_link(rider->motion.spatial.intersection, rider->motion.spatial.route.state.route_ref->road_id, &road_link);
    road_refresh_contact(&rider->motion.spatial, &rider->motion.descriptor, 1, 0, 0xffffffff);
    if (activation_flags & 4)
    {
        session = cur_session;
        if (((uint32)session->mission_phase) >= 3)
        {
            road_side = (rider->motion.descriptor.state.tag >> 1) - 1 & 1;
            if (!road_side)
                activation_angle = 0 - activation_angle;
        }
        else
            road_side = session->player_count == 2 && race_layout.has_finish && race_layout.finish.route == 32;
        uint32 lateral_offset = 2 * rider->motion.spatial.collision.half_length;
        lateral_offset = road_side ? (rider->motion.spatial.surface_contact.state.sides[1].width - lateral_offset) : (rider->motion.spatial.surface_contact.state.sides[0].width + lateral_offset);
        rider->motion.spatial.route.state.lateral = lateral_offset;
        rider->speed.target_speed = 0;
    }
    uint32 queued = rider_event_count(&rider->events);
    XASSERT(queued <= RIDER_EVENT_CAPACITY);

    const RIDER_EVENT *last_event = queued ? rider_event_at(&rider->events, queued - 1) : NULL;
    if (last_event)
        event_code = last_event->code;
    if (activation_flags & 2)
        rider->motion.spatial.route.state.lateral = saved_lateral;
    else
    {
        if (!(activation_flags & 4) && !((uint32)rider->motion.descriptor.state.tag >= cur_session->player_count && (rider->descriptor->kind_flags & 15u) == 2) && (!last_event || event_code != 1))
            rider->motion.spatial.route.state.lateral = 0;
        else if (rider->motion.descriptor.state.tag >= cur_session->player_count && (rider->descriptor->kind_flags & 15u) == 2 && (last_event && event_code == 1))
            rider->motion.spatial.route.state.lateral = ((((sint32)((uint32)rider->motion.spatial.road_position.direction)) > 0) ? rider->motion.spatial.surface_contact.state.sides[1].retained_word : rider->motion.spatial.surface_contact.state.sides[0].retained_word);
    }
    piece = rider->motion.spatial.route.state.piece_ref;
    XASSERT(piece != NULL);
    XASSERT(piece);

    vector3_add_scaled(piece->origin.values, piece->tangent, rider->motion.spatial.route.state.progress, rider->motion.spatial.position.values);
    vector3_add_scaled(rider->motion.spatial.position.values, piece->normal, rider->motion.spatial.route.state.lateral, rider->motion.spatial.position.values);
    rider->motion.spatial.collision.origin = rider->motion.spatial.position;
    rider->motion.spatial.previous_position = rider->motion.spatial.position;
    road_refresh_actor(&rider->motion.spatial, &rider->motion.descriptor, &rider->motion.model.flags, &rider->motion.model);
    road_refresh_selection(&rider->motion.spatial, 1, 0xffffffff);
    for (i = 0; i < 5; ++i)
    {
        rider->motion.spatial.world_basis.values[i] = i < 3 ? (uint16)piece->normal[i] : (uint16)piece->side_axis[i - 3];
    }

    uint32 side_axis_z = (uint16)piece->side_axis[2];
    rider->motion.spatial.world_basis.values[3] = (uint16)-rider->motion.spatial.world_basis.values[3];
    rider->motion.spatial.world_basis.values[5] = (uint16)side_axis_z;
    rider->motion.spatial.world_basis.values[5] = (uint16)(0 - side_axis_z);
    rider->motion.spatial.world_basis.values[4] = (uint16)-rider->motion.spatial.world_basis.values[4];
    for (i = 0; i < 3; ++i)
    {
        rider->motion.spatial.world_basis.values[6 + i] = piece->tangent[i];
    }

    if (has_road_link)
    {
        rider->motion.spatial.road_position.direction = road_link.direction;
        if (road_link.direction < 0)
        {
            for (i = 0; i < 3; ++i)
            {
                rider->motion.spatial.world_basis.values[6 + i] = (uint16)-rider->motion.spatial.world_basis.values[6 + i];
            }

            for (i = 0; i < 3; ++i)
            {
                rider->motion.spatial.world_basis.values[i] = (uint16)-rider->motion.spatial.world_basis.values[i];
            }
        }
    }
    else
        rider->motion.spatial.road_position.direction = 1;
    player_count = cur_session->player_count;
    if (rider->motion.descriptor.state.tag >= player_count && (rider->descriptor->kind_flags & 15u) == 2)
    {
        if (player_count == 2)
        {
            for (i = 0; i < 2; ++i)
            {
                other_player = rider_actor_roots.players[i];
                XASSERT(other_player);

                uint32 player_delta_x = ((sint16)(uint16)((uint32)rider->motion.spatial.position.x >> 16)) - ((sint16)((uint32)other_player->motion.spatial.position.x >> 16));
                uint32 player_delta_z = ((sint16)(uint16)((uint32)rider->motion.spatial.position.z >> 16)) - ((sint16)((uint32)other_player->motion.spatial.position.z >> 16));
                uint32 x_sign_mask = player_delta_x >> 31 | ((player_delta_x & 0x80000000) ? (0xFFFFFFFF << 1) : 0);
                uint32 major_distance = player_delta_x + x_sign_mask ^ x_sign_mask;
                uint32 z_sign_mask = player_delta_z >> 31 | ((player_delta_z & 0x80000000) ? (0xFFFFFFFF << 1) : 0);
                uint32 minor_distance = player_delta_z + z_sign_mask ^ z_sign_mask;
                if (((sint32)major_distance) < ((sint32)minor_distance))
                {
                    uint32 distance_swap = major_distance;
                    major_distance = minor_distance;
                    minor_distance = distance_swap;
                }
                uint32 mixed_distance = minor_distance + (minor_distance >> 1 | ((minor_distance & 0x80000000) ? (0xFFFFFFFF << 31) : 0));
                player_distances[i] = major_distance - (major_distance >> 5 | ((major_distance & 0x80000000) ? (0xFFFFFFFF << 27) : 0)) - (major_distance >> 7 | ((major_distance & 0x80000000) ? (0xFFFFFFFF << 25) : 0)) + (mixed_distance >> 2 | ((mixed_distance & 0x80000000) ? (0xFFFFFFFF << 30) : 0)) + (mixed_distance >> 6 | ((mixed_distance & 0x80000000) ? (0xFFFFFFFF << 26) : 0));
            }

            player = rider_actor_roots.players[((sint32)player_distances[1]) < ((sint32)player_distances[0])];
        }
        else
            player = rider_actor_roots.primary;
        XASSERT(player);

        if (player->motion.spatial.road_position.route_key == rider->motion.spatial.road_position.route_key && ((sint32)(rider->motion.spatial.road_position.direction ^ ((uint32)player->motion.spatial.road_position.direction))) < 0)
        {
            for (i = 0; i < 3; ++i)
            {
                rider->motion.spatial.world_basis.values[6 + i] = (uint16)-rider->motion.spatial.world_basis.values[6 + i];
            }

            for (i = 0; i < 3; ++i)
            {
                rider->motion.spatial.world_basis.values[i] = (uint16)-rider->motion.spatial.world_basis.values[i];
            }

            rider->motion.spatial.road_position.direction = 0u - rider->motion.spatial.road_position.direction;
        }
    }
    if (activation_flags & 16)
    {
        matrix_from_axis_angle((const sint16[3]){(uint16)piece->side_axis[0], (uint16)piece->side_axis[1], (uint16)piece->side_axis[2]}, activation_angle, matrix);
        matrix_multiply_gte(rider->motion.spatial.world_basis.values, matrix, rider->motion.spatial.world_basis.values);
    }
    for (i = 0; i < 9; ++i)
    {
        axes[i] = rider->motion.spatial.world_basis.values[i];
    }

    for (i = 0; i < 9; ++i)
    {
        rider->motion.spatial.collision.basis.values[i] = axes[i];
    }

    rider_reset_motion(rider);
    if (activation_flags & 136)
    {
        if (activation_flags & 8)
        {
            rider->dynamics.bank_angle = 28595;
            rider->dynamics.steer_angle = (uint32)rider->dynamics.steer_reference + 28595;
        }
        else
        {
            rider->dynamics.steer_angle = 102943;
            rider->dynamics.bank_angle = 102943 - (uint32)rider->dynamics.steer_reference;
        }
        matrix_from_axis_angle((const sint16[3]){(uint16)rider->motion.spatial.world_basis.values[6], (uint16)rider->motion.spatial.world_basis.values[7], (uint16)rider->motion.spatial.world_basis.values[8]}, (steer_angle_product = 652 * ((uint32)rider->dynamics.steer_angle), (steer_angle_product >> ((uint32)16) | ((steer_angle_product & 0x80000000) ? (0xFFFFFFFF << 16) : 0))), matrix);
        matrix_multiply_gte(rider->motion.spatial.world_basis.values, matrix, rider->motion.spatial.world_basis.values);
        rider->motion.mode_flags |= 256;
    }
    if (activation_flags & 32)
    {
        RIDER_BODY_STATE *body = rider->motion.body;
        XASSERT(body);

        model_detach_child(&rider->motion.model, &body->model, 0);
    }
    actor_update_bounds(&rider->motion.spatial, &rider->motion.descriptor, &rider->motion);
    uint32 heading_angle = fixed_atan2_angle(((uint32)rider->motion.spatial.world_basis.values[6]) << 4, ((uint32)rider->motion.spatial.world_basis.values[8]) << 4);
    rider->motion.spatial.collision.heading = heading_angle;
    rider->motion.spatial.collision.heading_cosine = (uint32)((sint16)rcos(heading_angle & 4095)) << 4;
    rider->motion.spatial.collision.heading_sine = ((uint32)((sint16)rsin(rider->motion.spatial.collision.heading & 4095))) << 4;
    vector3_add_scaled(rider->motion.spatial.position.values, (rider->motion.spatial.collision.basis.values + 6), 2 * rider->motion.spatial.collision.half_length, rider->contact.target_pos.values);
    for (i = 0; i < 3; ++i)
    {
        axes[i] = rider->motion.spatial.world_basis.values[6 + i];
        axes[i + 3] = rider->motion.spatial.world_basis.values[i];
    }

    speed = rider->speed.target_speed;
    rider->motion.spatial.direction.x = axes[0];
    rider->motion.spatial.speed = speed;
    rider->motion.speed = speed;
    rider->motion.spatial.direction.y = axes[1];
    rider->motion.spatial.direction.z = axes[2];
    for (i = 0; i < 3; ++i)
    {
        rider->pose.support_n[2 * i / 2] = axes[i + 3];
    }

    rider->pose.gear = ((uint8)((speed > 655360) ? (((uint32)rider->physics->gear_count) - 1) : 0));
    if (activation_flags & 64 && rider_event_at(&rider->events, 0)->code == 1)
    {
        uint32 state_flags = rider->motion.state_flags;
        rider_event_at(&rider->events, 0)->timer = (uint16)1;
        rider->motion.state_flags = state_flags & ~512;
    }
    if (!(activation_flags & 32))
    {
        secondary_body = rider->motion.body;
        XASSERT(secondary_body);

        secondary_body->spatial.route = rider->motion.spatial.route;
        for (k = 0; k < 2; ++k)
        {
            for (i = 0; i < 3; ++i)
            {
                (k ? secondary_body->spatial.previous_position.values : secondary_body->spatial.position.values)[i] = rider->motion.spatial.position.values[i];
            }
        }

        uint32 participation_flags = rider->motion.spatial.participation_flags.parts.active_flags;
        secondary_body->flags = 0;
        secondary_body->spatial.participation_flags.parts.active_flags = (uint16)participation_flags;
        if (!(activation_flags & 8))
            rider_reset_road_basis(rider);
        model_attach_child(&rider->motion.model, &secondary_body->model, 2, 0);
        speed = rider->speed.target_speed;
        rider->motion.model.transform_mode = 0;
        rider->motion.spatial.speed = speed;
        rider->motion.speed = speed;
        rider->motion.speed_sq = ((uint32)fixed_mul(speed, speed));
        rider->pose.gear = ((uint8)((rider->motion.spatial.speed > 655360) ? (((uint32)rider->physics->gear_count) - 1) : 0));
        for (k = 0; k < 3; ++k)
        {
            for (i = 0; i < 3; ++i)
            {
                uint32 basis_idx = 6 - 3 * k + i;
                secondary_body->spatial.world_basis.values[basis_idx] = rider->motion.spatial.world_basis.values[basis_idx];
            }
        }

        if (rider->motion.descriptor.state.tag >= cur_session->player_count && (rider->descriptor->kind_flags & 15u) == 2 && !secondary_body->animation_instance)
            secondary_body->animation_instance = animation_instance_allocate(&animation_pool, &secondary_body->model);
        animation_instance_set_resource(secondary_body->animation_instance, animation_pool.groups[0]);
        uint32 action_code = 11;
        uint32 body_mode = 1;
        if (rider->motion.descriptor.state.tag >= cur_session->player_count && (rider->descriptor->kind_flags & 15u) == 2 && !(rider->speed.flags & 16))
        {
            action_code = 4;
            body_mode = 0;
        }
        secondary_body->mode = body_mode;
        actor_play_action(action_code, &secondary_body->model, 1);
    }
    rider->motion.mode_flags |= 0x08000000;
ai_tail:
    if (rider->motion.descriptor.state.tag < cur_session->player_count)
        return 1;

    uint32 rider_kind = rider->descriptor->kind_flags & 15;
    if (rider_kind != 2)
        return rider_kind;
    if (((sint16)rider->motion.spatial.participation_flags.parts.active_flags) && rider->speed.flags & 16)
    {
        rider_events_clear(&rider->events);
        event_code = 4;
    }
    else
    {
        police_adjust_active_count(1);
        rider->speed.flags = ((uint8)((rider->speed.flags | 16) & 223));
        road_sync_intersection(&rider->motion.spatial, &rider->motion.descriptor, 0, player ? &player->motion.spatial.intersection : NULL);
        rider->descriptor->finish_ticks = 0;
        rider_events_clear(&rider->events);
        event_code = ((uint32)((sint16)rider->motion.spatial.participation_flags.parts.active_flags)) ? 1 : 4;
    }
    event.code = (uint16)event_code;
    event.arg = (uint16)224;
    rider_event_enqueue(rider, &event, 1);
    return effect_spawn_sprite_set(&rider->motion.model);
}

RIDER_ACTOR_ROOTS rider_actor_roots;

uint32 rider_label_choose(RIDER_ACTOR *primary_rider)
{
    RIDER_STATE *resource;
    uint32 variant;
    uint32 index;
    SESSION_STATE *owner;
    uint32 players;
    uint32 mode;
    uint32 kind;
    uint32 reference;
    uint32 level;
    uint32 difference;
    FUNCTION_MARKER(0x80066E1C, "RASHCDI.BIN");
    resource = primary_rider->descriptor;
    variant = resource->label_id;
    if (variant >= 9)
        variant -= 8;
    owner = cur_session;
    index = primary_rider->motion.descriptor.state.tag;
    players = owner->player_count;
    if (index < players)
    {
        mode = owner->race_mode;
        if (mode & 32)
        {
            return ((sint8)player_profiles[index].vehicle_variant) + (player_profiles[index].vehicle_type ? 113 : 110);
        }
        if (mode & 16)
            return index + ((mode & 8) ? 108 : 30);
        return 92;
    }
    if ((resource->kind_flags & 15) == 2)
    {
        level = cur_session->difficulty;
        difference = 2 - level;
        return 8 * ((~(((sint32)level) >> 31) & level) + (((sint32)difference) >> 31 & difference)) + 66 + (random_next() & 7) & 255;
    }
    mode = owner->race_mode;
    if (mode == 44)
    {
        XASSERT(rider_actor_roots.primary);

        kind = rider_actor_roots.primary->descriptor->kind_flags & 15;
        return ((kind == ((uint32)rider_actor_roots.team[index])) ? (kind ? 42 : 34) : 82) - 1 + variant;
    }
    if (mode == 33)
    {
        XASSERT(rider_actor_roots.primary);

        return variant + ((((uint32)rider_actor_roots.team[index]) == (uint32)(rider_actor_roots.primary->motion.descriptor.state.geometry_kind < 9)) ? 73 : 81);
    }
    if (mode == 36 || mode & 4)
    {
        XASSERT(rider_actor_roots.primary);

        kind = rider_actor_roots.primary->descriptor->kind_flags & 15;
        return (kind ? 42 : 34) + variant + ((((uint32)rider_actor_roots.team[index]) == kind) ? 0xFFFFFFFF : 15);
    }
    if (mode & 1)
    {
        XASSERT(rider_actor_roots.primary);

        reference = ((uint32)(rider_actor_roots.primary->descriptor->kind_flags & 15) == 2) ? 1 : (players < 2);
        XASSERT(actor_pool_state[0].allocation.reservation && (uint32)reference < actor_pool_state[0].capacity && (uint32)reference < RIDER_ACTOR_LIMIT);

        kind = rider_actors[reference].descriptor->kind_flags & 15;
        return (kind ? 42 : 34) + variant + ((((uint32)rider_actor_roots.team[index]) == kind) ? 0xFFFFFFFF : 15);
    }
    return variant + (((uint32)rider_actor_roots.team[index]) ? 41 : 33);
}

RIDER_LISTS rider_lists;

void rider_lists_reset(void)
{
    FUNCTION_MARKER(0x80065468, "RASHCDI.BIN");
    rider_lists.heads[1].next = &rider_lists.heads[1];
    rider_lists.heads[1].prev = &rider_lists.heads[1];
    rider_lists.heads[3].next = &rider_lists.heads[3];
    rider_lists.heads[3].prev = &rider_lists.heads[3];
    rider_lists.heads[2].next = &rider_lists.heads[2];
    rider_lists.heads[2].prev = &rider_lists.heads[2];
    rider_lists.heads[4].next = &rider_lists.heads[4];
    rider_lists.heads[4].prev = &rider_lists.heads[4];
    rider_lists.heads[0].next = &rider_lists.heads[0];
    rider_lists.heads[0].prev = &rider_lists.heads[0];
}

uint32 packed_rider_list_insert(uint16 rider_slot, uint32 *packed_out)
{
    uint32 packed = (*packed_out);
    uint32 shift = 0;
    uint32 encoded = rider_slot + 1 & 31;
    FUNCTION_MARKER(0x800A8BE0, "RASHCDG.BIN");
    while (packed)
    {
        if ((packed & 31) == (uint32)rider_slot + 1)
            return 1;
        packed >>= 5;
        shift += 5;
    }
    if (shift >= 30)
        return 0;
    (*packed_out) = (*packed_out) | encoded << shift;
    return 1;
}

RIDER_STATE rider_states[RIDER_STATE_COUNT];
uint8 rider_state_indices[RIDER_ACTOR_LIMIT];
uint8 rider_actor_ids[RIDER_STATE_COUNT];

uint32 rider_levels_step(uint8 *levels, uint32 step)
{
    uint32 packed = *levels;
    uint32 current = packed & 15;
    uint32 target = packed >> 4;
    uint32 direction = current - target;
    uint32 sign = 0 - (direction >> 31);
    sint32 distance = direction + sign ^ sign;
    uint32 packed_levels;

    FUNCTION_MARKER(0x800BCEEC, "RASHCDG.BIN");
    if (distance < (sint32)step)
        current = target;
    else
    {
        uint32 remaining;
        current = (direction >> 31) ? current + step : current - step;
        remaining = 15 - current;
        current = (current & ~(0 - (current >> 31))) + (remaining & (0 - (remaining >> 31)));
    }
    packed_levels = current & 15 | target << 4;
    *levels = (uint8)packed_levels;
    return packed_levels;
}

uint32 rider_levels_adjust(uint8 *levels, sint32 delta)
{
    uint32 packed = *levels;
    uint32 sum = (packed & 15) + delta;
    uint32 remaining = 15 - sum;
    uint32 current_level = (sum & ~(0 - (sum >> 31))) + (remaining & (0 - (remaining >> 31)));

    FUNCTION_MARKER(0x800BD34C, "RASHCDG.BIN");
    *levels = (uint8)(packed & 0xF0 | current_level);
    return current_level;
}

uint32 rider_choose_strategy(RIDER_STATE *rider)
{
    uint32 threshold = random_next() & 0x7F;
    uint32 sum = 0;
    uint32 index = 0;
    FUNCTION_MARKER(0x800B92C0, "RASHCDG.BIN");
    do
    {
        sum += rider_ai_tuning.strategy_weights[index++];
    } while (sum < threshold);
    rider->action = rider->strategy_weights[index - 1];
    return rider_choose_item(rider);
}

uint32 rider_choose_item(RIDER_STATE *rider)
{
    uint32 flags = rider->action;
    FUNCTION_MARKER(0x800B9340, "RASHCDG.BIN");
    if (flags & 0x80)
    {
        uint32 mask = rider->inventory.inventory_mask;
        if (mask & 0x1FF)
        {
            const uint8 *priority = rider_kind_tuning[rider->kind_flags & 15].item_priority;
            uint32 index = 0;
            uint32 item_idx;
            do
            {
                item_idx = priority[index++];
                rider->inventory.selected_item = ((uint8)item_idx);
            } while (!(mask >> (item_idx & 31) & 1));
            uint32 selected_amount = item_idx < 8 ? rider->inventory.packed_amounts >> (4 * item_idx) & 15 : 0;
            rider->inventory.selected_amount = ((uint8)selected_amount);
            return selected_amount;
        }
        else
        {
            rider->inventory.selected_item = (uint8)9;
            rider->inventory.selected_amount = (uint8)0;
            rider->action = (uint8)0x20;
            return 0x20;
        }
    }
    else if (flags & 0x20)
    {
        rider->inventory.selected_item = (uint8)9;
        rider->inventory.selected_amount = (uint8)0;
    }
    return 9;
}

RIDER_PHYSICS_POOL rider_physics;

typedef struct RIDER_PHYSICS_RECORD
{
    uint32 mass;
    uint32 steering_scale;
    uint32 traction_load_scale;
    uint32 brake_force_scale;
    uint32 brake_force_divisor;
    uint32 gear_ratios[10];
    uint32 power_curve[29];
    uint32 rpm_min;
    uint32 rpm_max;
    uint32 rpm_step;
    uint32 engine_force_scale;
    uint32 lateral_grip_scale;
    uint32 brake_grip_scale;
    uint32 drive_grip_scale;
    uint32 slide_speed_threshold;
    uint32 ground_traction_min;
    uint32 slide_response_scale;
    uint32 wheelspin_response;
    uint32 braking_response;
    uint32 max_speed;
    uint32 pitch_limit;
    uint32 steering_limit;
    uint32 drag_force;
    uint32 angular_turn_limit;
    uint32 speed_drag_scale;
    uint32 left_lean_pivot_x;
    uint32 left_lean_pivot_y;
    uint32 right_lean_pivot_x;
    uint32 right_lean_pivot_y;
    uint32 ground_roll_rate;
    uint32 air_roll_rate;
    uint32 lean_response_rate;
    /* Unobserved format word; not part of runtime physics */
    uint32 format_word;
    uint32 roll_speed_coefficient;
    uint32 steer_speed_coefficient;
    uint32 steer_speed_slope;
    uint32 steer_speed_offset;
    uint32 rolling_resistance;
    uint32 aero_resistance;
    uint32 lean_angle_offset;
    uint32 steer_force_bias;
    uint32 steer_force_scale;
    uint32 steer_force_gain;
    uint32 steer_damping;
    uint32 steer_gain;
    uint32 steer_restore;
    uint32 steer_response;
    uint32 boost_power_scale;
    uint32 throttle_rise_rate;
    uint32 throttle_fall_rate;
    uint32 brake_rise_rate;
    uint32 brake_fall_rate;
    uint32 response_low_speed;
    uint32 response_high_speed;
    uint32 turn_response_low;
    uint32 turn_response_high;
    uint32 turn_response_slope;
    uint32 lean_acceleration_low;
    uint32 lean_acceleration_high;
    uint32 lean_acceleration_slope;
    uint32 steer_acceleration_low;
    uint32 steer_acceleration_high;
    uint32 steer_acceleration_slope;
    uint32 angular_speed_limit;
    uint32 angular_force_limit;
    uint32 angular_velocity_scale;
    uint32 angular_target_scale;
    uint32 extra_lean_limit;
    uint32 lateral_speed_response;
    uint32 assisted_turn_rate;
    uint32 pitch_rate;
    uint32 pitch_damping;
    uint16 negative_lean_limit;
    uint16 positive_lean_limit;
    uint32 impact_angle_threshold;
    uint8 gear_count;
    uint8 boost_capacity;
    uint16 roll_lock;
} RIDER_PHYSICS_RECORD;

void rider_physics_decode(RIDER_PHYSICS *spec, const uint8 record[448])
{
    RIDER_PHYSICS_RECORD input;
    memcpy(&input, record, sizeof(input));
    spec->mass = input.mass;
    spec->steering_scale = input.steering_scale;
    spec->traction_load_scale = input.traction_load_scale;
    spec->brake_force_scale = input.brake_force_scale;
    spec->brake_force_divisor = input.brake_force_divisor;
    spec->rpm_min = input.rpm_min;
    spec->rpm_max = input.rpm_max;
    spec->rpm_step = input.rpm_step;
    spec->engine_force_scale = input.engine_force_scale;
    spec->lateral_grip_scale = input.lateral_grip_scale;
    spec->brake_grip_scale = input.brake_grip_scale;
    spec->drive_grip_scale = input.drive_grip_scale;
    spec->slide_speed_threshold = input.slide_speed_threshold;
    spec->ground_traction_min = input.ground_traction_min;
    spec->slide_response_scale = input.slide_response_scale;
    spec->wheelspin_response = input.wheelspin_response;
    spec->braking_response = input.braking_response;
    spec->max_speed = input.max_speed;
    spec->pitch_limit = input.pitch_limit;
    spec->steering_limit = input.steering_limit;
    spec->drag_force = input.drag_force;
    spec->angular_turn_limit = input.angular_turn_limit;
    spec->speed_drag_scale = input.speed_drag_scale;
    spec->left_lean_pivot_x = input.left_lean_pivot_x;
    spec->left_lean_pivot_y = input.left_lean_pivot_y;
    spec->right_lean_pivot_x = input.right_lean_pivot_x;
    spec->right_lean_pivot_y = input.right_lean_pivot_y;
    spec->ground_roll_rate = input.ground_roll_rate;
    spec->air_roll_rate = input.air_roll_rate;
    spec->lean_response_rate = input.lean_response_rate;
    spec->roll_speed_coefficient = input.roll_speed_coefficient;
    spec->steer_speed_coefficient = input.steer_speed_coefficient;
    spec->steer_speed_slope = input.steer_speed_slope;
    spec->steer_speed_offset = input.steer_speed_offset;
    spec->rolling_resistance = input.rolling_resistance;
    spec->aero_resistance = input.aero_resistance;
    spec->lean_angle_offset = input.lean_angle_offset;
    spec->steer_force_bias = input.steer_force_bias;
    spec->steer_force_scale = input.steer_force_scale;
    spec->steer_force_gain = input.steer_force_gain;
    spec->steer_damping = input.steer_damping;
    spec->steer_gain = input.steer_gain;
    spec->steer_restore = input.steer_restore;
    spec->steer_response = input.steer_response;
    spec->boost_power_scale = input.boost_power_scale;
    spec->throttle_rise_rate = input.throttle_rise_rate;
    spec->throttle_fall_rate = input.throttle_fall_rate;
    spec->brake_rise_rate = input.brake_rise_rate;
    spec->brake_fall_rate = input.brake_fall_rate;
    spec->response_low_speed = input.response_low_speed;
    spec->response_high_speed = input.response_high_speed;
    spec->turn_response_low = input.turn_response_low;
    spec->turn_response_high = input.turn_response_high;
    spec->turn_response_slope = input.turn_response_slope;
    spec->lean_acceleration_low = input.lean_acceleration_low;
    spec->lean_acceleration_high = input.lean_acceleration_high;
    spec->lean_acceleration_slope = input.lean_acceleration_slope;
    spec->steer_acceleration_low = input.steer_acceleration_low;
    spec->steer_acceleration_high = input.steer_acceleration_high;
    spec->steer_acceleration_slope = input.steer_acceleration_slope;
    spec->angular_speed_limit = input.angular_speed_limit;
    spec->angular_force_limit = input.angular_force_limit;
    spec->angular_velocity_scale = input.angular_velocity_scale;
    spec->angular_target_scale = input.angular_target_scale;
    spec->extra_lean_limit = input.extra_lean_limit;
    spec->lateral_speed_response = input.lateral_speed_response;
    spec->assisted_turn_rate = input.assisted_turn_rate;
    spec->pitch_rate = input.pitch_rate;
    spec->pitch_damping = input.pitch_damping;
    spec->impact_angle_threshold = input.impact_angle_threshold;
    memcpy(spec->gear_ratios, input.gear_ratios, sizeof(spec->gear_ratios));
    memcpy(spec->power_curve, input.power_curve, sizeof(spec->power_curve));
    spec->negative_lean_limit = input.negative_lean_limit;
    spec->positive_lean_limit = input.positive_lean_limit;
    spec->gear_count = input.gear_count;
    spec->boost_capacity = input.boost_capacity;
    spec->roll_lock = input.roll_lock;
}

uint32 rider_physics_curve(const RIDER_PHYSICS *spec, uint32 idx)
{
    /* Original interpolation sample29 aliases the minimum RPM word */
    return idx == 29 ? spec->rpm_min : spec->power_curve[idx];
}

uint32 rider_select_physics(uint32 index)
{
    XASSERT(index < 2);

    RIDER_ACTOR *object = rider_actor_roots.players[index];
    XASSERT(object);

    uint32 flags = object->motion.input_flags;
    uint32 enabled = rider_physics.group_flags;
    uint32 slot;
    FUNCTION_MARKER(0x80012764, "SLUS_010.53");
    if (flags & 0x08000000)
    {
        slot = object->descriptor->kind_flags & 15;
        uint32 group_mask = 1u << slot;
        if (!(enabled & group_mask))
            return group_mask;
        uint32 selector_offset = slot * 8;
        if (object->motion.paired_rider && object->list_node.next)
            return selector_offset;
    }
    else
    {
        slot = (enabled >> 24) - ((uint32)(index == 0 && cur_session->player_count == 2) + 1);
        uint32 selector_offset = slot * 8;
        if (!(enabled & 1u << (slot & 31)))
            return selector_offset;
    }
    uint32 physics_offset = (slot * 7) << 6;
    object->physics = (&rider_physics.specs[slot]);
    return physics_offset;
}

uint32 rider_physics_load_level(RIDER_PHYSICS *specs)
{
    char path[128];
    uint8 physics_bytes[1344];
    uint32 idx;
    uint32 handle;
    uint32 bytes;
    uint32 close_status;
    sint32 length;
    FUNCTION_MARKER(0x800654BC, "RASHCDI.BIN");
    length = snprintf(path, sizeof(path), "DATA\\LEVEL%d.ph", (sint32)(cur_session->difficulty + 1));
    XASSERT(!(!specs || length < 0 || (uint32)length >= sizeof(path)));

    handle = data_file_open_device(path, data_file_service.default_device);
    XASSERT((sint32)handle >= 0);
    bytes = data_file_read_bytes(handle, physics_bytes, 1344);
    if (bytes == sizeof(physics_bytes))
        for (idx = 0; idx < 3; ++idx)
        {
            rider_physics_decode(specs + idx, physics_bytes + 448 * idx);
        }
    close_status = data_file_close_handle(handle);
    XASSERT(!(bytes != 1344));

    return close_status;
}

uint32 rider_physics_read_file(const char *path, uint8 physics_bytes[448])
{
    uint32 handle, bytes, close_status;
    FUNCTION_MARKER(0x80065558, "RASHCDI.BIN");
    handle = data_file_open_device(path, data_file_service.default_device);
    XASSERT((sint32)handle >= 0);
    bytes = data_file_read_bytes(handle, physics_bytes, 448);
    close_status = data_file_close_handle(handle);
    XASSERT(bytes == 448);
    return close_status;
}

uint32 rider_physics_drive_limit(const RIDER_PHYSICS *specification, sint32 normal_gravity, sint32 steer_angle, sint32 surface_grip)
{
    FUNCTION_MARKER(0x8007EF60, "RASHCDG.BIN");
    sint32 lateral_grip = (sint32)fixed_mul(steer_angle, specification->lateral_grip_scale);
    sint32 lateral_grip_sq = (sint32)fixed_mul(lateral_grip, lateral_grip);
    sint32 normal_grip = (sint32)fixed_mul(surface_grip, normal_gravity);
    sint32 remaining_grip_sq = (sint32)fixed_mul(normal_grip, normal_grip) - lateral_grip_sq;
    sint32 remaining_grip;
    if (remaining_grip_sq < 0)
        return 0;
    remaining_grip = fixed_sqrt12(remaining_grip_sq) << 2;
    return fixed_signed_ratio(remaining_grip, specification->drive_grip_scale);
}

RIDER_KIND_TUNING rider_kind_tuning[RIDER_KIND_COUNT];
RIDER_AI_TUNING rider_ai_tuning;

static const uint32 interaction_defaults[20] = {0x20000, 0x8000, 0x18000, 0x400000, 0x70000, 0xC0000, 0x30000, 0x38000, 0x8000, 0x13333, 0x26666, 0x8000, 0x100000, 0x80000, 0x50000, 0x30000, 0x18000, 0x20000, 0x10000, 0x48000};

static const RIDER_KIND_TUNING kind_defaults[RIDER_KIND_COUNT] = {
    {{4, 13}, 7, -4, {0, 4, 2, 5, 3, 7, 6, 8, 1}, 11, 96, -10, {{2, -2}, {0, -2}}, 3145728, 1048576, 524288,  62914},
    {{4, 13}, 7, -4, {4, 6, 8, 7, 3, 1, 0, 5, 2}, 10, 96, -10, {{2, -2}, {0, -2}}, 2097152, 524288,  524288,  62914},
    {{1, 12}, 0, 0,  {1, 2, 5, 7, 6, 3, 4, 0, 8}, 10, 16, 0,   {{0, 0}, {0, 0}},   3932160, 983040,  1310720, 62914},
};

static const sint8 speed_bias_defaults[RIDER_SPEED_BIAS_PHASE_COUNT][RIDER_SPEED_BIAS_BAND_COUNT][4] = {
    {{32, -64, -16, -96}, {32, -64, -16, -96}, {32, -64, -16, -96}, {32, -64, -16, -96}, {32, -64, -16, -96}},
    {{-16, -32, 0, -96},  {-16, -32, 0, -96},  {-16, -32, 0, -96},  {-16, -32, 0, -96},  {-16, -32, 0, -96} },
    {{-32, -64, -64, 16}, {-32, -64, -64, 16}, {-32, -64, -64, 16}, {-32, -64, -64, 16}, {-32, -64, -64, 16}},
};

static const RIDER_STEER_REACTION steer_reaction_defaults[RIDER_STEER_REACTION_COUNT] = {
    {72,  192, 4},
    {96,  255, 2},
    {108, 127, 4},
    {104, 192, 2},
    {192, 192, 4},
    {72,  192, 2},
    {96,  255, 4},
    {108, 127, 2},
    {104, 192, 4},
    {192, 192, 2},
    {72,  192, 1},
    {96,  255, 2},
    {108, 127, 1},
    {104, 192, 1},
    {192, 192, 4},
    {72,  192, 4},
    {96,  255, 1},
    {108, 127, 1},
    {104, 192, 3},
    {196, 196, 3},
};

void rider_tuning_reset(void)
{
    memcpy(rider_kind_tuning, kind_defaults, sizeof(rider_kind_tuning));
    rider_ai_tuning = (RIDER_AI_TUNING){0};
    memcpy(rider_ai_tuning.interaction, interaction_defaults, sizeof(rider_ai_tuning.interaction));
    memcpy(rider_ai_tuning.speed_bias, speed_bias_defaults, sizeof(rider_ai_tuning.speed_bias));
    memcpy(rider_ai_tuning.steer_reactions, steer_reaction_defaults, sizeof(rider_ai_tuning.steer_reactions));
}

static void load_kinds(const uint8 *records)
{
    uint32 kind, side, relation;
    for (kind = 0; kind < RIDER_KIND_COUNT; ++kind)
    {
        const uint8 *record = records + 36 * kind;
        RIDER_KIND_TUNING *tuning = &rider_kind_tuning[kind];
        tuning->relation_thresholds[0] = record[4];
        tuning->relation_thresholds[1] = record[5];
        tuning->other_kind_bias = record[6];
        tuning->same_kind_bias = record[7];
        memcpy(tuning->item_priority, record + 8, sizeof(tuning->item_priority));
        tuning->reaction_gate = record[17];
        tuning->min_target_speed_scale = record[18];
        tuning->special_kind_bias = record[19];
        for (side = 0; side < 2; ++side)
        {
            for (relation = 0; relation < 2; ++relation)
            {
                tuning->relation_bias[side][relation] = record[20 + 2 * side + relation];
            }
        }
        memcpy(&tuning->front_range, record + 24, sizeof(tuning->front_range));
        memcpy(&tuning->rear_range, record + 28, sizeof(tuning->rear_range));
        memcpy(&tuning->lateral_range, record + 32, sizeof(tuning->lateral_range));
    }
}

static void load_interaction(const uint8 *record)
{
    memcpy(rider_ai_tuning.interaction, record, sizeof(rider_ai_tuning.interaction));
}

static void load_steer_reactions(const uint8 *parameters, const uint8 *steps)
{
    uint32 i;
    for (i = 0; i < RIDER_STEER_REACTION_COUNT; ++i)
    {
        rider_ai_tuning.steer_reactions[i].lock_ticks = parameters[2 * i];
        rider_ai_tuning.steer_reactions[i].rate = parameters[2 * i + 1];
        rider_ai_tuning.steer_reactions[i].action_step = steps[i];
    }
}

void rider_tuning_load_speed_scales(const uint8 *tuning_bytes, sint32 speed_scale_offset)
{
    uint32 index;
    FUNCTION_MARKER(0x800645E4, "RASHCDI.BIN");
    XASSERT(!(!tuning_bytes || speed_scale_offset < 0));

    for (index = 0; index < RIDER_KIND_COUNT; ++index)
    {
        memcpy(&rider_kind_tuning[index].speed_scale, tuning_bytes + (uint32)speed_scale_offset + 4 * index, sizeof(rider_kind_tuning[index].speed_scale));
    }
}

void rider_tuning_load_globals(void)
{
    char path[260];
    uint8 globals[2732];
    uint32 handle;
    uint32 flags;
    uint32 variant;
    SESSION_STATE *state;
    sint32 path_length;
    uint32 offset;

    FUNCTION_MARKER(0x80064610, "RASHCDI.BIN");
    path_length = snprintf(path, sizeof(path), "DATA\\GLOBALS.BI");
    XASSERT(path_length >= 0 && (uint32)path_length < sizeof(path));
    handle = data_file_open_device(path, data_file_service.default_device);
    XASSERT((sint32)handle >= 0);
    uint32 bytes = data_file_read_bytes(handle, globals, sizeof(globals));
    data_file_close_handle(handle);
    XASSERT(bytes == sizeof(globals));
    memcpy(rider_ai_tuning.rank_limits, globals, sizeof(rider_ai_tuning.rank_limits));
    memcpy(rider_ai_tuning.strategy_weights, globals + 4, sizeof(rider_ai_tuning.strategy_weights));
    load_interaction(globals + 12);
    load_kinds(globals + 92);
    memcpy(race_rules.time_limit_seconds, globals + 200, sizeof(race_rules.time_limit_seconds));
    memcpy(race_rules.event_delay_ticks, globals + 208, sizeof(race_rules.event_delay_ticks));
    race_rules.mission_offset = globals[216];
    race_rules.collision_speed_scale = globals[217];
    race_rules.mission_target_distance = globals[218];
    race_rules.mission_normal_offset = globals[219];
    _Static_assert(sizeof(RACE_MISSION_CHECKPOINT) == 4, "Globals checkpoint record size");
    memcpy(race_rules.mission_checkpoints, globals + 220, sizeof(race_rules.mission_checkpoints));
    memcpy(race_rules.following_separation_limit, globals + 240, sizeof(race_rules.following_separation_limit));
    memcpy(race_rules.race_activation_delay_q16, globals + 252, sizeof(race_rules.race_activation_delay_q16));
    memcpy(race_rules.rider_speed_ramp_duration_q16, globals + 288, sizeof(race_rules.rider_speed_ramp_duration_q16));
    memcpy(race_rules.rider_speed_ramp_interval_q16, globals + 324, sizeof(race_rules.rider_speed_ramp_interval_q16));
    memcpy(race_rules.following_speed_margin, globals + 360, sizeof(race_rules.following_speed_margin));
    memcpy(race_rules.damage_divisor, globals + 372, sizeof(race_rules.damage_divisor));
    memcpy(race_rules.rider_speed_scale_q7, globals + 384, sizeof(race_rules.rider_speed_scale_q7));
    memcpy(race_rules.actor_distance_limit_q16, globals + 396, sizeof(race_rules.actor_distance_limit_q16));
    memcpy(race_rules.pursuit_player_start_speed, globals + 408, sizeof(race_rules.pursuit_player_start_speed));
    memcpy(race_rules.pursuit_rider_start_speed, globals + 420, sizeof(race_rules.pursuit_rider_start_speed));
    memcpy(race_rules.alternate_player_start_speed, globals + 432, sizeof(race_rules.alternate_player_start_speed));
    memcpy(race_rules.alternate_rider_start_speed, globals + 444, sizeof(race_rules.alternate_rider_start_speed));
    memcpy(race_rules.police_flash_interval_ticks, globals + 456, sizeof(race_rules.police_flash_interval_ticks));
    memcpy(race_rules.police_flash_pause_ticks, globals + 468, sizeof(race_rules.police_flash_pause_ticks));
    memcpy(race_rules.police_flash_cycles, globals + 480, sizeof(race_rules.police_flash_cycles));
    memcpy(race_rules.single_pursuit_limit_seconds, globals + 492, sizeof(race_rules.single_pursuit_limit_seconds));
    memcpy(race_rules.versus_pursuit_limit_seconds, globals + 504, sizeof(race_rules.versus_pursuit_limit_seconds));
    memcpy(race_rules.pursuit_intercept_distance_q16, globals + 516, sizeof(race_rules.pursuit_intercept_distance_q16));
    memcpy(race_rules.stationary_follow_distance, globals + 528, sizeof(race_rules.stationary_follow_distance));
    memcpy(race_rules.rider_spawn_interval_ticks, globals + 576, sizeof(race_rules.rider_spawn_interval_ticks));
    memcpy(race_rules.rider_spawn_distance, globals + 600, sizeof(race_rules.rider_spawn_distance));
    memcpy(race_rules.rider_spawn_probability, globals + 612, sizeof(race_rules.rider_spawn_probability));
    memcpy(race_rules.rider_respawn_speed, globals + 636, sizeof(race_rules.rider_respawn_speed));
    memcpy(race_rules.recovery_wait_ticks, globals + 660, sizeof(race_rules.recovery_wait_ticks));
    memcpy(race_rules.outcome_speed_blend_ticks, globals + 672, sizeof(race_rules.outcome_speed_blend_ticks));
    memcpy(race_rules.police_speed_decay_delay_q16, globals + 684, sizeof(race_rules.police_speed_decay_delay_q16));
    memcpy(race_rules.police_speed_decay_interval_q16, globals + 696, sizeof(race_rules.police_speed_decay_interval_q16));
    memcpy(race_rules.police_speed_decay_step, globals + 708, sizeof(race_rules.police_speed_decay_step));
    memcpy(race_rules.pursuit_finish_rank_offset, globals + 720, sizeof(race_rules.pursuit_finish_rank_offset));
    if (session_state.race_control.demo_mode)
    {
        variant = (-(cur_session->race_mode & 1) & 0xFFFFFFFB) + 7;
    }
    else
    {
        flags = cur_session->race_mode;
        if (flags & 4 && flags != 44)
            variant = 6;
        else
        {
            state = cur_session;
            flags = state->race_mode;
            variant = 2 * (flags & 1);
            if (flags & 8)
                variant += 4;
            variant += state->player_count == 2;
        }
    }
    offset = 732 + 60 * (((sint16)cur_session->difficulty_setting) + 4 * variant);
    XASSERT(offset <= sizeof(globals) - 60);
    memcpy(rider_ai_tuning.speed_bias, globals + offset, sizeof(rider_ai_tuning.speed_bias));
    memcpy(rider_ai_tuning.peer_adjustments, globals + 2652, sizeof(rider_ai_tuning.peer_adjustments));
    memcpy(rider_ai_tuning.self_adjustments, globals + 2660, sizeof(rider_ai_tuning.self_adjustments));
    memcpy(&rider_ai_tuning.event_adjustments, globals + 2668, sizeof(rider_ai_tuning.event_adjustments));
    load_steer_reactions(globals + 2672, globals + 2712);
}

FIGHT_DATA fight_data;

HEAP_BLOCK *fight_data_load(const char *name)
{
    char path[24];
    HEAP_BLOCK *buffer = NULL;
    uint32 bytes = UINT32_MAX, event_count = 0, event_pos = 0;
    uint32 index;
    FIGHT_GROUP_HEADER headers[FIGHT_GROUP_COUNT];
    uint8 *input = NULL;
    FIGHT_EVENT *events;
    int length;
    FUNCTION_MARKER(0x800653E8, "RASHCDI.BIN");
    length = snprintf(path, sizeof(path), "%s.bin", name);
    XASSERT(!(length < 0 || length >= (int)sizeof(path)));

    {
        uint32 file_handle = data_file_open(path);
        if (file_handle != UINT32_MAX)
        {
            DATA_FILE *file_record = &data_files[file_handle];
            buffer = heap_alloc(file_record->size, 0);
            if (buffer)
            {
                input = malloc(file_record->size ? file_record->size : 1);
                XASSERT(input);

                bytes = data_file_read(file_handle, input, file_record->size);
            }
        }
        data_file_close(file_handle);
    }
    if ((sint32)bytes < 0 || !buffer)
    {
        free(input);
        return 0;
    }
    if (bytes < sizeof(headers))
    {
        heap_release(buffer);
        free(input);
        return 0;
    }
    memcpy(headers, input, sizeof(headers));
    for (index = 0; index < FIGHT_GROUP_COUNT; ++index)
    {
        const FIGHT_GROUP_HEADER *header = headers + index;
        /* Header pointer fixups are not serialized event or move data */
        if (header->events_offset > bytes || header->event_count > (bytes - header->events_offset) / sizeof(FIGHT_EVENT) || header->event_count && header->events_offset < sizeof(headers) || header->moves_offset < sizeof(headers) || header->moves_offset > bytes || header->move_count > (bytes - header->moves_offset) / FIGHT_RECORD_BYTES)
        {
            heap_release(buffer);
            free(input);
            return 0;
        }
        event_count += header->event_count;
    }
    events = event_count ? malloc(event_count * sizeof(*events)) : NULL;
    if (event_count && !events)
    {
        heap_release(buffer);
        free(input);
        return 0;
    }
    free(fight_data.events);
    free(fight_data.file);
    fight_data.events = events;
    fight_data.file = input;
    fight_data.file_bytes = bytes;
    for (index = 0; index < FIGHT_GROUP_COUNT; ++index)
    {
        const FIGHT_GROUP_HEADER *header = headers + index;
        FIGHT_GROUP *group = fight_data.groups + index;
        group->moves = input + header->moves_offset;
        group->move_bytes = bytes - header->moves_offset;
        group->events = events ? events + event_pos : NULL;
        if (header->event_count)
            memcpy(events + event_pos, input + header->events_offset, header->event_count * sizeof(*events));
        event_pos += header->event_count;
    }
    return buffer;
}

static uint32 road_progress_score(const RIDER_ACTOR *rider);
static uint32 checkpoint_progress(RIDER_ACTOR *rider, RIDER_BODY_STATE *body);
static uint32 update_finish_status(RIDER_ACTOR *rider);

static uint32 road_progress_score(const RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x8003B96C, "SLUS_010.53");
    XASSERT(rider);

    if (rider_has_road_link(rider))
        return rider->motion.spatial.race_progress;
    return 0x7FFFF000;
}

uint32 rider_compute_race_rank(struct RIDER_ACTOR *rider, uint32 rank_mode)
{
    SESSION_STATE *session = cur_session;
    RIDER_STATE *rider_state = rider->descriptor;
    uint32 player_count = session->player_count;
    uint32 rider_tag = rider->motion.descriptor.state.tag;
    uint32 rank = 1;
    sint32 progress_score;
    uint32 rider_idx;
    sint32 slot_countdown;
    FUNCTION_MARKER(0x800138E8, "SLUS_010.53");
    if ((rider_state->kind_flags & 0x0F) == 2 && rider_state->rank < 0xF7 && (rider_tag >= player_count || session->race_mode & 1 && !(session_state.race_control.outcome_flags & 1)))
        return actor_pool_state[0].active_count + 1;
    if (rider_state->finish_ticks || rider_state->rank >= 0xF8)
        return rider_state->rank;
    progress_score = road_progress_score(rider);
    slot_countdown = (*actor_pools[0].last_idx);
    rider_idx = 0;
    while (slot_countdown >= 0)
    {
        XASSERT(rider_idx < RIDER_ACTOR_LIMIT && rider_idx < actor_pool_state[0].capacity && actor_pool_state[0].allocation.reservation);

        RIDER_ACTOR *peer = &rider_actors[rider_idx];
        RIDER_STATE *peer_state = peer->descriptor;
        if ((rider_tag < player_count || (peer_state->kind_flags & 0x0F) != 2) && peer->motion.descriptor.state.tag != rider_tag && actor_pool_state[0].active_count >= peer_state->rank)
        {
            if (rank_mode == 1)
                rank += ((sint32)peer_state->finish_ticks) > 0;
            else
            {
                sint32 peer_progress_score = road_progress_score(peer);
                rank += ((sint32)peer_state->finish_ticks) > 0 || peer_progress_score < progress_score;
            }
        }
        --slot_countdown;
        ++rider_idx;
    }
    return rank;
}

static uint32 checkpoint_progress(RIDER_ACTOR *rider, RIDER_BODY_STATE *body)
{
    VEC3 vector;
    uint32 output;
    if (body->mode >= 3)
        return body->spatial.road_position.progress;
    if (!((sint16)rider->motion.spatial.participation_flags.parts.active_flags))
        return rider->motion.spatial.road_position.progress;
    vector3_add_scaled(rider->motion.spatial.collision.origin.values, (rider->motion.spatial.collision.basis.values + 6), rider->motion.spatial.collision.half_length, vector.values);
    road_piece_coordinates(vector.values, rider->motion.spatial.route.state.piece_ref, NULL, &output);
    return rider->motion.spatial.route.state.piece_ref->progress + output;
}

static uint32 update_finish_status(RIDER_ACTOR *rider)
{
    uint32 finish_link;
    ROAD_INTERSECTION_REFERENCE paired_finish_path;
    uint32 paired_finish_link;

    SESSION_STATE *race;
    RIDER_STATE *descriptor;
    RIDER_BODY_STATE *secondary;
    uint32 finished = 0;
    uint32 stage_match = 0;
    uint32 progress;
    sint32 last_delta = 0;
    FUNCTION_MARKER(0x800B9958, "RASHCDG.BIN");
    if (!rider)
        return 0;
    race = cur_session;
    descriptor = rider->descriptor;
    secondary = rider->motion.body;
    XASSERT(descriptor);

    if (descriptor->finish_ticks)
    {
        if (rider->motion.descriptor.state.tag < race->player_count && !(rider->motion.input_flags & 0x08000000))
            rider->motion.input_flags |= 0x08000000;
        return 1;
    }
    if (rider->motion.descriptor.state.tag < race->player_count && race->race_mode != 33)
    {
        if (session_state.race_control.demo_mode && ((sint32)session_state.race_control.demo_mode) < 3 && ((sint32)race->race_ticks) > 108000)
            finished = 1;
        else if ((uint32)race->race_mode == 36 && ((sint32)session_state.race_timing.time_limit_ticks) < ((sint32)race->race_ticks) || race->race_mode & 1 && ((sint32)(session_state.race_timing.time_limit_ticks - (race->race_ticks - session_state.race_timing.mission_start_ticks))) <= 0)
        {
            finished = 1;
            descriptor->rank = (uint8)0xFA;
        }
        else if (race->race_mode & 4)
        {
            if ((uint32)race->race_mode == 44)
                finished = ((sint32)race->race_ticks) > 216000;
            else
                finished = ((sint32)race->race_ticks) > 108000;
        }
    }
    if (!finished)
    {
        if (((sint16)race_layout.intersection_count) != -1)
        {
            uint32 stage = race->mission_phase;
            const ROAD_POSITION *route;
            ROAD_INTERSECTION_REFERENCE path;
            uint32 crossed;
            if (race->race_mode == 44 && rider->motion.descriptor.state.tag < race->player_count)
            {
                if (race_rules_checkpoint_route(stage) == rider->motion.spatial.road_position.route_key)
                    stage_match = 2;
                if (!stage && ((sint32)session_state.race_timing.time_limit_ticks) < ((sint32)race->race_ticks) && !(rider->motion.input_flags & 0x08000000))
                {
                    sint32 difference = (sint16)(rider->motion.spatial.road_position.progress >> 16) - race_rules_checkpoint_progress(stage);
                    if (stage_match && ((sint32)((uint32)((sint32)(difference < 0 ? (0 - ((uint32)difference)) : (uint32)difference)))) < 400)
                        rider->motion.input_flags |= 0x28000000;
                    else
                    {
                        descriptor->rank = (uint8)0xFA;
                        finished = 1;
                    }
                }
            }
            if (rider_body_require(secondary)->mode >= 3)
            {
                route = &secondary->spatial.road_position;
                path = secondary->spatial.intersection;
            }
            else
            {
                route = &rider->motion.spatial.road_position;
                path = rider->motion.spatial.intersection;
            }
            crossed = 0;
            if (route->route_key == race_layout.finish.route && road_intersection_present(path))
                crossed = road_intersection_members(path) >> (((uint16)rider->motion.descriptor.state.tag) & 31) & 1;
            crossed |= stage_match;
            if (crossed)
            {
                const RACE_CHECKPOINT_POSITION *checkpoint = &race_layout.finish;
                progress = checkpoint_progress(rider, secondary);
                if (crossed & 1)
                {
                    uint32 delta = progress - checkpoint->progress;
                    last_delta = delta;
                    finished = (finish_link = checkpoint->link, ((uint32)(((!road_intersection_present(path) || road_intersection_id(path) != finish_link) && finish_link != 0xFFFFFFFF) ? 0 : (((sint32)(checkpoint->direction ^ delta)) >= 0))));
                    if (secondary->action_flags & 0x10)
                    {
                        RIDER_ACTOR *paired = rider->motion.paired_rider;
                        RIDER_BODY_STATE *linked_body;
                        XASSERT(paired);

                        linked_body = paired->motion.body;
                        uint32 state = rider_body_require(linked_body)->mode;
                        if (state - 3 < 2 && !(linked_body->spatial.road_position.route_key >> 16) && (uint16)linked_body->spatial.road_position.route_key == checkpoint->route)
                        {
                            uint32 linked_delta = linked_body->spatial.road_position.progress - checkpoint->progress;
                            finished |= (paired_finish_path = linked_body->spatial.intersection, paired_finish_link = checkpoint->link, ((uint32)(((!road_intersection_present(paired_finish_path) || road_intersection_id(paired_finish_path) != paired_finish_link) && paired_finish_link != 0xFFFFFFFF) ? 0 : (((sint32)(checkpoint->direction ^ linked_delta)) >= 0))));
                        }
                    }
                }
                if (crossed & 2)
                {
                    sint32 direction = rider->motion.spatial.road_position.direction;
                    uint32 delta = progress - (race_rules_checkpoint_progress(stage) << 16);
                    last_delta = delta;
                    if (((sint32)(direction ^ mission_placements.travel_direction)) >= 0 && ((sint32)(direction ^ delta)) >= 0)
                    {
                        race->mission_phase = (uint8)(race->mission_phase + 1);
                        finished = mission_update_race_phase();
                    }
                    if (race->mission_phase == 1)
                        rider_update_route_dir();
                }
            }
        }
        else if ((sint16)rider->motion.spatial.participation_flags.word)
        {
            const ROAD_PIECE *piece = rider->motion.spatial.route.state.piece_ref;
            int at_exit;
            XASSERT(piece);

            at_exit = !piece->index;
            if (!at_exit)
            {
                const ROAD_SUBRECORD *segment = rider->motion.spatial.route.state.segment_ref;
                XASSERT(segment);

                at_exit = piece->index == segment->piece_count - 1;
            }
            if (at_exit && road_route_exit_unavailable(&rider->motion.spatial.route, rider->motion.spatial.road_position.direction))
                finished = 1;
        }
    }
    if (!finished)
        return 0;
    if (rider->motion.descriptor.state.tag < race->player_count)
    {
        uint32 phase = race->race_mode;
        uint32 status = descriptor->rank;
        if (!(rider->motion.input_flags & 0x08000000))
        {
            rider->motion.input_flags |= 0x08000000;
            session_state.race_control.transition_ticks = 0;
        }
        if (phase == 36 && status < 0xF7 && ((sint32)session_state.race_timing.time_limit_ticks) >= ((sint32)race->race_ticks))
            status = 0xFB;
        else if (phase == 33)
            status = 0xFA;
        else
        {
            if (phase & 1 && (descriptor->kind_flags & 15) == 2)
                status = 0xFA;
            if (race->mission_phase == 1)
                status = 0xFA;
            else if (race->mission_phase == 2)
                status = 0xFE;
            else if (phase & 4)
            {
                uint32 time = race->race_ticks;
                session_state.race_timing.split_ticks[3] = time;
                if (phase == 44 && ((sint32)time) > 216000 || phase != 44 && ((sint32)time) > 108000)
                    status = 0xFA;
            }
        }
        descriptor->rank = ((uint8)status);
        if (phase == 17 && (descriptor->kind_flags & 15) != 2)
        {
            RIDER_ACTOR *other = rider_actor_roots.players[rider->motion.descriptor.state.tag == 0];
            RIDER_STATE *other_descriptor;
            XASSERT(other && other->descriptor);

            other_descriptor = other->descriptor;
            if (!other_descriptor->finish_ticks && other_descriptor->rank < 0xF8)
                other_descriptor->finish_ticks = race->race_ticks;
        }
    }
    if (descriptor->rank < 0xF7)
        descriptor->rank = ((uint8)rider_compute_race_rank(rider, 1));
    descriptor->finish_ticks = race->race_ticks;
    rider_reset_finish_events(rider);
    race_results_record(rider->motion.descriptor.state.tag, 1);
    if (rider == rider_actor_roots.secondary && !(race->race_mode & 1))
    {
        RIDER_ACTOR *current = rider_actor_roots.primary;
        RIDER_STATE *current_descriptor;
        XASSERT(current && current->descriptor);

        current_descriptor = current->descriptor;
        uint32 status = descriptor->rank;
        if (current_descriptor->finish_ticks == race->race_ticks && status < 0xF7)
        {
            uint32 current_status = current_descriptor->rank;
            if (current_status < 0xF7 && race_layout.has_finish)
            {
                sint32 current_delta = current->motion.spatial.road_position.progress - race_layout.finish.progress;
                if (((uint32)((sint32)(last_delta < 0 ? (0 - ((uint32)last_delta)) : (uint32)last_delta))) < ((uint32)((sint32)(current_delta < 0 ? (0 - ((uint32)current_delta)) : (uint32)current_delta))))
                {
                    descriptor->rank = ((uint8)current_status);
                    current_descriptor->rank = ((uint8)status);
                    race_results.entries[current_status - 1].actor_id = rider->motion.descriptor.state.tag;
                    race_results.entries[status - 1].actor_id = current->motion.descriptor.state.tag;
                }
            }
        }
    }
    if (race->player_count == 2 && ((sint16)rider->motion.spatial.participation_flags.word) && rider_body_require(secondary)->mode < 2 && rider->motion.descriptor.state.tag >= 2)
    {
        if (((sint32)((((sint32)rider->motion.model.view_distance[0]) < ((sint32)rider->motion.model.view_distance[1]) ? rider->motion.model.view_distance[0] : rider->motion.model.view_distance[1]) << 10)) >= 3201)
        {
            rider->motion.spatial.participation_flags.word &= 0xFFFF0000;
            secondary->spatial.participation_flags.word &= 0xFFFF0000;
        }
    }
    return 1;
}

uint32 rider_collect_inactive(uint32 *inactive_mask)
{
    sint32 count = actor_pool_state[0].active_count;
    sint32 index;
    FUNCTION_MARKER(0x800B9794, "RASHCDG.BIN");
    if (count <= 0)
        return 0x80060000;
    for (index = 0; index < count; ++index)
    {
        RIDER_ACTOR *rider = &rider_actors[index];
        RIDER_BODY_STATE *secondary = rider->motion.body;
        RIDER_STATE *descriptor = rider->descriptor;
        uint32 mark = 0;
        uint32 status;
        if (rider->motion.descriptor.state.tag >= cur_session->player_count && (descriptor->kind_flags & 15) == 2 && !(rider->speed.flags & 0x10))
        {
            mark = 1;
        }
        else
        {
            XASSERT(secondary);

            secondary->flags &= 0xFDFFFFFF;
            rider->motion.input_flags &= 0xFFFBFFFF;
            rider->speed.flags &= (uint8)0xBF;
            if (descriptor->finish_ticks || update_finish_status(rider))
            {
                status = descriptor->rank;
                if (status < 0xF7 || status == 0xFA || status == 0xFE || status == 0xFF)
                    rider->motion.input_flags |= 0x08000000;
                if ((uint8)(status + 2) < 2)
                    mark = 1;
            }
            if (!mark && !((sint16)rider->motion.spatial.participation_flags.parts.active_flags) && (secondary->mode < 3 || !((sint16)secondary->spatial.participation_flags.parts.active_flags)))
                mark = 1;
        }
        if (mark)
            *inactive_mask |= 1u << (index & 31);
    }
    return 0;
}
