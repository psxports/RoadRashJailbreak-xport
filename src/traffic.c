#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common.h"
#include "model.h"
#include "track_map.h"
#include "traffic.h"
#include "geometry.h"
#include "rider.h"
#include "actors.h"
#include "session.h"
#include "environment.h"
#include "scene_resources.h"
#include "road_route.h"
#include "psx.h"
#include "race_ui.h"
#include "race.h"
#include "font.h"
#include "render.h"
#include "camera.h"
#include "ambient_actors.h"
#include "rider_body.h"

TRAFFIC_STATE traffic_state;

#pragma pack(push, 1)

typedef struct TRAFFIC_FILE_PLACEMENT
{
    TRAFFIC_PREFERENCE preferences[2];
    uint32 profile_count;
    TRAFFIC_PROFILE profiles[3];
} TRAFFIC_FILE_PLACEMENT;

#pragma pack(pop)

typedef char traffic_file_placement_layout[(sizeof(TRAFFIC_FILE_PLACEMENT) == 60 && offsetof(TRAFFIC_FILE_PLACEMENT, profile_count) == 8 && offsetof(TRAFFIC_FILE_PLACEMENT, profiles) == 12) ? 1 : -1];

static uint32 approx_distance(uint32 horizontal, uint32 depth)
{
    uint32 small = horizontal, large = depth, adjusted;
    if (((sint32)depth) < ((sint32)horizontal))
    {
        small = depth;
        large = horizontal;
    }
    adjusted = small + (small & 0x80000000 ? ~(~small >> ((unsigned)1)) : small >> ((unsigned)1));
    return large - (large & 0x80000000 ? ~(~large >> ((unsigned)5)) : large >> ((unsigned)5)) - (large & 0x80000000 ? ~(~large >> ((unsigned)7)) : large >> ((unsigned)7)) + (adjusted & 0x80000000 ? ~(~adjusted >> ((unsigned)2)) : adjusted >> ((unsigned)2)) + (adjusted & 0x80000000 ? ~(~adjusted >> ((unsigned)6)) : adjusted >> ((unsigned)6));
}

uint32 traffic_prepare_models(uint32 player_idx)
{
    uint32 scene_origin_z;
    uint32 scene_origin_x;

    static const uint32 matrix_indices[9] = {0, 3, 6, 1, 4, 7, 2, 5, 8};
    uint32 actor_idx, scene_id, nearest_scene_distance, view_idx;
    TRAFFIC_ACTOR_CONTROL *actor;
    RIDER_ACTOR *player;
    uint32 depth, sign, delta, resource_idx, distance;
    const SCENE_MODEL_HEADER *scene_model;
    uint32 element;
    sint16 *matrix;
    sint32 scene_idx;
    FUNCTION_MARKER(0x800A2138, "RASHCDG.BIN");
    XASSERT(player_idx < 2);

    for (actor_idx = 0; actor_idx < TRAFFIC_ACTOR_LIMIT; ++actor_idx)
    {
        XASSERT(traffic_state.actors_reservation);

        actor = &traffic_state.actor_control[actor_idx];
        if (!actor->id)
            continue;
        if (actor->scene_id == UINT32_MAX)
        {
            scene_id = UINT32_MAX;
            nearest_scene_distance = UINT32_MAX;
            view_idx = player_idx;
            if (((sint32)view_idx) < 2)
                do
                {
                    player = rider_actor_roots.players[view_idx];
                    XASSERT(player || view_idx >= cur_session->player_count);
                    if (player)
                    {
                        delta = actor->pos.z - player->motion.spatial.position.z;
                        sign = (delta & 0x80000000 ? ~(~delta >> ((unsigned)31)) : delta >> ((unsigned)31));
                        depth = sign + (delta & 0x80000000 ? ~(~delta >> ((unsigned)16)) : delta >> ((unsigned)16)) ^ sign;
                        delta = actor->pos.x - player->motion.spatial.position.x;
                        sign = (delta & 0x80000000 ? ~(~delta >> ((unsigned)31)) : delta >> ((unsigned)31));
                        if (approx_distance(sign + (delta & 0x80000000 ? ~(~delta >> ((unsigned)16)) : delta >> ((unsigned)16)) ^ sign, depth) < 120)
                        {
                            scene_id = player->motion.descriptor.state.scene_id;
                            break;
                        }
                    }
                    scene_idx = scene_state.selection.selected_count[view_idx] - 1;
                    while (scene_idx >= 0)
                    {
                        resource_idx = scene_state.selection.indices[view_idx][(uint32)scene_idx];
                        if (resource_idx != UINT32_MAX)
                        {
                            scene_model = scene_state.resources[resource_idx].model;
                            delta = (uint32)((sint16)((uint32)actor->pos.z >> 16)) - (scene_origin_z = scene_model->origin_le[2], (scene_origin_z & 0x80000000 ? ~(~scene_origin_z >> ((unsigned)6)) : scene_origin_z >> ((unsigned)6)));
                            sign = (delta & 0x80000000 ? ~(~delta >> ((unsigned)31)) : delta >> ((unsigned)31));
                            depth = sign + delta ^ sign;
                            delta = (uint32)((sint16)((uint32)actor->pos.x >> 16)) - (scene_origin_x = scene_model->origin_le[0], (scene_origin_x & 0x80000000 ? ~(~scene_origin_x >> ((unsigned)6)) : scene_origin_x >> ((unsigned)6)));
                            sign = (delta & 0x80000000 ? ~(~delta >> ((unsigned)31)) : delta >> ((unsigned)31));
                            distance = approx_distance(sign + delta ^ sign, depth);
                            if (distance < nearest_scene_distance)
                            {
                                nearest_scene_distance = distance;
                                scene_id = scene_state.resources[resource_idx].loaded_id;
                            }
                        }
                        --scene_idx;
                    }
                    ++view_idx;
                } while (((sint32)view_idx) < 2);
            actor->scene_id = scene_id;
        }
        actor->render.model.display_position.x = ((actor->pos.x & 0x80000000) ? (~(~(uint32)actor->pos.x >> ((unsigned)10))) : ((uint32)actor->pos.x >> ((unsigned)10)));
        actor->render.model.display_position.z = ((actor->pos.z & 0x80000000) ? (~(~(uint32)actor->pos.z >> ((unsigned)10))) : ((uint32)actor->pos.z >> ((unsigned)10)));
        actor->render.model.display_position.y = ((actor->pos.y & 0x80000000) ? (~(~(uint32)actor->pos.y >> ((unsigned)10))) : ((uint32)actor->pos.y >> ((unsigned)10)));
        if ((uint32)((sint8)actor->render.model.transform_mode) == 3)
            matrix = actor->render.model.basis_coefficients;
        else
        {
            MODEL_TRANSFORM_RANGE model_transforms = actor->render.model.transforms;
            matrix = model_transform_rotation(&model_transforms, 0);
        }
        for (element = 0; element < 9; ++element)
        {
            uint16 basis_component = actor->basis[element];
            matrix[matrix_indices[element]] = basis_component;
        }
        model_prepare_view(&actor->render.model, player_idx);
    }
    return 0;
}

sint32 traffic_select_choice(void)
{
    uint32 random;
    uint32 count;
    uint32 selected;
    uint32 candidate;
    uint32 preferences = 0;
    uint32 index;
    uint32 variant;
    uint32 matches;
    sint32 selected_choice;
    FUNCTION_MARKER(0x8006AD4C, "RASHCDI.BIN");
    if (environment_file_data.traffic_choice_count)
    {
        random = random_next();
        count = ((sint8)environment_file_data.traffic_choice_count);
        selected = count ? random % count : random;
    }
    else
        selected = 0;
    traffic_state.placement.choice_index = selected;
    if (((sint8)traffic_state.preferences[0].selector) >= 0)
    {
        while (preferences < 2 && ((sint8)traffic_state.preferences[preferences].selector) >= 0)
        {
            ++preferences;
        }
        candidate = traffic_state.placement.choice_index + 1;
        if (candidate == (uint32)((sint8)environment_file_data.traffic_choice_count))
            candidate = 0;
        while (candidate != traffic_state.placement.choice_index)
        {
            matches = 0;
            for (index = 0; index < preferences; ++index)
            {
                for (variant = 0; variant < 2; ++variant)
                {
                    if (((sint8)traffic_state.preferences[index].selector) == ((sint8)environment_file_data.traffic_choices[2 * candidate + variant]))
                    {
                        ++matches;
                        break;
                    }
                }
            }
            if (matches == preferences)
            {
                traffic_state.placement.choice_index = candidate;
                break;
            }
            ++candidate;
            if (candidate == (uint32)((sint8)environment_file_data.traffic_choice_count))
                candidate = 0;
        }
    }
    selected_choice = ((sint8)environment_file_data.traffic_choices[2 * traffic_state.placement.choice_index]);
    if (selected_choice < 1)
        return 1;
    if (selected_choice > 5)
        return 5;
    return selected_choice;
}

uint32 traffic_load_placement(const uint8 config_bytes[280])
{
    const TRAFFIC_FILE_PLACEMENT *placement = (const TRAFFIC_FILE_PLACEMENT *)(config_bytes + 220);
    uint32 index;
    FUNCTION_MARKER(0x80068470, "RASHCDI.BIN");
    for (index = 0; index < 2; ++index)
    {
        traffic_state.preferences[index].selector = placement->preferences[index].selector;
        traffic_state.preferences[index].model_choice = placement->preferences[index].model_choice;
        traffic_state.preferences[index].activation_range = placement->preferences[index].activation_range;
    }
    traffic_state.placement.profile_count = placement->profile_count;
    for (index = 0; index < 3; ++index)
    {
        traffic_state.placement.profiles[index].road_key = placement->profiles[index].road_key;
        traffic_state.placement.profiles[index].min_position = placement->profiles[index].min_position;
        traffic_state.placement.profiles[index].max_position = placement->profiles[index].max_position;
        traffic_state.placement.profiles[index].variant = placement->profiles[index].variant;
        traffic_state.placement.profiles[index].activation_range = placement->profiles[index].activation_range;
    }
    return 0;
}

void traffic_init(void)
{
    uint32 model_ids[18];
    uint32 preference;
    uint32 group;
    uint32 kind;
    uint32 forced;
    uint32 descriptor;
    TRAFFIC_EVENT *object;
    const TRAFFIC_PROFILE *profile;
    uint32 index;
    RIDER_ACTOR *primary;
    TRAFFIC_PREFERENCE *preference_record;
    uint32 random;
    uint32 divisor;
    uint32 models;
    uint32 capacity;
    HEAP_BLOCK *buffer;
    const uint8 *source;
    uint32 variant;
    HEAP_BLOCK *transforms;
    sint32 quantity;
    sint32 selection;
    sint32 descriptor_count;
    sint32 variants;
    sint32 model;
    sint32 height;
    FUNCTION_MARKER(0x8006AEF4, "RASHCDI.BIN");
    for (preference = 0; preference < 2; ++preference)
    {
        if (((sint8)traffic_state.preferences[preference].selector) < 0)
            break;
    }
    if (preference < 2)
    {
        preference_record = &traffic_state.preferences[preference];
        preference_record->selector = (uint8)9;
        preference_record->model_choice = (uint8)156;
        preference_record->activation_range = (uint16)0;
    }
    traffic_state.model_count = 0;
    descriptor_count = traffic_state.placement.profile_count;
    XASSERT(!(descriptor_count > 3));

    capacity = descriptor_count > 0 ? 32 * (uint32)descriptor_count : 0;
    if (capacity < 48)
        capacity = 48;
    buffer = heap_alloc(capacity, 0);
    XASSERT(buffer);

    traffic_state.events_reservation = buffer;
    traffic_state.event_count = 0;
    for (group = 0; group < 2; ++group)
    {
        kind = ((sint8)environment_file_data.traffic_choices[2 * traffic_state.placement.choice_index + group]);
        if (kind >= 6)
            break;
        height = 0;
        forced = 0;
        selection = -1;
        for (preference = 0; preference < 2; ++preference)
        {
            preference_record = &traffic_state.preferences[preference];
            if (((sint8)preference_record->selector) < 0)
                break;
            if ((uint32)((sint8)preference_record->selector) == kind)
            {
                quantity = ((sint8)preference_record->model_choice);
                forced = quantity < 0;
                selection = quantity < 0 ? -quantity : quantity;
                height = ((sint16)preference_record->activation_range);
                break;
            }
        }
        if (forced)
        {
            if (selection < 6)
            {
                models = traffic_state.model_count;
                XASSERT(!(models >= 18));

                model_ids[models] = selection;
                traffic_state.preferences[preference].model_choice = ((uint8)traffic_state.model_count);
                traffic_state.model_count += 1;
            }
            continue;
        }
        descriptor_count = traffic_state.placement.profile_count;
        XASSERT(!(descriptor_count > 3));

        for (descriptor = 0; (sint32)descriptor < descriptor_count; ++descriptor)
        {
            index = traffic_state.event_count;
            XASSERT(!(16 * index >= capacity));

            object = &traffic_state.events[index];
            profile = traffic_state.placement.profile_count ? &traffic_state.placement.profiles[descriptor] : 0;
            object->selector = (uint8)(kind ? 0 : 9);
            object->enabled = (uint8)1;
            quantity = height;
            if (profile && ((sint16)profile->activation_range) >= 0)
                quantity = profile->activation_range;
            object->activation_range = (uint16)quantity;
            if (profile)
            {
                object->road_key = profile->road_key;
                random = random_next();
                divisor = (sint32)(profile->max_position - profile->min_position) >> 16;
                object->position = (((sint32)profile->min_position >> 16) + (divisor ? random % divisor : random)) << 16;
            }
            else
            {
                primary = rider_actor_roots.primary;
                XASSERT(primary);

                object->road_key = primary->motion.spatial.road_position.route_key;
                object->position = primary->motion.spatial.road_position.progress;
            }
            variants = ((sint8)environment_file_data.traffic_variant_counts[kind]);
            if (profile && ((sint16)profile->variant) >= 0)
                selection = ((sint16)profile->variant);
            if (selection < 0 || selection >= variants)
            {
                random = random_next();
                selection = (variants ? random % variants : random);
            }
            for (variant = 0; variant < 3; ++variant)
            {
                source = &environment_file_data.traffic_variant_models[30 * kind + 3 * (uint32)selection + variant];
                model = ((sint8)(*source));
                if (model < 0)
                {
                    object->models[variant] = (uint8)255;
                    break;
                }
                models = traffic_state.model_count;
                XASSERT(!(models >= 18));

                object->models[variant] = ((uint8)traffic_state.model_count);
                model_ids[models] = (uint32)((sint8)(*source));
                traffic_state.model_count = models + 1;
            }
            traffic_state.event_count += 1;
        }
    }
    models = traffic_state.model_count;
    buffer = heap_alloc(312 * (models < 6 ? 6 : models), 0);
    XASSERT(buffer);

    traffic_state.model_capacity = models < 6 ? 6 : models;
    memset(traffic_state.models, 0, sizeof(traffic_state.models[0]) * traffic_state.model_capacity);
    traffic_state.models_reservation = buffer;
    for (index = 0; (sint32)index < ((sint32)traffic_state.model_count); ++index)
    {
        model = model_ids[index];
        if (model >= 40)
            traffic_state.models[index].type = (uint8)255;
        else
        {
            TRAFFIC_MOTION *motion = (&traffic_state.models[index]);
            *motion = environment_file_data.traffic_motion_records[(uint32)model];
        }
    }
    for (; index < 6; ++index)
    {
        traffic_state.models[index].type = (uint8)0;
    }
    traffic_state.active_count = 0;
    buffer = heap_alloc(840, 0);
    traffic_state.actors_reservation = buffer;
    transforms = heap_alloc(72, 0);
    traffic_state.transforms_reservation = transforms;
    XASSERT(!(!buffer || !transforms));

    for (index = 0; index < TRAFFIC_ACTOR_LIMIT; ++index)
    {
        traffic_state.actor_control[index].speed = 0;
    }
    for (index = TRAFFIC_ACTOR_LIMIT; index > 0; --index)
    {
        traffic_state.actor_control[index - 1].id = 0;
    }
}

uint32 traffic_release(void)
{
    static HEAP_BLOCK **const pointers[4] = {&traffic_state.events_reservation, &traffic_state.models_reservation, &traffic_state.actors_reservation, &traffic_state.transforms_reservation};
    uint32 i;
    HEAP_BLOCK *reservation;
    FUNCTION_MARKER(0x8006B3FC, "RASHCDI.BIN");
    for (i = 0; i < 4; ++i)
    {
        reservation = (*pointers[i]);
        if (reservation)
        {
            heap_release(reservation);
            (*pointers[i]) = NULL;
        }
    }
    traffic_state.active_count = 0;
    traffic_state.model_capacity = 0;
    return 0x80060000;
}

static uint32 project_position(TRAFFIC_ACTOR_CONTROL *actor, const VEC3 *local_pos, const sint16 basis[9])
{
    sint32 *position = &actor->pos.values[0];
    sint32 position_x, position_y, position_z;

    FUNCTION_MARKER(0x800A1318, "RASHCDG.BIN");
    vector3_combine(basis + 6, basis, position, local_pos->z, local_pos->x);
    vector3_add_scaled(position, basis + 3, local_pos->y, position);
    position_x = actor->pos.x;
    actor->scene_id = 0xFFFFFFFF;
    position_y = actor->pos.y;
    position_x = (sint64)position_x + actor->anchor.x;
    actor->pos.x = position_x;
    position_z = actor->pos.z;
    position_y = (sint64)position_y + actor->anchor.y;
    position_z = (sint64)position_z + actor->anchor.z;
    actor->pos.y = position_y;
    actor->pos.z = position_z;
    return position_y;
}

void traffic_spawn_actor(uint32 selector, uint32 mode, const sint32 position[3], const sint16 rotation[9], TRAFFIC_MOTION *config)
{
    TRAFFIC_ACTOR_CONTROL *actor = traffic_state.actor_control;
    sint32 slot = 0;
    VEC3 local_pos;
    uint32 active_count;

    FUNCTION_MARKER(0x800A0A20, "RASHCDG.BIN");
    XASSERT(traffic_state.actors_reservation);

    while (actor->id)
    {
        ++slot;
        if (slot >= TRAFFIC_ACTOR_LIMIT)
            return;
        ++actor;
    }
    actor->id = (uint16)((uint16)(slot + 189));
    actor->render.model.transforms = (MODEL_TRANSFORM_RANGE){traffic_state.transforms + slot, TRAFFIC_ACTOR_LIMIT - (uint32)slot, NULL};
    actor->render.variant = model_select_geometry(&actor->render.model, 6, selector, 0);
    actor->model = config;
    if (((sint8)config->type) < 0)
    {
        uint32 direction, random, speed, angle, derivative;
        uint32 scaled, negative_direction;
        int positive_numerator, positive_divisor;

        config->key_count = (uint8)2;
        config->vertical_adjustment = (uint8)0;
        direction = (random_next() & 1) ? 1 : 0xFFFFFFFF;
        random = random_next();
        config->positions[14] = 0;
        config->positions[7] = 0;
        config->positions[0] = random - ((uint32)(((uint64)random * 0xAAAAAAAB) >> 32) >> 17) * 196608 + 196608;
        angle = (random_next() & 0xFFFF) + 0x8000;
        config->durations[0] = angle;
        positive_numerator = (sint32)((uint32)fixed_mul(108134, config->positions[0])) > 0;
        positive_divisor = ((sint32)config->durations[0]) > 0;
        scaled = (uint32)fixed_mul(108134, config->positions[0]);
        derivative = fixed_unsigned_ratio(positive_numerator ? scaled : 0 - scaled, positive_divisor ? config->durations[0] : 0 - config->durations[0]);
        if (positive_numerator != positive_divisor)
            derivative = 0 - derivative;
        derivative *= direction;
        speed = direction * config->positions[0];
        negative_direction = 0 - direction;
        config->tangents[14] = derivative;
        config->tangents[0] = 0;
        config->tangents[7] = 0;
        config->positions[1] = 0;
        config->positions[8] = 0;
        config->positions[15] = speed;
        positive_numerator = (sint32)((uint32)fixed_mul(108134, speed)) > 0;
        positive_divisor = ((sint32)config->durations[0]) > 0;
        scaled = (uint32)fixed_mul(108134, config->positions[15]);
        derivative = fixed_unsigned_ratio(positive_numerator ? scaled : 0 - scaled, positive_divisor ? config->durations[0] : 0 - config->durations[0]);
        if (positive_numerator != positive_divisor)
            derivative = 0 - derivative;
        config->tangents[1] = negative_direction * derivative;
        config->tangents[15] = 0;
        config->tangents[8] = 0;
        random = random_next();
        config->roll[1] = negative_direction * (random - ((uint32)(((uint64)(random >> 2) * 0x08FB823F) >> 32) >> 1) * 228 + 227);
        config->roll[0] = config->roll[1];
    }
    actor->anchor.x = position[0];
    actor->anchor.y = position[1];
    actor->anchor.z = position[2];
    if (rotation)
    {
        memory_copy_halfwords(9, rotation, &actor->base_basis[0]);
        memory_copy_halfwords(9, &actor->base_basis[0], &actor->basis[0]);
    }
    else
    {
        actor->base_basis[7] = (uint16)0;
        actor->base_basis[6] = (uint16)0;
        actor->base_basis[5] = (uint16)0;
        actor->base_basis[3] = (uint16)0;
        actor->base_basis[2] = (uint16)0;
        actor->base_basis[1] = (uint16)0;
        actor->base_basis[8] = (uint16)4096;
        actor->base_basis[4] = (uint16)4096;
        actor->base_basis[0] = (uint16)4096;
        actor->basis[7] = (uint16)0;
        actor->basis[6] = (uint16)0;
        actor->basis[5] = (uint16)0;
        actor->basis[3] = (uint16)0;
        actor->basis[2] = (uint16)0;
        actor->basis[1] = (uint16)0;
        actor->basis[8] = (uint16)4096;
        actor->basis[4] = (uint16)4096;
        actor->basis[0] = (uint16)4096;
    }
    config->relative_frame = ((uint8)mode);
    if (!mode)
    {
        uint32 yaw = fixed_atan2_angle(actor->base_basis[6], actor->base_basis[8]);
        actor->angles[0] = yaw;
        actor->angles[1] = 0 - fixed_asin_angle((uint32)actor->base_basis[7] << 4);
    }
    actor->direction_sign[0] = (uint8)0xFF;
    actor->start_ticks = 0;
    actor->elapsed_ticks = 0;
    actor->segment = 0;
    local_pos.x = actor->model->positions[0];
    local_pos.y = actor->model->positions[7];
    local_pos.z = actor->model->positions[14];
    project_position(actor, &local_pos, &actor->basis[0]);
    active_count = traffic_state.active_count;
    actor->scene_id = 0xFFFFFFFF;
    traffic_state.active_count = active_count + 1;
}

static uint32 spawn_event(TRAFFIC_EVENT *event, const sint32 position[3], const sint16 rotation[9])
{
    sint32 model_count = 0;
    sint32 model_slot;
    uint32 model_idx;

    FUNCTION_MARKER(0x800A0EC4, "RASHCDG.BIN");
    do
    {
        model_idx = ((sint8)event->models[(uint32)model_count]);
        if ((sint32)model_idx < 0)
            break;
        ++model_count;
    } while (model_count < 3);
    for (model_slot = 0; model_slot < model_count; ++model_slot)
    {
        uint32 index = ((sint8)event->models[(uint32)model_slot]);
        uint32 selector = ((sint8)event->selector);
        uint32 mode = ((sint16)event->activation_range) != 0;
        TRAFFIC_MOTION *config = &traffic_state.models[index];
        traffic_spawn_actor(selector, mode, position, rotation, config);
    }
    event->enabled = (uint8)0;
    return model_count ? 0 : model_idx;
}

static uint32 advance_motion_curve(TRAFFIC_MOTION *config)
{
    uint32 previous_position[3], previous_derivative[3];
    uint32 changed_key, other_key, magnitude, sign, random;
    uint32 raw, vertical, horizontal, product, derivative;
    int positive_product, positive_divisor;

    FUNCTION_MARKER(0x800A0F9C, "RASHCDG.BIN");
    previous_position[0] = config->positions[1];
    previous_position[1] = config->positions[8];
    previous_position[2] = config->positions[15];
    previous_derivative[0] = config->tangents[1];
    previous_derivative[1] = config->tangents[8];
    previous_derivative[2] = config->tangents[15];
    if (config->positions[1])
    {
        changed_key = 0;
        other_key = 14;
    }
    else
    {
        changed_key = 14;
        other_key = 0;
    }
    magnitude = config->positions[1 + changed_key];
    sign = (sint32)magnitude >> 31;
    magnitude = magnitude + sign ^ sign;
    if (((sint32)config->positions[0]) > 0)
    {
        random = random_next();
        raw = magnitude + random - ((uint32)(((uint64)random * 0x35558AAB) >> 32) >> 14) * 78642 - 39321;
        magnitude = raw + ((sint32)(raw - 196608) >> 31 & 196608 - raw) + ((sint32)(1310720 - raw) >> 31 & 1310720 - raw);
    }
    random = random_next();
    raw = config->positions[8] + random - ((uint32)(((uint64)random * 0x35558AAB) >> 32) >> 14) * 78642 - 39321;
    vertical = raw + ((sint32)(raw + 131072) >> 31 & -131072 - raw) + ((sint32)(196608 - raw) >> 31 & 196608 - raw);
    horizontal = ((sint32)config->positions[other_key]) < 0 ? magnitude : 0 - magnitude;
    config->positions[1 + other_key] = horizontal;
    config->positions[8] = vertical;
    config->positions[1 + changed_key] = 0;
    positive_product = (sint32)((uint32)fixed_mul((((sint32)config->tangents[changed_key]) < 0 ? 108134 : (uint32)-108134), magnitude)) > 0;
    positive_divisor = ((sint32)config->durations[0]) > 0;
    product = (uint32)fixed_mul((((sint32)config->tangents[changed_key]) < 0 ? 108134 : (uint32)-108134), magnitude);
    derivative = fixed_unsigned_ratio(positive_product ? product : 0 - product, positive_divisor ? config->durations[0] : 0 - config->durations[0]);
    if (positive_product != positive_divisor)
        derivative = 0 - derivative;
    config->tangents[1 + changed_key] = derivative;
    config->tangents[1 + other_key] = 0;
    config->tangents[8] = 0;
    config->positions[0] = previous_position[0];
    config->positions[7] = previous_position[1];
    config->positions[14] = previous_position[2];
    config->tangents[0] = previous_derivative[0];
    config->tangents[7] = previous_derivative[1];
    config->tangents[14] = previous_derivative[2];
    return previous_derivative[2];
}

static uint32 release_actor(TRAFFIC_ACTOR_CONTROL *actor)
{
    FUNCTION_MARKER(0x80014000, "SLUS_010.53");
    uint32 actor_id = actor->id;
    if (actor_id)
    {
        TRAFFIC_MOTION *motion = actor->model;
        actor->id = (uint16)0;
        if (((sint8)motion->type) < 0)
            motion->type = (uint8)0;
        uint32 active_count = traffic_state.active_count - 1;
        traffic_state.active_count = active_count;
        return active_count;
    }
    return actor_id;
}

static uint32 update_actors(sint32 delta, RIDER_ACTOR *player, sint32 initial_actor_count)
{
    uint16 saved_vertical = 0;
    sint32 index;

    FUNCTION_MARKER(0x800A13D4, "RASHCDG.BIN");
    if (!initial_actor_count)
    {
        XASSERT(player);

        if ((sint16)player->motion.spatial.participation_flags.word && ((sint32)traffic_state.event_count) > 0)
        {
            index = 0;
            do
            {
                TRAFFIC_EVENT *event = &traffic_state.events[(uint32)index];
                if (event->enabled)
                {
                    if (event->road_key == player->motion.spatial.road_position.route_key)
                    {
                        uint32 width_raw = (uint32)((sint16)event->activation_range) << 16;
                        uint32 width = width_raw + ((sint32)(width_raw - 655360) >> 31 & 655360 - width_raw) + ((sint32)(13107200 - width_raw) >> 31 & 13107200 - width_raw);
                        uint32 offset = event->position - player->motion.spatial.road_position.progress;
                        sint32 sign = (sint32)offset >> 31;
                        if ((sint32)(offset + sign ^ sign) < (sint32)width)
                        {
                            XASSERT(player->descriptor);

                            if (!(player->descriptor->flags & 128))
                            {
                                ROAD_ROUTE track;
                                sint16 rotation[9];
                                const sint32 *position;
                                const sint16 *basis;
                                if (width_raw)
                                {
                                    const ROAD_PIECE *geometry;
                                    RACE_INTERSECTION_LINK link;
                                    int has_link;
                                    track = player->motion.spatial.route;
                                    road_advance_route(NULL, NULL, &track, (sint32)offset < 0 ? 0 - width : width);
                                    geometry = track.state.piece_ref;
                                    XASSERT(geometry);

                                    position = geometry->origin.values;
                                    has_link = road_intersection_find_link(player->motion.spatial.intersection, (uint16)player->motion.spatial.road_position.route_key, &link);
                                    rotation[6] = geometry->tangent[0];
                                    rotation[7] = 0;
                                    rotation[8] = geometry->tangent[2];
                                    if (has_link && link.direction < 0)
                                    {
                                        rotation[6] = (uint16)-rotation[6];
                                        rotation[8] = (uint16)-rotation[8];
                                    }
                                    rotation[1] = 0;
                                    rotation[3] = 0;
                                    rotation[4] = 4096;
                                    rotation[5] = 0;
                                    rotation[0] = rotation[8];
                                    rotation[2] = (uint16)-rotation[6];
                                    basis = rotation;
                                }
                                else
                                {
                                    position = player->motion.spatial.collision.origin.values;
                                    basis = player->motion.spatial.collision.basis.values;
                                }
                                spawn_event(event, position, basis);
                                break;
                            }
                        }
                    }
                }
                ++index;
            } while (index < ((sint32)traffic_state.event_count));
        }
        if (!traffic_state.active_count)
            return 0;
    }
    for (index = 0; index < TRAFFIC_ACTOR_LIMIT; ++index)
    {
        TRAFFIC_ACTOR_CONTROL *actor = &traffic_state.actor_control[index];
        TRAFFIC_MOTION *config;
        sint32 dx;
        sint32 dz;
        uint32 sign;
        uint32 major;
        uint32 minor;
        uint32 segment, segment_ticks, parameter_span, elapsed, time, phase;
        VEC3 curve_pos;
        VEC3 curve_dir;
        HERMITE_WEIGHTS weights;
        sint16 local_rotation[9];
        uint16 angles[3];
        sint16 *orientation;
        const sint16 *basis;
        sint32 distance_minor_mix;
        sint32 horizontal_x_mag;
        uint32 current_key, next_key, axis;
        int numerator_positive, denominator_positive;

        XASSERT(traffic_state.actors_reservation);

        if (!actor->id)
            continue;
        XASSERT(player);

        dx = actor->pos.x - player->motion.spatial.position.x;
        dz = actor->pos.z - player->motion.spatial.position.z;
        sign = dx >> 31;
        major = (dx >> 16) + sign ^ sign;
        sign = dz >> 31;
        minor = (dz >> 16) + sign ^ sign;
        if ((sint32)major < (sint32)minor)
        {
            uint32 swap = major;
            major = minor;
            minor = swap;
        }
        distance_minor_mix = minor + ((sint32)minor >> 1);
        if ((sint32)(major - ((sint32)major >> 5) - ((sint32)major >> 7) + (distance_minor_mix >> 2) + (distance_minor_mix >> 6)) >= (actor->render.variant ? 301 : 601) && !(actor->render.model.render_flags & 1))
        {
            release_actor(actor);
            continue;
        }
        config = actor->model;
        if (config->key_count < 2)
            continue;
        if (((sint32)actor->segment) >= config->key_count)
        {
            vector3_add_scaled(&actor->pos.values[0], &actor->dir[0], ((uint32)fixed_mul(actor->speed, delta)), &actor->pos.values[0]);
            actor->scene_id = 0xFFFFFFFF;
            continue;
        }
        if (((sint8)config->type) < 0 && !actor->elapsed_ticks)
            advance_motion_curve(config);
        if (config->relative_frame)
        {
            basis = &actor->base_basis[0];
            orientation = local_rotation;
            /* Recover the previous side axis in the stored base frame instead of an uninitialized stack row */
            for (axis = 0; axis < 3; ++axis)
            {
                sint64 side = actor->basis[0] * basis[3 * axis] + (sint64)actor->basis[1] * basis[3 * axis + 1] + actor->basis[2] * basis[3 * axis + 2];
                side >>= 12;
                if (side < -32768)
                    side = -32768;
                if (side > 32767)
                    side = 32767;
                orientation[axis] = (uint16)side;
            }
        }
        else
        {
            actor->anchor.x = player->motion.spatial.collision.origin.x;
            actor->anchor.y = player->motion.spatial.collision.origin.y;
            actor->anchor.z = player->motion.spatial.collision.origin.z;
            uint32 target_yaw = fixed_atan2_angle(player->motion.spatial.direction.x, player->motion.spatial.direction.z);
            angle_smooth((uint32 *)&actor->angles[0], target_yaw, delta, 458752);
            uint32 target_pitch = fixed_asin_angle((uint32)player->motion.spatial.direction.y << 4);
            angle_smooth((uint32 *)&actor->angles[1], 0 - target_pitch, delta, 458752);
            angles[0] = (uint16) - ((uint16)actor->angles[1]);
            angles[1] = (uint16) - ((uint16)actor->angles[0]);
            angles[2] = 0;
            SVECTOR sdk_angles = {(sint16)angles[0], (sint16)angles[1], (sint16)angles[2], 0};
            MATRIX sdk_matrix;
            gte_rot_matrix_scalar(&sdk_angles, &sdk_matrix);
            memcpy(local_rotation, sdk_matrix.m, sizeof(sdk_matrix.m));
            basis = local_rotation;
            orientation = &actor->base_basis[0];
        }
        segment = actor->segment;
        segment_ticks = config->durations[segment];
        time = actor->elapsed_ticks + delta;
        elapsed = time - actor->start_ticks;
        actor->elapsed_ticks = time;
        if ((sint32)elapsed >= (sint32)segment_ticks)
        {
            uint32 next_segment = actor->segment + 1;
            actor->segment = next_segment;
            if ((sint32)next_segment < (sint32)((uint32)config->key_count - 1))
            {
                uint32 start;
                segment = actor->segment;
                start = actor->start_ticks + segment_ticks;
                elapsed = actor->elapsed_ticks - start;
                actor->start_ticks = start;
                segment_ticks = config->durations[segment];
            }
            else
            {
                if (((sint8)config->type) <= 0)
                {
                    actor->start_ticks = 0;
                    actor->elapsed_ticks = 0;
                    actor->segment = 0;
                    actor->direction_sign[0] = (uint8)255;
                }
                else
                {
                    actor->segment = config->key_count;
                    actor->speed = config->speeds[config->key_count - 1u];
                }
                elapsed = segment_ticks;
            }
        }
        numerator_positive = (sint32)elapsed > 0;
        denominator_positive = (sint32)segment_ticks > 0;
        phase = fixed_unsigned_ratio(numerator_positive ? elapsed : 0 - elapsed, denominator_positive ? segment_ticks : 0 - segment_ticks);
        if (numerator_positive != denominator_positive)
            phase = 0 - phase;
        parameter_span = segment_ticks;
        if (((sint8)config->type) < 0)
        {
            uint32 left_key = config->tangents[0] ? 0 : 7;
            uint32 speed_delta = (uint32)fixed_mul(phase, config->tangents[1 + (left_key == 0 ? 7 : 0)] - config->tangents[left_key]);
            actor->speed = config->tangents[left_key] + speed_delta;
        }
        else
        {
            current_key = segment;
            next_key = current_key + 1;
            uint32 speed_delta = (uint32)fixed_mul(phase, config->speeds[next_key] - config->speeds[current_key]);
            actor->speed = config->speeds[current_key] + speed_delta;
            curve_hermite_weights(phase, &weights);
            uint32 segment_start_distance = config->distances[current_key];
            uint32 distance_offset = ((uint32)(((uint32)fixed_mul(config->distances[current_key], weights.start_position)) + ((uint32)fixed_mul(config->distances[next_key], weights.end_position)) + fixed_mul(segment_ticks, ((uint32)fixed_mul(config->distance_tangents[current_key], weights.start_tangent)) + ((uint32)fixed_mul(config->distance_tangents[next_key], weights.end_tangent))))) - segment_start_distance;
            parameter_span = config->distances[next_key] - segment_start_distance;
            numerator_positive = (sint32)distance_offset > 0;
            denominator_positive = (sint32)parameter_span > 0;
            phase = fixed_unsigned_ratio(numerator_positive ? distance_offset : (0 - distance_offset), denominator_positive ? parameter_span : (0 - parameter_span));
            if (numerator_positive != denominator_positive)
                phase = 0 - phase;
        }
        curve_hermite_weights(phase, &weights);
        for (axis = 0; axis < 3; ++axis)
        {
            current_key = segment + 7 * axis;
            next_key = current_key + 1;
            uint32 start_pos_term = (uint32)fixed_mul(config->positions[current_key], weights.start_position);
            uint32 end_pos_term = (uint32)fixed_mul(config->positions[next_key], weights.end_position);
            uint32 start_tangent_term = (uint32)fixed_mul(config->tangents[current_key], weights.start_tangent);
            uint32 end_tangent_term = (uint32)fixed_mul(config->tangents[next_key], weights.end_tangent);
            curve_pos.values[axis] = (uint32)(start_pos_term + end_pos_term + fixed_mul(parameter_span, start_tangent_term + end_tangent_term));
        }
        project_position(actor, &curve_pos, basis);
        curve_hermite_derivatives(phase, &weights);
        for (axis = 0; axis < 3; ++axis)
        {
            current_key = segment + 7 * axis;
            next_key = current_key + 1;
            uint32 start_tangent_derivative = (uint32)fixed_mul(config->tangents[current_key], weights.start_tangent);
            uint32 end_tangent_derivative = (uint32)fixed_mul(config->tangents[next_key], weights.end_tangent);
            numerator_positive = (sint32)(((uint32)fixed_mul(config->positions[current_key], weights.start_position)) + ((uint32)fixed_mul(config->positions[next_key], weights.end_position))) > 0;
            denominator_positive = (sint32)parameter_span > 0;
            uint32 pos_derivative = ((uint32)fixed_mul(config->positions[current_key], weights.start_position)) + ((uint32)fixed_mul(config->positions[next_key], weights.end_position));
            uint32 derivative_ratio = fixed_unsigned_ratio(numerator_positive ? pos_derivative : (0 - pos_derivative), denominator_positive ? parameter_span : (0 - parameter_span));
            if (numerator_positive != denominator_positive)
                derivative_ratio = 0 - derivative_ratio;
            curve_dir.values[axis] = start_tangent_derivative + derivative_ratio + end_tangent_derivative;
        }
        vector3_normalize_wide(curve_dir.values);
        orientation[6] = (uint16)(curve_dir.x >> 4);
        orientation[7] = (uint16)(curve_dir.y >> 4);
        orientation[8] = (uint16)(curve_dir.z >> 4);
        if (config->vertical_adjustment)
        {
            saved_vertical = orientation[7];
            orientation[7] = 0;
            vector3_normalize(orientation + 6);
        }
        sign = curve_dir.x >> 31;
        horizontal_x_mag = curve_dir.x + sign ^ sign;
        sign = curve_dir.z >> 31;
        if (horizontal_x_mag >= 656 || (sint32)(curve_dir.z + sign ^ sign) >= 656)
        {
            sint32 old_sign = ((sint8)actor->direction_sign[0]);
            if (((sint8)config->type) >= 2 && old_sign >= 0)
            {
                sint32 forward_y = orientation[7];
                xport_gte_write_control(0, orientation[6]);
                sint32 forward_z = orientation[8];
                xport_gte_write_control(2, forward_y);
                xport_gte_write_control(4, forward_z);
                sint32 side_y = orientation[1];
                sint32 side_z = orientation[2];
                xport_gte_write_data(9, orientation[0]);
                xport_gte_write_data(10, side_y);
                xport_gte_write_data(11, side_z);
                xport_gte_execute(0x178000C);
                uint32 up_x = xport_gte_read_data(9);
                uint32 up_y = xport_gte_read_data(10);
                uint32 up_z = xport_gte_read_data(11);
                orientation[3] = (uint16)up_x;
                orientation[4] = (uint16)up_y;
                orientation[5] = (uint16)up_z;
                vector3_normalize(orientation + 3);
                up_y = orientation[4];
                xport_gte_write_control(0, orientation[3]);
                up_z = orientation[5];
                xport_gte_write_control(2, up_y);
                xport_gte_write_control(4, up_z);
                forward_y = orientation[7];
                forward_z = orientation[8];
                xport_gte_write_data(9, orientation[6]);
                xport_gte_write_data(10, forward_y);
                xport_gte_write_data(11, forward_z);
                xport_gte_execute(0x178000C);
                uint32 side_x = xport_gte_read_data(9);
                side_y = xport_gte_read_data(10);
                side_z = xport_gte_read_data(11);
                orientation[0] = (uint16)side_x;
                orientation[1] = (uint16)side_y;
                orientation[2] = (uint16)side_z;
            }
            else
            {
                sint32 positive_x, positive_z;
                uint16 side_x = orientation[8];
                orientation[1] = 0;
                orientation[0] = side_x;
                uint32 side_z_word = -(uint16)orientation[6];
                positive_x = orientation[0] > 0;
                orientation[2] = (uint16)side_z_word;
                positive_z = (sint32)(side_z_word << 16) > 0;
                if (old_sign < 0 || ((sint8)actor->direction_sign[0]) == positive_x || ((sint8)actor->direction_sign[1]) == positive_z)
                {
                    actor->direction_sign[0] = ((uint8)positive_x);
                    actor->direction_sign[1] = ((uint8)positive_z);
                }
                else
                {
                    orientation[0] = (uint16)-orientation[0];
                    orientation[1] = (uint16)-orientation[1];
                    orientation[2] = (uint16)-orientation[2];
                }
                vector3_normalize(orientation);
                sint32 forward_y = orientation[7];
                xport_gte_write_control(0, orientation[6]);
                sint32 forward_z = orientation[8];
                xport_gte_write_control(2, forward_y);
                xport_gte_write_control(4, forward_z);
                sint32 side_y = orientation[1];
                sint32 side_z = orientation[2];
                xport_gte_write_data(9, orientation[0]);
                xport_gte_write_data(10, side_y);
                xport_gte_write_data(11, side_z);
                xport_gte_execute(0x178000C);
                uint32 up_x = xport_gte_read_data(9);
                uint32 up_y = xport_gte_read_data(10);
                uint32 up_z = xport_gte_read_data(11);
                orientation[3] = (uint16)up_x;
                orientation[4] = (uint16)up_y;
                orientation[5] = (uint16)up_z;
                current_key = segment;
                vector3_rotate_pair_short(orientation + 3, orientation, config->roll[current_key] + ((sint32)((uint32)fixed_mul(phase, (config->roll[1 + current_key] - config->roll[current_key]) << 16)) >> 16));
            }
            matrix_multiply_gte(orientation, basis, &actor->basis[0]);
        }
        if (config->vertical_adjustment)
        {
            orientation[7] = saved_vertical;
            vector3_rotate_short(orientation + 6, basis, &actor->dir[0]);
        }
        else
        {
            memcpy(actor->dir, actor->basis + 6, sizeof(actor->dir));
        }
    }
    return 0;
}

uint32 traffic_step(sint32 delta)
{
    FUNCTION_MARKER(0x800A13C4, "RASHCDG.BIN");
    return update_actors(delta, rider_actor_roots.primary, traffic_state.active_count);
}
