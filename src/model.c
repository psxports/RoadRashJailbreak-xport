#include "runtime.h"
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#include "model.h"
#include "hd.h"
#include "actors.h"
#include "animation.h"
#include "arena_actors.h"
#include "geometry.h"
#include "common.h"
#include "session.h"
#include "effects.h"
#include "rider.h"
#include "rider_body.h"
#include "ambient_actors.h"
#include "passing_actors.h"
#include "traffic.h"
#include "xport.h"
#include "camera.h"
#include "render.h"
#include "resource_stream.h"
#include "psx.h"
#include "psx_gpu.h"
#include "scene_resources.h"
#include "menu_input.h"
#include "resource_io.h"
#include "scene_render.h"
#include "race.h"
#include "environment.h"

static const uint8 rider_initial_materials[] = {6, 79, 112, 67, 80, 113, 6, 79, 112, 7, 81, 114, 68, 82, 145, 7, 81, 114, 57, 57, 146};

#if USE_NET
uint32 model_rider_material(uint32 rider)
{
    XASSERT(rider < sizeof(rider_initial_materials));
    return rider_initial_materials[rider];
}
#endif

uint32 model_get_dimensions(const MODEL_BINDING *binding, uint32 index, uint32 output[3])
{
    uint32 scaled_extents[3];
    uint32 shift;
    uint32 i;
    GEOMETRY_PART *record;
    const GEOMETRY_BOUNDS *source;
    GEOMETRY_MODEL_HEADER header;
    FUNCTION_MARKER(0x80012AEC, "SLUS_010.53");
    XASSERT(binding && binding->catalogue);

    record = geometry_part_at(binding->catalogue, index);
    source = geometry_part_bounds(record);
    if (!source)
        return 0xFFFFFFFF;
    header = geometry_model_header(geometry_part_model(record));
    shift = header.flags >> 12 & 31;
    for (i = 0; i < 3; ++i)
    {
        scaled_extents[i] = (uint32)(((sint32)((uint32)(sint32)geometry_bounds_extent(source, i))) >> shift) << 10;
    }
    XASSERT(output != NULL);
    XASSERT(output);

    for (i = 0; i < 3; ++i)
    {
        output[i] = scaled_extents[i];
    }
    return 0;
}

uint32 model_select_material(MODEL_BINDING *binding, uint32 id)
{
    sint32 material_idx;

    FUNCTION_MARKER(0x800302C4, "SLUS_010.53");
    XASSERT(binding != NULL);
    XASSERT(binding);

    if (id)
        material_idx = model_material_index(id);
    else
    {
        XASSERT(binding->catalogue != NULL);
        XASSERT(binding->catalogue);

        material_idx = (sint8)binding->catalogue->material_idx;
    }
    binding->material = ((sint16)material_idx);
    material_idx = (sint16)binding->material;
    if (material_idx != -1)
    {
        uint32 flags = binding->flags;

        if ((flags & 0x3F400) == 0x3F400)
        {
            uint32 clut;

            XASSERT(!((uint32)material_idx >= MODEL_MATERIAL_COUNT));

            clut = model_materials.entries[material_idx].clut;
            binding->flags = flags & 0xFFFC0FFF | (3 * (511 - (clut >> 6)) + (((sint32)((clut & 63) - 40)) >> 3) & 63) << 12;
        }
        return 0;
    }
    return 0xFFFFFFFF;
}

static uint32 bind_catalogue(MODEL_BINDING *binding, uint32 id, uint32 allocate_transforms, uint32 bind_material)
{
    GEOMETRY_CATALOGUE_ENTRY *descriptor = NULL;
    GEOMETRY_PART *model_part;
    const GEOMETRY_MODEL *model;
    uint32 selected_piece_count;
    uint32 transform_count;
    uint32 flags;
    uint32 retained_clut_slot;
    uint32 retained_scale;
    uint32 kind;
    uint32 i;
    sint32 index;
    FUNCTION_MARKER(0x8002FDEC, "SLUS_010.53");
    XASSERT(binding != NULL);
    XASSERT(binding);

    if (id < 50 && geometry_catalogue[id].identity)
        descriptor = geometry_catalogue_at(id);
    binding->catalogue = descriptor;
    if (!descriptor)
        return 0xFFFFFFFF;
    index = descriptor->part_count - 1;
    binding->part_idx = (uint8)index;
    binding->lod_idx[0] = (uint8)index;
    binding->lod_idx[1] = (uint8)index;
    model_part = geometry_part_at(descriptor, index);
    model = geometry_part_model(model_part);
    binding->render_flags |= (uint8)3;
    binding->geometry = model;
    GEOMETRY_MODEL_HEADER selected_header;
    selected_header = geometry_model_header(model);
    selected_piece_count = selected_header.piece_count;
    GEOMETRY_MODEL_HEADER base_header;
    base_header = geometry_model_header(geometry_part_model(geometry_part_at(descriptor, 0)));
    transform_count = base_header.piece_count;
    if (allocate_transforms)
    {
        binding->transforms = model_transform_buffer_create(transform_count);
    }
    MODEL_TRANSFORM_RANGE model_transforms = binding->transforms;
    if (!model_transforms.records)
        return 0xFFFFFFFF;
    {
        GEOMETRY_PART *source = geometry_part_at(descriptor, index);
        for (i = 0; i < selected_piece_count; ++i)
        {
            model_transform_set_piece(&model_transforms, i, geometry_piece_at(source, i));
        }
    }
    binding->render_flags &= (uint8)0xFB;
    binding->children[0].model = NULL;
    binding->children[0].kind = 0;
    binding->children[1].model = NULL;
    binding->children[1].kind = 0;
    binding->transform_mode = 0;
    binding->effect_head = 0xFF;
    binding->parent = NULL;
    binding->display_position.z = 0;
    binding->display_position.y = 0;
    binding->display_position.x = 0;
    binding->local_offset[2] = 0;
    binding->local_offset[1] = 0;
    binding->local_offset[0] = 0;
    for (i = 0; i < transform_count; ++i)
    {
        model_transform_rotation(&model_transforms, i);
        model_transform_identity(&model_transforms.records[i]);
    }
    binding->view_distance[0] = 0x7FFFFFFF;
    binding->view_distance[1] = 0x7FFFFFFF;
    retained_clut_slot = binding->flags >> 12 & 63;
    retained_scale = binding->scale;
    binding->scale = 0x10000;
    binding->flags = 0x3F000;
    GEOMETRY_MODEL_HEADER radius_header;
    radius_header = geometry_model_header(model);
    binding->radius = radius_header.radius;
    GEOMETRY_MODEL_HEADER kind_header;
    kind_header = geometry_model_header(model);
    kind = (kind_header.flags & 0x78) >> 3;
    switch (kind)
    {
        case 1:
            binding->lod = &model_lod_profiles[0];
            binding->scale = retained_scale;
            flags = (binding->flags | 0x400) & 0xFFFC0FFF;
            flags = (flags | retained_clut_slot << 12) & 0xFFFBFFFF;
            binding->flags = flags;
            break;
        case 2:
            binding->lod = &model_lod_profiles[1];
            flags = (binding->flags | 0x400) & 0xFFFC0FFF;
            flags |= retained_clut_slot << 12;
            flags &= 0xFFFFFFFE;
            flags &= 0xFFFBFFFF;
            flags &= 0xF7FFFFFF;
            flags &= 0xDFFFFFFF;
            flags &= 0xEFFFFFFF;
            flags &= 0xFF87FFFF;
            flags &= 0x3FFFFFFF;
            binding->flags = flags;
            break;
        case 3:
        {
            GEOMETRY_MODEL_HEADER identity_header;
            identity_header = geometry_model_header(model);
            uint32 model_id = identity_header.identity;
            uint32 clut_bits;
            binding->lod = &model_lod_profiles[2];
            flags = binding->flags | 0x400;
            if (model_id == 300)
                clut_bits = 0x2F000;
            else if (model_id == 315)
                clut_bits = 0x2E000;
            else if (model_id == 309)
                clut_bits = 0x1C000;
            else
                clut_bits = (random_next() % 15 + 14 & 63) << 12;
            flags = (flags & 0xFFFC0FFF | clut_bits) & 0xFFFBFFFF;
            binding->flags = flags;
            break;
        }
        case 4:
            binding->lod = &model_lod_profiles[3];
            binding->flags |= 0x400;
            break;
        default:
            binding->lod = NULL;
            break;
    }
    binding->material = (uint16)-1;
    if (bind_material)
        model_select_material(binding, 0);
    return 0;
}

uint32 model_select_geometry(MODEL_BINDING *binding, uint32 kind, uint32 selector, uint32 allocate)
{
    static const uint8 rider_variant_slots[] = {0, 9};
    static const uint8 ambient_variant_slots[] = {30, 0};
    static const uint8 bind_initial_material[GEOMETRY_KIND_COUNT] = {1, 0, 0, 1, 0, 1, 1};
    uint32 map_idx = kind;
    uint32 selected = selector;
    uint32 entry = 0;
    sint32 catalogue_idx = -1;
    uint32 bind_status;
    FUNCTION_MARKER(0x8002FAD4, "SLUS_010.53");
    hd_model_retire(binding);
    switch (kind)
    {
        case 1:
        {
            catalogue_idx = ((sint16)geometry_selection.slots[geometry_selection.maps[map_idx].slot_base + (uint32)rider_variant_slots[(uint32)(selector - 9 < 9)]]);
            break;
        }
        case 2:
        {
            uint32 adjusted = selector;
            if (selector - 3 < 3 || selector - 12 < 3)
                adjusted -= 3;
            catalogue_idx = ((sint16)geometry_selection.slots[geometry_selection.maps[map_idx].slot_base + adjusted]);
            break;
        }
        case 3:
        {
            uint32 table = kind;
            sint32 count = ((sint16)geometry_selection.groups[table].count);
            if (!count)
                break;
            if (selector == 0xFFFF)
            {
                uint32 divisor = (uint32)cur_session->race_mode == 44 ? (uint32)(count - 2 - (sint32)((uint32)cur_session->race_mode & 1)) : (uint32)(count - (sint32)((uint32)cur_session->race_mode & 1));
                selector = random_next() % divisor;
            }
            if (selector >= (uint32)count)
                break;
            entry = geometry_selection.groups[table].pair_base + 2 * selector;
            selected = ((sint16)geometry_selection.pairs[entry]) - ((sint32)geometry_selection.maps[map_idx].first_id);
            catalogue_idx = ((sint16)geometry_selection.slots[geometry_selection.maps[map_idx].slot_base + selected]);
            break;
        }
        case 4:
        {
            uint32 table = kind;
            uint32 count = ((sint16)geometry_selection.groups[table].count);
            uint32 index;
            if (!count)
                break;
            index = random_next() % count;
            if (index >= (uint32)((sint16)geometry_selection.groups[table].count))
                break;
            entry = geometry_selection.groups[table].pair_base + 2 * index;
            selected = ((sint16)geometry_selection.pairs[entry]) - ((sint32)geometry_selection.maps[map_idx].first_id);
            catalogue_idx = ((sint16)geometry_selection.slots[geometry_selection.maps[map_idx].slot_base + ambient_variant_slots[(uint32)(selected < 30)]]);
            break;
        }
        case 5:
        case 6:
            catalogue_idx = ((sint16)geometry_selection.slots[geometry_selection.maps[map_idx].slot_base]);
            break;
        default:
            break;
    }
    if (catalogue_idx < 0)
        return 0xFFFF;
    bind_status = bind_catalogue(binding, catalogue_idx, allocate, bind_initial_material[kind]);
    if (((sint32)bind_status) < 0)
        return 0xFFFF;
    switch (kind)
    {
        case 1:
            XASSERT(selected < sizeof(body_initial_materials));

            bind_status = model_select_material(binding, body_initial_materials[selected]);
            break;
        case 2:
            XASSERT(selected < sizeof(rider_initial_materials));

            bind_status = model_select_material(binding, rider_initial_materials[selected]);
            break;
        case 4:
            bind_status = model_select_material(binding, ((sint16)geometry_selection.pairs[entry + 1]));
            break;
        case 5:
        case 6:
            model_select_part(binding, selected);
            bind_status = 0;
            break;
        default:
            break;
    }
    return bind_status ? 0xFFFF : selected;
}

uint32 model_attach_child(MODEL_BINDING *parent, MODEL_BINDING *child, uint32 kind, uint32 index)
{
    FUNCTION_MARKER(0x80012838, "SLUS_010.53");
    XASSERT(parent && child && index < 2u);

    hd_model_retire(child);
    child->transform_mode = 1;
    parent->children[index].model = child;
    parent->children[index].kind = kind;
    child->parent = parent;
    return 1;
}

void model_detach_child(MODEL_BINDING *parent, MODEL_BINDING *expected, uint32 index)
{
    MODEL_BINDING *child;
    FUNCTION_MARKER(0x80068D20, "RASHCDG.BIN");
    XASSERT(parent && expected && index < 2u);

    child = parent->children[index].model;
    if (child == expected)
    {
        child->transform_mode = 0;
        parent->children[index].model = NULL;
        parent->children[index].kind = 0;
        child->parent = NULL;
    }
}

uint32 model_select_part(MODEL_BINDING *binding, uint32 part_idx)
{
    XASSERT(binding);

    FUNCTION_MARKER(0x8001298C, "SLUS_010.53");
    uint32 prev_part_idx = ((sint8)binding->part_idx);
    const GEOMETRY_MODEL *model;
    uint32 part_radius;
    uint32 piece_count;
    uint32 piece_idx;
    GEOMETRY_CATALOGUE_ENTRY *catalogue;
    GEOMETRY_PART *part;
    if (part_idx == prev_part_idx)
        return prev_part_idx;
    catalogue = binding->catalogue;
    XASSERT(catalogue);

    if (((sint32)part_idx) >= catalogue->part_count)
        return prev_part_idx;
    catalogue = binding->catalogue;
    XASSERT(catalogue);

    hd_model_preserve_lod_pose(binding);
    binding->part_idx = ((uint8)part_idx);
    GEOMETRY_PART *model_part = geometry_part_at(catalogue, part_idx);
    model = geometry_part_model(model_part);
    binding->geometry = model;
    part_radius = geometry_model_header(model).radius;
    model = geometry_model_require(binding->geometry);
    binding->radius = part_radius;
    piece_count = geometry_model_header(model).piece_count;
    for (piece_idx = 0; piece_idx < piece_count; ++piece_idx)
    {
        catalogue = binding->catalogue;
        XASSERT(catalogue);

        part = geometry_part_at(catalogue, part_idx);
        MODEL_TRANSFORM_RANGE model_transforms = binding->transforms;
        const GEOMETRY_PIECE *piece = geometry_piece_at(part, piece_idx);
        model_transform_set_piece(&model_transforms, piece_idx, piece);
    }

    model = geometry_model_require(binding->geometry);
    if ((geometry_model_header(model).flags & 120) >> 3 == 5 && (prev_part_idx == 0 || prev_part_idx == 4))
    {
        MODEL_TRANSFORM_RANGE model_transforms = binding->transforms;
        model_transform_rotation(&model_transforms, 0);
        model_transform_identity(&model_transforms.records[0]);
    }
    return prev_part_idx;
}

struct ANIMATION_INSTANCE **model_owner_animation_link(MODEL_BINDING *binding)
{
    XASSERT(binding);

    switch (binding->owner.kind)
    {
        case MODEL_OWNER_RIDER:
            return &binding->owner.actor.rider->motion.animation_instance;
        case MODEL_OWNER_BODY:
            return &binding->owner.actor.body->animation_instance;
        case MODEL_OWNER_AMBIENT:
            return &binding->owner.actor.ambient->animation_instance;
        default:
            XASSERT(0);
    }
}

ACTOR_SPATIAL *model_owner_spatial(const MODEL_BINDING *binding)
{
    XASSERT(binding);

    switch (binding->owner.kind)
    {
        case MODEL_OWNER_RIDER:
            return &binding->owner.actor.rider->motion.spatial;
        case MODEL_OWNER_BODY:
            return &binding->owner.actor.body->spatial;
        case MODEL_OWNER_AMBIENT:
            return &binding->owner.actor.ambient->spatial;
        case MODEL_OWNER_PASSING:
            return &binding->owner.actor.passing->spatial;
        case MODEL_OWNER_ARENA:
            return &binding->owner.actor.arena->spatial;
        case MODEL_OWNER_TRAFFIC:
        case MODEL_OWNER_ATTACHMENT:
            return NULL;
        default:
            XASSERT(0);
    }
}

ACTOR_DESCRIPTOR *model_owner_descriptor(const MODEL_BINDING *binding)
{
    XASSERT(binding);

    switch (binding->owner.kind)
    {
        case MODEL_OWNER_RIDER:
            return &binding->owner.actor.rider->motion.descriptor;
        case MODEL_OWNER_BODY:
            return &binding->owner.actor.body->descriptor;
        case MODEL_OWNER_AMBIENT:
            return &binding->owner.actor.ambient->descriptor;
        case MODEL_OWNER_PASSING:
            return &binding->owner.actor.passing->descriptor;
        case MODEL_OWNER_ARENA:
            return &binding->owner.actor.arena->descriptor;
        case MODEL_OWNER_TRAFFIC:
        case MODEL_OWNER_ATTACHMENT:
            return NULL;
        default:
            XASSERT(0);
    }
}

void model_bindings_reset_links(void)
{
    hd_models_reset();
    uint32 index;
    for (index = 0; index < AMBIENT_ACTOR_LIMIT; ++index)
    {
        memset(&ambient_actor_states[index].model, 0, sizeof(ambient_actor_states[index].model));
        ambient_actor_states[index].model.owner = (MODEL_OWNER){MODEL_OWNER_AMBIENT, {.ambient = &ambient_actor_states[index]}};
    }
    for (index = 0; index < PASSING_ACTOR_LIMIT; ++index)
    {
        memset(&passing_actor_states[index].model, 0, sizeof(passing_actor_states[index].model));
        passing_actor_states[index].model.owner = (MODEL_OWNER){MODEL_OWNER_PASSING, {.passing = &passing_actor_states[index]}};
    }
    for (index = 0; index < RIDER_ACTOR_LIMIT; ++index)
    {
        memset(&rider_actors[index].motion.model, 0, sizeof(rider_actors[index].motion.model));
        rider_actors[index].motion.model.owner = (MODEL_OWNER){MODEL_OWNER_RIDER, {.rider = &rider_actors[index]}};
    }
    for (index = 0; index < RIDER_ACTOR_LIMIT; ++index)
    {
        memset(&rider_body_states[index].model, 0, sizeof(rider_body_states[index].model));
        rider_body_states[index].model.owner = (MODEL_OWNER){MODEL_OWNER_BODY, {.body = &rider_body_states[index]}};
    }
    for (index = 0; index < ARENA_FORWARD_ACTOR_COUNT; ++index)
    {
        memset(&arena_forward_actors[index].model, 0, sizeof(arena_forward_actors[index].model));
        arena_forward_actors[index].model.owner = (MODEL_OWNER){MODEL_OWNER_ARENA, {.arena = &arena_forward_actors[index]}};
    }
    for (index = 0; index < ARENA_REVERSE_ACTOR_COUNT; ++index)
    {
        memset(&arena_reverse_actors[index].model, 0, sizeof(arena_reverse_actors[index].model));
        arena_reverse_actors[index].model.owner = (MODEL_OWNER){MODEL_OWNER_ARENA, {.arena = &arena_reverse_actors[index]}};
    }
    memset(attachment_model_bindings, 0, sizeof(attachment_model_bindings));
    for (index = 0; index < 8; ++index)
    {
        attachment_model_bindings[index].owner.kind = MODEL_OWNER_ATTACHMENT;
    }
    for (index = 0; index < TRAFFIC_ACTOR_LIMIT; ++index)
    {
        traffic_state.actor_control[index].render.model.owner = (MODEL_OWNER){MODEL_OWNER_TRAFFIC, {.traffic = &traffic_state.actor_control[index]}};
    }
}

void model_binding_clear(MODEL_BINDING *binding)
{
    XASSERT(binding);

    MODEL_OWNER owner = binding->owner;
    hd_model_retire(binding);
    *binding = (MODEL_BINDING){.owner = owner};
}

static MODEL_TRANSFORM shared_transform_records[MODEL_SHARED_TRANSFORM_COUNT];

struct MODEL_TRANSFORM_BUFFER
{
    HEAP_BLOCK *reservation;
    uint32 record_count;
    MODEL_TRANSFORM_BUFFER *next;
    MODEL_TRANSFORM records[];
};

static MODEL_TRANSFORM_BUFFER *model_transform_buffers;

static void buffer_release(MODEL_TRANSFORM_BUFFER *target)
{
    MODEL_TRANSFORM_BUFFER **link = &model_transform_buffers;
    while (*link)
    {
        MODEL_TRANSFORM_BUFFER *buffer = *link;
        if (buffer == target)
        {
            *link = buffer->next;
            free(buffer);
            return;
        }
        link = &buffer->next;
    }
}

void model_transform_buffers_reset(void)
{
    while (model_transform_buffers)
    {
        buffer_release(model_transform_buffers);
    }
}

MODEL_TRANSFORM_RANGE model_transform_buffer_create(uint32 record_count)
{
    MODEL_TRANSFORM_BUFFER *buffer;
    HEAP_BLOCK *reservation;
    XASSERT((uintptr)record_count <= (SIZE_MAX - sizeof(*buffer)) / sizeof(buffer->records[0]));

    XASSERT(record_count <= UINT32_MAX / 24u);

    reservation = heap_alloc(24 * record_count, 0);
    if (!reservation)
        return (MODEL_TRANSFORM_RANGE){0};
    buffer = malloc(sizeof(*buffer) + (uintptr)record_count * sizeof(buffer->records[0]));
    XASSERT(buffer);

    buffer->reservation = reservation;
    buffer->record_count = record_count;
    for (uint32 index = 0; index < record_count; ++index)
    {
        buffer->records[index].piece_provided = 0;
    }
    buffer->next = model_transform_buffers;
    model_transform_buffers = buffer;
    return (MODEL_TRANSFORM_RANGE){buffer->records, record_count, buffer};
}

uint32 model_release_transforms(MODEL_BINDING *binding)
{
    MODEL_TRANSFORM_BUFFER *buffer;
    uint32 release_status;
    FUNCTION_MARKER(0x8005D618, "RASHCDI.BIN");
    XASSERT(binding != NULL);
    XASSERT(binding);

    buffer = binding->transforms.allocation;
    XASSERT(!binding->transforms.records || buffer != NULL);
    XASSERT(!(binding->transforms.records && !buffer));

    release_status = heap_release(buffer ? buffer->reservation : NULL);
    buffer_release(buffer);
    binding->transforms = (MODEL_TRANSFORM_RANGE){0};
    return release_status;
}

MODEL_TRANSFORM_RANGE model_transform_shared_range(uint32 first_transform)
{
    XASSERT(first_transform < MODEL_SHARED_TRANSFORM_COUNT);

    return (MODEL_TRANSFORM_RANGE){shared_transform_records + first_transform, MODEL_SHARED_TRANSFORM_COUNT - first_transform, NULL};
}

uint32 model_transform_shared_index(const MODEL_TRANSFORM_RANGE *range)
{
    uint32 index;
    XASSERT(range != NULL);
    XASSERT(range);

    for (index = 0; index < MODEL_SHARED_TRANSFORM_COUNT; ++index)
    {
        if (range->records == &shared_transform_records[index])
            return index;
    }
    XASSERT(0);
}

void model_transform_shared_records_reset(void)
{
    memset(shared_transform_records, 0, sizeof(shared_transform_records));
}

const GEOMETRY_PIECE *model_transform_piece(const MODEL_TRANSFORM_RANGE *range, uint32 row)
{
    XASSERT(range && range->records && row < range->count);

    if (!range->records[row].piece_provided)
    {
        XASSERT(!range->allocation);

        return NULL;
    }
    return range->records[row].piece;
}

sint16 *model_transform_rotation(const MODEL_TRANSFORM_RANGE *range, uint32 row)
{
    XASSERT(range && range->records && row < range->count);

    return range->records[row].rotation;
}

void model_transform_set_piece(const MODEL_TRANSFORM_RANGE *range, uint32 row, const GEOMETRY_PIECE *piece)
{
    XASSERT(range && range->records && row < range->count);

    range->records[row].piece = piece;
    range->records[row].piece_provided = 1;
}

void model_transform_identity(MODEL_TRANSFORM *record)
{
    record->rotation[1] = 0;
    record->rotation[2] = 0;
    record->rotation[3] = 0;
    record->rotation[5] = 0;
    record->rotation[6] = 0;
    record->rotation[7] = 0;
    record->rotation[0] = 4096;
    record->rotation[4] = 4096;
    record->rotation[8] = 4096;
}

static void model_binding_retire_geometry(MODEL_BINDING *binding, GEOMETRY_FILE *file)
{
    if (binding->geometry && binding->geometry->file == file)
        binding->geometry = NULL;
}

static void model_piece_retire_geometry(MODEL_TRANSFORM *record, GEOMETRY_FILE *file)
{
    if (record->piece_provided && record->piece && record->piece->file == file)
        record->piece = NULL;
}

void model_geometry_file_retire(GEOMETRY_FILE *file)
{
    MODEL_TRANSFORM_BUFFER *buffer;
    uint32 index;
    for (index = 0; index < AMBIENT_ACTOR_LIMIT; ++index)
    {
        model_binding_retire_geometry(&ambient_actor_states[index].model, file);
    }
    for (index = 0; index < PASSING_ACTOR_LIMIT; ++index)
    {
        model_binding_retire_geometry(&passing_actor_states[index].model, file);
    }
    for (index = 0; index < RIDER_ACTOR_LIMIT; ++index)
    {
        model_binding_retire_geometry(&rider_actors[index].motion.model, file);
        model_binding_retire_geometry(&rider_body_states[index].model, file);
    }
    for (index = 0; index < ARENA_FORWARD_ACTOR_COUNT; ++index)
    {
        model_binding_retire_geometry(&arena_forward_actors[index].model, file);
    }
    for (index = 0; index < ARENA_REVERSE_ACTOR_COUNT; ++index)
    {
        model_binding_retire_geometry(&arena_reverse_actors[index].model, file);
    }
    for (index = 0; index < 8; ++index)
    {
        model_binding_retire_geometry(&attachment_model_bindings[index], file);
    }
    for (index = 0; index < TRAFFIC_ACTOR_LIMIT; ++index)
    {
        model_binding_retire_geometry(&traffic_state.actor_control[index].render.model, file);
        model_piece_retire_geometry(&traffic_state.transforms[index], file);
    }
    for (buffer = model_transform_buffers; buffer; buffer = buffer->next)
    {
        for (index = 0; index < buffer->record_count; ++index)
        {
            model_piece_retire_geometry(&buffer->records[index], file);
        }
    }
    for (index = 0; index < MODEL_SHARED_TRANSFORM_COUNT; ++index)
    {
        model_piece_retire_geometry(&shared_transform_records[index], file);
    }
}

uint32 model_update_lod(MODEL_BINDING *binding, uint32 players);

static const MODEL_LOD_RANGE rider_ranges[] = {
    {384,        -2147483647},
    {768,        256        },
    {1280,       640        },
    {2147483647, 1088       },
};

static const MODEL_LOD_RANGE vehicle_ranges[] = {
    {512,        -2147483647},
    {768,        448        },
    {960,        704        },
    {2147483647, 832        },
};

static const MODEL_LOD_RANGE scenery_ranges[] = {
    {1792,       -2147483647},
    {5760,       1600       },
    {2147483647, 5632       },
};

static const MODEL_LOD_RANGE paired_rider_ranges[] = {
    {1088,       -2147483647},
    {1472,       960        },
    {2147483647, 1344       },
};

const MODEL_LOD_PROFILE model_lod_profiles[4] = {
    {rider_ranges,        4},
    {vehicle_ranges,      4},
    {scenery_ranges,      3},
    {paired_rider_ranges, 3},
};

static const uint32 joint_masks[] = {0x1FFFF, 0x1FFFF, 0xDB6F, 0x129};

static const MODEL_LOD_RANGE *range_at(const MODEL_LOD_PROFILE *profile, uint32 index)
{
    XASSERT(profile && profile->ranges && index < profile->count);

    return &profile->ranges[index];
}

uint32 model_lod_joint_mask(uint32 index)
{
    XASSERT(index < sizeof(joint_masks) / sizeof(joint_masks[0]));

    return joint_masks[index];
}

uint32 model_update_lod(MODEL_BINDING *binding, uint32 players)
{
    XASSERT(binding);

    const GEOMETRY_MODEL *shape = binding->geometry;
    uint32 mode = (geometry_model_header(shape).flags & 0x78) >> 3;
    unsigned view_idx;
    sint32 selected_lod;
    FUNCTION_MARKER(0x800667C4, "RASHCDG.BIN");
    for (view_idx = 0; view_idx < players; ++view_idx)
    {
        XASSERT(view_idx < CAMERA_COUNT);

        const MODEL_LOD_PROFILE *ranges = binding->lod;
        sint32 index = (sint8)binding->lod_idx[view_idx];
        sint32 distance = binding->view_distance[view_idx];
        if (ranges)
        {
            GEOMETRY_CATALOGUE_ENTRY *descriptor = binding->catalogue;
            XASSERT(descriptor);

            sint32 last = descriptor->part_count - 1;
            if (index < last && ((sint32)((uint32)range_at(ranges, index)->farther)) < distance)
            {
                do
                {
                    ++index;
                } while (((sint32)((uint32)range_at(ranges, index)->farther)) < distance);
            }
            else if (index)
            {
                while (distance < ((sint32)((uint32)range_at(ranges, index)->nearer)))
                {
                    --index;
                }
            }
            if (index > last)
                index = last;
            binding->lod_idx[view_idx] = (uint8)index;
        }
    }

    selected_lod = (sint8)binding->lod_idx[0];
    if (players >= 2)
    {
        sint32 view1_lod = (sint8)binding->lod_idx[1];
        if (selected_lod >= view1_lod)
            selected_lod = view1_lod;
    }
    if (mode == 1 || mode == 4)
    {
        uint32 visible = 0;
        ANIMATION_INSTANCE *body;
        if (!selected_lod)
            visible = 1;
        else if (selected_lod == 1 && mode == 1)
        {
            const ACTOR_DESCRIPTOR *descriptor = model_owner_descriptor(binding);
            XASSERT(descriptor);

            if (((uint32)descriptor->state.tag & 0x1F) < players)
                visible = 1;
            else
            {
                uint32 action_flags;
                if ((uint32)descriptor->state.tag >> 5 == 1)
                {
                    XASSERT(binding->owner.kind == MODEL_OWNER_BODY);

                    action_flags = binding->owner.actor.body->action_flags;
                }
                else
                {
                    XASSERT(binding->owner.kind == MODEL_OWNER_RIDER);

                    action_flags = (uint8)binding->owner.actor.rider->contact.secondary_surface_result;
                }
                if (action_flags & 0x20)
                    visible = 1;
            }
        }
        body = *model_owner_animation_link(binding);
        XASSERT(body);

        body->joint_mask = model_lod_joint_mask((uint32)((mode == 4) ? (selected_lod + 1) : selected_lod));
        body->flags = body->flags & ~4 | 4 * visible;
    }
    {
        uint32 render_flags = binding->render_flags & 0xF7;
        binding->render_flags = ((uint8)render_flags);
        return render_flags;
    }
}

typedef struct MATERIAL_CHUNK_HEADER
{
    uint32 tag, bytes;
} MATERIAL_CHUNK_HEADER;

typedef struct MATERIAL_PAIR_HEADER
{
    MATERIAL_CHUNK_HEADER chunk;
    sint32 count;
} MATERIAL_PAIR_HEADER;

typedef struct MATERIAL_PAIR_ENTRY
{
    sint16 kind;
    uint16 retained_half, pair[2];
} MATERIAL_PAIR_ENTRY;

typedef struct MATERIAL_PALETTE_HEADER
{
    MATERIAL_CHUNK_HEADER chunk;
    sint16 next_clut;
    uint16 retained_half, width, height;
    uint32 retained_word;
} MATERIAL_PALETTE_HEADER;

typedef char material_chunk_wire_size[sizeof(MATERIAL_CHUNK_HEADER) == 8 ? 1 : -1];
typedef char material_pair_header_size[sizeof(MATERIAL_PAIR_HEADER) == 12 ? 1 : -1];
typedef char material_pair_entry_size[sizeof(MATERIAL_PAIR_ENTRY) == 8 ? 1 : -1];
typedef char material_palette_header_size[sizeof(MATERIAL_PALETTE_HEADER) == 20 ? 1 : -1];

MODEL_MATERIALS model_materials;

#pragma pack(push, 1)

typedef struct ROAD_TEXTURE_FILE_HEADER
{
    uint32 images[4], retained16[4], palettes[12];
} ROAD_TEXTURE_FILE_HEADER;

typedef struct EFFECT_TEXTURE_FILE_HEADER
{
    uint32 images[11], retained44[11], palettes[16];
} EFFECT_TEXTURE_FILE_HEADER;

#pragma pack(pop)

typedef char texture_file_table_layout[(sizeof(ROAD_TEXTURE_FILE_HEADER) == 80 && offsetof(ROAD_TEXTURE_FILE_HEADER, palettes) == 32 && sizeof(EFFECT_TEXTURE_FILE_HEADER) == 152 && offsetof(EFFECT_TEXTURE_FILE_HEADER, palettes) == 88) ? 1 : -1];

typedef struct EFFECT_TEXTURE_LAYOUT
{
    uint8 u, v;
    uint16 clut_count;
} EFFECT_TEXTURE_LAYOUT;

static const EFFECT_TEXTURE_LAYOUT effect_texture_layout[EFFECT_TEXTURE_COUNT] = {
    {0,  0,  1},
    {12, 64, 2},
    {0,  64, 4},
    {4,  0,  1},
    {24, 0,  1},
    {48, 64, 1},
    {32, 0,  1},
    {48, 0,  1},
    {4,  30, 1},
    {34, 64, 2},
    {12, 92, 1},
};

EFFECT_TEXTURE effect_textures[EFFECT_TEXTURE_COUNT];

static uint32 pattern_sample(void)
{
    uint32 timer_pattern = 0;
    uint32 nibble_idx;

    FUNCTION_MARKER(0x8005E930, "RASHCDI.BIN");
    for (nibble_idx = 0; nibble_idx < 4; ++nibble_idx)
    {
        timer_pattern <<= 4;
        while (!(timer_pattern & 2))
        {
            timer_pattern |= ((uint32)runtime_frame_sample() & 255) >> 6;
        }
    }
    return timer_pattern & 65535;
}

static uint32 load_surface(uint32 player_count)
{
    HEAP_BLOCK *reservation;
    uint32 pixel_bytes;
    uint8 *texture_pixels = NULL;
    const RESOURCE_TEXTURE_PLACEMENT *texture_layout;
    uint32 page_flags;
    uint32 texture_y;
    PSX_RECT rectangle;

    FUNCTION_MARKER(0x8005E4E8, "RASHCDI.BIN");
    {
        uint32 file_handle = data_file_open("DATA\\g_obj01.gtp");
        reservation = 0;
        pixel_bytes = UINT32_MAX;
        if (file_handle != UINT32_MAX)
        {
            DATA_FILE *file_record = &data_files[file_handle];
            reservation = heap_alloc(file_record->size, 0);
            if (reservation)
            {
                texture_pixels = malloc(file_record->size ? file_record->size : 1);
                XASSERT(texture_pixels);

                pixel_bytes = data_file_read(file_handle, texture_pixels, file_record->size);
            }
        }
        data_file_close(file_handle);
    }
    if ((sint32)pixel_bytes < 0)
    {
        free(texture_pixels);
        return 0xFFFFFFFF;
    }
    texture_layout = resource_texture_layout(player_count);
    rectangle.x = (uint16)(((uint32)texture_layout[8].page_flags & 15) << 6);
    page_flags = texture_layout[8].page_flags;
    texture_y = texture_layout[8].v;
    rectangle.w = 64;
    rectangle.h = 128;
    texture_y += 16 * (page_flags & 16);
    scene_render.material_v = texture_y;
    rectangle.y = (uint16)texture_y;
    gpu_upload_span(&rectangle, texture_pixels, pixel_bytes);
    heap_release(reservation);
    free(texture_pixels);
    scene_render.material_page = (uint16)((((uint16)rectangle.y) & 256) >> 4 | (((uint16)rectangle.x) & 1023) >> 6 | (rectangle.y & 512) << 2);
    return 0;
}

static uint32 load_rim(const char *path, uint32 player_count)
{
    MODEL_MATERIAL *material;
    HEAP_BLOCK *reservation;
    const RESOURCE_TEXTURE_PLACEMENT *texture_layout;
    uint32 material_idx;
    uint32 texture_slot;
    uint32 texture_v;
    uint8 *image_rectangle;
    PSX_RECT upload_rectangle;
    TEXTURE_IMAGE image;

    FUNCTION_MARKER(0x8005E6CC, "RASHCDI.BIN");
    XASSERT(!(model_materials.vehicle_count >= MODEL_VEHICLE_MATERIAL_COUNT));

    material = &model_materials.entries[MODEL_VEHICLE_MATERIAL_START + model_materials.vehicle_count];
    if (texture_image_load(path, &reservation, &image))
        return 0xFFFFFFFF;
    texture_layout = resource_texture_layout(player_count);
    material_idx = model_materials.vehicle_count;
    upload_rectangle.x = (uint16)((((uint32)texture_layout[14].page_flags & 15) << 6) + (16 * material_idx & 960));
    texture_slot = material_idx & 3;
    texture_v = 60 * texture_slot;
    upload_rectangle.y = (uint16)(texture_layout[14].v + 16 * (texture_layout[14].page_flags & 16) + texture_v);
    image_rectangle = image.pixels_rectangle;
    memcpy(&upload_rectangle.w, image_rectangle + 4, sizeof(upload_rectangle.w));
    memcpy(&upload_rectangle.h, image_rectangle + 6, sizeof(upload_rectangle.h));
    material->id = 255;
    material->slot = (uint8)texture_slot;
    material->u = 0;
    material->v = (uint8)texture_v;
    material->page = (uint16)((((uint16)upload_rectangle.y) & 256) >> 4 | (((uint16)upload_rectangle.x) & 1023) >> 6 | 128 | (upload_rectangle.y & 512) << 2);
    material->page_x = upload_rectangle.x;
    texture_image_upload(&image, &upload_rectangle, 0);
    model_materials.rim = material;
    model_materials.vehicle_count += 1;
    material->clut = 65535;
    heap_release(reservation);
    free(image.file);
    return 0;
}

static uint32 load_default_slots(uint32 players)
{
    sint32 index;
    sint32 limit;

    FUNCTION_MARKER(0x8005E848, "RASHCDI.BIN");
    model_materials.vehicle_count = 0;
    model_materials.pedestrian_count = 0;
    model_materials.next_clut = 0;
    for (index = 0; index < MODEL_VEHICLE_MATERIAL_COUNT; ++index)
    {
        model_materials.entries[MODEL_VEHICLE_MATERIAL_START + index].id = 255;
    }
    limit = players == 1 ? MODEL_PEDESTRIAN_MATERIAL_COUNT : 0;
    for (index = 0; index < limit; ++index)
    {
        model_materials.entries[MODEL_PEDESTRIAN_MATERIAL_START + index].id = 255;
    }
    model_materials.entries[0].id = 255;
    model_materials.entries[1].id = 255;
    return load_rim("DATA\\RimA1.tim", players);
}

uint32 model_material_load_defaults(void)
{
    FUNCTION_MARKER(0x8005D9EC, "RASHCDI.BIN");
    load_default_slots(cur_session->player_count);
    return load_surface(cur_session->player_count);
}

uint32 model_material_generate_pattern(uint32 players)
{
    uint32 pixels[8] = {0};
    PSX_RECT rectangle;
    const RESOURCE_TEXTURE_PLACEMENT *table = resource_texture_layout(players);
    uint32 row;
    uint32 column;
    uint32 index;
    uint32 flags;

    FUNCTION_MARKER(0x8005E9A0, "RASHCDI.BIN");
    rectangle.h = 8;
    rectangle.w = 2;
    rectangle.y = (sint16)(table[21].v + 16 * (table[21].page_flags & 16) + 2);
    for (row = 0; row < 4; ++row)
    {
        for (column = 0; column < 24; ++column)
        {
            rectangle.x = (sint16)(((table[21].page_flags & 15) << 6) + 8 + 2 * column);
            for (index = 0; index < 4; ++index)
            {
                pixels[index] = pattern_sample() << 16 | 0x1111;
            }
            for (index = 4; index < 8; ++index)
            {
                pixels[index] = pattern_sample() | 0x11110000;
            }
            LoadImagePSX(&rectangle, pixels);
        }
        rectangle.y = (sint16)(rectangle.y + 8);
    }
    pixels[0] = 0x10000;
    pixels[1] = 0x6F7B739C;
    for (index = 2; index < 8; ++index)
    {
        pixels[index] = 0;
    }
    rectangle.x = (sint16)((((uint32)table[21].page_flags & 15) << 6) + 16);
    flags = table[21].page_flags;
    rectangle.w = 16;
    rectangle.h = 1;
    rectangle.y = (sint16)(table[21].v + 16 * (flags & 16));
    return LoadImagePSX(&rectangle, pixels);
}

static void load_geometry_pairs(const uint8 *chunk_data, uint32 chunk_bytes)
{
    sint32 pair_count;
    uint32 pair_idx;
    const MATERIAL_PAIR_ENTRY *pair_entry;
    uint32 geometry_kind;
    uint32 pair_word_idx;

    FUNCTION_MARKER(0x8005BDAC, "RASHCDI.BIN");
    XASSERT(chunk_bytes >= 12u);

    pair_count = ((const MATERIAL_PAIR_HEADER *)chunk_data)->count;
    XASSERT(pair_count <= 0 || (uint32)pair_count <= (chunk_bytes - 12u) / 8u);

    for (pair_idx = 0; (sint32)pair_idx < pair_count; ++pair_idx)
    {
        pair_entry = (const MATERIAL_PAIR_ENTRY *)(chunk_data + 12) + pair_idx;
        geometry_kind = pair_entry->kind;
        XASSERT(geometry_kind < GEOMETRY_KIND_COUNT);

        pair_word_idx = 2 * pair_idx + geometry_selection.groups[geometry_kind].pair_base;
        if (pair_word_idx < GEOMETRY_PAIR_WORDS)
            geometry_selection.pairs[pair_word_idx] = pair_entry->pair[0];
        else if (pair_word_idx == 94)
            geometry_selection.unused_map0_slot_word = geometry_selection.unused_map0_slot_word & 0xFFFF0000 | pair_entry->pair[0];
        else if (pair_word_idx == 96)
            geometry_selection.maps[1].capacity = geometry_selection.maps[1].capacity & 0xFFFF0000 | pair_entry->pair[0];
        else
            XASSERT(0);
        pair_word_idx = 2 * pair_idx + geometry_selection.groups[((uint32)pair_entry->kind)].pair_base;
        if (pair_word_idx < GEOMETRY_PAIR_WORDS)
        {
            XASSERT(pair_word_idx + 1u < GEOMETRY_PAIR_WORDS);

            geometry_selection.pairs[pair_word_idx + 1] = pair_entry->pair[1];
        }
        else if (pair_word_idx == 94)
            geometry_selection.unused_map0_slot_word = geometry_selection.unused_map0_slot_word & 0x0000FFFF | (uint32)pair_entry->pair[1] << 16;
        else if (pair_word_idx == 96)
            geometry_selection.maps[1].capacity = geometry_selection.maps[1].capacity & 0x0000FFFF | (uint32)pair_entry->pair[1] << 16;
        else
            XASSERT(0);
        geometry_kind = pair_entry->kind;
        geometry_selection.groups[geometry_kind].count = (uint16)(geometry_selection.groups[geometry_kind].count + 1);
    }
}

static uint32 load_palette_bank(const uint8 *palette_chunk, uint32 chunk_bytes)
{
    PSX_RECT rectangle;
    uint32 player_count;

    FUNCTION_MARKER(0x8005DA38, "RASHCDI.BIN");
    XASSERT(chunk_bytes >= 20u);

    const MATERIAL_PALETTE_HEADER *palette_header = (const MATERIAL_PALETTE_HEADER *)palette_chunk;
    rectangle.w = palette_header->width;
    rectangle.h = palette_header->height;
    player_count = cur_session->player_count;
    rectangle.y = (uint16)(512 - rectangle.h);
    rectangle.x = (uint16)(resource_clut_layout(player_count)[14].x + 640);
    gpu_upload_span(&rectangle, palette_chunk + 20, chunk_bytes - 20);
    model_materials.next_clut = palette_header->next_clut;
    return 0;
}

static uint32 upload_palette(const uint8 palette_pixels[256], uint32 clut_idx)
{
    PSX_RECT rectangle;
    const RESOURCE_CLUT_PLACEMENT *layout;
    uint32 column_offset;

    FUNCTION_MARKER(0x8005DAD0, "RASHCDI.BIN");
    if (clut_idx == 0xFFFFFFFF)
    {
        clut_idx = model_materials.next_clut;
        model_materials.next_clut = clut_idx + 1;
    }
    rectangle.w = 128;
    rectangle.h = 1;
    layout = resource_clut_layout(cur_session->player_count);
    column_offset = (uint32)((uint32)layout[14].columns ? (sint32)clut_idx % (sint32)(uint32)layout[14].columns : (sint32)clut_idx) * layout[14].column_stride;
    rectangle.y = (uint16)(511 - (sint32)clut_idx / 3);
    rectangle.x = (uint16)(layout[14].x + column_offset + 640);
    gpu_upload_span(&rectangle, palette_pixels, 256);
    return clut_idx;
}

static uint32 load_rider_palettes(const uint8 *palette_chunk, uint32 chunk_bytes)
{
    uint32 player_idx = 0;
    uint32 next_clut;
    const uint8 *palette_pixels;
    uint32 rider_group;
    uint32 variant_idx;
    const uint8 *palette;
    uint32 palette_offset;
    uint32 palette_idx;
    sint32 rider_id;

    FUNCTION_MARKER(0x8005DBB8, "RASHCDI.BIN");
    XASSERT(chunk_bytes >= 20u);

    uint32 pixel_bytes = chunk_bytes - 20;
    next_clut = model_materials.next_clut;
    model_materials.rider_clut_base[1] = 255;
    model_materials.rider_clut_base[0] = 255;
    palette_pixels = palette_chunk + 20;
    if (cur_session->player_count)
    {
        do
        {
            XASSERT(player_idx < 2u);

            rider_id = cur_session->rider[player_idx];
            rider_group = 0;
            if (rider_id >= 9)
                rider_group = (uint32)rider_id - 9 < 9 ? 1 : 2;
            if (rider_group != 2)
            {
                variant_idx = player_idx;
                if (cur_session->player_count != 2)
                    variant_idx = ((sint8)player_profiles[player_idx].vehicle_variant);
                palette_offset = rider_group == 1 ? (6 * variant_idx + 3) << 8 : 1536 * variant_idx;
                XASSERT(palette_offset <= pixel_bytes && pixel_bytes - palette_offset >= 768u);

                palette = palette_pixels + palette_offset;
                for (palette_idx = 0; palette_idx < 3; ++palette_idx)
                {
                    upload_palette(palette, next_clut);
                    ++next_clut;
                    palette += 256;
                }
                model_materials.rider_clut_base[player_idx] = (uint8)(next_clut - 3);
            }
            model_materials.next_clut = next_clut;
            ++player_idx;
        } while (player_idx < cur_session->player_count);
    }
    XASSERT(pixel_bytes >= 5376u);

    palette = palette_pixels + 4608;
    for (palette_idx = 0; palette_idx < 3; ++palette_idx)
    {
        upload_palette(palette, 43 + palette_idx);
        palette += 256;
    }
    return 0;
}

uint32 model_material_load_texture(uint8 *texture_chunk, uint32 chunk_bytes)
{
    uint32 texture_kind;
    uint32 player_count;
    const RESOURCE_TEXTURE_PLACEMENT *texture_layout;
    const RESOURCE_CLUT_PLACEMENT *clut_layout;
    uint32 material_count;
    uint32 material_idx;
    uint32 material_id;
    uint16 material_id_field;
    MODEL_MATERIAL *material;
    uint32 page_flags;
    uint32 texture_slot;
    uint32 clut_idx;
    uint32 vram_x;
    uint32 vram_y;
    PSX_RECT upload_rectangle;
    TEXTURE_IMAGE image;

    FUNCTION_MARKER(0x8005DDB8, "RASHCDI.BIN");
    XASSERT(texture_chunk && chunk_bytes >= 13u);

    texture_kind = (uint8)(*((const uint8 *)(texture_chunk + 12)));
    player_count = cur_session->player_count;
    texture_layout = resource_texture_layout(player_count);
    clut_layout = resource_clut_layout(player_count);
    if (texture_kind >= 1 && texture_kind <= 3)
    {
        material_count = model_materials.vehicle_count;
        if ((sint32)material_count > 0)
        {
            XASSERT(chunk_bytes >= 18u);

            memcpy(&material_id_field, texture_chunk + 16, sizeof(material_id_field));
            material_id = material_id_field;
            for (material_idx = 0; (sint32)material_idx < (sint32)material_count; ++material_idx)
            {
                uint32 existing_id = model_materials.entries[MODEL_VEHICLE_MATERIAL_START + material_idx].id;
                if (existing_id == material_id)
                    return existing_id;
            }
        }
        material_count = model_materials.vehicle_count;
        if ((sint32)material_count >= MODEL_VEHICLE_MATERIAL_COUNT)
            return material_count << 1;
        material = &model_materials.entries[MODEL_VEHICLE_MATERIAL_START + material_count];
        texture_image_read(&image, texture_chunk, chunk_bytes, 24);
        texture_slot = model_materials.vehicle_count & 3;
        upload_rectangle.x = (uint16)((((uint32)texture_layout[14].page_flags & 15) << 6) + (model_materials.vehicle_count << 4 & 960));
        page_flags = texture_layout[14].page_flags;
        upload_rectangle.w = 64;
        upload_rectangle.h = 60;
        upload_rectangle.y = (uint16)(texture_layout[14].v + 16 * (page_flags & 16) + 60 * texture_slot);
        material->id = (uint8)(*((const uint8 *)(texture_chunk + 16)));
        material->slot = (uint8)texture_slot;
        material->u = 0;
        material->v = (uint8)(60 * texture_slot);
        material->page = (uint16)((((uint16)upload_rectangle.y) & 256) >> 4 | (((uint16)upload_rectangle.x) & 1023) >> 6 | 128 | (upload_rectangle.y & 512) << 2);
        material->page_x = upload_rectangle.x;
        texture_image_upload(&image, &upload_rectangle, 0);
        ++model_materials.vehicle_count;
        clut_idx = (uint32)material->id == 116 ? 47 : (uint32)material->id == 149 ? 46 : (uint32)material->id == 151 ? 41 : model_materials.next_clut;
        vram_x = (uint16)clut_layout[14].x + (uint32)((uint32)clut_layout[14].columns ? (sint32)clut_idx % (sint32)(uint32)clut_layout[14].columns : (sint32)clut_idx) * clut_layout[14].column_stride + 640;
        vram_y = 511 - (sint32)clut_idx / 3;
        upload_rectangle.w = 128;
        upload_rectangle.h = 1;
        upload_rectangle.y = (uint16)vram_y;
        upload_rectangle.x = (uint16)vram_x;
        material->clut = (uint16)(vram_y << 6 | vram_x >> 4 & 63);
        if (clut_idx - 46 < 2 || clut_idx == 41)
            texture_image_upload(&image, &upload_rectangle, 1);
    }
    else if (texture_kind == 4)
    {
        material_count = model_materials.pedestrian_count;
        if ((sint32)material_count > 0)
        {
            XASSERT(chunk_bytes >= 18u);

            memcpy(&material_id_field, texture_chunk + 16, sizeof(material_id_field));
            material_id = material_id_field;
            for (material_idx = 0; (sint32)material_idx < (sint32)material_count; ++material_idx)
            {
                uint32 existing_id = model_materials.entries[MODEL_PEDESTRIAN_MATERIAL_START + material_idx].id;
                if (existing_id == material_id)
                    return existing_id;
            }
        }
        material_count = model_materials.pedestrian_count;
        if ((sint32)material_count >= (player_count == 1 ? MODEL_PEDESTRIAN_MATERIAL_COUNT : 0))
            return material_count << 1;
        material = &model_materials.entries[MODEL_PEDESTRIAN_MATERIAL_START + material_count];
        texture_image_read(&image, texture_chunk, chunk_bytes, 24);
        material_count = model_materials.pedestrian_count;
        texture_slot = material_count & 7;
        upload_rectangle.x = (uint16)((((uint32)texture_layout[11].page_flags & 15) << 6) + (material_count << 3 & 960) + 32 * (material_count & 1));
        page_flags = texture_layout[11].page_flags;
        upload_rectangle.w = 32;
        upload_rectangle.h = 64;
        upload_rectangle.y = (uint16)(texture_layout[11].v + 16 * (page_flags & 16) + ((texture_slot >> 1) << 6));
        material->id = (uint8)(*((const uint8 *)(texture_chunk + 16)));
        material->slot = (uint8)texture_slot;
        material->u = (uint8)((material_count & 1) << 6);
        material->v = (uint8)((texture_slot >> 1) << 6);
        material->page = (uint16)((((uint16)upload_rectangle.y) & 256) >> 4 | (((uint16)upload_rectangle.x) & 1023) >> 6 | 128 | (upload_rectangle.y & 512) << 2);
        material->page_x = upload_rectangle.x;
        texture_image_upload(&image, &upload_rectangle, 0);
        model_materials.pedestrian_count += 1;
        vram_x = (uint16)clut_layout[14].x + (uint32)((uint32)clut_layout[14].columns ? (sint32)model_materials.next_clut % (sint32)(uint32)clut_layout[14].columns : (sint32)model_materials.next_clut) * clut_layout[14].column_stride + 640;
        vram_y = 511 - (sint32)model_materials.next_clut / 3;
        upload_rectangle.w = 128;
        upload_rectangle.h = 1;
        upload_rectangle.y = (uint16)vram_y;
        upload_rectangle.x = (uint16)vram_x;
        material->clut = (uint16)(vram_y << 6 | vram_x >> 4 & 63);
        texture_image_upload(&image, &upload_rectangle, 1);
        ++model_materials.next_clut;
    }
    else if (texture_kind == 5 || texture_kind == 6)
    {
        XASSERT(chunk_bytes >= 24u);

        const RESOURCE_TEXTURE_PLACEMENT *placement = &texture_layout[texture_kind == 5 ? 17 : 4];

        vram_x = ((uint32)placement->page_flags & 15) << 6;
        upload_rectangle.x = (uint16)vram_x;
        vram_y = placement->v + 16 * (placement->page_flags & 16);
        upload_rectangle.w = 64;
        upload_rectangle.h = texture_kind == 5 ? 32 : 192;
        upload_rectangle.y = (uint16)vram_y;
        material = &model_materials.entries[texture_kind == 5 ? 0 : 1];
        material->id = (uint8)(*((const uint8 *)(texture_chunk + 16)));
        material->page = (uint16)((vram_y & 256) >> 4 | vram_x >> 6 | (vram_y & 512) << 2);
        material->slot = 0;
        material->u = (uint8)(4 * placement->u_words);
        material->v = placement->v;
        material->page_x = (uint16)vram_x;
        material->layout = (uint16)(material->layout & 0xE004 | (material->v + 16 * ((uint32)placement->page_flags & 16) + (texture_kind == 5 ? 31 : 191) & 511) << 4 | 14);
        gpu_upload_span(&upload_rectangle, texture_chunk + 24, chunk_bytes - 24);
    }
    return DrawSync(0);
}

uint32 model_material_load_chunks(uint8 *chunk_data, sint32 chunk_bytes)
{
    uint32 chunk_offset = 0;
    FUNCTION_MARKER(0x8005C920, "RASHCDI.BIN");
    if (chunk_bytes <= 0)
        return 0;
    XASSERT(chunk_data && !((uintptr)chunk_data & 3u));

    do
    {
        uint32 remaining_bytes = chunk_bytes - chunk_offset;
        XASSERT(remaining_bytes >= 8u);

        const MATERIAL_CHUNK_HEADER *header = (const MATERIAL_CHUNK_HEADER *)(chunk_data + chunk_offset);
        uint32 tag = header->tag;
        uint32 chunk_length = header->bytes;
        XASSERT(chunk_length >= 8u && chunk_length <= remaining_bytes);

        if (tag == 0x504B5443)
            load_geometry_pairs(chunk_data + chunk_offset, chunk_length);
        else if (tag == 0x50424E4B)
            load_palette_bank(chunk_data + chunk_offset, chunk_length);
        else if (tag == 0x504C5354)
            load_rider_palettes(chunk_data + chunk_offset, chunk_length);
        else if (tag == 0x5443454C)
            model_material_load_texture(chunk_data + chunk_offset, remaining_bytes);
        chunk_offset += chunk_length;
        XASSERT(chunk_offset == (uint32)chunk_bytes || !(chunk_offset & 3u));

    } while (chunk_offset < (uint32)chunk_bytes);
    return 0;
}

sint32 model_material_index(uint32 id)
{
    sint32 index;

    for (index = 0; index < MODEL_MATERIAL_COUNT; ++index)
    {
        if (model_materials.entries[index].id == id)
            return index;
    }
    return -1;
}

uint32 model_material_rider_clut_base(uint32 player)
{
    FUNCTION_MARKER(0x8005DD9C, "RASHCDI.BIN");
    return model_materials.rider_clut_base[player];
}

uint32 road_textures_load(uint8 *texture_file, uint32 file_bytes)
{
    uint32 player_count;
    const RESOURCE_TEXTURE_PLACEMENT *texture_layout;
    uint32 index;
    uint8 *pixel_data;
    uint32 image_offset;
    uint8 *pixel_rect;
    uint32 page_flags;
    const RESOURCE_CLUT_PLACEMENT *clut_layout;
    uint32 clut_row;
    uint32 clut_column_offset;
    PSX_RECT rectangle;
    TEXTURE_IMAGE texture_image;
    sint32 layout_kind;

    static const uint8 clut_layout_types[ROAD_CLUT_COUNT] = {7, 5, 5, 7, 7, 5, 5, 7, 7, 5, 5, 7};

    FUNCTION_MARKER(0x80061D18, "RASHCDI.BIN");
    XASSERT(texture_file && file_bytes >= 80u);

    const ROAD_TEXTURE_FILE_HEADER *file_header = (const ROAD_TEXTURE_FILE_HEADER *)texture_file;
    player_count = cur_session->player_count;
    texture_layout = resource_texture_layout(player_count);
    for (index = 0; index < 4; ++index)
    {
        image_offset = file_header->images[index];
        XASSERT(image_offset >= 80u && image_offset <= file_bytes);

        pixel_data = texture_file + image_offset;
        texture_image_read(&texture_image, texture_file, file_bytes, image_offset);
        if (index != 3)
        {
            rectangle.x = (uint16)(((uint32)texture_layout[7 - index].page_flags & 15) << 6);
            rectangle.y = (uint16)(texture_layout[7 - index].v + 16 * (texture_layout[7 - index].page_flags & 16));
            pixel_rect = texture_image.pixels_rectangle;
            memcpy(&rectangle.w, pixel_rect + 4, sizeof(rectangle.w));
            memcpy(&rectangle.h, pixel_rect + 6, sizeof(rectangle.h));
            texture_image_upload(&texture_image, &rectangle, 0);
            if (!index)
                scene_render.road_texture_page = (uint16)((((uint16)rectangle.y) & 256) >> 4 | (((uint16)rectangle.x) & 1023) >> 6 | (rectangle.y & 512) << 2);
        }
    }
    for (index = 0; index < ROAD_CLUT_COUNT; ++index)
    {
        image_offset = file_header->palettes[index];
        XASSERT(image_offset >= 80u && image_offset <= file_bytes);

        pixel_data = texture_file + image_offset;
        layout_kind = clut_layout_types[index];
        clut_layout = &resource_clut_layout(player_count)[layout_kind];
        clut_column_offset = (uint32)clut_layout->columns ? index % (uint32)clut_layout->columns : index;
        clut_column_offset *= clut_layout->column_stride;
        rectangle.x = (uint16)((((uint32)texture_layout[layout_kind].page_flags & 15) << 6) + clut_layout->x + clut_column_offset);
        layout_kind = clut_layout_types[index];
        clut_layout = &resource_clut_layout(player_count)[layout_kind];
        clut_row = (uint32)clut_layout->columns ? index / (uint32)clut_layout->columns : 0xFFFFFFFF;
        page_flags = texture_layout[layout_kind].page_flags;
        rectangle.w = 16;
        rectangle.h = 1;
        rectangle.y = (uint16)(16 * (page_flags & 16) + clut_layout->y + clut_row);
        gpu_upload_span(&rectangle, pixel_data, file_bytes - image_offset);
        scene_render.road_clut[index] = (uint16)((uint32)rectangle.y << 6 | ((uint16)rectangle.x) >> 4 & 63);
    }
    return 0;
}

uint32 effect_textures_load(uint8 *texture_file, uint32 file_bytes)
{
    uint16 height_sample;
    uint32 player_count;
    const RESOURCE_TEXTURE_PLACEMENT *texture_layout;
    uint32 sprite_idx;
    uint32 clut_index = 0;
    uint8 *pixel_data;
    uint32 image_offset;
    uint8 *pixel_rect;
    EFFECT_TEXTURE *effect_texture;
    const EFFECT_TEXTURE_LAYOUT *sprite_layout;
    uint32 page_flags;
    uint32 palette_idx;
    const RESOURCE_CLUT_PLACEMENT *clut_layout;
    uint32 clut_column_offset;
    uint32 clut_row;
    PSX_RECT rectangle;
    TEXTURE_IMAGE texture_image;
    uint32 fence_pixels[16] = {0};

    FUNCTION_MARKER(0x80061FAC, "RASHCDI.BIN");
    XASSERT(texture_file && file_bytes >= 152u);

    const EFFECT_TEXTURE_FILE_HEADER *file_header = (const EFFECT_TEXTURE_FILE_HEADER *)texture_file;
    player_count = cur_session->player_count;
    texture_layout = resource_texture_layout(player_count);
    for (sprite_idx = 0; sprite_idx < 11; ++sprite_idx)
    {
        image_offset = file_header->images[sprite_idx];
        XASSERT(image_offset >= 152u && image_offset <= file_bytes);

        pixel_data = texture_file + image_offset;
        effect_texture = &effect_textures[sprite_idx];
        texture_image_read(&texture_image, texture_file, file_bytes, image_offset);
        sprite_layout = &effect_texture_layout[sprite_idx];
        rectangle.x = (uint16)(sprite_layout->u + (((uint32)texture_layout[13].page_flags & 15) << 6));
        rectangle.y = (uint16)(sprite_layout->v + texture_layout[13].v + 16 * (texture_layout[13].page_flags & 16));
        pixel_rect = texture_image.pixels_rectangle;
        memcpy(&rectangle.w, pixel_rect + 4, sizeof(rectangle.w));
        memcpy(&rectangle.h, pixel_rect + 6, sizeof(rectangle.h));
        effect_texture->u = 4 * sprite_layout->u;
        effect_texture->v = 16 * (texture_layout[13].page_flags & 16) + texture_layout[13].v + sprite_layout->v;
        effect_texture->w = (uint32)((sint16)((uint16)rectangle.w)) << 2;
        memcpy(&height_sample, pixel_rect + 6, sizeof(height_sample));
        effect_texture->h = ((sint16)height_sample);
        texture_image_upload(&texture_image, &rectangle, 0);
        effect_texture->tpage = (uint16)((((uint16)rectangle.y) & 256) >> 4 | (((uint16)rectangle.x) & 1023) >> 6 | (sprite_idx ? 0 : 64) | (rectangle.y & 512) << 2);
        effect_texture->clut_count = sprite_layout->clut_count;
        for (palette_idx = 0; palette_idx < effect_texture->clut_count; ++palette_idx)
        {
            image_offset = file_header->palettes[clut_index];
            XASSERT(image_offset >= 152u && image_offset <= file_bytes);

            pixel_data = texture_file + image_offset;
            clut_layout = resource_clut_layout(player_count);
            clut_column_offset = (uint32)clut_layout[13].columns ? clut_index % (uint32)clut_layout[13].columns : clut_index;
            clut_column_offset *= clut_layout[13].column_stride;
            rectangle.x = (uint16)((((uint32)texture_layout[13].page_flags & 15) << 6) + clut_layout[13].x + clut_column_offset);
            clut_row = (uint32)clut_layout[13].columns ? clut_index / (uint32)clut_layout[13].columns : 0xFFFFFFFF;
            page_flags = texture_layout[13].page_flags;
            rectangle.w = 16;
            ++clut_index;
            rectangle.h = 1;
            rectangle.y = (uint16)(16 * (page_flags & 16) + clut_layout[13].y + clut_row);
            gpu_upload_span(&rectangle, pixel_data, file_bytes - image_offset);
            effect_texture->clut[palette_idx] = (uint16)((uint32)rectangle.y << 6 | ((uint16)rectangle.x) >> 4 & 63);
        }
    }
    packet_queue.fence_rect.x = (sint16)((((uint32)texture_layout[13].page_flags & 15) << 6) + 12);
    page_flags = texture_layout[13].page_flags;
    uint32 fence_v = texture_layout[13].v;
    packet_queue.fence_rect.w = (sint16)32;
    packet_queue.fence_rect.h = (sint16)1;
    packet_queue.fence_rect.y = (sint16)(fence_v + 16 * (page_flags & 16) + 120);
    return LoadImagePSX(&packet_queue.fence_rect, fence_pixels);
}

/* Initial materials for the 21 BODY geometry variants */
const uint8 body_initial_materials[21] = {1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 4, 51, 51, 51, 52, 52, 52, 56, 56, 56};

ACTOR_RENDER_QUEUE actor_render_queue;

enum
{
    MODEL_MATRIX_COUNT = 7,
    MODEL_VIEW_MATRIX = 1,
    MODEL_ROOT_MATRIX = 2
};

enum
{
    MODEL_NORMAL_SHADE_CAPACITY = 200
};

typedef struct MODEL_MATRIX_STACK
{
    MATRIX entries[MODEL_MATRIX_COUNT];
    sint32 top;
    uint32 player_index;
} MODEL_MATRIX_STACK;

typedef struct MODEL_POSE_PROGRAM
{
    uint8 command_offset, first_run_count, run_count;
} MODEL_POSE_PROGRAM;

static const uint32 model_pose_commands[49] = {
    0x00840401, 0x01082514, 0x018C4401, 0x02106441, 0x02946801, 0x0318A514, 0x039CC514, 0x001C6043, 0x04206C01, 0x04A50514, 0x05292514, 0x0028C0C3, 0x05AC0801, 0x06316514, 0x06B58554, 0x07380C01, 0x07BDC514, 0x0841E594, 0x00840401, 0x01082514, 0x018C4401, 0x02906401, 0x03148554, 0x04186801, 0x049CC5D4, 0x05A00801, 0x06250554, 0x07280C01, 0x07AD4594, 0x01840401, 0x02882441, 0x040C28C1, 0x00840401, 0x01882554, 0x020C0841, 0x02900C41, 0x01141001, 0x00840401, 0x01882554, 0x020C0841, 0x01100C01, 0x00840441, 0x01080801, 0x00840514, 0x01082514, 0x018C4554, 0x00840514, 0x01082554, 0x00000000,
};

static const MODEL_POSE_PROGRAM model_pose_programs[8] = {
    {0,  7,  3},
    {18, 11, 1},
    {29, 3,  1},
    {32, 5,  1},
    {37, 4,  1},
    {41, 2,  1},
    {43, 3,  1},
    {46, 2,  1},
};

const uint32 *model_render_program(uint32 kind, uint32 pieces, uint32 *first_run, uint32 *runs)
{
    uint32 mode;
    if (kind == 1 || kind == 4)
    {
        if (pieces == 12)
            mode = 1;
        else if (pieces == 17)
            mode = 0;
        else if (pieces == 4)
            mode = 2;
        else
            return NULL;
    }
    else if (kind == 2)
    {
        if (pieces >= 5)
            mode = 4 - (pieces >= 6);
        else if (pieces != 1)
            mode = 5;
        else
            return NULL;
    }
    else if (kind == 3 || kind == 5 || kind == 6)
    {
        if (pieces == 4)
            mode = 6;
        else if (pieces == 3)
            mode = 7;
        else
            return NULL;
    }
    else
        return NULL;
    *first_run = model_pose_programs[mode].first_run_count;
    *runs = model_pose_programs[mode].run_count;
    return model_pose_commands + model_pose_programs[mode].command_offset;
}

static void copy_words(void *output, const void *input, uint32 count);
static void copy_rotation(void *output, const MODEL_TRANSFORM_RANGE *range, uint32 row);
static uint32 clear_player_visibility(MODEL_BINDING *binding, uint32 player_index);
static void rotate_view_vector(const uint32 matrix_words[5], const sint16 input[3], sint32 output[3]);
uint32 model_prepare_view(MODEL_BINDING *binding, uint32 player_index);
static void read_origin(const MODEL_BINDING *binding, sint32 output[3]);
const uint8 *model_render_attachment(const MODEL_BINDING *binding);
sint32 model_rotation_from_angles(sint32 pitch, sint32 yaw, sint32 roll, sint16 output[9]);
static void model_prepare_child_basis(MODEL_MATRIX_STACK *stack, MODEL_BINDING *binding, uint32 child_index);
static void model_run_pose_program(MODEL_MATRIX_STACK *stack, uint32 mode, MODEL_BINDING *binding);
static void model_prepare_object_pose(MODEL_MATRIX_STACK *stack, MODEL_BINDING *binding);
static void model_prepare_actor_pose(MODEL_MATRIX_STACK *stack, MODEL_BINDING *binding);
static void model_prepare_bike_parts(MODEL_MATRIX_STACK *stack, MODEL_BINDING *binding);
static void model_prepare_bike_pose(MODEL_MATRIX_STACK *stack, MODEL_BINDING *binding);
static uint32 model_palette_command(uint32 index);
static uint32 model_vertex_shade(const GEOMETRY_MODEL *mapping, uint32 vertex_index, const uint8 *normal_shades, uint32 normal_shade_count);

const ACTOR_SPATIAL *model_shadow_plane(const MODEL_BINDING *binding, const sint32 **position, const sint16 **direction)
{
    const MODEL_BINDING *parent = binding->parent;
    const ACTOR_SPATIAL *spatial = model_owner_spatial(parent ? parent : binding);
    XASSERT(spatial);
    if (!spatial)
        return NULL;
    *position = spatial->collision.origin.values;
    *direction = spatial->collision.basis.values + 3;
    if (!parent)
    {
        uint32 kind = (geometry_model_header(binding->geometry).flags & 0x78u) >> 3;
        if (kind == 3)
            *position = spatial->position.values;
        else if (kind == 1 || kind == 4)
        {
            uint32 state;
            XASSERT(binding->owner.kind == MODEL_OWNER_BODY || binding->owner.kind == MODEL_OWNER_AMBIENT);
            if (binding->owner.kind == MODEL_OWNER_BODY)
                state = binding->owner.actor.body->flags;
            else if (binding->owner.kind == MODEL_OWNER_AMBIENT)
                state = binding->owner.actor.ambient->flags;
            else
            {
                XASSERT(0);
                return NULL;
            }
            if (!(state & 0x40000000u))
                *position = spatial->position.values;
        }
    }
    return spatial;
}

static void draw_model(MODEL_BINDING *binding, uint32 player_index, const uint8 *normal_shades, uint32 normal_shade_count);
static uint32 model_draw_tree(MODEL_BINDING *binding, uint32 player_index);
void scene_queue_draw_models(uint32 owner, uint32 player_index);

static void copy_words(void *output, const void *input, uint32 count)
{
    uint32 index;
    const uint8 *input_bytes = input;
    uint8 *output_bytes = output;

    for (index = 0; index != count; ++index)
    {
        uint32 value;
        memcpy(&value, input_bytes + sizeof(uint32) * index, sizeof(value));
        memcpy(output_bytes + sizeof(uint32) * index, &value, sizeof(value));
    }
}

static void copy_rotation(void *output, const MODEL_TRANSFORM_RANGE *range, uint32 row)
{
    memcpy(output, model_transform_rotation(range, row), 18);
}

static uint32 clear_player_visibility(MODEL_BINDING *binding, uint32 player_index)
{
    XASSERT(binding);

    uint8 bit = (uint8)(1u << player_index);
    uint8 flags = binding->render_flags;
    flags &= (uint8)~bit;
    binding->render_flags = flags;
    return flags & bit;
}

static void rotate_view_vector(const uint32 matrix_words[5], const sint16 input[3], sint32 output[3])
{
    uint32 index;

    for (index = 0; index != 5; ++index)
    {
        xport_gte_write_control(index, matrix_words[index]);
    }
    xport_gte_write_data(0, (uint16)input[0] | (uint32)(uint16)input[1] << 16);
    xport_gte_write_data(1, input[2]);
    xport_gte_execute(0x486012);
    for (index = 0; index != 3; ++index)
    {
        output[index] = xport_gte_read_data(25 + index);
    }
}

uint32 model_prepare_view(MODEL_BINDING *binding, uint32 player_index)
{
    XASSERT(binding && (player_index < 2u));

    static const sint32 draw_distance_by_type[16] = {7680, 7680, 7680, 12480, 7680, 7680, 6400, 0x010B0300, 0x01010A01, 0x0303010D, 0x02060001, 0x01010701, 0x04000105, 0x01070103, 0x00010501, 0x0A010204};
    RACE_VIEW *player = race_views[player_index];
    RACE_VIEW_MATRIX *camera = &player->rotation;
    const GEOMETRY_MODEL *specification = geometry_model_require(binding->geometry);
    uint32 type = (geometry_model_header(specification).flags & 0x78) >> 3;
    uint32 shift;
    uint8 bit = (uint8)(1u << player_index);
    sint16 input[3];
    sint32 transformed[3];
    uint32 index;
    uint32 view_matrix[8];
    FUNCTION_MARKER(0x80067AC4, "RASHCDG.BIN");
    const ACTOR_SPATIAL *spatial = model_owner_spatial(binding);
    const ACTOR_DESCRIPTOR *descriptor = model_owner_descriptor(binding);
    if (!binding->parent)
    {
        if (binding->owner.kind != MODEL_OWNER_TRAFFIC)
        {
            XASSERT(descriptor);
        }
        if (((binding->owner.kind == MODEL_OWNER_TRAFFIC) ? binding->owner.actor.traffic->scene_id : descriptor->state.scene_id) == UINT32_MAX)
            return 0;
    }
    if (((sint8)binding->transform_mode) == 1)
    {
        binding->render_flags = (uint8)(binding->render_flags | bit);
        shift = geometry_model_header(specification).flags >> 12;
        copy_words(binding->view_words, binding->basis_words, 8);
        if (type == 5)
        {
            for (index = 0; index != 3; ++index)
            {
                binding->view_position.values[index] = binding->view_words[5 + index];
                binding->view_words[5 + index] = 0;
            }
        }
        else
        {
            for (index = 0; index != 3; ++index)
            {
                uint32 position = player->position[index];
                input[index] = (sint16)(((uint16)binding->display_position.values[index]) - fixed_asr(position, 10 - shift));
            }

            rotate_view_vector(camera->words, input, transformed);
            for (index = 0; index != 3; ++index)
            {
                binding->view_position.values[index] = transformed[index];
            }
        }
        hd_model_prepare(binding, player_index, binding->view_words, NULL);
        goto visible;
    }
    {
        sint32 threshold = draw_distance_by_type[type];
        sint32 distance = binding->view_distance[player_index];
        int outside = threshold < distance;
        if (type == 6 && ((sint8)binding->part_idx) == 0)
            outside = ((sint32)(threshold + 32000u)) < distance;
        if (outside || distance < 0)
        {
            if (outside && distance >= 0 && (sint64)distance <= (sint64)threshold * 4)
                hd_model_prepare_distant(binding, player_index);
            return clear_player_visibility(binding, player_index);
        }
    }
    if (binding->lod)
    {
        model_select_part(binding, ((sint8)binding->lod_idx[player_index]));
        binding->flags &= ~0x80;
    }
    for (index = 0; index != 2; ++index)
    {
        MODEL_BINDING *child_model = binding->children[index].model;
        if (child_model && child_model->lod)
        {
            model_select_part(child_model, ((sint8)child_model->lod_idx[player_index]));
            child_model->flags &= ~0x80;
        }
    }

    specification = geometry_model_require(binding->geometry);
    {
        uint32 actor_flags = binding->flags;
        if ((actor_flags >> 5 & 3) != 1 && (uint32)((sint32)binding->view_distance[player_index]) - 129 < 0x27f)
        {
            if (cur_session->player_count != 1 || type == 3)
                binding->flags = actor_flags & ~0x80 | (type - 1 < 2) << 7;
            else
            {
                uint32 active = 0;
                if (specification->sections[3])
                {
                    actor_flags |= 0x80;
                    binding->flags = actor_flags;
                    active = 1;
                }
                for (index = 0; index != 2; ++index)
                {
                    MODEL_BINDING *child_model = binding->children[index].model;
                    if (child_model && child_model->lod && geometry_model_require(child_model->geometry)->sections[3])
                    {
                        ++active;
                        child_model->flags |= 0x80;
                    }
                }

                binding->render_flags = ((uint8)(16 * active | binding->render_flags & 0xcf));
            }
        }
    }
    shift = geometry_model_header(specification).flags >> 12;
    if (((sint8)binding->transform_mode) == 3)
    {
        sint32 world[3];
        for (index = 0; index != 3; ++index)
        {
            world[index] = binding->display_position.values[index] * (1u << (shift));
        }

        if (binding->render_flags & 4)
        {
            uint32 correction_shift = 4 - shift;
            for (index = 0; index != 3; ++index)
            {
                sint32 local_offset_component = binding->local_offset[index];
                input[index] = (sint16)((shift == 4) ? local_offset_component : ((sint32)fixed_asr(local_offset_component, correction_shift)));
            }

            rotate_view_vector(binding->basis_words, input, transformed);
            for (index = 0; index != 3; ++index)
            {
                world[index] += ((uint32)transformed[index]);
                binding->display_position.values[index] = binding->display_position.values[index] + fixed_asr(transformed[index], shift);
            }
        }
        hd_model_prepare(binding, player_index, camera->words, world);
        for (index = 0; index != 3; ++index)
        {
            uint32 position = player->position[index];
            input[index] = (sint16)(world[index] - fixed_asr(position, 10 - shift));
        }

        copy_words(view_matrix, camera->words, 8);
        rotate_view_vector(view_matrix, input, transformed);
    }
    else
    {
        if (binding->owner.kind != MODEL_OWNER_TRAFFIC)
        {
            XASSERT(spatial);
        }
        for (index = 0; index != 3; ++index)
        {
            input[index] = (sint16)fixed_asr(((binding->owner.kind == MODEL_OWNER_TRAFFIC) ? (uint32)binding->owner.actor.traffic->pos.values[index] : (uint32)spatial->position.values[index]) - player->position[index], 10);
        }

        copy_words(view_matrix, camera->words, 8);
        rotate_view_vector(view_matrix, input, transformed);
        for (index = 0; index != 3; ++index)
        {
            transformed[index] = ((uint32)transformed[index]) << shift;
        }
    }
    for (index = 0; index != 3; ++index)
    {
        binding->view_position.values[index] = transformed[index];
    }

    hd_model_prepare(binding, player_index, view_matrix, NULL);
    {
        sint32 x = transformed[0];
        sint32 y = transformed[1];
        sint32 z = transformed[2];
        uint32 radius = binding->radius;
        if (type == 3)
        {
            x = fixed_asr(x, shift);
            y = fixed_asr(y, shift);
        }
        else
        {
            x = fixed_asr((x < 0) ? (x + radius) : (x - radius), shift);
            y = fixed_asr((y < 0) ? (y + radius) : (y - radius), shift);
            z += radius;
        }
        z = fixed_asr(z, shift);
        if (z < x || z < ((sint32)(0u - x)) || z < y || z < ((sint32)(0u - y)) || z < 40)
        {
            return clear_player_visibility(binding, player_index);
        }
    }
    binding->render_flags = (uint8)(binding->render_flags | bit);
    copy_words(binding->view_words, view_matrix, 8);
visible:
    if (!binding->parent)
    {
        MODEL_BINDING *head = actor_render_queue.head;
        binding->next = head;
        actor_render_queue.head = binding;
    }

    return binding->render_flags & bit;
}

static void read_origin(const MODEL_BINDING *binding, sint32 output[3])
{
    const GEOMETRY_MODEL *descriptor = geometry_model_require(binding->geometry);
    uint32 shift = geometry_model_header(descriptor).flags >> 12;
    sint32 x = binding->display_position.x;
    sint32 y = binding->display_position.y;
    sint32 z = binding->display_position.z;
    FUNCTION_MARKER(0x800669E8, "RASHCDG.BIN");
    if (((sint8)binding->transform_mode) == 1)
    {
        x >>= shift;
        y >>= shift;
        z >>= shift;
    }
    output[0] = x;
    output[1] = y;
    output[2] = z;
}

const uint8 *model_render_attachment(const MODEL_BINDING *binding)
{
    uint32 selector = (sint8)binding->part_idx;
    GEOMETRY_CATALOGUE_ENTRY *catalogue = binding->catalogue;
    const GEOMETRY_MODEL *descriptor = geometry_part_model(geometry_part_at(catalogue, selector));
    uint32 piece_count = geometry_model_header(descriptor).piece_count;
    uint32 slot;
    const GEOMETRY_PIECE *record;
    FUNCTION_MARKER(0x80066A84, "RASHCDG.BIN");
    if (piece_count == 3)
        slot = 2;
    else if (piece_count == 5)
        slot = 3;
    else if (piece_count == 6)
        slot = 4;
    else
        return 0;
    MODEL_TRANSFORM_RANGE model_transforms = binding->transforms;
    record = geometry_piece_require(model_transform_piece(&model_transforms, 0));
    return geometry_model_vertex(geometry_model_require(binding->geometry), geometry_piece_header(record).vertex_base + slot);
}

sint32 model_rotation_from_angles(sint32 pitch, sint32 yaw, sint32 roll, sint16 output[9])
{
    sint32 pitch_idx = pitch & 0xFFF;
    sint32 yaw_idx = yaw & 0xFFF;
    sint32 roll_idx = roll & 0xFFF;
    sint32 pitch_s = rsin(pitch_idx);
    sint32 pitch_c = rcos(pitch_idx);
    sint32 yaw_s = rsin(yaw_idx);
    sint32 yaw_c = rcos(yaw_idx);
    sint32 roll_s = rsin(roll_idx);
    sint32 roll_c = rcos(roll_idx);
    sint32 pitch_s_yaw_s = (pitch_s * yaw_s) >> 12;
    sint32 roll_c_pitch_c = (roll_c * pitch_c) >> 12;
    sint32 rotation_yz;

    FUNCTION_MARKER(0x8001FD24, "SLUS_010.53");
    output[6] = (uint16)-yaw_s;
    output[7] = (uint16)((pitch_s * yaw_c) >> 12);
    output[8] = (uint16)((pitch_c * yaw_c) >> 12);
    output[1] = (uint16)(((pitch_s_yaw_s * roll_c) >> 12) - ((roll_s * pitch_c) >> 12));
    output[0] = (uint16)((roll_c * yaw_c) >> 12);
    output[4] = (uint16)(roll_c_pitch_c + ((pitch_s_yaw_s * roll_s) >> 12));
    output[3] = (uint16)((yaw_c * roll_s) >> 12);
    output[2] = (uint16)(((pitch_s * roll_s) >> 12) + ((roll_c_pitch_c * yaw_s) >> 12));
    rotation_yz = ((((roll_s * pitch_c) >> 12) * yaw_s) >> 12) - ((pitch_s * roll_c) >> 12);
    output[5] = (uint16)rotation_yz;
    return rotation_yz;
}

static void model_prepare_child_basis(MODEL_MATRIX_STACK *stack, MODEL_BINDING *binding, uint32 child_index)
{
    MODEL_BINDING *child_model = binding->children[child_index].model;
    const GEOMETRY_MODEL *specification = geometry_model_require(child_model->geometry);
    uint32 scale = geometry_model_header(specification).flags >> 12;
    MODEL_TRANSFORM_RANGE model_transforms = binding->transforms;
    const uint8 *attachment = model_render_attachment(binding);
    sint32 attachment_scale;
    sint16 input[3];
    VEC3 transformed;
    sint32 difference;
    uint32 index;
    FUNCTION_MARKER(0x80066B98, "RASHCDG.BIN");
    for (index = 0; index != 3; ++index)
    {
        input[index] = (sint16)fixed_asr(child_model->local_offset[index], 4 - scale & 31);
    }

    vector3_rotate_basis_saturated(model_transform_rotation(&model_transforms, 2), input, transformed.values);
    for (index = 0; index != 3; ++index)
    {
        child_model->display_position.values[index] = transformed.values[index];
    }

    if (attachment != 0)
    {
        attachment_scale = geometry_model_header(geometry_model_require(binding->geometry)).flags >> 12;
    }
    else
    {
        GEOMETRY_PART *attachment_part = geometry_part_at(binding->catalogue, 0);
        const GEOMETRY_MODEL *descriptor = geometry_part_model(attachment_part);
        const GEOMETRY_PIECE *record = geometry_piece_require(model_transform_piece(&model_transforms, 0));
        uint32 base = 4 + 8 * geometry_piece_header(record).vertex_base;
        attachment_scale = geometry_model_header(descriptor).flags >> 12;
        attachment = geometry_model_section(descriptor, 1, base + ((geometry_model_header(descriptor).piece_count < 6) ? 24 : 32), 6);
    }
    difference = ((sint32)scale) - attachment_scale;
    for (index = 0; index != 3; ++index)
    {
        uint16 component;
        uint32 attachment_component;
        memcpy(&component, attachment + 2 * index, sizeof(component));
        attachment_component = (sint16)component;
        uint32 adjusted = (difference < 0) ? fixed_asr(attachment_component, ((uint32)-difference) & 31) : (attachment_component << (((uint32)difference) & 31));
        uint32 base = (uint16)child_model->display_position.values[index];
        input[index] = (sint16)(base + adjusted);
    }

    if (((sint8)binding->transform_mode) == 3)
        vector3_rotate_basis_saturated(binding->basis_coefficients, input, transformed.values);
    else
        vector3_rotate_basis_saturated(model_transform_rotation(&model_transforms, 0), input, transformed.values);
    for (index = 0; index != 3; ++index)
    {
        uint32 child_world_component = transformed.values[index] + ((uint32)binding->display_position.values[index] << (scale & 31));
        child_model->display_position.values[index] = child_world_component;
    }

    copy_words(child_model->basis_words, &stack->entries[stack->top], 8);
    return;
}

static void model_run_pose_program(MODEL_MATRIX_STACK *stack, uint32 mode, MODEL_BINDING *binding)
{
    const MODEL_POSE_PROGRAM *program = model_pose_programs + mode;
    sint32 inner_count = program->first_run_count;
    const uint32 *stream = model_pose_commands + program->command_offset;
    sint32 outer_count = program->run_count;
    MODEL_TRANSFORM_RANGE model_transforms = binding->transforms;
    uint32 descriptor_index = 1;
    FUNCTION_MARKER(0x80067064, "RASHCDG.BIN");
    while (outer_count > 0)
    {
        sint32 remaining = inner_count;
        while (remaining > 0)
        {
            uint32 command = *stream;
            sint32 scratch = stack->top + ((sint32)(command & 3));
            const GEOMETRY_PIECE *model = geometry_piece_require(model_transform_piece(&model_transforms, command >> 13 & 31));
            uint32 model_index = geometry_piece_header(model).vertex_base;
            PROJECTED_VERTEX *source = projected_workspace.records + (model_index + (command >> 10 & 7));
            sint32 matrix_input;
            sint32 matrix_output;
            const GEOMETRY_PIECE *descriptor;
            sint16 rotation[3][3];
            uint32 row;
            uint32 column;
            stack->entries[scratch].t[0] = source[0].coord[0];
            stack->entries[scratch].t[1] = source[0].coord[1];
            stack->entries[scratch].t[2] = source[0].coord[2];
            ++stream;
            matrix_input = scratch + ((sint32)(command >> 2 & 3));
            stack->top = matrix_input;
            copy_rotation(&stack->entries[matrix_input], &model_transforms, command >> 23 & 31);
            matrix_output = matrix_input - ((sint32)(command >> 8 & 3));
            for (row = 0; row != 3; ++row)
            {
                for (column = 0; column != 3; ++column)
                {
                    rotation[row][column] = stack->entries[matrix_input - 1].m[row][column];
                }
            }

            for (column = 0; column != 3; ++column)
            {
                sint16 input[3];
                VEC3 transformed;
                for (row = 0; row != 3; ++row)
                {
                    input[row] = stack->entries[matrix_input].m[row][column];
                }

                vector3_rotate_matrix_saturated(rotation, input, transformed.values);
                for (row = 0; row != 3; ++row)
                {
                    stack->entries[matrix_output].m[row][column] = (sint16)transformed.values[row];
                }
            }

            descriptor = geometry_piece_require(model_transform_piece(&model_transforms, descriptor_index));
            ++descriptor_index;
            --remaining;
            inner_count = geometry_piece_header(descriptor).vertex_base;
            scratch = stack->top - ((sint32)(command >> 4 & 3));
            stack->top = scratch;
            projected_workspace_require_span(inner_count, geometry_piece_header(descriptor).vertex_count);
            hd_model_capture(binding, stack->player_index, descriptor_index - 1, &stack->entries[scratch]);
            (void)geometry_transform_vertices(&stack->entries[scratch], geometry_piece_header(descriptor).vertex_count, geometry_model_vertices(geometry_model_require(binding->geometry), inner_count, geometry_piece_header(descriptor).vertex_count), (PROJECTED_VERTEX *)(projected_workspace.records + (uint32)inner_count), (uint32 *)(projected_workspace.screens + (uint32)inner_count), (uint8 *)(projected_workspace.clips + (uint32)inner_count));
            stack->top -= (sint32)(command >> 6 & 3);
        }

        {
            uint32 command = *stream;
            if ((command & 3) == 3)
            {
                MODEL_BINDING *linked_model = binding->children[0].model;
                ++stream;
                if (linked_model != 0 && binding->children[0].kind == (command >> 18 & 31))
                    copy_words(linked_model->basis_words, &stack->entries[stack->top], 8);
                inner_count = command >> 13 & 31;
                stack->top -= (sint32)(command >> 6 & 3);
            }
        }
        --outer_count;
    }
}

static void model_prepare_object_pose(MODEL_MATRIX_STACK *stack, MODEL_BINDING *binding)
{
    uint32 type = geometry_model_header(geometry_model_require(binding->geometry)).piece_count;
    FUNCTION_MARKER(0x80066B28, "RASHCDG.BIN");
    if (type == 4)
        model_run_pose_program(stack, 6, binding);
    else if (type == 3)
        model_run_pose_program(stack, 7, binding);
    else
        --stack->top;
}

static void model_prepare_actor_pose(MODEL_MATRIX_STACK *stack, MODEL_BINDING *binding)
{
    uint32 type = geometry_model_header(geometry_model_require(binding->geometry)).piece_count;
    FUNCTION_MARKER(0x8006745C, "RASHCDG.BIN");
    if (type == 12)
        model_run_pose_program(stack, 1, binding);
    else if (type == 17)
        model_run_pose_program(stack, 0, binding);
    else if (type == 4)
        model_run_pose_program(stack, 2, binding);
}

static void model_prepare_bike_parts(MODEL_MATRIX_STACK *stack, MODEL_BINDING *binding)
{
    uint32 type = geometry_model_header(geometry_model_require(binding->geometry)).piece_count;
    MODEL_TRANSFORM_RANGE model_transforms = binding->transforms;
    uint32 child_index;
    FUNCTION_MARKER(0x80066ECC, "RASHCDG.BIN");
    if (type >= 5)
    {
        RIDER_ACTOR *rider = binding->owner.actor.rider;
        uint32 extended = type >= 6;
        model_rotation_from_angles(((sint16)rider->pose.wheel_angle[0]), 0, 0, model_transform_rotation(&model_transforms, 3));
        model_rotation_from_angles(((sint16)rider->pose.wheel_angle[1]), 0, 0, model_transform_rotation(&model_transforms, 4));
        if (extended)
        {
            RIDER_ACTOR *paired = rider->motion.paired_rider;
            XASSERT(paired);

            model_rotation_from_angles(((sint16)paired->pose.wheel_angle[0]), 0, 0, model_transform_rotation(&model_transforms, 5));
        }
        model_run_pose_program(stack, 4 - extended, binding);
    }
    else if (type != 1)
    {
        model_run_pose_program(stack, 5, binding);
    }
    for (child_index = 0; child_index != 2; ++child_index)
    {
        if (binding->children[child_index].model != 0)
            model_prepare_child_basis(stack, binding, child_index);
    }

    if (type != 1)
        --stack->top;
    --stack->top;
}

static void model_prepare_bike_pose(MODEL_MATRIX_STACK *stack, MODEL_BINDING *binding)
{
    FUNCTION_MARKER(0x80066EC4, "RASHCDG.BIN");
    model_prepare_bike_parts(stack, binding);
}

static uint32 model_palette_command(uint32 index)
{
    XASSERT(!(index >= sizeof(scene_render.template_words) / sizeof(scene_render.template_words[0])));

    return scene_render.template_words[index];
}

static uint32 model_vertex_shade(const GEOMETRY_MODEL *mapping, uint32 vertex_index, const uint8 *normal_shades, uint32 normal_shade_count)
{
    uint16 normal_index;
    memcpy(&normal_index, geometry_model_section(mapping, 4, 4 + 2 * vertex_index, 2), sizeof(normal_index));

    XASSERT(!(normal_index >= normal_shade_count));

    return normal_shades[normal_index];
}

void model_render_material(const MODEL_BINDING *binding, HD_MODEL_MATERIAL *material, uint32 texture_words[40])
{
    const GEOMETRY_MODEL *specification = geometry_model_require(binding->geometry);
    uint32 kind = (geometry_model_header(specification).flags & 0x78u) >> 3;
    uint32 flags = binding->flags;
    const GEOMETRY_MODEL *mapping = specification->sections[4] ? specification : NULL;
    uint32 texture_word_count, texture_high, texture_low, texture_shift, use_gouraud, command_base;
    uint32 alternate_texture_high[2] = {0, 0}, alternate_texture_low[2] = {0, 0};
    {
        MODEL_MATERIAL unbound_material;
        sint32 material_index = (sint16)binding->material;
        const MODEL_MATERIAL *texture;
        if (material_index == -1)
        {
            uint32 split = session_state.race_timing.split_pos[1];
            uint32 packed_layout = session_state.race_timing.split_pos[2];
            unbound_material = (MODEL_MATERIAL){.u = (uint8)(split >> 16), .v = (uint8)(split >> 24), .layout = (uint16)packed_layout, .page_x = (uint16)(packed_layout >> 16), .page = (uint16)session_state.race_timing.split_pos[3]};
            texture = &unbound_material;
        }
        else
        {
            XASSERT(!(((uint32)material_index) >= MODEL_MATERIAL_COUNT));

            texture = &model_materials.entries[material_index];
        }
        if ((flags >> 10 & 1) != 0)
        {
            SESSION_STATE *context = cur_session;
            const RESOURCE_CLUT_PLACEMENT *configuration = &resource_clut_layout(context->player_count)[14];
            sint32 selector;
            if ((flags >> 11 & 1) != 0)
            {
                sint32 adjust = (kind == 2) ? (-1) : 0;
                const ACTOR_DESCRIPTOR *descriptor = (binding->owner.kind == MODEL_OWNER_TRAFFIC) ? (NULL) : model_owner_descriptor(binding);
                if (binding->owner.kind != MODEL_OWNER_TRAFFIC)
                {
                    XASSERT(descriptor);
                }
                selector = (((binding->owner.kind == MODEL_OWNER_TRAFFIC) ? binding->owner.actor.traffic->render.variant : descriptor->state.geometry_kind) - 9 >= 9) ? (44 + adjust) : (45 + 2 * adjust);
            }
            else
            {
                selector = flags >> 12 & 0x3F;
            }
            texture_word_count = 1;
            texture_words[0] = ((uint32)((511 - selector / 3) << 6 | (configuration->x + selector % configuration->columns * configuration->column_stride + 640) >> 4)) << 16;
            texture_high = ((uint32)texture->page) << 16;
            texture_low = texture->u | ((uint32)texture->v) << 8;
            if (kind == 2)
            {
                alternate_texture_high[0] = texture_high;
                alternate_texture_low[0] = texture_low;
                alternate_texture_low[1] = 0;
                XASSERT(model_materials.rim);

                alternate_texture_high[1] = ((uint32)model_materials.rim->page) << 16;
            }
        }
        else
        {
            uint32 index;
            uint32 packed = texture->layout;
            uint32 texture_v = texture->page_x;
            uint32 shift = packed & 3;
            texture_word_count = 40;
            for (index = 0; index != texture_word_count; ++index)
            {
                texture_words[index] = (((packed >> 4 & 0x1FF) - (index >> shift)) << 6 | (texture_v + 16 * (index & packed >> 2 & 3)) >> 4) << 16;
            }

            texture_high = ((uint32)texture->page) << 16;
            texture_low = texture->u | ((uint32)texture->v) << 8;
        }
    }
    texture_shift = 0;
    if ((flags >> 5 & 3) != 0)
        texture_shift = (flags >> 11 & 1) == 0;
    use_gouraud = 0;
    if ((cur_session->race_mode & 0x10u) == 0 && mapping != 0)
        use_gouraud = (flags >> 11 & 1) == 0;
    {
        uint32 command_index = sun_state.texture_idx;
        if (kind == 3)
            command_index += 8;
        command_index >>= texture_shift;
        command_base = model_palette_command(command_index);
    }
    *material = (HD_MODEL_MATERIAL){
        .cluts = texture_words, .clut_count = texture_word_count, .page = texture_high, .uv = texture_low, .alternate_pages = {alternate_texture_high[0], alternate_texture_high[1]},
                      .alternate_uvs = {alternate_texture_low[0],  alternate_texture_low[1] },
                      .color = command_base, .shade_shift = texture_shift, .gouraud = use_gouraud
    };
}

uint32 model_contact_effect_active(const MODEL_BINDING *binding)
{
    sint32 part = (sint8)binding->part_idx;
    if (((geometry_model_header(binding->geometry).flags & 0x78u) >> 3) != 5 || part < 6 || part > 8)
        return 0;
    const MODEL_BINDING *parent = binding->parent;
    XASSERT(parent && parent->owner.kind == MODEL_OWNER_BODY);
    if (!parent || parent->owner.kind != MODEL_OWNER_BODY)
        return 0;
    const RIDER_BODY_STATE *body = parent->owner.actor.body;
    XASSERT(body);
    if (!body)
        return 0;
    uint32 group_index = body->action.group_idx, queue_index = body->action.queue_step;
    XASSERT(group_index < FIGHT_GROUP_COUNT && queue_index < BODY_ACTION_QUEUE_COUNT);
    if (group_index >= FIGHT_GROUP_COUNT || queue_index >= BODY_ACTION_QUEUE_COUNT)
        return 0;
    const FIGHT_GROUP *group = fight_data.groups + group_index;
    uint32 offset = FIGHT_RECORD_BYTES * body->action_queue[queue_index] + (uint32)offsetof(FIGHT_MOVE, hit_power);
    FIGHT_MOVE move;
    XASSERT(group->moves && offset <= group->move_bytes && sizeof(move.hit_power) <= group->move_bytes - offset);
    if (!group->moves || offset > group->move_bytes || sizeof(move.hit_power) > group->move_bytes - offset)
        return 0;
    memcpy(&move.hit_power, group->moves + offset, sizeof(move.hit_power));
    return move.hit_power != 0 && (sint32)body->animation_instance->clock.frame >= 9;
}

static void draw_model(MODEL_BINDING *binding, uint32 player_index, const uint8 *normal_shades, uint32 normal_shade_count)
{
    const GEOMETRY_MODEL *specification = geometry_model_require(binding->geometry);
    uint32 kind = (geometry_model_header(specification).flags & 0x78u) >> 3;
    uint32 flags = (binding->owner.kind == MODEL_OWNER_TRAFFIC) ? binding->flags : binding->flags;
    const GEOMETRY_MODEL *mapping = specification->sections[4] ? specification : (NULL);
    uint32 *screen_base;
    PROJECTED_VERTEX *vertex_base;
    uint8 *clip_base;
    RENDER_CONTEXT *display;
    uint8 *packet;
    uint32 *ordering_table;
    uint32 scale;
    uint32 group_count;
    uint32 group;
    uint32 texture_words[40];
    uint32 texture_word_count;
    uint32 texture_high;
    uint32 texture_low;
    uint32 alternate_texture_high[2] = {0, 0};
    uint32 alternate_texture_low[2] = {0, 0};
    uint32 texture_shift;
    uint32 use_gouraud;
    uint32 command_base;
    FUNCTION_MARKER(0x800251E4, "SLUS_010.53");
    if (kind == 5 && model_contact_effect_active(binding))
        effect_draw_part_rect(binding, player_index);
    {
        sint32 primitive = (sint8)binding->effect_head;
        if (primitive != -1)
        {
            uint32 primitive_kind = (effect_pool.entries + ((uint32)primitive))->command >> 6 & 15;
            if (((sint8)binding->part_idx) < 2 || primitive_kind == 5 || primitive_kind == 6)
                effect_capture_chain(binding);
        }
    }
    if (kind == 2 && (flags >> 18 & 1) != 0 && ((binding->owner.kind == MODEL_OWNER_TRAFFIC) ? ((uint8)binding->part_idx) : binding->part_idx) == 0)
        effect_draw_part_glow(binding, player_index);
    HD_MODEL_MATERIAL material;
    model_render_material(binding, &material, texture_words);
    texture_word_count = material.clut_count;
    texture_high = material.page;
    texture_low = material.uv;
    memcpy(alternate_texture_high, material.alternate_pages, sizeof(alternate_texture_high));
    memcpy(alternate_texture_low, material.alternate_uvs, sizeof(alternate_texture_low));
    texture_shift = material.shade_shift;
    use_gouraud = material.gouraud;
    command_base = material.color;
    material.normal_shades = normal_shades;
    material.normal_shade_count = normal_shade_count;
    hd_model_material(binding, player_index, &material);
    display = cur_render_context;
    MODEL_TRANSFORM_RANGE model_transforms = binding->transforms;
    screen_base = projected_workspace.screens;
    vertex_base = projected_workspace.records;
    specification = geometry_model_require(binding->geometry);
    scale = geometry_model_header(specification).flags >> 12;
    packet = display->packet_cursor;
    ordering_table = display->cur_ot_addr;
    group_count = geometry_model_header(specification).piece_count;
    for (group = 0; group < group_count; ++group)
    {
        const GEOMETRY_PIECE *model = geometry_piece_require(model_transform_piece(&model_transforms, group));
        uint32 face_count = geometry_piece_face_count(model);
        uint32 face;
        if ((sint64)(packet - display->packet_storage) + 52 * face_count >= packet_queue.limit_offset)
            packet = packet_queue_reserve(packet, 52 * face_count);
        geometry_piece_faces(model, 0, 0);
        for (face = 0; face != face_count; ++face)
        {
            const GEOMETRY_FACE *record = (const GEOMETRY_FACE *)(geometry_piece_faces(model, 20 * face, 24) + 4);
            uint32 face_flags = record->flags_uv1;
            uint32 indices[4];
            uint32 positions[4];
            uint8 clips[4];
            uint32 index;
            sint32 depth;
            sint32 bucket;
            uint32 *entry;
            uint32 selected_high = texture_high;
            uint32 selected_low = texture_low;
            uint32 uv_base;
            uint32 uv_pair;
            uint32 texture_index;
            uint32 texture_word;
            indices[0] = record->indices[0];
            indices[1] = record->indices[1];
            indices[2] = record->indices[2];
            indices[3] = record->indices[3];
            if (kind == 2)
            {
                uint32 selection = face_flags >> 21 & 4;
                selected_high = alternate_texture_high[selection >> 2];
                selected_low = alternate_texture_low[selection >> 2];
            }
            for (index = 0; index != 4; ++index)
            {
                positions[index] = screen_base[indices[index]];
            }

            depth = ((sint32)(vertex_base[indices[0]].coord[2] + vertex_base[indices[1]].coord[2] + 2 * vertex_base[indices[2]].coord[2])) >> (scale + 2 & 31);
            {
                sint32 near_depth = scene_render.depth_buckets.origin;
                sint32 exponent = scene_render.depth_buckets.shift;
                if (near_depth < 4096)
                {
                    sint32 table_index;
                    uint32 base;
                    exponent += ((uint32)scene_render.depth_buckets.shift_offsets[(uint32)((depth >> 12 > 0) + (depth >> 11 > 0))]);
                    table_index = (exponent < 0) ? 0 : ((exponent > 3) ? 3 : exponent);
                    base = scene_render_depth_offset(table_index) + ((uint32)near_depth);
                    bucket = ((uint32)scene_render.depth_buckets.bucket_offsets[table_index]) + (((sint32)(depth - base)) >> (exponent & 31));
                }
                else
                    bucket = ((sint32)(((uint32)depth) - ((uint32)near_depth))) >> (exponent & 31);
                if (bucket < 0)
                    bucket = 0;
                if (bucket > ((sint32)scene_render.depth_buckets.last_bucket))
                    bucket = scene_render.depth_buckets.last_bucket;
            }
            XASSERT(ordering_table && bucket >= 0 && bucket < 1300);

            entry = ordering_table + bucket;
            if (((sint32)face_flags) >= 0)
            {
                xport_gte_write_data(12, positions[0]);
                xport_gte_write_data(14, positions[2]);
                xport_gte_write_data(13, positions[1]);
                xport_gte_execute(0x1400006);
                if (((sint32)xport_gte_read_data(24)) < 0)
                    continue;
            }
            clip_base = projected_workspace.clips;
            for (index = 0; index != 4; ++index)
            {
                clips[index] = clip_base[indices[index]];
            }

            if ((face_flags & 0x20000000) != 0)
            {
                if ((clips[0] & clips[1] & clips[2] & clips[3] & 0xFu) != 0)
                    continue;
            }
            else if ((clips[0] & clips[1] & clips[2] & 0xFu) != 0)
            {
                continue;
            }
            texture_index = record->tex_idx;
            XASSERT(!(texture_index >= texture_word_count));

            texture_word = texture_words[texture_index];
            uv_base = record->uv0 + selected_low;
            uv_pair = record->uv23;
            if ((face_flags & 0x20000000) != 0)
            {
                if (!use_gouraud)
                {
                    XASSERT(display->packet_storage && sizeof(POLY_FT4) <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (sizeof(POLY_FT4)));

                    POLY_FT4 *poly = (POLY_FT4 *)packet;
                    uint32 *ordering_tag = entry;
                    poly->tag = (*ordering_tag) | 0x09000000;
                    *ordering_tag = gpu_packet_link((uintptr)packet);
                    poly->rgbc.rgbc = command_base | 0x2C000000;
                    poly->p[0].xy.xy = positions[0];
                    poly->p[0].uv_attr = uv_base | texture_word;
                    poly->p[1].xy.xy = positions[1];
                    poly->p[1].uv_attr = ((uint16)face_flags) + selected_low | selected_high;
                    poly->p[2].xy.xy = positions[3];
                    poly->p[2].uv.uv = (uint16)((uv_pair >> 16) + selected_low);
                    poly->p[3].xy.xy = positions[2];
                    poly->p[3].uv.uv = (uint16)(((uint16)uv_pair) + selected_low);
                    packet += 40;
                }
                else
                {
                    uint32 colors[4];
                    for (index = 0; index != 4; ++index)
                    {
                        uint32 color_index = model_vertex_shade(mapping, indices[index], normal_shades, normal_shade_count);
                        colors[index] = model_palette_command(color_index >> texture_shift);
                    }

                    XASSERT(display->packet_storage && sizeof(POLY_GT4) <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (sizeof(POLY_GT4)));

                    POLY_GT4 *poly = (POLY_GT4 *)packet;
                    uint32 *ordering_tag = entry;
                    poly->tag = (*ordering_tag) | 0x0C000000;
                    *ordering_tag = gpu_packet_link((uintptr)packet);
                    poly->p[0].rgbc.rgbc = colors[0] | 0x3C000000;
                    poly->p[0].xy.xy = positions[0];
                    poly->p[0].uv_attr = uv_base | texture_word;
                    poly->p[1].rgbc.rgbc = colors[1];
                    poly->p[1].xy.xy = positions[1];
                    poly->p[1].uv_attr = ((uint16)face_flags) + selected_low | selected_high;
                    poly->p[2].rgbc.rgbc = colors[3];
                    poly->p[2].xy.xy = positions[3];
                    poly->p[2].uv.uv = (uint16)((uv_pair >> 16) + selected_low);
                    poly->p[3].rgbc.rgbc = colors[2];
                    poly->p[3].xy.xy = positions[2];
                    poly->p[3].uv.uv = (uint16)(((uint16)uv_pair) + selected_low);
                    packet += 52;
                }
            }
            else if (use_gouraud)
            {
                uint32 colors[3];
                for (index = 0; index != 3; ++index)
                {
                    uint32 color_index = model_vertex_shade(mapping, indices[index], normal_shades, normal_shade_count);
                    colors[index] = model_palette_command(color_index >> texture_shift);
                }

                XASSERT(display->packet_storage && sizeof(POLY_GT3) <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (sizeof(POLY_GT3)));

                POLY_GT3 *poly = (POLY_GT3 *)packet;
                uint32 *ordering_tag = entry;
                poly->tag = (*ordering_tag) | 0x09000000;
                *ordering_tag = gpu_packet_link((uintptr)packet);
                poly->p[0].rgbc.rgbc = colors[0] | 0x34000000;
                poly->p[0].xy.xy = positions[0];
                poly->p[0].uv_attr = uv_base | texture_word;
                poly->p[1].rgbc.rgbc = colors[1];
                poly->p[1].xy.xy = positions[1];
                poly->p[1].uv_attr = ((uint16)face_flags) + selected_low | selected_high;
                poly->p[2].rgbc.rgbc = colors[2];
                poly->p[2].xy.xy = positions[2];
                poly->p[2].uv.uv = (uint16)(((uint16)uv_pair) + selected_low);
                packet += 40;
            }
            else
            {
                XASSERT(display->packet_storage && sizeof(POLY_FT3) <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (sizeof(POLY_FT3)));

                POLY_FT3 *poly = (POLY_FT3 *)packet;
                uint32 *ordering_tag = entry;
                poly->tag = (*ordering_tag) | 0x07000000;
                *ordering_tag = gpu_packet_link((uintptr)packet);
                poly->rgbc.rgbc = command_base | 0x24000000;
                poly->p[0].xy.xy = positions[0];
                poly->p[0].uv_attr = uv_base | texture_word;
                poly->p[1].xy.xy = positions[1];
                poly->p[1].uv_attr = ((uint16)face_flags) + selected_low | selected_high;
                poly->p[2].xy.xy = positions[2];
                poly->p[2].uv.uv = (uint16)(((uint16)uv_pair) + selected_low);
                packet += 32;
            }
        }

        group_count = geometry_model_header(geometry_model_require(binding->geometry)).piece_count;
    }

    cur_render_context->packet_cursor = packet;
    if ((flags >> 7 & 1) != 0)
    {
        const sint32 *position;
        const sint16 *direction;
        if (!model_shadow_plane(binding, &position, &direction))
            return;
        if (cur_session->player_count == 1)
        {
            effect_draw_cached_shadow(binding, player_index, position, direction);
            return;
        }
        effect_draw_shadow(binding, player_index, position, direction);
        return;
    }
    return;
}

static uint32 model_draw_tree(MODEL_BINDING *binding, uint32 player_index)
{
    XASSERT(binding && (player_index < 2u));

    const GEOMETRY_MODEL *specification = geometry_model_require(binding->geometry);
    uint32 type = (geometry_model_header(specification).flags & 0x78u) >> 3;
    MODEL_MATRIX_STACK stack = {.player_index = player_index};
    uint8 normal_shades[MODEL_NORMAL_SHADE_CAPACITY];
    uint32 normal_shade_count = 0;
    MATRIX *matrix = &stack.entries[MODEL_ROOT_MATRIX];
    MODEL_TRANSFORM_RANGE model_transforms = binding->transforms;
    const GEOMETRY_PIECE *current;
    uint32 index;
    FUNCTION_MARKER(0x80068468, "RASHCDG.BIN");
    copy_words(&stack.entries[MODEL_VIEW_MATRIX], (binding->owner.kind == MODEL_OWNER_TRAFFIC) ? binding->view_words : ((const void *)(&binding->view_words[0])), 8);
    stack.top = MODEL_ROOT_MATRIX;
    for (index = 0; index != 3; ++index)
    {
        matrix->t[index] = binding->view_position.values[index];
    }

    if (((sint8)binding->transform_mode) == 3)
    {
        for (index = 0; index != 5; ++index)
        {
            xport_gte_write_control(index, binding->basis_words[4 * index / 4]);
        }

        for (index = 0; index != 3; ++index)
        {
            MODEL_TRANSFORM_RANGE column_transforms = binding->transforms;
            sint16 *native_rotation = model_transform_rotation(&column_transforms, 0);
            uint32 row;
            for (row = 0; row != 3; ++row)
            {
                xport_gte_write_data(9 + row, (uint16)native_rotation[3 * row + index]);
            }

            xport_gte_execute(0x49E012);
            for (row = 0; row != 3; ++row)
            {
                binding->basis_coefficients[3 * row + index] = xport_gte_read_data(9 + row);
            }
        }

        copy_words(matrix, binding->basis_words, 5);
        if ((type == 1 || type == 4) && binding->parent == 0 && ((sint32)((binding->owner.kind == MODEL_OWNER_TRAFFIC) ? binding->view_distance[player_index] : binding->view_distance[player_index])) < 1280)
        {
            sint32 origin[3];
            read_origin(binding, origin);
            ACTOR_SPATIAL *spatial;
            uint32 *action_selection;
            XASSERT((binding->owner.kind == MODEL_OWNER_BODY) || (binding->owner.kind == MODEL_OWNER_AMBIENT));
            if (binding->owner.kind == MODEL_OWNER_BODY)
            {
                spatial = &binding->owner.actor.body->spatial;
                action_selection = &binding->owner.actor.body->action_selection;
            }
            else if (binding->owner.kind == MODEL_OWNER_AMBIENT)
            {
                spatial = &binding->owner.actor.ambient->spatial;
                action_selection = &binding->owner.actor.ambient->action_selection;
            }
            else
                XASSERT(0);
            for (index = 0; index != 3; ++index)
            {
                spatial->geometry.action.center_offset.values[index] = (((uint32)origin[index]) << 10) - spatial->position.values[index];
            }

            spatial->geometry.action.basis.height_axis.x = (uint16)-binding->basis_coefficients[0];
            spatial->geometry.action.basis.height_axis.y = (uint16)-binding->basis_coefficients[3];
            spatial->geometry.action.basis.height_axis.z = (uint16)-binding->basis_coefficients[6];
            spatial->geometry.action.basis.length_axis.x = (uint16)-binding->basis_coefficients[1];
            spatial->geometry.action.basis.length_axis.y = (uint16)-binding->basis_coefficients[4];
            spatial->geometry.action.basis.length_axis.z = (uint16)-binding->basis_coefficients[7];
            spatial->geometry.action.basis.width_axis.x = binding->basis_coefficients[2];
            spatial->geometry.action.basis.width_axis.y = binding->basis_coefficients[5];
            spatial->geometry.action.basis.width_axis.z = binding->basis_coefficients[8];
            *action_selection = (*action_selection) & ~0xFF000000 | 0x01000000u;
        }
    }
    else
    {
        copy_rotation(matrix, &model_transforms, 0);
    }
    for (index = 0; index != 5; ++index)
    {
        uint32 control;
        memcpy(&control, ((const uint8 *)(&stack.entries[MODEL_VIEW_MATRIX])) + 4 * index, sizeof(control));
        xport_gte_write_control(index, control);
    }

    for (index = 0; index != 3; ++index)
    {
        uint32 row;
        for (row = 0; row != 3; ++row)
        {
            xport_gte_write_data(9 + row, (uint16)matrix->m[row][index]);
        }

        xport_gte_execute(0x49E012);
        for (row = 0; row != 3; ++row)
        {
            matrix->m[row][index] = (sint16)xport_gte_read_data(9 + row);
        }
    }

    if (((binding->owner.kind == MODEL_OWNER_TRAFFIC) ? binding->scale : binding->scale) != 0x10000)
    {
        uint32 x_scale = (sint16)(((binding->owner.kind == MODEL_OWNER_TRAFFIC) ? binding->scale : binding->scale) >> 4);
        uint32 row;
        for (row = 0; row != 3; ++row)
        {
            uint32 basis_x = matrix->m[row][0];
            matrix->m[row][0] = (sint16)fixed_asr(basis_x * x_scale, 12);
        }
    }
    model_transforms = binding->transforms;
    specification = geometry_model_require(binding->geometry);
    current = geometry_piece_require(model_transform_piece(&model_transforms, 0));
    projected_workspace_require_span(geometry_piece_header(current).vertex_base, geometry_piece_header(current).vertex_count);
    hd_model_capture(binding, player_index, 0, matrix);
    (void)geometry_transform_vertices(matrix, geometry_piece_header(current).vertex_count, geometry_model_vertices(specification, geometry_piece_header(current).vertex_base, geometry_piece_header(current).vertex_count), (PROJECTED_VERTEX *)(projected_workspace.records + 1 * geometry_piece_header(current).vertex_base), (uint32 *)(projected_workspace.screens + 1 * geometry_piece_header(current).vertex_base), (uint8 *)(projected_workspace.clips + 1 * geometry_piece_header(current).vertex_base));
    specification = geometry_model_require(binding->geometry);
    if ((cur_session->race_mode & 0x10u) == 0 && specification->sections[2] != 0)
    {
        RACE_VIEW_MATRIX *camera = &race_views[player_index]->rotation;
        sint16 transposed[9];
        const GEOMETRY_MODEL *normals;
        sint32 count;
        sint16 light[3];
        sint32 shade;
        uint32 normal_index;
        matrix_transpose_basis(camera->coefficients, transposed);
        for (index = 0; index != 4; ++index)
        {
            xport_gte_write_control(index, (uint16)transposed[2 * index] | (uint32)(uint16)transposed[2 * index + 1] << 16);
        }

        xport_gte_write_control(4, (uint16)transposed[8]);
        xport_gte_write_data(0, (uint16)sun_state.direction[0] | ((uint32)(uint16)sun_state.direction[1]) << 16);
        xport_gte_write_data(1, (uint16)sun_state.direction[2] | ((uint32)(uint16)sun_state.direction[3]) << 16);
        xport_gte_execute(0x486012);
        for (index = 0; index != 3; ++index)
        {
            light[index] = (sint16)xport_gte_read_data(25 + index);
        }

        normals = geometry_model_require(binding->geometry);
        for (index = 0; index != 3; ++index)
        {
            uint16 component;
            memcpy(&component, geometry_model_section(normals, 2, 4 + 2 * index, 2), sizeof(component));
            xport_gte_write_data(9 + index, component);
        }

        xport_gte_write_control(16, ((uint16)light[0]) | ((uint32)((uint16)light[1])) << 16);
        xport_gte_write_control(17, light[2]);
        xport_gte_execute(0x45E012);
        shade = ((sint32)xport_gte_read_data(25)) >> 8;
        {
            uint32 normal_count;
            memcpy(&normal_count, geometry_model_section(geometry_model_require(binding->geometry), 2, 0, 4), sizeof(normal_count));
            count = normal_count;
        }
        XASSERT(!(count > MODEL_NORMAL_SHADE_CAPACITY));

        for (normal_index = 1; ((sint32)normal_index) < count; ++normal_index)
        {
            sint32 shade_idx;
            normals = geometry_model_require(binding->geometry);
            for (index = 0; index != 3; ++index)
            {
                uint16 component;
                memcpy(&component, geometry_model_section(normals, 2, 4 + 8 * normal_index + 2 * index, 2), sizeof(component));
                xport_gte_write_data(9 + index, component);
            }

            xport_gte_write_control(16, ((uint16)light[0]) | ((uint32)((uint16)light[1])) << 16);
            xport_gte_write_control(17, light[2]);
            xport_gte_execute(0x45E012);
            shade_idx = (shade < 0) ? 0 : (shade >> 11);
            if (shade_idx >= 32)
                shade_idx = 31;
            normal_shades[normal_index - 1] = (uint8)shade_idx;
            shade = ((sint32)xport_gte_read_data(25)) >> 8;
        }

        {
            sint32 shade_idx = (shade < 0) ? 0 : (shade >> 11);
            if (shade_idx >= 32)
                shade_idx = 31;
            normal_shades[normal_index - 1] = (uint8)shade_idx;
        }
        normal_shade_count = normal_index;
    }
    switch (type)
    {
        case 1:

        case 4:
            model_prepare_actor_pose(&stack, binding);
            break;

        case 2:
        {
            RIDER_ACTOR *rider;
            uint32 flags;
            XASSERT(binding && (binding->owner.kind == MODEL_OWNER_RIDER));

            rider = binding->owner.actor.rider;
            XASSERT(rider);

            flags = binding->flags;
            if (rider->controls.brake_command == 0 || (rider->motion.input_flags & 0x08000000) != 0 && ((sint32)rider->controls.brake_limit) >= ((sint32)(rider->controls.brake_command << 1)))
                flags &= ~0x00040000;
            else
                flags |= 0x00040000;
            binding->flags = flags;
            model_prepare_bike_pose(&stack, binding);
            break;
        }

        case 3:

        case 5:

        case 6:
            model_prepare_object_pose(&stack, binding);
            break;

        default:
            break;
    }

    draw_model(binding, player_index, normal_shades, normal_shade_count);
    for (index = 0; index != 2; ++index)
    {
        MODEL_BINDING *child_model = binding->children[index].model;
        if (child_model != 0 && (type != 1 && type != 4 || geometry_model_header(geometry_model_require(binding->geometry)).piece_count == 17))
        {
            model_prepare_view(child_model, player_index);
            model_draw_tree(binding->children[index].model, player_index);
        }
    }

    return 0;
}

void scene_queue_draw_models(uint32 owner, uint32 player_index)
{
    MODEL_BINDING *binding = actor_render_queue.head;
    FUNCTION_MARKER(0x80067690, "RASHCDG.BIN");
    while (binding)
    {
        uint32 scene;
        const ACTOR_DESCRIPTOR *descriptor = binding->owner.kind == MODEL_OWNER_TRAFFIC ? NULL : model_owner_descriptor(binding);
        if (binding->owner.kind == MODEL_OWNER_TRAFFIC)
            scene = binding->owner.actor.traffic->scene_id;
        else
        {
            XASSERT(descriptor);

            scene = descriptor->state.scene_id;
        }

        if (scene == owner)
        {
            uint32 group = (binding->render_flags & 0x30u) >> 4;
            scene_render.planar_shadow.refresh_count = group;
            scene_render.planar_shadow.refresh_group = group;
            model_draw_tree(binding, player_index);
        }
        binding = binding->next;
    }
}

uint32 model_render_queue_clear(void);

uint32 model_render_queue_clear(void)
{
    FUNCTION_MARKER(0x800674C8, "RASHCDG.BIN");
    actor_render_queue.head = NULL;
    return 0x80060000;
}
