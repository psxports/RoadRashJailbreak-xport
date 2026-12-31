#include "hd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#include "scene_resources.h"
#include "environment.h"
#include "effects.h"
#include "render.h"
#include "camera.h"
#include "model.h"
#include "session.h"
#include "resource_io.h"
#include "common.h"
#include "psx.h"
#include "track_map.h"
#include "arena_actors.h"
#include "xport.h"
#include "rider.h"
#include "actors.h"
#include "rider_body.h"
#include "race.h"
#include "race_audio.h"
#include "traffic.h"
#include "resource_stream.h"
#include "road_route.h"
#include "geometry.h"
#include "animation.h"
#include "collision.h"
#include "ambient_actors.h"
#include "passing_actors.h"
#include "scene_render.h"

typedef struct GAMEBIN_FILE_HEADER
{
    uint16 format, count;
    uint32 retained_word;
} GAMEBIN_FILE_HEADER;

typedef struct GAMEBIN_SECTION_TABLE_HEADER
{
    uint16 format, count;
    uint32 bytes, retained_word;
} GAMEBIN_SECTION_TABLE_HEADER;

typedef struct GAMEBIN_PAYLOAD_HEADER
{
    uint16 kind, bytes;
} GAMEBIN_PAYLOAD_HEADER;

typedef char gamebin_file_header_size[sizeof(GAMEBIN_FILE_HEADER) == 8 ? 1 : -1];
typedef char gamebin_section_table_header_size[sizeof(GAMEBIN_SECTION_TABLE_HEADER) == 12 ? 1 : -1];
typedef char gamebin_payload_header_size[sizeof(GAMEBIN_PAYLOAD_HEADER) == 4 ? 1 : -1];

typedef struct SKY_PALETTE
{
    SKY_COLOR vertical[2], horizon[2];
} SKY_PALETTE;

typedef struct SUN_DEFINITION
{
    uint32 light_rgb[3], ambient_scale, flare_color, flare_command, flags, yaw, pitch;
} SUN_DEFINITION;

typedef struct SCENE_COLOR_TABLE
{
    uint32 colors[256], template_words[32], texture_color;
} SCENE_COLOR_TABLE;

typedef char sky_palette_wire_size[sizeof(SKY_PALETTE) == 16 ? 1 : -1];
typedef char sun_definition_wire_size[sizeof(SUN_DEFINITION) == 36 ? 1 : -1];
typedef char scene_color_table_wire_size[sizeof(SCENE_COLOR_TABLE) == 1156 ? 1 : -1];

static void load_sky_palette(const SKY_PALETTE *palette)
{
    FUNCTION_MARKER(0x80062384, "RASHCDI.BIN");
    sky_state.vertical_color[0].component[0] = palette->vertical[0].component[0];
    sky_state.vertical_color[0].component[1] = palette->vertical[0].component[1];
    sky_state.vertical_color[0].component[2] = palette->vertical[0].component[2];
    sky_state.vertical_color[1].component[0] = palette->vertical[1].component[0];
    sky_state.vertical_color[1].component[1] = palette->vertical[1].component[1];
    sky_state.vertical_color[1].component[2] = palette->vertical[1].component[2];
    sky_state.horizon_color[0].component[0] = palette->horizon[0].component[0];
    sky_state.horizon_color[0].component[1] = palette->horizon[0].component[1];
    sky_state.horizon_color[0].component[2] = palette->horizon[0].component[2];
    sky_state.horizon_color[1].component[0] = palette->horizon[1].component[0];
    sky_state.horizon_color[1].component[1] = palette->horizon[1].component[1];
    sky_state.horizon_color[1].component[2] = palette->horizon[1].component[2];
    sky_init();
}

static uint32 load_colors(const SCENE_COLOR_TABLE *color_table, uint16 texture_index)
{
    uint32 texture_offset;
    uint32 shadow_green_bits;

    FUNCTION_MARKER(0x80062430, "RASHCDI.BIN");
    sun_state.texture_color = color_table->texture_color;
    texture_offset = texture_index - 256 & 65535;
    sun_state.texture_idx = (uint16)texture_offset;
    sun_state.texture_inverse = 256 - texture_offset;
    hd_scene_invalidate_all();
    memcpy(scene_render.colors, color_table->colors, 1024);
    memcpy(scene_render.template_words, color_table->template_words, 128);
    shadow_green_bits = ((255 - (scene_render.colors[0] >> 8 & 255)) / 6) << 8;
    sun_state.shadow_color = ((255 - (scene_render.colors[0] >> 16 & 255)) / 6) << 16 | shadow_green_bits | (255 - (scene_render.colors[0] >> 0 & 255)) / 6;
    return shadow_green_bits;
}

static uint32 load_sun(const SUN_DEFINITION *definition)
{
    uint32 yaw;
    uint32 pitch;
    uint32 quarter;
    VEC3 scaled_direction;

    FUNCTION_MARKER(0x8006250C, "RASHCDI.BIN");
    yaw = 11 * definition->yaw;
    pitch = definition->pitch;
    sun_state.direction[0] = (uint16)(0 - (uint16)rsin(yaw & 4095));
    pitch *= 11;
    sun_state.direction[2] = (uint16)(0 - (uint16)rcos(yaw & 4095));
    quarter = (sint32)pitch < 0 ? pitch + 3 : pitch;
    sun_state.direction[1] = ((uint16)rsin((quarter & 16380) >> 2));
    vector3_scale_short(0xFF9C0000, sun_state.direction, scaled_direction.values);
    sun_state.project_pos[0] = (uint16)(scaled_direction.x >> 10);
    sun_state.project_pos[1] = (uint16)(scaled_direction.y >> 10);
    sun_state.project_pos[2] = (uint16)(scaled_direction.z >> 10);
    uint32 pitch_sine = (uint16)rsin(pitch & 4095);
    sky_state.yaw = yaw;
    sun_state.direction[1] = (uint16)pitch_sine;
    sky_state.pitch = (sint32)quarter >> 2;
    sun_state.flags = definition->flags;
    sun_state.light_rgb[0] = definition->light_rgb[0];
    sun_state.light_rgb[1] = definition->light_rgb[1];
    sun_state.light_rgb[2] = definition->light_rgb[2];
    uint32 ambient_scale = definition->ambient_scale;
    sun_state.ambient_scale = ambient_scale;
    uint32 diffuse_r = (uint32)fixed_mul(65536 - ambient_scale, definition->light_rgb[0]);
    sun_state.diffuse_rgb[0] = diffuse_r;
    uint32 diffuse_g = (uint32)fixed_mul(65536 - sun_state.ambient_scale, definition->light_rgb[1]);
    sun_state.diffuse_rgb[1] = diffuse_g;
    uint32 diffuse_b = (uint32)fixed_mul(65536 - sun_state.ambient_scale, definition->light_rgb[2]);
    sun_state.diffuse_rgb[2] = diffuse_b;
    sun_state.flare_color = definition->flare_color;
    sun_state.flare_command = definition->flare_command;
    uint32 packed_color = (definition->light_rgb[2] >> 16 & 255) << 16 | (definition->light_rgb[1] >> 16 & 255) << 8 | definition->light_rgb[0] >> 16 & 255;
    sun_state.color = packed_color;
    return packed_color;
}

static uint32 load_race_materials(uint8 *material_chunks, sint32 chunk_bytes)
{
    uint32 mode_mask;

    FUNCTION_MARKER(0x8006270C, "RASHCDI.BIN");
    mode_mask = cur_session->race_mode & 24;
    if (!mode_mask)
        return model_material_load_chunks(material_chunks, chunk_bytes);
    return mode_mask;
}

static uint32 load_bonus_materials(uint8 *material_chunks, sint32 chunk_bytes)
{
    FUNCTION_MARKER(0x80062750, "RASHCDI.BIN");
    if ((((uint32)cur_session->race_mode) & 24) != 8 || cur_session->race_mode == 44)
        return model_material_load_chunks(material_chunks, chunk_bytes);
    return 44;
}

static void load_section(uint8 *section_data, uint32 available_bytes)
{
    FUNCTION_MARKER(0x80061C24, "RASHCDI.BIN");
    XASSERT(section_data && available_bytes >= 4u && !((uintptr)section_data & 1u));

    const GAMEBIN_PAYLOAD_HEADER *header = (const GAMEBIN_PAYLOAD_HEADER *)section_data;
    uint32 kind = header->kind;
    uint32 section_bytes = header->bytes;
    uint32 payload_bytes = available_bytes - 4;
    uint32 required = kind == 1 ? 16 : kind == 2 ? 36 : kind == 7 ? 1158 : kind == 10 && section_bytes == 1532 ? 1528 : 0;
    if (required)
    {
        XASSERT(payload_bytes >= required && section_bytes >= required + 4u);
    }
    int camera_payload = kind == 6 && available_bytes >= 4u + CAMERA_SCENE_PAYLOAD_BYTES && section_bytes == 4u + CAMERA_SCENE_PAYLOAD_BYTES;
    if ((kind == 8 && !(cur_session->race_mode & 24) || kind == 9 && (((uint32)cur_session->race_mode & 24) != 8 || (uint32)cur_session->race_mode == 44)) && section_bytes > 4)
    {
        XASSERT(section_bytes <= available_bytes);
    }
    uint8 *payload = section_data + 4;
    if (required)
    {
        XASSERT(payload && (kind == 1 || !((uintptr)payload & 3u)));
    }
    switch (kind)
    {
        case 1:
            load_sky_palette((const SKY_PALETTE *)payload);
            break;
        case 2:
            load_sun((const SUN_DEFINITION *)payload);
            break;
        case 3:
            sky_mesh_load(payload, payload_bytes, cur_session->player_count);
            break;
        case 4:
            road_textures_load(payload, payload_bytes);
            break;
        case 5:
            effect_textures_load(payload, payload_bytes);
            break;
        case 6:
            if (camera_payload)
                camera_scene_load(payload, CAMERA_SCENE_PAYLOAD_BYTES);
            break;
        case 7:
        {
            uint16 texture_index;
            memcpy(&texture_index, payload + 1156, sizeof(texture_index));
            load_colors((const SCENE_COLOR_TABLE *)payload, texture_index);
            break;
        }
        case 8:
            load_race_materials(payload, section_bytes - 4);
            break;
        case 9:
            load_bonus_materials(payload, section_bytes - 4);
            break;
        case 10:
            horizon_load(section_bytes == 1532 ? (const HORIZON_DEFINITION *)payload : NULL);
            break;
    }
}

uint32 gamebin_load(void)
{
    char path[128];
    GAMEBIN_FILE_HEADER file_header;
    GAMEBIN_SECTION_TABLE_HEADER section_header;
    uint32 *offset_table;
    uint8 *blob_data;
    uint32 handle;
    HEAP_BLOCK *table_reservation;
    uint32 table_bytes;
    uint32 offset;
    HEAP_BLOCK *blob_reservation;
    uint32 blob_bytes;
    uint32 count;
    uint32 index;
    uint32 release_status;
    sint32 path_length;

    FUNCTION_MARKER(0x800619A0, "RASHCDI.BIN");
    sky_mesh_disable();
    path_length = snprintf(path, sizeof(path), "data\\gamebin%d.dat", ((sint32)course_asset_players(cur_session)));
    XASSERT(path_length >= 0 && (uint32)path_length < sizeof(path));
    handle = data_file_open_device(path, data_file_service.default_device);
    if ((sint32)handle < 0)
        return handle;
    if (data_file_read_bytes(handle, &file_header, 8) != 8 || file_header.format != 259)
        goto close_file;
    count = file_header.count;
    if ((sint32)count < ((sint32)cur_session->course_id))
        goto close_file;
    table_bytes = count << 2;
    table_reservation = heap_alloc(table_bytes, 1);
    if (!table_reservation)
        goto close_file;
    offset_table = malloc(table_bytes);
    XASSERT(offset_table && !((uintptr)offset_table & 3u));

    if (data_file_read_bytes(handle, offset_table, table_bytes) != table_bytes)
        goto close_table;
    if ((sint32)cur_session->course_id < 1 || (uint32)(sint32)cur_session->course_id > count)
        goto close_table;
    offset = offset_table[(uint32)(sint32)cur_session->course_id - 1];
    if (offset == 0x7FFFFFFF)
        goto close_table;
    data_file_seek_handle(handle, offset, 1);
    if (data_file_read_bytes(handle, &section_header, 12) != 12)
        goto close_table;
    heap_release(table_reservation);
    free(offset_table);
    if (section_header.format != 259)
        goto close_file;
    table_bytes = (uint32)section_header.count << 2;
    table_reservation = heap_alloc(table_bytes, 1);
    if (!table_reservation)
        goto close_file;
    offset_table = malloc(table_bytes);
    XASSERT(offset_table && !((uintptr)offset_table & 3u));

    if (data_file_read_bytes(handle, offset_table, table_bytes) != table_bytes)
        goto close_table;
    blob_bytes = section_header.bytes;
    if (blob_bytes < table_bytes + 12)
        goto close_table;
    blob_bytes -= table_bytes + 12;
    blob_reservation = heap_alloc(blob_bytes, 1);
    if (!blob_reservation)
    {
        heap_release(table_reservation);
        free(offset_table);
        goto close_file;
    }
    blob_data = malloc(blob_bytes);
    XASSERT(blob_data);

    if (data_file_read_bytes(handle, blob_data, blob_bytes) != blob_bytes)
    {
        heap_release(blob_reservation);
        free(blob_data);
        goto close_table;
    }
    data_file_close_handle(handle);
    for (index = 0; index < section_header.count; ++index)
    {
        offset = offset_table[index];
        if (offset <= blob_bytes && blob_bytes - offset >= 4)
            load_section(blob_data + offset, blob_bytes - offset);
    }
    heap_release(blob_reservation);
    free(blob_data);
    release_status = heap_release(table_reservation);
    free(offset_table);
    return release_status;

close_table:
    data_file_close_handle(handle);
    release_status = heap_release(table_reservation);
    free(offset_table);
    return release_status;
close_file:
    return data_file_close_handle(handle);
}

static uint32 road_is_listed(uint32 road_id, const uint32 *road_ids, sint32 road_count);
static const ROAD_SEGMENT *find_route_segment(uint32 identity, uint32 road_id);
static uint32 route_ranges_intersect_road(sint32 road_id, const RESOURCE_STREAM_ROUTE_RANGE *candidates);
static uint32 collect_route_roads(const RESOURCE_STREAM_ROUTE_RANGE *candidates, uint32 *output, sint32 limit);
static uint32 resolve_route(SCENE_PLACEMENT *record, const uint32 *road_ids, sint32 count);
static uint32 collect_player_roads(uint32 output[SCENE_PLAYER_ROAD_CAPACITY], const RIDER_ACTOR *rider);
static uint32 placement_is_near_player(SCENE_PLACEMENT *record, const uint32 *candidates, sint32 count, uint32 player);
static uint32 spawn_visible_resources(void);
static uint32 spawn_placement(SCENE_PLACEMENT *record, uint32 record_bytes, uint32 identity, uint32 player);
static uint32 spawn_resource_objects(uint32 road_id, SCENE_OBJECT_TABLES table, const RESOURCE_STREAM_ROUTE_RANGE *candidates, uint32 allow_special, uint32 player);

static uint32 road_is_listed(uint32 road_id, const uint32 *road_ids, sint32 road_count)
{
    sint32 road_idx;

    FUNCTION_MARKER(0x8009FC4C, "RASHCDG.BIN");
    for (road_idx = 0; road_idx < road_count; ++road_idx)
    {
        if (road_ids[road_idx] == road_id)
            return 1;
    }
    return 0;
}

static const ROAD_SEGMENT *find_route_segment(uint32 route_key, uint32 road_id)
{
    const TRACK_MAP_BLOCK *map_block;
    const ROAD_BLOCK *road_block;
    sint32 segment_count;
    sint32 segment_idx;

    FUNCTION_MARKER(0x8003C494, "SLUS_010.53");
    map_block = track_map_find_btt(road_id);
    if (!map_block || !map_block->slot)
        return NULL;
    road_block = &map_block->slot->road;
    XASSERT(road_block->file);

    segment_count = road_block->file->segment_count;
    for (segment_idx = 0; segment_idx < segment_count; ++segment_idx)
    {
        const ROAD_SEGMENT *segment = road_block_segment(road_block, segment_idx);
        if (segment->parameter == route_key)
            return segment;
    }
    return NULL;
}

static uint32 route_ranges_intersect_road(sint32 road_id, const RESOURCE_STREAM_ROUTE_RANGE *candidates)
{
    const TRACK_MAP_BLOCK *map_block;
    const ROAD_BLOCK *road_block;
    sint32 segment_count;
    sint32 segment_idx;

    FUNCTION_MARKER(0x8009F11C, "RASHCDG.BIN");
    if (road_id < 0 || !candidates)
        return 0;
    map_block = track_map_find_btt(road_id);
    if (!map_block || !(road_block = map_block->slot ? &map_block->slot->road : NULL))
        return 0;
    XASSERT(road_block->file);

    segment_count = road_block->file->segment_count;
    if (segment_count <= 0 || !road_block->segments)
        return 0;
    for (segment_idx = 0; segment_idx < segment_count; ++segment_idx)
    {
        const RESOURCE_STREAM_ROUTE_RANGE *candidate = candidates;
        sint32 candidate_idx;

        for (candidate_idx = 0; candidate_idx < 4; ++candidate_idx, ++candidate)
        {
            sint32 candidate_route_id = candidate->route_id_le;
            const ROAD_GROUP *bounds;
            const ROAD_SEGMENT *segment;

            if (candidate_route_id < 0)
                break;
            segment = road_block_segment(road_block, segment_idx);
            if (segment->road_id != (uint32)candidate_route_id)
                continue;
            bounds = road_block->file->kind == 1 ? road_block_find_group(road_block, segment->road_id) : road_block->groups;
            if (bounds == road_block->groups && bounds)
                bounds = road_block_group(road_block, 0);
            if (bounds && ((sint32)candidate->last_le) >= ((sint32)bounds->first_progress) >> 10 && ((sint32)bounds->last_progress) >> 10 >= ((sint32)candidate->first_le))
                return 1;
        }
    }
    return 0;
}

static uint32 collect_route_roads(const RESOURCE_STREAM_ROUTE_RANGE *candidates, uint32 *output, sint32 limit)
{
    uint32 roads[TRACK_MAP_CACHE_COUNT];
    sint32 road_count;
    sint32 road_index;
    sint32 count = 0;

    FUNCTION_MARKER(0x8009EF8C, "RASHCDG.BIN");
    if (!candidates || !output)
        return 0;
    road_count = track_map_cache_list(roads, 6);
    for (road_index = 0; road_index < road_count; ++road_index)
    {
        uint32 road_id = roads[road_index];

        if ((uint8)route_ranges_intersect_road(road_id, candidates) && count < limit)
        {
            output[count] = road_id;
            ++count;
        }
    }
    return count;
}

static uint32 resolve_route(SCENE_PLACEMENT *placement, const uint32 *road_ids, sint32 candidate_road_count)
{
    sint32 candidate_idx;

    FUNCTION_MARKER(0x8009F288, "RASHCDG.BIN");
    for (candidate_idx = 0; candidate_idx < candidate_road_count; ++candidate_idx)
    {
        const ROAD_SEGMENT *route_segment = find_route_segment(placement->route_key_le, road_ids[candidate_idx]);

        if (route_segment)
        {
            uint32 lateral = placement->lateral_le;
            sint32 progress;

            if (route_segment->parameters[1])
            {
                lateral = 0 - lateral;
                progress = ((route_segment->parameters[0] + route_segment->parameters[2]) << 10) - placement->progress_le;
            }
            else
                progress = (route_segment->parameters[0] << 10) + placement->progress_le;
            if (progress >= 0 && (sint32)((route_segment->parameters[0] + route_segment->parameters[2]) << 10) >= progress)
            {
                uint32 resolved_road = (uint16)route_segment->road_id;
                placement->progress_le = progress;
                placement->lateral_le = lateral;
                placement->route_key_le = resolved_road;
                return 1;
            }
            {
                const RESOURCE_GRAPH_ROAD *road = resource_graph_find_road(route_segment->road_id);

                if (road)
                {
                    placement->route_key_le = ((uint16)road->junctions[progress < 0 ? 0 : 1]) | 0x10000;
                    placement->progress_le = 0;
                    placement->lateral_le = 0;
                }
            }
        }
    }
    return 0;
}

static uint32 collect_player_roads(uint32 output[SCENE_PLAYER_ROAD_CAPACITY], const RIDER_ACTOR *rider)
{
    const RIDER_BODY_STATE *body = rider->motion.body;
    const ACTOR_SPATIAL *spatial = &rider->motion.spatial;
    const ACTOR_DESCRIPTOR *descriptor = &rider->motion.descriptor;
    sint32 count = 0;
    sint32 distance;
    sint32 threshold;
    sint32 index;

    FUNCTION_MARKER(0x8009FAD8, "RASHCDG.BIN");
    if (body->mode >= 3)
    {
        spatial = &body->spatial;
        descriptor = &body->descriptor;
    }
    if (descriptor->state.scene_id != 0xFFFFFFFF)
    {
        output[0] = descriptor->state.scene_id;
        count = 1;
    }
    if ((uint16)(spatial->road_position.route_key >> 16))
        return count;

    {
        uint32 nearest_id;
        distance = road_distance_to_junction(&spatial->road_position, &nearest_id, 1);
    }
    threshold = 0x960000;
    for (index = 0; index < 2; ++index, threshold += 0x640000)
    {
        ROAD_POSITION candidate;
        uint32 road;
        sint32 position;

        if (distance < threshold)
            continue;
        candidate.route_key = spatial->road_position.route_key;
        candidate.direction = spatial->road_position.direction;
        position = spatial->road_position.progress;
        if (spatial->road_position.direction > 0)
            position += threshold;
        else
            position -= threshold;
        candidate.progress = position;
        road = road_select_cache_block(&candidate, 0);
        if (!road_is_listed(road, output, count))
        {
            output[count] = road;
            ++count;
        }
    }
    return count;
}

static uint32 placement_is_near_player(SCENE_PLACEMENT *placement, const uint32 *candidate_roads, sint32 candidate_road_count, uint32 player_idx)
{
    ROAD_POSITION placement_position;
    const ROAD_BLOCK *road_block;

    FUNCTION_MARKER(0x8009C4FC, "RASHCDG.BIN");
    if ((sint16)placement->map_block_le >= 0)
    {
        const TRACK_MAP_BLOCK *map_block = track_map_find_btt(((sint16)placement->map_block_le));

        if (!map_block)
            return 0;
        road_block = (map_block->slot ? &map_block->slot->road : NULL);
    }
    else
    {
        if (placement->route_key_le & 0xFFFE0000 && !resolve_route(placement, candidate_roads, candidate_road_count))
            return 0;
        placement_position.route_key = placement->route_key_le;
        placement_position.direction = ((sint16)placement->direction_le);
        placement_position.progress = placement->progress_le;
        road_block = road_select_actor_block(NULL, NULL, &placement_position);
    }
    if (!road_block)
        return 0;
    if ((sint16)placement->map_block_le < 0)
    {
        XASSERT(road_block->file);

        placement->map_block_le = (uint16)road_block->file->road_id;
    }
    return point_is_near_player(placement->kind_le, placement->position_le, player_idx, 0, 0);
}

uint32 scene_resources_update_spawns(void)
{
    FUNCTION_MARKER(0x8009C308, "RASHCDG.BIN");
    return spawn_visible_resources();
}

static uint32 spawn_visible_resources(void)
{
    uint32 roads[SCENE_PLAYER_ROAD_CAPACITY];
    sint32 player_count = cur_session->player_count;
    sint32 player_idx;

    FUNCTION_MARKER(0x8009C310, "RASHCDG.BIN");
    for (player_idx = 0; player_idx < player_count; ++player_idx)
    {
        XASSERT(player_idx < CAMERA_COUNT);

        RIDER_ACTOR *rider = rider_actor_roots.players[player_idx];
        XASSERT(rider);

        sint32 road_count = collect_player_roads(roads, rider);
        rider = rider_actor_roots.players[player_idx];
        XASSERT(rider);

        uint32 allow_special = rider_has_road_link(rider);
        sint32 road_idx;

        for (road_idx = 0; road_idx < road_count; ++road_idx)
        {
            uint32 road_id = roads[road_idx];
            SCENE_RESOURCE *resource = scene_resource_find_loaded(road_id, player_idx);

            if (resource && resource->loaded_id == road_id)
                spawn_resource_objects(road_id, resource->objects, resource->route_ranges, allow_special, player_idx);
        }
        player_count = cur_session->player_count;
    }
    return 0;
}

static uint32 spawn_placement(SCENE_PLACEMENT *placement, uint32 placement_bytes, uint32 resource_id, uint32 player_idx)
{
    uint32 spawn_marker = 0;

    FUNCTION_MARKER(0x8009C654, "RASHCDG.BIN");
    if ((sint16)placement->marker_le > 0)
        return 0;
    switch ((uint32)placement->kind_le)
    {
        case 0:
            if (((sint32)police_riders.total_count) <= 0 && ((sint32)((random_next() % 11) << 16)) < ((sint32)placement->spawn_threshold_le))
            {
                RIDER_ACTOR *rider = police_find_inactive_rider();
                if (rider && !(placement->route_key_le >> 16))
                {
                    RIDER_BODY_STATE *body = rider->motion.body;
                    rider->motion.spatial.road_position.route_key = placement->route_key_le;
                    rider->motion.spatial.road_position.progress = placement->progress_le;
                    rider->motion.spatial.road_position.direction = (sint16)placement->direction_le;
                    rider->motion.spatial.route.state.lateral = placement->lateral_le;
                    rider_reset_motion(rider);
                    rider->motion.spatial.participation_flags.word = rider->motion.spatial.participation_flags.word & 0xFFFF0000 | 1;
                    rider->speed.target_speed = 0;
                    rider_body_require(body);
                    body->mode = 1;
                    rider_apply_participation(rider, 0);
                    spawn_marker = 1;
                }
            }
            break;

        case 2:
            if (actor_pool_can_spawn(2))
            {
                XASSERT(player_idx < CAMERA_COUNT);

                const RIDER_ACTOR *player_rider = rider_actor_roots.players[player_idx];
                XASSERT(player_rider != NULL);
                XASSERT(player_rider);

                sint32 difference = player_rider->motion.spatial.road_position.progress - placement->progress_le;
                sint32 sign = difference >> 31;

                difference = difference + (uint32)sign ^ sign;
                if (placement->route_key_le != player_rider->motion.spatial.road_position.route_key || !cur_session->race_ticks || difference > 0)
                {
                    int valid = placement_bytes >= sizeof(SCENE_AMBIENT_PLACEMENT);
                    XASSERT(valid);
                    if (!valid)
                        return 0;
                    spawn_marker = ambient_actor_spawn_from_placement((SCENE_AMBIENT_PLACEMENT *)placement, 1, player_rider) != 0;
                }
            }
            break;

        case 4:
        {
            uint32 selector = placement->selector_le;

            if (selector == 50)
            {
                if (cur_session->race_mode & 0x10)
                {
                    collision_cache_player_barrier(placement, resource_id, player_idx);
                    spawn_marker = 1;
                }
            }
            else if (selector != 9 && selector)
            {
                sint32 compact_kind = geometry_selection_compact_kind(selector);
                const RIDER_ACTOR *owning_rider;

                if (compact_kind < 0)
                    break;
                owning_rider = rider_actor_roots.players[player_idx];
                if ((uint32)compact_kind < 6)
                {
                    if (actor_pool_can_spawn(4))
                        spawn_marker = arena_forward_spawn_from_placement(placement, owning_rider) != 0;
                }
                else if (actor_pool_can_spawn(5))
                    spawn_marker = arena_reverse_spawn_from_placement(placement, owning_rider) != 0;
            }
            else if (!(cur_session->race_mode & 0x10) && ((sint32)traffic_state.active_count) < 3)
            {
                sint32 preference_idx;

                for (preference_idx = 0; preference_idx < 2; ++preference_idx)
                {
                    TRAFFIC_PREFERENCE *preference = &traffic_state.preferences[(uint32)preference_idx];
                    sint32 preferred_selector = ((sint8)preference->selector);

                    if (preferred_selector < 0)
                        break;
                    if ((uint32)preferred_selector == selector)
                    {
                        sint32 model_idx = ((sint8)preference->model_choice);
                        sint32 sign = model_idx >> 31;
                        TRAFFIC_MOTION *traffic_model;

                        model_idx = model_idx + (uint32)sign ^ sign;
                        if (model_idx >= 6)
                        {
                            model_idx = traffic_state.model_count;
                            while (model_idx < 6)
                            {
                                traffic_model = &traffic_state.models[(uint32)model_idx];
                                if (!traffic_model->type)
                                {
                                    traffic_model->type = (uint8)0xFF;
                                    break;
                                }
                                ++model_idx;
                            }
                        }
                        if (model_idx < 6)
                        {
                            traffic_model = &traffic_state.models[(uint32)model_idx];
                            traffic_spawn_actor(selector, 1, placement->position_le, 0, traffic_model);
                            spawn_marker = 1;
                        }
                        break;
                    }
                }
            }
            break;
        }

        case 6:
            if (actor_pool_can_spawn(6) && compact_actor_can_spawn(player_idx))
            {
                int valid = placement_bytes >= sizeof(SCENE_COMPACT_PLACEMENT);
                XASSERT(valid);
                if (!valid)
                    return 0;
                COMPACT_ACTOR *compact_actor = compact_actor_spawn_from_placement((const SCENE_COMPACT_PLACEMENT *)placement, rider_actor_roots.players[player_idx]);

                if (compact_actor)
                    spawn_marker = compact_actor->descriptor.state.tag;
            }
            break;

        default:
            break;
    }
    if (spawn_marker)
        placement->marker_le = (uint16)spawn_marker;
    return spawn_marker;
}

static uint32 spawn_resource_objects(uint32 road_id, SCENE_OBJECT_TABLES object_tables, const RESOURCE_STREAM_ROUTE_RANGE *candidates, uint32 allow_special, uint32 player_idx)
{
    uint32 candidate_roads[TRACK_MAP_CACHE_COUNT];
    uint32 candidate_road_count;
    SCENE_RESOURCE *other_player_resource;
    uint32 placement_idx;

    FUNCTION_MARKER(0x8009CA88, "RASHCDG.BIN");
    if (!object_tables.header || scene_route_ranges_exclude_player(candidates, player_idx))
        return 0;
    other_player_resource = scene_resource_find_other_player(road_id, player_idx);
    candidate_road_count = collect_route_roads(candidates, candidate_roads, 6);
    if (!candidate_road_count)
        return 0;

    if (cur_session->player_count == 1)
    {
        const SCENE_OBJECT_GROUP *placement_group = &object_tables.groups[1];

        for (placement_idx = 0; placement_idx < (*placement_group->count_le); ++placement_idx)
        {
            SCENE_PLACEMENT *placement = scene_placement_at(placement_group, placement_idx);
            if ((sint16)placement->marker_le <= 0 && placement_is_near_player(placement, candidate_roads, candidate_road_count, player_idx))
                spawn_placement(placement, placement_group->record_bytes, object_tables.header->resource_id_le, player_idx);
        }
    }

    {
        const SCENE_OBJECT_GROUP *placement_group = &object_tables.groups[0];

        for (placement_idx = 0; placement_idx < (*placement_group->count_le); ++placement_idx)
        {
            SCENE_PLACEMENT *placement = scene_placement_at(placement_group, placement_idx);
            if ((sint16)placement->marker_le <= 0 && placement_is_near_player(placement, candidate_roads, candidate_road_count, player_idx))
            {
                uint32 spawn_marker = spawn_placement(placement, placement_group->record_bytes, object_tables.header->resource_id_le, player_idx);

                if (spawn_marker)
                    scene_resource_set_object_marker(other_player_resource, 3, placement_idx, spawn_marker);
            }
        }
    }

    {
        const SCENE_OBJECT_GROUP *placement_group = &object_tables.groups[3];

        for (placement_idx = 0; placement_idx < (*placement_group->count_le); ++placement_idx)
        {
            SCENE_PLACEMENT *placement = scene_placement_at(placement_group, placement_idx);
            if ((sint16)placement->marker_le > 0)
            {
                if (cur_session->race_mode & 0x10 && compact_update_player_presence(placement->marker_le, player_idx))
                    actor_proximity_rebuild();
                continue;
            }
            if (!placement_is_near_player(placement, candidate_roads, candidate_road_count, player_idx))
                continue;
            {
                uint32 spawn_marker = spawn_placement(placement, placement_group->record_bytes, object_tables.header->resource_id_le, player_idx);

                if ((uint16)(spawn_marker - 1) < 223)
                {
                    uint32 actor_idx = spawn_marker & 31;
                    XASSERT((uint32)actor_idx < COMPACT_ACTOR_LIMIT && (uint32)actor_idx < actor_pool_state[6].capacity && actor_pool_state[6].allocation.reservation);

                    COMPACT_ACTOR *compact_actor = &compact_actors[actor_idx];
                    compact_actor->descriptor.state.attributes = (uint16)(compact_actor->descriptor.state.attributes & 0xFF00 | (uint8)placement_idx);
                    compact_actor->descriptor.state.attributes = (uint16)(compact_actor->descriptor.state.attributes & 0x00FFu | (uint16)(uint8)(1u << player_idx) << 8);
                    compact_actor->descriptor.state.scene_id = object_tables.header->resource_id_le;
                    scene_resource_set_object_marker(other_player_resource, 6, placement_idx, spawn_marker);
                    actor_proximity_rebuild();
                }
                else
                    actor_proximity_evict(placement, player_idx);
            }
        }
    }

    {
        const SCENE_OBJECT_GROUP *placement_group = &object_tables.groups[2];

        for (placement_idx = 0; placement_idx < (*placement_group->count_le); ++placement_idx)
        {
            SCENE_PLACEMENT *placement = scene_placement_at(placement_group, placement_idx);
            uint32 selector;
            uint32 spawn_marker;

            if ((sint16)placement->marker_le > 0)
                continue;
            selector = placement->selector_le;
            if (!allow_special && selector == 30 || selector == 50 && !(cur_session->race_mode & 0x10))
                continue;
            if (selector == 50)
            {
                if (placement->route_key_le & 0xFFFE0000 && !resolve_route(placement, candidate_roads, candidate_road_count))
                    continue;
            }
            else if (!placement_is_near_player(placement, candidate_roads, candidate_road_count, player_idx))
                continue;
            spawn_marker = spawn_placement(placement, placement_group->record_bytes, object_tables.header->resource_id_le, player_idx);
            if (spawn_marker && selector != 50)
                scene_resource_set_object_marker(other_player_resource, 4, placement_idx, spawn_marker);
        }
    }

    {
        const SCENE_OBJECT_GROUP *placement_group = &object_tables.groups[4];

        for (placement_idx = 0; placement_idx < (*placement_group->count_le); ++placement_idx)
        {
            SCENE_PLACEMENT *placement = scene_placement_at(placement_group, placement_idx);
            if ((sint16)placement->marker_le <= 0 && placement_is_near_player(placement, candidate_roads, candidate_road_count, player_idx))
            {
                uint32 spawn_marker = spawn_placement(placement, placement_group->record_bytes, object_tables.header->resource_id_le, player_idx);

                if (spawn_marker)
                    scene_resource_set_object_marker(other_player_resource, 0, placement_idx, spawn_marker);
            }
        }
    }
    return 0;
}

static uint32 bind_materials(SCENE_RESOURCE *record, uint32 mode, uint32 group);
static uint32 scene_material_set_mode(SCENE_RESOURCE *scene_resource, SCENE_FACE_HEADER *face, const RESOURCE_MATERIAL *material);

static uint8 scene_contact_byte(const SCENE_CONTACT_TABLE *table, uint32 offset)
{
    int valid = table->records != NULL && offset < table->bytes;
    XASSERT(valid);

    return table->records[offset];
}

SCENE_PLACEMENT *scene_placement_at(const SCENE_OBJECT_GROUP *group, uint32 index)
{
    int valid = group->records != NULL && group->count_le != NULL && index < group->capacity && index < (*group->count_le);
    XASSERT(valid);

    return (SCENE_PLACEMENT *)((uint8 *)group->records + (uintptr)index * group->record_bytes);
}

void scene_resource_set_object_marker(SCENE_RESOURCE *resource, uint32 object_kind, uint32 placement_idx, uint32 marker)
{
    FUNCTION_MARKER(0x8009C41C, "RASHCDG.BIN");
    uint32 placement_group_idx;
    if (!(cur_session->race_mode & 16) || !resource)
        return;
    switch (object_kind)
    {
        case 3:
            placement_group_idx = 0;
            break;
        case 2:
            placement_group_idx = 1;
            break;
        case 4:
            placement_group_idx = 2;
            break;
        case 6:
            placement_group_idx = 3;
            break;
        case 0:
            placement_group_idx = 4;
            break;
        default:
            return;
    }
    scene_placement_at(&resource->objects.groups[placement_group_idx], placement_idx & 0xFF)->marker_le = (uint16)marker;
}

const SCENE_VERTEX *scene_vertex_span(const SCENE_VERTEX_BUFFER *buffer, sint32 first_vertex, uint32 count)
{
    uint32 byte_offset;
    uint64 span_bytes;
    int valid;

    if (!count)
        return NULL;
    /* Relative file arithmetic keeps the original low word and signed indices */
    byte_offset = buffer->origin + 8u * first_vertex;
    span_bytes = (uint64)count * sizeof(SCENE_VERTEX);
    valid = buffer->allocation != NULL && byte_offset <= buffer->bytes && span_bytes <= buffer->bytes - byte_offset;
    XASSERT(valid);

    return (const SCENE_VERTEX *)(buffer->allocation + byte_offset);
}

const SCENE_PROJECTION_RANGE *scene_projection_range(const SCENE_PROJECTION_RANGES *table, uint32 index)
{
    int valid = table->records != NULL && index < table->capacity;
    XASSERT(valid);

    return table->records + index;
}

const SCENE_FACE_GROUP *scene_face_group(const SCENE_FACE_GROUPS *table, uint32 index)
{
    int valid = table->records != NULL && index < table->capacity;
    XASSERT(valid);

    return table->records + index;
}

const SCENE_VERTEX_INDEX *scene_vertex_index_span(const SCENE_VERTEX_INDICES *table, sint32 first_entry, uint32 count)
{
    uint32 byte_offset;
    uint64 span_bytes;
    int valid;

    if (!count)
        return NULL;
    byte_offset = table->origin + 2u * first_entry;
    span_bytes = (uint64)count * sizeof(SCENE_VERTEX_INDEX);
    valid = table->allocation != NULL && byte_offset <= table->bytes && span_bytes <= table->bytes - byte_offset;
    XASSERT(valid);

    return (const SCENE_VERTEX_INDEX *)(table->allocation + byte_offset);
}

SCENE_FACE_HEADER *scene_face_record(const SCENE_FACE_PAYLOAD *payload, uint32 offset, unsigned quad)
{
    uint32 position = payload->origin + offset;
    uint32 bytes = quad ? sizeof(SCENE_QUAD) : sizeof(SCENE_TRIANGLE);
    int valid = payload->allocation != NULL && position <= payload->bytes && bytes <= payload->bytes - position;
    XASSERT(valid);

    return (SCENE_FACE_HEADER *)(payload->allocation + position);
}

static void material_clear_low_flags(SCENE_FACE_HEADER *face)
{
    uint16 face_flags = face->flags_half_le[1];
    FUNCTION_MARKER(0x80033E5C, "SLUS_010.53");
    if (face_flags & 15)
        face->flags_half_le[1] = face_flags & 0xF0;
}

SCENE_STATE scene_state;

SCENE_RENDER_STATE scene_render;
SCENE_PACKET_EMISSION scene_packet_emission;

SCENE_FACE_WORKSPACE scene_face_workspace;

void scene_resources_reset(void)
{
    hd_scene_reset();
    scene_state = (SCENE_STATE){0};
    projected_workspace_release();
    projected_workspace.peak_count = 0;
    scene_render = (SCENE_RENDER_STATE){0};
    model_materials = (MODEL_MATERIALS){0};
}

static uint32 init(uint32 players)
{
    SCENE_RESOURCE *scene;
    uint32 player;
    uint32 index;

    FUNCTION_MARKER(0x8005D63C, "RASHCDI.BIN");
    hd_scene_reset();
    for (scene = scene_state.resources; scene != scene_state.resources + 24; ++scene)
    {
        scene->resource_id = 0xFFFFFFFF;
        for (index = 0; index < 2; ++index)
        {
            scene->page_refs[0][index] = 0;
            scene->page_refs[1][index] = 0;
            scene->page_ids[0][index] = 0xFFFFFFFF;
            scene->page_ids[1][index] = 0xFFFFFFFF;
        }
        scene->loaded_id = 0xFFFFFFFF;
        scene->flags = 0;
        scene->route_ranges = 0;
        scene->group_flags = 0;
    }
    player = 0;
    for (index = 0; index < 12; ++index)
    {
        for (player = 0; (sint32)player < (sint32)players; ++player)
        {
            scene_state.selection.indices[player][index] = 0xFFFFFFFF;
        }
    }
    /* The original clears the counter following the initialized players */
    if (player == 2)
        scene_state.selection.requested_count = 0;
    else
        scene_state.selection.selected_count[player] = 0;
    for (index = 0; index < 48; ++index)
    {
        resource_page_clear(resource_page_state.records + index);
    }
    resource_page_bindings_init(players);
    scene_state.loaded_resource_count = 0;
    scene_render.remap_clut = (uint16)30720;
    resource_page_state.page_count[RESOURCE_PAGE_LOW_IDS] = players == 1 ? 3 : 2;
    resource_page_state.page_count[RESOURCE_PAGE_HIGH_IDS] = 4;
    return 4;
}

static void material_special(RESOURCE_MATERIAL *material)
{
    uint32 count, quotient, remainder, bits;
    const RESOURCE_CLUT_PLACEMENT *cfg;
    material->v_offset = ((uint8)scene_render.material_v);
    material->page = scene_render.material_page;
    count = cur_session->player_count;
    cfg = &resource_clut_layout(count)[8];
    quotient = (uint32)cfg->columns ? material->texture_index / (uint32)cfg->columns : 0xFFFFFFFF;
    remainder = (uint32)cfg->columns ? material->texture_index % (uint32)cfg->columns : material->texture_index;
    bits = resource_texture_layout(count)[8].page_flags;
    /* 8004CD84 / PsyQ getClut: arithmetic shift low six bits are identical. */
    material->clut = (((bits & 16) << 4) + cfg->y + quotient) << 6 | (((bits & 15) << 6) + cfg->x + remainder * cfg->column_stride) >> 4 & 63;
}

void scene_render_special_material(RESOURCE_MATERIAL *material)
{
    material_special(material);
}

static void material_add_uv(SCENE_FACE_HEADER *polygon, uint8 offset, unsigned quad)
{
    uint8 *coordinates[4] = {&polygon->uv0.v, &polygon->uv1.v, quad ? &((SCENE_QUAD *)polygon)->uv2.v : &((SCENE_TRIANGLE *)polygon)->uv2.v, quad ? &((SCENE_QUAD *)polygon)->uv3.v : NULL};
    unsigned i;
    for (i = 0; i < 3 + quad; ++i)
    {
        uint8 *address = coordinates[i];
        *address = (uint8)(*address + offset);
    }
}

static void material_remap_packet(SCENE_FACE_HEADER *packet, uint32 size, uint32 mode)
{
    uint16 clut = packet->attribute1_le;
    uint16 special = scene_render.material_page;
    uint8 *uv2 = size == 24 ? &((SCENE_QUAD *)packet)->uv2.v : &((SCENE_TRIANGLE *)packet)->uv2.v;
    if (clut == special)
    {
        uint8 delta = ((uint8)scene_render.material_v);
        packet->attribute1_le = scene_render.remap_clut;
        if (mode == 0)
        {
            packet->uv0.v = (uint8)(packet->uv0.v - delta);
            packet->uv1.v = (uint8)(packet->uv1.v - delta);
            (*uv2) = (uint8)((*uv2) - delta);
            if (size == 24)
                ((SCENE_QUAD *)packet)->uv3.v = (uint8)(((SCENE_QUAD *)packet)->uv3.v - delta);
        }
        return;
    }
    {
        uint32 mapped = resource_page_state.mapped_ids[clut & 31];
        uint8 command;
        if (mode != 0)
            mapped >>= (clut & 0x800) >> 7;
        packet->attribute1_le = (uint16)mapped;
        if (mode == 0)
            return;
        command = packet->flags_bytes[0];
        if (command >> 3 < 15)
            command = (uint8)(2 * (command & 0xF8) | command & 7);
        else
            command = (uint8)(16 * ((command >> 3) - 15) | command & 7);
        packet->flags_bytes[0] = command;
        packet->uv0.v &= 0x7F;
        packet->uv1.v &= 0x7F;
        (*uv2) &= 0x7F;
        if (size == 24)
            ((SCENE_QUAD *)packet)->uv3.v &= 0x7F;
    }
}

static uint32 scene_resource_find_idx(uint32 resource_id, uint32 resource_group)
{
    FUNCTION_MARKER(0x800329BC, "SLUS_010.53");
    uint32 resource_idx = 12 * resource_group;
    sint32 group_end_idx = resource_idx + 12;
    SCENE_RESOURCE *resource = scene_state.resources + resource_idx;
    for (; ((sint32)resource_idx) < group_end_idx; ++resource_idx, ++resource)
    {
        if (resource->resource_id == resource_id)
            return resource_idx;
    }
    return 0xFFFFFFFF;
}

static uint32 set_faces(SCENE_RESOURCE *model_pointer, uint8 *buffer, const RESOURCE_CACHE_SLOT *source)
{
    FUNCTION_MARKER(0x80032338, "SLUS_010.53");
    int valid = source != NULL && source->buffer_base != NULL && (!buffer || (uintptr)buffer >= (uintptr)source->buffer_base && (uintptr)buffer - (uintptr)source->buffer_base <= RESOURCE_CACHE_BLOCK_BYTES);
    XASSERT(valid);

    model_pointer->low_faces.allocation = buffer ? source->buffer_base : NULL;
    model_pointer->low_faces.bytes = RESOURCE_CACHE_BLOCK_BYTES;
    model_pointer->low_faces.origin = buffer ? (uint32)(buffer - source->buffer_base) : 0;
    return 0;
}

#pragma pack(push, 1)

typedef struct SCENE_PAGE_REFERENCE
{
    uint16 id;
} SCENE_PAGE_REFERENCE;

#pragma pack(pop)

typedef char scene_page_reference_layout[(sizeof(SCENE_PAGE_REFERENCE) == 2) ? 1 : -1];

static uint32 decode_model(SCENE_RESOURCE *resource, uint8 *payload, const RESOURCE_CACHE_SLOT *cache_slot)
{
    FUNCTION_MARKER(0x8003234C, "SLUS_010.53");
    uint32 page_reference_count, page_idx, unflagged_page_count = 0, flagged_page_count = 0, model_offset, payload_offset;
    uint32 header_word_count;
    const SCENE_PAGE_REFERENCE *page_references;
    const SCENE_MODEL_HEADER *model;
    uint8 *cache_bytes;
    int valid = cache_slot != NULL && cache_slot->buffer_base != NULL && payload != NULL && (uintptr)payload >= (uintptr)cache_slot->buffer_base && (uintptr)payload - (uintptr)cache_slot->buffer_base <= RESOURCE_CACHE_BLOCK_BYTES;
    XASSERT(valid);

    payload_offset = (uint32)(payload - cache_slot->buffer_base);
    valid = payload_offset <= RESOURCE_CACHE_BLOCK_BYTES - 4;
    XASSERT(valid);

    cache_bytes = cache_slot->buffer_base;
    memcpy(&header_word_count, cache_bytes + payload_offset, sizeof(header_word_count));
    page_reference_count = 2 * (header_word_count - 13);
    page_references = (const SCENE_PAGE_REFERENCE *)(cache_bytes + payload_offset + 4);
    valid = (sint32)page_reference_count <= 0 || (uint64)page_reference_count * 2 <= RESOURCE_CACHE_BLOCK_BYTES - payload_offset - 4;
    XASSERT(valid);

    for (page_idx = 0; ((sint32)page_idx) < ((sint32)page_reference_count); ++page_idx)
    {
        uint32 page_id = page_references[page_idx].id;
        if (page_id == 0xFFFF)
            continue;
        if (page_id & 0x8000)
        {
            if (flagged_page_count < 2)
                resource->page_ids[1][flagged_page_count++] = page_id;
        }
        else if (unflagged_page_count < 2)
            resource->page_ids[0][unflagged_page_count++] = page_id;
    }
    memcpy(&header_word_count, cache_bytes + payload_offset, sizeof(header_word_count));
    model_offset = payload_offset + 4 * header_word_count;
    valid = model_offset <= RESOURCE_CACHE_BLOCK_BYTES - sizeof(SCENE_MODEL_HEADER) && !(model_offset & 3);
    XASSERT(valid);

    model = (const SCENE_MODEL_HEADER *)(cache_bytes + model_offset);
    resource->model = model;
    resource->group_count = (uint8)(((uint8)model->road_group_count_le) + 1);
    resource->face_group_count = (uint8)(((uint8)model->base_group_count_le) + 2 * model->road_group_count_le);
    {
        uint32 section_offset = payload_offset + model->section_offsets_le[1];
        resource->projection_ranges.records = section_offset <= RESOURCE_CACHE_BLOCK_BYTES ? (const SCENE_PROJECTION_RANGE *)(cache_bytes + section_offset) : NULL;
        resource->projection_ranges.capacity = section_offset <= RESOURCE_CACHE_BLOCK_BYTES ? (RESOURCE_CACHE_BLOCK_BYTES - section_offset) / sizeof(SCENE_PROJECTION_RANGE) : 0;
        /* Entry zero is unconditional even when the byte-sized count wraps */
        uint32 count = resource->group_count ? resource->group_count : 1;
        if (resource->projection_ranges.capacity > count)
            resource->projection_ranges.capacity = count;
    }
    model = resource->model;
    {
        uint32 section_offset = payload_offset + model->section_offsets_le[0];
        valid = section_offset <= RESOURCE_CACHE_BLOCK_BYTES - sizeof(SCENE_OBJECT_HEADER) && !(section_offset & 3);
        XASSERT(valid);

        resource->objects = (SCENE_OBJECT_TABLES){0};
        resource->objects.header = (const SCENE_OBJECT_HEADER *)(cache_bytes + section_offset);
        resource->objects.allocation = cache_bytes;
        resource->objects.bytes = RESOURCE_CACHE_BLOCK_BYTES;
    }
    model = resource->model;
    {
        uint32 section_offset = payload_offset + model->section_offsets_le[2];
        resource->face_groups.records = section_offset <= RESOURCE_CACHE_BLOCK_BYTES ? (const SCENE_FACE_GROUP *)(cache_bytes + section_offset) : NULL;
        resource->face_groups.capacity = section_offset <= RESOURCE_CACHE_BLOCK_BYTES ? (RESOURCE_CACHE_BLOCK_BYTES - section_offset) / sizeof(SCENE_FACE_GROUP) : 0;
        uint32 count = model->base_group_count_le + 3 * model->road_group_count_le;
        if (resource->face_groups.capacity > count)
            resource->face_groups.capacity = count;
    }
    model = resource->model;
    {
        resource->vertex_indices.allocation = cache_bytes;
        resource->vertex_indices.bytes = RESOURCE_CACHE_BLOCK_BYTES;
        resource->vertex_indices.origin = payload_offset + model->section_offsets_le[3];
    }
    model = resource->model;
    {
        uint32 section_offset = payload_offset + model->section_offsets_le[4];
        resource->contacts.records = section_offset <= RESOURCE_CACHE_BLOCK_BYTES ? cache_bytes + section_offset : NULL;
        resource->contacts.bytes = section_offset <= RESOURCE_CACHE_BLOCK_BYTES ? RESOURCE_CACHE_BLOCK_BYTES - section_offset : 0;
    }
    model = resource->model;
    {
        resource->vertex_buffer.allocation = cache_bytes;
        resource->vertex_buffer.bytes = RESOURCE_CACHE_BLOCK_BYTES;
        resource->vertex_buffer.origin = payload_offset + model->section_offsets_le[5] + 4;
    }
    model = resource->model;
    {
        uint32 offset = model->section_offsets_le[6];
        SCENE_FACE_PAYLOAD *faces = &resource->high_faces;
        faces->allocation = cache_bytes;
        faces->bytes = RESOURCE_CACHE_BLOCK_BYTES;
        faces->origin = payload_offset + offset;
    }
    model = resource->model;
    {
        uint32 offset = model->section_offsets_le[7];
        SCENE_FACE_PAYLOAD *faces = &resource->low_faces;
        faces->allocation = cache_bytes;
        faces->bytes = RESOURCE_CACHE_BLOCK_BYTES;
        faces->origin = payload_offset + offset;
    }
    return 1;
}

static uint32 link_pages(SCENE_RESOURCE *resource, uint32 group)
{
    FUNCTION_MARKER(0x800325BC, "SLUS_010.53");
    uint32 mode, page_idx;
    for (mode = 0; mode < 2; ++mode)
    {
        for (page_idx = 0; page_idx < 2; ++page_idx)
        {
            uint32 page_id = resource->page_ids[mode][page_idx], cache_page_idx;
            if (page_id == 0xFFFFFFFF)
                break;
            cache_page_idx = resource_page_find_idx(page_id, group);
            if (cache_page_idx != 0xFFFFFFFF)
                resource->page_refs[mode != 0][page_idx] = resource_page_state.records + cache_page_idx;
        }
    }
    return 1;
}

SCENE_RESOURCE *scene_resource_find_loaded(uint32 scene_id, uint32 group)
{
    FUNCTION_MARKER(0x80013204, "SLUS_010.53");
    SCENE_RESOURCE *resource = scene_state.resources + 12 * group;
    SCENE_RESOURCE *resource_end = resource + 12;
    while (resource < resource_end)
    {
        uint32 assigned_id = resource->resource_id, loaded_id = resource->loaded_id;
        const SCENE_MODEL_HEADER *model = resource->model;
        if (assigned_id != 0xFFFFFFFF && loaded_id != 0xFFFFFFFF && model && loaded_id == scene_id)
            return resource;
        ++resource;
    }
    return 0;
}

SCENE_RESOURCE *scene_resource_find_other_player(uint32 id, uint32 group)
{
    FUNCTION_MARKER(0x80013360, "SLUS_010.53");
    return (uint32)cur_session->race_mode & 16 ? scene_resource_find_loaded(id, group == 0) : 0;
}

static void sync_player(uint32 id, uint32 group)
{
    FUNCTION_MARKER(0x8001339C, "SLUS_010.53");
    static const uint32 order[5] = {1, 0, 3, 2, 4};
    uint32 pass;
    SCENE_RESOURCE *source_record, *target_record;
    SCENE_OBJECT_TABLES source, target;
    if (!(cur_session->race_mode & 16))
        return;
    source_record = scene_resource_find_loaded(id, group);
    target_record = scene_resource_find_other_player(id, group);
    if (!source_record || !target_record)
        return;
    source = source_record->objects;
    target = target_record->objects;
    for (pass = 0; pass < SCENE_OBJECT_GROUP_COUNT; ++pass)
    {
        uint32 i = 0;
        const SCENE_OBJECT_GROUP *src = &source.groups[order[pass]];
        const SCENE_OBJECT_GROUP *dst = &target.groups[order[pass]];
        while (i < (*src->count_le))
        {
            SCENE_PLACEMENT *sp = scene_placement_at(src, i);
            SCENE_PLACEMENT *tp = scene_placement_at(dst, i);
            const SESSION_STATE *state = pass == 3 ? cur_session : NULL;
            tp->marker_le = sp->marker_le;
            if (pass == 2)
            {
                sp = scene_placement_at(&source.groups[3], i);
                if ((sint16)sp->marker_le > 0)
                    compact_update_player_presence(sp->marker_le, group ^ 1);
            }
            if (pass == 3 && state->race_mode & 16 && scene_placement_at(&target.groups[2], i)->selector_le == 50)
                /* The original passes the table header, rather than this row */
                collision_cache_player_barrier(target.header, id, group);
            ++i;
        }
    }
}

static void bind_objects(SCENE_RESOURCE *model_pointer, uint32 group)
{
    FUNCTION_MARKER(0x800135E8, "SLUS_010.53");
    static const uint32 strides[5] = {68, 76, 64, 88, 64};
    SCENE_OBJECT_TABLES *tables = &model_pointer->objects;
    const SCENE_OBJECT_HEADER *header = tables->header;
    uint32 origin = (uint32)((const uint8 *)header - tables->allocation);
    uint32 i;
    for (i = 0; i < SCENE_OBJECT_GROUP_COUNT; ++i)
    {
        SCENE_OBJECT_GROUP *out = &tables->groups[i];
        out->records = NULL;
        out->count_le = &header->counts_le[i];
        out->record_bytes = strides[i];
        out->capacity = 0;
        if ((*out->count_le))
        {
            uint32 position = origin + header->table_offsets_le[i];
            int valid = position <= tables->bytes && !(position & 3);
            XASSERT(valid);

            out->capacity = (tables->bytes - position) / out->record_bytes;
            valid = (*out->count_le) <= out->capacity;
            XASSERT(valid);

            out->records = (SCENE_PLACEMENT *)(tables->allocation + position);
        }
    }
    sync_player(model_pointer->loaded_id, group);
}

uint32 scene_resource_install(uint8 *payload, uint32 scene_id, uint32 payload_kind, const RESOURCE_STREAM_ROUTE_RANGE *route_ranges, uint32 *route_offset, uint32 group, const RESOURCE_CACHE_SLOT *cache_slot)
{
    FUNCTION_MARKER(0x80032A20, "SLUS_010.53");
    uint32 resource_idx, flags;
    SCENE_RESOURCE *resource;
    if (((sint32)scene_state.loaded_resource_count) >= 24)
        return 0;
    resource_idx = scene_resource_find_idx(scene_id & 0x0FFFFFFF, group);
    if (payload_kind == 0 || payload_kind == 8)
    {
        if (resource_idx != 0xFFFFFFFF)
            return 3;
        resource_idx = scene_resource_find_idx(0xFFFFFFFF, group);
        if (resource_idx == 0xFFFFFFFF)
            return 0;
        resource = scene_state.resources + resource_idx;
        resource->resource_id = scene_id;
        if (resource->loaded_id == 0xFFFFFFFF)
        {
            resource->loaded_id = scene_id;
            resource->flags = 0;
            resource->route_ranges = route_ranges;
            decode_model(resource, payload, cache_slot);
            scene_state.loaded_resource_count += 1;
            bind_objects(resource, group);
            flags = resource->flags;
            resource->flags = flags | 1;
            if (payload_kind)
                resource->low_faces = (SCENE_FACE_PAYLOAD){0};
            else
                resource->flags = flags | 3;
            resource->route_offset = route_offset;
        }
    }
    else
    {
        if (resource_idx == 0xFFFFFFFF)
            return 0;
        resource = scene_state.resources + resource_idx;
        if (!resource->model)
            return 0;
        if (resource->flags & 2)
            return 3;
        set_faces(resource, payload, cache_slot);
        resource->flags |= 2;
    }
    link_pages(resource, group);
    bind_materials(resource, 0, group);
    bind_materials(resource, 1, group);
    return 1;
}

uint32 scene_resource_uninstall(uint32 scene_id, uint32 payload_kind, uint32 group)
{
    sint32 resource_idx = group * 12;

    FUNCTION_MARKER(0x80032810, "SLUS_010.53");
    while (resource_idx < (sint32)(group * 12 + 12))
    {
        SCENE_RESOURCE *resource = scene_state.resources + resource_idx;

        if (resource->loaded_id == scene_id)
        {
            uint32 page_idx;
            if (payload_kind == 9)
                hd_scene_invalidate(resource);
            else
                hd_scene_retire(resource);

            if (payload_kind == 9)
            {
                hd_scene_low_source_release(resource);
                resource->low_faces = (SCENE_FACE_PAYLOAD){0};
                resource->flags &= 0xFFFFFFA9;
            }
            else
            {
                scene_release_actors(scene_id, group);
                resource->model = NULL;
                resource->objects = (SCENE_OBJECT_TABLES){0};
                resource->contacts = (SCENE_CONTACT_TABLE){0};
                resource->vertex_buffer = (SCENE_VERTEX_BUFFER){0};
                resource->projection_ranges = (SCENE_PROJECTION_RANGES){0};
                resource->face_groups = (SCENE_FACE_GROUPS){0};
                resource->vertex_indices = (SCENE_VERTEX_INDICES){0};
                resource->high_faces = (SCENE_FACE_PAYLOAD){0};
                resource->low_faces = (SCENE_FACE_PAYLOAD){0};
                resource->loaded_id = 0xFFFFFFFF;
                resource->flags = 0;
                resource->group_flags = 0;
                resource->resource_id = 0xFFFFFFFF;
                resource->route_ranges = 0;
                for (page_idx = 0; page_idx < 2; ++page_idx)
                {
                    resource->page_ids[1][page_idx] = 0xFFFFFFFF;
                    resource->page_ids[0][page_idx] = 0xFFFFFFFF;
                    resource->page_refs[1][page_idx] = 0;
                    resource->page_refs[0][page_idx] = 0;
                }
                scene_state.loaded_resource_count -= 1;
                return 1;
            }
        }
        ++resource_idx;
    }
    return 0;
}

static uint32 has_pages(SCENE_RESOURCE *resource)
{
    uint32 page_idx;

    FUNCTION_MARKER(0x800363F0, "SLUS_010.53");
    for (page_idx = 0; page_idx != 2; ++page_idx)
    {
        if (resource->page_ids[1][page_idx] != UINT32_MAX && !resource->page_refs[1][page_idx])
            return 0;
    }
    return 1;
}

static uint32 bind_materials(SCENE_RESOURCE *resource, uint32 page_kind, uint32 group)
{
    FUNCTION_MARKER(0x80033F14, "SLUS_010.53");
    uint32 group_status, bound_flags, page_channel, has_low_faces;
    uint32 face_offset, face_group_idx, group_end, page_ids[3];
    const SCENE_MODEL_HEADER *model;
    SCENE_FACE_PAYLOAD faces;
    RESOURCE_PAGE *page0, *page1, *pages[3];
    RESOURCE_MATERIAL material = {0};
    unsigned page_idx, quad;
    if (resource->resource_id == 0xFFFFFFFF && resource->loaded_id == 0xFFFFFFFF)
        return 0xFFFFFFFF;
    if (!(resource->flags & 16) && resource->flags & 3)
        resource->flags |= 16;
    hd_scene_source_capture(resource, page_kind != 0);
    bound_flags = resource->flags & (page_kind ? 8 : 4);
    if (bound_flags)
        return bound_flags;
    page0 = resource->page_refs[page_kind != 0][0];
    if (!page0)
        return 0;
    page_channel = page0->channel;
    if (((sint32)page_channel) < 0)
        return page_channel;
    page1 = resource->page_refs[page_kind != 0][1];
    if (page1)
    {
        page_channel = page1->channel;
        if (((sint32)page_channel) < 0)
            return page_channel;
    }
    else if (resource->page_ids[page_kind != 0][1] != 0xFFFFFFFF)
        return 0xFFFFFFFF;
    if (!page_kind)
    {
        has_low_faces = resource->low_faces.allocation != NULL;
        if (!has_low_faces)
            return has_low_faces;
    }
    hd_scene_invalidate(resource);
    for (page_idx = 0; page_idx < 2; ++page_idx)
    {
        pages[page_idx] = resource->page_refs[page_kind != 0][page_idx];
        page_ids[page_idx] = resource->page_ids[page_kind != 0][page_idx];
    }
    page_ids[2] = 0xFFFFFFFF;
    pages[2] = 0;
    resource_page_sort_material_ids(page_ids, pages);
    resource->flags = resource->flags | (page_kind ? 8 : 4);
    model = resource->model;
    faces = page_kind ? resource->high_faces : resource->low_faces;
    face_offset = 0;
    face_group_idx = page_kind ? 0 : model->base_group_count_le + model->road_group_count_le;
    group_end = model->base_group_count_le + (page_kind ? 1 : 2) * model->road_group_count_le;
    group_status = page_kind ? group_end : 2 * model->road_group_count_le;
    while (((sint32)face_group_idx) < ((sint32)group_end))
    {
        for (quad = 0; quad < 2; ++quad)
        {
            const SCENE_FACE_GROUP *face_group = scene_face_group(&resource->face_groups, face_group_idx);
            uint32 remaining = (quad ? face_group->quad_count_le : face_group->triangle_count_le);
            while (((sint32)remaining) > 0)
            {
                SCENE_FACE_HEADER *polygon = scene_face_record(&faces, face_offset, quad);
                uint32 special;
                material.source_page = polygon->attribute1_le;
                material.texture_index = polygon->flags_bytes[1];
                special = (material.source_page >> 10 & 31) == 30;
                if (special)
                    material_special(&material);
                else if (page_kind)
                    resource_page_bind_high_material(&material, page_ids, pages, group);
                else
                    resource_page_bind_low_material(&material, page_ids, pages, group);
                if (!page_kind && special)
                    material_add_uv(polygon, material.v_offset, quad);
                polygon->attribute1_le = material.page;
                polygon->attribute0_le = material.clut;
                if (page_kind)
                {
                    if (scene_material_set_mode(resource, polygon, &material))
                        material_add_uv(polygon, material.v_offset, quad);
                }
                else
                {
                    material_clear_low_flags(polygon);
                }
                --remaining;
                face_offset += quad ? 24 : 20;
            }
            model = resource->model;
        }
        ++face_group_idx;
        group_end = model->base_group_count_le + (page_kind ? 1 : 2) * model->road_group_count_le;
        group_status = ((sint32)face_group_idx) < ((sint32)group_end);
    }
    if (page_kind)
    {
        resource->flags |= 32;
        group_status = resource->flags | 64;
        resource->flags = group_status;
    }
    return group_status;
}

static sint32 unbind_materials(SCENE_RESOURCE *resource, uint32 mode)
{
    const SCENE_MODEL_HEADER *model_header;
    SCENE_FACE_PAYLOAD faces;
    uint32 packet_offset;
    SCENE_FACE_GROUPS face_groups;
    uint32 resource_flags;
    uint32 base_grp_count;
    uint32 road_grp_count;
    uint32 grp_idx;
    uint32 grp_end;

    FUNCTION_MARKER(0x800348CC, "SLUS_010.53");
    if (resource->loaded_id == 0xFFFFFFFF)
        return -1;
    model_header = resource->model;
    if (model_header == 0)
        return 0;
    faces = mode != 0 ? resource->high_faces : resource->low_faces;
    packet_offset = 0;
    if (faces.allocation == NULL)
        return 0;
    resource_flags = resource->flags;
    if ((resource_flags & (mode != 0 ? 8 : 4)) == 0)
        return mode != 0 ? -9 : -5;
    resource_flags &= ~(mode != 0 ? 8 : 4);
    resource->flags = resource_flags;
    base_grp_count = model_header->base_group_count_le;
    road_grp_count = model_header->road_group_count_le;
    face_groups = resource->face_groups;
    grp_idx = mode != 0 ? 0 : base_grp_count + road_grp_count;
    grp_end = mode != 0 ? base_grp_count + road_grp_count : base_grp_count + 2 * road_grp_count;
    while (grp_idx < grp_end)
    {
        const SCENE_FACE_GROUP *face_group = scene_face_group(&face_groups, grp_idx);
        uint32 face_count = face_group->triangle_count_le;
        while ((sint32)face_count > 0)
        {
            material_remap_packet(scene_face_record(&faces, packet_offset, 0), 20, mode);
            packet_offset += 20;
            --face_count;
        }
        face_count = face_group->quad_count_le;
        while ((sint32)face_count > 0)
        {
            material_remap_packet(scene_face_record(&faces, packet_offset, 1), 24, mode);
            packet_offset += 24;
            --face_count;
        }
        ++grp_idx;
    }
    if (mode != 0)
    {
        resource_flags = resource->flags & ~0x40;
        resource->flags = resource_flags;
        return resource_flags;
    }
    return 0;
}

static uint32 scene_material_set_mode(SCENE_RESOURCE *scene_resource, SCENE_FACE_HEADER *face, const RESOURCE_MATERIAL *material)
{
    FUNCTION_MARKER(0x80033EA0, "SLUS_010.53");
    uint32 mode = scene_resource->flags, nibble, extended_mode = 0;
    nibble = (uint32)face->flags_bytes[0] >> 4;
    if (!(mode & 64))
    {
        if (nibble >= 15)
        {
            nibble = 30;
            extended_mode = 1;
        }
        else if ((sint8)material->v_offset < 0)
            nibble += 15;
    }
    face->flags_bytes[0] = ((uint8)(nibble << 3 | face->flags_bytes[0] & 15));
    return extended_mode;
}

static uint32 collect_ready(uint32 *output, uint32 player_index)
{
    FUNCTION_MARKER(0x80035E60, "SLUS_010.53");
    uint32 count = 0;
    uint32 index = player_index * 3 * 4;
    sint32 end = index + 12;
    SCENE_RESOURCE *entry = scene_state.resources + index;
    if (((sint32)index) < end)
    {
        do
        {
            if (entry->resource_id != UINT32_MAX && entry->loaded_id != UINT32_MAX && entry->model && has_pages(entry) & 255)
            {
                *output = index;
                ++output;
                ++count;
            }
            ++index;
            ++entry;
        } while (((sint32)index) < end);
    }
    return count;
}

static int scene_route_contains(const SCENE_ROUTE_ENTRY *entry, sint32 route, sint32 position)
{
    return entry && entry->route == route && position >= entry->first && position <= entry->last;
}

uint32 scene_resources_select(uint32 player_index)
{
    XASSERT(player_index < 2);

    uint32 *resource_indices = scene_state.selection.indices[player_index];
    SCENE_ROUTE_TABLE *route_table = &resource_route_state.scene_table;
    const RIDER_ACTOR *rider;
    const RIDER_BODY_STATE *body;
    const ROAD_POSITION *road_position;
    uint32 route_id;
    sint32 route_progress;
    uint32 index;

    FUNCTION_MARKER(0x80035F48, "SLUS_010.53");
    if (!route_table->route_count)
    {
        uint32 selected_count = collect_ready(resource_indices, player_index);

        scene_state.selection.selected_count[player_index] = selected_count;
        scene_state.selection.visible_count[player_index] = selected_count;
        return selected_count;
    }
    rider = rider_actor_roots.players[player_index];
    XASSERT(rider);

    body = rider->motion.body;
    XASSERT(body);

    road_position = body->mode - 3 < 2 ? &body->spatial.road_position : &rider->motion.spatial.road_position;
    if (!(road_position->route_key >> 16))
    {
        const SCENE_ROUTE_ENTRY *selected_route = route_table->selected[player_index];

        route_id = road_position->route_key & 0xffff;
        route_progress = (sint16)(road_position->progress >> 16);
        if (!scene_route_contains(selected_route, route_id, route_progress))
        {
            if (selected_route && selected_route->route == (sint32)route_id)
            {
                sint64 next_route_idx = (sint64)(selected_route - route_table->entries) + road_position->direction;
                selected_route = next_route_idx >= 0 && next_route_idx < route_table->entry_count ? &route_table->entries[next_route_idx] : NULL;
                route_table->selected[player_index] = selected_route;
            }
            if (!scene_route_contains(selected_route, route_id, route_progress))
            {
                const SCENE_ROUTE_ENTRY *route_entry;
                const SCENE_ROUTE_ENTRY *route_end = route_table->entries + route_table->entry_count;

                route_table->selected[player_index] = NULL;
                if (route_id >= route_table->route_count)
                    return 0;
                route_entry = route_table->directory[route_id];
                for (index = 0; index != 140 && route_entry != route_end; ++index, ++route_entry)
                {
                    if (route_entry->route != (sint32)route_id)
                        break;
                    if (scene_route_contains(route_entry, route_id, route_progress))
                    {
                        route_table->selected[player_index] = route_entry;
                        break;
                    }
                }
            }
        }
    }
    if (!route_table->selected[player_index])
        return 0;
    for (index = 0; index != 12; ++index)
    {
        resource_indices[index] = UINT32_MAX;
    }
    for (index = 6; index != 0; --index)
    {
        scene_state.selection.deferred_ids[index - 1] = UINT32_MAX;
    }
    scene_state.selection.selected_count[player_index] = 0;
    scene_state.selection.requested_count = 0;
    scene_state.selection.deferred_count = 0;
    for (index = 0; index != 6; ++index)
    {
        uint32 encoded_resource_id = route_table->selected[player_index]->resource_ids[index];
        uint32 resource_id;
        uint32 resource_idx;
        SCENE_RESOURCE *resource;

        if (encoded_resource_id == 0xffff)
            break;
        resource_id = (encoded_resource_id & 0x8000) << 16 | (encoded_resource_id & 0x7c00) << 13 | encoded_resource_id & 0x3ff;
        if (resource_id == UINT32_MAX)
            continue;
        resource_idx = scene_resource_find_idx(resource_id & 0x0fffffff, player_index);
        if (resource_idx != UINT32_MAX)
        {
            resource = scene_state.resources + resource_idx;
            if (resource->loaded_id != UINT32_MAX && resource->model && has_pages(resource) & 255)
            {
                uint32 selected_count = scene_state.selection.selected_count[player_index];

                resource_indices[selected_count] = resource_idx;
                scene_state.selection.selected_count[player_index] = selected_count + 1;
                continue;
            }
        }
        {
            uint32 deferred_idx = scene_state.selection.deferred_count;

            scene_state.selection.deferred_ids[deferred_idx] = resource_id;
            scene_state.selection.deferred_count = deferred_idx + 1;
        }
    }
    {
        uint32 selected_count = scene_state.selection.selected_count[player_index];

        scene_state.selection.visible_count[player_index] = selected_count;
        scene_state.selection.requested_count = selected_count + scene_state.selection.deferred_count;
        return selected_count;
    }
}

uint32 scene_resources_use_page(uint32 page_id, const uint32 *resource_indices, sint32 resource_count, uint32 mode)
{
    sint32 selection_idx;

    FUNCTION_MARKER(0x8003367C, "SLUS_010.53");
    for (selection_idx = 0; selection_idx < resource_count; ++selection_idx)
    {
        uint32 resource_idx = resource_indices[(uint32)selection_idx];
        SCENE_RESOURCE *resource;

        if (resource_idx == UINT32_MAX)
            continue;
        resource = scene_state.resources + resource_idx;
        uint32 page_idx;
        for (page_idx = 0; page_idx < 2; ++page_idx)
        {
            if (resource->page_ids[mode != 0][page_idx] == page_id && (mode != 0 || (resource->group_flags & 0x22222222) != 0))
                return 1;
        }
    }
    return 0;
}

void scene_resources_init_hook(void)
{
    FUNCTION_MARKER(0x8005D330, "RASHCDI.BIN");
}

uint32 scene_resources_prepare_render(void)
{
    FUNCTION_MARKER(0x8005D8D0, "RASHCDI.BIN");
    projected_workspace_init(1200);
    init(cur_session->player_count);
    return model_material_generate_pattern(cur_session->player_count);
}

uint32 scene_resources_unbind_page(uint32 page_id, uint32 mode, uint32 group);
uint32 scene_resources_unlink_page(sint32 page_id, uint32 group);
static sint32 bind_pages(SCENE_RESOURCE *object, uint32 mode, uint32 group);
uint32 scene_resources_bind_selected_pages(uint32 group);

uint32 scene_resources_unbind_page(uint32 page_id, uint32 mode, uint32 group)
{
    uint32 resource_idx;

    FUNCTION_MARKER(0x80033304, "SLUS_010.53");
    for (resource_idx = 0; resource_idx < 12; ++resource_idx)
    {
        SCENE_RESOURCE *resource = scene_state.resources + 12 * group + resource_idx;
        uint32 page_idx;
        for (page_idx = 0; page_idx < 2; ++page_idx)
        {
            if (mode <= 1 && resource->page_ids[mode != 0][page_idx] == page_id)
            {
                unbind_materials(resource, mode);
                break;
            }
        }
    }
    return 0;
}

uint32 scene_resources_unlink_page(sint32 page_id, uint32 group)
{
    uint32 mode = page_id >> 15;
    uint32 resource_idx;

    FUNCTION_MARKER(0x800326BC, "SLUS_010.53");
    for (resource_idx = 0; resource_idx < 12; ++resource_idx)
    {
        SCENE_RESOURCE *resource = scene_state.resources + 12 * group + resource_idx;
        uint32 page_idx;
        for (page_idx = 0; page_idx < 2; ++page_idx)
        {
            RESOURCE_PAGE **page_ref = resource->page_refs[mode != 0] + page_idx;
            RESOURCE_PAGE *page = *page_ref;
            if (page != 0 && page->resource_id == (uint32)page_id)
            {
                unbind_materials(resource, mode);
                *page_ref = 0;
            }
        }
    }
    return 1;
}

static sint32 bind_pages(SCENE_RESOURCE *resource, uint32 high_page, uint32 player_idx)
{
    RESOURCE_PAGE_BINDING *bindings;
    sint32 binding_count;
    uint32 *page_ids;
    uint32 page_id_idx;
    sint32 transfer_result = 0;

    FUNCTION_MARKER(0x80032F78, "SLUS_010.53");
    if (high_page == 0 && (resource->group_flags & 0x22222222) == 0)
        return 1;
    bindings = high_page != 0 ? resource_page_state.high[player_idx] : resource_page_state.low[player_idx];
    binding_count = (high_page != 0 ? resource_page_state.page_count[RESOURCE_PAGE_HIGH_IDS] : resource_page_state.page_count[RESOURCE_PAGE_LOW_IDS]);
    page_ids = resource->page_ids[high_page != 0];
    for (page_id_idx = 0; page_id_idx < 2; ++page_id_idx)
    {
        uint32 resource_id = page_ids[page_id_idx];
        sint32 binding_idx;
        uint32 page_idx;
        RESOURCE_PAGE *cached_page;
        sint32 binding_scan_idx;
        uint32 already_bound = 0;
        if (resource_id == 0xFFFFFFFF)
            continue;
        for (binding_scan_idx = 0; binding_scan_idx < binding_count; ++binding_scan_idx)
        {
            if (bindings[binding_scan_idx].resource_id == resource_id)
                already_bound = 1;
        }
        if (already_bound != 0)
            continue;
        binding_idx = resource_page_choose_binding(high_page, player_idx);
        if (binding_idx < 0)
            return -1;
        page_idx = resource_page_find_idx(resource_id, player_idx);
        if (page_idx == 0xFFFFFFFF)
            return -1;
        cached_page = resource_page_state.records + page_idx;
        if (cached_page->buffers[0] == 0 || high_page == 0 && cached_page->buffers[1] == 0)
            return -1;
        {
            uint32 replaced_resource_id = bindings[binding_idx].resource_id;
            if (replaced_resource_id != 0xFFFFFFFF)
            {
                uint32 replaced_page_idx = resource_page_find_idx(replaced_resource_id, player_idx);
                if (replaced_page_idx != 0xFFFFFFFF)
                    transfer_result = resource_page_evict_binding(binding_idx, high_page, replaced_page_idx, player_idx);
            }
        }
        bindings[binding_idx].resource_id = resource_id;
        resource_page_bind(binding_idx, page_idx, high_page, player_idx);
        if (transfer_result < 0)
            resource_page_restore_parked(high_page, player_idx);
    }
    return 1;
}

uint32 scene_resources_bind_selected_pages(uint32 group)
{
    sint32 entry;
    sint32 active;
    uint32 *list = scene_state.selection.indices[group];

    FUNCTION_MARKER(0x80032D24, "SLUS_010.53");
    active = 0;
    for (entry = 0; entry < ((sint32)scene_state.selection.selected_count[group]); ++entry)
    {
        sint32 object_index = (*(list + (uint32)entry));
        SCENE_RESOURCE *object;
        uint32 flags;

        if (object_index == -1)
            continue;
        object = scene_state.resources + (uint32)object_index;
        flags = object->group_flags;
        if ((flags & 0x22222222) == 0)
            continue;
        if (active < 4)
        {
            if (bind_pages(object, 0, group) == -1)
                object->group_flags = flags & 0xDDDDDDDD;
            ++active;
        }
        else
        {
            object->group_flags = flags & 0xDDDDDDDD;
        }
    }

    active = 0;
    for (entry = 0; entry < ((sint32)scene_state.selection.selected_count[group]); ++entry)
    {
        uint32 *list_entry = list + (uint32)entry;
        sint32 object_index;

        if (active >= 6)
        {
            (void)DEBUG_PRINTF("ERROR:Number of patches in PTX exceeds Maximum\n");
            continue;
        }
        object_index = (*list_entry);
        if (object_index == -1)
            continue;
        if (bind_pages(scene_state.resources + (uint32)object_index, 1, group) == -1)
            *list_entry = 0xFFFFFFFF;
        ++active;
    }

    for (active = 0; active < 2; ++active)
    {
        uint32 channel = resource_page_find_binding(active, 0xFFFFFFFF, group);

        if (channel != 0xFFFFFFFF)
        {
            sint32 slot = resource_page_find_unbound_idx(active, group);

            if (slot != -1)
                (void)resource_page_bind(channel, slot, active, group);
        }
    }
    return 1;
}

uint32 scene_resources_bind_materials(uint32 mode, uint32 group)
{
    FUNCTION_MARKER(0x800333F4, "SLUS_010.53");
    uint32 resource_idx = 12 * group;
    sint32 resource_end_idx = resource_idx + 12;
    SCENE_RESOURCE *resource = scene_state.resources + resource_idx;
    while (((sint32)resource_idx) < resource_end_idx)
    {
        bind_materials(resource, mode, group);
        ++resource_idx;
        ++resource;
    }
    return 0;
}

uint32 scene_resources_link_page(RESOURCE_PAGE *page, uint32 mode, uint32 group)
{
    FUNCTION_MARKER(0x800324CC, "SLUS_010.53");
    uint32 resource_idx = 12 * group;
    sint32 resource_end_idx = resource_idx + 12;
    uint32 page_idx;
    SCENE_RESOURCE *resource = scene_state.resources + resource_idx;
    if (((sint32)resource_idx) >= resource_end_idx)
        return 0x800E0000;
    do
    {
        for (page_idx = 0; page_idx < 2; ++page_idx)
        {
            if (resource->page_ids[mode != 0][page_idx] == page->resource_id)
                resource->page_refs[mode != 0][page_idx] = page;
        }
        ++resource_idx;
        ++resource;
    } while (((sint32)resource_idx) < resource_end_idx);
    return 0;
}

static uint32 point_inside_polygon(const sint32 point[3], const VEC3 *vertices, uint32 vertex_count, uint32 normal_axis)
{
    uint32 u_axis = normal_axis + 1;
    uint32 v_axis;
    uint32 prev_vertex_idx = vertex_count - 1;
    uint32 vertex_idx;
    sint32 prev_u;
    FUNCTION_MARKER(0x800B6E08, "RASHCDG.BIN");
    u_axis = (sint32)u_axis < 3 ? u_axis : 0;
    v_axis = u_axis + 1;
    v_axis = (sint32)v_axis < 3 ? v_axis : 0;
    if ((sint32)vertex_count <= 0)
        return 1;
    for (vertex_idx = 0; (sint32)vertex_idx < (sint32)vertex_count; ++vertex_idx)
    {
        prev_u = vertices[prev_vertex_idx].values[u_axis];
        if ((sint32)(((uint32)fixed_mul((vertices[vertex_idx].values[v_axis] - vertices[prev_vertex_idx].values[v_axis]), (point[u_axis] - prev_u))) - ((uint32)fixed_mul((vertices[vertex_idx].values[u_axis] - prev_u), (point[v_axis] - vertices[prev_vertex_idx].values[v_axis])))) >= 0)
            return 0;
        prev_vertex_idx = vertex_idx;
    }
    return 1;
}

static uint32 build_normal(const VEC3 *vertices, uint32 vertex_count, sint16 normal_out[3])
{
    VEC3 normal_sum = {.values = {0}};
    uint32 vertex_idx = 0;
    uint32 axis;
    uint32 u_axis;
    uint32 v_axis;
    sint32 sign_mask;
    uint32 needs_rescale;
    FUNCTION_MARKER(0x800B6844, "RASHCDG.BIN");
    if ((sint32)(vertex_count - 1) > 0)
    {
        do
        {
            for (axis = 0; axis < 3; ++axis)
            {
                u_axis = (axis + 1) % 3;
                v_axis = (axis + 2) % 3;
                normal_sum.values[axis] += (uint32)fixed_mul((vertices[vertex_idx].values[u_axis] - vertices[vertex_idx + 1].values[u_axis]), (vertices[vertex_idx].values[v_axis] + vertices[vertex_idx + 1].values[v_axis]));
            }
            ++vertex_idx;
        } while ((sint32)vertex_idx < (sint32)(vertex_count - 1));
    }
    for (axis = 0; axis < 3; ++axis)
    {
        u_axis = (axis + 1) % 3;
        v_axis = (axis + 2) % 3;
        normal_sum.values[axis] += (uint32)fixed_mul((vertices[vertex_idx].values[u_axis] - vertices[0].values[u_axis]), (vertices[vertex_idx].values[v_axis] + vertices[0].values[v_axis]));
    }
    for (;;)
    {
        needs_rescale = 0;
        for (axis = 0; axis < 3; ++axis)
        {
            sign_mask = normal_sum.values[axis] >> 31;
            if ((sint32)(normal_sum.values[axis] + (uint32)sign_mask ^ sign_mask) > 0x5A8000)
                needs_rescale = 1;
        }
        if (!needs_rescale)
            break;
        normal_sum.x >>= 1;
        normal_sum.y >>= 1;
        normal_sum.z >>= 1;
    }
    vector3_normalize_wide(normal_sum.values);
    for (axis = 0; axis < 3; ++axis)
    {
        normal_out[axis] = (uint16)(normal_sum.values[axis] >> 4);
    }
    return normal_sum.z >> 4;
}

static uint32 find_surface_hull(const sint32 position[3], const sint16 direction[3], SCENE_SURFACE_HULL *hull, sint32 origin[3], uint32 *selection)
{
    uint32 bank, end, slot, attempt, group, tries, count, i, j;
    VEC3 query_point;
    VEC3 hull_vertices[6];
    sint32 xz_min[2], xz_max[2];
    uint32 start;
    uint32 index;
    sint32 best;
    uint32 chosen;
    uint32 x;
    uint32 z;
    uint32 sign;
    sint32 distance;
    VEC3 edge, normal;
    uint32 dot, cross, offset, upper;
    SCENE_RESOURCE *handle;
    const SCENE_MODEL_HEADER *header;
    SCENE_VERTEX_INDICES indices;
    const SCENE_FACE_GROUP *entry;
    SCENE_FACE_PAYLOAD base;
    FUNCTION_MARKER(0x800A8498, "RASHCDG.BIN");
    bank = (*selection & 0x80000000) ? 12 : 0;
    end = bank + 12;
    slot = *selection & 63;
    for (attempt = bank; attempt < end; ++attempt, ++slot)
    {
        if (slot < bank || slot >= end)
            slot = bank;
        handle = scene_state.resources + slot;
        if (handle->resource_id == UINT32_MAX)
            continue;
        header = handle->model;
        hull->vertices = handle->vertex_buffer;
        header = handle->model;
        indices = handle->vertex_indices;
        origin[0] = header->origin_le[0] << 10;
        origin[1] = handle->model->origin_le[1] << 10;
        origin[2] = handle->model->origin_le[2] << 10;
        for (i = 0; i < 3; ++i)
        {
            query_point.values[i] = position[i] - (uint32)origin[i];
        }
        group = *selection >> 6 & 7;
        header = handle->model;
        for (tries = 0; tries < header->road_group_count_le; ++tries, ++group)
        {
            if (group >= header->road_group_count_le)
                group = 0;
            start = ((sint16)scene_vertex_index_span(&indices, group + 1, 1)->index_le);
            count = ((sint16)scene_vertex_index_span(&indices, group + 2, 1)->index_le) - start;
            xz_min[0] = xz_min[1] = 0x3FFF0000;
            xz_max[0] = xz_max[1] = 0xC0010000;
            /* TODO Retain the existing bound check until malformed hull handling is resolved */
            XASSERT(!((sint32)count > 6 || (sint32)count > 0 && count & 1));

            for (i = 0; (sint32)i < (sint32)count; ++i)
            {
                index = ((sint16)scene_vertex_index_span(&indices, ((sint16)scene_vertex_index_span(&indices, group + 1, 1)->index_le) + i, 1)->index_le);
                for (j = 0; j < 3; ++j)
                {
                    hull_vertices[count - 1 - i].values[j] = (uint32)(sint16)scene_vertex_span(&hull->vertices, index, 1)->coord_le[j] << 10;
                }
                for (j = 0; j < 2; ++j)
                {
                    sint32 bound_coord = hull_vertices[count - 1 - i].values[2 * j];
                    if (bound_coord < xz_min[j])
                        xz_min[j] = bound_coord;
                    if (bound_coord > xz_max[j])
                        xz_max[j] = bound_coord;
                }
            }
            if (query_point.x >= xz_min[0] && query_point.x <= xz_max[0] && query_point.z >= xz_min[1] && query_point.z <= xz_max[1] && point_inside_polygon(query_point.values, hull_vertices, count, 1))
            {
                *selection = *selection & 0xFFFFF800 | slot | group << 6;
                chosen = 0;
                best = 0x3FFF0000;
                for (i = 0; i < count; i += 2)
                {
                    x = query_point.x - (hull_vertices[i].x + hull_vertices[i + 1].x) / 2;
                    sign = (sint32)x >> 31;
                    x = x + sign ^ sign;
                    z = query_point.z - (hull_vertices[i].z + hull_vertices[i + 1].z) / 2;
                    sign = (sint32)z >> 31;
                    z = z + sign ^ sign;
                    if ((sint32)x < (sint32)z)
                    {
                        uint32 swap_distance = x;
                        x = z;
                        z = swap_distance;
                    }
                    sint32 weighted_minor_distance = z + ((sint32)z >> 1);
                    distance = x - ((sint32)x >> 5) - ((sint32)x >> 7) + (weighted_minor_distance >> 2) + (weighted_minor_distance >> 6);
                    if (distance < best)
                    {
                        chosen = (sint32)(count - i - 1) / 2;
                        best = distance;
                    }
                }
                *selection |= chosen << 9;
                index = count - 2 * chosen;
                for (i = 0; i < 3; ++i)
                {
                    edge.values[i] = ((hull_vertices[index - 2].values[i] - hull_vertices[index - 1].values[i]) / 4);
                    normal.values[i] = direction[i] * 16;
                }
                dot = 0;
                dot += (uint32)((uint64)((sint64)edge.x * normal.x) >> 16);
                dot += (uint32)((uint64)((sint64)edge.y * normal.y) >> 16);
                dot += (uint32)((uint64)((sint64)edge.z * normal.z) >> 16);
                cross = (uint32)((uint64)((sint64)edge.z * normal.x) >> 16);
                cross -= (uint32)((uint64)((sint64)edge.x * normal.z) >> 16);
                uint32 selection_bits = *selection;
                if ((sint32)cross < 0)
                    selection_bits |= 0x2000;
                *selection = selection_bits | (sint32)dot >> 31 & 0x1000;
                upper = 0;
                if (*selection & 0x800)
                {
                    header = handle->model;
                    base = handle->low_faces;
                    if (base.allocation)
                    {
                        entry = scene_face_group(&handle->face_groups, header->base_group_count_le + header->road_group_count_le + group);
                        hull->faces = base;
                        hull->face_offset = entry->packet_offset_le;
                        upper = 1;
                    }
                }
                if (!upper)
                {
                    if (!handle->high_faces.allocation)
                        goto missing;
                    *selection &= 0xFFFFF7FF;
                    header = handle->model;
                    entry = scene_face_group(&handle->face_groups, header->base_group_count_le + group);
                    hull->face_offset = entry->packet_offset_le;
                    base = handle->high_faces;
                    hull->faces = base;
                }
                header = handle->model;
                offset = header->base_group_count_le;
                if (upper)
                    offset += header->road_group_count_le;
                entry = scene_face_group(&handle->face_groups, offset + group);
                return entry->triangle_count_le | entry->quad_count_le << 16;
            }
            header = handle->model;
        }
    }
missing:
    *selection = 0;
    return 0;
}

uint32 scene_render_surface_hull(const ACTOR_SPATIAL *spatial, const sint32 position[3], uint32 player, SCENE_SURFACE_HULL *hull, sint32 origin[3])
{
    XASSERT(spatial && position && hull && origin && player < 2);
    uint32 selection = (uint32)spatial->collision.surface_result & 0x7ffu;
    if (player)
        selection |= 0x80000000u;
    return find_surface_hull(position, spatial->direction.values, hull, origin, &selection);
}

uint32 scene_query_surface_contact(ACTOR_SPATIAL *spatial, const uint32 view_distance[2], const sint32 position[3], sint32 output[3], sint16 normal_out[3], uint32 prior)
{
    SCENE_SURFACE_HULL hull = {0};
    SCENE_CONTACT_TABLE contacts;
    const SCENE_FACE_HEADER *face;
    VEC3 origin;
    uint32 selection = prior & 0x7ff;
    sint32 distance;
    uint32 reply;
    VEC3 query_point;
    VEC3 face_vertices[4];
    uint32 table;
    uint32 offset;
    uint32 same;
    uint32 i;
    uint32 j;
    uint32 category;
    uint32 index;
    uint32 last;
    uint32 finish;
    uint32 step;
    uint32 group_step;
    sint32 limit;
    uint32 iterations = 0;
    uint32 status;
    sint32 xz_min[2], xz_max[2];
    uint32 quad, face_index, small, contact_vertex_idx, normal_vertex_idx = 0;
    uint8 ranges[6];
    FUNCTION_MARKER(0x800A7BF8, "RASHCDG.BIN");
    XASSERT(spatial && view_distance);

    distance = view_distance[0];
    if (!position)
        position = spatial->position.values;
    if (cur_session->player_count >= 2 && (sint32)view_distance[1] < distance)
    {
        distance = view_distance[1];
        selection |= 0x80000000;
    }
    if (distance < 1280)
        selection |= 0x800;
    reply = find_surface_hull(position, spatial->direction.values, &hull, origin.values, &selection);
    selection &= 0x7fffffff;
    if (!reply)
        return 0xffffffff;
    for (i = 0; i < 3; ++i)
    {
        query_point.values[i] = position[i] - origin.values[i];
    }
    same = ((selection ^ prior) & 0xfff) == 0;
    offset = same ? (prior >> 14 & 1023) : 0xffffffff;
    contacts = scene_state.resources[selection & 63].contacts;
    table = 0;
    if (offset >= 512)
    {
        uint32 group_count = scene_contact_byte(&contacts, table + (selection >> 11 & 1));
        offset = 2;
        for (i = 0; i < group_count; ++i)
        {
            uint32 contact_key = scene_contact_byte(&contacts, table + offset);
            if (contact_key >> 7 == (selection >> 11 & 1) && (contact_key >> 4 & 7) == (selection >> 6 & 7) && (contact_key >> 2 & 3) == (selection >> 9 & 3))
                break;
            offset += 2 + scene_contact_byte(&contacts, table + offset + 1);
        }
        if (i == group_count)
            return 0xffffffff;
    }
    table += offset;
    uint32 contact_count = scene_contact_byte(&contacts, table + 1);
    if (!contact_count)
        return offset << 14 | selection & 0xfff | 0xff000000;
    index = prior >> 24 & 127;
    category = prior >> 12 & 3;
    ranges[0] = 2;
    ranges[1] = (uint8)(contact_count + 1);
    ranges[2] = (uint8)(contact_count + 4);
    uint32 range_boundary = ranges[2] + scene_contact_byte(&contacts, table + ranges[2] - 1);
    ranges[3] = (uint8)(range_boundary - 1);
    ranges[4] = (uint8)(range_boundary + 2);
    ranges[5] = (uint8)(ranges[4] + (scene_contact_byte(&contacts, table + ranges[4] - 1) & (0 - (selection >> 11 & 1))) - 1);
    step = 1 - (selection >> 11 & 2);
    group_step = 1 - (selection >> 12 & 2);
    if (category == 3 || ranges[2 * category + 1] < ranges[2 * category])
        category = 0;
    if (!same || index == 127 || index < 2)
        index = ranges[2 * category + (step >> 31)];
    last = ranges[2 * category + (((sint32)step) < 0 ? step + 1 : step)];
    finish = group_step == 1 ? (selection >> 11 & 1) + 1 : 0;
    while (finish && ranges[2 * finish + 1] < ranges[2 * finish])
    {
        --finish;
    }
    limit = ranges[1] - ranges[0] + ranges[3] - ranges[2] + ((0 - (selection >> 11 & 1)) & ranges[5] - ranges[4] + 1) + 2;
    do
    {
        xz_min[0] = xz_min[1] = 0x3fff0000;
        xz_max[0] = xz_max[1] = 0xc0010000;
        face_index = scene_contact_byte(&contacts, table + index);
        small = reply & 65535;
        quad = face_index >= small;
        face_index -= quad ? small : 0;
        face = scene_face_record(&hull.faces, hull.face_offset + 20 * (quad ? small : face_index) + (quad ? 24 * face_index : 0), quad);
        uint32 vertex_count = 3 + quad;
        for (i = 0; i < vertex_count; ++i)
        {
            for (j = 0; j < 3; ++j)
            {
                face_vertices[i].values[j] = (uint32)(sint16)scene_vertex_span(&hull.vertices, (quad ? ((const SCENE_QUAD *)face)->indices_le[i] : ((const SCENE_TRIANGLE *)face)->indices_le[i]), 1)->coord_le[j] << 10;
            }
            for (j = 0; j < 2; ++j)
            {
                sint32 bound_coord = face_vertices[i].values[2 * j];
                if (bound_coord < xz_min[j])
                    xz_min[j] = bound_coord;
                if (bound_coord > xz_max[j])
                    xz_max[j] = bound_coord;
            }
        }
        if (query_point.x >= xz_min[0] && query_point.x <= xz_max[0] && query_point.z >= xz_min[1] && query_point.z <= xz_max[1] && point_inside_polygon(query_point.values, face_vertices, vertex_count, 1))
        {
            normal_vertex_idx = 0;
            contact_vertex_idx = 0;
            if (quad)
            {
                contact_vertex_idx = 1;
                if (point_inside_polygon(query_point.values, face_vertices + 1, 3, 1))
                    normal_vertex_idx = 1;
                else
                {
                    face_vertices[2].x = face_vertices[3].x;
                    face_vertices[2].y = face_vertices[3].y;
                    face_vertices[2].z = face_vertices[3].z;
                }
            }
            build_normal(face_vertices + normal_vertex_idx, 3, normal_out);
            {
                uint16 nx = normal_out[0], nz = normal_out[2], ny;
                normal_out[0] = (uint16)-nx;
                ny = normal_out[1];
                normal_out[2] = (uint16)-nz;
                normal_out[1] = (uint16)-ny;
            }
            for (i = 0; i < 3; ++i)
            {
                output[i] = face_vertices[contact_vertex_idx].values[i] + origin.values[i];
            }
            spatial->collision.material = (uint8)(face->flags_half_le[1] >> 12);
            status = 2;
        }
        else
        {
            status = 0;
            if (index == last)
            {
                if (category == finish)
                    status = 1;
                else
                {
                    category += group_step;
                    uint32 range_idx = 2 * category + (step >> 31);
                    index = ranges[range_idx];
                    last = ranges[range_idx + step];
                }
            }
            else
                index += step;
        }
        ++iterations;
        if (limit < ((sint32)iterations))
            break;
    } while (!status);
    if (status == 2)
        return index << 24 | offset << 14 | category << 12 | selection & 0xfff;
    return ((0 - status) & (offset << 14 | selection & 0xfff | 0xff000000) + 1) - 1;
}
