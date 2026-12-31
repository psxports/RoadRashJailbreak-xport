#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#include "actors.h"
#include "track_map.h"
#include "common.h"
#include "xport.h"
#include "rider.h"
#include "passing_actors.h"
#include "ambient_actors.h"
#include "model.h"
#include "race_audio.h"
#include "traffic.h"
#include "collision.h"
#include "effects.h"
#include "animation.h"
#include "camera.h"
#include "rider_body.h"
#include "input.h"
#include "session.h"
#include "psx.h"
#include "road_route.h"
#include "audio.h"
#include "geometry.h"
#include "arena_actors.h"
#include "scene_resources.h"
#include "mission_placements.h"
#include "resource_stream.h"
#include "render.h"
#include "race.h"

static uint32 rider_update_recovery_events(struct RIDER_ACTOR *primary_rider);
static uint32 rider_body_update_recovery_action(struct RIDER_BODY_STATE *body);
static uint32 rider_body_update_control_motion(RIDER_BODY_STATE *body_state, sint32 delta);

uint32 rider_body_update_ground_state(RIDER_BODY_STATE *body, sint32 delta)
{
    COLLISION_PLAYER_BARRIER *table;
    const sint16 *normal_source = NULL;
    const ROAD_PIECE *wall, *normal_piece;
    const ROAD_JUNCTION_BARRIER *record;
    sint32 x;
    sint32 z;
    uint32 larger;
    uint32 smaller;
    uint32 approximation;
    uint32 sign;
    uint32 dot;
    uint32 flags;
    sint32 angle;
    uint32 numerator;
    uint32 quotient;
    uint32 outcome;
    uint32 displacement[3];
    sint32 distance;
    sint32 facing;
    uint32 normal_y;
    int nearby = 0;
    int barrier = 0;
    int positive;
    int y_positive;
    sint16 reversed[3];
    const sint16 *normal = NULL;
    unsigned axis;
    sint64 products[3];
    FUNCTION_MARKER(0x80097BCC, "RASHCDG.BIN");
    XASSERT(body);

    ACTOR_SPATIAL *spatial = &body->spatial;
    const ACTOR_DESCRIPTOR *descriptor = &body->descriptor;
    if (!(body->flags & 0x18))
    {
        if ((uint32)descriptor->state.tag >> 5 == 1 && (descriptor->state.tag & 31) < ((sint32)cur_session->player_count))
        {
            const RIDER_ACTOR *rider = body->rider;
            XASSERT(rider);

            uint32 player_index = rider->motion.descriptor.state.tag;
            XASSERT(player_index < ((sizeof(collision_player_barriers)) / (sizeof(collision_player_barriers[0]))));

            table = &collision_player_barriers[player_index];
            if (table->active && table->road_key == spatial->road_position.route_key)
            {
                x = table->position[0] - spatial->position.x;
                z = table->position[2] - spatial->position.z;
                sign = x >> 31;
                larger = sign + (x >> 16) ^ sign;
                sign = z >> 31;
                smaller = sign + (z >> 16) ^ sign;
                if (((sint32)larger) < ((sint32)smaller))
                {
                    uint32 major_distance = larger;
                    larger = smaller;
                    smaller = major_distance;
                }
                sint32 weighted_minor = smaller + (((sint32)smaller) >> 1);
                approximation = larger - (((sint32)larger) >> 5) - (((sint32)larger) >> 7);
                approximation += (weighted_minor >> 2) + (weighted_minor >> 6);
                if (((sint32)approximation) < 50)
                {
                    if (((sint32)vector3_dot(spatial->direction.values, table->normal)) <= 0)
                    {
                        dot = table->normal[0] * (((sint32)(table->position[0] - spatial->position.x)) >> 16);
                        dot += table->normal[2] * (((sint32)(table->position[2] - spatial->position.z)) >> 16);
                        nearby = ((sint32)dot) > 0;
                    }
                    normal_source = table->normal;
                }
            }
        }
        if (spatial->surface_contact.state.flags & 1 && spatial->surface_contact.state.first_surface_ref && !(body->model.flags & 0x200))
        {
            wall = spatial->route.state.piece_ref;
            XASSERT(wall != NULL);
            XASSERT(wall);

            distance = spatial->route.state.lateral;
            if (distance > 0 && wall->barrier_reach[0] || distance <= 0 && wall->barrier_reach[1])
            {
                normal_piece = spatial->route.state.piece_ref;
                XASSERT(normal_piece != NULL);
                XASSERT(normal_piece);

                facing = vector3_dot(spatial->direction.values, normal_piece->normal);
                wall = spatial->route.state.piece_ref;
                XASSERT(wall != NULL);
                XASSERT(wall);

                barrier = wall->barrier_reach[0] << 15 < distance && facing > 0 || distance < -(wall->barrier_reach[1] << 15) && facing < 0;
                if (barrier)
                {
                    normal_piece = spatial->route.state.piece_ref;
                    XASSERT(normal_piece != NULL);
                    XASSERT(normal_piece);

                    normal_source = normal_piece->normal;
                    if (facing > 0)
                    {
                        reversed[0] = (uint16)-normal_source[0];
                        reversed[1] = (uint16)-normal_source[1];
                        reversed[2] = (uint16)-normal_source[2];
                        normal = reversed;
                    }
                }
            }
            else
            {
                record = road_find_junction_barrier(spatial);
                if (record)
                {
                    if (((sint32)vector3_dot(spatial->direction.values, record->normal)) <= 0)
                    {
                        dot = record->normal[0] * (((sint32)(record->position[0] - spatial->position.x)) >> 16);
                        dot += record->normal[2] * (((sint32)(record->position[2] - spatial->position.z)) >> 16);
                        barrier = ((sint32)dot) > 0;
                    }
                    if (barrier)
                        normal_source = record->normal;
                }
            }
        }
        if (barrier || nearby)
        {
            if (!normal)
                normal = normal_source;
            body->flags |= 2;
            flags = body->flags;
            body->contact_normal[0] = normal[0];
            body->contact_normal[1] = normal[1];
            uint32 contact_normal_z = (uint16)normal[2];
            spatial->speed = 0;
            spatial->movement.z = 0;
            spatial->movement.y = 0;
            spatial->movement.x = 0;
            body->contact_normal[2] = ((uint16)contact_normal_z);
            if (flags & 0x800)
                body->flags = flags & 0xFFEFFEFF | 0x80;
            else if (!(flags & 0x100000))
            {
                body->flags = flags | 0x100001;
                body->recovery.response.time_left = fixed_unsigned_ratio(0x40000, 0x80000);
                dot = vector3_dot(normal, spatial->collision.basis.values);
                spatial->collision.basis.values[0] = normal[0];
                spatial->collision.basis.values[1] = normal[1];
                flags = body->flags;
                uint32 basis_normal_z = (uint16)normal[2];
                flags &= 0xFFF9FFFF;
                body->flags = flags;
                spatial->collision.basis.values[2] = ((uint16)basis_normal_z);
                if (((sint32)dot) < 0)
                {
                    spatial->collision.basis.values[0] = ((uint16)-spatial->collision.basis.values[0]);
                    spatial->collision.basis.values[2] = ((uint16)(0 - basis_normal_z));
                    spatial->collision.basis.values[1] = ((uint16)-spatial->collision.basis.values[1]);
                    flags = body->flags | 0x40000;
                }
                else
                    flags |= 0x20000;
                body->flags = flags;
                spatial->motion_response.state.accumulator = 0;
            }
        }
    }
    if (body->mode == 3)
    {
        if (((uint32)descriptor->state.tag >> 5 == 1 && (descriptor->state.tag & 31) < ((sint32)cur_session->player_count) || body->action_flags & 0x20) && spatial->speed > 196608)
            effect_spawn_burst(&body->model, 3, 300, 1);
        if (body->flags & 1)
            vector3_scale_short(spatial->speed, spatial->direction.values, spatial->movement.values);
        actor_update_ground_motion(body, NULL, delta);
        memory_copy_halfwords(9, spatial->world_basis.values, spatial->collision.basis.values);
        outcome = actor_update_ground_animation(&body->model);
        if (body->flags & 0x80000)
            outcome = 0;
    }
    else
    {
        uint32 turn_response = spatial->motion_response.state.accumulator;
        if (turn_response)
        {
            angle = (163 * ((uint32)fixed_mul(turn_response, delta))) >> 14 & 4095;
            numerator = 0 - ((sint16)rsin(angle)) * 16;
            vector3_combine_short((spatial->collision.basis.values + 6), spatial->collision.basis.values, spatial->collision.basis.values, numerator, ((sint16)rcos(angle)) * 16);
        }
        if (body->flags & 1)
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
            for (axis = 0; axis < 3; ++axis)
            {
                spatial->collision.basis.values[6 + axis] = ((uint16)xport_gte_read_data(9 + axis));
            }

            if (!vector3_normalize((spatial->collision.basis.values + 6)))
                actor_reset_spatial_basis(spatial);
            for (axis = 0; axis < 3; ++axis)
            {
                xport_gte_write_control(2 * axis, spatial->collision.basis.values[3 + axis]);
            }

            for (axis = 0; axis < 3; ++axis)
            {
                xport_gte_write_data(9 + axis, spatial->collision.basis.values[6 + axis]);
            }

            xport_gte_execute(0x178000C);
            for (axis = 0; axis < 3; ++axis)
            {
                spatial->collision.basis.values[axis] = ((uint16)xport_gte_read_data(9 + axis));
            }

            uint32 projection_sign_dot = (uint32)fixed_mul(spatial->direction.x * 16, spatial->collision.basis.values[3] * 16);
            projection_sign_dot += (uint32)fixed_mul(spatial->direction.z * 16, spatial->collision.basis.values[5] * 16);
            positive = ((sint32)projection_sign_dot) > 0;
            y_positive = spatial->collision.basis.values[4] * 16 > 0;
            uint32 projection_dot = (uint32)fixed_mul(spatial->direction.x * 16, spatial->collision.basis.values[3] * 16);
            projection_dot += (uint32)fixed_mul(spatial->direction.z * 16, spatial->collision.basis.values[5] * 16);
            normal_y = spatial->collision.basis.values[4] * 16;
            quotient = fixed_unsigned_ratio((positive ? projection_dot : (0 - projection_dot)), (y_positive ? normal_y : (0 - normal_y)));
            if (positive == y_positive)
                quotient = 0 - quotient;
            spatial->direction.y = ((uint16)(quotient >> 4));
            if (!vector3_normalize(spatial->direction.values))
                actor_reset_spatial_basis(spatial);
        }
        else if (spatial->motion_response.state.accumulator)
        {
            if (!vector3_normalize(spatial->collision.basis.values))
                actor_reset_spatial_basis(spatial);
            for (axis = 0; axis < 3; ++axis)
            {
                xport_gte_write_control(2 * axis, spatial->collision.basis.values[axis]);
            }

            for (axis = 0; axis < 3; ++axis)
            {
                xport_gte_write_data(9 + axis, spatial->collision.basis.values[3 + axis]);
            }

            xport_gte_execute(0x178000C);
            for (axis = 0; axis < 3; ++axis)
            {
                spatial->collision.basis.values[6 + axis] = ((uint16)xport_gte_read_data(9 + axis));
            }
        }
        flags = body->flags;
        if (flags & 0x10)
            vector3_add_scaled(spatial->movement.values, spatial->collision.basis.values, spatial->motion_response.state.parameter, spatial->position.values);
        else
        {
            if (flags & 0x60000)
            {
                flags &= 0xFFFFF9FF;
                body->flags = flags;
                body->flags = flags | ((flags & 0x20000) ? 0x400 : 0x200);
                XASSERT(body->rider);

                displacement[0] = body->rider->motion.spatial.position.x - spatial->position.x;
                displacement[1] = body->rider->motion.spatial.position.y - spatial->position.y;
                displacement[2] = body->rider->motion.spatial.position.z - spatial->position.z;

                flags = body->flags;
                dot = 0;
                if (!(flags & 0x800))
                {
                    for (axis = 0; axis < 3; ++axis)
                    {
                        products[axis] = ((sint64)((sint32)displacement[axis])) * (spatial->collision.basis.values[6 + axis] * 16);
                    }

                    dot += (uint32)(((uint64)products[0]) >> 16);
                    dot += (uint32)(((uint64)products[1]) >> 16);
                    dot += (uint32)(((uint64)products[2]) >> 16);
                }
                if (flags & 0x800 || ((sint32)dot) > 0)
                    body->flags = flags & 0xFFF9FFFF;
            }
            if (animation_action_kind((uint16)body->action_selection) == 8)
                rider_body_update_control_motion(body, delta);
        }
        outcome = rider_body_update_recovery_action(body);
    }
    if (outcome)
    {
        RIDER_ACTOR *recovery_rider = body->rider;
        XASSERT(recovery_rider);

        rider_update_recovery_events(recovery_rider);
    }
    if (body->mode == 4 || outcome)
    {
        spatial->world_basis.values[1] = (uint16)0;
        spatial->direction.x = spatial->collision.basis.values[6];
        spatial->direction.y = spatial->collision.basis.values[7];
        spatial->direction.z = spatial->collision.basis.values[8];
        spatial->world_basis.values[0] = spatial->collision.basis.values[8];
        spatial->world_basis.values[2] = ((uint16)-spatial->collision.basis.values[6]);
        if (!vector3_normalize(spatial->world_basis.values))
        {
            spatial->world_basis.values[0] = (uint16)4096;
            spatial->world_basis.values[2] = (uint16)0;
        }
        spatial->world_basis.values[4] = (uint16)4096;
        spatial->world_basis.values[7] = (uint16)0;
        spatial->world_basis.values[3] = (uint16)0;
        spatial->world_basis.values[5] = (uint16)0;
        spatial->world_basis.values[6] = ((uint16)-spatial->world_basis.values[2]);
        spatial->world_basis.values[8] = spatial->world_basis.values[0];
    }
    uint32 body_flags = body->flags & 0xFFFFFFFE;
    body->flags = body_flags;
    return body_flags;
}

static uint32 rider_update_recovery_events(RIDER_ACTOR *primary_rider)
{
    RIDER_EVENT *entry;
    RIDER_BODY_STATE *recovery_body;
    uint32 identity;
    uint32 state;
    uint32 event;
    uint32 flags;
    CAMERA *recovery_camera;
    SESSION_STATE *session_addr;
    uint16 forward_x;
    FUNCTION_MARKER(0x8009A038, "RASHCDG.BIN");
    uint32 queued = rider_event_count(&primary_rider->events);
    XASSERT(queued && queued <= RIDER_EVENT_CAPACITY);

    entry = rider_event_at(&primary_rider->events, queued - 1);
    entry->code = (uint16)18;
    identity = primary_rider->motion.descriptor.state.tag;
    session_addr = cur_session;
    entry->stamp = (uint16)0;
    entry->arg = ((uint16)identity);
    entry->stamp = ((uint16)((2180 * session_addr->race_ticks + 0x8000) >> 16 | 0xC000));
    recovery_body = primary_rider->motion.body;
    rider_body_require(recovery_body);
    if (((uint16)recovery_body->action_selection) == 44)
    {
        if (recovery_body->flags & 0x08000000)
        {
            forward_x = recovery_body->spatial.world_basis.values[6];
            recovery_body->spatial.world_basis.values[1] = ((uint16)-recovery_body->spatial.world_basis.values[7]);
            recovery_body->spatial.world_basis.values[2] = ((uint16)-recovery_body->spatial.world_basis.values[8]);
            recovery_body->spatial.world_basis.values[6] = recovery_body->spatial.world_basis.values[0];
            recovery_body->spatial.world_basis.values[0] = ((uint16)-forward_x);
            recovery_body->spatial.world_basis.values[7] = recovery_body->spatial.world_basis.values[1];
            recovery_body->spatial.world_basis.values[8] = recovery_body->spatial.world_basis.values[2];
        }
        else
        {
            recovery_body->spatial.world_basis.values[6] = ((uint16)-recovery_body->spatial.world_basis.values[0]);
            recovery_body->spatial.world_basis.values[0] = recovery_body->spatial.world_basis.values[6];
            recovery_body->spatial.world_basis.values[1] = recovery_body->spatial.world_basis.values[7];
            recovery_body->spatial.world_basis.values[7] = ((uint16)-recovery_body->spatial.world_basis.values[1]);
            recovery_body->spatial.world_basis.values[2] = recovery_body->spatial.world_basis.values[8];
            recovery_body->spatial.world_basis.values[8] = ((uint16)-recovery_body->spatial.world_basis.values[2]);
        }
    }
    recovery_body->spatial.direction.x = recovery_body->spatial.world_basis.values[6];
    recovery_body->spatial.direction.y = recovery_body->spatial.world_basis.values[7];
    recovery_body->spatial.direction.z = recovery_body->spatial.world_basis.values[8];
    memory_copy_halfwords(9, recovery_body->spatial.world_basis.values, recovery_body->spatial.collision.basis.values);
    state = (uint16)recovery_body->action_selection;
    event = (state == 51 || state == 45 || state == 61 || state == 62 || state == 68 || state == 57 || state == 53) ? 70 : 69;
    state = (uint16)recovery_body->action_selection;
    actor_play_action(event, &recovery_body->model, ((state - 60 < 4 || state == 44) ? 4096 : 0));
    session_addr = cur_session;
    recovery_body->spatial.motion_response.state.accumulator = 0;
    recovery_body->spatial.speed = 0;
    identity = primary_rider->motion.descriptor.state.tag;
    if (identity < session_addr->player_count)
    {
        XASSERT(identity < CAMERA_COUNT);

        recovery_camera = &cameras[identity];
        camera_surface_flags(&recovery_camera->flags);
        recovery_camera->flags = (recovery_camera->flags | 0x100000) & 0xF5FFFFFF;
    }
    flags = recovery_body->flags & 0xFEFFF07F | 0x80;
    recovery_body->flags = flags;
    return flags;
}

static uint32 rider_body_update_recovery_action(RIDER_BODY_STATE *body)
{
    uint32 action_id;
    uint32 animation_complete;
    uint32 inactive_action;
    uint32 cur_action;
    uint32 selected_action;
    uint32 camera_index;
    uint32 animation_period;
    uint32 action_complete;
    int recovery;
    int action_kind8;
    uint32 resume_requested;
    FUNCTION_MARKER(0x800986D0, "RASHCDG.BIN");
    XASSERT(body);

    action_id = (uint16)body->action_selection;
    recovery = action_id - 69 < 2;
    action_kind8 = animation_action_kind(action_id) == 8;
    if (recovery || action_kind8)
    {
        action_complete = 0;
        animation_complete = animation_instance_is_complete(body->animation_instance);
        if (animation_complete || action_kind8)
        {
            resume_requested = 0;
            const RIDER_ACTOR *rank_rider = body->rider;
            XASSERT(rank_rider && rank_rider->descriptor);

            if (rank_rider->descriptor->rank != 254)
            {
                if (recovery && !(body->flags & 0x800))
                    resume_requested = 1;
                else if (body->spatial.speed > 0 || body->flags & 0x10)
                    resume_requested = 1;
            }
            inactive_action = (uint16)body->action_selection;
            cur_action = (uint16)body->action_selection;
            inactive_action += (0 - ((uint32)(recovery || inactive_action - 72 < 2))) & 71 - cur_action;
            selected_action = cur_action + ((0 - ((uint32)(recovery || cur_action - 72 < 2))) & 71 - ((uint16)body->action_selection));
            selected_action = selected_action + ((0 - resume_requested) & ((body->spatial.speed > 163839) ? 73 : 72) - inactive_action) & 0xFFFF;
            if (selected_action != ((uint16)body->action_selection))
            {
                actor_play_action(selected_action, &body->model, (0u - recovery) & 0x1000 | 0x83);
                if ((uint32)body->descriptor.state.tag >> 5 == 1 && (body->descriptor.state.tag & 31) < ((sint32)cur_session->player_count) && recovery)
                {
                    const RIDER_ACTOR *camera_rider = body->rider;
                    XASSERT(camera_rider);

                    camera_index = camera_rider->motion.descriptor.state.tag;
                    XASSERT(camera_index < CAMERA_COUNT);

                    CAMERA *camera = &cameras[camera_index];
                    if (!camera->director.active)
                    {
                        camera->flags |= 0x600000;
                        camera->path.follow_start_pos = camera->eye_pos;
                    }
                    camera->flags &= 0xFFEFFFFF;
                }
            }
        }
    }
    else
        action_complete = animation_instance_is_complete(body->animation_instance);
    if (((uint16)body->action_selection) - 72 < 2u)
    {
        ANIMATION_COMMAND *commands = body->animation_instance->commands;
        if (commands[0].kind == 3 || commands[1].kind == 3)
            animation_period = 15;
        else
        {
            if (body->spatial.speed > 524287)
                animation_period = 22;
            else if (body->spatial.speed > 163839)
            {
                animation_period = (((sint32)(0 - 11 * ((uint32)fixed_mul(11915, (uint32)body->spatial.speed - 524288)))) >> 16) + 33;
            }
            else if (body->spatial.speed > 65535)
            {
                animation_period = (((sint32)(0 - 10 * ((uint32)fixed_mul(43690, (uint32)body->spatial.speed - 163840)))) >> 16) + 50;
            }
            else
                animation_period = 50;
        }
        body->animation_instance->clock.period = (animation_period ? animation_period : 10);
    }
    return action_complete;
}

uint32 actor_update_ground_animation(MODEL_BINDING *binding)
{
    sint32 speed;
    uint32 state;
    uint32 stopped = 0;
    uint32 timer;
    uint32 product;
    ANIMATION_INSTANCE *animation;
    uint32 flags;
    uint32 event;
    uint32 random;
    uint32 output_flags;
    FUNCTION_MARKER(0x8008FD5C, "RASHCDG.BIN");
    XASSERT(binding);

    RIDER_BODY_STATE *body = NULL;
    ACTOR_SPATIAL *spatial;
    const uint32 *selection;
    const uint32 *state_flags;
    if (binding->owner.kind == MODEL_OWNER_BODY)
    {
        body = binding->owner.actor.body;
        spatial = &body->spatial;
        selection = &body->action_selection;
        state_flags = &body->flags;
    }
    else if (binding->owner.kind == MODEL_OWNER_AMBIENT)
    {
        AMBIENT_ACTOR_STATE *ambient = binding->owner.actor.ambient;
        spatial = &ambient->spatial;
        selection = &ambient->action_selection;
        state_flags = &ambient->flags;
    }
    else
    {
        XASSERT(0);
    }
    ANIMATION_INSTANCE *const *animation_reference = model_owner_animation_link(binding);
    speed = spatial->speed;
    if (!speed)
    {
        state = (uint16)*selection;
        if (state - 60 >= 4)
            stopped = state - 67 >= 2;
    }
    state = (uint16)*selection;
    if (state == 44)
        return animation_instance_is_complete(*animation_reference);
    if (state == 55)
    {
        if (animation_instance_is_complete(*animation_reference))
        {
            uint32 clip_idx = animation_action_at(48)->clip_idx;
            const ANIMATION_EVENT *sequence = animation_event_lookup(48);
            animation_instance_play_range(*animation_reference, clip_idx, 0, 4, 15, 0, sequence);
            actor_publish_action(48, binding, 0);
        }
        return stopped;
    }
    if (state >= 48 && state <= 51)
    {
        if (speed > 1464860)
            timer = 4;
        else if (speed > 102539)
        {
            product = (uint32)fixed_mul(3152, speed - 102540u);
            if (state >= 50)
                product = 0 - 26 * product;
            else
                product = 0 - 16 * product;
            timer = (((sint32)product) >> 16) + ((state >= 50) ? 30 : 20);
        }
        else
            timer = (state >= 50) ? 30 : 20;
        (*animation_reference)->clock.period = (timer ? timer : 10);
        if (state >= 50)
            return speed <= 87890;
        if (state == 48)
        {
            animation = *animation_reference;
            ANIMATION_RESOURCE *resource = animation->resource;
            uint32 clip_idx = animation->commands[animation->command_index].clip;
            ANIMATION_RESOURCE *dictionary = animation_resource_require(resource);
            const ANIMATION_CLIP *clip = animation_resource_clip(dictionary, clip_idx);
            if (stopped || speed <= 117187 && 3 * ((sint16)((uint16)(clip->frame_count - 1u))) / 4 < ((sint32)animation->clock.frame))
            {
                uint32 category = model_owner_descriptor(binding)->state.tag;
                XASSERT((category >> 5) != 1 || body);

                flags = (((category >> 5 == 1 ? body->flags : *state_flags) & 0x08000000u) ? 2 : 258);
                actor_play_action(44, binding, flags);
                return 0;
            }
            if (animation_instance_is_complete(*animation_reference))
                actor_play_action(48, binding, 1);
            return stopped;
        }
        if (!animation_instance_is_complete(*animation_reference))
            return stopped;
        uint32 response_count = spatial->collision.response + 1;
        spatial->collision.response = (uint8)response_count;
        event = 49;
        flags = 0;
        if (((sint8)((uint8)response_count)) > 0)
        {
            random = random_next() % 3;
            event = (random ? 55 : 57) + (random == 1);
            flags = 2;
        }
        actor_play_action(event, binding, flags);
        return stopped;
    }
    if (!animation_instance_is_complete(*animation_reference))
        return stopped;
    event = actor_next_action(binding, &output_flags);
    stopped = stopped || ((uint16)(event - 69)) < 2;
    if (!stopped)
        actor_play_action(event & 0xFFFF, binding, output_flags);
    return stopped;
}

static uint32 rider_body_update_control_motion(RIDER_BODY_STATE *body_state, sint32 delta)
{
    uint32 turn_limit = 174762;
    uint32 speed_limit = 524288;
    uint32 held;
    uint32 attached;
    RIDER_ACTOR *control_rider;
    uint32 index;
    uint32 flags;
    uint32 left;
    uint32 right;
    uint32 neutral;
    uint32 positive;
    uint32 neutral_positive;
    uint32 neutral_negative;
    uint32 boost;
    uint32 distance;
    uint32 ratio;
    uint32 change;
    uint32 acceleration;
    uint32 speed;
    uint32 turn;
    uint32 lower;
    int numerator_positive;
    int divisor_positive;
    FUNCTION_MARKER(0x8009926C, "RASHCDG.BIN");
    held = body_state->flags >> 11 & 1;
    attached = body_state->action_flags >> 5 & 1;
    if (held)
    {
        if ((uint32)body_state->descriptor.state.tag >> 5 == 1 && (body_state->descriptor.state.tag & 31) < ((sint32)cur_session->player_count) || attached)
        {
            control_rider = body_state->rider;
            XASSERT(control_rider);

            if (attached)
            {
                control_rider = control_rider->motion.paired_rider;
                XASSERT(control_rider);
            }
            index = control_rider->motion.descriptor.state.tag + attached;
            if (cur_session->player_count >= 2)
                index += attached;
            if (pad_latched[index].analog)
            {
                uint32 analog_steer = pad_control.analog[index][PAD_ANALOG_STEER];
                if (analog_steer)
                {
                    body_state->flags &= 0xFFFFF9FF;
                    body_state->flags = body_state->flags | ((((sint32)analog_steer) > 0) ? 0x400 : 0x200);
                    turn_limit = (uint32)fixed_mul(turn_limit, ((((sint32)analog_steer) > 0) ? analog_steer : (0 - analog_steer)));
                }
                flags = body_state->flags;
                if (!(flags & 0x80))
                {
                    uint32 analog_drive = pad_control.analog[index][PAD_ANALOG_DRIVE];
                    if (analog_drive)
                    {
                        flags &= 0xFFFFFE7F;
                        body_state->flags = flags;
                        if (((sint32)analog_drive) >= 0)
                            body_state->flags = flags | 0x80;
                        else
                        {
                            body_state->flags = flags | 0x100;
                            speed_limit = (uint32)fixed_mul(speed_limit, 0 - analog_drive);
                            body_state->spatial.speed = speed_limit;
                        }
                    }
                }
            }
        }
    }
    left = body_state->flags >> 9 & 1;
    right = body_state->flags >> 10 & 1;
    neutral = (left | right) == 0;
    positive = body_state->spatial.motion_response.state.accumulator > 0;
    neutral_positive = neutral & positive;
    neutral_negative = neutral & (positive ^ 1);
    boost = neutral | left & positive | (positive ? 0 : right);
    if (boost)
        turn_limit *= 3;
    if (!held)
    {
        distance = ((sint32)(body_state->spatial.motion_response.state.parameter + ((((sint32)(uint32)body_state->spatial.motion_response.state.parameter) < 0) ? 3 : 0u))) >> 2;
        if (((sint32)distance) > 196608)
            distance = 196608;
        if (((sint32)distance) > 98303)
        {
            numerator_positive = ((sint32)speed_limit) > 0;
            divisor_positive = ((sint32)distance) > 0;
            ratio = fixed_unsigned_ratio((numerator_positive ? speed_limit : (0 - speed_limit)), (divisor_positive ? distance : (0 - distance)));
            if (numerator_positive != divisor_positive)
                ratio = 0 - ratio;
            if (((sint32)turn_limit) >= ((sint32)ratio))
                turn_limit = ratio;
            else
                speed_limit = (uint32)fixed_mul(turn_limit, distance);
        }
        else
        {
            uint32 scaled_speed_limit = (uint32)fixed_mul(turn_limit, distance);
            if (((sint32)speed_limit) < ((sint32)scaled_speed_limit))
            {
                numerator_positive = ((sint32)speed_limit) > 0;
                divisor_positive = ((sint32)distance) > 0;
                turn_limit = fixed_unsigned_ratio((numerator_positive ? speed_limit : (0 - speed_limit)), (divisor_positive ? distance : (0 - distance)));
                if (numerator_positive != divisor_positive)
                    turn_limit = 0 - turn_limit;
            }
            else
                speed_limit = (((sint32)scaled_speed_limit) < 262144) ? 262144 : scaled_speed_limit;
        }
    }
    if (body_state->flags & 0x80)
        speed_limit = 0;
    change = (uint32)fixed_mul(524288, delta);
    if (!(body_state->flags & 0x100) && (!held || neutral))
        change = 0 - 3 * change;
    acceleration = ((0 - (left | neutral_positive)) & 0xFFFAAAAB) + ((0 - (right | neutral_negative)) & 0x55555);
    acceleration += (0 - boost) & 2 * acceleration;
    speed = body_state->spatial.speed + change;
    uint32 speed_gap = speed_limit - speed;
    body_state->spatial.speed = (~(((sint32)speed) >> 31) & speed) + (((sint32)speed_gap) >> 31 & speed_gap);
    turn = body_state->spatial.motion_response.state.accumulator + ((uint32)fixed_mul(acceleration, delta));
    body_state->spatial.motion_response.state.accumulator = turn;
    lower = neutral_positive ? 0 : (0 - turn_limit);
    if (neutral_negative)
        turn_limit = 0;
    uint32 turn_gap = turn_limit - turn;
    uint32 turn_upper_correction = ((sint32)turn_gap) >> 31 & turn_gap;
    body_state->spatial.motion_response.state.accumulator = turn + (((sint32)(turn - lower)) >> 31 & lower - turn) + turn_upper_correction;
    return turn_upper_correction;
}

void actor_update_ground_motion(RIDER_BODY_STATE *body, AMBIENT_ACTOR_STATE *ambient, sint32 delta)
{
    uint32 action_id;
    sint32 component_sign;
    sint32 abs_dir_x;
    sint32 forward_gravity;
    sint32 drag_weight;
    VEC3 gravity;
    VEC3 velocity_delta;
    uint32 contact_projection;
    uint32 speed_mag;
    uint32 normalization_divisor;
    uint32 inv_speed;
    sint32 prev_speed;
    ANIMATION_INSTANCE *animation;
    uint32 flags;
    ACTOR_DIRECTION prev_dir;
    ACTOR_DIRECTION basis_dir;
    ACTOR_DIRECTION surface_up;
    int steep;
    int aligned = 1;
    int protected_action;
    unsigned axis;
    sint64 products[3];
    FUNCTION_MARKER(0x8008F754, "RASHCDG.BIN");
    XASSERT((body != NULL) != (ambient != NULL));

    ACTOR_SPATIAL *spatial = body ? (&body->spatial) : (&ambient->spatial);
    const ACTOR_DESCRIPTOR *descriptor = body ? (&body->descriptor) : (&ambient->descriptor);
    const uint32 *action_selection = body ? (&body->action_selection) : (&ambient->action_selection);
    ANIMATION_INSTANCE *const *animation_reference = body ? (&body->animation_instance) : (&ambient->animation_instance);
    uint32 *flags_owner = body ? (&body->flags) : (&ambient->flags);
    sint32 *ground_timer = body ? (&body->recovery.response.time_left) : (&ambient->spatial.motion_response.state.accumulator);
    steep = spatial->collision.basis.values[4] < 3547;
    action_id = (uint16)(*action_selection);
    if (action_id == 45 || action_id == 50 || action_id == 51)
    {
        component_sign = spatial->direction.x >> 31;
        abs_dir_x = (uint32)component_sign + spatial->direction.x ^ component_sign;
        component_sign = spatial->direction.z >> 31;
        aligned = !(((((sint32)((uint32)component_sign + ((sint16)(uint32)(uint16)spatial->direction.z) ^ component_sign)) < abs_dir_x) ? ((uint32)(uint16)spatial->direction.x ^ ((uint16)spatial->world_basis.values[6])) : ((uint32)(uint16)spatial->direction.z ^ ((uint16)spatial->world_basis.values[8]))) & 0x8000);
    }
    forward_gravity = (uint32)fixed_mul(spatial->world_basis.values[7] * 16, 643207);
    vector3_combine((spatial->world_basis.values + 6), spatial->world_basis.values, gravity.values, forward_gravity, ((uint32)fixed_mul(spatial->world_basis.values[1] * 16, 643207)));
    if (!spatial->speed && steep)
    {
        if (descriptor->state.tag >> 5 == 1)
        {
            XASSERT(body);

            for (axis = 0; axis < 3; ++axis)
            {
                products[axis] = ((sint64)gravity.values[axis]) * (((sint16)body->contact_normal[axis]) * 16);
            }

            contact_projection = 0;
            contact_projection += (uint32)(((uint64)products[0]) >> 16);
            contact_projection += (uint32)(((uint64)products[1]) >> 16);
            contact_projection += (uint32)(((uint64)products[2]) >> 16);

            if (((sint32)contact_projection) > 0)
                spatial->speed = 65536;
        }
    }
    if (!spatial->speed)
        return;
    action_id = (uint16)(*action_selection);
    protected_action = action_id == 45 || action_id == 55 || action_id == 56 || action_id == 57 || action_id == 52 || action_id == 53 || action_id == 58 || action_id == 59 || action_id == 54 || action_id == 49;
    uint32 timer_bits = (uint32)(*ground_timer) - delta;
    *ground_timer = timer_bits;
    if (((sint32)timer_bits) < 0)
        timer_bits = 0;
    *ground_timer = timer_bits;
    timer_bits += (0u - steep) & ((((sint32)timer_bits) < 65536) ? 65536 : timer_bits) - timer_bits;
    *ground_timer = timer_bits;
    action_id = (uint16)(*action_selection);
    drag_weight = (uint32)fixed_mul((sint32)((0u - (!steep && !protected_action)) & ((action_id - 50 < 2) ? 0xFFFF0000 : 0xFFFF8000)), delta);
    vector3_combine_wide(gravity.values, spatial->movement.values, velocity_delta.values, ((uint32)fixed_mul(timer_bits, delta)), drag_weight);
    spatial->movement.x += velocity_delta.x;
    spatial->movement.y += velocity_delta.y;
    prev_speed = spatial->speed;
    spatial->movement.z += velocity_delta.z;
    spatial->speed = vector3_length(spatial->movement.values);
    uint32 remaining_bits = *ground_timer;
    *ground_timer = ((((sint32)remaining_bits) > 0) ? (remaining_bits - delta) : 0);
    prev_dir = spatial->direction;

    if (spatial->speed)
    {
        speed_mag = (spatial->speed < 0) ? (0 - (uint32)spatial->speed) : (uint32)spatial->speed;
        normalization_divisor = (((sint32)speed_mag) >> 1) + (((sint32)(speed_mag - 2)) >> 31);
        inv_speed = normalization_divisor ? (0x80000000 / normalization_divisor) : 0xFFFFFFFF;
        if (spatial->speed < 0)
            inv_speed = 0 - inv_speed;
        vector3_scale_to_short(inv_speed, spatial->movement.values, spatial->direction.values);
    }
    if (((sint32)vector3_dot(spatial->direction.values, prev_dir.values)) < 0)
    {
        animation = *animation_reference;
        ANIMATION_COMMAND *command = animation->commands + animation->command_index;
        if (command->flags & 1)
        {
            command->flags = (uint8)(command->flags & 0xFE);
            flags = (*flags_owner) & 0xF7FFFFFF;
        }
        else
        {
            command->flags = (uint8)(command->flags | 1);
            flags = (*flags_owner) | 0x08000000;
        }
        *flags_owner = flags;
    }
    if (spatial->speed < prev_speed && (protected_action || steep && spatial->speed <= 87890))
    {
        spatial->speed = prev_speed;
        vector3_scale_short(prev_speed, spatial->direction.values, spatial->movement.values);
    }
    basis_dir = spatial->direction;

    for (axis = 0; axis < 3; ++axis)
    {
        spatial->world_basis.values[6 + axis] = basis_dir.values[axis];
    }

    if (!aligned)
        for (axis = 0; axis < 3; ++axis)
        {
            spatial->world_basis.values[6 + axis] = ((uint16)-basis_dir.values[axis]);
        }

    for (axis = 0; axis < 3; ++axis)
    {
        surface_up.values[axis] = spatial->collision.basis.values[3 + axis];
    }

    for (axis = 0; axis < 3; ++axis)
    {
        spatial->world_basis.values[3 + axis] = surface_up.values[axis];
    }

    for (axis = 0; axis < 3; ++axis)
    {
        xport_gte_write_control(2 * axis, spatial->world_basis.values[3 + axis]);
    }

    for (axis = 0; axis < 3; ++axis)
    {
        xport_gte_write_data(9 + axis, spatial->world_basis.values[6 + axis]);
    }

    xport_gte_execute(0x178000C);
    for (axis = 0; axis < 3; ++axis)
    {
        spatial->world_basis.values[axis] = ((uint16)xport_gte_read_data(9 + axis));
    }

    if (!vector3_normalize(spatial->world_basis.values))
        actor_reset_spatial_basis(spatial);
    for (axis = 0; axis < 3; ++axis)
    {
        xport_gte_write_control(2 * axis, spatial->world_basis.values[axis]);
    }

    for (axis = 0; axis < 3; ++axis)
    {
        xport_gte_write_data(9 + axis, spatial->world_basis.values[3 + axis]);
    }

    xport_gte_execute(0x178000C);
    for (axis = 0; axis < 3; ++axis)
    {
        spatial->world_basis.values[6 + axis] = ((uint16)xport_gte_read_data(9 + axis));
    }

    spatial->direction.x = spatial->world_basis.values[6];
    spatial->direction.y = spatial->world_basis.values[7];
    spatial->direction.z = spatial->world_basis.values[8];
    if (!aligned)
    {
        spatial->direction.x = -spatial->world_basis.values[6];
        spatial->direction.y = -spatial->world_basis.values[7];
        spatial->direction.z = -spatial->world_basis.values[8];
    }
}

void rider_body_update_pitch_animation(RIDER_BODY_STATE *body_state)
{
    RIDER_ACTOR *mount;
    ANIMATION_INSTANCE *animation;
    uint32 clip_id;
    uint32 pitch_blend, frame_phase;
    uint32 frame_fraction;
    sint32 pitch_sign_mask;
    uint32 blend_upper_delta;
    sint32 pitch_angle;
    uint32 last_frame;
    sint32 fraction_numerator;
    sint32 frame_period;
    FUNCTION_MARKER(0x800C341C, "RASHCDG.BIN");
    mount = body_state->rider;
    XASSERT(mount);

    pitch_angle = mount->controls.pitch_angle;
    if (body_state->action_flags & 0x20)
    {
        mount = mount->motion.paired_rider;
        XASSERT(mount);
    }
    animation = body_state->animation_instance;
    ANIMATION_COMMAND *commands = animation->commands;
    ANIMATION_RESOURCE *resource = animation->resource;
    clip_id = commands[animation->command_index].clip;
    ANIMATION_RESOURCE *clip_resource = animation_resource_require(resource);
    last_frame = (sint16)((uint16)(animation_resource_clip(clip_resource, clip_id)->frame_count - 1));
    body_state->recovery.pose_offset.x = mount->motion.spatial.position.x - mount->motion.spatial.collision.origin.x;
    body_state->recovery.pose_offset.y = mount->motion.spatial.position.y - mount->motion.spatial.collision.origin.y;
    body_state->recovery.pose_offset.z = mount->motion.spatial.position.z - mount->motion.spatial.collision.origin.z;
    memory_copy_halfwords(9, mount->motion.spatial.world_basis.values, body_state->spatial.world_basis.values);
    if (((sint32)((uint32)mount->controls.pitch.motion.rate)) < 0 && pitch_angle >= -45752)
    {
        pitch_sign_mask = pitch_angle >> 31;
        pitch_blend = (uint32)fixed_mul(pitch_angle + (uint32)pitch_sign_mask ^ pitch_sign_mask, 93873);
        blend_upper_delta = 65536 - pitch_blend;
        pitch_blend = (pitch_blend & ~(((sint32)pitch_blend) >> 31)) + (blend_upper_delta & ((sint32)blend_upper_delta) >> 31);
        frame_phase = pitch_blend * last_frame;
        animation = body_state->animation_instance;
        animation->flags |= 8;
        animation = body_state->animation_instance;
        animation->clock.frame = ((sint32)frame_phase) >> 16;
        animation = body_state->animation_instance;
        animation->clock.fraction = ((sint32)(animation->clock.period * (frame_phase - (animation->clock.frame << 16)))) >> 16;
        animation = body_state->animation_instance;
        animation->clock.remainder = 0;
        return;
    }
    animation = body_state->animation_instance;
    fraction_numerator = animation->clock.fraction << 16;
    frame_period = animation->clock.period;
    if (!frame_period)
        frame_fraction = (fraction_numerator < 0) ? 1 : 0xFFFFFFFF;
    else if ((fraction_numerator == INT32_MIN) && frame_period == -1)
        frame_fraction = 0x80000000;
    else
        frame_fraction = fraction_numerator / frame_period;
    frame_phase = animation->clock.frame << 16;
    animation->flags |= 8;
    frame_phase += frame_fraction + (last_frame << 16);
    animation = body_state->animation_instance;
    animation->clock.frame = ((sint32)frame_phase) >> 16;
    animation = body_state->animation_instance;
    animation->clock.fraction = ((sint32)(animation->clock.period * (frame_phase - (animation->clock.frame << 16)))) >> 16;
    body_state->animation_instance->clock.remainder = 0;
    {
        rider_body_resolve_launch(body_state);
        return;
    }
}

void rider_body_update_steer_animation(RIDER_BODY_STATE *body_state)
{
    RIDER_ACTOR *mount;
    ANIMATION_INSTANCE *animation;
    uint32 clip_idx;
    uint32 magnitude;
    uint32 sign;
    uint32 complement;
    sint32 steer_angle;
    uint32 last_frame;
    FUNCTION_MARKER(0x800C3630, "RASHCDG.BIN");
    mount = body_state->rider;
    XASSERT(mount);

    animation = body_state->animation_instance;
    steer_angle = mount->dynamics.steer_angle;
    ANIMATION_RESOURCE *resource = animation->resource;
    ANIMATION_COMMAND *frames = animation->commands;
    sign = steer_angle >> 31;
    clip_idx = frames[animation->command_index].clip;
    ANIMATION_RESOURCE *table = animation_resource_require(resource);
    magnitude = steer_angle + sign ^ sign;
    last_frame = (sint16)((uint16)(animation_resource_clip(table, clip_idx)->frame_count - 1));
    if (((sint32)magnitude) > 80066)
    {
        animation->flags |= 8;
        animation = body_state->animation_instance;
        animation->clock.frame = last_frame;
        animation = body_state->animation_instance;
        animation->clock.fraction = ((sint32)(animation->clock.period * ((last_frame - animation->clock.frame) << 16))) >> 16;
        body_state->animation_instance->clock.remainder = 0;
        {
            rider_body_resolve_launch(body_state);
            return;
        }
    }
    uint32 phase = (uint32)fixed_mul(magnitude - 45752, 125164);
    complement = 65536 - phase;
    phase = (phase & ~(((sint32)phase) >> 31)) + (complement & ((sint32)complement) >> 31);
    uint32 frame_position = phase * last_frame;
    animation = body_state->animation_instance;
    animation->flags |= 8;
    animation = body_state->animation_instance;
    animation->clock.frame = ((sint32)frame_position) >> 16;
    animation = body_state->animation_instance;
    animation->clock.fraction = ((sint32)(animation->clock.period * (frame_position - (animation->clock.frame << 16)))) >> 16;
    animation = body_state->animation_instance;
    animation->clock.remainder = 0;
    return;
}

void rider_body_update_bank_animation(RIDER_BODY_STATE *body_state)
{
    RIDER_ACTOR *mount;
    ANIMATION_INSTANCE *animation;
    uint32 clip_idx;
    uint32 negative = 0;
    uint32 motion;
    sint32 sign;
    sint32 bank_angle;
    sint32 last_frame;
    int finish;
    FUNCTION_MARKER(0x800C31CC, "RASHCDG.BIN");
    uint32 suppress_pair_flip = body_state->flags >> 27 & 1;
    mount = body_state->rider;
    XASSERT(mount);

    motion = mount->motion.mode_flags >> 5 & 1;
    bank_angle = mount->dynamics.bank_angle;
    if (mount->motion.paired_rider && !suppress_pair_flip)
        negative = ((uint32)bank_angle) >> 31;
    animation = body_state->animation_instance;
    ANIMATION_COMMAND *frames = animation->commands;
    ANIMATION_RESOURCE *resource = animation->resource;
    clip_idx = frames[animation->command_index].clip;
    ANIMATION_RESOURCE *table = animation_resource_require(resource);
    last_frame = (sint16)((uint16)(animation_resource_clip(table, clip_idx)->frame_count - 1));
    if (!motion)
    {
        finish = animation_instance_is_complete(body_state->animation_instance) != 0;
        if (!finish)
        {
            sign = bank_angle >> 31;
            if (((sint32)(bank_angle + (uint32)sign ^ sign)) <= 51471)
                return;
        }
        finish = 1;
    }
    else if (negative)
        finish = bank_angle <= -34314;
    else
        finish = !bank_angle || (last_frame ? (bank_angle > 0) : (bank_angle < 0));
    if (finish)
    {
        animation = body_state->animation_instance;
        animation->flags |= 8;
        animation = body_state->animation_instance;
        animation->clock.frame = last_frame;
        animation = body_state->animation_instance;
        animation->clock.fraction = ((sint32)(animation->clock.period * ((last_frame - animation->clock.frame) << 16))) >> 16;
        body_state->animation_instance->clock.remainder = 0;
        {
            rider_body_resolve_launch(body_state);
            return;
        }
    }
    uint32 phase = (uint32)(0 - fixed_mul(bank_angle + ((0 - ((uint32)last_frame)) & 0 - ((uint32)bank_angle) - bank_angle), 125164));
    if (!negative)
        phase += 65536;
    uint32 frame_position = phase * last_frame;
    animation = body_state->animation_instance;
    animation->flags |= 8;
    animation = body_state->animation_instance;
    animation->clock.frame = ((sint32)frame_position) >> 16;
    animation = body_state->animation_instance;
    animation->clock.fraction = ((sint32)(animation->clock.period * (frame_position - (animation->clock.frame << 16)))) >> 16;
    body_state->animation_instance->clock.remainder = 0;
    animation = body_state->animation_instance;
    animation->clock.fraction = 0;
    return;
}

static uint32 proximity_reset(uint32 player);
static void proximity_append(uint32 player, uint32 group, uint32 slot, uint32 distance);
static void proximity_classify(uint32 player, const COMPACT_ACTOR *actor, uint32 ordinal);
static uint32 proximity_pop(uint32 player, uint32 group);

ACTOR_POOL_DESC actor_pools[ACTOR_POOL_COUNT];
ACTOR_POOL_STATE actor_pool_state[ACTOR_POOL_COUNT];
ACTOR_ARENA actor_arena;
ACTOR_POOL_LIFECYCLE actor_pool_lifecycle;
ACTOR_POOL_SPAWN_RULES actor_spawn_rules;
ACTOR_PROXIMITY_PLAYER proximity_players[ACTOR_PROXIMITY_PLAYERS];

#pragma pack(push, 1)

typedef struct RIDER_POOL_FILE_ENTRY
{
    uint32 selection, lateral_offset, progress_offset;
} RIDER_POOL_FILE_ENTRY;

#pragma pack(pop)

typedef char rider_pool_file_entry_layout[(sizeof(RIDER_POOL_FILE_ENTRY) == 12 && offsetof(RIDER_POOL_FILE_ENTRY, lateral_offset) == 4 && offsetof(RIDER_POOL_FILE_ENTRY, progress_offset) == 8) ? 1 : -1];

static void reset_pools(void);
static uint32 allocate_model_buffers(void);
static uint32 refresh_police_counts(void);
static uint32 release_model_buffers(void);
static void finish_model_release(void);
static void release_models(void);
static uint32 release_secondary(void);

void actor_pools_allocate_secondary(void)
{
    uint32 compact_capacity;
    HEAP_BLOCK *reservation;
    ACTOR_PROXIMITY_PLAYER *proximity;
    uint32 slot_idx;
    uint32 group_idx;
    sint32 player_idx;
    FUNCTION_MARKER(0x80069000, "RASHCDI.BIN");
    actor_pool_state[6].allocation.reservation = NULL;
    compact_capacity = cur_session->race_mode & 16 ? 32 : 24;
    actor_pool_state[6].capacity = (uint8)compact_capacity;
    reservation = heap_alloc(280 * compact_capacity, 0);
    actor_pool_state[6].allocation.reservation = reservation;
    compact_actor_reset_intersections();
    if (reservation)
    {
        compact_actor_reset_all();
    }
    proximity_players[0].slot_count = 0;
    proximity_players[0].reservation_addr = 0;
    proximity_players[1].slot_count = 0;
    proximity_players[1].reservation_addr = 0;
    for (player_idx = 0; player_idx < ((sint32)cur_session->player_count); ++player_idx)
    {
        proximity = &proximity_players[player_idx];
        proximity->slot_count = actor_pool_state[6].capacity;
        reservation = heap_alloc(8 * proximity->slot_count, 0);
        proximity->reservation_addr = reservation;
        XASSERT(reservation);

        for (slot_idx = 0; (sint32)slot_idx < actor_pool_state[6].capacity; ++slot_idx)
        {
            proximity->entries[slot_idx].slot = (uint16)slot_idx;
            proximity->entries[slot_idx].next = NULL;
            proximity->entries[slot_idx].distance = UINT32_MAX;
        }
        for (group_idx = 0; group_idx < ACTOR_PROXIMITY_GROUPS; ++group_idx)
        {
            proximity->groups[group_idx].count = 0;
            proximity->groups[group_idx].head = NULL;
        }
    }
    actor_pool_state[2].allocation.reservation = NULL;
    if (session_state.race_control.extra_actors_enabled)
    {
        reservation = heap_alloc(2288, 0);
        actor_pool_state[2].allocation.reservation = reservation;
        if (reservation)
        {
            ambient_actor_reset_all();
        }
    }
}

static void reset_pools(void)
{
    uint32 actor_idx;
    MODEL_TRANSFORM_RANGE saved_transforms;
    SESSION_STATE *session;
    sint32 player;
    FUNCTION_MARKER(0x80068D54, "RASHCDI.BIN");
    for (actor_idx = 0; actor_idx < 16; ++actor_idx)
    {
        MODEL_BINDING *binding = &passing_actor_states[actor_idx].model;
        saved_transforms = binding->transforms;
        model_binding_clear(binding);
        passing_actor_clear(&passing_actor_states[actor_idx]);
        binding->transforms = saved_transforms;
    }
    actor_pool_state[3].active_count = 0;
    session = cur_session;
    actor_pool_state[3].first_free = 0;
    actor_pool_state[3].last_idx = 0xFFFFFFFF;
    for (player = 0; player < ((sint32)session->player_count); ++player)
    {
        session_state.race_control.passing_actor_limits[(uint32)player] = 16;
        session_state.race_control.passing_spawn_delays[(uint32)player] = 4;
    }
    session_state.race_control.passing_forward_distance = 180;
    session_state.race_control.passing_reverse_distance = 145;
    session_state.race_control.passing_probability[0] = (uint16)100;
    session_state.race_control.passing_probability[1] = (uint16)75;
    session_state.race_control.passing_probability[2] = (uint16)50;
    if (actor_pool_state[2].allocation.reservation)
        for (actor_idx = 0; actor_idx < 4; ++actor_idx)
        {
            MODEL_BINDING *binding = &ambient_actor_states[actor_idx].model;
            saved_transforms = binding->transforms;
            ambient_actor_clear(&ambient_actor_states[actor_idx]);
            model_binding_clear(binding);
            binding->transforms = saved_transforms;
        }
    actor_pool_state[2].active_count = 0;
    actor_pool_state[2].first_free = 0;
    actor_pool_state[2].last_idx = 0xFFFFFFFF;
    actor_spawn_rules.ambient_limit = 4;
    actor_pool_state[4].allocation.arena = arena_forward_actors;
    actor_pool_state[4].active_count = 0;
    actor_pool_state[4].first_free = 0;
    actor_pool_state[4].last_idx = 0xFFFFFFFF;
    actor_pool_state[5].allocation.arena = arena_reverse_actors;
    actor_pool_state[5].active_count = 0;
    actor_pool_state[5].first_free = 0;
    actor_pool_state[5].last_idx = 0xFFFFFFFF;
    arena_actor_reset_intersections();
    compact_actor_reset_intersections();
    compact_actor_reset_all();
    actor_pool_state[6].active_count = 0;
    actor_pool_state[6].first_free = 0;
    actor_pool_state[6].last_idx = 0xFFFFFFFF;
    actor_arena.free_bytes = 8344;
    actor_pool_state[0].first_free = 0;
    actor_pool_state[0].active_count = 0;
    actor_pool_state[1].active_count = 0;
    actor_pool_state[0].last_idx = 0xFFFFFFFF;
    actor_arena.first_transform = 0;
    actor_pool_state[1].last_idx = 0xFFFFFFFF;
    actor_pool_state[0].capacity = 0;
    actor_pool_state[0].allocation_count = 0;
    actor_pool_state[1].capacity = 0;
    actor_pool_state[1].allocation_count = 0;
    actor_pool_lifecycle.pools_ready = (uint8)0;
}

void actor_pools_init(void)
{
    ITEM_INVENTORY saved_inventory = {0};
    uint32 rider_idx;
    SESSION_STATE *session;
    uint32 reset_inventory;
    FUNCTION_MARKER(0x80068AA4, "RASHCDI.BIN");
    if (actor_pool_lifecycle.pools_ready)
        return;
    session = cur_session;
    reset_inventory = 0;
    if (!(session->race_mode & 32) && (uint32)session->race_mode != 1 && (uint32)session->race_mode != 8 || game_options.flags & 8)
        reset_inventory = 1;
    else if (!session->difficulty && session->reload_flags & 1)
        reset_inventory = 1;
    for (rider_idx = 0; rider_idx < 20; ++rider_idx)
    {
        if (!reset_inventory)
            saved_inventory = rider_states[rider_idx].inventory;
        rider_states[rider_idx] = (RIDER_STATE){0};
        if (!reset_inventory)
            rider_states[rider_idx].inventory = saved_inventory;
        if (rider_idx == 1)
        {
            reset_inventory = cur_session->race_mode == 34 ? (cur_session->reload_flags & 1) != 0 : 1;
        }
        else if (rider_idx == 17)
            reset_inventory = 1;
    }
    reset_pools();
    actor_pool_lifecycle.pools_ready = (uint8)1;
    actor_pools[0].active_count = &actor_pool_state[0].active_count;
    actor_pools[1].active_count = &actor_pool_state[1].active_count;
    actor_pools[3].active_count = &actor_pool_state[3].active_count;
    actor_pools[0].last_idx = &actor_pool_state[0].last_idx;
    actor_pools[1].last_idx = &actor_pool_state[1].last_idx;
    actor_pools[2].last_idx = &actor_pool_state[2].last_idx;
    actor_pools[4].last_idx = &actor_pool_state[4].last_idx;
    actor_pools[2].active_count = &actor_pool_state[2].active_count;
    actor_pools[4].active_count = &actor_pool_state[4].active_count;
    actor_pools[5].active_count = &actor_pool_state[5].active_count;
    actor_pools[6].active_count = &actor_pool_state[6].active_count;
    actor_pools[3].last_idx = &actor_pool_state[3].last_idx;
    actor_pools[5].last_idx = &actor_pool_state[5].last_idx;
    actor_pools[6].last_idx = &actor_pool_state[6].last_idx;
    memset(collision_player_barriers, 0, sizeof(collision_player_barriers));
}

static uint32 allocate_model_buffers(void)
{
    uint32 index;
    MODEL_TRANSFORM_RANGE buffer;
    FUNCTION_MARKER(0x80069394, "RASHCDI.BIN");
    if (actor_pool_state[2].allocation.reservation)
        for (index = 0; index < 4; ++index)
        {
            MODEL_BINDING *binding = &ambient_actor_states[index].model;
            buffer = model_transform_buffer_create(17);
            binding->transforms = buffer;
            if (buffer.records)
            {
                binding->geometry = NULL;
                binding->catalogue = NULL;
                ambient_actor_states[index].animation_instance = NULL;
            }
        }

    for (index = 0; index < 16; ++index)
    {
        MODEL_BINDING *binding = &passing_actor_states[index].model;
        buffer = model_transform_buffer_create(1);
        binding->transforms = buffer;
        if (buffer.records)
        {
            binding->geometry = NULL;
            binding->catalogue = NULL;
        }
    }

    actor_arena.free_bytes = 8344;
    actor_arena.first_transform = 0;
    for (index = 0; index < 18; ++index)
    {
        MODEL_TRANSFORM_RANGE shared = model_transform_shared_range(index);
        model_transform_set_piece(&shared, 0, 0);
    }

    return 8344;
}

static uint32 refresh_police_counts(void)
{
    uint32 attached;
    uint32 total_count;
    FUNCTION_MARKER(0x80068684, "RASHCDI.BIN");
    total_count = rider_count_kind(2, &attached);
    police_riders.total_count = total_count;
    police_riders.active_count = attached;
    return total_count;
}

uint32 actor_pools_prepare_models(const uint8 placement_bytes[280])
{
    uint32 models_ready;
    FUNCTION_MARKER(0x800689D0, "RASHCDI.BIN");
    models_ready = actor_pool_lifecycle.models_ready;
    if (!models_ready)
    {
        if (session_state.race_control.extra_actors_enabled)
            ambient_actions_init();
        allocate_model_buffers();
        refresh_police_counts();
        traffic_load_placement(placement_bytes);
        models_ready = 1;
        actor_pool_lifecycle.models_ready = (uint8)models_ready;
    }
    return models_ready;
}

uint32 rider_pool_load(const uint8 *placement_bytes, sint32 bytes)
{
    RIDER_PLACEMENT placements[18];
    RIDER_PLACEMENT fallback = {0};
    RIDER_SETUP_TABLE resources = {0};
    const uint8 *input;
    uint32 mask = 0;
    SESSION_STATE *state;
    uint32 players;
    uint32 groups;
    uint32 mode;
    uint32 capacity;
    HEAP_BLOCK *buffer;
    RIDER_ACTOR *actor;
    RIDER_LIST_NODE *head;
    RIDER_LIST_NODE *node;
    uint32 geometry_kind;
    uint32 model_idx;
    sint32 requested = 0;
    sint32 special = 0;
    sint32 removed;
    sint32 limit;
    sint32 index;
    sint32 source_index;
    sint32 target_index;
    sint32 search;
    FUNCTION_MARKER(0x80067B00, "RASHCDI.BIN");
    uint32 riders_ready = actor_pool_lifecycle.riders_ready;
    if (riders_ready)
        return riders_ready;
    rider_actor_roots.secondary = 0;
    rider_actor_roots.players[1] = 0;
    rider_actor_roots.primary = 0;
    session_state.race_control.initial_progress = 0;
    session_state.race_control.outcome_flags = 0;
    rider_actor_roots.players[0] = 0;
    session_state.race_control.transition_ticks = 0;
    memset(rider_actor_ids, 31, sizeof(rider_actor_ids));
    memset(rider_state_indices, 31, sizeof(rider_state_indices));
    players = cur_session->player_count;
    XASSERT(!(!players || players > 2));

    groups = players == 1 ? 4 : 5;
    buffer = heap_alloc(448 * groups, 0);
    rider_physics.reservation_addr = buffer;
    XASSERT(buffer);

    rider_lists_reset();
    rider_physics_load_level(rider_physics.specs);
    rider_physics.group_flags = (1 << (groups - players & 31)) - 1;
    rider_setup_load(&resources);
    input = placement_bytes;
    rider_physics.group_flags |= groups << 24;
    if (bytes)
    {
        XASSERT(!(!input || bytes < 4));

        memcpy(&requested, input, sizeof(requested));
        input += 4;
    }
    if (requested >= 19)
        requested = 18;
    state = cur_session;
    mode = state->race_mode;
    if (mode & 4)
    {
        if (!state->opponent_flags)
            requested = mode & 8 ? 2 : players;
        else if (state->opponent_flags == 2)
            requested = mode & 8 ? 4 : 3;
    }
    XASSERT(!(requested < 0 || requested > 18 || requested && (!input || bytes < 4 + 12 * requested)));

    capacity = mode & 8 ? players << 1 : players;
    if ((sint32)capacity < requested)
        capacity = requested;
    if (mode & 8)
    {
        limit = 12 + (players == 1 ? (mode == 44 ? 3 : 2) : 0);
        if (requested < limit)
            capacity += players;
        if (capacity >= limit + players)
            capacity = limit + players;
    }
    actor_pool_state[0].capacity = (uint8)capacity;
    actor_pool_state[1].capacity = (uint8)capacity;
    buffer = heap_alloc(1096 * capacity, 0);
    actor_pool_state[0].allocation.reservation = buffer;
    buffer = heap_alloc(628 * capacity, 0);
    actor_pool_state[1].allocation.reservation = buffer;
    XASSERT(!(!actor_pool_state[0].allocation.reservation || !buffer));

    XASSERT(capacity <= RIDER_ACTOR_LIMIT);

    for (model_idx = 0; model_idx < capacity; ++model_idx)
    {
        model_binding_clear(&rider_actors[model_idx].motion.model);
    }
    {
        uint32 list_idx;
        for (list_idx = 0; list_idx < RIDER_ACTOR_LIMIT; ++list_idx)
        {
            memset(&rider_actors[list_idx].list_node, 0, sizeof(rider_actors[list_idx].list_node));
        }
    }
    rider_actor_reset_auxiliary();
    rider_motion_reset_all();
    rider_actor_reset_physics();
    rider_body_reset_all();
    memset(race_audio_spatial.voice_tick_hi, 0, sizeof(race_audio_spatial.voice_tick_hi));
    for (model_idx = 0; model_idx < capacity; ++model_idx)
    {
        model_binding_clear(&rider_body_states[model_idx].model);
    }
    memset(placements, 255, sizeof(placements));
    for (index = 0; index < requested; ++index)
    {
        const RIDER_POOL_FILE_ENTRY *entry = (const RIDER_POOL_FILE_ENTRY *)input;
        placements[index].rider_choice = entry->selection;
        input += 4;
        placements[index].lateral_offset = entry->lateral_offset;
        input += 4;
        placements[index].progress_offset = entry->progress_offset;
        input += 4;
        special += (sint32)placements[index].rider_choice >= 17;
    }
#if USE_NET
    if (players == 2 && online_course_players() == 1)
    {
        /* Reserve two human slots and keep the police at the end of the grid */
        placements[1].progress_offset = placements[0].progress_offset;
        placements[1].lateral_offset = placements[0].lateral_offset + (placements[0].lateral_offset > 0 ? -144180 : 144180);
        sint32 regular = requested - special;
        if (regular > 14)
        {
            memmove(placements + 14, placements + regular, special * sizeof(*placements));
            requested = 14 + special;
            regular = 14;
        }
        for (index = 2; index < regular; ++index)
            placements[index].rider_choice = index - 1;
    }
#endif
    state = cur_session;
    mode = state->race_mode;
    if (mode == 17)
    {
        if (((sint32)state->rider[1]) >= 18)
        {
            sint32 lateral_offset = placements[0].lateral_offset;
            placements[0].lateral_offset = placements[1].lateral_offset;
            placements[1].lateral_offset = lateral_offset;
            sint32 progress_offset = placements[0].progress_offset;
            placements[0].progress_offset = placements[1].progress_offset;
            placements[1].progress_offset = progress_offset;
        }
    }
    else if (mode & 4 && state->opponent_flags == 2)
    {
        placements[1].rider_choice = 17;
        placements[2].rider_choice = 18;
    }
    else if (mode & 8)
    {
        removed = requested - special - 10 - (players == 1 ? (mode == 44 ? 3 : 2) : 0);
        if (removed > 0)
        {
            requested -= removed;
            index = players;
            actor_pool_state[0].first_free = players;
            source_index = index + removed;
            while (index < requested)
            {
                if ((sint32)actor_pool_state[0].first_free >= 10 + (players == 1 ? (mode == 44 ? 3 : 2) : 0))
                    break;
                if ((sint32)placements[index].rider_choice < 17)
                {
                    search = source_index;
                    while (search < 18 && (sint32)placements[search].rider_choice >= 17)
                    {
                        ++search;
                    }
                    XASSERT(!(search >= 18));

                    placements[index].lateral_offset = placements[search].lateral_offset;
                    placements[index].progress_offset = placements[search].progress_offset;
                    actor_pool_state[0].first_free += 1;
                }
                ++index;
                ++source_index;
            }
            target_index = index;
            source_index = index + 1;
            while (source_index < requested + removed)
            {
                if ((sint32)placements[source_index].rider_choice >= 17)
                {
                    placements[target_index] = placements[source_index];
                    ++target_index;
                }
                ++source_index;
            }
        }
    }
    actor_pool_state[0].first_free = 0;
    for (index = 0; index < requested; ++index)
    {
        uint32 rider_choice = placements[index].rider_choice;
        placements[index].reverse_heading = 0;
        actor = rider_actor_create(&placements[index], &resources, rider_choice, &mask, (uint32)((index == 0) | ((players == 2 && index == 1) ? 8 : 0)));
        XASSERT(actor);

        if (actor->motion.descriptor.state.tag < cur_session->player_count || (actor->descriptor->kind_flags & 15) != 2)
            actor_pool_state[0].first_free += 1;
        head = &rider_lists.heads[(sint16)actor->motion.spatial.participation_flags.word ? 1 : 0];
        node = &actor->list_node;
        head->prev->next = node;
        node->prev = head->prev;
        head->prev = node;
        node->next = head;
    }
    for (index = 0; index < (sint32)actor_pool_state[0].active_count; ++index)
    {
        XASSERT(index < actor_pool_state[0].capacity && index < RIDER_ACTOR_LIMIT);

        actor = &rider_actors[index];
        uint32 race_rank = rider_compute_race_rank(actor, 0);
        actor->descriptor->rank = (uint8)race_rank;
        rider_prepare_relations(actor);
    }
    if (!actor_pool_state[0].active_count)
    {
        for (index = 0; (uint32)index < cur_session->player_count; ++index)
        {
            fallback.lateral_offset = (uint32)index << 17;
            actor = rider_actor_create(&fallback, NULL, index, &mask, index ? 8 : 1);
            XASSERT(actor);

            node = &actor->list_node;
            head = &rider_lists.heads[1];
            head->prev->next = node;
            node->prev = head->prev;
            head->prev = node;
            node->next = head;
            actor->descriptor->rank = (uint8)(index + 1);
        }
        actor_pool_state[0].first_free = cur_session->player_count;
    }
    actor = rider_actor_roots.primary;
    XASSERT(actor);

    geometry_kind = actor->motion.descriptor.state.geometry_kind;
    if (geometry_kind - 6 < 3 || geometry_kind - 15 < 3)
    {
        rider_actor_spawn_paired(actor, &resources, (cur_session->player_count == 1 ? 1 : (geometry_kind < 9 ? 9 : 17)), actor_pool_state[0].active_count);
    }
    actor = rider_actor_roots.secondary;
    if (actor)
    {
        geometry_kind = actor->motion.descriptor.state.geometry_kind;
        if (geometry_kind - 6 < 3 || geometry_kind - 15 < 3)
            rider_actor_spawn_paired(actor, &resources, geometry_kind < 9 ? 8 : 16, actor_pool_state[0].active_count + 1);
    }
    actor_pool_lifecycle.riders_ready = (uint8)1;
    uint32 initial_progress = rider_actor_roots.primary->motion.spatial.race_progress >> 12;
    session_state.race_control.initial_progress = initial_progress;
    return initial_progress;
}

static uint32 release_model_buffers(void)
{
    uint32 model_idx;
    ANIMATION_INSTANCE *animation;
    uint32 i;
    FUNCTION_MARKER(0x800694B0, "RASHCDI.BIN");
    if (actor_pool_state[2].allocation.reservation)
    {
        for (i = 0; i < 4; ++i)
        {
            AMBIENT_ACTOR_STATE *ambient = &ambient_actor_states[i];
            if (ambient->model.transforms.records)
            {
                model_release_transforms(&ambient->model);
            }
            animation = ambient->animation_instance;
            if (animation)
            {
                animation->flags = 0;
                animation_pool.active_count -= 1;
            }
            ambient->animation_instance = NULL;
        }

        ambient_actor_reset_all();
        for (model_idx = 0; model_idx < AMBIENT_ACTOR_LIMIT; ++model_idx)
        {
            model_binding_clear(&ambient_actor_states[model_idx].model);
        }
    }
    for (i = 0; i < 16; ++i)
    {
        MODEL_BINDING *binding = &passing_actor_states[i].model;
        if (binding->transforms.records)
        {
            model_release_transforms(binding);
        }
    }

    for (model_idx = 0; model_idx < PASSING_ACTOR_LIMIT; ++model_idx)
    {
        model_binding_clear(&passing_actor_states[model_idx].model);
    }
    passing_actor_reset_all();
    actor_arena.free_bytes = 8344;
    actor_arena.first_transform = 0;
    for (i = 0; i < 18; ++i)
    {
        MODEL_TRANSFORM_RANGE shared = model_transform_shared_range(i);
        model_transform_set_piece(&shared, 0, 0);
    }

    return 8344;
}

static void finish_model_release(void)
{
    FUNCTION_MARKER(0x8006860C, "RASHCDI.BIN");
}

static void release_models(void)
{
    FUNCTION_MARKER(0x80068A50, "RASHCDI.BIN");
    if (actor_pool_lifecycle.models_ready)
    {
        release_model_buffers();
        if (session_state.race_control.extra_actors_enabled)
            finish_model_release();
        actor_pool_lifecycle.models_ready = (uint8)0;
    }
}

static uint32 rider_pool_release(void)
{
    RIDER_ACTOR *player;
    RIDER_ACTOR *linked;
    RIDER_ACTOR *actor;
    RIDER_BODY_STATE *component;
    ANIMATION_INSTANCE *animation;
    uint32 i;
    uint32 index;
    sint32 remaining;
    sint32 capacity_bonus;
    FUNCTION_MARKER(0x800677EC, "RASHCDI.BIN");
    if (!actor_pool_lifecycle.riders_ready)
        return 0;
    if (cur_session->race_mode & 32 && ((sint8)cur_session->mode) != 5)
    {
        XASSERT(rider_actor_roots.primary != NULL);
        XASSERT(rider_actor_roots.primary);

        capacity_bonus = (sint8)rider_actor_roots.primary->pose.boost_count;
        if (player_profiles[0].capacity_bonus < capacity_bonus)
            capacity_bonus = player_profiles[0].capacity_bonus;
        player_profiles[0].capacity_bonus = ((uint8)capacity_bonus);
    }
    for (i = 0; i < 2; ++i)
    {
        player = i ? rider_actor_roots.secondary : rider_actor_roots.primary;
        if (!player)
        {
            XASSERT(i);

            continue;
        }
        linked = player->motion.paired_rider;
        if (linked && player->list_node.next)
        {
            component = linked->motion.body;
            XASSERT(component != NULL);
            XASSERT(component);

            model_release_transforms(&component->model);
            player = i ? rider_actor_roots.secondary : rider_actor_roots.primary;
            XASSERT(player != NULL);
            XASSERT(player);

            linked = player->motion.paired_rider;
            XASSERT(linked != NULL);
            XASSERT(linked);

            component = linked->motion.body;
            XASSERT(component != NULL);
            XASSERT(component);

            component->model.transforms = (MODEL_TRANSFORM_RANGE){0};
            animation = player->motion.paired_rider->motion.body->animation_instance;
            if (animation)
            {
                animation->flags = 0;
                animation_pool.active_count -= 1;
            }
        }
    }

    remaining = (*actor_pools[0].last_idx);
    index = 0;
    while (remaining >= 0)
    {
        XASSERT(index < actor_pool_state[0].capacity && index < RIDER_ACTOR_LIMIT);

        actor = &rider_actors[index];
        model_release_transforms(&actor->motion.model);
        component = actor->motion.body;
        actor->motion.model.transforms = (MODEL_TRANSFORM_RANGE){0};
        XASSERT(component != NULL);
        XASSERT(component);

        model_release_transforms(&component->model);
        component = actor->motion.body;
        XASSERT(component != NULL);
        XASSERT(component);

        component->model.transforms = (MODEL_TRANSFORM_RANGE){0};
        animation = actor->motion.animation_instance;
        if (animation)
        {
            animation->flags = 0;
            animation_pool.active_count -= 1;
        }
        animation = actor->motion.body->animation_instance;
        if (animation)
        {
            animation->flags = 0;
            animation_pool.active_count -= 1;
        }
        --remaining;
        ++index;
    }

    for (i = 0; i < 8; ++i)
    {
        model_release_transforms(&attachment_model_bindings[i]);
    }

    for (i = 0; i < CAMERA_COUNT; ++i)
    {
        camera_track_rider(&cameras[i], NULL);
        cameras[i].director.target = (CAMERA_DIRECTOR_TARGET){0};
    }

    mission_placements.leader = NULL;
    heap_release(actor_pool_state[1].allocation.reservation);
    heap_release(actor_pool_state[0].allocation.reservation);
    heap_release(rider_physics.reservation_addr);
    actor_pool_state[0].capacity = 0;
    actor_pool_state[0].allocation_count = 0;
    actor_pool_state[1].capacity = 0;
    actor_pool_state[1].allocation_count = 0;
    actor_pool_state[0].active_count = 0;
    actor_pool_state[0].first_free = 0;
    rider_physics.group_flags = 0;
    actor_attachment_pool.used_mask = 0;
    actor_pool_lifecycle.riders_ready = (uint8)0;
    rider_actor_roots.secondary = 0;
    rider_actor_roots.players[1] = 0;
    rider_actor_roots.primary = 0;
    rider_actor_roots.players[0] = 0;
    return 0x80060000;
}

static uint32 release_secondary(void)
{
    HEAP_BLOCK *reservation;
    uint32 player_idx, group_idx, model_idx;
    ACTOR_PROXIMITY_PLAYER *proximity;
    FUNCTION_MARKER(0x80069238, "RASHCDI.BIN");
    reservation = actor_pool_state[6].allocation.reservation;
    compact_actor_reset_intersections();
    if (reservation)
    {
        compact_actor_reset_all();
        heap_release(actor_pool_state[6].allocation.reservation);
        actor_pool_state[6].allocation.reservation = NULL;
    }
    for (player_idx = 0; (sint32)player_idx < ((sint32)cur_session->player_count); ++player_idx)
    {
        proximity = &proximity_players[player_idx];
        reservation = proximity->reservation_addr;
        proximity->slot_count = actor_pool_state[6].capacity;
        if (reservation)
        {
            heap_release(reservation);
            proximity->reservation_addr = 0;
            proximity->slot_count = 0;
        }
        for (group_idx = 0; group_idx < ACTOR_PROXIMITY_GROUPS; ++group_idx)
        {
            proximity->groups[group_idx].count = 0;
            proximity->groups[group_idx].head = NULL;
        }
    }
    if (actor_pool_state[2].allocation.reservation)
    {
        ambient_actor_reset_all();
        for (model_idx = 0; model_idx < AMBIENT_ACTOR_LIMIT; ++model_idx)
        {
            model_binding_clear(&ambient_actor_states[model_idx].model);
        }
        uint32 release_status = heap_release(actor_pool_state[2].allocation.reservation);
        actor_pool_state[2].allocation.reservation = NULL;
        return release_status;
    }
    return 0x800D0000;
}

uint32 actor_pools_release(void)
{
    FUNCTION_MARKER(0x80069AC8, "RASHCDI.BIN");
    mission_placements_release();
    release_models();
    rider_pool_release();
    reset_pools();
    return release_secondary();
}

uint32 actor_pool_release(ACTOR_DESCRIPTOR *descriptor, uint32 kind)
{
    FUNCTION_MARKER(0x8008C000, "RASHCDG.BIN");
    XASSERT(descriptor != NULL);
    XASSERT(descriptor);

    uint32 index = descriptor->state.tag & 31;
    uint32 increment = 0, last, account;
    if (kind < 2 || kind > 6)
        return 0x80060000;
    switch (kind)
    {
        case 2:
        {
            uint32 ambient_slot = descriptor->state.tag & 31;
            XASSERT(actor_pool_state[2].allocation.reservation && ambient_slot < AMBIENT_ACTOR_LIMIT);

            ambient_stop_attachment(&ambient_actor_states[ambient_slot]);
            break;
        }
        case 3:
            if (!descriptor->state.geometry_kind)
            {
                uint32 passing_slot = descriptor->state.tag & 31;
                XASSERT(passing_slot < PASSING_ACTOR_LIMIT);

                MODEL_BINDING *model = &passing_actor_states[passing_slot].model;
                if (model->flags & 0x08000000)
                {
                    effect_clear_chain(model);
                    effect_reset_sprite_flags(model);
                }
            }
            break;
        case 4:
            increment = 596;
            break;
        case 5:
            increment = 452;
            break;
    }
    uint32 active_count = actor_pool_state[kind].active_count;
    if ((sint32)active_count > 0)
        actor_pool_state[kind].active_count = active_count - 1;
    if (actor_pool_state[kind].last_idx == index)
    {
        uint16 tail_tag;
        do
        {
            last = actor_pool_state[kind].last_idx;
            account = actor_arena.free_bytes + increment;
            --last;
            actor_pool_state[kind].last_idx = last;
            actor_arena.free_bytes = account;
            if ((sint32)last < 0)
                break;
            switch (kind)
            {
                case 2:
                    XASSERT(actor_pool_state[2].allocation.reservation && last < AMBIENT_ACTOR_LIMIT);

                    tail_tag = ambient_actor_states[last].descriptor.state.tag;
                    break;
                case 3:
                    XASSERT(last < PASSING_ACTOR_LIMIT);

                    tail_tag = passing_actor_states[last].descriptor.state.tag;
                    break;
                case 4:
                    XASSERT(actor_pool_state[4].allocation.arena && last < ARENA_FORWARD_ACTOR_COUNT);

                    tail_tag = arena_forward_actors[last].descriptor.state.tag;
                    break;
                case 5:
                    XASSERT(actor_pool_state[5].allocation.arena && last < ARENA_REVERSE_ACTOR_COUNT);

                    tail_tag = arena_reverse_actors[last].descriptor.state.tag;
                    break;
                default:
                    XASSERT(actor_pool_state[6].allocation.reservation && last < actor_pool_state[6].capacity && last < COMPACT_ACTOR_LIMIT);

                    tail_tag = compact_actors[last].descriptor.state.tag;
                    break;
            }
        } while (!tail_tag);
    }
    uint32 first_free_changed = (sint32)index < (sint32)actor_pool_state[kind].first_free;
    if (first_free_changed)
        actor_pool_state[kind].first_free = index;
    if (kind == 4 || kind == 5)
    {
        MODEL_TRANSFORM_RANGE transforms;
        if (kind == 4)
        {
            XASSERT(actor_pool_state[4].allocation.arena && index < ARENA_FORWARD_ACTOR_COUNT);

            transforms = arena_forward_actors[index].model.transforms;
        }
        else
        {
            XASSERT(actor_pool_state[5].allocation.arena && index < ARENA_REVERSE_ACTOR_COUNT);

            transforms = arena_reverse_actors[index].model.transforms;
        }
        model_transform_set_piece(&transforms, 0, 0);
        uint32 transform_idx = model_transform_shared_index(&transforms);
        uint32 transform_offset = 8 * transform_idx;
        if ((sint32)transform_idx < (sint32)actor_arena.first_transform)
            actor_arena.first_transform = transform_idx;
        descriptor->state.tag = 0;
        return transform_offset;
    }
    descriptor->state.tag = 0;
    return first_free_changed;
}

RIDER_ACTOR *rider_actor_claim_slot(sint32 slot)
{
    sint32 selected;
    sint32 count;
    FUNCTION_MARKER(0x80065974, "RASHCDI.BIN");
    if (((sint8)actor_pool_state[0].allocation_count) >= ((sint8)actor_pool_state[0].capacity))
        return 0;
    count = actor_pool_state[0].active_count;
    selected = slot < 0 ? count : slot;
    XASSERT(!(selected < 0 || selected >= ((sint8)actor_pool_state[0].capacity) || !actor_pool_state[0].allocation.reservation));

    XASSERT(selected < RIDER_ACTOR_LIMIT);

    rider_actors[selected].motion.descriptor.state.tag = (uint16)selected;
    rider_actors[selected].list_node.rider = &rider_actors[selected];
    if (slot < count)
    {
        actor_pool_state[0].active_count = (uint32)count + 1;
        actor_pool_state[0].last_idx = selected;
    }
    actor_pool_state[0].allocation_count = (uint8)(actor_pool_state[0].allocation_count + 1);
    return &rider_actors[selected];
}

RIDER_BODY_STATE *rider_body_claim_slot(sint32 slot)
{
    FUNCTION_MARKER(0x80065A04, "RASHCDI.BIN");
    if (((sint8)actor_pool_state[1].allocation_count) >= ((sint8)actor_pool_state[1].capacity))
        return 0;
    if (slot < 0)
        slot = actor_pool_state[1].active_count;
    XASSERT(!(slot < 0 || slot >= ((sint8)actor_pool_state[1].capacity) || !actor_pool_state[1].allocation.reservation));

    XASSERT(slot < RIDER_ACTOR_LIMIT);

    actor_pool_state[1].last_idx = slot;
    rider_body_states[slot].descriptor.state.tag = (uint16)((uint32)slot + 32);
    actor_pool_state[1].active_count += 1;
    actor_pool_state[1].allocation_count = (uint8)(actor_pool_state[1].allocation_count + 1);
    return &rider_body_states[slot];
}

static uint32 proximity_reset(uint32 player)
{
    FUNCTION_MARKER(0x8008DCA0, "RASHCDG.BIN");
    ACTOR_PROXIMITY_PLAYER *queue = &proximity_players[player];
    sint32 count = queue->slot_count;
    sint32 index;
    for (index = 0; index < count; ++index)
    {
        queue->entries[index].next = NULL;
        queue->entries[index].distance = UINT32_MAX;
    }
    for (index = 0; index < ACTOR_PROXIMITY_GROUPS; ++index)
    {
        queue->groups[index].count = 0;
        queue->groups[index].head = NULL;
    }
    return index < ACTOR_PROXIMITY_GROUPS;
}

static void proximity_append(uint32 player, uint32 group, uint32 slot, uint32 distance)
{
    FUNCTION_MARKER(0x8008DE18, "RASHCDG.BIN");
    ACTOR_PROXIMITY_PLAYER *queue = &proximity_players[player];
    ACTOR_PROXIMITY_GROUP *bucket = &queue->groups[group];
    ACTOR_PROXIMITY_ENTRY *tail = bucket->head;
    ACTOR_PROXIMITY_ENTRY *entry = &queue->entries[slot];
    bucket->count += 1;
    if (!tail)
        bucket->head = entry;
    else
    {
        while (tail->next)
        {
            tail = tail->next;
        }
        tail->next = entry;
    }
    entry->distance = distance;
}

static void proximity_classify(uint32 player, const COMPACT_ACTOR *actor, uint32 actor_id)
{
    FUNCTION_MARKER(0x8008DD20, "RASHCDG.BIN");
    XASSERT(player < CAMERA_COUNT);

    const CAMERA *camera = &cameras[player];
    sint32 dx = (sint16)(uint16)((uint32)camera->spatial.position.x >> 16) - (sint16)((uint32)actor->spatial.position.x >> 16);
    sint32 dz = (sint16)(uint16)((uint32)camera->spatial.position.z >> 16) - (sint16)((uint32)actor->spatial.position.z >> 16);
    sint32 major_distance = (dx < 0 ? (0 - ((uint32)dx)) : (uint32)dx);
    sint32 minor_distance = (dz < 0 ? (0 - ((uint32)dz)) : (uint32)dz);
    sint32 distance;
    uint32 group = 0;
    if (major_distance < minor_distance)
    {
        sint32 swap = major_distance;
        major_distance = minor_distance;
        minor_distance = swap;
    }
    distance = major_distance - (major_distance >> 5) - (major_distance >> 7) + ((minor_distance + (minor_distance >> 1)) >> 2) + ((minor_distance + (minor_distance >> 1)) >> 6);
    if (distance >= ((sint32)(uint32)ACTOR_PROXIMITY_DISTANCE_Q16) >> 18)
        group = distance < ((sint32)(uint32)ACTOR_PROXIMITY_DISTANCE_Q16) >> 16 ? 1 : 2;
    proximity_append(player, group, actor_id, distance);
}

void actor_proximity_rebuild(void)
{
    FUNCTION_MARKER(0x8008D89C, "RASHCDG.BIN");
    uint32 players = cur_session->player_count;
    sint32 count = (*actor_pools[6].last_idx);
    uint32 index = 0;
    uint32 player;
    actor_pool_state[6].player_presence_counts[0] = 0;
    actor_pool_state[6].player_presence_counts[1] = 0;
    actor_pool_state[6].player_presence_counts[2] = 0;
    for (player = 0; player < players; ++player)
    {
        proximity_reset(player);
    }
    while (count >= 0)
    {
        XASSERT(index < COMPACT_ACTOR_LIMIT && index < actor_pool_state[6].capacity && actor_pool_state[6].allocation.reservation);

        COMPACT_ACTOR *actor = &compact_actors[index];
        if (actor->descriptor.state.tag)
        {
            uint32 slot = actor->descriptor.state.tag & 31;
            uint8 mask = (uint8)(actor->descriptor.state.attributes >> 8);
            if (mask & 1)
            {
                actor_pool_state[6].player_presence_counts[0] += 1;
                proximity_classify(0, actor, slot);
            }
            if (mask & 2)
            {
                actor_pool_state[6].player_presence_counts[1] += 1;
                proximity_classify(1, actor, slot);
            }
            if (mask == 3)
                actor_pool_state[6].player_presence_counts[2] += 1;
        }
        --count;
        ++index;
    }
}

uint32 compact_actor_can_spawn(uint32 player)
{
    FUNCTION_MARKER(0x8008D9E4, "RASHCDG.BIN");
    if (cur_session->player_count != 2)
        return 1;
    return ((sint32)actor_pool_state[6].player_presence_counts[player]) < 16;
}

static uint32 proximity_pop(uint32 player, uint32 group)
{
    ACTOR_PROXIMITY_GROUP *bucket = &proximity_players[player].groups[group];
    sint32 count = bucket->count;
    uint32 identity = 224;
    FUNCTION_MARKER(0x8008DECC, "RASHCDG.BIN");
    if (count > 0)
    {
        ACTOR_PROXIMITY_ENTRY *entry = bucket->head;
        if (entry)
        {
            bucket->head = entry->next;
            entry->next = NULL;
            entry->distance = 0;
            XASSERT(actor_pool_state[6].allocation.reservation && entry->slot < actor_pool_state[6].capacity && entry->slot < COMPACT_ACTOR_LIMIT);

            identity = compact_actors[entry->slot].descriptor.state.tag;
        }
        bucket->count = count - 1;
    }
    return identity;
}

void actor_proximity_evict(const SCENE_PLACEMENT *identity, uint32 player)
{
    XASSERT(player < CAMERA_COUNT);

    const CAMERA *camera = &cameras[player];
    sint32 dz = (sint16)(uint16)((uint32)camera->spatial.position.z >> 16) - (sint16)(uint16)((uint32)identity->position_le[2] >> 16);
    sint32 dx = (sint16)(uint16)((uint32)camera->spatial.position.x >> 16) - (sint16)(uint16)((uint32)identity->position_le[0] >> 16);
    sint32 major_distance = dz < 0 ? (sint32)(0 - (uint32)dz) : dz;
    sint32 minor_distance = dx < 0 ? (sint32)(0 - (uint32)dx) : dx;
    sint32 distance;
    sint32 group = -1;
    uint32 evicted_actor_id = 224;

    FUNCTION_MARKER(0x8008DA20, "RASHCDG.BIN");
    if (major_distance < minor_distance)
    {
        sint32 swap = major_distance;

        major_distance = minor_distance;
        minor_distance = swap;
    }
    distance = major_distance - (major_distance >> 5) - (major_distance >> 7) + ((minor_distance + (minor_distance >> 1)) >> 2) + ((minor_distance + (minor_distance >> 1)) >> 6);
    if (distance < ((sint32)(uint32)ACTOR_PROXIMITY_DISTANCE_Q16) >> 18)
        group = ((sint32)proximity_players[player].groups[2].count) > 0 ? 2 : 1;
    else if (distance < ((sint32)(uint32)ACTOR_PROXIMITY_DISTANCE_Q16) >> 16)
        group = 2;
    if (group != -1)
        evicted_actor_id = proximity_pop(player, group);
    if ((uint16)(evicted_actor_id - 1) < 223)
    {
        uint32 actor_idx = evicted_actor_id & 31;
        XASSERT(actor_idx < COMPACT_ACTOR_LIMIT && actor_idx < actor_pool_state[6].capacity && actor_pool_state[6].allocation.reservation);

        COMPACT_ACTOR *actor = &compact_actors[actor_idx];
        compact_actor_clear_scene_marker(actor, player);
        actor_pool_release(&actor->descriptor, 6);
        actor_proximity_rebuild();
    }
}

COMPACT_ACTOR *compact_actor_spawn_from_placement(const SCENE_COMPACT_PLACEMENT *record, const RIDER_ACTOR *src_rider)
{
    ROAD_ROUTE route_geometry;
    ROAD_POSITION initial_position;
    const ROAD_BLOCK *road;
    COMPACT_ACTOR *compact = NULL;
    sint32 selected;
    const ROAD_PIECE *basis;
    uint32 flags;
    sint32 index;
    FUNCTION_MARKER(0x8009BB48, "RASHCDG.BIN");
    initial_position.route_key = record->placement.route_key_le;
    initial_position.direction = ((sint16)record->placement.direction_le);
    initial_position.progress = record->placement.progress_le;
    road = road_select_actor_block(NULL, NULL, &initial_position);
    if (!road)
        return 0;
    selected = actor_pool_state[6].first_free;
    if (actor_pool_state[6].allocation.reservation && selected < actor_pool_state[6].capacity)
    {
        XASSERT((uint32)selected < COMPACT_ACTOR_LIMIT && (uint32)selected < actor_pool_state[6].capacity && actor_pool_state[6].allocation.reservation);

        sint32 next = selected + 1;
        while (next < actor_pool_state[6].capacity)
        {
            XASSERT((uint32)next < COMPACT_ACTOR_LIMIT && (uint32)next < actor_pool_state[6].capacity);

            if (!compact_actors[next].descriptor.state.tag)
                break;
            ++next;
        }

        actor_pool_state[6].first_free = next;
        compact = &compact_actors[selected];
        compact->descriptor.state.tag = (uint16)((uint16)(selected + 192));
        actor_pool_state[6].active_count += 1;
        if (((sint32)actor_pool_state[6].last_idx) < selected)
            actor_pool_state[6].last_idx = selected;
    }
    if (!compact)
        return 0;
    compact->spatial.participation_flags.parts.placement_flags = record->placement.participation_flags_le;
    if (!road_route_from_block_position(road, &initial_position, &route_geometry))
        goto cleanup;
    compact->spatial.route = route_geometry;
    basis = compact->spatial.route.state.piece_ref;
    compact->spatial.position.x = record->placement.position_le[0];
    compact->spatial.position.y = record->placement.position_le[1];
    compact->spatial.position.z = record->placement.position_le[2];
    road_piece_coordinates((&compact->spatial.position.values[0]), basis, (uint32 *)&compact->spatial.route.state.lateral, (uint32 *)&compact->spatial.route.state.progress);
    {
        const sint16 route_direction[3] = {0, 0, 0};
        const ROAD_ROUTE route_record = compact->spatial.route;
        ROAD_POSITION updated_position = compact->spatial.road_position;
        road_route_update_position(route_direction, &route_record, &updated_position);
        compact->spatial.road_position = updated_position;
    }
    compact->spatial.road_position.direction = ((sint16)record->placement.direction_le);
    road_sync_intersection(&compact->spatial, &compact->descriptor, 0, src_rider ? &src_rider->motion.spatial.intersection : NULL);
    compact->spatial.race_progress = road_compute_distance(&compact->spatial, &compact->descriptor);
    compact->spatial.position.x = record->placement.position_le[0];
    compact->spatial.position.y = record->placement.position_le[1];
    compact->spatial.position.z = record->placement.position_le[2];
    compact->descriptor.state.geometry_kind = record->placement.selector_le;
    flags = record->placement.orientation_flags_le;
    if (flags & 1)
    {
        compact->spatial.world_basis.values[0] = basis->tangent[0];
        compact->spatial.world_basis.values[1] = basis->tangent[1];
        compact->spatial.world_basis.values[2] = basis->tangent[2];
        compact->spatial.world_basis.values[3] = ((uint16)-basis->side_axis[0]);
        compact->spatial.world_basis.values[4] = ((uint16)-basis->side_axis[1]);
        compact->spatial.world_basis.values[5] = ((uint16)-basis->side_axis[2]);
        compact->spatial.world_basis.values[6] = basis->normal[0];
        compact->spatial.world_basis.values[7] = basis->normal[1];
        compact->spatial.world_basis.values[8] = basis->normal[2];
        if (((sint32)((uint32)compact->spatial.route.state.lateral)) >= 0)
            for (index = 272; index <= 276; index += 2)
            {
                compact->spatial.world_basis.values[(((uint32)index) - 260) / 2] = ((uint16)-compact->spatial.world_basis.values[(((uint32)index) - 260) / 2]);
            }

        else
            for (index = 260; index <= 264; index += 2)
            {
                compact->spatial.world_basis.values[(((uint32)index) - 260) / 2] = ((uint16)-compact->spatial.world_basis.values[(((uint32)index) - 260) / 2]);
            }
    }
    else
    {
        for (index = 260; index <= 276; index += 2)
        {
            compact->spatial.world_basis.values[(((uint32)index) - 260) / 2] = (uint16)0;
        }

        compact->spatial.world_basis.values[0] = (uint16)4096;
        compact->spatial.world_basis.values[4] = (uint16)4096;
        compact->spatial.world_basis.values[8] = (uint16)4096;
    }
    if (compact->descriptor.state.geometry_kind == 1)
    {
        sint32 half_width = record->shape_le[0];
        compact->spatial.collision.half_width = half_width;
        compact->spatial.collision.half_length = half_width;
        compact->spatial.collision.height = record->shape_le[4];
        compact->spatial.geometry.vertices[5].x = record->shape_le[3];
        compact->spatial.geometry.vertices[5].y = record->shape_le[1];
        vector3_combine(&compact->spatial.world_basis.values[0], &compact->spatial.world_basis.values[6], &compact->spatial.geometry.vertices[0].x, (uint32)-half_width, 0 - compact->spatial.collision.half_length);
        compact->spatial.geometry.vertices[2].x = -compact->spatial.geometry.vertices[0].x;
        compact->spatial.geometry.vertices[2].y = -compact->spatial.geometry.vertices[0].y;
        compact->spatial.geometry.vertices[2].z = -compact->spatial.geometry.vertices[0].z;

        vector3_combine(&compact->spatial.world_basis.values[0], &compact->spatial.world_basis.values[6], &compact->spatial.geometry.vertices[1].x, half_width, 0 - compact->spatial.collision.half_length);
        compact->spatial.geometry.vertices[3].x = -compact->spatial.geometry.vertices[1].x;
        compact->spatial.geometry.vertices[3].y = -compact->spatial.geometry.vertices[1].y;
        compact->spatial.geometry.vertices[3].z = -compact->spatial.geometry.vertices[1].z;

        for (index = 0; index < 4; ++index)
        {
            sint32 *vertex = &compact->spatial.geometry.vertices[index].x;
            vertex[0] += (uint32)compact->spatial.position.x;
            vertex[1] += (uint32)compact->spatial.position.y;
            vertex[2] += (uint32)compact->spatial.position.z;
        }
    }
    else
    {
        sint32 half_width = ((sint32)(record->shape_le[3] - record->shape_le[0])) >> 1;
        sint32 half_length = ((sint32)(record->shape_le[5] - record->shape_le[2])) >> 1;
        compact->spatial.collision.half_width = half_width;
        compact->spatial.collision.height = record->shape_le[4] - record->shape_le[1];
        compact->spatial.collision.half_length = half_length;
        if (flags & 2)
        {
            compact->spatial.world_basis.values[6] = record->placement.orientation_le[0];
            compact->spatial.world_basis.values[7] = record->placement.orientation_le[1];
            compact->spatial.world_basis.values[8] = record->placement.orientation_le[2];
            if (flags & 1)
            {
                compact->spatial.world_basis.values[0] = ((uint16)((compact->spatial.world_basis.values[4] * compact->spatial.world_basis.values[8] - compact->spatial.world_basis.values[5] * compact->spatial.world_basis.values[7]) >> 12));
                compact->spatial.world_basis.values[1] = ((uint16)((compact->spatial.world_basis.values[5] * compact->spatial.world_basis.values[6] - compact->spatial.world_basis.values[3] * compact->spatial.world_basis.values[8]) >> 12));
                compact->spatial.world_basis.values[2] = ((uint16)((compact->spatial.world_basis.values[3] * compact->spatial.world_basis.values[7] - compact->spatial.world_basis.values[4] * compact->spatial.world_basis.values[6]) >> 12));
                vector3_normalize(&compact->spatial.world_basis.values[0]);
            }
            else
            {
                compact->spatial.world_basis.values[0] = record->placement.orientation_le[2];
                compact->spatial.world_basis.values[2] = ((uint16)-record->placement.orientation_le[0]);
            }
        }
        vector3_add_scaled(&compact->spatial.position.values[0], &compact->spatial.world_basis.values[3], 0x8000, &compact->spatial.position.values[0]);
        vector3_combine(&compact->spatial.world_basis.values[0], &compact->spatial.world_basis.values[6], &compact->spatial.geometry.vertices[0].x, -half_width, -half_length);
        vector3_combine(&compact->spatial.world_basis.values[0], &compact->spatial.world_basis.values[6], &compact->spatial.geometry.vertices[1].x, half_width, -half_length);
        vector3_combine(&compact->spatial.world_basis.values[0], &compact->spatial.world_basis.values[6], &compact->spatial.geometry.vertices[2].x, half_width, half_length);
        vector3_combine(&compact->spatial.world_basis.values[0], &compact->spatial.world_basis.values[6], &compact->spatial.geometry.vertices[3].x, -half_width, half_length);
        for (index = 0; index < 4; ++index)
        {
            sint32 *vertex = &compact->spatial.geometry.vertices[index].x;
            vertex[0] += (uint32)compact->spatial.position.x;
            vertex[1] += (uint32)compact->spatial.position.y;
            vertex[2] += (uint32)compact->spatial.position.z;
            vector3_add_scaled(vertex, &compact->spatial.world_basis.values[3], 0xFFFF8000 - compact->spatial.collision.height, &compact->spatial.geometry.vertices[4 + index].x);
        }
    }
    {
        uint32 angle = fixed_atan2_angle((uint32)(((sint16)compact->spatial.world_basis.values[6]) << 4), (uint32)(((sint16)compact->spatial.world_basis.values[8]) << 4));
        sint32 volume;
        compact->spatial.collision.heading = angle;
        compact->spatial.collision.heading_cosine = ((sint32)((sint16)rcos(angle & 0xFFF))) << 4;
        compact->spatial.collision.heading_sine = ((sint32)((sint16)rsin(angle & 0xFFF))) << 4;
        volume = 4 * ((sint32)fixed_mul(compact->spatial.collision.height, (sint32)fixed_mul(compact->spatial.collision.half_length, compact->spatial.collision.half_width)));
        if (volume > 258867)
            volume = 258867;
        compact->spatial.mass = ((uint32)volume) << 9;
    }
    compact->descriptor.state.scene_id = 0xFFFFFFFF;
    compact->spatial.participation_flags.parts.active_flags = (uint16)actor_update_road_presence(&compact->spatial, &compact->descriptor);
    if (!compact->spatial.participation_flags.parts.active_flags)
        goto cleanup;
    return compact;
cleanup:
    actor_pool_release(&compact->descriptor, 6);

    return 0;
}

uint32 arena_reverse_spawn_from_placement(const SCENE_PLACEMENT *config, const RIDER_ACTOR *src_rider)
{
    sint32 current = actor_pool_state[5].first_free;
    sint32 maximum = actor_pool_state[5].last_idx;
    ARENA_ACTOR *arena = NULL;
    FUNCTION_MARKER(0x800A2448, "RASHCDG.BIN");
    if (current < maximum || actor_arena.free_bytes >= 452)
    {
        XASSERT((uint32)current < ARENA_REVERSE_ACTOR_COUNT && actor_pool_state[5].allocation.arena);

        sint32 selected = current;
        sint32 next = current + 1;
        sint32 task_index;
        MODEL_TRANSFORM_RANGE shared = model_transform_shared_range(0);
        MODEL_TRANSFORM_RANGE selected_transforms;
        while (next < maximum + 1)
        {
            XASSERT((uint32)next < ARENA_REVERSE_ACTOR_COUNT);

            if (!arena_reverse_actors[next].descriptor.state.tag)
                break;
            ++next;
        }

        actor_pool_state[5].first_free = next;
        arena = &arena_reverse_actors[selected];
        arena->descriptor.state.tag = (uint16)(selected + 160);
        task_index = ((sint32)actor_arena.first_transform) + 1;
        while (task_index < 18)
        {
            if (!model_transform_piece(&shared, task_index))
                break;
            ++task_index;
        }

        selected_transforms = model_transform_shared_range(actor_arena.first_transform);
        actor_arena.first_transform = task_index;
        arena->model.transforms = selected_transforms;
        actor_pool_state[5].active_count += 1;
        if (maximum < selected)
        {
            actor_pool_state[5].last_idx = selected;
            actor_arena.free_bytes -= 452;
        }
    }
    if (!arena || !arena_actor_init_from_placement(config, arena, 5, src_rider))
        return 0;
    {
        ACTOR_SPATIAL *spatial = &arena->spatial;
        sint32 base_area = (sint32)fixed_mul(spatial->collision.half_length, spatial->collision.half_width);
        sint32 mass = ((uint32)fixed_mul(spatial->collision.height, base_area)) << 10;
        if (mass > 0x1000000)
            mass = 0x1000000;
        spatial->mass = mass;
    }
    return 1;
}

static void release_model_slot(MODEL_TRANSFORM_RANGE model_transforms)
{
    sint32 index;
    model_transform_set_piece(&model_transforms, 0, NULL);
    index = model_transform_shared_index(&model_transforms);
    if (index < (sint32)actor_arena.first_transform)
        actor_arena.first_transform = index;
}

static void release_forward_arena(uint32 identity)
{
    sint32 maximum = actor_pool_state[4].last_idx;
    XASSERT(maximum < ARENA_FORWARD_ACTOR_COUNT);

    for (sint32 i = 0; i <= maximum; ++i)
    {
        ARENA_ACTOR *row = &arena_forward_actors[i];
        uint32 tag = row->descriptor.state.tag;
        if (!tag || row->descriptor.state.scene_id != identity)
            continue;
        row->spatial.participation_flags.word &= 0xFFFF0000;
        uint32 index = tag & 31;
        if ((sint32)actor_pool_state[4].active_count > 0)
            actor_pool_state[4].active_count -= 1;
        if (actor_pool_state[4].last_idx == index)
        {
            sint32 next;
            do
            {
                next = (sint32)actor_pool_state[4].last_idx - 1;
                actor_pool_state[4].last_idx = next;
                actor_arena.free_bytes += 596;
                XASSERT(next < ARENA_FORWARD_ACTOR_COUNT);

            } while (next >= 0 && !arena_forward_actors[next].descriptor.state.tag);
        }
        if (index < actor_pool_state[4].first_free)
            actor_pool_state[4].first_free = index;
        release_model_slot(row->model.transforms);
        row->descriptor.state.tag = 0;
    }
}

static void release_reverse_arena(uint32 identity)
{
    sint32 maximum = actor_pool_state[5].last_idx;
    XASSERT(maximum < ARENA_REVERSE_ACTOR_COUNT);

    for (sint32 i = 0; i <= maximum; ++i)
    {
        ARENA_ACTOR *row = &arena_reverse_actors[i];
        uint32 tag = row->descriptor.state.tag;
        if (!tag || row->descriptor.state.scene_id != identity)
            continue;
        row->spatial.participation_flags.word &= 0xFFFF0000;
        uint32 index = tag & 31;
        if ((sint32)actor_pool_state[5].active_count > 0)
            actor_pool_state[5].active_count -= 1;
        if (actor_pool_state[5].last_idx == index)
        {
            sint32 next;
            do
            {
                next = (sint32)actor_pool_state[5].last_idx - 1;
                actor_pool_state[5].last_idx = next;
                actor_arena.free_bytes += 452;
                XASSERT(next < ARENA_REVERSE_ACTOR_COUNT);

            } while (next >= 0 && !arena_reverse_actors[next].descriptor.state.tag);
        }
        if (index < actor_pool_state[5].first_free)
            actor_pool_state[5].first_free = index;
        release_model_slot(row->model.transforms);
        row->descriptor.state.tag = 0;
    }
}

void scene_release_actors(uint32 scene_id, uint32 player_idx)
{
    SESSION_STATE *state = cur_session;
    SCENE_RESOURCE *shared_scene = 0;
    uint32 slot;
    uint32 rider_index;
    sint32 remaining;
    FUNCTION_MARKER(0x8008C45C, "RASHCDG.BIN");
    if (state->race_mode & 0x10)
    {
        shared_scene = scene_resource_find_other_player(scene_id, player_idx);
        collision_clear_player_barrier(scene_id, player_idx);
    }
    if (!shared_scene)
    {
        remaining = (*actor_pools[0].last_idx);
        rider_index = 0;
        while (remaining >= 0)
        {
            XASSERT(actor_pool_state[0].allocation.reservation && rider_index < actor_pool_state[0].capacity && rider_index < RIDER_ACTOR_LIMIT);

            RIDER_ACTOR *rider = &rider_actors[rider_index];
            if (rider->motion.descriptor.state.tag >= state->player_count && rider->motion.descriptor.state.scene_id == scene_id && ((uint16)rider->motion.spatial.participation_flags.word))
                rider_refresh_participation(rider, 1);
            --remaining;
            ++rider_index;
        }

        remaining = (*actor_pools[0].last_idx);
        rider_index = 0;
        while (remaining >= 0)
        {
            XASSERT(actor_pool_state[0].allocation.reservation && rider_index < actor_pool_state[0].capacity && rider_index < RIDER_ACTOR_LIMIT);

            RIDER_ACTOR *rider = &rider_actors[rider_index];
            RIDER_BODY_STATE *body;
            if ((uint32)rider->motion.descriptor.state.tag >> 5 != 1 || ((uint32)rider->motion.descriptor.state.tag & 31) >= state->player_count)
            {
                body = rider->motion.body;
                rider_body_require(body);
                if (body->mode - 3 < 2 && body->descriptor.state.scene_id == scene_id && ((uint16)body->spatial.participation_flags.word))
                    rider_body_refresh_participation(body, 1);
            }
            body = rider->motion.body;
            rider_body_require(body);
            if (body->action_flags & 0x10)
            {
                RIDER_ACTOR *paired = rider->motion.paired_rider;
                XASSERT(paired);

                RIDER_BODY_STATE *paired_body = paired->motion.body;
                rider_body_require(paired_body);
                if (paired_body->mode - 3 < 2 && paired_body->descriptor.state.scene_id == scene_id && ((uint16)paired_body->spatial.participation_flags.word))
                    rider_body_refresh_participation(paired_body, 1);
            }
            --remaining;
            ++rider_index;
        }

        remaining = actor_pool_state[3].last_idx;
        slot = 0;
        while (remaining >= 0)
        {
            XASSERT((slot < PASSING_ACTOR_LIMIT));

            PASSING_ACTOR_STATE *passing = &passing_actor_states[slot];
            if (passing->descriptor.state.tag && passing->descriptor.state.scene_id == scene_id)
            {
                uint32 index = passing->descriptor.state.tag & 31;
                if (!passing->descriptor.state.geometry_kind && passing->model.flags >> 27 & 1)
                {
                    effect_clear_chain(&passing->model);
                    effect_reset_sprite_flags(&passing->model);
                }
                passing->spatial.participation_flags.word &= 0xFFFF0000;
                if (((sint32)actor_pool_state[3].active_count) > 0)
                    actor_pool_state[3].active_count -= 1;
                if (actor_pool_state[3].last_idx == index)
                {
                    sint32 next;
                    do
                    {
                        next = ((sint32)actor_pool_state[3].last_idx) - 1;
                        actor_pool_state[3].last_idx = next;
                        XASSERT(next < PASSING_ACTOR_LIMIT);

                    } while (next >= 0 && !passing_actor_states[next].descriptor.state.tag);
                }
                if (index < actor_pool_state[3].first_free)
                    actor_pool_state[3].first_free = index;
            }
            --remaining;
            ++slot;
        }

        if (actor_pool_state[2].allocation.reservation)
        {
            remaining = actor_pool_state[2].last_idx;
            slot = 0;
            while (remaining >= 0)
            {
                XASSERT((slot < AMBIENT_ACTOR_LIMIT));

                AMBIENT_ACTOR_STATE *ambient = &ambient_actor_states[slot];
                if (ambient->descriptor.state.tag && ambient->descriptor.state.scene_id == scene_id)
                {
                    uint32 index = ambient->descriptor.state.tag & 31;
                    ambient->spatial.participation_flags.word &= 0xFFFF0000;
                    ambient_stop_attachment(ambient);
                    if (((sint32)actor_pool_state[2].active_count) > 0)
                        actor_pool_state[2].active_count -= 1;
                    if (actor_pool_state[2].last_idx == index)
                    {
                        sint32 next;
                        do
                        {
                            next = ((sint32)actor_pool_state[2].last_idx) - 1;
                            actor_pool_state[2].last_idx = next;
                            XASSERT(next < AMBIENT_ACTOR_LIMIT);

                        } while (next >= 0 && !ambient_actor_states[next].descriptor.state.tag);
                    }
                    if (index < actor_pool_state[2].first_free)
                        actor_pool_state[2].first_free = index;
                    ambient->descriptor.state.tag = 0;
                }
                --remaining;
                ++slot;
            }
        }
        release_forward_arena(scene_id);
        release_reverse_arena(scene_id);
    }
    if (actor_pool_state[6].allocation.reservation)
    {
        remaining = actor_pool_state[6].last_idx;
        slot = 0;
        while (remaining >= 0)
        {
            XASSERT((slot < COMPACT_ACTOR_LIMIT && slot < actor_pool_state[6].capacity));

            COMPACT_ACTOR *compact_owner = &compact_actors[slot];
            if (compact_owner->descriptor.state.tag && compact_owner->descriptor.state.scene_id == scene_id)
            {
                uint32 mask = (uint8)(compact_owner->descriptor.state.attributes >> 8);
                uint32 bit = 1u << (player_idx & 31);
                if (mask & bit)
                {
                    if (mask == (bit & 0xFF))
                    {
                        uint32 index = compact_owner->descriptor.state.tag & 31;
                        if (shared_scene)
                            scene_resource_set_object_marker(shared_scene, 6, (uint8)compact_owner->descriptor.state.attributes, 0);
                        compact_owner->spatial.participation_flags.word &= 0xFFFF0000;
                        if (((sint32)actor_pool_state[6].active_count) > 0)
                            actor_pool_state[6].active_count -= 1;
                        if (actor_pool_state[6].last_idx == index)
                        {
                            sint32 next;
                            do
                            {
                                next = ((sint32)actor_pool_state[6].last_idx) - 1;
                                actor_pool_state[6].last_idx = next;
                                if (next >= 0)
                                {
                                    XASSERT((uint32)next < COMPACT_ACTOR_LIMIT && (uint32)next < actor_pool_state[6].capacity);
                                }
                            } while (next >= 0 && !compact_actors[next].descriptor.state.tag);
                        }
                        if (index < actor_pool_state[6].first_free)
                            actor_pool_state[6].first_free = index;
                        compact_owner->descriptor.state.tag = 0;
                    }
                    else
                        compact_owner->descriptor.state.attributes = (uint16)(compact_owner->descriptor.state.attributes & 0x00FFu | ((uint16)((uint8)(mask & 1u << ((player_idx ^ 1) & 31)))) << 8);
                }
            }
            --remaining;
            ++slot;
        }
    }
}

uint32 actor_pool_can_spawn(uint32 index)
{
    FUNCTION_MARKER(0x8008CDF4, "RASHCDG.BIN");
    switch (index)
    {
        case 0:
            return ((sint8)actor_pool_state[0].allocation_count) < ((sint8)actor_pool_state[0].capacity);
        case 2:
            return actor_pool_state[2].allocation.reservation && ((sint32)actor_pool_state[2].first_free) < 4 && ((sint32)actor_pool_state[2].active_count) < ((sint32)actor_spawn_rules.ambient_limit) && ((sint32)geometry_selection.maps[4].loaded_count) > 0;
        case 3:
            return ((sint32)actor_pool_state[3].first_free) < 16 && ((sint32)geometry_selection.maps[3].loaded_count) > 0;
        case 4:
            return (((sint32)actor_pool_state[4].first_free) < ((sint32)actor_pool_state[4].last_idx) || actor_arena.free_bytes >= 596) && ((sint32)geometry_selection.maps[6].loaded_count) > 0;
        case 5:
            return (((sint32)actor_pool_state[5].first_free) < ((sint32)actor_pool_state[5].last_idx) || actor_arena.free_bytes >= 452) && ((sint32)geometry_selection.maps[6].loaded_count) > 0;
        case 6:
            return actor_pool_state[6].allocation.reservation && ((sint32)actor_pool_state[6].first_free) < actor_pool_state[6].capacity;
        default:
            return 0;
    }
}

COMPACT_ACTOR compact_actors[COMPACT_ACTOR_LIMIT];

void compact_actor_reset_all(void)
{
    for (uint32 i = 0; i < COMPACT_ACTOR_LIMIT; ++i)
    {
        compact_actors[i] = (COMPACT_ACTOR){0};
    }
}

void compact_actor_reset_intersections(void)
{
    for (uint32 i = 0; i < COMPACT_ACTOR_LIMIT; ++i)
    {
        compact_actors[i].spatial.intersection = (ROAD_INTERSECTION_REFERENCE){0};
    }
}

void actor_spatial_clear_layout_intersections(void)
{
    compact_actor_reset_intersections();
    arena_actor_reset_intersections();
    for (uint32 i = 0; i < RIDER_ACTOR_LIMIT; ++i)
    {
        rider_actors[i].motion.spatial.intersection.record = NULL;
        rider_body_states[i].spatial.intersection.record = NULL;
    }
    for (uint32 i = 0; i < CAMERA_COUNT; ++i)
    {
        cameras[i].spatial.intersection.record = NULL;
    }
    for (uint32 i = 0; i < AMBIENT_ACTOR_LIMIT; ++i)
    {
        ambient_actor_states[i].spatial.intersection.record = NULL;
    }
    for (uint32 i = 0; i < PASSING_ACTOR_LIMIT; ++i)
    {
        passing_actor_states[i].spatial.intersection.record = NULL;
    }
}

uint32 actor_translate_vectors(sint32 position[3], VEC3 *vertices, const uint16 *actor_tag, RIDER_ACTOR *rider, const sint32 delta[3])
{
    sint32 coord, delta_component;
    uint32 actor_kind, vertex_idx, axis;
    int move_linked = 0;
    RIDER_ACTOR *linked_actor = NULL;
    RIDER_MOTION *motion = rider ? &rider->motion : NULL;

    position[0] += (uint32)delta[0];
    coord = position[1];
    delta_component = delta[1];
    actor_kind = *actor_tag >> 5;
    position[1] = (uint32)coord + delta_component;
    position[2] += (uint32)delta[2];
    if (!actor_kind)
    {
        XASSERT(motion != NULL);
        XASSERT(motion);
    }
    if (!actor_kind && motion->paired_rider)
        move_linked = rider->list_node.next != NULL;
    if (move_linked)
    {
        for (axis = 0; axis < 3; ++axis)
        {
            linked_actor = motion->paired_rider;
            delta_component = delta[axis];
            coord = linked_actor->motion.spatial.position.values[axis];
            linked_actor->motion.spatial.position.values[axis] = (uint32)coord + delta_component;
        }
    }
    for (vertex_idx = 0; vertex_idx < 8; ++vertex_idx)
    {
        for (axis = 0; axis < 3; ++axis)
        {
            coord = vertices[vertex_idx].values[axis];
            delta_component = delta[axis];
            vertices[vertex_idx].values[axis] = (uint32)coord + delta_component;
        }
        if (move_linked)
        {
            for (axis = 0; axis < 3; ++axis)
            {
                linked_actor = motion->paired_rider;
                delta_component = delta[axis];
                coord = linked_actor->motion.spatial.geometry.vertices[vertex_idx].values[axis];
                linked_actor->motion.spatial.geometry.vertices[vertex_idx].values[axis] = (uint32)coord + delta_component;
            }
        }
    }
    if (rider)
        rider->motion.ahead_piece = NULL;
    if (move_linked)
        linked_actor->motion.ahead_piece = NULL;
    return actor_kind;
}

static void invalidate_road_borrows(ACTOR_SPATIAL *spatial)
{
    spatial->surface_contact.state.first_surface_ref = NULL;
    spatial->surface_contact.state.first_interval_ref = NULL;
    spatial->surface_contact.state.next_surface_ref = NULL;
    spatial->surface_contact.state.next_interval_ref = NULL;
    spatial->route.state.block_ref = NULL;
    spatial->route.state.route_ref = NULL;
    spatial->route.state.segment_ref = NULL;
    spatial->route.state.piece_ref = NULL;
    spatial->road_selection.state.side_ref = NULL;
}

void actor_spatial_invalidate_road_cache(void)
{
    uint32 i;
    for (i = 0; i < CAMERA_COUNT; ++i)
    {
        invalidate_road_borrows(&cameras[i].spatial);
        cameras[i].contact.surface_ref = NULL;
    }
    for (i = 0; i < RIDER_ACTOR_LIMIT; ++i)
    {
        invalidate_road_borrows(&rider_actors[i].motion.spatial);
        rider_actors[i].motion.ahead_piece = NULL;
        invalidate_road_borrows(&rider_body_states[i].spatial);
        if (rider_actors[i].pose.ground_ref.kind == RIDER_SUPPORT_ZONE || rider_actors[i].pose.ground_ref.kind == RIDER_SUPPORT_PIECE)
            rider_actors[i].pose.ground_ref = (RIDER_SUPPORT){0};
        if (rider_actors[i].pose.contact_ref.kind == RIDER_SUPPORT_ZONE || rider_actors[i].pose.contact_ref.kind == RIDER_SUPPORT_PIECE)
            rider_actors[i].pose.contact_ref = (RIDER_SUPPORT){0};
    }
    for (i = 0; i < AMBIENT_ACTOR_LIMIT; ++i)
    {
        invalidate_road_borrows(&ambient_actor_states[i].spatial);
    }
    for (i = 0; i < PASSING_ACTOR_LIMIT; ++i)
    {
        invalidate_road_borrows(&passing_actor_states[i].spatial);
    }
    for (i = 0; i < ARENA_FORWARD_ACTOR_COUNT; ++i)
    {
        invalidate_road_borrows(&arena_forward_actors[i].spatial);
    }
    for (i = 0; i < ARENA_REVERSE_ACTOR_COUNT; ++i)
    {
        invalidate_road_borrows(&arena_reverse_actors[i].spatial);
    }
    for (i = 0; i < COMPACT_ACTOR_LIMIT; ++i)
    {
        invalidate_road_borrows(&compact_actors[i].spatial);
    }
    for (i = 0; i < COLLISION_CONTACT_COUNT; ++i)
    {
        collision_state.contacts[i].zone = NULL;
    }
}

uint32 actor_update_surface_origin(ACTOR_SPATIAL *spatial, const uint32 view_distance[2])
{
    FUNCTION_MARKER(0x800A3A84, "RASHCDG.BIN");
    VEC3 point;
    sint32 displacement[3];
    const sint32 *point_source = NULL;
    const sint16 *normal_source = NULL;
    sint16 normal[3];
    sint32 status;
    uint32 axis;
    uint32 normal_offset = 0;
    int use_contact_normal;
    XASSERT(spatial != NULL);
    XASSERT(spatial);

    if (spatial->surface_contact.state.flags & 1)
    {
        status = scene_query_surface_contact(spatial, view_distance, NULL, point.values, normal, spatial->collision.surface_result);
        spatial->collision.surface_result = status;
        point_source = point.values;
        normal_source = normal;
    }
    else
    {
        status = 0;
        spatial->collision.material = spatial->surface_contact.state.first_surface_ref ? spatial->surface_contact.state.band.material : 1;
        spatial->collision.surface_result = 0;
    }
    if (status == 0)
    {
        const ROAD_PIECE *piece = spatial->route.state.piece_ref;
        XASSERT(piece != NULL);
        XASSERT(piece);

        point_source = piece->origin.values;
        normal_source = piece->side_axis;
    }
    if (status < 0)
    {
        if (!spatial->speed)
        {
            spatial->speed = 117188;
            vector3_scale_short(117188, spatial->direction.values, spatial->movement.values);
        }
        use_contact_normal = 0;
    }
    else
        use_contact_normal = normal_source[1] < -614;
    if (use_contact_normal)
    {
        for (axis = 0; axis < 3; ++axis)
        {
            uint32 normal_component = (uint16)normal_source[axis];
            spatial->collision.basis.values[3 + axis] = (uint16)(0 - normal_component);
        }
    }
    else
        point_source = spatial->collision.origin.values;
    for (axis = 0; axis < 3; ++axis)
    {
        displacement[axis] = (sint64)point_source[axis] - spatial->position.values[axis];
    }
    for (axis = 0; axis < 3; ++axis)
    {
        normal_offset += (uint32)((uint64)((sint64)displacement[axis] * (sint32)((uint32)spatial->collision.basis.values[3 + axis] << 4)) >> 16);
    }
    return vector3_add_scaled(spatial->position.values, spatial->collision.basis.values + 3, normal_offset, spatial->collision.origin.values);
}

void actor_rebuild_collision_basis(ACTOR_SPATIAL *spatial)
{
    unsigned axis;
    FUNCTION_MARKER(0x8007EA64, "RASHCDG.BIN");
    XASSERT(spatial);

    for (axis = 0; axis < 3; ++axis)
    {
        xport_gte_write_control(2 * axis, spatial->collision.basis.values[3 + axis]);
    }

    for (axis = 0; axis < 3; ++axis)
    {
        xport_gte_write_data(9 + axis, spatial->world_basis.values[6 + axis]);
    }

    xport_gte_execute(0x178000C);
    for (axis = 0; axis < 3; ++axis)
    {
        spatial->collision.basis.values[axis] = ((uint16)xport_gte_read_data(9 + axis));
    }

    if (vector3_normalize(spatial->collision.basis.values))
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
        for (axis = 0; axis < 3; ++axis)
        {
            spatial->collision.basis.values[6 + axis] = ((uint16)xport_gte_read_data(9 + axis));
        }
    }
    else
    {
        for (axis = 0; axis < 3; ++axis)
        {
            xport_gte_write_control(2 * axis, spatial->world_basis.values[axis]);
        }

        for (axis = 0; axis < 3; ++axis)
        {
            xport_gte_write_data(9 + axis, spatial->collision.basis.values[3 + axis]);
        }

        xport_gte_execute(0x178000C);
        for (axis = 0; axis < 3; ++axis)
        {
            spatial->collision.basis.values[6 + axis] = ((uint16)xport_gte_read_data(9 + axis));
        }

        if (!vector3_normalize((spatial->collision.basis.values + 6)))
            actor_reset_spatial_basis(spatial);
        for (axis = 0; axis < 3; ++axis)
        {
            xport_gte_write_control(2 * axis, spatial->collision.basis.values[3 + axis]);
        }

        for (axis = 0; axis < 3; ++axis)
        {
            xport_gte_write_data(9 + axis, spatial->collision.basis.values[6 + axis]);
        }

        xport_gte_execute(0x178000C);
        for (axis = 0; axis < 3; ++axis)
        {
            spatial->collision.basis.values[axis] = ((uint16)xport_gte_read_data(9 + axis));
        }
    }
    return;
}

uint32 actor_route_is_blocked(const ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor);

uint32 actor_route_is_blocked(const ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor)
{
    FUNCTION_MARKER(0x80095410, "RASHCDG.BIN");
    XASSERT(spatial && descriptor);

    ROAD_INTERSECTION_REFERENCE intersection = spatial->intersection;
    uint32 route = spatial->road_position.route_key;
    if (road_intersection_present(intersection) && !(road_intersection_members(intersection) >> (descriptor->state.tag & 31) & 1u))
        return 1;
    if (route >> 16 == 1)
        return !road_intersection_present(road_intersection_find_connected(intersection, route & 0xFFFF));
    return road_intersection_find_link(intersection, route & 0xFFFF, NULL) == 0;
}

uint32 actor_translate_bounds(MODEL_BINDING *binding, CAMERA *camera, const sint32 delta[3], uint32 mark_dirty)
{
    uint32 actor_kind;
    FUNCTION_MARKER(0x800A8DF0, "RASHCDG.BIN");
    XASSERT((binding != NULL) != (camera != NULL));

    ACTOR_SPATIAL *spatial = camera ? &camera->spatial : model_owner_spatial(binding);
    ACTOR_DESCRIPTOR *descriptor = camera ? &camera->descriptor : model_owner_descriptor(binding);
    RIDER_ACTOR *rider = binding && binding->owner.kind == MODEL_OWNER_RIDER ? binding->owner.actor.rider : NULL;
    XASSERT(spatial && descriptor);

    actor_kind = actor_translate_vectors(spatial->position.values, spatial->geometry.vertices, &descriptor->state.tag, rider, delta);
    if (!mark_dirty)
        return 1;
    if (!actor_kind)
    {
        XASSERT(rider);

        uint32 mode_flags = rider->motion.mode_flags | 0x01800000;
        rider->motion.mode_flags = mode_flags;
        return mode_flags;
    }
    if (actor_kind == 1)
    {
        XASSERT(binding && binding->owner.kind == MODEL_OWNER_BODY);

        RIDER_BODY_STATE *body = binding->owner.actor.body;
        uint32 body_flags = body->flags | 2;
        body->flags = body_flags;
        return body_flags;
    }
    if (actor_kind == 2)
    {
        XASSERT(binding && binding->owner.kind == MODEL_OWNER_AMBIENT);

        AMBIENT_ACTOR_STATE *ambient = binding->owner.actor.ambient;
        uint32 contact_flags = ambient->contact_flags | 2;
        ambient->contact_flags = contact_flags;
        return contact_flags;
    }
    if (actor_kind == 4)
    {
        if (camera)
        {
            camera->basis.contact.flags |= 0x100;
            return camera->basis.contact.flags | (uint32)camera->basis.contact.up_x << 16;
        }
        else
        {
            XASSERT(binding->owner.kind == MODEL_OWNER_ARENA);

            ARENA_CONTACT_MOTION *motion = NULL;
            for (uint32 index = 0; index < ARENA_FORWARD_ACTOR_COUNT; ++index)
            {
                if (binding->owner.actor.arena == &arena_forward_actors[index])
                {
                    motion = &arena_forward_actors[index].contact_motion;
                    break;
                }
            }
            XASSERT(motion);

            uint32 contact_flags = motion->flags | 0x100;
            motion->flags = contact_flags;
            return contact_flags;
        }
    }
    return 4;
}

uint32 actor_apply_banked_position(ACTOR_SPATIAL *spatial, sint32 angle)
{
    uint32 radius;
    uint32 amplitude;
    sint32 angle_idx;
    sint32 scale;
    uint32 position_component = 0;
    unsigned axis;

    FUNCTION_MARKER(0x8007ED64, "RASHCDG.BIN");
    radius = spatial->collision.half_length;
    if (angle > 0)
        radius = 0 - radius;
    amplitude = 3 * radius;
    if ((sint32)amplitude < 0)
        amplitude += 3;
    amplitude = (sint32)amplitude >> 2;
    angle_idx = angle & 4095;
    scale = (uint32)fixed_mul(amplitude, (sint16)rsin(angle_idx) * 16);
    for (axis = 0; axis < 3; ++axis)
    {
        position_component = (uint32)(((sint64)(spatial->world_basis.values[3 + axis] * 16) * scale) >> 16) + spatial->collision.origin.values[axis];
        spatial->position.values[axis] = position_component;
    }
    scale = (uint32)fixed_mul(amplitude, 65536 - (sint16)rcos(angle_idx) * 16);
    for (axis = 0; axis < 3; ++axis)
    {
        position_component = (uint32)(((sint64)(spatial->collision.basis.values[6 + axis] * 16) * scale) >> 16) + spatial->position.values[axis];
        spatial->position.values[axis] = position_component;
    }
    return position_component;
}

uint32 actor_init_collision_bounds(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, const MODEL_BINDING *model, uint32 index)
{
    uint32 model_extents[3];
    uint32 actor_kind;
    FUNCTION_MARKER(0x80012FC8, "SLUS_010.53");
    uint32 dimensions_status = model_get_dimensions(model, index, model_extents);
    XASSERT(dimensions_status == 0);
    XASSERT(!(dimensions_status));

    XASSERT(spatial && descriptor);

    actor_kind = descriptor->state.tag >> 5;
    if (actor_kind - 1 < 2)
    {
        spatial->collision.height = model_extents[0] << 1;
        spatial->collision.half_length = model_extents[1];
        spatial->collision.half_width = model_extents[2];
        return model_extents[2];
    }
    spatial->collision.half_width = model_extents[0];
    spatial->collision.height = model_extents[1] << 1;
    spatial->collision.half_length = model_extents[2];
    if (!actor_kind)
    {
        sint32 height = spatial->collision.height;
        if (descriptor->state.geometry_kind >= 18)
        {
            height = (sint32)(height * 11u) / 16;
            spatial->collision.height = height;
            return height;
        }
        else
        {
            height = ((sint32)((2 * (uint32)(descriptor->state.geometry_kind < 9 || cur_session->difficulty == 2) + 9) * height)) / 8;
        }
        spatial->collision.height = height;
        uint32 player_height = height - 4096;
        if (descriptor->state.tag < cur_session->player_count)
            spatial->collision.height = player_height;
        return player_height;
    }
    return actor_kind;
}

uint32 actor_update_bounds(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, RIDER_MOTION *rider_motion)
{
    XASSERT(spatial && descriptor);

    FUNCTION_MARKER(0x8008BA18, "RASHCDG.BIN");
    uint32 tag = descriptor->state.tag;
    uint32 height = spatial->collision.height;
    uint32 half_width = spatial->collision.half_width;
    uint32 half_length;
    uint32 height_numerator;
    VEC3 width_offset;
    VEC3 vertical_offset;
    VEC3 length_offset;
    VEC3 corner_offsets[8];
    uint32 corner_idx;
    uint32 axis;
    uint32 shift_all = 0;
    uint32 shift_top = 0;
    if (!(tag >> 5) && descriptor->state.geometry_kind < 18)
    {
        XASSERT(rider_motion && rider_motion->body);

        if (rider_motion->body->mode >= 2)
        {
            height_numerator = 5 * height;
            height = (sint32)(height_numerator + ((((sint32)height_numerator) < 0) ? 7 : 0)) >> 3;
        }
    }
    half_length = spatial->collision.half_length;
    vector3_scale_short(half_width, spatial->world_basis.values, width_offset.values);
    vector3_scale_short(height, (&spatial->world_basis.values[3]), vertical_offset.values);
    vector3_scale_short(half_length, (&spatial->world_basis.values[6]), length_offset.values);
    corner_offsets[0].x = -width_offset.x - length_offset.x;
    corner_offsets[1].x = width_offset.x - length_offset.x;
    corner_offsets[2].x = width_offset.x + length_offset.x;
    corner_offsets[3].x = length_offset.x - width_offset.x;
    corner_offsets[4].x = -width_offset.x - vertical_offset.x - length_offset.x;
    corner_offsets[5].x = width_offset.x - vertical_offset.x - length_offset.x;
    corner_offsets[6].x = width_offset.x - vertical_offset.x + length_offset.x;
    corner_offsets[7].x = -width_offset.x - vertical_offset.x + length_offset.x;
    corner_offsets[0].y = -width_offset.y - length_offset.y;
    corner_offsets[1].y = width_offset.y - length_offset.y;
    corner_offsets[2].y = width_offset.y + length_offset.y;
    corner_offsets[3].y = length_offset.y - width_offset.y;
    corner_offsets[4].y = -width_offset.y - vertical_offset.y - length_offset.y;
    corner_offsets[5].y = width_offset.y - vertical_offset.y - length_offset.y;
    corner_offsets[6].y = width_offset.y - vertical_offset.y + length_offset.y;
    corner_offsets[7].y = -width_offset.y - vertical_offset.y + length_offset.y;
    corner_offsets[0].z = -width_offset.z - length_offset.z;
    corner_offsets[1].z = width_offset.z - length_offset.z;
    corner_offsets[2].z = width_offset.z + length_offset.z;
    corner_offsets[3].z = length_offset.z - width_offset.z;
    corner_offsets[4].z = -width_offset.z - vertical_offset.z - length_offset.z;
    corner_offsets[5].z = width_offset.z - vertical_offset.z - length_offset.z;
    corner_offsets[6].z = width_offset.z - vertical_offset.z + length_offset.z;
    corner_offsets[7].z = -width_offset.z - vertical_offset.z + length_offset.z;

    tag = descriptor->state.tag;
    if (tag >> 5 == 3)
    {
        shift_top = 1;
        vector3_scale_short(0x2000, (&spatial->world_basis.values[3]), vertical_offset.values);
    }
    else if (tag >> 5 == 4 && (tag & 31) >= 30)
    {
        shift_all = 1;
        vector3_scale(0x8000, vertical_offset.values, vertical_offset.values);
    }
    for (corner_idx = 0; corner_idx < 8; ++corner_idx)
    {
        if (shift_all || shift_top && corner_idx < 4)
            for (axis = 0; axis < 3; ++axis)
            {
                corner_offsets[corner_idx].values[axis] += (uint32)vertical_offset.values[axis];
            }

        for (axis = 0; axis < 3; ++axis)
        {
            spatial->geometry.vertices[corner_idx].values[axis] = corner_offsets[corner_idx].values[axis] + spatial->position.values[axis];
        }
    }

    if (rider_motion)
        rider_motion->ahead_piece = NULL;
    return 0;
}

uint32 actor_update_action_bounds(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, uint32 *action_selection)
{
    XASSERT(spatial && descriptor && action_selection);

    FUNCTION_MARKER(0x8008BD2C, "RASHCDG.BIN");
    VEC3 bounds_center;
    VEC3 width_offset;
    VEC3 height_offset;
    VEC3 length_offset;
    VEC3 corner_offsets[8];
    static const sint8 width_sign[8] = {-1, 1, 1, -1, -1, 1, 1, -1};
    static const sint8 height_sign[8] = {1, 1, 1, 1, -1, -1, -1, -1};
    static const sint8 length_sign[8] = {-1, -1, 1, 1, -1, -1, 1, 1};
    uint32 corner;
    uint32 component;
    sint32 height_extent;
    if (((sint8)((*action_selection) >> 24)) != 1)
        return actor_update_bounds(spatial, descriptor, NULL);
    bounds_center.x = spatial->position.x + spatial->geometry.action.center_offset.x;
    bounds_center.y = spatial->position.y + spatial->geometry.action.center_offset.y;
    bounds_center.z = spatial->position.z + spatial->geometry.action.center_offset.z;

    height_extent = spatial->collision.height;
    uint32 action = (uint16)*action_selection;
    int has_action_class = descriptor->state.tag >> 5 != 2 || action < AMBIENT_ANIMATION_FIRST;
    if (!has_action_class)
    {
        XASSERT(action - AMBIENT_ANIMATION_FIRST < AMBIENT_ANIMATION_COUNT);
    }
    if (has_action_class && animation_action_kind(action) == 5)
        height_extent /= 3;
    else
        height_extent /= 2;
    vector3_scale_short(spatial->collision.half_width, spatial->geometry.action.basis.width_axis.values, width_offset.values);
    vector3_scale_short(height_extent, spatial->geometry.action.basis.height_axis.values, height_offset.values);
    vector3_scale_short(spatial->collision.half_length, spatial->geometry.action.basis.length_axis.values, length_offset.values);
    for (corner = 0; corner < 8; ++corner)
    {
        for (component = 0; component < 3; ++component)
        {
            corner_offsets[corner].values[component] = ((width_sign[corner] * width_offset.values[component]) + (height_sign[corner] * height_offset.values[component])) + (length_sign[corner] * length_offset.values[component]);
        }
    }

    for (corner = 0; corner < 8; ++corner)
    {
        for (component = 0; component < 3; ++component)
        {
            spatial->geometry.vertices[corner].values[component] = bounds_center.values[component] + corner_offsets[corner].values[component];
        }
    }

    *action_selection = (*action_selection) & ~0xff000000 | ((uint32)((uint8)2)) << 24;
    return 2;
}

uint32 actor_refresh_scene_block(ACTOR_DESCRIPTOR *descriptor, ACTOR_SPATIAL *spatial, const MODEL_BINDING *model)
{
    uint32 model_radius_bits;

    FUNCTION_MARKER(0x8008B99C, "RASHCDG.BIN");
    XASSERT(descriptor);

    uint32 actor_id = descriptor->state.tag, cache_radius = 0, scene_id;
    if (actor_id >> 5 != 6 && (actor_id >> 5 != 4 || (actor_id & 31) < 30))
    {
        XASSERT(model);

        uint32 radius_shift = geometry_model_header(geometry_model_require(model->geometry)).flags >> 12;
        cache_radius = (model_radius_bits = model->radius, ((!radius_shift) ? model_radius_bits : (model_radius_bits >> radius_shift | ((model_radius_bits & 0x80000000) ? (0xFFFFFFFF << (32 - radius_shift)) : 0))));
    }
    XASSERT(spatial);

    scene_id = road_select_cache_block(&spatial->road_position, (sint32)(cache_radius << 16) >> 16);
    descriptor->state.scene_id = scene_id;
    return scene_id;
}

void compact_actor_clear_scene_marker(COMPACT_ACTOR *actor, uint32 player)
{
    FUNCTION_MARKER(0x8009F3D0, "RASHCDG.BIN");
    if (actor)
    {
        SCENE_RESOURCE *resource = scene_resource_find_loaded(actor->descriptor.state.scene_id, player);
        if (resource && resource->loaded_id == actor->descriptor.state.scene_id)
        {
            SCENE_PLACEMENT *placement = scene_placement_at(&resource->objects.groups[3], (uint8)actor->descriptor.state.attributes);
            placement->marker_le = 0;
        }
    }
}

void compact_update_road_presence(void)
{
    FUNCTION_MARKER(0x8009AB60, "RASHCDG.BIN");
    sint32 count = (*actor_pools[6].last_idx);
    uint32 index = 0;
    uint32 players = cur_session->player_count;
    while (count-- >= 0)
    {
        XASSERT(index < COMPACT_ACTOR_LIMIT && index < actor_pool_state[6].capacity && actor_pool_state[6].allocation.reservation);

        COMPACT_ACTOR *actor = &compact_actors[index];
        if (actor->descriptor.state.tag)
        {
            uint32 active = actor_update_road_presence(&actor->spatial, &actor->descriptor);
            uint32 player;
            actor->spatial.participation_flags.word = actor->spatial.participation_flags.word & 0xFFFF0000 | (uint16)active;
            if (active << 16)
            {
                for (player = 0; player < players; ++player)
                {
                    compact_update_player_presence(actor->descriptor.state.tag, player);
                }
            }
            else
            {
                for (player = 0; player < players; ++player)
                {
                    compact_actor_clear_scene_marker(actor, player);
                }
                actor_pool_release(&actor->descriptor, 6);
            }
        }
        ++index;
    }
    actor_proximity_rebuild();
}

uint32 actor_update_camera_visibility(ACTOR_SPATIAL *spatial, uint32 view_distance[2], sint32 lateral_limit, sint32 distance_limit)
{
    uint16 state;
    uint32 index = 0;
    uint32 any_visible = 0;
    FUNCTION_MARKER(0x800A8C78, "RASHCDG.BIN");
    XASSERT(spatial);

    state = (uint16)spatial->participation_flags.word;
    if (state & 8)
        return state >> 2 & 1;
    XASSERT(view_distance);

    view_distance[1] = 0x7FFFFFFF;
    do
    {
        const CAMERA *camera;
        const sint32 *origin;
        sint32 distance;
        sint32 sign;
        XASSERT(index < CAMERA_COUNT && index < 2u);

        camera = &cameras[index];
        origin = camera->spatial.position.values;
        distance = vector3_dot_offset(spatial->position.values, camera->spatial.world_basis.values + 6, origin);
        if (distance > 0x8000 && distance < distance_limit)
        {
            distance = vector3_dot_offset(spatial->position.values, camera->spatial.world_basis.values, origin);
            sign = distance >> 31;
            if ((sint32)(sign + (uint32)distance ^ sign) < lateral_limit)
                any_visible = 1;
        }
        view_distance[index] = distance >> 10;
        ++index;
    } while (index < cur_session->player_count);
    spatial->participation_flags.word = spatial->participation_flags.word & 0xFFFF0000 | (uint16)(((uint16)spatial->participation_flags.word) | 8u | 4 * any_visible);
    return any_visible;
}

uint32 point_is_near_player(uint32 kind, const sint32 point[3], uint32 group, uint32 extra, uint32 extended)
{
    FUNCTION_MARKER(0x80013110, "SLUS_010.53");
    XASSERT(point && group < CAMERA_COUNT);

    const CAMERA *camera = &cameras[group];
    uint32 x = ((sint16)((uint32)camera->spatial.position.x >> 16)) - ((sint16)((uint32)point[0] >> 16));
    uint32 y = ((sint16)((uint32)camera->spatial.position.z >> 16)) - ((sint16)((uint32)point[2] >> 16));
    uint32 sign;
    uint32 t;
    sint32 distance;
    sint32 limit;
    sign = ((!31) ? x : (x >> ((uint32)31) | ((x & 0x80000000) ? (0xFFFFFFFF << 1) : 0)));
    x = x + sign ^ sign;
    sign = ((!31) ? y : (y >> ((uint32)31) | ((y & 0x80000000) ? (0xFFFFFFFF << 1) : 0)));
    y = y + sign ^ sign;
    if (((sint32)x) < ((sint32)y))
    {
        t = x;
        x = y;
        y = t;
    }
    t = y + ((!1) ? y : (y >> ((uint32)1) | ((y & 0x80000000) ? (0xFFFFFFFF << 31) : 0)));
    distance = x - ((!5) ? x : (x >> ((uint32)5) | ((x & 0x80000000) ? (0xFFFFFFFF << 27) : 0))) - ((!7) ? x : (x >> ((uint32)7) | ((x & 0x80000000) ? (0xFFFFFFFF << 25) : 0))) + ((!2) ? t : (t >> ((uint32)2) | ((t & 0x80000000) ? (0xFFFFFFFF << 30) : 0))) + ((!6) ? t : (t >> ((uint32)6) | ((t & 0x80000000) ? (0xFFFFFFFF << 26) : 0)));
    if (kind == 6)
        limit = (sint32)(ACTOR_PROXIMITY_DISTANCE_Q16 + extra) >> 16;
    else
        limit = kind < 2 ? (extended ? 350 : 300) : (extended ? 230 : 200);
    return distance < limit;
}

uint32 compact_update_player_presence(uint32 id, uint32 group)
{
    FUNCTION_MARKER(0x80013294, "SLUS_010.53");
    uint32 nearby, flags, bit, presence_mask;
    if ((id - 1 & 0xFFFF) >= 223)
        return 0;
    uint32 slot = id & 31;
    XASSERT((uint32)slot < COMPACT_ACTOR_LIMIT && (uint32)slot < actor_pool_state[6].capacity && actor_pool_state[6].allocation.reservation);

    COMPACT_ACTOR *actor = &compact_actors[slot];
    nearby = point_is_near_player(6, actor->spatial.position.values, group, 0, 1);
    flags = (uint8)(actor->descriptor.state.attributes >> 8);
    bit = 1u << (group & 31);
    if (flags & bit)
    {
        if (nearby)
            return 0;
        presence_mask = flags & 1u << ((group ^ 1) & 31);
    }
    else
    {
        if (!nearby)
            return 0;
        presence_mask = flags | bit;
    }
    actor->descriptor.state.attributes = (uint16)(actor->descriptor.state.attributes & 0x00FF | ((uint8)presence_mask) << 8);
    return 1;
}

uint32 actor_reset_spatial_basis(ACTOR_SPATIAL *state)
{
    FUNCTION_MARKER(0x8008CF74, "RASHCDG.BIN");
    XASSERT(state);

    state->world_basis.values[6] = 0;
    state->world_basis.values[7] = 0;
    state->world_basis.values[8] = 4096;
    state->world_basis.values[5] = 0;
    state->world_basis.values[3] = 0;
    state->world_basis.values[2] = 0;
    state->world_basis.values[1] = 0;
    state->world_basis.values[4] = 4096;
    state->world_basis.values[0] = 4096;
    state->collision.basis.values[7] = 0;
    state->collision.basis.values[6] = 0;
    state->collision.basis.values[5] = 0;
    state->collision.basis.values[3] = 0;
    state->collision.basis.values[2] = 0;
    state->collision.basis.values[1] = 0;
    state->collision.basis.values[8] = 4096;
    state->collision.basis.values[4] = 4096;
    state->collision.basis.values[0] = 4096;
    state->direction.z = 4096;
    state->direction.x = state->world_basis.values[6];
    state->direction.y = state->world_basis.values[7];
    return 4096;
}

uint32 actor_snap_to_surface(ACTOR_SPATIAL *spatial, const uint32 view_distance[2], uint32 owner_flags)
{
    XASSERT(spatial);

    VEC3 local_position;
    sint16 local_normal[3];
    const sint32 *position = local_position.values;
    const sint16 *normal = local_normal;
    uint32 inverted = owner_flags >> 30 & 1;
    uint32 use_surface_position = 0;
    sint32 found;
    uint32 dot = 0;
    uint32 i;
    FUNCTION_MARKER(0x8009246C, "RASHCDG.BIN");
    if (spatial->surface_contact.state.flags & 1)
    {
        found = scene_query_surface_contact(spatial, view_distance, NULL, local_position.values, local_normal, spatial->collision.surface_result);
        spatial->collision.surface_result = found;
    }
    else
    {
        found = 0;
        spatial->collision.material = (uint8)(spatial->surface_contact.state.first_surface_ref ? ((uint8)((uint8)spatial->surface_contact.state.band.material)) : 1);
        spatial->collision.surface_result = 0;
    }
    if (found <= 0)
    {
        const ROAD_PIECE *piece = spatial->route.state.piece_ref;
        XASSERT(piece);

        position = piece->origin.values;
        normal = piece->side_axis;
    }
    if (found >= 0)
    {
        if (normal[1] < -614)
        {
            for (i = 0; i < 3; ++i)
            {
                spatial->collision.basis.values[(6 + 2 * i) / 2] = ((uint16)-normal[i]);
            }

            use_surface_position = 1;
        }
    }
    else if (!spatial->speed)
    {
        spatial->speed = 117188;
        vector3_scale_short(117188, spatial->direction.values, spatial->movement.values);
    }
    if (!inverted && !use_surface_position)
    {
        position = local_position.values;
        vector3_add_scaled((&spatial->position.values[0]), (spatial->collision.basis.values + 3), spatial->collision.origin.y, local_position.values);
    }
    for (i = 0; i < 3; ++i)
    {
        dot += (uint32)((((sint64)(position[i] - spatial->position.values[i])) * (spatial->collision.basis.values[(6 + 2 * i) / 2] * 16)) >> 16);
    }

    if (!inverted)
        dot -= spatial->collision.origin.y;
    return vector3_add_scaled((&spatial->position.values[0]), (spatial->collision.basis.values + 3), dot, inverted ? spatial->collision.origin.values : spatial->position.values);
}
