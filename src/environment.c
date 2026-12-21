#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#include "environment.h"
#include "hd.h"
#include "render.h"
#include "resource_stream.h"
#include "psx.h"
#include "xport.h"
#include "race.h"
#include "session.h"
#include "common.h"
#include "resource_io.h"
#include "effects.h"
#include "psx_gpu.h"
#include "runtime.h"
#include "psx_spu.h"
#include "resource_decoder.h"

SKY_STATE sky_state;

uint32 sky_mesh_disable(void)
{
    FUNCTION_MARKER(0x80061994, "RASHCDI.BIN");
    sky_state.mesh_enabled = 0;
    return 0x80060000;
}

void sky_reset(void)
{
    sky_state = (SKY_STATE){
        .corner_color = {{{27, 97, 212, 0}}, {{27, 97, 212, 0}}, {{230, 235, 250, 0}}, {{230, 235, 250, 0}}},
          .horizon_color = {{{27, 97, 212, 0}}, {{230, 235, 250, 0}}}
    };
}

void sky_init(void)
{
    uint32 top_r;
    uint32 top_g;
    uint32 top_b;
    uint32 bottom_r;
    uint32 bottom_g;
    uint32 bottom_b;

    FUNCTION_MARKER(0x800611C4, "RASHCDI.BIN");
    sky_state.enabled = 1;
    sky_state.corner[0][0] = (uint16)0;
    top_r = sky_state.vertical_color[0].component[0];
    bottom_r = sky_state.vertical_color[1].component[0];
    sky_state.corner[3][1] = (uint16)240;
    sky_state.corner[2][1] = (uint16)240;
    sky_state.corner[1][0] = (uint16)384;
    sky_state.corner[2][0] = (uint16)384;
    sky_state.corner[0][1] = (uint16)0;
    sky_state.corner[1][1] = (uint16)0;
    sky_state.corner[3][0] = (uint16)0;
    sky_state.corner_color[0].component[0] = (uint8)top_r;
    top_g = sky_state.vertical_color[0].component[1];
    top_b = sky_state.vertical_color[0].component[2];
    bottom_g = sky_state.vertical_color[1].component[1];
    bottom_b = sky_state.vertical_color[1].component[2];
    sky_state.corner_color[1].component[0] = (uint8)top_r;
    sky_state.corner_color[3].component[0] = (uint8)bottom_r;
    sky_state.corner_color[2].component[0] = (uint8)bottom_r;
    sky_state.corner_color[0].component[1] = (uint8)top_g;
    sky_state.corner_color[0].component[2] = (uint8)top_b;
    sky_state.corner_color[1].component[1] = (uint8)top_g;
    sky_state.corner_color[1].component[2] = (uint8)top_b;
    sky_state.corner_color[3].component[1] = (uint8)bottom_g;
    sky_state.corner_color[3].component[2] = (uint8)bottom_b;
    sky_state.corner_color[2].component[1] = (uint8)bottom_g;
    sky_state.corner_color[2].component[2] = (uint8)bottom_b;
}

static uint32 build_mesh_uv(PANORAMA_UV_DESCRIPTOR *packet, uint32 depth, const uint32 texture_rect[4], sint32 clut_x, sint32 clut_y)
{
    uint32 shift;
    uint32 bottom_v;

    FUNCTION_MARKER(0x80060780, "RASHCDI.BIN");
    shift = 2 - (depth & 7) & 31;
    packet->tpage = (uint16)(getTPage(depth & 7, 0, texture_rect[0], texture_rect[1]));
    packet->clut = (uint16)(getClut((uint32)clut_x, (uint32)clut_y));
    packet->u0 = (uint8)((texture_rect[0] & 63) << shift);
    packet->u3 = (uint8)((texture_rect[0] & 63) << shift);
    packet->u1 = (uint8)((uint32)packet->u0 + (texture_rect[2] << shift) - 1);
    packet->u2 = (uint8)((uint32)packet->u3 + (texture_rect[2] << shift) - 1);
    packet->v0 = ((uint8)texture_rect[1]);
    packet->v1 = ((uint8)texture_rect[1]);
    packet->v3 = (uint8)(packet->v0 + ((uint8)texture_rect[3]));
    bottom_v = packet->v1 + ((uint8)texture_rect[3]);
    packet->v2 = (uint8)bottom_v;
    return bottom_v;
}

static uint32 mesh_build_vertices(void)
{
    uint32 angle = 0;
    uint32 row;
    uint32 vertex;
    uint32 step;
    uint32 height;
    sint32 angle_idx;
    SVECTOR *position;
    uint32 cosine;

    FUNCTION_MARKER(0x80061100, "RASHCDI.BIN");
    step = sky_state.mesh_step;
    for (row = 0; row < 25; ++row)
    {
        angle &= 0xFFF00;
        if (row == 24)
            angle = 0;
        position = sky_state.mesh_vertices + 2 * row;
        height = sky_state.mesh_height;
        angle_idx = angle >> 8 & 4095;
        for (vertex = 0; vertex < 2; ++vertex)
        {
            position->vx = ((uint16)rsin(angle_idx));
            cosine = (uint16)rcos(angle_idx);
            position->vy = (sint16)height;
            height += step;
            position->vz = (sint16)cosine;
            ++position;
        }
        angle += 0xAA00;
    }
    return 0;
}

uint32 sky_mesh_load(uint8 *mesh_file, uint32 file_bytes, uint32 player_count)
{
    PSX_RECT upload_rectangle;
    uint16 rectangle_word;
    uint16 clut_x, clut_y;
    TEXTURE_IMAGE texture_image;
    uint32 texture_rect[4];
    uint8 *pixels_rectangle;
    uint8 *clut_rectangle;
    const RESOURCE_TEXTURE_PLACEMENT *texture_layout;
    uint32 strip_idx;
    uint32 page_flags;

    FUNCTION_MARKER(0x80060F58, "RASHCDI.BIN");
    texture_image_read(&texture_image, mesh_file, file_bytes, 20);
    texture_layout = resource_texture_layout(player_count);
    pixels_rectangle = texture_image.pixels_rectangle;
    rectangle_word = (uint16)(((uint32)texture_layout[12].page_flags & 15) << 6);
    memcpy((uint8 *)pixels_rectangle, &rectangle_word, sizeof(rectangle_word));
    rectangle_word = (uint16)(texture_layout[12].v + 16 * (texture_layout[12].page_flags & 16));
    memcpy((uint8 *)(pixels_rectangle + 2), &rectangle_word, sizeof(rectangle_word));
    memcpy(&upload_rectangle, pixels_rectangle, sizeof(upload_rectangle));
    texture_image_upload(&texture_image, &upload_rectangle, 0);
    page_flags = texture_layout[12].page_flags;
    clut_rectangle = texture_image.clut_rectangle;
    XASSERT(clut_rectangle != NULL);
    XASSERT(clut_rectangle);

    rectangle_word = (uint16)((page_flags & 15) << 6);
    memcpy((uint8 *)clut_rectangle, &rectangle_word, sizeof(rectangle_word));
    rectangle_word = (uint16)(texture_layout[12].v + 16 * (texture_layout[12].page_flags & 16) + 63);
    memcpy((uint8 *)(clut_rectangle + 2), &rectangle_word, sizeof(rectangle_word));
    memcpy(&upload_rectangle, clut_rectangle, sizeof(upload_rectangle));
    texture_image_upload(&texture_image, &upload_rectangle, 1);
    memcpy(&sky_state.mesh_step, mesh_file + 4, sizeof(sky_state.mesh_step));
    memcpy(&sky_state.mesh_height, mesh_file + 8, sizeof(sky_state.mesh_height));
    for (strip_idx = 0; strip_idx < 4; ++strip_idx)
    {
        texture_rect[2] = strip_idx == 3 ? 15 : 16;
        texture_rect[3] = 62;
        texture_rect[0] = ((texture_layout[12].page_flags & 15) << 6) + 16 * strip_idx;
        texture_rect[1] = 16 * (texture_layout[12].page_flags & 16) + texture_layout[12].v;
        memcpy(&clut_x, clut_rectangle, sizeof(clut_x));
        memcpy(&clut_y, clut_rectangle + 2, sizeof(clut_y));
        build_mesh_uv(&sky_state.mesh_uv[strip_idx], 8, texture_rect, (sint16)clut_x, (sint16)clut_y);
    }
    mesh_build_vertices();
    sky_state.mesh_enabled = 1;
    return 1;
}

HORIZON_STATE horizon_state;

void horizon_reset(void)
{
    horizon_state = (HORIZON_STATE){0};
}

static uint32 update_view(void)
{
    FUNCTION_MARKER(0x80013F8C, "SLUS_010.53");
    const RENDER_VIEW *view;
    if (horizon_state.enabled)
    {
        sint32 view0_width;
        view = render_context.active_view;
        view0_width = ((sint16)((uint16)view->clip[0].w));
        horizon_state.span = ((uint16)(view0_width / 64 + 1));
        horizon_state.center_x[0] = ((uint16)(view->clip[0].x + (view0_width >> 1)));
        uint32 view1_half_width = ((sint16)((uint16)view->clip[1].w)) >> 1;
        horizon_state.center_x[1] = ((uint16)(view->clip[1].x + view1_half_width));
        return view1_half_width;
    }
    return 0x800D0000;
}

static uint32 load_textures(uint32 player_count)
{
    PSX_RECT upload_rectangle;
    uint16 rectangle_word;
    uint32 tile_idx;
    uint32 texture_count = 0;
    uint32 palette_count = 0;
    HORIZON_TILE *tile;
    const RESOURCE_TEXTURE_PLACEMENT *texture_layout;
    HEAP_BLOCK *reservation;
    uint8 *file_rectangle;
    uint32 vram_y;
    uint32 palette_source_idx;
    uint32 palette_row_offset;
    TEXTURE_IMAGE image;
    char path[96];
    const char *name;
    int length;
    FUNCTION_MARKER(0x80060C78, "RASHCDI.BIN");
    for (tile_idx = 0; tile_idx < 32; ++tile_idx)
    {
        tile = horizon_state.tiles + tile_idx;
        name = tile->name;
        if (!strlen(name) || !strncmp(name, "dummy", 5))
            continue;
        length = snprintf(path, sizeof(path), "DATA\\FE\\%s", name);
        XASSERT(!(length < 0 || length >= (int)sizeof(path)));

        if (texture_image_load(path, &reservation, &image))
            continue;
        texture_layout = resource_texture_layout(player_count);
        file_rectangle = image.pixels_rectangle;
        rectangle_word = (uint16)(((texture_layout[20].page_flags & 15) << 6) + 32 * (texture_count >> 3));
        memcpy((uint8 *)file_rectangle, &rectangle_word, sizeof(rectangle_word));
        rectangle_word = (uint16)(texture_layout[20].v + 16 * (texture_layout[20].page_flags & 16) + 32 * (texture_count & 7));
        memcpy((uint8 *)(file_rectangle + 2), &rectangle_word, sizeof(rectangle_word));
        memcpy(&upload_rectangle, file_rectangle, sizeof(upload_rectangle));
        texture_image_upload(&image, &upload_rectangle, 0);
        vram_y = 16 * (texture_layout[20].page_flags & 16) + texture_layout[20].v;
        tile->draw_mode = (vram_y & 256) >> 4 | texture_layout[20].page_flags & 15 | 128 | 4 * (vram_y & 512) | 0xE1000200;
        palette_source_idx = tile->palette_idx;
        tile->u = (uint8)(2 * (uint8)(*((const uint8 *)file_rectangle)));
        ++texture_count;
        tile->v = (uint8)((uint8)(*((const uint8 *)(file_rectangle + 2))));
        if (palette_source_idx == tile_idx)
        {
            palette_row_offset = 32 * palette_count++;
            file_rectangle = image.clut_rectangle;
            XASSERT(file_rectangle != NULL);
            XASSERT(file_rectangle);

            rectangle_word = (uint16)((texture_layout[20].page_flags & 15) << 6);
            memcpy((uint8 *)file_rectangle, &rectangle_word, sizeof(rectangle_word));
            vram_y = texture_layout[20].v + 16 * (texture_layout[20].page_flags & 16) + palette_row_offset + 31;
            rectangle_word = (uint16)128;
            memcpy((uint8 *)(file_rectangle + 4), &rectangle_word, sizeof(rectangle_word));
            rectangle_word = (uint16)vram_y;
            memcpy((uint8 *)(file_rectangle + 2), &rectangle_word, sizeof(rectangle_word));
            memcpy(&upload_rectangle, file_rectangle, sizeof(upload_rectangle));
            texture_image_upload(&image, &upload_rectangle, 1);
            memcpy(&upload_rectangle, file_rectangle, sizeof(upload_rectangle));
            tile->clut = (uint16)(((uint16)upload_rectangle.y) << 6 | ((uint16)upload_rectangle.x) >> 4 & 63);
        }
        heap_release(reservation);
        free(image.file);
    }
    for (tile_idx = 0; tile_idx < 32; ++tile_idx)
    {
        tile = horizon_state.tiles + tile_idx;
        palette_source_idx = tile->palette_idx;
        if (palette_source_idx != tile_idx)
            tile->clut = horizon_state.tiles[palette_source_idx].clut;
    }
    return 0;
}

uint32 horizon_init(uint32 players)
{
    uint32 index;
    FUNCTION_MARKER(0x80060EFC, "RASHCDI.BIN");
    if (!horizon_state.enabled)
        return 0;
    load_textures(players);
    for (index = 0; index < 27; ++index)
    {
        horizon_state.phase_x[index] = (uint16)(64 * index);
    }
    return update_view();
}

uint32 horizon_load(const HORIZON_DEFINITION *definition)
{
    FUNCTION_MARKER(0x800627A8, "RASHCDI.BIN");
    if (definition)
    {
        uint32 index;
        horizon_state.y_offset = definition->y_offset;
        horizon_state.color = definition->color;
        for (index = 0; index < 32; ++index)
        {
            horizon_state.tiles[index] = definition->tiles[index];
        }
        for (index = 0; index < 54; ++index)
        {
            horizon_state.tile_map[index / 2][index % 2] = definition->tile_map[index / 2][index % 2];
        }
        horizon_state.enabled = 1;
        return 1;
    }
    horizon_state.enabled = 0;
    return 0x80060000;
}

void horizon_draw_tiles(uint32 player_index)
{
    SVECTOR direction = {0};
    sint32 screen, projection, flags;
    uint32 phase;
    uint32 center;
    uint32 span;
    uint32 sector;
    uint32 first_sector;
    uint8 *packet;
    RENDER_CONTEXT *context;
    uint32 bytes;
    uint32 progress;
    uint32 column;
    uint32 x;
    uint32 y;
    uint32 row;
    HORIZON_TILE *resource;
    uint32 *slot;
    sint32 width;
    sint32 rounded;
    uint32 half_span;
    sint16 tile;

    FUNCTION_MARKER(0x80064CC8, "RASHCDG.BIN");
    direction.vx = ((uint16)rsin(race_views[player_index]->yaw & 0xFFF));
    direction.vz = ((uint16)rcos(race_views[player_index]->yaw & 0xFFF));
    RotTransPers(&direction, &screen, &projection, &flags);
    y = ((sint16)((uint32)screen >> 16)) - horizon_state.y_offset - 31;
    {
        const PSX_RECT *offsets = &render_context.active_view->clip[player_index];
        width = ((sint16)((uint16)offsets->w));
        rounded = width + 63;
        if (rounded < 0)
            rounded = width + 126;
        horizon_state.span = ((uint16)((rounded >> 6) + 1 | 1));
        center = ((uint16)offsets->x) + (((sint16)((uint16)offsets->w)) >> 1);
        horizon_state.center_x[player_index] = ((uint16)center);
    }
    phase = (27 * (race_views[player_index]->yaw & 0xFFFu)) >> 6;
    sector = (sint16)phase >> 6;
    span = horizon_state.span;
    half_span = (sint16)span >> 1;
    first_sector = sector - half_span;
    if (((sint32)first_sector) < 0)
        first_sector += 27;
    x = center - (phase - horizon_state.phase_x[sector]) - (half_span << 6);
    bytes = 48 * ((sint16)horizon_state.span);
    context = cur_render_context;
    packet = context->packet_cursor;
    if ((sint64)(packet - context->packet_storage) + bytes >= packet_queue.limit_offset)
    {
        packet = packet_queue_reserve(packet, bytes);
        cur_render_context->packet_cursor = packet;
    }
    bytes = 48 * ((sint16)horizon_state.span);
    context = cur_render_context;
    packet = context->packet_cursor;
    XASSERT(context->packet_storage && bytes <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (bytes));

    context->packet_cursor = packet + bytes;
    column = first_sector;
    for (progress = first_sector; (sint16)progress < (sint16)(first_sector + span); ++progress, ++column, x += 64)
    {
        uint32 tile_y = y;
        if ((sint16)column == 27)
            column = 0;
        for (row = 0; (sint16)row < 2; ++row, tile_y += 31)
        {
            tile = horizon_state.tile_map[(sint16)column][(sint16)row];
            if (tile == -1)
                continue;
            XASSERT(context->packet_storage && 24 <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (24));

            uint32 *commands = (uint32 *)packet;
            /* The leading E1 command occupies the sprite view's unused tag */
            SPRT *sprt = (SPRT *)(commands + 1);
            commands[0] = 0x05000000;
            resource = horizon_state.tiles + tile;
            commands[1] = resource->draw_mode;
            sprt->p[0].xy.x = ((uint16)x);
            sprt->p[0].xy.y = ((uint16)tile_y);
            sprt->rgbc.rgbc = horizon_state.color;
            commands[5] = 0x001F0040;
            sprt->p[0].uv_attr = resource->uv_attr;
            slot = render_context.race_ordering.viewport_ot;
            uint32 *ordering_tag = slot;
            commands[0] = commands[0] & 0xFF000000 | *ordering_tag & 0x00FFFFFF;
            *ordering_tag = *ordering_tag & 0xFF000000 | gpu_packet_link((uintptr)packet);
            packet += 24u;
        }
    }
}

SUN_STATE sun_state;

void sun_reset(void)
{
    sun_state = (SUN_STATE){
        .color = 0xFFFFFFu, .flare_color = 0x202040u, .flare_command = 0x101018u, .shadow_color = 0x404080u, .flags = 0x3u, .ambient_scale = 0x10000u, .texture_color = 0x0u, .texture_inverse = 0x0u, .project_pos = {0x171u, 0xFF8Eu, 0x171u, 0x0u},
                                  .light_rgb = {0xFF0000u, 0xFF0000u, 0xFF0000u},
                                  .direction = {0xF6C4u, 0x93Cu, 0xF6C4u, 0x0u},
                                  .diffuse_rgb = {0x0u, 0x0u, 0x0u},
                                  .texture_idx = 0x0u
    };
}

ENVIRONMENT_TUNING environment_tuning;
ENVIRONMENT_FILE_DATA environment_file_data;

static uint32 read_file(const char *path)
{
    uint32 handle;

    FUNCTION_MARKER(0x800655D4, "RASHCDI.BIN");
    handle = data_file_open_device(path, data_file_service.default_device);
    if ((sint32)handle < 0)
        return (uint32)DEBUG_PRINTF("Cannot open %s for reading\n", path);
    data_file_read_bytes(handle, &environment_file_data, 12888);
    return data_file_close_handle(handle);
}

void environment_tuning_load(void)
{
    char path[128];
    char language[3] = "en";
    sint32 length;

    FUNCTION_MARKER(0x800674F8, "RASHCDI.BIN");

    length = snprintf(path, sizeof(path), "DATA\\ENV.%s", language);
    XASSERT(length >= 0 && (uint32)length < sizeof(path));
    read_file(path);
    const uint8 *record = environment_file_data.tuning;
    memcpy(environment_tuning.surface_grip, record, sizeof(environment_tuning.surface_grip));
    memcpy(environment_tuning.surface_drive, record + 64, sizeof(environment_tuning.surface_drive));
    memcpy(&environment_tuning.rider_drag, record + 128, sizeof(environment_tuning.rider_drag));
    memcpy(&environment_tuning.body_drag, record + 132, sizeof(environment_tuning.body_drag));
    memcpy(&environment_tuning.collision_pitch_min, record + 136, sizeof(environment_tuning.collision_pitch_min));
    memcpy(&environment_tuning.collision_pitch_max, record + 140, sizeof(environment_tuning.collision_pitch_max));
    memcpy(&environment_tuning.collision_speed, record + 144, sizeof(environment_tuning.collision_speed));
    memcpy(&environment_tuning.boost_ticks, record + 148, sizeof(environment_tuning.boost_ticks));
    memcpy(environment_tuning.steer_curve.values, record + 152, sizeof(environment_tuning.steer_curve.values));
    memcpy(environment_tuning.drive_curve.values, record + 164, sizeof(environment_tuning.drive_curve.values));
    memcpy(&environment_tuning.axis_deadzone, record + 176, sizeof(environment_tuning.axis_deadzone));
    memcpy(&environment_tuning.axis_step, record + 178, sizeof(environment_tuning.axis_step));
    memcpy(&environment_tuning.linked_peer_min_speed, record + 180, sizeof(environment_tuning.linked_peer_min_speed));
    memcpy(&environment_tuning.linked_self_min_speed, record + 184, sizeof(environment_tuning.linked_self_min_speed));
    memcpy(&environment_tuning.linked_range, record + 188, sizeof(environment_tuning.linked_range));
    memcpy(&environment_tuning.linked_default_range, record + 192, sizeof(environment_tuning.linked_default_range));
    memcpy(&environment_tuning.linked_pull, record + 196, sizeof(environment_tuning.linked_pull));
    memcpy(&environment_tuning.linked_damping, record + 200, sizeof(environment_tuning.linked_damping));
}

static uint32 project_mesh_vertex(const SVECTOR *address)
{
    SVECTOR vertex;
    sint32 screen;
    sint32 flags;

    vertex.vx = address->vx;
    vertex.vy = address->vy;
    vertex.vz = address->vz;
    vertex.pad = address->pad;
    gte_project(&vertex, &screen, &flags);
    return screen;
}

static uint32 draw_gradient_quad(uint32 *ot, uint32 xy0, uint32 xy1, uint32 xy2, uint32 xy3, uint32 rgb0, uint32 rgb1, uint32 rgb2, uint32 rgb3)
{
    RENDER_CONTEXT *context = cur_render_context;
    uint8 *packet = context->packet_cursor;
    unsigned index;
    const uint32 positions[4] = {xy0, xy1, xy2, xy3};
    const uint32 colors[4] = {rgb0, rgb1, rgb2, rgb3};

    FUNCTION_MARKER(0x800642F8, "RASHCDG.BIN");
    if ((sint64)(packet - context->packet_storage) + 36 >= packet_queue.limit_offset)
        packet = packet_queue_reserve(packet, 36);
    XASSERT(context->packet_storage && 36 <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (36));

    context->packet_cursor = packet + 36;
    XASSERT(context->packet_storage && sizeof(POLY_G4) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(POLY_G4)));

    POLY_G4 *poly = (POLY_G4 *)packet;
    uint32 *ordering_tag = ot;
    setPolyG4(poly);
    for (index = 0; index != 4; ++index)
    {
        poly->p[index].xy.xy = positions[index];
        poly->p[index].rgbc.r = (uint8)colors[index];
        poly->p[index].rgbc.g = (uint8)(colors[index] >> 8);
        poly->p[index].rgbc.b = (uint8)(colors[index] >> 16);
    }
    poly->tag = poly->tag & 0xff000000 | *ordering_tag & 0x00ffffff;
    *ordering_tag = *ordering_tag & 0xff000000 | gpu_packet_link((uintptr)packet);
    return *ordering_tag;
}

static uint32 sky_mesh_draw(void)
{
    sint32 segment = 24 * (sint16)sky_state.mesh_view_column[0] / 110;
    RENDER_CONTEXT *display = cur_render_context;
    uint8 *packet = display->packet_cursor;
    uint32 *ot = render_context.race_ordering.viewport_ot + 1;
    const SVECTOR *source = sky_state.mesh_vertices + 2 * segment;
    uint32 previous_first;
    uint32 previous_second;
    uint32 previous_clip;
    unsigned index;

    FUNCTION_MARKER(0x8006396C, "RASHCDG.BIN");
    if ((sint64)(packet - display->packet_storage) + 320 >= packet_queue.limit_offset)
    {
        packet = packet_queue_reserve(packet, 320);
        display->packet_cursor = packet;
    }
    previous_first = project_mesh_vertex(source);
    previous_second = project_mesh_vertex(source + 1);
    previous_clip = previous_first & previous_second & 0x8000 | ((sint16)(previous_first & 0xffff) >= 385 && (sint16)(previous_second & 0xffff) >= 385);
    source += 2;
    for (index = 0; index != 8; ++index, ++segment)
    {
        uint32 current_first;
        uint32 current_second;
        uint32 current_clip;

        if (segment == 23)
            source = sky_state.mesh_vertices;
        current_first = project_mesh_vertex(source);
        current_second = project_mesh_vertex(source + 1);
        current_clip = current_first & current_second & 0x8000 | ((sint16)(current_first & 0xffff) >= 385 && (sint16)(current_second & 0xffff) >= 385);
        source += 2;
        if (!(previous_clip & current_clip))
        {
            const PANORAMA_UV_DESCRIPTOR *descriptor = &sky_state.mesh_uv[(uint32)segment & 3];

            XASSERT(display->packet_storage && sizeof(POLY_FT4) <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (sizeof(POLY_FT4)));

            POLY_FT4 *poly = (POLY_FT4 *)packet;
            uint32 *ordering_tag = ot;
            poly->tag = *ordering_tag | 0x09000000;
            poly->rgbc.rgbc = 0x2f000000;
            poly->p[0].xy.xy = previous_first;
            poly->p[0].uv_attr = descriptor->words[0];
            poly->p[1].xy.xy = current_first;
            poly->p[1].uv_attr = descriptor->words[1];
            poly->p[2].xy.xy = previous_second;
            poly->p[2].uv_attr = (uint16)(descriptor->words[2] >> 16);
            poly->p[3].xy.xy = current_second;
            poly->p[3].uv_attr = descriptor->words[2];
            *ordering_tag = gpu_packet_link((uintptr)packet);
            packet += 40;
        }
        previous_first = current_first;
        previous_second = current_second;
        previous_clip = current_clip;
    }
    display->packet_cursor = packet;
    return 0x800D6CB8;
}

static uint32 pack_xy(sint16 x, sint16 y)
{
    return (uint16)x | (uint32)(uint16)y << 16;
}

static uint32 blend_color(const SKY_COLOR *start_color, const SKY_COLOR *end_color, sint32 weight)
{
    uint32 packed_rgb = 0;
    unsigned component;

    for (component = 0; component != 3; ++component)
    {
        packed_rgb |= ((uint32)fixed_mul(weight, end_color->component[component]) + (uint32)fixed_mul(0x10000 - weight, start_color->component[component]) & 0xff) << (8 * component);
    }
    return packed_rgb;
}

static uint32 project_direction(sint32 horizontal, sint32 vertical)
{
    SVECTOR vector;
    sint32 screen;
    sint32 flags;

    horizontal &= 0xfff;
    vertical &= 0xfff;
    vector.vx = ((uint16)rsin(horizontal));
    vector.vy = -((uint16)rsin(vertical));
    vector.vz = ((uint16)rcos(horizontal));
    vector.pad = 0;
    gte_project(&vector, &screen, &flags);
    return screen;
}

static uint32 sky_draw(uint32 player_index)
{
    sint32 heading = (sint16)race_views[player_index]->yaw;
    sint32 relative = heading - ((sint32)sky_state.yaw);
    sint32 left = relative - 426;
    sint32 right = relative + 426;
    uint32 center_screen;
    uint32 horizon_screen;
    const SKY_COLOR *selected_color = NULL;
    uint32 mode = 0;
    uint32 top_left;
    uint32 top_right;
    uint32 bottom_left;
    uint32 bottom_right;
    uint32 left_horizon;
    uint32 right_horizon;
    uint32 left_color;
    uint32 right_color;
    uint32 upper_color = sky_color_word(&sky_state.vertical_color[0]) & 0x00ffffff;
    uint32 lower_color = sky_color_word(&sky_state.vertical_color[1]) & 0x00ffffff;
    uint32 *ot = render_context.race_ordering.viewport_ot + 3;

    FUNCTION_MARKER(0x80063C5C, "RASHCDG.BIN");
    center_screen = project_direction(heading, 0);
    if (left < 0)
        left += 4096;
    if (right < 0)
        right += 4096;
    else if (right >= 4097)
        right -= 4096;
    if (left >= 3073 && right < 1024)
    {
        mode = 1;
        selected_color = &sky_state.horizon_color[0];
        horizon_screen = project_direction(sky_state.yaw, sky_state.pitch);
    }
    else if (left < 2048 && right >= 2049)
    {
        mode = 2;
        selected_color = &sky_state.horizon_color[1];
        horizon_screen = project_direction(((sint32)sky_state.yaw) + 2048, sky_state.pitch);
    }
    else
    {
        horizon_screen = project_direction(heading - 426, sky_state.pitch);
    }
    if (left >= 2049)
        left = 4096 - left;
    if (right >= 2049)
        right = 4096 - right;
    left_color = blend_color(&sky_state.horizon_color[0], &sky_state.horizon_color[1], left << 5);
    right_color = blend_color(&sky_state.horizon_color[0], &sky_state.horizon_color[1], right << 5);
    if (cur_session->player_count < 2)
    {
        sint16 bottom = (sint16)(center_screen >> 16) + 10;

        if (horizon_state.enabled)
            bottom -= horizon_state.y_offset;
        sky_state.corner[2][1] = bottom;
        sky_state.corner[3][1] = bottom;
    }
    else
    {
        const PSX_RECT *viewport = &render_context.active_view->clip[player_index];
        sint16 x = viewport->x;
        sint16 y = viewport->y;
        sint16 width = viewport->w;
        sint16 bottom = (sint16)(center_screen >> 16);

        sky_state.corner[0][0] = x;
        sky_state.corner[0][1] = y;
        sky_state.corner[1][0] = ((uint16)(x + width));
        sky_state.corner[1][1] = y;
        sky_state.corner[2][0] = ((uint16)(x + width));
        sky_state.corner[3][0] = x;
        if (horizon_state.enabled)
            bottom -= horizon_state.y_offset;
        sky_state.corner[2][1] = bottom;
        sky_state.corner[3][1] = bottom;
    }
    top_left = pack_xy(sky_state.corner[0][0], sky_state.corner[0][1]);
    top_right = pack_xy(sky_state.corner[1][0], sky_state.corner[1][1]);
    bottom_right = pack_xy(sky_state.corner[2][0], sky_state.corner[2][1]);
    bottom_left = pack_xy(sky_state.corner[3][0], sky_state.corner[3][1]);
    left_horizon = pack_xy(sky_state.corner[0][0], (sint16)(horizon_screen >> 16));
    right_horizon = pack_xy(sky_state.corner[1][0], (sint16)(horizon_screen >> 16));
    if (mode)
    {
        uint32 selected_upper = sky_color_word(selected_color) & 0x00ffffff;
        uint32 left_top = pack_xy((sint16)horizon_screen, sky_state.corner[0][1]);
        uint32 left_bottom = pack_xy((sint16)horizon_screen, sky_state.corner[3][1]);

        draw_gradient_quad(ot, left_top, top_left, horizon_screen, left_horizon, upper_color, upper_color, selected_upper, left_color);
        draw_gradient_quad(ot, top_right, left_top, right_horizon, horizon_screen, upper_color, upper_color, right_color, selected_upper);
        draw_gradient_quad(ot, left_horizon, horizon_screen, bottom_left, left_bottom, left_color, selected_upper, lower_color, lower_color);
        return draw_gradient_quad(ot, right_horizon, horizon_screen, bottom_right, left_bottom, right_color, selected_upper, lower_color, lower_color);
    }
    draw_gradient_quad(ot, top_right, top_left, right_horizon, left_horizon, upper_color, upper_color, right_color, left_color);
    return draw_gradient_quad(ot, left_horizon, right_horizon, bottom_left, bottom_right, left_color, right_color, lower_color, lower_color);
}

static void emit_draw_mode(uint32 *link, int dtd)
{
    RENDER_CONTEXT *display = cur_render_context;
    uint8 *packet = display->packet_cursor;
    DR_MODE *mode;

    if ((sint64)(packet - display->packet_storage) + 12 >= packet_queue.limit_offset)
        packet = packet_queue_reserve(packet, 12);
    XASSERT(display->packet_storage && 12 <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (12));

    display->packet_cursor = packet + 12;
    XASSERT(display->packet_storage && sizeof(DR_MODE) <= display->packet_bytes && (uintptr)packet >= (uintptr)display->packet_storage && (uintptr)packet - (uintptr)display->packet_storage <= display->packet_bytes - (sizeof(DR_MODE)));

    mode = (DR_MODE *)packet;
    uint32 *ordering_tag = link;
    mode->tag = *ordering_tag;
    *ordering_tag = gpu_packet_link((uintptr)packet);
    SetDrawMode(mode, 0, dtd, 0x120, 0);
    return;
}

void sun_project(const uint16 position[4], uint32 *link, uint32 player_index)
{
    RACE_VIEW *actor = race_views[player_index];
    MATRIX matrix;
    SVECTOR vertex;
    VECTOR transformed;
    sint32 screen;
    sint32 flags;
    sint32 center_x = 192;
    sint32 center_y = 120;
    sint32 offset_x;
    sint32 offset_y;
    sint32 scale;

    FUNCTION_MARKER(0x8002C4F8, "SLUS_010.53");
    hd_sun_capture(position, player_index);
    memset(&matrix, 0, sizeof(matrix));
    memcpy(matrix.m, actor->rotation.matrix.m, 18);
    SetRotMatrix(&matrix);
    SetTransMatrix(&matrix);
    lens_flare.visible[player_index] = (uint8)0;
    vertex.vx = position[0];
    vertex.vy = position[1];
    vertex.vz = position[2];
    vertex.pad = position[3];
    gte_transform(&vertex, &transformed, &flags);
    if (transformed.vz < transformed.vx || transformed.vz < -transformed.vx)
        return;
    gte_project(&vertex, &screen, &flags);
    if (cur_session->player_count >= 2)
    {
        const PSX_RECT *viewport = &render_context.active_view->clip[player_index];

        center_x = (sint16)((uint16)viewport->x) + (sint16)((uint16)viewport->w) / 2;
        center_y = (sint16)((uint16)viewport->y) + (sint16)((uint16)viewport->h) / 2;
    }
    offset_x = 4 * ((sint16)screen - center_x);
    offset_y = 4 * ((sint16)(screen >> 16) - center_y);
    scale = 4 * ((sint32)actor->projection_distance);
    if (scale >= 2897)
        scale = 2896;
    lens_flare.screen[player_index].word = screen;
    lens_flare.translation[player_index][0] = offset_x;
    lens_flare.translation[player_index][1] = offset_y;
    lens_flare.translation[player_index][2] = scale;
    if ((sint16)screen < 381 && !(sun_state.flags & 4))
    {
        XY quad[4];
        RGBC color;
        sint16 x = (sint16)screen;
        sint16 y = (sint16)(screen >> 16);

        color.rgbc = 0x00ffffff;
        quad[0].xy = pack_xy(x - 2, y - 2);
        quad[1].xy = pack_xy(x + 3, y - 2);
        quad[2].xy = pack_xy(x - 2, y + 3);
        quad[3].xy = pack_xy(x + 3, y + 3);
        flare_draw_opaque_quad(quad, &color, link);
        lens_flare.visible[player_index] = (uint8)1;
    }
    emit_draw_mode(link, 1);
    if (sun_state.flags & 1)
    {
        XY point;
        RGBC sun_color;

        point.xy = screen;
        sun_color.rgbc = sun_state.color;
        flare_draw_textured_rect(&point, &sun_color, 16, 13, 7, link);
    }
    else
    {
        XY point;
        RGBC sun_color;

        memset(&matrix, 0, sizeof(matrix));
        matrix.m[0][0] = 1024;
        matrix.m[1][1] = 1024;
        matrix.m[2][2] = 1024;
        matrix.t[0] = offset_x;
        matrix.t[1] = offset_y;
        matrix.t[2] = scale;
        SetRotMatrix(&matrix);
        SetTransMatrix(&matrix);
        point.xy = screen;
        sun_color.rgbc = sun_state.color;
        flare_draw_fan(&point, &sun_color, link);
    }
    emit_draw_mode(link, 0);
}

void sun_draw_flare_mesh(const uint32 *center_xy, const uint32 *center_rgbc, uint32 *ordering_slot)
{
    uint32 screens[12];
    uint32 index;

    FUNCTION_MARKER(0x8002BAE8, "SLUS_010.53");
    for (index = 0; index != 12; ++index)
    {
        const FLARE_VERTEX *source = &flare_vertices[index];
        SVECTOR vertex;
        sint32 screen;
        sint32 flags;

        vertex.vx = source->coord[0];
        vertex.vy = source->coord[1];
        vertex.vz = source->coord[2];
        vertex.pad = source->coord[3];
        gte_project(&vertex, &screen, &flags);
        screens[index] = screen;
    }
    for (index = 8; index != 0; --index)
    {
        uint32 item = index - 1;
        RENDER_CONTEXT *context = cur_render_context;
        uint8 *packet = context->packet_cursor;
        uint32 center_color;
        sint32 vertex_index;

        if ((sint64)(packet - context->packet_storage) + 36u >= packet_queue.limit_offset)
        {
            uint8 *allocation = packet_queue_reserve(packet, 36);
            context = cur_render_context;
            context->packet_cursor = allocation;
        }
        context = cur_render_context;
        packet = context->packet_cursor;
        XASSERT(context->packet_storage && 36u <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (36u));

        context->packet_cursor = packet + 36;
        XASSERT(context->packet_storage && sizeof(POLY_G4) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(POLY_G4)));

        POLY_G4 *poly = (POLY_G4 *)packet;
        uint32 *ordering_tag = ordering_slot;
        poly->tag = *ordering_tag;
        *ordering_tag = gpu_packet_link((uintptr)packet);
        poly->p[0].rgbc.rgbc = 0x3A000000;
        center_color = (*center_rgbc);
        poly->p[2].rgbc.rgbc = 0;
        poly->p[3].rgbc.rgbc = 0;
        setlen(poly, 8);
        poly->p[1].rgbc.rgbc = center_color;
        vertex_index = flare_mesh_indices[0][item];
        poly->p[0].xy.xy = screens[vertex_index];
        poly->p[1].xy.xy = (*center_xy);
        vertex_index = flare_mesh_indices[2][item];
        poly->p[2].xy.xy = screens[vertex_index];
        vertex_index = flare_mesh_indices[1][item];
        poly->p[3].xy.xy = screens[vertex_index];
    }
    return;
}

uint32 background_draw(uint32 player_index)
{
    uint32 sky_enabled;
    MATRIX translation = {0};

    FUNCTION_MARKER(0x80064B9C, "RASHCDG.BIN");
    SetTransMatrix(&translation);
    SetRotMatrix(&race_views[player_index]->rotation.matrix);
    panorama_update_view(player_index);
    if (cur_session->player_count == 1 && (sint16)panorama_stream.control.decoded_pair_idx != -1)
        panorama_draw();
    if (cur_session->player_count == 2 && horizon_state.enabled)
        horizon_draw_tiles(player_index);
    if (sky_state.mesh_enabled)
        sky_mesh_draw();
    hd_background_capture(player_index);
    sky_enabled = sky_state.enabled;
    if (sky_enabled)
        return sky_draw(player_index);
    return sky_enabled;
}

uint32 background_close(void)
{
    FUNCTION_MARKER(0x80060754, "RASHCDI.BIN");
    hd_background_reset();
    panorama_stream_close();
    horizon_state.enabled = 0;
    sky_state.enabled = 0;
    return 0x80060000;
}

uint32 background_init(void)
{
    uint32 players;
    FUNCTION_MARKER(0x8006068C, "RASHCDI.BIN");
    hd_background_reset();
    players = cur_session->player_count;
    if (players == 1)
    {
        panorama_stream_init(1);
    }
    if (players == 2)
        return horizon_init(players);
    return 2;
}

static void panorama_mask_tile(PANORAMA_IMAGE_WORKSPACE *image, uint32 word_offset, const uint8 packed[8]);
static void panorama_decode_next(void);
static void panorama_update_stream(void);
static void panorama_decode_step(void);
static void panorama_draw_strips(void);

PANORAMA_STREAM_STATE panorama_stream;

enum
{
    PANORAMA_PROJECTION_ROWS = 18
};

static const uint8 *panorama_chunk_span(const PANORAMA_CHUNK *chunk, uint32 offset, uint32 bytes)
{
    XASSERT(chunk && chunk->data && offset <= chunk->bytes && bytes <= chunk->bytes - offset);

    return chunk->data + offset;
}

static void panorama_upload_tiles(void)
{
    sint32 initial_write_column;
    sint32 reclaim_read_column;
    sint32 forward_upload_column;
    sint32 reclaim_write_column;
    sint32 backward_upload_column;

    PSX_RECT rectangle = {.w = 16, .h = 16};
    sint32 row;
    sint32 budget;
    sint32 remaining;
    sint32 bits;
    sint32 height;
    PANORAMA_CHUNK code_chunk, mask_chunk;
    uint32 codes;
    uint32 pixel_word_offset;
    uint32 masks;
    uint32 code;
    sint32 skipped;

    FUNCTION_MARKER(0x800657A8, "RASHCDG.BIN");
    if (((sint16)panorama_stream.control.direction) == 1)
    {
        row = ((sint16)panorama_stream.control.loaded_end) + 1;
        if (row >= 110)
            row = 0;
        budget = 2 - row % 2;
        if (((sint16)panorama_stream.control.pending_columns) < budget)
            budget = ((sint16)panorama_stream.control.pending_columns);
        --budget;
        while (budget != -1)
        {
            remaining = panorama_stream.tables.tile_count[row];
            if (remaining)
            {
                rectangle.x = panorama_stream.control.write_x;
                rectangle.y = panorama_stream.control.write_y;
                height = (initial_write_column = ((sint32)(((sint16)panorama_stream.control.write_x) - panorama_stream.origin_x)) / 64, (sint32)((sint16)panorama_stream.control.column_end_y[(uint32)initial_write_column]));
                bits = 6;
                code_chunk = panorama_stream.tables.chunks[1];
                codes = 8 + 2 * (uint32)row;
                pixel_word_offset = ((sint16)panorama_stream.tables.pixel_offset[(uint32)row]) / 4u;
                while ((*panorama_chunk_span(&code_chunk, codes, 1) >> bits & 3u) == 0)
                {
                    bits -= 2;
                    if (bits < 0)
                    {
                        bits = 6;
                        ++codes;
                    }
                }
                mask_chunk = panorama_stream.tables.chunks[3];
                masks = 72 + 8 * ((sint16)panorama_stream.tables.mask_offset[(uint32)row]);
                while (remaining)
                {
                    panorama_stream.control.ring_bounds[1] = ((uint16)(panorama_stream.control.ring_bounds[1] + 1));
                    if (((sint16)panorama_stream.control.capacity_rows) - 1 < ((sint16)panorama_stream.control.ring_bounds[1]))
                        panorama_stream.control.ring_bounds[1] = ((uint16)0);
                    if (!((sint16)panorama_stream.control.boundary_mode) && ((sint16)panorama_stream.control.ring_bounds[1]) == ((sint16)panorama_stream.control.ring_bounds[0]))
                    {
                        skipped = 0;
                        while (skipped < remaining)
                        {
                            skipped += panorama_stream.tables.tile_count[panorama_stream.control.loaded_start];
                            panorama_stream.control.loaded_start = ((uint16)(panorama_stream.control.loaded_start + 1));
                            if (((sint16)panorama_stream.control.loaded_start) == 110)
                                panorama_stream.control.loaded_start = ((uint16)0);
                        }
                        sint32 reclaim_height = (reclaim_read_column = ((sint32)(((sint16)panorama_stream.control.read_x) - panorama_stream.origin_x)) / 64, (sint32)((sint16)panorama_stream.control.column_end_y[(uint32)reclaim_read_column]));
                        panorama_stream.control.read_y = ((uint16)(panorama_stream.control.read_y + skipped * 16u));
                        while (((sint16)panorama_stream.control.read_y) >= reclaim_height)
                        {
                            panorama_stream.control.read_y = ((uint16)(panorama_stream.control.read_y - (uint32)reclaim_height + ((uint16)panorama_stream.origin_y)));
                            panorama_stream.control.read_x = ((uint16)(panorama_stream.control.read_x + 16));
                            if (((sint16)panorama_stream.control.read_x) >= (sint16)(((uint16)panorama_stream.origin_x) + 192))
                                panorama_stream.control.read_x = ((uint16)panorama_stream.origin_x);
                        }
                        panorama_stream.control.ring_row = ((uint16)(panorama_stream.control.ring_row + (uint32)skipped));
                        if (((sint16)panorama_stream.control.ring_row) >= ((sint16)panorama_stream.control.active_rows))
                            panorama_stream.control.ring_row = ((uint16)(panorama_stream.control.ring_row - panorama_stream.control.active_rows));
                        panorama_stream.control.ring_bounds[0] = ((uint16)(panorama_stream.control.ring_bounds[0] + (uint32)skipped));
                        if (((sint16)panorama_stream.control.ring_bounds[0]) >= ((sint16)panorama_stream.control.active_rows))
                            panorama_stream.control.ring_bounds[0] = ((uint16)(panorama_stream.control.ring_bounds[0] - panorama_stream.control.active_rows));
                    }
                    code = *panorama_chunk_span(&code_chunk, codes, 1) >> bits & 3u;
                    bits -= 2;
                    if (bits < 0)
                    {
                        bits = 6;
                        ++codes;
                    }
                    if (code == 2)
                    {
                        panorama_mask_tile(&panorama_stream.image, pixel_word_offset, panorama_chunk_span(&mask_chunk, masks, 8));
                        masks += 8;
                    }
                    gpu_upload_native(&rectangle, panorama_stream.image.words + pixel_word_offset);
                    panorama_stream.control.active_rows = ((uint16)(panorama_stream.control.active_rows + 1));
                    if (((sint16)panorama_stream.control.capacity_rows) < ((sint16)panorama_stream.control.active_rows))
                        panorama_stream.control.active_rows = panorama_stream.control.capacity_rows;
                    pixel_word_offset += 128;
                    rectangle.y = (sint16)(rectangle.y + 16);
                    if (rectangle.y >= height)
                    {
                        rectangle.y = (sint16)panorama_stream.origin_y;
                        rectangle.x = (sint16)(rectangle.x + 16);
                        if (rectangle.x >= (sint16)((uint16)panorama_stream.origin_x + 192))
                            rectangle.x = (sint16)panorama_stream.origin_x;
                        height = (forward_upload_column = ((sint32)(rectangle.x - panorama_stream.origin_x)) / 64, (sint32)((sint16)panorama_stream.control.column_end_y[(uint32)forward_upload_column]));
                    }
                    --remaining;
                }
                panorama_stream.control.write_x = rectangle.x;
                panorama_stream.control.boundary_mode = ((uint16)0);
                panorama_stream.control.write_y = rectangle.y;
            }
            panorama_stream.control.loaded_end = ((uint16)row);
            panorama_stream.control.pending_columns = ((uint16)(panorama_stream.control.pending_columns - 1));
            ++row;
            if (((sint16)panorama_stream.control.pending_columns) <= 0)
                goto complete;
            if (row >= 110)
                row = 0;
            --budget;
        }
    }
    else
    {
        row = ((sint16)panorama_stream.control.loaded_start) - 1;
        if (row < 0)
            row = 109;
        budget = row % 2 + 1;
        if (((sint16)panorama_stream.control.pending_columns) < budget)
            budget = ((sint16)panorama_stream.control.pending_columns);
        --budget;
        while (budget != -1)
        {
            remaining = panorama_stream.tables.tile_count[row];
            if (remaining)
            {
                rectangle.x = panorama_stream.control.read_x;
                rectangle.y = panorama_stream.control.read_y;
                bits = 0;
                code_chunk = panorama_stream.tables.chunks[1];
                codes = 9 + 2 * (uint32)row;
                pixel_word_offset = ((sint16)panorama_stream.tables.pixel_offset[(uint32)row]) / 4u + ((uint32)remaining - 1) * 128;
                while ((*panorama_chunk_span(&code_chunk, codes, 1) >> bits & 3u) == 0)
                {
                    bits += 2;
                    if (bits >= 7)
                    {
                        bits = 0;
                        --codes;
                    }
                }
                mask_chunk = panorama_stream.tables.chunks[3];
                masks = 72;
                if (row < 109)
                    masks += 8 * (((sint16)panorama_stream.tables.mask_offset[(uint32)(row + 1)]) - 1);
                else
                {
                    sint32 look_bits = bits + 2;
                    uint32 look_codes = codes;
                    masks += 8 * ((sint16)panorama_stream.tables.mask_offset[(uint32)row]);
                    if (look_bits >= 7)
                    {
                        look_bits = 0;
                        --look_codes;
                    }
                    if ((*panorama_chunk_span(&code_chunk, look_codes, 1) >> look_bits & 3u) == 2)
                    {
                        do
                        {
                            look_bits += 2;
                            if (look_bits >= 7)
                            {
                                look_bits = 0;
                                --look_codes;
                            }
                        } while ((*panorama_chunk_span(&code_chunk, look_codes, 1) >> look_bits & 3u) == 2);
                    }
                }
                while (remaining)
                {
                    panorama_stream.control.ring_bounds[0] = ((uint16)(panorama_stream.control.ring_bounds[0] - 1));
                    if (((sint16)panorama_stream.control.ring_bounds[0]) < 0)
                        panorama_stream.control.ring_bounds[0] = ((uint16)(panorama_stream.control.capacity_rows - 1));
                    if (!((sint16)panorama_stream.control.boundary_mode) && ((sint16)panorama_stream.control.ring_bounds[1]) == ((sint16)panorama_stream.control.ring_bounds[0]))
                    {
                        skipped = 0;
                        while (skipped < remaining)
                        {
                            skipped += panorama_stream.tables.tile_count[panorama_stream.control.loaded_end];
                            panorama_stream.control.loaded_end = ((uint16)(panorama_stream.control.loaded_end - 1));
                            if (((sint16)panorama_stream.control.loaded_end) < 0)
                                panorama_stream.control.loaded_end = ((uint16)109);
                        }
                        panorama_stream.control.write_y = ((uint16)(panorama_stream.control.write_y - skipped * 16u));
                        while (((sint16)panorama_stream.control.write_y) < ((sint32)panorama_stream.origin_y))
                        {
                            panorama_stream.control.write_x = ((uint16)(panorama_stream.control.write_x - 16));
                            if (((sint16)panorama_stream.control.write_x) < ((sint16)((uint16)panorama_stream.origin_x)))
                                panorama_stream.control.write_x = ((uint16)(((uint16)panorama_stream.origin_x) + 176));
                            height = (reclaim_write_column = ((sint32)(((sint16)panorama_stream.control.write_x) - panorama_stream.origin_x)) / 64, (sint32)((sint16)panorama_stream.control.column_end_y[(uint32)reclaim_write_column]));
                            panorama_stream.control.write_y = ((uint16)(panorama_stream.control.write_y + (uint32)height - ((uint16)panorama_stream.origin_y)));
                        }
                        panorama_stream.control.ring_bounds[1] = ((uint16)(panorama_stream.control.ring_bounds[1] - (uint32)skipped));
                        if (((sint16)panorama_stream.control.ring_bounds[1]) < 0)
                            panorama_stream.control.ring_bounds[1] = ((uint16)(panorama_stream.control.ring_bounds[1] + panorama_stream.control.active_rows));
                    }
                    code = *panorama_chunk_span(&code_chunk, codes, 1) >> bits & 3u;
                    bits += 2;
                    if (bits >= 7)
                    {
                        bits = 0;
                        --codes;
                    }
                    if (code == 2)
                    {
                        panorama_mask_tile(&panorama_stream.image, pixel_word_offset, panorama_chunk_span(&mask_chunk, masks, 8));
                        masks -= 8;
                    }
                    gpu_upload_native(&rectangle, panorama_stream.image.words + pixel_word_offset);
                    pixel_word_offset -= 128;
                    rectangle.y = (sint16)(rectangle.y - 16);
                    if (rectangle.y < (sint32)panorama_stream.origin_y)
                    {
                        rectangle.x = (sint16)(rectangle.x - 16);
                        if (rectangle.x < (sint16)panorama_stream.origin_x)
                        {
                            rectangle.x = (sint16)((uint16)panorama_stream.origin_x + 176);
                            panorama_stream.control.active_rows = panorama_stream.control.capacity_rows;
                        }
                        height = (backward_upload_column = ((sint32)(rectangle.x - panorama_stream.origin_x)) / 64, (sint32)((sint16)panorama_stream.control.column_end_y[(uint32)backward_upload_column]));
                        rectangle.y = (sint16)(height - 16);
                    }
                    panorama_stream.control.ring_row = ((uint16)(panorama_stream.control.ring_row - 1));
                    if (((sint16)panorama_stream.control.ring_row) < 0)
                        panorama_stream.control.ring_row = ((uint16)(panorama_stream.control.capacity_rows - 1));
                    --remaining;
                }
                panorama_stream.control.boundary_mode = ((uint16)0);
                panorama_stream.control.read_x = rectangle.x;
                panorama_stream.control.read_y = rectangle.y;
            }
            if (((sint16)panorama_stream.control.capacity_rows) < ((sint16)panorama_stream.control.active_rows))
                panorama_stream.control.active_rows = panorama_stream.control.capacity_rows;
            panorama_stream.control.loaded_start = ((uint16)row);
            panorama_stream.control.pending_columns = ((uint16)(panorama_stream.control.pending_columns - 1));
            --row;
            if (((sint16)panorama_stream.control.pending_columns) <= 0)
                goto complete;
            if (row < 0)
                row = 109;
            --budget;
        }
    }
    while (DrawSync(1))
    {
        /* Original 800662B4 is a return-only wait hook */
    }
    panorama_decode_next();
    return;
complete:
    panorama_stream.control.decode_state = (uint32)0;
    panorama_stream.control.pending_columns = ((uint16)0);
    return;
}

static uint32 panorama_uv_build(PANORAMA_UV_DESCRIPTOR *packet, uint32 depth, const uint32 texture_rect[4], uint32 clut_x, uint32 clut_y)
{
    uint32 shift;
    uint32 bottom_v;
    FUNCTION_MARKER(0x80060894, "RASHCDI.BIN");
    shift = 2 - (depth & 7) & 31;
    packet->tpage = (uint16)(getTPage(depth & 7, 0, texture_rect[0], texture_rect[1]));
    packet->clut = (uint16)(getClut(clut_x, clut_y));
    packet->u2 = (uint8)((texture_rect[0] & 63) << shift);
    packet->u3 = (uint8)((texture_rect[0] & 63) << shift);
    packet->u1 = (uint8)(((uint32)packet->u2) + (texture_rect[2] << shift) - 1);
    packet->u0 = (uint8)(((uint32)packet->u3) + (texture_rect[2] << shift) - 1);
    packet->v0 = (uint8)texture_rect[1];
    packet->v3 = (uint8)texture_rect[1];
    packet->v1 = (uint8)(packet->v0 + (texture_rect[3] & 255) - 1);
    bottom_v = packet->v3 + (texture_rect[3] & 255) - 1;
    packet->v2 = (uint8)bottom_v;
    return bottom_v;
}

static void panorama_build_uv(void)
{
    uint32 vector[4];
    PANORAMA_UV_DESCRIPTOR *packet;
    uint32 count = 0;
    uint32 row;
    sint32 column;
    sint32 difference;
    sint32 rows;
    FUNCTION_MARKER(0x80060AA8, "RASHCDI.BIN");
    vector[2] = 16;
    vector[3] = 16;
    packet = panorama_stream.uv;
    vector[0] = panorama_stream.origin_x;
    for (column = 0; column < 12; ++column)
    {
        difference = vector[0] - panorama_stream.origin_x;
        vector[1] = panorama_stream.origin_y;
        difference = ((sint16)panorama_stream.control.column_end_y[((uint32)(difference / 64))]) - vector[1];
        rows = difference / 16;
        for (row = 0; (sint32)row < rows; ++row)
        {
            panorama_uv_build(packet, 2, vector, 0, 0);
            ++packet;
            vector[1] += vector[3];
            ++count;
        }
        vector[0] += vector[2];
    }
    panorama_stream.control.capacity_rows = (uint16)count;
    return;
}

void panorama_decode_complete(void)
{
    FUNCTION_MARKER(0x80013AE4, "SLUS_010.53");
    panorama_stream.control.decode_state = (uint32)2;
}

static void panorama_stream_reset(void)
{
    HEAP_BLOCK *buffer;
    uint32 x;
    uint32 y;
    FUNCTION_MARKER(0x800609B0, "RASHCDI.BIN");
    buffer = heap_alloc(12360, 1);
    panorama_stream.heap_reservation = buffer;
    XASSERT(buffer);

    panorama_stream.control = (PANORAMA_CONTROL){0};
    panorama_stream.tables = (PANORAMA_TABLES){0};
    panorama_stream.image = (PANORAMA_IMAGE_WORKSPACE){0};
    memset(panorama_stream.uv, 0, sizeof(panorama_stream.uv));
    y = ((uint16)panorama_stream.origin_y);
    panorama_stream.control.allocation_bytes = 12360;
    panorama_stream.control.active_cache_idx = (uint16)0xFFFF;
    panorama_stream.control.boundary_mode = (uint16)1;
    x = ((uint16)panorama_stream.origin_x);
    panorama_stream.control.read_y = (uint16)y;
    panorama_stream.control.write_y = (uint16)y;
    y += 256;
    panorama_stream.control.column_end_y[0] = (uint16)y;
    panorama_stream.control.column_end_y[1] = (uint16)y;
    panorama_stream.control.column_end_y[2] = (uint16)y;
    panorama_stream.control.column_end_y[3] = (uint16)y;
    panorama_stream.control.decode_state = (uint32)0;
    panorama_stream.control.selected_cache_idx = (uint16)0;
    panorama_stream.control.decoded_pair_idx = (uint16)0;
    panorama_stream.control.selected_resource_word = 0xFFFFFFFF;
    panorama_stream.control.resource_count = (uint16)0;
    panorama_stream.control.route_id = 0xFFFFFFFF;
    panorama_stream.control.route_position = 0xFFFFFFFF;
    panorama_stream.control.ring_row = (uint16)0;
    panorama_stream.control.read_x = (uint16)x;
    panorama_stream.control.write_x = (uint16)x;
    memset(panorama_stream.tables.cache, 0, sizeof(panorama_stream.tables.cache));
    panorama_stream.control.decode_mode = (uint16)2;
    DecDCTinSync(0);
    DecDCToutSync(0);
    xport_bios_enter_critical();
    DecDCToutCallback(panorama_decode_complete);
    host_exit_critical();
}

void panorama_stream_init(uint32 players)
{
    const RESOURCE_TEXTURE_PLACEMENT *layout;
    FUNCTION_MARKER(0x80060BE8, "RASHCDI.BIN");
    layout = resource_texture_layout(players);
    panorama_stream.origin_x = (layout[9].page_flags & 15) << 6;
    panorama_stream.origin_y = 16 * (layout[9].page_flags & 16) + layout[9].v;
    resource_vlc_init();
    resource_vlc_configure(NULL);
    DecDCTReset(0);
    panorama_stream_reset();
    {
        panorama_build_uv();
        return;
    }
}

void panorama_stream_close(void)
{
    FUNCTION_MARKER(0x800606FC, "RASHCDI.BIN");
    if (cur_session->player_count != 1)
        return;
    resource_vlc_close();
    {
        heap_release(panorama_stream.heap_reservation);
        return;
    }
}

static void panorama_mask_tile(PANORAMA_IMAGE_WORKSPACE *image, uint32 word_offset, const uint8 packed[8])
{
    FUNCTION_MARKER(0x800102A4, "SLUS_010.53");
    uint32 row_end = 2 * word_offset + 15, mask_idx, run_code, pixel_idx, clear_pixels, clear_words;
    for (mask_idx = 0; mask_idx < 16; ++mask_idx)
    {
        run_code = packed[mask_idx >> 1] >> (4 * (mask_idx + 1 & 1)) & 15;
        if (run_code)
        {
            pixel_idx = row_end - run_code;
            clear_pixels = run_code + 1;
            if (pixel_idx & 1)
            {
                image->pixels[pixel_idx] = 0;
                ++pixel_idx;
                --clear_pixels;
            }
            clear_words = clear_pixels >> 1;
            while (clear_words)
            {
                --clear_words;
                image->words[(pixel_idx >> 1) + clear_words] = 0;
            }
        }
        row_end += 16;
    }
}

uint32 panorama_cache_install(uint8 *buffer, uint32 buffer_bytes, const PANORAMA_ROUTE_RANGE input[4], uint32 resource_id)
{
    FUNCTION_MARKER(0x800136BC, "SLUS_010.53");
    uint32 i, j, last, marker;
    uint16 encoded_last;
    PANORAMA_CACHE_ENTRY *record;
    XASSERT(buffer && buffer_bytes >= 40u);

    memcpy(&marker, buffer + 12, sizeof(marker));
    if (marker != 0x50414E4F)
        return 2;
    if (((sint32)((uint32)((sint16)panorama_stream.control.resource_count))) >= 20)
        return 0;
    record = panorama_stream.tables.cache;
    for (i = 0; i < 20; ++i, ++record)
    {
        if (record->data)
        {
            const PANORAMA_ROUTE_RANGE *candidate = record->ranges;
            uint32 id = input->route_le;
            /* Each candidate triple compares to the same input triple in MIPS. */
            for (j = 0; j < 4; ++j, ++candidate)
            {
                if (candidate->route_le != id || candidate->start_le != input->start_le || candidate->length_le != input->length_le)
                    break;
            }
            if (j == 4)
                return 3;
        }
    }
    record = panorama_stream.tables.cache;
    for (i = 0; i < 20; ++i, ++record)
    {
        if (!record->data)
            break;
    }
    if (i == 20)
        return 0;
    memcpy(&encoded_last, buffer + 4, sizeof(encoded_last));
    last = encoded_last;
    memcpy(buffer + 24, &last, sizeof(last));
    memcpy(&last, buffer + 8, sizeof(last));
    memcpy(buffer + 28, &last, sizeof(last));
    panorama_stream.control.resource_count = (uint16)(panorama_stream.control.resource_count + 1);
    record->data = buffer;
    record->data_bytes = buffer_bytes;
    record->ranges = input;
    record->resource_id = resource_id;
    return 1;
}

uint32 panorama_cache_uninstall(const uint8 *entry)
{
    uint32 slot, marker;

    FUNCTION_MARKER(0x80013828, "SLUS_010.53");
    XASSERT(entry);

    memcpy(&marker, entry + 12, sizeof(marker));
    if (marker != 0x50414E4F)
        return 2;
    for (slot = 0; slot != 20; ++slot)
    {
        PANORAMA_CACHE_ENTRY *record = &panorama_stream.tables.cache[slot];

        if (record->data == entry)
        {
            if (slot == (uint32)((sint16)panorama_stream.control.selected_cache_idx) || slot == (uint32)((sint16)panorama_stream.control.active_cache_idx))
                return 2;
            record->data = NULL;
            record->data_bytes = 0;
            record->ranges = NULL;
            record->resource_id = 0;
            panorama_stream.control.resource_count = (uint16)(panorama_stream.control.resource_count - 1);
            return 1;
        }
    }
    return 2;
}

void panorama_update_view(uint32 player_index)
{
    uint32 offset = 110 * (((sint16)race_views[player_index]->yaw) - 443 & 0xfff) / 4096;

    FUNCTION_MARKER(0x800650D0, "RASHCDG.BIN");
    sky_state.mesh_view_column[0] = ((uint16)offset);
    sky_state.mesh_view_column[1] = ((uint16)(offset + 24));
    if (cur_session->player_count == 1)
    {
        panorama_update_stream();
        return;
    }
    return;
}

static uint32 panorama_select_cache(sint32 route, sint32 position)
{
    const SCENE_ROUTE_ENTRY *scene_route = resource_route_state.scene_table.selected[0];
    sint32 midpoint_delta;
    uint32 midpoint_sign_bit;

    sint32 selected = -1;
    sint32 index;

    FUNCTION_MARKER(0x800654B4, "RASHCDG.BIN");
    if (!(sint16)panorama_stream.control.resource_count)
        return UINT32_MAX;
    index = (sint16)panorama_stream.control.active_cache_idx;
    XASSERT(index == -1 || (index >= 0 && index < 20));

    if (scene_route && index != -1 && panorama_stream.tables.cache[(uint32)index].resource_id == scene_route->resource_id)
        return index;
    for (index = 0; scene_route && index != 20; ++index)
    {
        PANORAMA_CACHE_ENTRY *record = &panorama_stream.tables.cache[(uint32)index];

        if (record->resource_id == scene_route->resource_id)
        {
            selected = index;
            break;
        }
    }
    if (selected == -1)
    {
        uint32 closest = 0xffff;

        for (index = 0; index != 20; ++index)
        {
            PANORAMA_CACHE_ENTRY *record = &panorama_stream.tables.cache[(uint32)index];
            const PANORAMA_ROUTE_RANGE *segments;
            sint32 segment;

            if (!record->data)
                continue;
            segments = record->ranges;
            for (segment = 0; segment != 4; ++segment)
            {
                const PANORAMA_ROUTE_RANGE *entry = segments + (uint32)segment;

                if ((sint16)entry->route_le == route)
                {
                    sint32 midpoint = ((sint16)entry->start_le + (sint16)entry->length_le) / 2;
                    uint32 distance = (midpoint_delta = midpoint - (uint32)position, midpoint_sign_bit = (uint32)midpoint_delta >> 31, (midpoint_delta + midpoint_sign_bit ^ (0 - midpoint_sign_bit)));

                    if (distance < closest)
                    {
                        closest = distance;
                        selected = index;
                    }
                    break;
                }
            }
        }
    }
    if (selected != -1)
    {
        PANORAMA_CACHE_ENTRY *record = &panorama_stream.tables.cache[(uint32)selected];
        PANORAMA_CHUNK file = {record->data, record->data_bytes};
        uint32 offset = 12;

        for (index = 1; index < 60; ++index)
        {
            PANORAMA_CHUNK *chunk = &panorama_stream.tables.chunks[(uint32)(index - 1)];
            uint32 step;
            chunk->data = panorama_chunk_span(&file, offset, 8);
            chunk->bytes = file.bytes - offset;
            memcpy(&step, chunk->data + 4, sizeof(step));
            XASSERT(step <= chunk->bytes);

            offset += step;
        }
        memcpy(&panorama_stream.control.selected_resource_word, panorama_chunk_span(&panorama_stream.tables.chunks[0], 20, 4), sizeof(panorama_stream.control.selected_resource_word));
        return selected;
    }
    return ((sint16)panorama_stream.control.active_cache_idx);
}

static uint32 panorama_column_delta(sint32 loaded_start, sint32 loaded_end, sint32 view_start, sint32 view_end)
{
    sint32 unwrapped_loaded_end = loaded_end;
    sint32 unwrapped_view_start = view_start;
    sint32 unwrapped_view_end = view_end;
    sint32 distance;
    sint32 span;

    FUNCTION_MARKER(0x800656A8, "RASHCDG.BIN");
    loaded_start = (sint16)loaded_start;
    if ((sint16)loaded_end < loaded_start)
    {
        unwrapped_loaded_end = loaded_end + 110;
        if ((sint16)view_start < (sint16)loaded_end)
        {
            unwrapped_view_start = view_start + 110;
            unwrapped_view_end = view_end + 110;
        }
    }
    unwrapped_view_start = (sint16)unwrapped_view_start;
    if ((sint16)unwrapped_view_end < unwrapped_view_start)
        unwrapped_view_end += 110;
    distance = loaded_start - unwrapped_view_start;
    if (unwrapped_view_start >= loaded_start)
    {
        if ((sint16)unwrapped_loaded_end >= (sint16)unwrapped_view_end)
            return 0;
        span = (sint16)unwrapped_view_end - (sint16)unwrapped_loaded_end;
        if ((sint16)unwrapped_loaded_end >= unwrapped_view_start)
            distance = loaded_start - (sint16)unwrapped_loaded_end + 110;
        else
            distance = loaded_start - unwrapped_view_start + 110;
    }
    else
    {
        if ((sint16)unwrapped_view_end >= loaded_start)
            span = loaded_start - (sint16)unwrapped_loaded_end + 110;
        else
            span = (sint16)unwrapped_view_end - (sint16)unwrapped_loaded_end + 110;
    }
    return (uint32)(distance >= span ? span : -distance);
}

static void panorama_decode_next(void)
{
    FUNCTION_MARKER(0x800662BC, "RASHCDG.BIN");
    {
        panorama_decode_step();
        return;
    }
}

static void panorama_update_stream(void)
{
    RESOURCE_ROUTE_CONTEXT *control = resource_route_state.active;
    sint32 view_start;
    sint32 route;
    sint32 route_pos;
    sint32 cache_idx;

    FUNCTION_MARKER(0x80065174, "RASHCDG.BIN");
    if (panorama_stream.control.decode_state)
        return;
    view_start = 110 * ((uint32)((sint16)race_views[0]->yaw) - 443 & 0xfff) / 4096;
    panorama_stream.control.view_start = ((uint16)view_start);
    panorama_stream.control.view_end = (uint16)((uint16)(view_start + 24 >= 110 ? view_start - 86 : view_start + 24));
    route = control->route_id;
    route_pos = control->position << 6;
    cache_idx = (sint16)panorama_select_cache(route, route_pos);
    panorama_stream.control.selected_cache_idx = ((uint16)cache_idx);
    if (cache_idx == -1)
    {
        panorama_stream.control.active_cache_idx = (uint16)0xffff;
        return;
    }
    panorama_stream.control.route_id = route;
    panorama_stream.control.route_position = route_pos;
    if (cache_idx != (sint16)panorama_stream.control.active_cache_idx)
    {
        PANORAMA_CHUNK codes = panorama_stream.tables.chunks[1];
        uint32 code_offset = 8;
        uint32 masked_tile_count = 0;
        uint32 pixel_offset = 0;
        uint32 column;

        panorama_stream.control.active_cache_idx = ((uint16)cache_idx);
        for (column = 0; column != 110; ++column)
        {
            PANORAMA_CHUNK group = panorama_stream.tables.chunks[4 + column / 2];

            if (!(column & 1))
                pixel_offset = 0;
            panorama_stream.tables.pixel_offset[column] = ((uint16)pixel_offset);
            panorama_stream.tables.mask_offset[column] = ((uint16)masked_tile_count);
            if (group.data)
            {
                uint32 tile_count = 0;
                uint32 item;
                uint32 need_first_tile = 1;

                panorama_stream.tables.first_tile[column] = (uint8)0;
                for (item = 0; item != 8; ++item)
                {
                    uint32 tile_code = *panorama_chunk_span(&codes, code_offset + item / 4, 1) >> (6 - 2 * (item & 3)) & 3;

                    if (tile_code)
                    {
                        ++tile_count;
                        if (tile_code == 2)
                            ++masked_tile_count;
                        if (need_first_tile)
                        {
                            need_first_tile = 0;
                            panorama_stream.tables.first_tile[column] = ((uint8)item);
                        }
                    }
                }
                uint32 group_flag;
                memcpy(&group_flag, panorama_chunk_span(&group, 12, 4), sizeof(group_flag));
                if (group_flag || !tile_count)
                {
                    pixel_offset += tile_count << 9;
                    panorama_stream.tables.tile_count[column] = ((uint8)tile_count);
                }
            }
            code_offset += 2;
        }
        {
            sint32 pair_start = (sint16)panorama_stream.control.view_start;
            uint16 origin_x = ((uint16)panorama_stream.origin_x);
            uint16 origin_y = ((uint16)panorama_stream.origin_y);

            pair_start = pair_start / 2 * 2;
            panorama_stream.control.pending_columns = (uint16)26;
            panorama_stream.control.ring_counts = 1;
            panorama_stream.control.boundary_mode = (uint16)1;
            panorama_stream.control.direction = (uint16)1;
            panorama_stream.control.read_y = origin_y;
            panorama_stream.control.write_y = (uint16)(origin_y + 16);
            panorama_stream.control.decoded_pair_idx = (uint16)0xffff;
            panorama_stream.control.loaded_start = ((uint16)pair_start);
            panorama_stream.control.loaded_end = (uint16)((uint16)(pair_start - 1));
            panorama_stream.control.ring_bounds[0] = (uint16)1;
            panorama_stream.control.read_x = origin_x;
            panorama_stream.control.write_x = origin_x;
            panorama_stream.control.ring_bounds[1] = (uint16)0;
            panorama_stream.control.previous_view_start = panorama_stream.control.view_start;
            {
                panorama_decode_next();
                return;
            }
        }
    }
    if ((sint16)panorama_stream.control.view_start != (sint16)panorama_stream.control.previous_view_start)
    {
        sint32 delta = (sint16)panorama_column_delta((sint16)panorama_stream.control.loaded_start, (sint16)panorama_stream.control.loaded_end, (sint16)panorama_stream.control.view_start, (sint16)panorama_stream.control.view_end);

        panorama_stream.control.pending_columns = ((uint16)delta);
        if (delta)
        {
            if (delta >= 0)
                panorama_stream.control.direction = (uint16)1;
            else
            {
                panorama_stream.control.pending_columns = ((uint16)-delta);
                panorama_stream.control.direction = (uint16)0;
            }
            panorama_decode_next();
        }
        panorama_stream.control.previous_view_start = panorama_stream.control.view_start;
    }
    return;
}

static void panorama_decode_step(void)
{
    sint32 loaded_start = (sint16)panorama_stream.control.loaded_start;
    sint32 loaded_end = (sint16)panorama_stream.control.loaded_end;
    sint32 start_pair = loaded_start / 2;
    sint32 end_pair = loaded_end / 2;
    sint32 direction = (sint16)panorama_stream.control.direction;
    sint32 candidate;
    sint32 index;
    PANORAMA_CHUNK entry;
    const uint8 *payload;
    uint32 count_flag;
    sint32 skipped = 0;
    sint32 adjustment = 0;

    FUNCTION_MARKER(0x800662C4, "RASHCDG.BIN");
    if (!direction)
    {
        candidate = loaded_start - 1;
        if (candidate < 0)
            candidate = 109;
    }
    else if (direction == 1)
    {
        candidate = loaded_end + 1;
        if (candidate >= 110)
            candidate = 0;
    }
    else
    {
        panorama_stream.control.decode_state = (uint32)0;
        panorama_stream.control.pending_columns = (uint16)0;
        return;
    }
    index = candidate / 2;
    if (index == (sint16)panorama_stream.control.decoded_pair_idx)
    {
        panorama_upload_tiles();
        return;
    }
    entry = panorama_stream.tables.chunks[4 + ((uint32)index)];
    if (!entry.data)
    {
        panorama_stream.control.decode_state = (uint32)0;
        panorama_stream.control.pending_columns = (uint16)0;
        return;
    }
    payload = panorama_chunk_span(&entry, 8, 8);
    memcpy(&count_flag, payload + 4, sizeof(count_flag));
    if (!count_flag)
    {
        sint32 boundary_mode = (sint16)panorama_stream.control.boundary_mode;
        sint32 attempts = 1;

        for (;;)
        {
            if (attempts == 55)
            {
                panorama_stream.control.loaded_start = (uint16)0;
                panorama_stream.control.loaded_end = (uint16)109;
                panorama_stream.control.decode_state = (uint32)0;
                panorama_stream.control.pending_columns = (uint16)0;
                return;
            }
            if (direction == 1)
            {
                if (boundary_mode)
                {
                    sint32 old_end = (sint16)panorama_stream.control.loaded_end;

                    boundary_mode = 0;
                    panorama_stream.control.loaded_end = (uint16)((uint16)(2 * index - 1));
                    panorama_stream.control.loaded_start = (uint16)((uint16)(2 * index));
                    adjustment = old_end - (2 * index - 1);
                    ++index;
                }
                else if (index++ == start_pair)
                {
                    sint32 end_before_start = (sint16)panorama_stream.control.loaded_start - 1;

                    panorama_stream.control.decode_state = (uint32)0;
                    panorama_stream.control.pending_columns = (uint16)0;
                    panorama_stream.control.loaded_end = ((uint16)(end_before_start < 0 ? 109 : end_before_start));
                    return;
                }
                if (index >= 55)
                    index = 0;
            }
            else
            {
                sint32 next = index + 1;

                if (boundary_mode)
                {
                    sint32 old_start = (sint16)panorama_stream.control.loaded_start;

                    boundary_mode = 0;
                    panorama_stream.control.loaded_start = (uint16)((uint16)(2 * next));
                    panorama_stream.control.loaded_end = (uint16)((uint16)(2 * next - 1));
                    adjustment = 2 * next - old_start;
                    --index;
                }
                else if (index-- == end_pair)
                {
                    uint32 old_end = panorama_stream.control.loaded_end;
                    sint32 old_signed = (sint16)old_end;

                    panorama_stream.control.decode_state = (uint32)0;
                    panorama_stream.control.pending_columns = (uint16)0;
                    panorama_stream.control.loaded_start = ((uint16)(old_end + 1));
                    if (old_signed >= 110)
                        panorama_stream.control.loaded_end = (uint16)0;
                    return;
                }
                if (index < 0)
                    index = 54;
            }
            entry = panorama_stream.tables.chunks[4 + ((uint32)index)];
            if (!entry.data)
            {
                panorama_stream.control.decode_state = (uint32)0;
                panorama_stream.control.pending_columns = (uint16)0;
                return;
            }
            payload = panorama_chunk_span(&entry, 8, 8);
            ++attempts;
            memcpy(&count_flag, payload + 4, sizeof(count_flag));
            if (count_flag)
            {
                skipped = attempts - 1;
                break;
            }
        }
    }
    if (skipped)
    {
        sint32 amount = 2 * skipped;
        sint32 progress;

        if (direction == 1)
        {
            sint32 extended_end = (sint16)panorama_stream.control.loaded_end + amount;
            panorama_stream.control.loaded_end = (uint16)((uint16)(extended_end >= 111 ? extended_end - 110 : extended_end));
        }
        else
        {
            sint32 extended_start = (sint16)panorama_stream.control.loaded_start - amount;
            panorama_stream.control.loaded_start = (uint16)((uint16)(extended_start < 0 ? extended_start + 110 : extended_start));
        }
        progress = panorama_stream.control.pending_columns - amount + adjustment;
        panorama_stream.control.pending_columns = ((uint16)progress);
        if ((sint16)progress <= 0)
        {
            panorama_stream.control.pending_columns = (uint16)0;
            panorama_stream.control.decode_state = (uint32)0;
            return;
        }
    }
    {
        uint32 factor_words[2], product;
        memcpy(factor_words, payload, sizeof(factor_words));
        product = factor_words[0] * factor_words[1];

        if (product && product <= 4096)
        {
            uint16 encoded_words;
            uint32 workspace_word_count;
            memcpy(&encoded_words, panorama_chunk_span(&entry, 16, 2), sizeof(encoded_words));
            workspace_word_count = encoded_words;
            uint32 *destination;
            XASSERT(workspace_word_count <= 2175u);

            destination = panorama_stream.image.words + 2175 - workspace_word_count;

            (void)(uint32)DecDCTinSync(0);
            (void)(uint32)DecDCToutSync(0);
            panorama_stream.control.decode_state = (uint32)2;
            if (!resource_vlc_decode(panorama_chunk_span(&entry, 16, 0), entry.bytes - 16, (uint8 *)destination, (uint32)sizeof(panorama_stream.image) - 4 * (2175 - workspace_word_count)))
            {
                panorama_stream.control.decoded_pair_idx = ((uint16)index);
                panorama_stream.control.decode_state = (uint32)1;
                DecDCTin(destination, (sint16)panorama_stream.control.decode_mode);
                DecDCTout(panorama_stream.image.words, product / 2);
                return;
            }
        }
    }
    panorama_stream.control.decode_state = (uint32)0;
    panorama_stream.control.pending_columns = (uint16)0;
    return;
}

void panorama_draw(void)
{
    FUNCTION_MARKER(0x800644F4, "RASHCDG.BIN");
    {
        panorama_draw_strips();
        return;
    }
}

static void project_rows(uint32 output[PANORAMA_PROJECTION_ROWS], sint32 angle_index, sint32 first_row, sint32 last_row)
{
    SVECTOR vertex;

    XASSERT(!(first_row <= last_row && (first_row < 0 || last_row >= PANORAMA_PROJECTION_ROWS)));

    vertex.vx = ((uint16)rsin(angle_index & 0xfff));
    vertex.vz = ((uint16)rcos(angle_index & 0xfff));
    vertex.pad = 0;
    while (first_row <= last_row)
    {
        sint32 screen;
        sint32 flags;

        vertex.vy = (sint16)(279 * first_row - 2232);
        gte_project(&vertex, &screen, &flags);
        output[first_row] = screen;
        ++first_row;
    }
}

static void panorama_draw_strips(void)
{
    uint8 *packet;
    uint32 projected_rows[2][PANORAMA_PROJECTION_ROWS];
    uint32 *prev_rows = projected_rows[0];
    uint32 *cur_rows = projected_rows[1];
    sint32 current_column;
    sint32 texture_row;
    sint32 low;
    sint32 high;
    sint32 strip;
    sint32 strip_limit;
    const uint8 *texture;
    uint32 ot_head;
    PANORAMA_UV_DESCRIPTOR *descriptor;
    unsigned iteration;

    FUNCTION_MARKER(0x800644FC, "RASHCDG.BIN");
    if ((sint16)panorama_stream.control.active_cache_idx == -1)
        return;
    if (panorama_stream.control.decode_state)
    {
        unsigned timeout = 0;
        do
        {
            ++timeout;
            if (panorama_stream.control.decode_state == 2)
            {
                panorama_upload_tiles();
                timeout = 1;
            }
            if (timeout >= 10000)
            {
                panorama_stream.control.decode_state = (uint32)0;
                panorama_stream.control.pending_columns = (uint16)0;
                DecDCTReset(1);
                return;
            }
        } while (panorama_stream.control.decode_state);
    }
    packet = cur_render_context->packet_cursor;
    current_column = (sint16)panorama_stream.control.loaded_start;
    texture_row = (sint16)panorama_stream.control.ring_row;
    while (current_column != (sint16)panorama_stream.control.view_start)
    {
        texture_row += panorama_stream.tables.tile_count[current_column];
        ++current_column;
        if (current_column >= 110)
            current_column = 0;
    }
    if (texture_row >= (sint16)panorama_stream.control.active_rows)
        texture_row -= (sint16)panorama_stream.control.active_rows;
    if (texture_row > (sint16)panorama_stream.control.ring_bounds[1] && texture_row < (sint16)panorama_stream.control.ring_bounds[0])
        texture_row = (sint16)panorama_stream.control.ring_bounds[0];
    descriptor = panorama_stream.uv + (uint32)texture_row;
    texture = panorama_chunk_span(&panorama_stream.tables.chunks[2], 8, 110);
    current_column = (sint16)panorama_stream.control.view_start;
    low = texture[(uint32)current_column] + panorama_stream.tables.first_tile[current_column];
    high = low + panorama_stream.tables.tile_count[current_column];
    project_rows(prev_rows, (2383 * current_column) >> 6, low, high);
    current_column = current_column == 109 ? 0 : current_column + 1;
    strip = texture_row + 1;
    strip_limit = (sint16)panorama_stream.control.ring_bounds[1] < texture_row ? (sint16)panorama_stream.control.capacity_rows : (sint16)panorama_stream.control.ring_bounds[1] + 1;
    ot_head = *render_context.race_ordering.viewport_ot;
    for (iteration = 0; iteration != 25; ++iteration)
    {
        sint32 next_low = texture[(uint32)current_column] + panorama_stream.tables.first_tile[current_column];
        sint32 next_high = next_low + panorama_stream.tables.tile_count[current_column];
        sint32 overlap_low = low < next_low ? low : next_low;
        sint32 count = high - low;
        sint32 index;

        project_rows(cur_rows, (2383 * current_column) >> 6, overlap_low, (high > next_high ? high : next_high));
        if (count > 0)
        {
            if ((sint64)(packet - cur_render_context->packet_storage) + 40 * (uint32)count >= packet_queue.limit_offset)
                packet = packet_queue_reserve(packet, 40 * (uint32)count);
            for (index = 0; index != count; ++index)
            {
                uint32 prev_uv = descriptor->words[0];
                uint32 cur_uv = descriptor->words[1];
                uint32 bottom_uv_pair = descriptor->words[2];
                ++descriptor;
                uint32 row = low + index;

                XASSERT(cur_render_context->packet_storage && sizeof(POLY_FT4) <= cur_render_context->packet_bytes && (uintptr)packet >= (uintptr)cur_render_context->packet_storage && (uintptr)packet - (uintptr)cur_render_context->packet_storage <= cur_render_context->packet_bytes - (sizeof(POLY_FT4)));

                POLY_FT4 *poly = (POLY_FT4 *)packet;
                poly->tag = ot_head | 0x09000000;
                ot_head = gpu_packet_link((uintptr)packet);
                poly->rgbc.rgbc = sun_state.texture_color | 0x2c000000;
                poly->p[0].xy.xy = prev_rows[row];
                poly->p[0].uv_attr = prev_uv;
                poly->p[1].xy.xy = cur_rows[row];
                poly->p[1].uv_attr = cur_uv;
                poly->p[2].xy.xy = prev_rows[row + 1];
                poly->p[2].uv_attr = bottom_uv_pair >> 16;
                poly->p[3].xy.xy = cur_rows[row + 1];
                poly->p[3].uv_attr = bottom_uv_pair;
                packet += 40;
                if (strip >= strip_limit)
                {
                    if (strip == (sint16)panorama_stream.control.ring_bounds[1] + 1)
                    {
                        strip = (sint16)panorama_stream.control.ring_bounds[0];
                        descriptor = panorama_stream.uv + (uint32)strip;
                        strip_limit = (sint16)panorama_stream.control.capacity_rows;
                    }
                    else if (strip >= (sint16)panorama_stream.control.capacity_rows)
                    {
                        strip = 0;
                        descriptor = panorama_stream.uv;
                        strip_limit = (sint16)panorama_stream.control.ring_bounds[1] + 1;
                    }
                }
                ++strip;
            }
        }
        {
            uint32 *swap_rows = prev_rows;
            prev_rows = cur_rows;
            cur_rows = swap_rows;
        }
        low = next_low;
        high = next_high;
        current_column = current_column == 109 ? 0 : current_column + 1;
    }
    *render_context.race_ordering.viewport_ot = ot_head;
    cur_render_context->packet_cursor = packet;
    return;
}
