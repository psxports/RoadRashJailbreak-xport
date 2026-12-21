#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "effects.h"
#include "hd.h"
#include "model.h"
#include "actors.h"
#include "rider.h"
#include "rider_body.h"
#include "traffic.h"
#include "animation.h"
#include "geometry.h"
#include "scene_render.h"
#include "common.h"
#include "environment.h"
#include "race.h"
#include "race_audio.h"
#include "render.h"
#include "psx_gpu.h"
#include "session.h"
#include "scene_resources.h"
#include "xport.h"
#include "input.h"
#include "ambient_actors.h"
#include "psx.h"

static const EFFECT_MODEL_ATTACHMENT *boost_attachment(const union ACTOR_DESCRIPTOR *descriptor, uint32 side);

static uint32 seed_spin(EFFECT *effect);

static const EFFECT_VERTEX_ROUTE effect_vertex_routes[] = {
    {-1, 2, 0, 2 },
    {-1, 2, 0, 1 },
    {-1, 2, 1, 2 },
    {-1, 2, 2, 3 },
    {-1, 2, 0, 3 },
    {-1, 1, 0, -1},
    {-1, 1, 1, -1},
    {-1, 1, 2, -1},
    {-1, 1, 3, -1},
    {1,  1, 0, -1},
    {1,  1, 1, -1},
    {2,  2, 0, 2 },
    {4,  2, 0, 2 },
    {5,  2, 0, 2 },
};

#define ATTACHMENT(part, route_index) {part, &effect_vertex_routes[route_index]}

static const EFFECT_MODEL_ATTACHMENT effect_sprite_parts[][4] = {
    {ATTACHMENT(3, 0), ATTACHMENT(3, 0), ATTACHMENT(2, 1), {-1, NULL}},
    {ATTACHMENT(4, 0), ATTACHMENT(4, 0), ATTACHMENT(2, 3), ATTACHMENT(2, 6)},
    {ATTACHMENT(5, 0), {-1, NULL}, {-1, NULL}, {-1, NULL}},
    {ATTACHMENT(6, 0), {-1, NULL}, {-1, NULL}, {-1, NULL}},
    {ATTACHMENT(0, 0), ATTACHMENT(0, 0), ATTACHMENT(9, 3), {-1, NULL}},
    {ATTACHMENT(1, 0), ATTACHMENT(1, 0), ATTACHMENT(9, 1), ATTACHMENT(3, 1)},
    {ATTACHMENT(2, 0), ATTACHMENT(78, 0), ATTACHMENT(8, 1), {-1, NULL}},
    {ATTACHMENT(3, 0), ATTACHMENT(73, 0), ATTACHMENT(8, 3), ATTACHMENT(2, 6)},
    {ATTACHMENT(1, 0), {-1, NULL}, {-1, NULL}, {-1, NULL}},
    {ATTACHMENT(4, 0), {-1, NULL}, {-1, NULL}, {-1, NULL}},
    {ATTACHMENT(3, 9), ATTACHMENT(98, 6), ATTACHMENT(6, 3), {-1, NULL}},
    {ATTACHMENT(1, 10), ATTACHMENT(97, 8), ATTACHMENT(6, 1), ATTACHMENT(3, 5)},
    {ATTACHMENT(2, 0), ATTACHMENT(2, 0), ATTACHMENT(8, 1), {-1, NULL}},
    {ATTACHMENT(3, 0), ATTACHMENT(5, 0), ATTACHMENT(8, 3), ATTACHMENT(2, 5)},
    {ATTACHMENT(4, 0), {-1, NULL}, {-1, NULL}, {-1, NULL}},
    {ATTACHMENT(5, 0), {-1, NULL}, {-1, NULL}, {-1, NULL}},
    {ATTACHMENT(1, 2), ATTACHMENT(1, 2), ATTACHMENT(6, 3), {-1, NULL}},
    {ATTACHMENT(0, 3), ATTACHMENT(0, 3), ATTACHMENT(6, 1), ATTACHMENT(3, 5)},
    {ATTACHMENT(34, 0), ATTACHMENT(15, 0), {-1, NULL}, {-1, NULL}},
    {ATTACHMENT(36, 0), ATTACHMENT(16, 0), {-1, NULL}, {-1, NULL}},
    {ATTACHMENT(38, 0), {-1, NULL}, {-1, NULL}, {-1, NULL}},
    {ATTACHMENT(40, 0), {-1, NULL}, {-1, NULL}, {-1, NULL}},
};

static const EFFECT_MODEL_ATTACHMENT effect_model_parts[][3] = {
    {ATTACHMENT(0, 12), ATTACHMENT(1, 12), ATTACHMENT(2, 12)},
    {ATTACHMENT(0, 4), ATTACHMENT(1, 12), ATTACHMENT(2, 12)},
    {ATTACHMENT(0, 12), ATTACHMENT(1, 12), ATTACHMENT(2, 12)},
    {ATTACHMENT(0, 12), ATTACHMENT(1, 12), ATTACHMENT(2, 12)},
    {ATTACHMENT(0, 4), ATTACHMENT(1, 12), ATTACHMENT(2, 12)},
    {ATTACHMENT(0, 12), ATTACHMENT(1, 12), ATTACHMENT(2, 12)},
    {ATTACHMENT(0, 0), ATTACHMENT(1, 12), {-1, NULL}},
    {ATTACHMENT(0, 13), ATTACHMENT(1, 12), ATTACHMENT(2, 12)},
    {ATTACHMENT(0, 13), ATTACHMENT(1, 12), ATTACHMENT(2, 12)},
    {ATTACHMENT(0, 12), ATTACHMENT(1, 12), {-1, NULL}},
    {ATTACHMENT(0, 1), ATTACHMENT(2, 12), ATTACHMENT(3, 12)},
    {ATTACHMENT(0, 3), ATTACHMENT(2, 12), ATTACHMENT(3, 12)},
    {ATTACHMENT(0, 12), ATTACHMENT(1, 12), {-1, NULL}},
    {ATTACHMENT(0, 1), ATTACHMENT(2, 12), ATTACHMENT(3, 12)},
    {ATTACHMENT(0, 3), ATTACHMENT(2, 12), ATTACHMENT(3, 12)},
    {ATTACHMENT(69, 4), {-1, NULL}, {-1, NULL}},
    {ATTACHMENT(69, 4), {-1, NULL}, {-1, NULL}},
    {ATTACHMENT(69, 4), {-1, NULL}, {-1, NULL}},
    {ATTACHMENT(2, 0), ATTACHMENT(7, 12), ATTACHMENT(8, 12)},
    {ATTACHMENT(0, 0), ATTACHMENT(5, 12), ATTACHMENT(6, 12)},
    {ATTACHMENT(80, 1), ATTACHMENT(6, 12), ATTACHMENT(7, 12)},
};

#undef ATTACHMENT

#pragma pack(push, 1)

typedef struct MODEL_SHADOW_FACE
{
    uint16 vertices[4];
} MODEL_SHADOW_FACE;

#pragma pack(pop)

typedef char model_shadow_face_wire_layout[(sizeof(MODEL_SHADOW_FACE) == 8) ? 1 : -1];

static const UV effect_uv_offsets[11][4] = {
    {{.u = 16, .v = 30}, {.u = 16, .v = 0},   {.u = 96, .v = 30}, {.u = 96, .v = 0}  },
    {{.u = 0, .v = 16},  {.u = 0, .v = 0},    {.u = 35, .v = 16}, {.u = 35, .v = 0}  },
    {{.u = 0, .v = 33},  {.u = 0, .v = 17},   {.u = 35, .v = 33}, {.u = 35, .v = 17} },
    {{.u = 36, .v = 16}, {.u = 36, .v = 0},   {.u = 79, .v = 16}, {.u = 79, .v = 0}  },
    {{.u = 46, .v = 33}, {.u = 46, .v = 17},  {.u = 79, .v = 33}, {.u = 79, .v = 17} },
    {{.u = 0, .v = 64},  {.u = 24, .v = 64},  {.u = 0, .v = 84},  {.u = 24, .v = 84} },
    {{.u = 0, .v = 64},  {.u = 24, .v = 64},  {.u = 0, .v = 84},  {.u = 24, .v = 84} },
    {{.u = 0, .v = 64},  {.u = 24, .v = 64},  {.u = 0, .v = 84},  {.u = 24, .v = 84} },
    {{.u = 24, .v = 64}, {.u = 48, .v = 64},  {.u = 24, .v = 84}, {.u = 48, .v = 84} },
    {{.u = 0, .v = 82},  {.u = 48, .v = 82},  {.u = 0, .v = 123}, {.u = 48, .v = 123}},
    {{.u = 96, .v = 64}, {.u = 96, .v = 124}, {.u = 48, .v = 64}, {.u = 48, .v = 124}},
};

static const sint16 effect_material_variants[16] = {2, 0, 0, 2, 2, 2, 0, 2, 2, 2, 0, 0, 0, 0, 0, 0};

enum
{
    EFFECT_OFFSET_SCALE_COUNT = 7
};

static const sint32 effect_offset_scales[EFFECT_OFFSET_SCALE_COUNT][3] = {
    {0,      0,      -52428},
    {0,      -26214, -65536},
    {-13107, 0,      52428 },
    {65536,  -13107, 0     },
    {-32768, -13107, 0     },
    {16384,  -52428, 0     },
    {98304,  0,      0     },
};

EFFECT_POOL effect_pool;

static uint32 seed_angle(EFFECT *effect, uint32 speed);
static uint32 find_free(void);
static uint32 link_entry(MODEL_BINDING *binding, uint32 effect_idx);
static void unlink_entry(MODEL_BINDING *binding, EFFECT *previous_effect, EFFECT *effect, uint32 next_effect_idx);

static uint32 pool_init(void)
{
    uint32 effect_idx;

    FUNCTION_MARKER(0x8005D988, "RASHCDI.BIN");
    effect_pool.scan_base = effect_pool.entries;
    effect_pool.render_phase = 0;
    for (effect_idx = 0; effect_idx < 20; ++effect_idx)
    {
        EFFECT *effect = (effect_pool.entries + effect_idx);
        hd_effect_reset(effect);

        effect->flags = (uint8)0;
        effect->command = effect->command & 0xFFFFC000 | 63;
    }
    effect_pool.spawn_ticks = 0;
    return 0x80060000;
}

uint32 effect_pool_prepare_scene(void)
{
    FUNCTION_MARKER(0x8005D5E4, "RASHCDI.BIN");
    actor_render_queue.head = NULL;
    return pool_init();
}

uint32 rider_has_boost_attachment(const RIDER_ACTOR *rider, uint32 side)
{
    FUNCTION_MARKER(0x80027028, "SLUS_010.53");
    XASSERT(rider);

    return boost_attachment(&rider->motion.descriptor, side) != NULL;
}

uint32 effect_spawn_boost(RIDER_ACTOR *rider, uint32 side, uint32 kind)
{
    XASSERT(rider);

    FUNCTION_MARKER(0x80027540, "SLUS_010.53");
    SESSION_STATE *session;
    uint32 player_count = cur_session->player_count;
    uint32 effect_idx;
    EFFECT *effect;
    uint32 command, start_tick;
    const GEOMETRY_FACE *face;
    const EFFECT_MODEL_ATTACHMENT *attachment;
    const GEOMETRY_MODEL *geometry;
    uint32 piece_count;
    const GEOMETRY_PIECE *geometry_piece;
    MODEL_TRANSFORM_RANGE model_transforms;
    if ((uint32)rider->motion.descriptor.state.tag >= player_count)
        return player_count;
    uint32 part_idx = ((sint8)rider->motion.model.part_idx);
    if (((sint32)part_idx) > 0)
        return part_idx;
    uint32 boost_slot_available = rider->motion.model.flags >> 30 < 2;
    if (!boost_slot_available)
        return boost_slot_available;
    attachment = boost_attachment(&rider->motion.descriptor, side);
    if (!attachment)
        return UINT32_MAX;
    effect_idx = find_free();
    if (effect_idx == UINT32_MAX)
        return UINT32_MAX;
    rider->motion.model.flags = rider->motion.model.flags & 0x3FFFFFFF | ((rider->motion.model.flags >> 30) + 1) << 30;
    effect = (effect_pool.entries + effect_idx);
    command = effect->command;
    effect->flags = (uint8)0;
    command = command & 0xFFFFFC3F | 0x100;
    effect->command = command;
    command = (command & 0xFFC03FFF | (side & 255) << 14) & 0xFFFFC3FF;
    session = cur_session;
    effect->command = command | 0x400;
    start_tick = session->race_ticks;
    effect->jitter = (uint8)0;
    session = cur_session;
    effect->duration = 900;
    effect->radius = (uint16)30;
    effect->animation.frame_period = 9;
    effect->delta.x = 0;
    effect->delta.z = 0;
    effect->delta.y = 0;
    effect->start_ticks = start_tick;
    effect->frame_ticks = session->race_ticks;
    effect->frame = ((uint8)kind);
    effect->frame_count = (uint8)4;
    for (uint32 frame_idx = 0; frame_idx < 4; ++frame_idx)
    {
        effect->frame_tex[frame_idx] = ((uint8)(frame_idx + 1));
    }
    geometry = geometry_model_require(rider->motion.model.geometry);
    piece_count = geometry_model_header(geometry).piece_count;
    model_transforms = rider->motion.model.transforms;
    geometry_piece = geometry_piece_require(model_transform_piece(&model_transforms, piece_count - 1));
    face = (const GEOMETRY_FACE *)geometry_piece_faces(geometry_piece, 20 * attachment->part_index + 4, 20);
    effect->vertex_indices[0] = face->indices[(uint32)attachment->route->first_vertex];
    effect->vertex_indices[1] = face->indices[(uint32)attachment->route->second_vertex];
    return link_entry(&rider->motion.model, effect_idx);
}

typedef struct SPRITE_PHASE_STYLE
{
    uint32 rgb, threshold_ticks;
} SPRITE_PHASE_STYLE;

static const SPRITE_PHASE_STYLE sprite_phase_styles[EFFECT_SPRITE_PHASE_COUNT] = {
    {0x00006060, 15},
    {0x00600000, 75},
    {0x00000060, 75},
};

const EFFECT_MODEL_ATTACHMENT *effect_render_attachment(const MODEL_BINDING *binding, const EFFECT *effect)
{
    if (effect)
    {
        uint32 subtype = effect->command >> 14 & 255u;
        sint32 part = (sint8)binding->part_idx;
        if (subtype >= sizeof(effect_sprite_parts) / sizeof(*effect_sprite_parts) || part < 0 || part >= 4)
            return NULL;
        const EFFECT_MODEL_ATTACHMENT *attachment = &effect_sprite_parts[subtype][part];
        return attachment->route ? attachment : NULL;
    }
    XASSERT(binding->owner.kind == MODEL_OWNER_RIDER);
    uint32 kind = binding->owner.actor.rider->motion.descriptor.state.geometry_kind;
    if (kind >= sizeof(effect_model_parts) / sizeof(*effect_model_parts))
        return NULL;
    const EFFECT_MODEL_ATTACHMENT *attachment = &effect_model_parts[kind][0];
    return attachment->route ? attachment : NULL;
}

uint32 effect_sprite_color(uint32 phase)
{
    XASSERT(phase < EFFECT_SPRITE_PHASE_COUNT);
    return phase < EFFECT_SPRITE_PHASE_COUNT ? sprite_phase_styles[phase].rgb : 0;
}

static uint32 make_quad(SVECTOR output[4], const uint16 center[3], uint32 angle, sint32 radius)
{
    sint32 angle_idx = angle & 0xFFF;
    sint32 scaled_radius = (uint32)radius << 11;
    uint32 x_offset = (sint32)(uint32)((uint64)((sint64)(sint16)(uint16)rsin(angle_idx) * scaled_radius) >> 12) >> 12;
    uint32 y_offset = (sint32)(uint32)((uint64)((sint64)(sint16)(uint16)rcos(angle_idx) * scaled_radius) >> 12) >> 12;
    uint32 z;

    FUNCTION_MARKER(0x80029048, "SLUS_010.53");
    output[0].vx = ((uint16)(center[0] - x_offset));
    output[0].vy = ((uint16)(center[1] + y_offset));
    output[0].vz = center[2];
    output[1].vx = ((uint16)(center[0] + y_offset));
    output[1].vy = ((uint16)(center[1] + x_offset));
    output[1].vz = center[2];
    output[3].vx = ((uint16)(center[0] + x_offset));
    output[3].vy = ((uint16)(center[1] - y_offset));
    output[3].vz = center[2];
    output[2].vx = ((uint16)(center[0] - y_offset));
    output[2].vy = ((uint16)(center[1] - x_offset));
    z = center[2];
    output[2].vz = ((uint16)z);
    return z;
}

static const EFFECT_MODEL_ATTACHMENT *boost_attachment(const ACTOR_DESCRIPTOR *descriptor, uint32 side)
{
    const EFFECT_MODEL_ATTACHMENT *part;
    uint32 kind;

    if (side >= 2)
        return NULL;
    XASSERT(descriptor);

    kind = descriptor->state.geometry_kind;
    if (kind >= sizeof(effect_model_parts) / sizeof(*effect_model_parts))
        return NULL;
    part = &effect_model_parts[kind][side + 1];
    return part->route ? part : NULL;
}

static void capture_geometry(MODEL_BINDING *binding, EFFECT *effect)
{
    uint32 command = effect->command;
    uint32 effect_kind = command >> 6 & 15;
    PROJECTED_VERTEX *projected_vertices = projected_workspace.records;
    FUNCTION_MARKER(0x8002990C, "SLUS_010.53");
    if (effect_kind == 4)
    {
        PROJECTED_VERTEX *edge_start = projected_vertices + 1 * effect->vertex_indices[0];
        PROJECTED_VERTEX *edge_end = projected_vertices + 1 * effect->vertex_indices[1];
        uint32 axis;
        uint32 average_coord;
        for (axis = 0; axis != 3; ++axis)
        {
            average_coord = ((sint32)(edge_start[0].coord[axis] + edge_end[0].coord[axis])) / 2;
            effect->cache.vertex.coord[axis] = average_coord;
        }

        return;
    }
    if (effect_kind == 3 || effect_kind == 6)
    {
        MODEL_TRANSFORM_RANGE model_transforms = binding->transforms;
        uint32 piece_idx = (effect_kind == 3) ? (command >> 14 & 0xFF) : (geometry_model_header(geometry_model_require(binding->geometry)).piece_count - 1u);
        const GEOMETRY_PIECE *piece = geometry_piece_require(model_transform_piece(&model_transforms, piece_idx));
        uint32 vertex_index = ((uint16)geometry_piece_header(piece).vertex_base) + (effect_kind == 3);
        PROJECTED_VERTEX *projected_vertex = projected_vertices + vertex_index;
        effect->vertex_indices[0] = ((uint16)vertex_index);
        effect->cache.vertex = *projected_vertex;
        return;
    }
    if (effect_kind != 5)
        return;
    {
        uint32 subtype = command >> 14 & 0xFF;
        sint32 model_part = (sint8)binding->part_idx;
        const EFFECT_MODEL_ATTACHMENT *attachment;
        const EFFECT_VERTEX_ROUTE *route;
        const GEOMETRY_MODEL *geometry;
        uint32 depth_shift;
        uint32 *screen_positions = projected_workspace.screens;
        sint32 piece_idx;
        const GEOMETRY_PIECE *piece;
        const GEOMETRY_FACE *face;
        sint32 sprite_depth;
        uint32 *center_start_xy;
        if (subtype >= ((sizeof(effect_sprite_parts)) / (sizeof(*effect_sprite_parts))) || ((uint32)model_part) >= ((sizeof(*effect_sprite_parts)) / (sizeof(*(*effect_sprite_parts)))))
        {
            effect->cache.sprite.depth = UINT32_MAX;
            return;
        }
        attachment = &effect_sprite_parts[subtype][model_part];
        route = attachment->route;
        if (!route)
        {
            effect->cache.sprite.depth = UINT32_MAX;
            return;
        }
        geometry = geometry_model_require(binding->geometry);
        depth_shift = geometry_model_header(geometry).flags >> 12;
        piece_idx = geometry_model_header(geometry).piece_count - 1;
        if (route->transform_index != -1)
            piece_idx = route->transform_index;
        MODEL_TRANSFORM_RANGE model_transforms = binding->transforms;
        piece = geometry_piece_require(model_transform_piece(&model_transforms, piece_idx));
        face = (const GEOMETRY_FACE *)geometry_piece_faces(piece, 20 * attachment->part_index + 4, 20);
        sprite_depth = fixed_asr(projected_vertices[1 * face->indices[0]].coord[2], depth_shift & 31);
        effect->cache.sprite.depth = sprite_depth;
        if (sprite_depth <= 0)
            return;
        center_start_xy = &screen_positions[face->indices[(uint32)route->first_vertex]];
        if (route->vertex_count == 1)
        {
            effect->cache.sprite.center[0] = ((uint16)(center_start_xy[0] >> 0));
            effect->cache.sprite.center[1] = ((uint16)(center_start_xy[0] >> 16));
        }
        else
        {
            uint32 *center_end_xy = &screen_positions[face->indices[(uint32)route->second_vertex]];
            sint32 y = ((sint16)((uint16)(center_start_xy[0] >> 16))) + ((sint16)((uint16)(center_end_xy[0] >> 16)));
            effect->cache.sprite.center[0] = ((uint16)((((sint16)((uint16)(center_start_xy[0] >> 0))) + ((sint16)((uint16)(center_end_xy[0] >> 0)))) / 2));
            effect->cache.sprite.center[1] = ((uint16)(y / 2));
        }
        if (model_part >= 2)
        {
            effect->cache.sprite.radius = ((model_part == 2) ? 6 : 4);
            return;
        }
        {
            uint32 *radius_corner2_xy = screen_positions + 1 * face->indices[2];
            uint32 *radius_corner0_xy = screen_positions + 1 * face->indices[0];
            sint32 x = ((sint16)((uint16)(radius_corner0_xy[0] >> 0))) - ((sint16)((uint16)(radius_corner2_xy[0] >> 0)));
            sint32 y = ((sint16)((uint16)(radius_corner0_xy[0] >> 16))) - ((sint16)((uint16)(radius_corner2_xy[0] >> 16)));
            sint32 half_x = ((x < 0) ? (-x) : x) >> 1;
            sint32 half_y = ((y < 0) ? (-y) : y) >> 1;
            effect->cache.sprite.radius = ((half_y < half_x) ? half_x : half_y);
        }
    }
}

sint32 effect_capture_chain(MODEL_BINDING *binding)
{
    sint32 effect_idx = (sint8)binding->effect_head;
    FUNCTION_MARKER(0x80029CA4, "SLUS_010.53");
    if (effect_idx == -1)
        return -1;
    if (((sint8)binding->part_idx) > 0)
    {
        sint32 skip_capture = ((effect_pool.entries + ((uint32)effect_idx))->command >> 6 & 15) < 5;
        if (skip_capture != 0)
            return skip_capture;
    }
    while (effect_idx != -1)
    {
        EFFECT *effect = effect_pool.entries + ((uint32)effect_idx);
        effect_idx = ((sint32)(effect->command << 26)) >> 26;
        capture_geometry(binding, effect);
    }

    return 8 * effect_idx;
}

void effect_draw_part_glow(MODEL_BINDING *binding, uint32 player_index)
{
    uint32 kind = binding->owner.actor.rider->motion.descriptor.state.geometry_kind;
    const EFFECT_MODEL_ATTACHMENT *attachment;
    const EFFECT_VERTEX_ROUTE *route;
    FUNCTION_MARKER(0x80028534, "SLUS_010.53");
    if (kind >= ((sizeof(effect_model_parts)) / (sizeof(*effect_model_parts))))
        return;
    attachment = &effect_model_parts[kind][0];
    route = attachment->route;
    if (!route)
        return;
    const GEOMETRY_MODEL *specification = geometry_model_require(binding->geometry);
    MODEL_TRANSFORM_RANGE model_transforms = binding->transforms;
    uint32 type = geometry_model_header(specification).piece_count;
    const GEOMETRY_PIECE *record = geometry_piece_require(model_transform_piece(&model_transforms, type - 1));
    const GEOMETRY_FACE *part = (const GEOMETRY_FACE *)geometry_piece_faces(record, 20 * attachment->part_index + 4, 20);
    PROJECTED_VERTEX *vertex_base = projected_workspace.records;
    uint32 *screen_base = projected_workspace.screens;
    uint32 scale = geometry_model_header(specification).flags >> 12;
    sint32 depth = fixed_asr(vertex_base[1 * part->indices[0]].coord[2], scale & 31);
    if (depth > 0)
    {
        uint32 *screen0 = &screen_base[part->indices[(uint32)route->first_vertex]];
        uint32 *screen1 = &screen_base[part->indices[(uint32)route->second_vertex]];
        sint32 x0 = (sint16)((uint16)(screen0[0] >> 0));
        sint32 y0 = (sint16)((uint16)(screen0[0] >> 16));
        sint32 x1 = (sint16)((uint16)(screen1[0] >> 0));
        sint32 y1 = (sint16)((uint16)(screen1[0] >> 16));
        sint32 center_x = (x0 + x1) / 2;
        sint32 center_y = (y0 + y1) / 2;
        sint32 delta_x = x0 - x1;
        sint32 delta_y = y0 - y1;
        sint32 radius;
        uint16 center[3];
        SVECTOR quad[4];
        RENDER_CONTEXT *display;
        uint8 *packet;
        uint32 *ordering_table;
        sint32 bucket;
        uint32 *entry;
        uint8 u0;
        uint8 v0;
        uint8 u1;
        uint8 v1;
        uint16 tpage;
        uint16 clut;
        uint32 previous_tag;
        if (delta_x < 0)
            delta_x = -delta_x;
        if (delta_y < 0)
            delta_y = -delta_y;
        radius = 2 * ((delta_y >= delta_x) ? delta_y : delta_x);
        if (((sint32)render_context.projection_distance) >> 2 < depth)
        {
            radius = ((sint32)((uint32)(((uint64)(((sint64)(((sint32)(((uint32)radius) << 12)) / depth)) * ((sint32)(render_context.projection_distance << 12)))) >> 12))) >> 12;
        }
        center[0] = ((uint16)center_x);
        center[1] = ((uint16)center_y);
        center[2] = (uint16)0;
        make_quad(quad, center, ((sint16)((center_x + center_y) * 8)), radius);
        u0 = (uint8)effect_textures[5].u;
        v0 = (uint8)effect_textures[5].v;
        u1 = (uint8)(u0 + effect_textures[5].w - 1);
        v1 = (uint8)(v0 + effect_textures[5].h - 1);
        tpage = effect_textures[5].tpage;
        clut = effect_textures[5].clut[0];
        display = cur_render_context;
        packet = display->packet_cursor;
        ordering_table = display->cur_ot_addr;
        if ((sint64)(packet - display->packet_storage) + 40 >= packet_queue.limit_offset)
            packet = packet_queue_reserve(packet, 40);
        if (((sint32)scene_render.depth_buckets.origin) < 4096)
        {
            sint32 exponent = scene_render.depth_buckets.shift + scene_render.depth_buckets.shift_offsets[(depth >> 12 > 0) + (depth >> 11 > 0)];
            sint32 table_index;
            uint32 base;
            sint32 distance = 3 - ((uint32)exponent);
            table_index = (~(exponent >> 31) & exponent) + ((uint32)(distance >> 31 & distance));
            base = scene_render_depth_offset(table_index) + scene_render.depth_buckets.origin;
            bucket = scene_render.depth_buckets.bucket_offsets[table_index] + (((sint32)(depth - base)) >> (exponent & 31));
        }
        else
        {
            bucket = ((sint32)(depth - scene_render.depth_buckets.origin)) >> (scene_render.depth_buckets.shift & 31);
        }
        {
            sint32 distance = scene_render.depth_buckets.last_bucket - bucket;
            bucket = (~(bucket >> 31) & bucket) + ((uint32)(distance >> 31 & distance));
        }
        if (bucket >= 3)
            bucket -= 3;
        XASSERT(ordering_table && bucket >= 0 && bucket < 1300);

        entry = ordering_table + bucket;
        uint32 *ordering_tag = entry;
        previous_tag = *ordering_tag;
        XASSERT(display->packet_storage && sizeof(POLY_FT4) <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (sizeof(POLY_FT4)));

        POLY_FT4 *poly = (POLY_FT4 *)packet;
        poly->rgbc.rgbc = 0x2E000060;
        poly->tag = previous_tag | 0x09000000;
        *ordering_tag = gpu_packet_link((uintptr)packet);
        poly->p[0].xy.x = quad[0].vx;
        poly->p[0].xy.y = quad[0].vy;
        poly->p[1].xy.x = quad[1].vx;
        poly->p[1].xy.y = quad[1].vy;
        poly->p[2].xy.x = quad[2].vx;
        poly->p[2].xy.y = quad[2].vy;
        poly->p[3].xy.x = quad[3].vx;
        poly->p[3].xy.y = quad[3].vy;
        poly->p[0].uv.u = u0;
        poly->p[0].uv.v = v0;
        poly->p[1].uv.u = u1;
        poly->p[1].uv.v = v0;
        poly->p[2].uv.u = u0;
        poly->p[2].uv.v = v1;
        poly->p[3].uv.u = u1;
        poly->p[3].uv.v = v1;
        poly->p[1].attr = tpage | 0x20;
        display = cur_render_context;
        poly->p[0].attr = clut;
        hd_model_effect_order(binding, player_index, bucket);

        XASSERT(display->packet_storage && 40 <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (40));

        display->packet_cursor = (packet + 40);
    }
}

void effect_draw_part_rect(MODEL_BINDING *binding, uint32 player_index)
{
    sint32 object_part = (sint8)binding->part_idx;
    uint32 scale = geometry_model_header(geometry_model_require(binding->geometry)).flags >> 12;
    uint32 *screen = projected_workspace.screens;
    const EFFECT_TEXTURE *texture;
    uint32 texture_index;
    sint32 x;
    sint32 y;
    sint32 height;
    sint32 width;
    sint32 depth;
    FUNCTION_MARKER(0x80027B80, "SLUS_010.53");
    if (object_part == 6)
    {
        sint32 horizontal = ((sint16)((uint16)(screen[14] >> 0))) - ((sint16)((uint16)(screen[8] >> 0)));
        sint32 vertical = ((sint16)((uint16)(screen[13] >> 16))) - ((sint16)((uint16)(screen[14] >> 16)));
        texture = &effect_textures[3];
        texture_index = 14;
        x = (sint16)((uint16)(screen[14] >> 0));
        y = (sint16)(((uint16)(screen[14] >> 16)) + 6);
        height = -10;
        if (vertical < 0)
            vertical = -vertical;
        width = horizontal * vertical;
    }
    else if (object_part == 7)
    {
        sint32 horizontal = ((sint16)((uint16)(screen[4] >> 0))) - ((sint16)((uint16)(screen[1] >> 0)));
        sint32 vertical = ((sint16)((uint16)(screen[3] >> 16))) - ((sint16)((uint16)(screen[4] >> 16)));
        texture = &effect_textures[10];
        texture_index = 4;
        x = (sint16)((uint16)(screen[4] >> 0));
        y = (sint16)(((uint16)(screen[4] >> 16)) + 4);
        height = -10;
        if (vertical < 0)
            vertical = -vertical;
        width = 2 * horizontal * vertical;
    }
    else if (object_part == 8)
    {
        sint32 horizontal = ((sint16)((uint16)(screen[1] >> 0))) - ((sint16)((uint16)(screen[4] >> 0)));
        sint32 vertical = ((sint16)((uint16)(screen[2] >> 16))) - ((sint16)((uint16)(screen[1] >> 16)));
        texture = &effect_textures[4];
        texture_index = 1;
        x = (sint16)((uint16)(screen[1] >> 0));
        y = (sint16)(((uint16)(screen[1] >> 16)) - 4);
        height = 10;
        if (vertical < 0)
            vertical = -vertical;
        width = horizontal * (vertical + 3);
    }
    else
    {
        return;
    }
    depth = fixed_asr(projected_workspace.records[texture_index].coord[2], scale & 31);
    if (depth > 0)
    {
        RENDER_CONTEXT *display;
        uint8 *packet;
        uint32 *ordering_table;
        sint32 bucket;
        uint32 *entry;
        uint8 u0 = (uint8)texture->u;
        uint8 v0 = (uint8)texture->v;
        uint8 u1 = (uint8)(u0 + texture->w - 1);
        uint8 v1 = (uint8)(v0 + texture->h - 1);
        if (width >= 201)
            width = 200;
        if (((sint32)render_context.projection_distance) >> 2 >= depth)
        {
            if (width < -200)
                width = -200;
        }
        else
        {
            width = (sint32)((((sint64)(((sint32)(((uint32)width) << 12)) / depth)) * ((sint32)(render_context.projection_distance << 12))) >> 24);
        }
        display = cur_render_context;
        packet = display->packet_cursor;
        ordering_table = display->cur_ot_addr;
        if ((sint64)(packet - display->packet_storage) + 40 >= packet_queue.limit_offset)
            packet = packet_queue_reserve(packet, 40);
        if (((sint32)scene_render.depth_buckets.origin) < 4096)
        {
            sint32 exponent = ((sint32)scene_render.depth_buckets.shift) + scene_render.depth_buckets.shift_offsets[depth >> 12 > 0] + (depth >> 11 > 0);
            sint32 table_index = exponent;
            sint32 base;
            if (table_index < 0)
                table_index = 0;
            if (table_index > 3)
                table_index = 3;
            base = scene_render_depth_offset(table_index) + ((sint32)scene_render.depth_buckets.origin);
            bucket = scene_render.depth_buckets.bucket_offsets[table_index] + (((sint32)((uint32)(depth - base))) >> (exponent & 31));
        }
        else
        {
            bucket = ((sint32)((uint32)(depth - ((sint32)scene_render.depth_buckets.origin)))) >> (scene_render.depth_buckets.shift & 31);
        }
        if (bucket < 0)
            bucket = 0;
        if (bucket > ((sint32)scene_render.depth_buckets.last_bucket))
            bucket = scene_render.depth_buckets.last_bucket;
        XASSERT(ordering_table && bucket >= 0 && bucket < 1300);

        entry = ordering_table + bucket;
        XASSERT(display->packet_storage && sizeof(POLY_FT4) <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (sizeof(POLY_FT4)));

        POLY_FT4 *poly = (POLY_FT4 *)packet;
        poly->rgbc.rgbc = 0x2F000000;
        uint32 *ordering_tag = entry;
        poly->tag = (*ordering_tag) | 0x09000000;
        *ordering_tag = gpu_packet_link((uintptr)packet);
        poly->p[0].xy.x = ((uint16)x);
        poly->p[0].xy.y = ((uint16)y);
        poly->p[1].xy.x = (sint16)((uint16)(x + width));
        poly->p[1].xy.y = ((uint16)y);
        poly->p[2].xy.x = ((uint16)x);
        poly->p[2].xy.y = (sint16)((uint16)(y + height));
        poly->p[3].xy.x = (sint16)((uint16)(x + width));
        poly->p[3].xy.y = (sint16)((uint16)(y + height));
        poly->p[0].uv.u = u0;
        poly->p[0].uv.v = v0;
        poly->p[1].uv.u = u1;
        poly->p[1].uv.v = v0;
        poly->p[2].uv.u = u0;
        poly->p[2].uv.v = v1;
        poly->p[3].uv.u = u1;
        poly->p[3].uv.v = v1;
        poly->p[1].attr = texture->tpage | 0x20;
        poly->p[0].attr = texture->clut[0];
        hd_model_effect_order(binding, player_index, bucket);

        XASSERT(display->packet_storage && 40 <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (40));

        display->packet_cursor = (packet + 40);
        return;
    }
}

void effect_draw_shadow(MODEL_BINDING *binding, uint32 player_index, const sint32 position[3], const sint16 direction[3])
{
    sint16 shadow_dir[3];
    sint32 dot = vector3_dot(direction, sun_state.direction);
    sint16 plane[3];
    sint32 reciprocal;
    sint32 world[4][3];
    RACE_VIEW *player = race_views[player_index];
    uint32 corner;
    MATRIX matrix;
    sint32 screens[4];
    sint32 depths[4];
    sint32 flags[4];
    sint32 average_depth;
    FUNCTION_MARKER(0x80026960, "SLUS_010.53");
    plane[0] = sun_state.direction[0];
    plane[1] = sun_state.direction[1];
    plane[2] = sun_state.direction[2];
    if (((dot < 0) ? (-dot) : dot) <= 46339)
    {
        sint16 axis[3];
        sint16 cross[3];
        sint16 adjusted[3];
        uint32 component;
        for (component = 0; component != 3; ++component)
        {
            axis[component] = direction[component];
        }

        cross[0] = (sint16)((axis[1] * plane[2] - axis[2] * plane[1]) >> 12);
        cross[1] = (sint16)((axis[2] * plane[0] - axis[0] * plane[2]) >> 12);
        cross[2] = (sint16)((axis[0] * plane[1] - axis[1] * plane[0]) >> 12);
        adjusted[0] = (sint16)((cross[1] * axis[2] - cross[2] * axis[1]) >> 12);
        adjusted[1] = (sint16)((cross[2] * axis[0] - cross[0] * axis[2]) >> 12);
        adjusted[2] = (sint16)((cross[0] * axis[1] - cross[1] * axis[0]) >> 12);
        for (component = 0; component != 3; ++component)
        {
            shadow_dir[component] = adjusted[component];
        }

        vector3_normalize(shadow_dir);
        vector3_combine_short(direction, shadow_dir, shadow_dir, 46340, 46340);
        for (component = 0; component != 3; ++component)
        {
            plane[component] = shadow_dir[component];
        }

        dot = vector3_dot(direction, shadow_dir);
    }
    if (dot >= 0)
    {
        reciprocal = 0x80000000 / ((dot >> 1) + ((dot - 2) >> 31));
    }
    else
    {
        sint32 magnitude = -dot;
        reciprocal = -((sint32)(0x80000000 / ((magnitude >> 1) + ((magnitude - 2) >> 31))));
    }
    for (corner = 0; corner != 4; ++corner)
    {
        const ACTOR_SPATIAL *spatial = model_owner_spatial(binding);
        XASSERT(spatial);
        if (!spatial)
            return;
        const sint32 *origin = spatial->geometry.vertices[(3 - corner)].values;
        uint32 component;
        uint32 sum = 0;
        for (component = 0; component != 3; ++component)
        {
            sum += (uint32)fixed_mul(position[component] - (uint32)origin[component], direction[component] * 16);
        }

        for (component = 0; component != 3; ++component)
        {
            sint32 offset = (sint32)fixed_mul(plane[component] * 16, ((sint32)((((sint64)((sint32)sum)) * reciprocal) >> 16)));
            world[corner][component] = origin[component] + offset;
        }
    }

    memset(&matrix, 0, sizeof(matrix));
    memcpy(matrix.m, player->rotation.matrix.m, 18);
    SetRotMatrix(&matrix);
    SetTransMatrix(&matrix);
    for (corner = 0; corner != 4; ++corner)
    {
        uint32 source_corner = (corner < 2) ? corner : (5 - corner);
        SVECTOR vertex;
        vertex.vx = (sint16)((world[source_corner][0] >> 10) - ((uint16)player->scaled_position[0]));
        vertex.vy = (sint16)((world[source_corner][1] >> 10) - ((uint16)player->scaled_position[1]));
        vertex.vz = (sint16)((world[source_corner][2] >> 10) - ((uint16)player->scaled_position[2]));
        vertex.pad = 0;
        depths[corner] = gte_project(&vertex, &screens[corner], &flags[corner]);
    }

    average_depth = (depths[0] + depths[1] + depths[2] + depths[3]) / 4;
    if (((uint32)average_depth & 0x20000000) == 0)
    {
        const EFFECT_TEXTURE *texture = &effect_textures[0];
        RENDER_CONTEXT *display = cur_render_context;
        uint8 *packet = display->packet_cursor;
        uint32 *ordering_table = display->cur_ot_addr;
        sint32 depth = average_depth * 4;
        sint32 bucket;
        uint32 *entry;
        uint8 u0 = (uint8)texture->u;
        uint8 v0 = (uint8)texture->v;
        uint8 u1 = (uint8)(u0 + texture->w - 1);
        uint8 v1 = (uint8)(v0 + texture->h - 1);
        if ((sint64)(packet - display->packet_storage) + 40 >= packet_queue.limit_offset)
            packet = packet_queue_reserve(packet, 40);
        if (((sint32)scene_render.depth_buckets.origin) < 4096)
        {
            sint32 exponent = ((sint32)scene_render.depth_buckets.shift) + scene_render.depth_buckets.shift_offsets[depth >> 12 > 0] + (depth >> 11 > 0);
            sint32 table_index = exponent;
            sint32 base;
            if (table_index < 0)
                table_index = 0;
            if (table_index > 3)
                table_index = 3;
            base = scene_render_depth_offset(table_index) + ((sint32)scene_render.depth_buckets.origin);
            bucket = scene_render.depth_buckets.bucket_offsets[table_index] + (((sint32)((uint32)(depth - base))) >> (exponent & 31));
        }
        else
        {
            bucket = ((sint32)((uint32)(depth - ((sint32)scene_render.depth_buckets.origin)))) >> (scene_render.depth_buckets.shift & 31);
        }
        if (bucket < 0)
            bucket = 0;
        if (bucket > ((sint32)scene_render.depth_buckets.last_bucket))
            bucket = scene_render.depth_buckets.last_bucket;
        XASSERT(ordering_table && bucket >= 0 && bucket < 1300);

        entry = ordering_table + bucket;
        XASSERT(display->packet_storage && sizeof(POLY_FT4) <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (sizeof(POLY_FT4)));

        POLY_FT4 *poly = (POLY_FT4 *)packet;
        poly->rgbc.rgbc = 0x2F000000;
        uint32 *ordering_tag = entry;
        poly->tag = (*ordering_tag) | 0x09000000;
        *ordering_tag = gpu_packet_link((uintptr)packet);
        poly->p[0].xy.xy = screens[0];
        poly->p[1].xy.xy = screens[1];
        poly->p[2].xy.xy = screens[2];
        poly->p[3].xy.xy = screens[3];
        poly->p[0].uv.u = u0;
        poly->p[0].uv.v = v0;
        poly->p[1].uv.u = u1;
        poly->p[1].uv.v = v0;
        poly->p[2].uv.u = u0;
        poly->p[2].uv.v = v1;
        poly->p[3].uv.u = u1;
        poly->p[3].uv.v = v1;
        poly->p[1].attr = texture->tpage;
        poly->p[0].attr = texture->clut[0];
        XASSERT(display->packet_storage && 40 <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (40));

        display->packet_cursor = (packet + 40);
    }
    return;
}

void effect_draw_cached_shadow(MODEL_BINDING *binding, uint32 player_index, const sint32 position[3], const sint16 direction[3])
{
    const GEOMETRY_MODEL *specification = geometry_model_require(binding->geometry);
    PROJECTED_VERTEX *vertex_base = projected_workspace.records;
    uint32 scale = geometry_model_header(specification).flags >> 12;
    const uint8 *list = geometry_model_section(specification, 3, 0, 4);
    uint32 count;
    memcpy(&count, list, sizeof(count));
    RENDER_CONTEXT *display = cur_render_context;
    uint8 *packet = display->packet_cursor;
    PLANAR_SHADOW_CACHE *cache = &scene_render.planar_shadow;
    uint32 refresh = cache->refresh_count;
    XASSERT(count <= ((UINT32_MAX - 4u) / 8u));

    geometry_model_section(specification, 3, 0, 4 + 8 * count);
    FUNCTION_MARKER(0x80025EE0, "SLUS_010.53");
    if ((sint64)(packet - display->packet_storage) + 36 * count >= packet_queue.limit_offset)
    {
        packet = packet_queue_reserve(packet, 36 * count);
        display->packet_cursor = packet;
    }
    if (cache->refresh_group == refresh)
    {
        RACE_VIEW *player = race_views[player_index];
        ACTOR_DIRECTION input_dir;
        ACTOR_DIRECTION light_dir;
        ACTOR_DIRECTION camera_delta;
        VEC3 view_dir_wide;
        VEC3 view_light_wide;
        VEC3 view_delta;
        ACTOR_DIRECTION view_dir;
        ACTOR_DIRECTION view_light;
        sint32 dot_sum = 0;
        sint32 reciprocal;
        sint32 projection;
        uint32 component;
        for (component = 0; component != 3; ++component)
        {
            input_dir.values[component] = direction[component];
            light_dir.values[component] = sun_state.direction[component];
            camera_delta.values[component] = (sint16)((position[component] >> 10) - ((uint16)player->scaled_position[component]));
        }

        vector3_rotate_basis_saturated(player->rotation.coefficients, input_dir.values, view_dir_wide.values);
        vector3_rotate_basis_saturated(player->rotation.coefficients, light_dir.values, view_light_wide.values);
        vector3_rotate_basis_saturated(player->rotation.coefficients, camera_delta.values, view_delta.values);
        for (component = 0; component != 3; ++component)
        {
            view_dir.values[component] = (sint16)view_dir_wide.values[component];
            view_light.values[component] = (sint16)view_light_wide.values[component];
            dot_sum += view_dir.values[component] * view_light.values[component];
        }

        dot_sum >>= 8;
        cache->reciprocal = dot_sum;
        if (((dot_sum < 0) ? (-dot_sum) : dot_sum) <= 46339)
        {
            ACTOR_DIRECTION normal_cross;
            ACTOR_DIRECTION adjusted_light;
            normal_cross.x = (sint16)((view_dir.y * view_light.z - view_dir.z * view_light.y) >> 12);
            normal_cross.y = (sint16)((view_dir.z * view_light.x - view_dir.x * view_light.z) >> 12);
            normal_cross.z = (sint16)((view_dir.x * view_light.y - view_dir.y * view_light.x) >> 12);
            adjusted_light.x = (sint16)((normal_cross.y * view_dir.z - normal_cross.z * view_dir.y) >> 12);
            adjusted_light.y = (sint16)((normal_cross.z * view_dir.x - normal_cross.x * view_dir.z) >> 12);
            adjusted_light.z = (sint16)((normal_cross.x * view_dir.y - normal_cross.y * view_dir.x) >> 12);
            vector3_normalize(adjusted_light.values);
            view_light = adjusted_light;

            for (component = 0; component != 3; ++component)
            {
                sint32 direction_term = (sint32)((((sint64)view_dir.values[component]) * 16 * 46340) >> 16);
                sint32 light_term = (sint32)((((sint64)view_light.values[component]) * 16 * 46340) >> 16);
                view_light.values[component] = (sint16)((direction_term + light_term) >> 4);
            }

            dot_sum = 0;
            for (component = 0; component != 3; ++component)
            {
                dot_sum += view_dir.values[component] * view_light.values[component];
            }

            dot_sum >>= 8;
            cache->reciprocal = dot_sum;
        }
        if (dot_sum >= 0)
        {
            reciprocal = 0x80000000 / ((dot_sum >> 1) + ((dot_sum - 2) >> 31));
        }
        else
        {
            sint32 magnitude = -dot_sum;
            reciprocal = -((sint32)(0x80000000 / ((magnitude >> 1) + ((magnitude - 2) >> 31))));
        }
        cache->reciprocal = reciprocal;
        {
            uint32 projection_dot = 0;
            for (component = 0; component != 3; ++component)
            {
                projection_dot += (uint32)fixed_mul(view_delta.values[component], view_dir.values[component] * 16);
            }

            projection = (sint32)((((sint64)((sint32)projection_dot)) * reciprocal) >> 16);
        }
        for (component = 0; component != 3; ++component)
        {
            sint32 translation = (sint32)fixed_mul(projection, view_light.values[component] * 16);
            cache->translation[component] = translation;
        }

        {
            sint32 diagonal[3];
            for (component = 0; component != 3; ++component)
            {
                diagonal[component] = fixed_asr(view_dir.values[component] * view_light.values[component], 12);
            }

            cache->rotation[0][0] = (sint16)(diagonal[1] + diagonal[2]);
            cache->rotation[0][1] = (sint16) - ((sint32)fixed_asr(view_light.x * view_dir.y, 12));
            cache->rotation[0][2] = (sint16) - ((sint32)fixed_asr(view_light.x * view_dir.z, 12));
            cache->rotation[1][0] = (sint16) - ((sint32)fixed_asr(view_light.y * view_dir.x, 12));
            cache->rotation[1][1] = (sint16)(diagonal[0] + diagonal[2]);
            cache->rotation[1][2] = (sint16) - ((sint32)fixed_asr(view_light.y * view_dir.z, 12));
            cache->rotation[2][0] = (sint16) - ((sint32)fixed_asr(view_light.z * view_dir.x, 12));
            cache->rotation[2][1] = (sint16) - ((sint32)fixed_asr(view_light.z * view_dir.y, 12));
            cache->rotation[2][2] = (sint16)(diagonal[0] + diagonal[1]);
        }
        refresh = cache->refresh_count;
    }
    cache->refresh_count = refresh - 1;
    {
        MATRIX matrix;
        const MODEL_SHADOW_FACE *indices = (const MODEL_SHADOW_FACE *)(list + 4);
        sint32 reciprocal = cache->reciprocal;
        uint32 primitive;
        memset(&matrix, 0, sizeof(matrix));
        memcpy(matrix.m, cache->rotation, sizeof(matrix.m));
        memcpy(matrix.t, cache->translation, sizeof(matrix.t));
        SetRotMatrix(&matrix);
        SetTransMatrix(&matrix);
        for (primitive = 0; primitive != count; ++primitive, ++indices)
        {
            sint32 screens[4];
            sint32 depths[4];
            sint32 flags[4];
            uint32 vertex;
            sint32 average_depth;
            sint32 bucket;
            uint32 *ordering_table;
            uint32 *entry;
            for (vertex = 0; vertex != 4; ++vertex)
            {
                PROJECTED_VERTEX *source = vertex_base + 1 * indices->vertices[vertex];
                SVECTOR input;
                uint32 component;
                sint16 shadow_coord[3];
                for (component = 0; component != 3; ++component)
                {
                    sint32 vertex_component = source[0].coord[component];
                    vertex_component >>= scale & 31;
                    shadow_coord[component] = (sint16)((((sint64)vertex_component) * reciprocal) >> 16);
                }

                input.vx = shadow_coord[0];
                input.vy = shadow_coord[1];
                input.vz = shadow_coord[2];
                input.pad = 0;
                depths[vertex] = gte_project_full_depth(&input, &screens[vertex], &flags[vertex]);
            }

            average_depth = AverageZ4(depths[0], depths[1], depths[2], depths[3]);
            average_depth = ((uint32)average_depth) << 2;
            if (average_depth < 0)
                continue;
            bucket = scene_render_depth_bucket(average_depth);
            ordering_table = display->cur_ot_addr;
            XASSERT(ordering_table && bucket >= 0 && bucket < 1300);

            entry = ordering_table + bucket;
            packet = display->packet_cursor;
            XASSERT(display->packet_storage && 36 <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (36));

            display->packet_cursor = (packet + 36);
            XASSERT(display->packet_storage && 36 <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (36));

            uint32 *commands = (uint32 *)packet;
            POLY_F4 *poly = (POLY_F4 *)(commands + 2);
            commands[0] = 0x08000000;
            commands[1] = 0xE1000740;
            commands[2] = 0xE6000003;
            poly->rgbc.rgbc = sun_state.shadow_color | 0x2A000000;
            poly->p[0].xy = screens[0];
            poly->p[1].xy = screens[1];
            poly->p[2].xy = screens[3];
            poly->p[3].xy = screens[2];
            commands[8] = 0xE6000000;
            uint32 *ordering_tag = entry;
            commands[0] = commands[0] & 0xFF000000 | (*ordering_tag) & 0x00FFFFFF;
            *ordering_tag = (*ordering_tag) & 0xFF000000 | gpu_packet_link((uintptr)packet);
        }
    }
    return;
}

static void transform_position(const sint32 position[3], uint16 output[3], uint32 player_index)
{
    RACE_VIEW *player = race_views[player_index];
    sint16 input[3];
    MATRIX identity;
    uint32 row;

    FUNCTION_MARKER(0x80028E8C, "SLUS_010.53");
    for (row = 0; row != 3; ++row)
    {
        input[row] = (sint16)(((uint16)position[row]) - ((uint16)player->scaled_position[row]));
    }
    for (row = 0; row != 3; ++row)
    {
        sint64 row_dot = 0;
        uint32 column;

        for (column = 0; column != 3; ++column)
        {
            row_dot += (sint16)((uint16)player->rotation.matrix.m[row][column]) * input[column];
        }
        output[row] = (uint16)(row_dot >> 12);
    }
    memset(&identity, 0, sizeof(identity));
    identity.m[0][0] = 4096;
    identity.m[1][1] = 4096;
    identity.m[2][2] = 4096;
    SetRotMatrix(&identity);
    SetTransMatrix(&identity);
}

static void project_position(const sint32 position[3], uint16 output[3], uint32 player_index)
{
    transform_position(position, output, player_index);
}

static uint32 make_trail_quad(SVECTOR vertices[4], const sint32 position[3], const uint16 center[3], uint32 player_index)
{
    uint16 transformed[3];
    sint16 depth;

    FUNCTION_MARKER(0x80029174, "SLUS_010.53");
    transform_position(position, transformed, player_index);
    depth = transformed[2];
    if (depth < 64)
        depth = 64;
    vertices[1].vx = (uint16)(center[0] + 13);
    vertices[1].vy = center[1];
    vertices[1].vz = center[2];
    vertices[0].vx = (uint16)(center[0] - 13);
    vertices[0].vy = center[1];
    vertices[0].vz = center[2];
    vertices[3].vx = (uint16)(transformed[0] + 13);
    vertices[3].vy = transformed[1];
    vertices[3].vz = depth;
    vertices[2].vx = (uint16)(transformed[0] - 13);
    vertices[2].vy = transformed[1];
    vertices[2].vz = depth;
    return 0;
}

static sint32 project_quad(const SVECTOR vertices[4], sint32 screens[4])
{
    sint32 total = 0;
    uint32 index;

    for (index = 0; index != 4; ++index)
    {
        const SVECTOR *source = vertices + index;
        SVECTOR vertex;
        sint32 flags;

        vertex.vx = source->vx;
        vertex.vy = source->vy;
        vertex.vz = source->vz;
        vertex.pad = 0;
        total += gte_project(&vertex, &screens[index], &flags);
    }
    return total / 4 * 4;
}

static uint32 draw_colored_quad(const SVECTOR vertices[4], uint32 flags, uint32 texture_index, uint32 clut_index, uint32 command)
{
    const EFFECT_TEXTURE *texture = &effect_textures[texture_index];
    RENDER_CONTEXT *display = cur_render_context;
    uint8 *packet = display->packet_cursor;
    uint32 *ordering_table = display->cur_ot_addr;
    uint32 vertex;
    sint32 depth;
    sint32 bucket;
    uint32 *entry;
    uint8 u0;
    uint8 v0;
    uint8 u1;
    uint8 v1;

    FUNCTION_MARKER(0x8002926C, "SLUS_010.53");
    if ((sint64)(packet - display->packet_storage) + 40 >= packet_queue.limit_offset)
        packet = packet_queue_reserve(packet, 40);
    xport_gte_write_data(0, ((uint16)vertices[0].vx) | (uint32)(uint16)vertices[0].vy << 16);
    xport_gte_write_data(1, (uint16)vertices[0].vz);
    xport_gte_execute(0x180001);
    XASSERT(display->packet_storage && sizeof(POLY_FT4) <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (sizeof(POLY_FT4)));

    POLY_FT4 *poly = (POLY_FT4 *)packet;
    poly->p[0].xy.xy = xport_gte_read_data(14);
    for (vertex = 0; vertex != 3; ++vertex)
    {
        xport_gte_write_data(2 * vertex, ((uint16)vertices[vertex + 1].vx) | (uint32)(uint16)vertices[vertex + 1].vy << 16);
        xport_gte_write_data(2 * vertex + 1, (uint16)vertices[vertex + 1].vz);
    }
    xport_gte_execute(0x280030);
    poly->p[1].xy.xy = xport_gte_read_data(12);
    poly->p[2].xy.xy = xport_gte_read_data(13);
    poly->p[3].xy.xy = xport_gte_read_data(14);
    xport_gte_execute(0x168002E);
    depth = xport_gte_read_data(7) << 2;
    bucket = scene_render_depth_bucket(depth);
    if (bucket < 0)
        bucket = 0;
    if (bucket >= ((sint32)packet_queue.ot_words))
        bucket = ((sint32)packet_queue.ot_words) - 1;
    XASSERT(ordering_table && bucket >= 0 && bucket < 1300);

    entry = ordering_table + bucket;
    uint32 *ordering_tag = entry;
    poly->tag = *ordering_tag | 0x09000000;
    *ordering_tag = gpu_packet_link((uintptr)packet);
    poly->rgbc.rgbc = (flags & 1) != 0 ? command | 0x2E000000 : 0x2F000000;
    u0 = ((uint8)texture->u);
    v0 = ((uint8)texture->v);
    u1 = (uint8)(u0 + ((uint8)texture->w) - 1);
    v1 = (uint8)(v0 + ((uint8)texture->h) - 1);
    poly->p[0].uv.u = u0;
    poly->p[0].uv.v = v1;
    poly->p[1].uv.u = u0;
    poly->p[1].uv.v = v0;
    poly->p[2].uv.u = u1;
    poly->p[2].uv.v = v1;
    poly->p[3].uv.u = u1;
    poly->p[3].uv.v = v0;
    poly->p[1].attr = (flags & 2) != 0 ? texture->tpage & 0xFF9F | 0x20u : texture->tpage | 0x60u;
    poly->p[0].attr = texture->clut[clut_index];
    const UV source_uv[4] = {
        {.u = u0, .v = v1},
        {.u = u0, .v = v0},
        {.u = u1, .v = v1},
        {.u = u1, .v = v0},
    };
    hd_effect_quad(source_uv, (flags & 2u) ? (texture->tpage & 0xFF9Fu) | 0x20u : texture->tpage | 0x60u, texture->clut[clut_index], command, (flags & 1u) == 0, bucket, texture_index == 1 ? 0u : 1u);

    XASSERT(display->packet_storage && 40 <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (40));

    display->packet_cursor = (packet + 40);
    return 0x800D6CB8;
}

static uint32 draw_textured_quad(const SVECTOR vertices[4], uint32 flags, uint32 texture_index, uint32 uv_variant)
{
    const EFFECT_TEXTURE *texture = &effect_textures[texture_index];
    const UV *offsets = effect_uv_offsets[uv_variant];
    RENDER_CONTEXT *display = cur_render_context;
    uint8 *packet = display->packet_cursor;
    uint32 *ordering_table = display->cur_ot_addr;
    sint32 screens[4];
    sint32 bucket;
    uint32 *entry;
    uint32 index;

    FUNCTION_MARKER(0x800295AC, "SLUS_010.53");
    if ((sint64)(packet - display->packet_storage) + 40 >= packet_queue.limit_offset)
        packet = packet_queue_reserve(packet, 40);
    bucket = scene_render_depth_bucket(project_quad(vertices, screens));
    if (bucket < 0)
        bucket = 0;
    if (bucket >= ((sint32)packet_queue.ot_words))
        bucket = ((sint32)packet_queue.ot_words) - 1;
    XASSERT(ordering_table && bucket >= 0 && bucket < 1300);

    entry = ordering_table + bucket;
    XASSERT(display->packet_storage && sizeof(POLY_FT4) <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (sizeof(POLY_FT4)));

    POLY_FT4 *poly = (POLY_FT4 *)packet;
    uint32 *ordering_tag = entry;
    poly->tag = *ordering_tag | 0x09000000;
    *ordering_tag = gpu_packet_link((uintptr)packet);
    poly->rgbc.rgbc = (flags & 1) != 0 ? 0x2E000000 : 0x2F000000;
    for (index = 0; index != 4; ++index)
    {
        poly->p[index].xy.xy = screens[index];
        poly->p[index].uv.u = (uint8)(((uint8)texture->u) + offsets[index].u);
        poly->p[index].uv.v = (uint8)(((uint8)texture->v) + offsets[index].v);
    }
    poly->p[1].attr = (flags & 2) != 0 ? texture->tpage & 0xFF9F | 0x20u : texture->tpage | 0x60u;
    poly->p[0].attr = texture->clut[0];
    UV source_uv[4];
    for (uint32 corner = 0; corner < 4; ++corner)
    {
        source_uv[corner] = (UV){.u = (uint8)(texture->u + offsets[corner].u), .v = (uint8)(texture->v + offsets[corner].v)};
    }
    hd_effect_quad(source_uv, (flags & 2u) ? (texture->tpage & 0xFF9Fu) | 0x20u : texture->tpage | 0x60u, texture->clut[0], 0, (flags & 1u) == 0, bucket, 0);

    XASSERT(display->packet_storage && 40 <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (40));

    display->packet_cursor = (packet + 40);
    return 0x800D6CB8;
}

static void draw_sprite(MODEL_BINDING *binding, EFFECT *effect)
{
    uint32 draw_mode = effect->command >> 10 & 0xF;
    sint32 depth = effect->cache.sprite.depth;
    sint32 radius;
    SVECTOR quad[4];
    const EFFECT_TEXTURE *texture;
    RENDER_CONTEXT *frame;
    uint8 *packet;
    uint32 *ordering_table;
    sint32 bucket;
    uint32 *ordering_slot;
    uint8 u0;
    uint8 v0;
    uint8 u1;
    uint8 v1;
    FUNCTION_MARKER(0x8002AB14, "SLUS_010.53");
    if (draw_mode == 0 || depth <= 0)
        return;
    XASSERT(binding);

    if (((sint8)binding->part_idx) < 2)
    {
        effect->radius = ((uint16)(2 * ((uint16)effect->cache.sprite.radius)));
        if (((sint32)render_context.projection_distance) >> 2 < depth)
        {
            effect->cache.sprite.radius = ((uint32)((((sint64)((sint32)((effect->cache.sprite.radius << 12) / depth))) * (((sint64)((sint32)render_context.projection_distance)) << 12)) >> 24));
        }
        radius = effect->cache.sprite.radius;
        if (effect->radius >= radius)
        {
            if ((uint32)effect->radius < 6)
                radius = 12;
            else
                radius = 2 * effect->radius;
        }
        else if (radius < 6)
        {
            radius = 12;
        }
        else
        {
            radius *= 2;
        }
        effect->cache.sprite.radius = radius;
    }
    if (((sint8)effect->animation.sprite.phase) != 0)
        effect->cache.sprite.radius <<= 1;
    effect->cache.sprite.center[2] = (uint16)0;
    make_quad(quad, effect->cache.sprite.center, 8 * (((sint16)effect->cache.sprite.center[0]) + ((sint16)effect->cache.sprite.center[1])), effect->cache.sprite.radius);
    texture = &effect_textures[(sint8)effect->animation.sprite.tex_id];
    frame = cur_render_context;
    packet = frame->packet_cursor;
    ordering_table = frame->cur_ot_addr;
    if ((sint64)(packet - frame->packet_storage) + 40 >= packet_queue.limit_offset)
        packet = packet_queue_reserve(packet, 40);
    bucket = scene_render_depth_bucket(depth);
    if (bucket >= 3)
        bucket -= 3;
    XASSERT(ordering_table && bucket >= 0 && bucket < 1300);

    ordering_slot = ordering_table + bucket;
    XASSERT(frame->packet_storage && sizeof(POLY_FT4) <= frame->packet_bytes && (uintptr)packet >= (uintptr)frame->packet_storage && (uintptr)packet - (uintptr)frame->packet_storage <= frame->packet_bytes - (sizeof(POLY_FT4)));

    POLY_FT4 *poly = (POLY_FT4 *)packet;
    sint32 sprite_phase = (sint8)effect->animation.sprite.phase;
    XASSERT(sprite_phase >= 0 && sprite_phase < EFFECT_SPRITE_PHASE_COUNT);

    poly->rgbc.rgbc = sprite_phase_styles[sprite_phase].rgb | 0x2E000000;
    uint32 *ordering_tag = ordering_slot;
    poly->tag = (*ordering_tag) | 0x09000000;
    *ordering_tag = gpu_packet_link((uintptr)packet);
    setXY4(poly, quad[0].vx, quad[0].vy, quad[1].vx, quad[1].vy, quad[2].vx, quad[2].vy, quad[3].vx, quad[3].vy);
    u0 = (uint8)texture->u;
    v0 = (uint8)texture->v;
    u1 = (uint8)(u0 + ((uint8)texture->w) - 1);
    v1 = (uint8)(v0 + ((uint8)texture->h) - 1);
    poly->p[0].uv.u = u0;
    poly->p[0].uv.v = v0;
    poly->p[1].uv.u = u1;
    poly->p[1].uv.v = v0;
    poly->p[2].uv.u = u0;
    poly->p[2].uv.v = v1;
    poly->p[3].uv.u = u1;
    poly->p[3].uv.v = v1;
    poly->p[1].attr = texture->tpage | 0x20;
    poly->p[0].attr = texture->clut[0];
    hd_effect_sprite_order(bucket);

    XASSERT(frame->packet_storage && 40 <= frame->packet_bytes && (uintptr)packet >= (uintptr)frame->packet_storage && (uintptr)packet - (uintptr)frame->packet_storage <= frame->packet_bytes - (40));

    frame->packet_cursor = (packet + 40);
}

static uint32 effect_draw(MODEL_BINDING *binding, EFFECT *effect, uint32 age, uint32 player_index, uint32 *output_flags)
{
    uint32 effect_kind = effect->command >> 6 & 0xF;
    uint16 center[3];
    VEC3 position;
    SVECTOR quad[4];
    sint32 variant;
    uint32 component;
    FUNCTION_MARKER(0x8002A2C8, "SLUS_010.53");
    const ACTOR_SPATIAL *spatial = NULL;
    if (effect_kind == 2 || effect_kind == 3 || effect_kind == 7)
    {
        spatial = model_owner_spatial(binding);
        XASSERT(spatial);
        if (!spatial)
            return 0;
        sint32 material = (sint8)spatial->collision.material;
        XASSERT((material >= 0) && (material < 16));
        if (material < 0 || material >= 16)
            return 0;
        variant = effect_material_variants[material];
    }
    switch (effect_kind)
    {
        case 1:
            project_position(effect->target_pos.values, center, player_index);
            for (component = 0; component != 3; ++component)
            {
                position.values[component] = effect->pos.values[component] - effect->delta.values[component];
            }

            if (make_trail_quad(quad, position.values, center, player_index) == 0)
                return draw_colored_quad(quad, 2, 3, 0, 25700);
            return 25700;

        case 2:
        {
            uint32 required = ((effect->command >> 14 & 0xFF) == 2) ? 4 : 8;
            XASSERT(binding->owner.kind == MODEL_OWNER_RIDER);

            if ((binding->owner.actor.rider->motion.state_flags & required) != 0 && ((*output_flags) & 4) == 0)
            {
                vector3_scale_short(((effect->duration != 0) ? (((cur_session->race_ticks - effect->start_ticks) << 17) / effect->duration) : 0), spatial->direction.values, effect->delta.values);
                for (component = 0; component != 3; ++component)
                {
                    position.values[component] = effect->target_pos.values[component] - (effect->delta.values[component] >> 10);
                }

                *output_flags |= 4;
                project_position(effect->target_pos.values, center, player_index);
                if (make_trail_quad(quad, position.values, center, player_index) == 0)
                    draw_colored_quad(quad, 0, 1, variant == 2, 25650);
            }
            uint32 before_fade = age < 76;
            if ((effect->command >> 14 & 0xFF) == 0)
            {
                make_quad(quad, effect->proj, ((sint16)effect->angle), effect->radius + ((sint32)age));
                return draw_colored_quad(quad, 0, 2, (uint32)(variant + (age >= 76)), 25650);
            }
            return before_fade;
        }

        case 3:
            project_position(effect->target_pos.values, center, player_index);
            for (component = 0; component != 3; ++component)
            {
                position.values[component] = effect->pos.values[component] - effect->delta.values[component];
            }

            uint32 material_trail_status = make_trail_quad(quad, position.values, center, player_index);
            if (material_trail_status == 0)
                return draw_colored_quad(quad, 0, 2, variant, 0);
            return material_trail_status;

        case 4:
            project_position(effect->target_pos.values, center, player_index);
            for (component = 0; component != 3; ++component)
            {
                position.values[component] = effect->target_pos.values[component] - effect->delta.values[component];
            }

            uint32 boost_trail_status = make_trail_quad(quad, position.values, center, player_index);
            if (boost_trail_status == 0)
                return draw_textured_quad(quad, 2, 8, effect->frame_tex[effect->frame]);
            return boost_trail_status;

        case 6:
            make_quad(quad, effect->proj, ((sint16)effect->angle), effect->radius + 25);
            return draw_colored_quad(quad, 0, 9, age & 1, 25650);

        case 7:
            if ((effect->flags & 1u) != 0)
                variant += (uint32)spatial->speed <= 0x7FFFF;
            else
                variant = effect->duration >> 1 < age;
            if (((sint16)effect->proj[2]) < 0)
                effect->command = effect->command & 0xFFFFC3FF | 0x1000;
            make_quad(quad, effect->proj, ((sint16)effect->angle), effect->radius + ((sint32)(age >> 1)));
            return draw_colored_quad(quad, 0, 2, variant, 0);

        default:
            return effect_kind;
    }
}

static uint32 step_angle(EFFECT *effect)
{
    uint32 next_angle = effect->angle + effect->spin;

    FUNCTION_MARKER(0x80028E74, "SLUS_010.53");
    effect->angle = ((uint16)next_angle);
    return next_angle;
}

const sint32 *effect_render_offset(uint32 subtype)
{
    XASSERT(subtype < EFFECT_OFFSET_SCALE_COUNT);
    return subtype < EFFECT_OFFSET_SCALE_COUNT ? effect_offset_scales[subtype] : NULL;
}

const UV *effect_render_uv(uint32 frame)
{
    XASSERT(frame < sizeof(effect_uv_offsets) / sizeof(*effect_uv_offsets));
    return frame < sizeof(effect_uv_offsets) / sizeof(*effect_uv_offsets) ? effect_uv_offsets[frame] : NULL;
}

sint32 effect_render_material(const MODEL_BINDING *binding)
{
    const ACTOR_SPATIAL *spatial = model_owner_spatial(binding);
    XASSERT(spatial);
    if (!spatial)
        return -1;
    sint32 material = (sint8)spatial->collision.material;
    XASSERT(material >= 0 && material < 16);
    return material >= 0 && material < 16 ? effect_material_variants[material] : -1;
}

static const sint32 *offset_scale(uint32 index)
{
    XASSERT(index < EFFECT_OFFSET_SCALE_COUNT);

    return effect_offset_scales[index];
}

static uint32 transform_offset(const ACTOR_SPATIAL *spatial, const sint32 scale[3], sint32 output[3])
{
    sint32 scaled[3];
    uint32 component;
    uint32 scaled_component = 0;
    FUNCTION_MARKER(0x800289E8, "SLUS_010.53");
    XASSERT(spatial && scale);

    scaled[0] = (sint32)(((sint64)(sint32)spatial->collision.half_width * scale[0]) >> 16);
    scaled[1] = (sint32)(((sint64)(sint32)spatial->collision.height * scale[1]) >> 16);
    scaled[2] = (sint32)(((sint64)(sint32)spatial->collision.half_length * scale[2]) >> 16);
    for (component = 0; component != 3; ++component)
    {
        sint64 world_component = spatial->position.values[component];
        world_component += ((sint64)spatial->world_basis.values[component] * scaled[0]) >> 12;
        world_component += ((sint64)spatial->world_basis.values[3 + component] * scaled[1]) >> 12;
        world_component += ((sint64)spatial->world_basis.values[6 + component] * scaled[2]) >> 12;
        scaled_component = (sint32)world_component >> 10;
        output[component] = scaled_component;
    }
    return scaled_component;
}

static uint32 transform_view(const MODEL_BINDING *binding, sint32 output[3], const uint32 input[3], uint32 player_index)
{
    XASSERT(binding && (player_index < 2u));

    RACE_VIEW *player = race_views[player_index];
    uint32 shift = geometry_model_header(geometry_model_require(binding->geometry)).flags >> 12;
    sint16 vector[3];
    MATRIX matrix;
    uint32 row;
    uint32 column;
    uint32 world_component = 0;
    FUNCTION_MARKER(0x80028C78, "SLUS_010.53");
    vector[0] = (sint16)fixed_asr(input[0], shift);
    vector[1] = (sint16)((((sint32)(fixed_asr(input[1], shift) << 16)) >> 4) / 3413);
    vector[2] = (sint16)fixed_asr(input[2], shift);
    memset(&matrix, 0, sizeof(matrix));
    for (row = 0; row != 3; ++row)
    {
        for (column = 0; column != 3; ++column)
        {
            matrix.m[row][column] = player->rotation.matrix.m[column][row];
        }
    }

    for (row = 0; row != 3; ++row)
    {
        matrix.m[row][1] = (sint16)((matrix.m[row][1] << 12) / 3413);
    }

    SetRotMatrix(&matrix);
    SetTransMatrix(&matrix);
    for (row = 0; row != 3; ++row)
    {
        sint64 row_dot = 0;
        for (column = 0; column != 3; ++column)
        {
            row_dot += matrix.m[row][column] * vector[column];
        }

        world_component = ((sint32)(row_dot >> 12)) + ((sint32)((uint32)player->scaled_position[row]));
        output[row] = world_component;
    }

    return world_component;
}

static void step_sprite_phase(uint32 age, EFFECT *effect)
{
    sint32 sprite_phase = (sint8)effect->animation.sprite.phase;
    XASSERT(sprite_phase >= 0 && sprite_phase < EFFECT_SPRITE_PHASE_COUNT);

    uint32 advance = sprite_phase_styles[sprite_phase].threshold_ticks < age;
    FUNCTION_MARKER(0x8002A8E4, "SLUS_010.53");
    if (advance)
    {
        effect->start_ticks = cur_session->race_ticks;
        effect->command = effect->command & 0xFFFFC3FF | 0x800;
        if (sprite_phase != 0)
        {
            uint8 next_phase = (uint8)(effect->animation.sprite.phase - 1);
            effect->animation.sprite.phase = next_phase != 0 ? next_phase : EFFECT_SPRITE_PHASE_RED;
        }
    }
}

static uint32 update_actor_status(MODEL_BINDING *binding, EFFECT *effect, uint32 age, uint32 player_index)
{
    XASSERT(binding);

    uint32 geometry_kind = (geometry_model_header(geometry_model_require(binding->geometry)).flags & 0x78u) >> 3;
    RIDER_ACTOR *rider;
    RIDER_BODY_STATE *body;
    uint32 player_tag;
    SESSION_STATE *session;
    FUNCTION_MARKER(0x8002A974, "SLUS_010.53");
    step_sprite_phase(age, effect);
    if (geometry_kind != 2)
        return 1;
    XASSERT(binding->owner.kind == MODEL_OWNER_RIDER);

    rider = binding->owner.actor.rider;
    XASSERT(rider);

    body = rider->motion.body;
    rider_body_require(body);
    player_tag = rider->motion.descriptor.state.tag;
    session = cur_session;
    if (body->mode >= 3 || animation_action_kind((uint16)body->action_selection) == 0 && ((uint16)body->action_selection) == 0)
    {
        effect->command &= 0xFFFFC3FF;
        binding->flags &= 0xCFFFFFFF;
        if (player_tag < session->player_count)
            race_audio_stop_status_voice(player_tag);
    }
    XASSERT(player_index < 2u);

    if (((sint16)(((binding->owner.kind == MODEL_OWNER_TRAFFIC) ? binding->view_distance[player_index] : binding->view_distance[player_index]) >> 6)) >= 36)
        effect->command &= 0xFFFFC3FF;
    if ((effect->command >> 10 & 0xF) == 0)
        return 0;
    binding->flags |= 0x30000000;
    if (player_tag < session->player_count)
        race_audio_start_status_voice(player_tag);
    return 1;
}

static uint32 effect_update(MODEL_BINDING *binding, EFFECT *effect, uint32 player_index, uint32 age)
{
    uint32 command = effect->command;
    uint32 effect_kind = command >> 6 & 0xF;
    uint32 current_time = cur_session->race_ticks;
    uint32 expire_requested = 0;
    FUNCTION_MARKER(0x80029D88, "SLUS_010.53");
    if (effect_kind != 5 && effect->duration < age)
    {
        effect->command = command & 0xFFFFC3FF | 0x1000;
        return effect->command;
    }
    if (effect->frame_count != 0 && effect_kind != 5 && effect->animation.frame_period < current_time - effect->frame_ticks)
    {
        effect->frame = (uint8)((effect->frame == effect->frame_count - 1) ? 0 : (effect->frame + 1));
        effect->frame_ticks = current_time;
    }
    switch (effect_kind)
    {
        case 1:
        {
            uint32 subtype = effect->command >> 14 & 0xFF;
            MODEL_BINDING *target_model = binding;
            const sint32 *offset_factors = offset_scale(subtype);
            if (subtype == 3)
            {
                XASSERT(binding && (binding->owner.kind == MODEL_OWNER_RIDER));

                RIDER_ACTOR *rider = binding->owner.actor.rider;
                XASSERT(rider);

                if (rider->motion.paired_rider && rider->list_node.next)
                {
                    target_model = &rider->motion.paired_rider->motion.model;
                    offset_factors = offset_scale(6);
                }
            }
            transform_offset(model_owner_spatial(target_model), offset_factors, effect->target_pos.values);
            if ((effect->command >> 10 & 0xF) == 1)
            {
                effect->command = effect->command & 0xFFFFC3FF | 0x800;
                effect->pos = effect->target_pos;
            }
            effect->delta.x = effect->target_pos.x - effect->pos.x;
            effect->delta.y = effect->target_pos.y - effect->pos.y;
            effect->delta.z = effect->target_pos.z - effect->pos.z;
            vector3_scale(13107, effect->delta.values, effect->delta.values);
            XASSERT(binding && (binding->owner.kind == MODEL_OWNER_RIDER));

            expire_requested = (binding->owner.actor.rider->motion.mode_flags & 0x600) != 0;
            break;
        }

        case 2:
        {
            uint32 subtype = effect->command >> 14 & 0xFF;
            transform_offset(model_owner_spatial(binding), offset_scale(subtype), effect->target_pos.values);
            if ((effect->command >> 10 & 0xF) == 1)
            {
                effect->command = effect->command & 0xFFFFC3FF | 0x800;
                effect->pos = effect->target_pos;
            }
            effect->delta.x = effect->target_pos.x - effect->pos.x;
            effect->delta.y = effect->target_pos.y - effect->pos.y;
            effect->delta.z = effect->target_pos.z - effect->pos.z;
            vector3_scale(19660, effect->delta.values, effect->delta.values);
            XASSERT(binding && (binding->owner.kind == MODEL_OWNER_RIDER));

            expire_requested = (binding->owner.actor.rider->motion.mode_flags & 0x600) != 0;
            step_angle(effect);
            break;
        }

        case 3:
            transform_view(binding, effect->target_pos.values, effect->cache.vertex.coord, player_index);
            if ((effect->command >> 10 & 0xF) == 1)
            {
                effect->command = effect->command & 0xFFFFC3FF | 0x800;
                effect->pos = effect->target_pos;
            }
            effect->delta.x = effect->target_pos.x - effect->pos.x;
            effect->delta.y = effect->target_pos.y - effect->pos.y;
            effect->delta.z = effect->target_pos.z - effect->pos.z;
            vector3_scale(0x8000, effect->delta.values, effect->delta.values);
            if (binding->owner.kind == MODEL_OWNER_RIDER)
                expire_requested = (binding->owner.actor.rider->motion.mode_flags & 0x600) != 0;
            else if (binding->owner.kind == MODEL_OWNER_BODY)
                expire_requested = (binding->owner.actor.body->action.group_idx & 6) != 0;
            else
            {
                XASSERT(0);
            }
            break;

        case 4:
        {
            sint32 phase = (effect->duration != 0) ? ((sint32)(((current_time - effect->start_ticks) << 17) / effect->duration)) : 0;
            transform_view(binding, effect->target_pos.values, effect->cache.vertex.coord, player_index);
            if ((effect->command >> 10 & 0xF) == 1)
                effect->command = effect->command & 0xFFFFC3FF | 0x800;
            if (phase > 0x10000)
                phase = 0x20000 - phase;
            const ACTOR_SPATIAL *spatial = model_owner_spatial(binding);
            XASSERT(spatial);

            vector3_scale_short(phase, spatial->direction.values, effect->delta.values);
            effect->delta.x >>= 10;
            effect->delta.y >>= 10;
            effect->delta.z >>= 10;
            break;
        }

        case 5:
            update_actor_status(binding, effect, age, player_index);
            break;

        case 6:
            transform_view(binding, effect->pos.values, effect->cache.vertex.coord, player_index);
            step_angle(effect);
            break;

        case 7:
            effect->delta.x = 0;
            effect->delta.z = 0;
            effect->command = effect->command & 0xFFFFC3FF | 0x800;
            break;

        default:
            break;
    }

    uint32 updated_kind = effect->command >> 6 & 0xF;
    uint32 updated_y;
    if (updated_kind != 5)
    {
        if (effect->jitter != 0)
        {
            sint32 angle = effect_pool.render_phase & 0xFFF;
            effect->delta.x = (uint32)effect->delta.x + ((uint32)((((sint64)((sint32)((sint16)((uint16)rcos(angle))) << 4)) * (sint32)effect->jitter_amplitude) >> 16));
            effect->delta.z = (uint32)effect->delta.z + ((uint32)((((sint64)((sint32)((sint16)((uint16)rsin(angle))) << 4)) * (sint32)effect->jitter_amplitude) >> 16));
        }
        effect->pos.x += (uint32)effect->delta.x;
        effect->pos.y += (uint32)effect->delta.y;
        effect->pos.z += (uint32)effect->delta.z;
        updated_y = effect->pos.y;
    }
    if (expire_requested != 0)
    {
        effect->command = effect->command & 0xFFFFC3FF | 0x1000;
        return effect->command;
    }
    return updated_kind != 5 ? updated_y : updated_kind;
}

static void draw_chain(MODEL_BINDING *binding, uint32 player_index)
{
    XASSERT(binding && (player_index < 2u));

    sint32 effect_index = (sint8)binding->effect_head;
    uint32 local_flags = 0;
    uint32 child_index;
    FUNCTION_MARKER(0x8002823C, "SLUS_010.53");
    if (effect_index != -1)
    {
        EFFECT *head_effect = effect_pool.entries + ((uint32)effect_index);
        if (((sint8)binding->part_idx) <= 0 || (head_effect->command >> 6 & 0xF) >= 5)
        {
            uint32 render_phase = effect_pool.render_phase + 1;
            EFFECT *effect = head_effect;
            EFFECT *prev_effect = 0;
            if (render_phase >= 4097)
                render_phase = 0;
            effect_pool.render_phase = render_phase;
            while (effect != 0)
            {
                sint32 next_effect_idx = ((sint32)(effect->command << 26)) >> 26;
                uint32 effect_kind = effect->command >> 6 & 0xF;
                uint32 age = cur_session->race_ticks - effect->start_ticks;
                if ((binding->render_flags & 8u) == 0 || effect_kind == 5 || effect_kind == 6)
                    effect_update(binding, effect, player_index, age);
                effect_kind = effect->command >> 6 & 0xF;
                if ((effect->command >> 10 & 0xF) == 4)
                {
                    unlink_entry(binding, prev_effect, effect, next_effect_idx);
                }
                else
                {
                    hd_effect_begin(effect, player_index);
                    if (effect_kind == 5)
                    {
                        draw_sprite(binding, effect);
                    }
                    else
                    {
                        project_position(effect->pos.values, (uint16 *)((void *)effect->proj), player_index);
                        effect_draw(binding, effect, age, player_index, &local_flags);
                    }
                    hd_effect_end();
                    prev_effect = effect;
                }
                effect = (next_effect_idx == -1) ? 0 : (effect_pool.entries + ((uint32)next_effect_idx));
            }

            binding->render_flags |= (uint8)8;
        }
    }
    for (child_index = 0; child_index != 2; ++child_index)
    {
        MODEL_BINDING *child_model = binding->children[child_index].model;
        if (child_model != 0)
            draw_chain(child_model, player_index);
    }

    return;
}

void scene_queue_draw_effects(uint32 owner, uint32 player_index)
{
    MODEL_BINDING *binding = actor_render_queue.head;
    MODEL_BINDING *previous = NULL;
    FUNCTION_MARKER(0x80067770, "RASHCDG.BIN");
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
            MODEL_BINDING *next;
            draw_chain(binding, player_index);
            next = binding->next;
            binding = next;
            if (previous)
                previous->next = next;
            else
                actor_render_queue.head = next;
        }
        else
            binding = binding->next;
        previous = binding;
    }
}

static uint32 seed_spin(EFFECT *effect)
{
    uint32 sample;
    sint32 spin;

    FUNCTION_MARKER(0x800270F0, "SLUS_010.53");
    sample = runtime_frame_sample() & 0xFF;
    effect->angle = ((uint16)(sample << 4));
    sample = runtime_frame_sample() & 0xFF;
    spin = (sint16)(101 * sample) >> 8;
    effect->spin = ((uint16)spin);
    if (spin < 51)
        return 1;
    spin = 50 - spin;
    effect->spin = ((uint16)spin);
    return spin;
}

uint32 effect_spawn_burst(MODEL_BINDING *binding, uint32 subtype, uint32 duration, uint32 effect_flags)
{
    SESSION_STATE *session = cur_session;
    uint32 split = session->race_mode >> 4 & 1;
    uint32 limit = 20u >> split;
    XASSERT(binding);

    uint32 flags = binding->flags;
    sint32 effect_idx;
    EFFECT *effect;
    uint32 spawn_tick;
    uint32 frame_idx;

    FUNCTION_MARKER(0x80027778, "SLUS_010.53");
    if ((flags >> 19 & 15) >= limit)
        return limit;
    effect_idx = find_free();
    if (effect_idx == -1)
        return UINT32_MAX;
    effect = (effect_pool.entries + ((uint32)effect_idx));
    spawn_tick = session->race_ticks;
    if (spawn_tick == effect_pool.spawn_ticks)
        return effect_pool.spawn_ticks;
    effect->duration = duration;
    effect->command = effect->command & 0xFFC0003F | 0x5C0 | (subtype & 0xFF) << 14;
    effect_pool.spawn_ticks = spawn_tick;
    effect->flags = ((uint8)effect_flags);
    flags = flags & 0xFF87FFFF | ((flags >> 19 & 15) + 1 & 15) << 19;
    binding->flags = flags;
    transform_offset(model_owner_spatial(binding), offset_scale(subtype), effect->pos.values);
    effect->frame = (uint8)0;
    effect->frame_count = (uint8)1;
    effect->animation.frame_period = 300u >> split;
    effect->start_ticks = spawn_tick;
    effect->frame_ticks = spawn_tick;
    for (frame_idx = 0; frame_idx < 4; ++frame_idx)
    {
        effect->frame_tex[frame_idx] = ((uint8)(7 + frame_idx));
    }
    seed_spin(effect);
    effect->jitter = (uint8)(subtype != 1);
    effect->jitter_amplitude = 3;
    effect->delta.x = 0;
    effect->delta.y = 0;
    effect->delta.z = 0;
    effect->radius = (uint16)30;
    return link_entry(binding, effect_idx);
}

uint32 effect_spawn_splash(RIDER_ACTOR *rider, uint32 subtype)
{
    XASSERT(rider);

    SESSION_STATE *session = cur_session;
    uint32 flags = rider->motion.model.flags;
    sint32 whole_speed = (sint16)((uint16)((uint32)rider->motion.spatial.speed >> 16));
    sint32 effect_idx;
    EFFECT *effect;
    uint32 spawn_tick;
    sint32 duration;

    FUNCTION_MARKER(0x80027974, "SLUS_010.53");
    if (rider->motion.descriptor.state.tag >= session->player_count)
        return session->player_count;
    if (flags >> 5 & 3)
        return flags >> 5 & 3;
    if (!subtype)
    {
        if ((flags >> 19 & 15) >= 4)
            return 0;
        if (flags >> 23 & 3)
            return flags >> 23 & 3;
    }
    effect_idx = find_free();
    if (effect_idx == -1)
        return UINT32_MAX;
    spawn_tick = session->race_ticks;
    if (spawn_tick == effect_pool.spawn_ticks)
        return effect_pool.spawn_ticks;
    effect_pool.spawn_ticks = spawn_tick;
    effect = (effect_pool.entries + ((uint32)effect_idx));
    effect->command = effect->command & 0xFFC0003F | 0x480 | (subtype & 0xFF) << 14;
    if (subtype)
    {
        flags = flags & 0xFE7FFFFF | ((flags >> 23 & 3) + 1 & 3) << 23;
        effect->radius = (uint16)35;
    }
    else
    {
        flags = flags & 0xFF87FFFF | ((flags >> 19 & 15) + 1 & 15) << 19;
        effect->radius = (uint16)30;
    }
    rider->motion.model.flags = flags;
    duration = 150 - 2 * whole_speed;
    if (duration < 0)
        duration = 0;
    if (duration > 0x960000)
        duration = 0x960000;
    effect->duration = duration;
    effect->start_ticks = spawn_tick;
    seed_angle(effect, whole_speed);
    effect->jitter = (uint8)1;
    effect->delta.x = 0;
    effect->delta.y = 0;
    effect->delta.z = 0;
    effect->jitter_amplitude = 9;
    return link_entry(&rider->motion.model, effect_idx);
}

uint32 effect_spawn_trail(RIDER_ACTOR *rider, uint32 subtype)
{
    XASSERT(rider);

    SESSION_STATE *session = cur_session;
    uint32 flags = rider->motion.model.flags;
    sint32 whole_speed = (sint16)((uint32)rider->motion.spatial.speed >> 16);
    sint32 effect_idx;
    EFFECT *effect;
    sint32 duration;

    FUNCTION_MARKER(0x80027258, "SLUS_010.53");
    if (rider->motion.descriptor.state.tag >= session->player_count)
        return session->player_count;
    if ((flags >> 25 & 3) >= 2)
        return (flags >> 25 & 3) < 2;
    effect_idx = find_free();
    if (effect_idx == -1)
        return UINT32_MAX;
    effect = (effect_pool.entries + ((uint32)effect_idx));
    effect->command = effect->command & 0xFFC03C3F | 0x40 | (subtype & 0xFF) << 14;
    flags = flags & 0xF9FFFFFF | ((flags >> 25 & 3) + 1 & 3) << 25;
    rider->motion.model.flags = flags;
    transform_offset(&rider->motion.spatial, offset_scale(subtype), effect->pos.values);
    duration = 150 - 2 * whole_speed;
    if (duration < 0)
        duration = 0;
    if (duration > 9830400)
        duration = 9830400;
    effect->duration = duration;
    effect->start_ticks = session->race_ticks;
    seed_angle(effect, whole_speed);
    effect->delta.x = 0;
    effect->delta.y = 0;
    effect->delta.z = 0;
    effect->jitter = (uint8)0;
    effect->radius = (uint16)30;
    return link_entry(&rider->motion.model, effect_idx);
}

void effect_reset_sprite_flags(MODEL_BINDING *binding)
{
    FUNCTION_MARKER(0x8002820C, "SLUS_010.53");
    XASSERT(binding);

    binding->flags &= 0xC7FFFFFF;
    return;
}

static void unlink_entry(MODEL_BINDING *binding, EFFECT *previous_effect, EFFECT *effect, uint32 next_effect_idx)
{
    FUNCTION_MARKER(0x8002A738, "SLUS_010.53");
    hd_effect_reset(effect);
    uint32 effect_kind = effect->command >> 6 & 15;
    uint32 count_shift = 0;
    uint32 count_mask = 0;
    switch (effect_kind)
    {
        case 1:

        case 3:
            count_shift = 25;
            count_mask = 3;
            break;

        case 2:
            if ((effect->command >> 14 & 255) == 2)
            {
                count_shift = 23;
                count_mask = 3;
            }
            else
            {
                count_shift = 19;
                count_mask = 15;
            }
            break;

        case 4:
            count_shift = 30;
            count_mask = 3;
            break;

        case 5:
            effect_reset_sprite_flags(binding);
            break;

        case 7:
            count_shift = 19;
            count_mask = 15;
            break;

        default:
            break;
    }

    if (count_mask)
    {
        XASSERT(binding);

        binding->flags = binding->flags & ~(count_mask << count_shift) | ((binding->flags >> count_shift & count_mask) - 1 & count_mask) << count_shift;
    }
    effect->flags = (uint8)0;
    effect->command = effect->command & 0xFFFFC000 | 63;
    if (previous_effect)
    {
        previous_effect->command = previous_effect->command & 0xFFFFFFC0 | next_effect_idx & 63;
    }
    else
    {
        XASSERT(binding);

        binding->effect_head = ((uint8)next_effect_idx);
    }
    return;
}

void effect_clear_chain(MODEL_BINDING *binding)
{
    FUNCTION_MARKER(0x8002847C, "SLUS_010.53");
    XASSERT(binding);

    uint32 effect_idx = (((uint32)binding->effect_head) ^ 128) - 128;
    uint32 next_effect_idx;
    EFFECT *effect;
    if (effect_idx == 0xFFFFFFFF)
        return;
    effect = effect_pool.entries + effect_idx;
    while (effect)
    {
        next_effect_idx = (sint32)(effect->command << 26) >> 26;
        unlink_entry(binding, 0, effect, next_effect_idx);
        if (next_effect_idx == 0xFFFFFFFF)
            effect = 0;
        else
        {
            effect = effect_pool.entries + next_effect_idx;
        }
    }

    return;
}

static uint32 seed_angle(EFFECT *effect, uint32 speed)
{
    FUNCTION_MARKER(0x8002705C, "SLUS_010.53");
    uint32 angle_sample = runtime_frame_sample() & 255;
    effect->angle = (uint16)(angle_sample << 4);
    if (!speed)
    {
        effect->spin = (uint16)50;
        return 50;
    }
    if (((sint32)speed) < 18)
    {
        effect->spin = (uint16)120;
        return 120;
    }
    uint32 spin_sample = runtime_frame_sample() & 255;
    effect->spin = ((sint8)(((255 * spin_sample) >> 8) - 127));
    return spin_sample;
}

static uint32 find_free(void)
{
    FUNCTION_MARKER(0x80027178, "SLUS_010.53");
    EFFECT *effect = effect_pool.scan_base;
    uint32 effect_idx;
    for (effect_idx = 0; effect_idx < 20; ++effect_idx, ++effect)
    {
        if (!(effect->command >> 6 & 15))
            return effect_idx;
    }
    return 0xffffffff;
}

static uint32 link_entry(MODEL_BINDING *binding, uint32 effect_idx)
{
    FUNCTION_MARKER(0x800271CC, "SLUS_010.53");
    XASSERT(binding && effect_idx < EFFECT_COUNT);
    hd_effect_reset(effect_pool.entries + effect_idx);

    uint32 head_idx = binding->effect_head;
    EFFECT *effect;
    uint32 command, next_effect_idx, visited = 1;
    if (head_idx == 255)
    {
        binding->effect_head = (uint8)effect_idx;
        return 0xfffffff8;
    }
    XASSERT(head_idx < EFFECT_COUNT);

    effect = effect_pool.entries + head_idx;
    command = effect->command;
    while ((command & 63) != 63)
    {
        next_effect_idx = command & 63;
        XASSERT(next_effect_idx < EFFECT_COUNT && visited < EFFECT_COUNT);

        ++visited;
        effect = effect_pool.entries + next_effect_idx;
        command = effect->command;
    }
    command = effect->command & 0xffffffc0 | effect_idx & 63;
    effect->command = command;
    return command;
}

uint32 effect_spawn(MODEL_BINDING *binding, uint32 subtype, uint32 duration, uint32 kind, uint32 flags)
{
    FUNCTION_MARKER(0x800273EC, "SLUS_010.53");
    SESSION_STATE *session;
    uint32 excluded;
    uint32 effect_idx;
    EFFECT *effect;
    uint32 command;
    if (flags & 2)
    {
        const ACTOR_DESCRIPTOR *descriptor = model_owner_descriptor(binding);
        XASSERT(descriptor);

        excluded = (descriptor->state.tag & 31) >= ((sint32)cur_session->player_count);
        if ((uint32)descriptor->state.tag >> 5 >= 2 || excluded)
            return excluded;
    }
    effect_idx = find_free();
    if (effect_idx == 0xffffffff)
        return effect_idx;
    effect = (effect_pool.entries + effect_idx);
    command = effect->command;
    effect->flags = ((uint8)flags);
    command = command & 0xfffffc3f | (kind & 15) << 6;
    effect->command = command;
    command = (command & 0xffc03fff | (subtype & 255) << 14) & 0xffffc3ff | 0x400;
    session = cur_session;
    effect->command = command;
    effect->start_ticks = session->race_ticks;
    effect->duration = duration;
    seed_angle(effect, 120);
    effect->delta.x = 0;
    effect->delta.z = 0;
    effect->delta.y = 0;
    effect->jitter = (uint8)0;
    effect->radius = (uint16)30;
    return link_entry(binding, effect_idx);
}

uint32 effect_spawn_sprite_set(MODEL_BINDING *binding)
{
    typedef struct SPRITE_EFFECT_ENTRY
    {
        uint8 subtype, phase;
    } SPRITE_EFFECT_ENTRY;

    static const SPRITE_EFFECT_ENTRY geometry_kind_two_sprites[] = {
        {0, EFFECT_SPRITE_PHASE_BLUE  },
        {1, EFFECT_SPRITE_PHASE_RED   },
        {2, EFFECT_SPRITE_PHASE_YELLOW},
        {3, EFFECT_SPRITE_PHASE_YELLOW},
        {4, EFFECT_SPRITE_PHASE_BLUE  },
        {5, EFFECT_SPRITE_PHASE_RED   },
    };
    static const SPRITE_EFFECT_ENTRY default_sprites[] = {
        {18, EFFECT_SPRITE_PHASE_RED },
        {19, EFFECT_SPRITE_PHASE_RED },
        {20, EFFECT_SPRITE_PHASE_BLUE},
        {21, EFFECT_SPRITE_PHASE_BLUE},
    };

    FUNCTION_MARKER(0x80028034, "SLUS_010.53");
    const SPRITE_EFFECT_ENTRY *sprites;
    uint32 variant = 0, sprite_count, geometry_delta, effect_idx;
    EFFECT *effect;
    uint32 flags, sprite_idx, geometry_kind;
    XASSERT(binding);

    geometry_kind = (geometry_model_header(geometry_model_require(binding->geometry)).flags & 120u) >> 3;
    if (geometry_kind == 2)
    {
        const ACTOR_DESCRIPTOR *descriptor = model_owner_descriptor(binding);
        XASSERT(descriptor);

        if (descriptor->state.geometry_kind < 18)
            return 1;
        geometry_delta = 20 - descriptor->state.geometry_kind;
        variant = descriptor->state.geometry_kind + ((sint32)(descriptor->state.geometry_kind - 18) >> 31 & 18 - descriptor->state.geometry_kind) + (((!31) ? geometry_delta : (geometry_delta >> ((uint32)31) | ((geometry_delta & 0x80000000) ? (0xFFFFFFFF << 1) : 0))) & geometry_delta) - 18;
        sprites = geometry_kind_two_sprites;
        sprite_count = sizeof(geometry_kind_two_sprites) / sizeof(*sprites);
    }
    else
    {
        sprites = default_sprites;
        sprite_count = sizeof(default_sprites) / sizeof(*sprites);
    }
    if (binding->flags >> 27 & 1)
        return 1;
    for (sprite_idx = 0; sprite_idx < sprite_count; ++sprite_idx)
    {
        effect_idx = find_free();
        if (effect_idx == 0xffffffff)
            continue;
        effect = (effect_pool.entries + effect_idx);
        effect->command = effect->command & 0xfffffc3f | 0x140;
        flags = effect->command;
        effect->start_ticks = cur_session->race_ticks;
        effect->delta.x = 0;
        effect->delta.z = 0;
        effect->delta.y = 0;
        effect->jitter = (uint8)0;
        effect->animation.sprite.tex_id = (uint8)5;
        flags = flags & 0xffc03fff | (sprites[sprite_idx].subtype + sprite_count * variant & 255) << 14;
        effect->command = flags;
        flags = flags & 0xffffc3ff | 0x800;
        effect->command = flags;
        effect->animation.sprite.phase = sprites[sprite_idx].phase;
        link_entry(binding, effect_idx);
    }
    flags = binding->flags | 0x38000000;
    binding->flags = flags;
    return flags;
}

ACTOR_ATTACHMENT_POOL actor_attachment_pool;
MODEL_BINDING attachment_model_bindings[ACTOR_ATTACHMENT_SLOTS];

uint32 actor_attachment_claim(AMBIENT_ACTOR_STATE *ambient, uint32 kind, uint32 identity)
{
    uint32 used = actor_attachment_pool.used_mask;
    uint32 slot = 0;
    MODEL_BINDING *child;

    FUNCTION_MARKER(0x800CB78C, "RASHCDG.BIN");
    if (used == 0xFF)
        return 0;
    while (used & 1u << slot)
    {
        ++slot;
        if (slot >= 8)
            return 0;
    }
    actor_attachment_pool.used_mask = used | 1u << slot;
    XASSERT(ambient);

    ambient->attachment_slot = (uint8)slot;
    child = &attachment_model_bindings[slot];
    if ((sint8)child->part_idx != (sint32)identity)
        model_select_part(child, identity);
    model_attach_child(&ambient->model, child, kind, 0);
    return 1;
}

uint32 rider_item_detach(RIDER_BODY_STATE *body)
{
    XASSERT(body);

    FUNCTION_MARKER(0x80095AEC, "RASHCDG.BIN");
    uint32 slot;
    uint32 bit = 1u << (body->action.attachment_slot & 31);
    ANIMATION_INSTANCE *attachment;
    if (!(actor_attachment_pool.used_mask & bit))
        return ~bit;
    actor_attachment_pool.used_mask &= ~bit;
    slot = body->action.attachment_slot;
    XASSERT(slot < ACTOR_ATTACHMENT_SLOTS);

    model_detach_child(&body->model, &attachment_model_bindings[slot], 0);
    attachment = body->attachment_animation;
    if (attachment)
    {
        attachment->flags = 0;
        animation_pool.active_count -= 1;
    }
    if (body->action_flags & 128)
    {
        slot = body->action.attachment_slot;
        XASSERT(slot < ACTOR_ATTACHMENT_SLOTS);

        effect_clear_chain(&attachment_model_bindings[slot]);
        body->action_flags = ((uint8)(body->action_flags & 127));
    }
    body->attachment_animation = NULL;
    body->action.attachment_slot = -1;
    return 0xFFFFFFFF;
}

uint32 rider_item_attach(RIDER_BODY_STATE *body, uint32 mode)
{
    FUNCTION_MARKER(0x800958F0, "RASHCDG.BIN");
    uint32 slot_idx;
    uint32 slot_bit;
    uint32 used_mask;
    RIDER_ACTOR *parent;
    uint32 item_idx;
    ANIMATION_INSTANCE *animation;
    if (actor_attachment_pool.used_mask == 255)
        return 0;
    for (slot_idx = 0; slot_idx < 8; ++slot_idx)
    {
        MODEL_BINDING *attachment = &attachment_model_bindings[slot_idx];
        used_mask = actor_attachment_pool.used_mask;
        slot_bit = 1u << slot_idx;
        if (used_mask & slot_bit)
            continue;
        XASSERT(body != NULL);
        XASSERT(body);

        parent = body->rider;
        XASSERT(parent != NULL);
        XASSERT(parent);

        actor_attachment_pool.used_mask = used_mask | slot_bit;
        body->action.attachment_slot = (sint8)slot_idx;
        if (!parent->descriptor->inventory.selected_item || (uint32)parent->descriptor->inventory.selected_item == 4)
        {
            if (session_state.race_control.extra_actors_enabled && parent->motion.descriptor.state.tag < cur_session->player_count && animation_pool.active_count == animation_pool.capacity)
                ambient_evict_farthest();
            animation = animation_instance_allocate(&animation_pool, attachment);
            body->attachment_animation = animation;
            if (!animation)
            {
                actor_attachment_pool.used_mask &= ~(1u << (body->action.attachment_slot & 31));
                body->action.attachment_slot = -1;
                return 0;
            }
            animation_instance_set_resource(animation, animation_pool.groups[3]);
        }
        parent = body->rider;
        XASSERT(parent != NULL);
        XASSERT(parent);

        item_idx = parent->descriptor->inventory.selected_item;
        if (item_idx != (((uint32)attachment->part_idx) ^ 128) - 128)
            model_select_part(attachment, item_idx);
        model_attach_child(&body->model, attachment, mode ? 7 : 10, 0);
        parent = body->rider;
        XASSERT(parent != NULL);
        XASSERT(parent);

        if (parent->descriptor->inventory.selected_amount)
        {
            effect_spawn(attachment, 0, 1500, 6, 0);
            body->action_flags = ((uint8)(body->action_flags | 128));
        }
        return 1;
    }
    return 0;
}

uint32 rider_cycle_sel_item(const PAD_INPUT *input, RIDER_ACTOR *rider, sint32 direction)
{
    FUNCTION_MARKER(0x800C2218, "RASHCDG.BIN");
    XASSERT(rider);

    RIDER_BODY_STATE *item_body = rider->motion.body;
    rider_body_require(item_body);
    const uint32 *mapping;
    uint32 button;
    RIDER_STATE *equipment;
    if (item_body->action.group_idx != 41)
        return 0;
    mapping = input->mapping;
    button = mapping[pad_combat_chord(0)->primary];
    if (!((sint8)input->buttons[button].event) && direction != 1)
        return 0;
    do
    {
        equipment = rider->descriptor;
        equipment->inventory.selected_item = ((uint8)((sint32)(equipment->inventory.selected_item + (direction + 10u)) % 10));
        item_body = rider->motion.body;
        rider_body_require(item_body);
        item_body->action_flags = (uint8)(item_body->action_flags | 1);
        equipment = rider->descriptor;
    } while (!((uint32)equipment->inventory.inventory_mask >> ((uint32)equipment->inventory.selected_item & 31) & 1u));
    equipment->inventory.selected_amount = (uint8)((uint32)equipment->inventory.selected_item < 8 ? equipment->inventory.packed_amounts >> ((uint32)equipment->inventory.selected_item * 4 & 31) & 15u : 0);
    equipment = rider->descriptor;
    equipment->action = (uint8)((uint32)equipment->inventory.selected_item < 9 ? 142 : 32);
    return 1;
}

/* Hand translation of seven IDA drafts, checked against RRJ MIPS.
 * See status/decompilation for contracts, table bytes and differential probes.
 * Helpers preserve store order, link address bits, and untouched packet bytes.
 */

const FLARE_VERTEX flare_vertices[FLARE_VERTEX_COUNT] = {
    {
     {0x0, 0xFFDB, 0x0, 0x0},
     },
    {
     {0x2D, 0x0, 0x0, 0x0},
     },
    {
     {0x0, 0x25, 0x0, 0x0},
     },
    {
     {0xFFD3, 0x0, 0x0, 0x0},
     },
    {
     {0x0, 0xFF2B, 0x0, 0x0},
     },
    {
     {0xB4, 0xFF6B, 0x0, 0x0},
     },
    {
     {0x100, 0x0, 0x0, 0x0},
     },
    {
     {0xB4, 0x95, 0x0, 0x0},
     },
    {
     {0x0, 0xD5, 0x0, 0x0},
     },
    {
     {0xFF4C, 0x95, 0x0, 0x0},
     },
    {
     {0xFF00, 0x0, 0x0, 0x0},
     },
    {
     {0xFF4C, 0xFF6B, 0x0, 0x0},
     },
    {
     {0x0, 0xFF2B, 0x0, 0x0},
     },
    {
     {0xB4, 0xFF6B, 0x0, 0x0},
     },
    {
     {0xFF4C, 0xFF6B, 0x0, 0x0},
     },
    {
     {0x100, 0x0, 0x0, 0x0},
     },
    {
     {0xFF00, 0x0, 0x0, 0x0},
     },
    {
     {0xB4, 0x95, 0x0, 0x0},
     },
    {
     {0xFF4C, 0x95, 0x0, 0x0},
     },
    {
     {0x0, 0xD5, 0x0, 0x0},
     },
};

const sint16 flare_mesh_indices[FLARE_INDEX_ROW_COUNT][FLARE_FACE_COUNT] = {
    {3, 3, 0, 0, 1, 1,  2,  2 },
    {1, 2, 2, 3, 3, 0,  0,  1 },
    {4, 5, 6, 7, 8, 9,  10, 11},
    {4, 5, 6, 7, 8, 9,  10, 11},
    {5, 6, 7, 8, 9, 10, 11, 4 },
};

LENS_FLARE_STATE lens_flare;
FLARE_DESCRIPTOR flare_descriptors[FLARE_DESCRIPTOR_COUNT];

void lens_flare_reset(void)
{
    static const FLARE_DESCRIPTOR defaults[FLARE_DESCRIPTOR_COUNT] = {
        {0x0,        0x4CCC,  {.rgbc = 0x00000A19}, 1, {0, 0, 0}},
        {0xFFFFD99A, 0x10000, {.rgbc = 0x00000510}, 0, {0, 0, 0}},
        {0xFFFFC000, 0x1999,  {.rgbc = 0x00030F0F}, 0, {0, 0, 0}},
        {0x2666,     0x6666,  {.rgbc = 0x00000A15}, 2, {0, 0, 0}},
        {0x7333,     0x6666,  {.rgbc = 0x00140606}, 0, {0, 0, 0}},
        {0xC000,     0x4CCC,  {.rgbc = 0x00080F15}, 4, {0, 0, 0}},
        {0xD999,     0x3333,  {.rgbc = 0x001F140A}, 2, {0, 0, 0}},
        {0x10000,    0x1999,  {.rgbc = 0x000A140A}, 0, {0, 0, 0}},
        {0x12666,    0x4CCC,  {.rgbc = 0x00100F1F}, 2, {0, 0, 0}},
    };
    lens_flare = (LENS_FLARE_STATE){0};
    memcpy(flare_descriptors, defaults, sizeof(flare_descriptors));
}

static uint8 *packet(uint32 size)
{
    RENDER_CONTEXT *context = cur_render_context;
    uint8 *address = context->packet_cursor;
    XASSERT(size <= context->packet_bytes);

    if ((sint64)(address - context->packet_storage) + size >= packet_queue.limit_offset)
    {
        address = packet_queue_reserve(address, size);
        context = cur_render_context;
        context->packet_cursor = address;
    }
    context = cur_render_context;
    address = context->packet_cursor;
    XASSERT(context->packet_storage && size <= context->packet_bytes && (uintptr)address >= (uintptr)context->packet_storage && (uintptr)address - (uintptr)context->packet_storage <= context->packet_bytes - (size));

    context->packet_cursor = address + size;
    return address;
}

static uint32 draw_quad(const XY *quad, const RGBC *color, uint32 *link)
{
    FUNCTION_MARKER(0x8002AF9C, "SLUS_010.53");
    const XY *pt = quad;
    uint8 *address = packet(24);
    POLY_F4 *poly = (POLY_F4 *)address;
    uint32 *ordering_tag = (uint32 *)link;
    poly->tag = *ordering_tag;
    *ordering_tag = gpu_packet_link((uintptr)poly);
    uint32 packed_color = color->rgbc;
    setlen(poly, 5);
    poly->rgbc.rgbc = packed_color;
    poly->rgbc.code = 0x2A;
    poly->p[0].xy = pt[0].xy;
    poly->p[1].xy = pt[1].xy;
    poly->p[2].xy = pt[2].xy;
    uint32 last_xy = pt[3].xy;
    poly->p[3].xy = last_xy;
    return last_xy;
}

uint32 flare_draw_opaque_quad(const XY *quad, const RGBC *color, uint32 *link)
{
    const XY *pt = quad;
    uint8 *address = packet(24);
    POLY_F4 *poly = (POLY_F4 *)address;
    uint32 *ordering_tag = (uint32 *)link;

    FUNCTION_MARKER(0x8002B080, "SLUS_010.53");
    poly->tag = *ordering_tag;
    *ordering_tag = gpu_packet_link((uintptr)poly);
    uint32 packed_color = color->rgbc;
    setlen(poly, 5);
    poly->rgbc.rgbc = packed_color;
    poly->rgbc.code = 0x28;
    poly->p[0].xy = pt[0].xy;
    poly->p[1].xy = pt[1].xy;
    poly->p[2].xy = pt[2].xy;
    uint32 last_xy = pt[3].xy;
    poly->p[3].xy = last_xy;
    return last_xy;
}

static uint32 draw_faded_quad(const XY *quad, const RGBC *color, uint32 *link)
{
    FUNCTION_MARKER(0x8002B164, "SLUS_010.53");
    const XY *pt = quad;
    uint8 *address = packet(36);
    POLY_G4 *poly = (POLY_G4 *)address;
    uint32 *ordering_tag = (uint32 *)link;
    poly->tag = *ordering_tag;
    *ordering_tag = gpu_packet_link((uintptr)poly);
    uint32 color0 = color->rgbc;
    poly->p[1].rgbc.rgbc = 0;
    poly->p[0].rgbc.rgbc = color0;
    uint32 color2 = color->rgbc; /* second read: retain even if color aliases packet */
    setlen(poly, 8);
    poly->p[3].rgbc.rgbc = 0;
    poly->p[0].rgbc.code = 0x3A;
    poly->p[2].rgbc.rgbc = color2;
    poly->p[0].xy.xy = pt[0].xy;
    poly->p[1].xy.xy = pt[1].xy;
    poly->p[2].xy.xy = pt[2].xy;
    uint32 last_xy = pt[3].xy;
    poly->p[3].xy.xy = last_xy;
    return last_xy;
}

static uint32 flare_draw_textured_quad(const XY *quad, const RGBC *color, uint32 type, uint32 *link)
{
    FUNCTION_MARKER(0x8002B258, "SLUS_010.53");
    const XY *pt = quad;
    const EFFECT_TEXTURE *texture = &effect_textures[type];
    uint8 *address = packet(40);
    POLY_FT4 *poly = (POLY_FT4 *)address;
    uint32 *ordering_tag = (uint32 *)link;
    poly->tag = *ordering_tag;
    *ordering_tag = gpu_packet_link((uintptr)poly);
    uint32 packed_color = color->rgbc;
    setlen(poly, 9);
    poly->rgbc.rgbc = packed_color;
    poly->rgbc.code = 0x2E;
    poly->p[0].xy.xy = pt[0].xy;
    poly->p[1].xy.xy = pt[1].xy;
    poly->p[2].xy.xy = pt[2].xy;
    poly->p[3].xy.xy = pt[3].xy;
    poly->p[0].uv.u = ((uint8)texture->u);
    poly->p[0].uv.v = ((uint8)texture->h) - 1 + ((uint8)texture->v);
    poly->p[1].uv.u = ((uint8)texture->u);
    poly->p[1].uv.v = ((uint8)texture->v);
    poly->p[2].uv.u = ((uint8)texture->w) - 1 + ((uint8)texture->u);
    poly->p[2].uv.v = ((uint8)texture->h) - 1 + ((uint8)texture->v);
    poly->p[3].uv.u = ((uint8)texture->w) - 1 + ((uint8)texture->u);
    poly->p[3].uv.v = ((uint8)texture->v);
    poly->p[1].attr = texture->tpage & 0xFF9F | 0x20;
    uint32 clut = texture->clut[0];
    poly->p[0].attr = clut;
    return clut;
}

static void xy_offset(XY *point, const XY *xy, uint32 x, uint32 y)
{
    point->x = (sint16)(xy->x + x);
    point->y = (sint16)(xy->y + y);
}

uint32 flare_draw_textured_rect(const XY *xy, const RGBC *color, uint32 width, uint32 height, uint8 type, uint32 *link)
{
    FUNCTION_MARKER(0x8002B3FC, "SLUS_010.53");
    XY pt[4];
    xy_offset(pt, xy, 0 - width, height);
    xy_offset(pt + 1, xy, width, height);
    xy_offset(pt + 2, xy, 0 - width, 0 - height);
    xy_offset(pt + 3, xy, width, 0 - height);
    return flare_draw_textured_quad(pt, color, type, link);
}

static uint32 draw_hexagon(const XY *xy, const RGBC *color, uint32 width, uint32 height, uint32 *link)
{
    FUNCTION_MARKER(0x8002B4A0, "SLUS_010.53");
    XY pt[6];
    uint32 quarter = ((sint32)width) / 4, half = ((sint32)width) / 2;
    uint32 h = ((sint32)height) / 2;
    xy_offset(pt, xy, 0 - quarter, h);
    xy_offset(pt + 1, xy, quarter, h);
    xy_offset(pt + 2, xy, 0 - half, 0);
    xy_offset(pt + 3, xy, half, 0);
    xy_offset(pt + 4, xy, 0 - quarter, 0 - h);
    xy_offset(pt + 5, xy, quarter, 0 - h);
    draw_quad(pt, color, link);
    return draw_quad(pt + 2, color, link);
}

static uint32 flare_scale(uint32 size, uint16 bits)
{
    const sint32 factor = bits < 0x8000 ? bits : bits - 65536;
    /* MULT/MFLO truncates BEFORE signed division, not after a 64-bit divide. */
    return ((sint32)(size * factor)) / 256;
}

static uint32 draw_octagon(const XY *xy, const RGBC *color, uint32 width, uint32 height, uint32 *link)
{
    FUNCTION_MARKER(0x8002B5B4, "SLUS_010.53");
    XY pt[8];
    unsigned i;
    const FLARE_VERTEX *table = &flare_vertices[12];
    for (i = 0; i < 8; ++i)
    {
        xy_offset(pt + i, xy, flare_scale(width, table[i].coord[0]), flare_scale(height, table[i].coord[1]));
    }
    draw_quad(pt, color, link);
    draw_quad(pt + 2, color, link);
    return draw_quad(pt + 4, color, link);
}

static uint32 draw_ring(const XY *xy, const RGBC *color, uint32 width, uint32 height, uint32 *link)
{
    FUNCTION_MARKER(0x8002B68C, "SLUS_010.53");
    XY pt[18];
    unsigned i;
    uint32 last_quad_xy = 0;
    const FLARE_VERTEX *table = &flare_vertices[4];
    for (i = 0; i < 9; ++i)
    {
        const FLARE_VERTEX *record = &table[i % 8];
        xy_offset(pt + i * 2, xy, flare_scale(width, record->coord[0]), flare_scale(height, record->coord[1]));
        xy_offset(pt + i * 2 + 1, xy, flare_scale(width - 5, record->coord[0]), flare_scale(height - 5, record->coord[1]));
    }
    for (i = 0; i < 8; ++i)
    {
        last_quad_xy = draw_faded_quad(pt + i * 2, color, link);
    }
    return last_quad_xy;
}

uint32 flare_draw_fan(const XY *xy, const RGBC *color, uint32 *link)
{
    XY projected[8];
    int index;

    FUNCTION_MARKER(0x8002B878, "SLUS_010.53");
    for (index = 0; index != 8; ++index)
    {
        const FLARE_VERTEX *source = &flare_vertices[4 + (uint32)index];
        SVECTOR vertex;
        sint32 screen;
        sint32 flags;

        vertex.vx = source->coord[0];
        vertex.vy = source->coord[1];
        vertex.vz = source->coord[2];
        vertex.pad = source->coord[3];
        gte_project(&vertex, &screen, &flags);
        projected[index].xy = screen;
    }
    for (index = 7; index >= 0; --index)
    {
        uint8 *address = packet(28);
        POLY_G3 *poly = (POLY_G3 *)address;
        uint32 *ordering_tag = (uint32 *)link;
        uint32 color_word;
        sint32 rim_end, rim_start;

        poly->tag = *ordering_tag;
        *ordering_tag = gpu_packet_link((uintptr)poly);
        poly->p[0].rgbc.rgbc = 0x32000000;
        color_word = color->rgbc;
        poly->p[2].rgbc.rgbc = 0;
        setlen(poly, 6);
        poly->p[1].rgbc.rgbc = color_word;
        /* Original indices4..11 use a base four words before the projection array */
        rim_start = flare_mesh_indices[4][(uint32)index] - 4;
        poly->p[0].xy.xy = projected[rim_start].xy;
        poly->p[1].xy.xy = xy->xy;
        rim_end = flare_mesh_indices[3][(uint32)index] - 4;
        poly->p[2].xy.xy = projected[rim_end].xy;
    }
    return 0xffffffff;
}

static void set_matrix(sint32 angle, sint32 x_scale, sint32 y_scale)
{
    uint32 packed = ((uint16)rsin((sint32)((uint32)(angle < 0 ? -angle : angle) & 0xFFF))) | (uint32)(uint16)rcos((sint32)((uint32)(angle < 0 ? -angle : angle) & 0xFFF)) << 16;
    sint32 sine = (sint16)packed;
    sint32 cosine = (sint16)(packed >> 16);
    MATRIX matrix;

    if (angle < 0)
        sine = -sine;
    memset(&matrix, 0, sizeof(matrix));
    matrix.m[0][0] = (sint16)fixed_asr((uint32)(x_scale * cosine), 12);
    matrix.m[0][1] = (sint16)fixed_asr((uint32)(-x_scale * sine), 12);
    matrix.m[1][0] = (sint16)fixed_asr((uint32)(y_scale * sine), 12);
    matrix.m[1][1] = (sint16)fixed_asr((uint32)(y_scale * cosine), 12);
    SetRotMatrix(&matrix);
}

uint32 lens_flare_draw(const uint32 *point, uint32 *ordering_slot, uint32 player_index)
{
    sint32 x = (sint16)(uint16)(*point);
    sint32 y = (sint16)(uint16)((*point) >> 16);
    sint32 target_x;
    sint32 target_y;
    uint32 count = 0;
    uint32 index;
    MATRIX translation;

    FUNCTION_MARKER(0x8002BE14, "SLUS_010.53");
    if (cur_session->player_count < 2)
    {
        target_x = 384 - x;
        target_y = 240 - y;
    }
    else
    {
        const PSX_RECT *viewport = &render_context.active_view->clip[player_index];

        target_x = 2 * (sint16)((uint16)viewport->x) + (sint16)((uint16)viewport->w) - x;
        target_y = 2 * (sint16)((uint16)viewport->y) + (sint16)((uint16)viewport->h) - y;
    }
    for (index = 0; index != 25; ++index)
    {
        if ((lens_flare.readback[player_index].pixels[index] & 0x7FFF) == 0x7FFF)
            ++count;
    }
    if (!count)
        return 16 * player_index;

    memset(&translation, 0, sizeof(translation));
    translation.t[0] = lens_flare.translation[player_index][0];
    translation.t[1] = lens_flare.translation[player_index][1];
    translation.t[2] = lens_flare.translation[player_index][2];
    SetTransMatrix(&translation);

    set_matrix(8 * (x + y), (sint32)count << 7, (sint32)count << 6);
    sun_draw_flare_mesh(point, &sun_state.flare_color, ordering_slot);
    set_matrix(6 * (x + y), (sint32)count << 6, (sint32)count << 6);
    sun_draw_flare_mesh(point, &sun_state.flare_color, ordering_slot);

    index = 1;
    if ((sun_state.flags & 2) != 0)
    {
        index = 0;
        lens_flare.descriptors[0].color.rgbc = sun_state.flare_command;
    }
    while (index < 9)
    {
        FLARE_DESCRIPTOR *record = &lens_flare.descriptors[index];
        sint32 weight = record->position_weight;
        sint32 width = ((sint32)(lens_flare.scale * record->size_scale)) / 65536;
        uint32 height = ((sint32)((uint32)(3413 * width))) >> 12;

        if (width >= 4)
        {
            XY xy;
            RGBC color = {.rgbc = 0};
            uint32 kind = record->kind;
            uint32 *link = ordering_slot;

            xy.x = (sint16)(((0x10000 - weight) * x + weight * target_x) / 65536);
            xy.y = (sint16)(((0x10000 - weight) * y + weight * target_y) / 65536);
            color.r = (uint8)(record->color.r * count / 25);
            color.g = (uint8)(record->color.g * count / 25);
            color.b = (uint8)(record->color.b * count / 25);
            if (kind == 0)
                flare_draw_textured_rect(&xy, &color, width, height, 7, link);
            else if (kind == 1)
                flare_draw_textured_rect(&xy, &color, width, height, 6, link);
            else if (kind == 2)
                draw_hexagon(&xy, &color, width, height, link);
            else if (kind == 3)
                draw_octagon(&xy, &color, width, height, link);
            else if (kind == 4)
                draw_ring(&xy, &color, width, height, link);
        }
        ++index;
    }
    {
        RENDER_CONTEXT *context = cur_render_context;
        uint8 *packet = context->packet_cursor;
        uint32 link;
        DR_MODE *mode;
        uint32 *ordering_tag;

        if ((sint64)(packet - context->packet_storage) + 12 >= packet_queue.limit_offset)
        {
            packet = packet_queue_reserve(packet, 12);
            context->packet_cursor = packet;
        }
        XASSERT(context->packet_storage && 12 <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (12));

        context->packet_cursor = packet + 12;
        XASSERT(context->packet_storage && sizeof(DR_MODE) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(DR_MODE)));

        mode = (DR_MODE *)packet;
        ordering_tag = ordering_slot;
        link = *ordering_tag;
        mode->tag = link & 0xFFFFFF | 0x02000000;
        *ordering_tag = gpu_packet_link((uintptr)packet);
        mode->code[0] = 0xE1000120;
        mode->code[1] = 0;
        return 0xE1000120;
    }
}

uint32 lens_flare_init(void)
{
    FUNCTION_MARKER(0x8002B83C, "SLUS_010.53");
    lens_flare.scale = 80;
    lens_flare.descriptors = flare_descriptors;
    lens_flare.visible[1] = (uint8)0;
    lens_flare.visible[0] = (uint8)0;
    lens_flare.screen[0].coord[1] = (uint16)2;
    lens_flare.screen[0].coord[0] = (uint16)2;
    lens_flare.screen[1].coord[1] = (uint16)2;
    lens_flare.screen[1].coord[0] = (uint16)2;
    return 2;
}

uint32 lens_flare_readback(uint32 slot, const DRAWENV *draw)
{
    PSX_RECT rectangle;
    uint32 adjustment;
    FUNCTION_MARKER(0x8002C928, "SLUS_010.53");
    rectangle.x = (sint16)(draw->clip.x + lens_flare.screen[slot].coord[0] - 2);
    adjustment = lens_flare.screen[slot].coord[1];
    rectangle.w = 5;
    rectangle.h = 5;
    rectangle.y = (sint16)(draw->clip.y + adjustment - 2);
    return StoreImage(&rectangle, lens_flare.readback[slot].words);
}
