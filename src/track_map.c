#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#include "track_map.h"
#include "actors.h"
#include "session.h"
#include "resource_io.h"
#include "resource_stream.h"
#include "race.h"
#include "ambient_actors.h"
#include "arena_actors.h"
#include "camera.h"
#include "passing_actors.h"
#include "rider.h"
#include "rider_body.h"
#include "xport.h"
#include "road_route.h"
#include "common.h"

RACE_LAYOUT_STATE race_layout;

typedef struct RACE_LAYOUT_TEXT
{
    const uint8 *data;
    uint32 bytes;
} RACE_LAYOUT_TEXT;

static int read_line(uint8 output[129], const uint8 *source, uint32 bytes);
static const uint8 *parse_integer(const uint8 *source, sint32 *value_out);
static const uint8 *read_token(const uint8 *source, uint8 *output);
static const uint8 *parse_field_integer(const uint8 *guard, const uint8 *source, uint32 delimiter, sint32 *value_out);
static sint32 count_courses(RACE_LAYOUT_TEXT source);
static uint32 find_course(RACE_LAYOUT_TEXT source, sint32 requested_course_id, RACE_LAYOUT_TEXT *output);
static RACE_LAYOUT_TEXT parse_settings(RACE_LAYOUT_TEXT source);
static void resolve_link(RACE_INTERSECTION_LINK *entry);
static void parse_position(RACE_CHECKPOINT_POSITION *position, const uint8 *guard, const uint8 *line);
static void parse_checker(RACE_CHECKER *checker, const uint8 *guard, const uint8 *line);
static void race_layout_parse(RACE_LAYOUT_TEXT source);

static int read_line(uint8 output[129], const uint8 *source, uint32 bytes)
{
    uint32 length = 0;
    uint32 copied;

    FUNCTION_MARKER(0x80064084, "RASHCDI.BIN");
    if (!bytes || !source[0])
        return 0;
    while (length < bytes && length < 127 && source[length] && source[length] != '\r' && source[length] != '\n')
    {
        ++length;
    }
    copied = length < bytes ? length + 1 : length;
    memcpy(output, source, copied);
    output[copied] = 0;
    return 1;
}

static const uint8 *parse_integer(const uint8 *source, sint32 *value_out)
{
    sint32 parsed_integer;
    uint32 character;
    const uint8 *cursor;
    FUNCTION_MARKER(0x80064144, "RASHCDI.BIN");
    if (!source || !value_out)
        return NULL;
    parsed_integer = atoi((const char *)source);
    *value_out = parsed_integer;
    if (!parsed_integer && !strchr((const char *)source, '0'))
        return NULL;
    cursor = source;
    character = *cursor++;
    if (character - 48 >= 10)
    {
        --cursor;
        while (character != 45 && character - 48 >= 10)
        {
            character = *++cursor;
            if (!character)
                return NULL;
        }
        ++cursor;
    }
    while ((uint32)*cursor - 48 < 10)
    {
        ++cursor;
    }
    return cursor;
}

static const uint8 *read_token(const uint8 *source, uint8 *output)
{
    const uint8 *begin;
    const uint8 *end;
    uintptr length;
    FUNCTION_MARKER(0x800643B4, "RASHCDI.BIN");
    if (!source || !*source)
        return NULL;
    begin = source;
    while (*begin == 13 || *begin == 9 || *begin == 32)
    {
        ++begin;
    }
    if (!*begin)
        return NULL;
    end = begin + 1;
    while (*end && *end != 13 && *end != 9 && *end != 32)
    {
        ++end;
    }
    length = (uintptr)(end - begin);
    strncpy((char *)output, (const char *)begin, length);
    output[length] = 0;
    return end + 1;
}

static const uint8 *parse_field_integer(const uint8 *guard, const uint8 *source, uint32 delimiter, sint32 *value_out)
{
    const uint8 *cursor;
    FUNCTION_MARKER(0x80069B10, "RASHCDI.BIN");
    if (!value_out)
        return guard;
    *value_out = 0;
    if (!guard)
        return NULL;
    if (!source)
        return guard;
    cursor = source;
    if (delimiter & 255)
    {
        cursor = (const uint8 *)strchr((const char *)source, delimiter & 255);
        if (!cursor)
            return NULL;
        ++cursor;
    }
    parse_integer(cursor, value_out);
    return cursor;
}

static sint32 count_courses(RACE_LAYOUT_TEXT source)
{
    uint8 line[129];
    uint8 token[129];
    const uint8 *delimiter;
    uint32 cursor = 0;
    sint32 course_count = 0;
    FUNCTION_MARKER(0x80069B8C, "RASHCDI.BIN");
    if (!source.bytes)
        return course_count;
    do
    {
        if (!read_line(line, source.data + cursor, source.bytes - cursor))
            break;
        token[0] = 0;
        read_token(line, token);
        if (!strncmp((const char *)token, "[NUM_ENTRIES]", 13))
        {
            delimiter = (const uint8 *)strchr((const char *)line, '=');
            if (delimiter)
            {
                parse_integer(delimiter + 1, &course_count);
                return course_count;
            }
        }
        cursor += (uint32)strlen((const char *)line) + 1;
    } while (cursor < source.bytes);
    return course_count;
}

static uint32 find_course(RACE_LAYOUT_TEXT source, sint32 requested_course_id, RACE_LAYOUT_TEXT *output)
{
    uint8 line[129];
    uint8 token[129];
    const uint8 *value_cursor;
    uint32 cursor = 0;
    uint32 begin = UINT32_MAX;
    uint32 end = 0;
    uint32 selected = 0;
    sint32 course_id;
    FUNCTION_MARKER(0x80069C60, "RASHCDI.BIN");
    if (source.bytes)
        do
        {
            if (!read_line(line, source.data + cursor, source.bytes - cursor))
                break;
            token[0] = 0;
            value_cursor = read_token(line, token);
            if (!strncmp((const char *)token, "[BEGIN]", 7))
                begin = cursor;
            else if (!strncmp((const char *)token, "[RACEID]", 8))
            {
                parse_field_integer(value_cursor, line, '=', &course_id);
                if (course_id == requested_course_id)
                    selected = 1;
            }
            else if (!strncmp((const char *)token, "[END]", 5) && selected)
            {
                end = cursor;
                break;
            }
            cursor += (uint32)strlen((const char *)line) + 1;
        } while (cursor < source.bytes);
    if (begin == UINT32_MAX || !end)
        return 0;
    output->data = source.data + begin;
    output->bytes = end - begin;
    return 1;
}

void race_layout_release_intersections(void)
{
    if (race_layout.intersections)
        actor_spatial_clear_layout_intersections();
    free(race_layout.intersections);
    race_layout.intersections = NULL;
}

uint32 road_intersection_id(ROAD_INTERSECTION_REFERENCE intersection)
{
    const RACE_INTERSECTION *record = intersection.record;
    XASSERT(record);

    return record->id;
}

uint32 road_intersection_base_distance(ROAD_INTERSECTION_REFERENCE intersection)
{
    const RACE_INTERSECTION *record = intersection.record;
    XASSERT(record);

    return record->base_distance;
}

uint32 road_intersection_junction_distance(ROAD_INTERSECTION_REFERENCE intersection)
{
    const RACE_INTERSECTION *record = intersection.record;
    XASSERT(record);

    return record->junction_distance;
}

uint32 road_intersection_road_count(ROAD_INTERSECTION_REFERENCE intersection)
{
    const RACE_INTERSECTION *record = intersection.record;
    XASSERT(record);

    return record->road_count;
}

uint32 road_intersection_road(ROAD_INTERSECTION_REFERENCE intersection, uint32 index)
{
    const RACE_INTERSECTION *record = intersection.record;
    XASSERT(record);

    return index < 4 ? record->roads[index] : UINT32_MAX;
}

uint32 road_intersection_connection(ROAD_INTERSECTION_REFERENCE intersection, uint32 index)
{
    const RACE_INTERSECTION *record = intersection.record;
    XASSERT(record);

    return index < 4 ? record->connections[index] : UINT32_MAX;
}

uint16 road_intersection_members(ROAD_INTERSECTION_REFERENCE intersection)
{
    const RACE_INTERSECTION *record = intersection.record;
    XASSERT(record);

    return record->member_mask;
}

void road_intersection_set_members(ROAD_INTERSECTION_REFERENCE intersection, uint16 members)
{
    RACE_INTERSECTION *record = intersection.record;
    XASSERT(record);

    record->member_mask = members;
}

static RACE_LAYOUT_TEXT parse_settings(RACE_LAYOUT_TEXT source)
{
    uint8 line[129];
    uint8 token[129];
    const uint8 *value_cursor;
    uint32 cursor = 0;
    uint16 *setting_field;
    sint32 course_count;
    sint32 setting_value;
    FUNCTION_MARKER(0x80069DEC, "RASHCDI.BIN");
    race_layout_release_intersections();
    race_layout = (RACE_LAYOUT_STATE){0};
    course_count = count_courses(source);
    race_layout.course_count = (uint16)course_count;
    if ((sint32)((uint32)course_count << 16) > 0)
        find_course(source, cur_session->course_id, &source);
    if (!source.bytes)
        return source;
    do
    {
        if (!read_line(line, source.data + cursor, source.bytes - cursor))
            break;
        token[0] = 0;
        value_cursor = read_token(line, token);
        if (!strncmp((const char *)token, "[RACEINTS]", 10))
            setting_field = &race_layout.intersection_count;
        else if (!strncmp((const char *)token, "[VEHICLE_DEFAULT_DENSITY]", 25))
            setting_field = &race_layout.vehicle_density;
        else if (!strncmp((const char *)token, "[VEHICLE_DEFAULT_RATE]", 22))
            setting_field = &race_layout.vehicle_rate;
        else if (!strncmp((const char *)token, "[REACTIVE_DEFAULT_DENSITY]", 26))
            setting_field = &race_layout.reactive_density;
        else if (!strncmp((const char *)token, "[REACTIVE_DEFAULT_RATE]", 23))
            setting_field = &race_layout.reactive_rate;
        else
            setting_field = NULL;
        if (setting_field)
        {
            parse_field_integer(value_cursor, line, '=', &setting_value);
            *setting_field = (uint16)setting_value;
        }
        cursor += (uint32)strlen((const char *)line) + 1;
    } while (cursor < source.bytes);
    return source;
}

static void resolve_link(RACE_INTERSECTION_LINK *entry)
{
    const RESOURCE_GRAPH_ROAD *record;
    FUNCTION_MARKER(0x8006A014, "RASHCDI.BIN");
    if ((sint16)race_layout.intersection_count == -1 || entry->road == UINT32_MAX)
        return;
    record = resource_graph_find_road(entry->road);
    entry->length = (record->length >> 6) << 16;
    entry->previous_junction = -1;
    entry->next_junction = -1;
    if (resource_graph_find_junction(record->junctions[0]))
        entry->previous_junction = (sint16)record->junctions[0];
    if (resource_graph_find_junction(record->junctions[1]))
        entry->next_junction = (sint16)record->junctions[1];
}

static void parse_position(RACE_CHECKPOINT_POSITION *position, const uint8 *guard, const uint8 *line)
{
    sint32 route_id, progress_units, direction, link_id;

    guard = parse_field_integer(guard, line, '=', &route_id);
    position->route = route_id;
    guard = parse_field_integer(guard, guard, ' ', &progress_units);
    position->progress = (uint32)progress_units << 16;
    guard = parse_field_integer(guard, guard, ' ', &direction);
    position->direction = direction;
    parse_field_integer(guard, guard, ' ', &link_id);
    position->link = link_id;
}

static void parse_checker(RACE_CHECKER *checker, const uint8 *guard, const uint8 *line)
{
    sint32 resource_id, row, quad;

    guard = parse_field_integer(guard, line, '=', &resource_id);
    checker->resource_id = resource_id;
    guard = parse_field_integer(guard, guard, ' ', &row);
    checker->row = row;
    parse_field_integer(guard, guard, ' ', &quad);
    checker->quad = quad;
}

void race_layout_select_checker(uint32 resource_id)
{
    if (!race_layout.checkers_live)
        return;
    if (resource_id == race_layout.start_checker.resource_id)
        race_layout.selected_checker = &race_layout.start_checker;
    else if (race_layout.has_finish && resource_id == race_layout.finish_checker.resource_id)
        race_layout.selected_checker = &race_layout.finish_checker;
}

static void race_layout_parse(RACE_LAYOUT_TEXT source)
{
    const RACE_CHECKPOINT_POSITION initial_position = {UINT32_MAX, UINT32_MAX, -1, UINT32_MAX};
    RACE_CHECKPOINT_POSITION *start = &race_layout.start;
    uint8 line[129];
    uint8 token[129];
    const uint8 *value_cursor;
    uint32 cursor = 0;
    uint32 row = 0;
    uint32 index;
    uint32 list_cursor;
    const RACE_INTERSECTION empty_record = {
        .id = UINT32_MAX,
        .roads = {UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX},
        .connections = {UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX},
    };
    sint32 count;
    sint32 remaining = 0;
    sint32 linked_road_id;
    sint32 linked_direction;
    uint32 start_pending = 1;
    uint32 rows_active = 0;
    FUNCTION_MARKER(0x8006A0C8, "RASHCDI.BIN");
    source = parse_settings(source);
    count = ((sint16)race_layout.intersection_count);
    XASSERT(!(count < -1));

    *start = initial_position;
    race_layout.start_checker = (RACE_CHECKER){UINT32_MAX, UINT32_MAX, UINT32_MAX};
    race_layout.checkers_live = 1;
    if (count != -1)
    {
        race_layout.has_finish = 1;
        race_layout.finish = initial_position;
        race_layout.finish_checker = (RACE_CHECKER){UINT32_MAX, UINT32_MAX, UINT32_MAX};
        race_layout.intersections = malloc(((uintptr)count + 1) * sizeof(*race_layout.intersections));
        XASSERT(race_layout.intersections);

        for (index = 0; index <= (uint32)count; ++index)
        {
            race_layout.intersections[index] = empty_record;
        }
    }
    if (!source.bytes)
        return;
    do
    {
        if (!read_line(line, source.data + cursor, source.bytes - cursor))
            return;
        token[0] = 0;
        value_cursor = read_token(line, token);
        if (!strncmp((const char *)token, "[START]", 7))
        {
            if (!start_pending)
                return;
            parse_position(start, value_cursor, line);
            if (count == -1)
                return;
            RACE_INTERSECTION *record = &race_layout.intersections[count];
            record->base_distance = 0xFFFFF000;
            record->junction_distance = 0xFFFFF000;
            record->road_count = 1;
            record->link_count = 1;
            record->links[0] = (RACE_INTERSECTION_LINK){start->route, start->direction, 0, -1, -1};
            resolve_link(&record->links[0]);
            record->roads[0] = start->route;
            record->connections[0] = start->link;
            record->populated = 1;
            start_pending = 0;
        }
        else if (!strncmp((const char *)token, "[FINISH]", 8))
        {
            XASSERT(race_layout.has_finish);

            parse_position(&race_layout.finish, value_cursor, line);
        }
        else if (!strncmp((const char *)token, "[START_CHECKER]", 15))
        {
            parse_checker(&race_layout.start_checker, value_cursor, line);
        }
        else if (!strncmp((const char *)token, "[FINISH_CHECKER]", 16))
        {
            XASSERT(race_layout.has_finish);

            parse_checker(&race_layout.finish_checker, value_cursor, line);
        }
        else if (!strncmp((const char *)token, "[RMAGIC]", 8))
        {
            race_layout.rmagic = 0;
            sint32 rmagic_value;
            parse_field_integer(value_cursor, line, '=', &rmagic_value);
            race_layout.rmagic = rmagic_value;
        }
        else if (!strncmp((const char *)token, "[GMAGIC]", 8))
        {
            sint32 ignored_gmagic;
            parse_field_integer(value_cursor, line, '=', &ignored_gmagic);
        }
        else if (!strncmp((const char *)token, "[RACEINTS]", 10))
        {
            remaining = ((sint16)race_layout.intersection_count);
            rows_active = remaining > 0;
            row = 0;
        }
        else if (rows_active == 1)
        {
            RACE_INTERSECTION *record = &race_layout.intersections[row];
            *record = empty_record;
            sint32 intersection_id;
            value_cursor = parse_field_integer(value_cursor, token, 0, &intersection_id);
            record->id = intersection_id;
            record->populated = 1;
            if (intersection_id == -1)
            {
                record->base_distance = UINT32_MAX;
                record->junction_distance = UINT32_MAX;
                record->road_count = UINT32_MAX;
                record->member_mask = UINT16_MAX;
                rows_active = 0;
            }
            else
            {
                sint32 base_distance;
                value_cursor = parse_field_integer(value_cursor, line, ' ', &base_distance);
                record->base_distance = (uint32)base_distance << 12;
                sint32 junction_distance;
                value_cursor = parse_field_integer(value_cursor, value_cursor, ' ', &junction_distance);
                record->junction_distance = (uint32)junction_distance << 12;
                for (index = 0; index < 4; ++index)
                {
                    value_cursor = parse_field_integer(value_cursor, value_cursor, ' ', &linked_road_id);
                    value_cursor = parse_field_integer(value_cursor, value_cursor, ' ', &linked_direction);
                    if (linked_road_id != -1)
                    {
                        RACE_INTERSECTION_LINK *link = &record->links[record->link_count++];
                        link->road = linked_road_id;
                        link->direction = linked_direction;
                        resolve_link(link);
                    }
                }
                for (index = 0; index < 4; ++index)
                {
                    sint32 road_id;
                    value_cursor = parse_field_integer(value_cursor, value_cursor, ' ', &road_id);
                    if (road_id != -1)
                        record->roads[record->road_count++] = road_id;
                }
                list_cursor = 0;
                for (index = 0; index < 4; ++index)
                {
                    sint32 junction_id;
                    value_cursor = parse_field_integer(value_cursor, value_cursor, ' ', &junction_id);
                    if (junction_id != -1)
                        record->connections[list_cursor++] = junction_id;
                }
                ++row;
                --remaining;
                if (!remaining)
                    rows_active = 0;
            }
        }
        cursor += (uint32)strlen((const char *)line) + 1;
    } while (cursor < source.bytes);
}

static uint32 race_layout_load(const char *prefix)
{
    char path[128];
    uint8 *buffer;
    uint32 capacity;
    uint32 handle;
    sint32 bytes;
    sint32 path_length;
    FUNCTION_MARKER(0x8006A7F8, "RASHCDI.BIN");
    capacity = resource_cache_storage.entry_count << 14;
    XASSERT(!(!prefix || !capacity));

    path_length = snprintf(path, sizeof(path), "%sgrf%1d.txt", prefix, ((sint32)course_asset_players(cur_session)));
    XASSERT(!(path_length < 0 || (uint32)path_length >= sizeof(path)));

    handle = data_file_open_device(path, data_file_service.default_device);
    XASSERT(!((sint32)handle < 0));

    buffer = malloc(capacity);
    if (!buffer)
    {
        data_file_close_handle(handle);
        XASSERT(0);
    }
    bytes = data_file_read_bytes(handle, buffer, capacity);
    data_file_close_handle(handle);
    race_layout_parse((RACE_LAYOUT_TEXT){buffer, bytes > 0 ? (uint32)bytes : 0});
    free(buffer);
    race_results_clear();
    return 1;
}

uint32 race_layout_prepare(const char *prefix)
{
    FUNCTION_MARKER(0x8006AC6C, "RASHCDI.BIN");
    race_layout_load(prefix);
    track_map_init();
    return (track_map_load_resource(prefix) & 255) != 0;
}

void race_layout_release(void)
{
    FUNCTION_MARKER(0x8006A8D0, "RASHCDI.BIN");
    race_layout.selected_checker = NULL;
    race_layout.checkers_live = 0;
    race_layout_release_intersections();
}

int road_intersection_find_link(ROAD_INTERSECTION_REFERENCE intersection, uint32 road, RACE_INTERSECTION_LINK *link)
{
    FUNCTION_MARKER(0x8003B4B0, "SLUS_010.53");
    if ((sint16)race_layout.intersection_count == -1)
        return 0;

    const RACE_INTERSECTION *record = intersection.record;
    if (record)
    {
        for (uint32 i = 0; i < record->link_count; ++i)
        {
            if (record->links[i].road != road)
                continue;
            if (link)
                *link = record->links[i];
            return 1;
        }
        return 0;
    }

    return 0;
}

ROAD_INTERSECTION_REFERENCE road_intersection_find(uint32 id)
{
    FUNCTION_MARKER(0x8003F3B4, "SLUS_010.53");
    if (!race_layout.intersections)
        return (ROAD_INTERSECTION_REFERENCE){0};
    sint32 count = (sint16)race_layout.intersection_count;
    for (sint32 i = 0; i < count; ++i)
    {
        RACE_INTERSECTION *record = &race_layout.intersections[i];
        if (record->populated && record->id == id)
            return (ROAD_INTERSECTION_REFERENCE){.record = record};
    }
    return (ROAD_INTERSECTION_REFERENCE){0};
}

uint32 road_intersection_has_road(ROAD_INTERSECTION_REFERENCE intersection, uint32 road_id)
{
    FUNCTION_MARKER(0x8003F580, "SLUS_010.53");
    sint32 road_count;
    uint32 road_idx;
    if (!road_intersection_present(intersection) || (sint32)road_id < 0)
        return 0;
    road_count = road_intersection_road_count(intersection);
    for (road_idx = 0; ((sint32)road_idx) < road_count; ++road_idx)
    {
        if (road_intersection_road(intersection, road_idx) == road_id)
            return 1;
    }
    return 0;
}

ROAD_INTERSECTION_REFERENCE road_intersection_find_road(uint32 road_id)
{
    FUNCTION_MARKER(0x8003F5D0, "SLUS_010.53");
    if (race_layout.intersections)
    {
        sint32 intersection_count = (sint16)race_layout.intersection_count;
        for (sint32 intersection_idx = 0; intersection_idx <= intersection_count; ++intersection_idx)
        {
            ROAD_INTERSECTION_REFERENCE intersection = {.record = &race_layout.intersections[intersection_idx]};
            if (road_intersection_has_road(intersection, road_id))
                return intersection;
        }
    }
    return (ROAD_INTERSECTION_REFERENCE){0};
}

ROAD_INTERSECTION_REFERENCE road_intersection_find_connected(ROAD_INTERSECTION_REFERENCE origin_intersection, uint32 intersection_id)
{
    FUNCTION_MARKER(0x8003F408, "SLUS_010.53");
    ROAD_INTERSECTION_REFERENCE connected_intersection = {0};
    sint32 road_count;
    uint32 road_idx;
    if ((uint32)((sint16)race_layout.intersection_count) == 0xffffffff)
        return connected_intersection;
    if (!road_intersection_present(origin_intersection) || intersection_id == 0xffffffff)
        return connected_intersection;
    if (road_intersection_id(origin_intersection) == intersection_id)
        return origin_intersection;
    road_count = road_intersection_road_count(origin_intersection);
    for (road_idx = 0; ((sint32)road_idx) < road_count; ++road_idx)
    {
        if (road_intersection_connection(origin_intersection, road_idx) == intersection_id)
        {
            ROAD_INTERSECTION_REFERENCE candidate = road_intersection_find(intersection_id);
            if (road_intersection_present(candidate))
                connected_intersection = candidate;
        }
    }
    return connected_intersection;
}

ROAD_INTERSECTION_REFERENCE road_intersection_find_road_link(uint32 road_id)
{
    FUNCTION_MARKER(0x8003F4D8, "SLUS_010.53");
    if (race_layout.intersections)
    {
        sint32 intersection_count = (sint16)race_layout.intersection_count;
        for (sint32 intersection_idx = 0; intersection_idx < intersection_count; ++intersection_idx)
        {
            ROAD_INTERSECTION_REFERENCE intersection = {.record = &race_layout.intersections[intersection_idx]};
            if (road_intersection_find_link(intersection, road_id, NULL))
                return intersection;
        }
    }
    return (ROAD_INTERSECTION_REFERENCE){0};
}

enum
{
    CHUNK_GRPT = 0x54505247,
    CHUNK_SUBT = 0x54425553,
    CHUNK_SLCT = 0x54434C53,
    CHUNK_XSIH = 0x48495358,
    CHUNK_XSDH = 0x48445358,
    CHUNK_XSAI = 0x49415358,
    CHUNK_DIST = 0x54534944,
    CHUNK_SEG = 0x5F474553,
    CHUNK_BGDT = 0x54444742,
    CHUNK_BSDT = 0x54445342,
    CHUNK_BZDT = 0x54445A42,
    CHUNK_NMBD = 0x44424D4E,
};

typedef struct ROAD_SECTION_HEADER
{
    uint32 tag;
    uint32 bytes;
} ROAD_SECTION_HEADER;

typedef char road_section_header_size[sizeof(ROAD_SECTION_HEADER) == 8 ? 1 : -1];

static void relocate_selection(ACTOR_SPATIAL *spatial, const uint8 *old_data, const uint8 *new_data);
static const void *rebase_borrow(const void *record, uint32 bytes, const uint8 *old_data, const uint8 *new_data);
static void relocate_route(ACTOR_SPATIAL *spatial, const ROAD_BLOCK *new_block, const ROAD_BLOCK *old_block, const uint8 *old_data, const uint8 *new_data);
static void relocate_actor(ACTOR_SPATIAL *spatial, const ROAD_BLOCK *new_block, const ROAD_BLOCK *old_block, const uint8 *old_data, const uint8 *new_data);

static ROAD_BLOCK *road_block_prepare(RESOURCE_CACHE_SLOT *slot, uint32 payload_bytes)
{
    uintptr start = (uintptr)resource_cache_storage.slots;
    uintptr offset = (uintptr)slot - start;
    uint32 cache_idx;
    uint8 *road_file_bytes;
    const ROAD_FILE_HEADER *file;
    int valid = slot && (uintptr)slot >= start && offset < sizeof(resource_cache_storage.slots) && offset % sizeof(*slot) == 0;
    XASSERT(valid);

    cache_idx = (uint32)(offset / sizeof(*slot));
    valid = resource_cache_storage.payload_allocated && resource_cache_storage.payload && cache_idx < resource_cache_storage.entry_count && slot->idx == cache_idx && payload_bytes >= 108 && payload_bytes <= RESOURCE_CACHE_BLOCK_BYTES - 32u && slot->buffer_base == resource_cache_storage.payload + RESOURCE_CACHE_BLOCK_BYTES * cache_idx;
    XASSERT(valid);

    road_file_bytes = slot->buffer_base + 32;
    XASSERT(!((uintptr)road_file_bytes & 3u));

    file = (const ROAD_FILE_HEADER *)road_file_bytes;
    for (uint32 section_idx = 0; section_idx < ROAD_SECTION_COUNT; ++section_idx)
    {
        uint32 seed = section_idx < 8 ? file->section_seeds[section_idx] : file->extended_section_seeds[section_idx - 8];
        XASSERT(seed == 0);
        XASSERT(!(seed));
    }
    slot->road = (ROAD_BLOCK){0};
    slot->road.file = file;
    slot->road.bytes = payload_bytes;
    return &slot->road;
}

const ROAD_INTERVAL_DATA *road_block_interval(const ROAD_BLOCK *block, uint32 index)
{
    int valid = block && block->file && block->intervals && index < block->section_bytes[ROAD_SECTION_INTERVALS] / sizeof(*block->intervals);
    XASSERT(valid);

    return &block->intervals[index];
}

const ROAD_SURFACE_DATA *road_block_surface(const ROAD_BLOCK *block, uint32 index)
{
    int valid = block && block->file && block->surfaces && index < block->section_bytes[ROAD_SECTION_SURFACES] / sizeof(*block->surfaces);
    XASSERT(valid);

    return &block->surfaces[index];
}

const ROAD_GROUP *road_block_group(const ROAD_BLOCK *block, uint32 index)
{
    int valid = block && block->file && block->groups && index < block->section_bytes[ROAD_SECTION_GROUPS] / sizeof(*block->groups);
    XASSERT(valid);

    return &block->groups[index];
}

const ROAD_SUBRECORD *road_block_subrecord(const ROAD_BLOCK *block, uint32 index)
{
    int valid = block && block->file && block->subrecords && index < block->section_bytes[ROAD_SECTION_SUBRECORDS] / sizeof(*block->subrecords);
    XASSERT(valid);

    return &block->subrecords[index];
}

const ROAD_PIECE *road_block_piece(const ROAD_BLOCK *block, uint32 index)
{
    int valid = block && block->file && block->pieces && index < block->section_bytes[ROAD_SECTION_PIECES] / sizeof(*block->pieces);
    XASSERT(valid);

    return &block->pieces[index];
}

const ROAD_DISTANCE *road_block_distance(const ROAD_BLOCK *block, uint32 index)
{
    int valid = block && block->file && block->distances && index < block->section_bytes[ROAD_SECTION_DISTANCES] / sizeof(*block->distances);
    XASSERT(valid);

    return &block->distances[index];
}

uint32 road_block_piece_index(const ROAD_BLOCK *block, const ROAD_PIECE *piece)
{
    uintptr relative;
    int valid = block && block->file && block->pieces && piece;
    XASSERT(valid);

    relative = (uintptr)piece - (uintptr)block->pieces;
    valid = (uintptr)piece >= (uintptr)block->pieces && relative % sizeof(*piece) == 0 && relative / sizeof(*piece) < block->section_bytes[ROAD_SECTION_PIECES] / sizeof(*piece);
    XASSERT(valid);

    return (uint32)(relative / sizeof(*piece));
}

const ROAD_SEGMENT *road_block_segment(const ROAD_BLOCK *block, uint32 index)
{
    int valid = block && block->file && block->segments && index < block->section_bytes[ROAD_SECTION_SEGMENTS] / sizeof(*block->segments);
    XASSERT(valid);

    return &block->segments[index];
}

ROAD_ZONE *road_block_zone(const ROAD_BLOCK *block, uint32 index)
{
    int valid = block && block->file && block->zones && index < block->section_bytes[ROAD_SECTION_BSDT] / sizeof(*block->zones);
    XASSERT(valid);

    return &block->zones[index];
}

const ROAD_SELECTION_RECORD *road_block_selection(const ROAD_BLOCK *block, uint32 index)
{
    int valid = block && block->file && block->selections && index < block->section_bytes[ROAD_SECTION_BZDT] / sizeof(*block->selections);
    XASSERT(valid);

    return &block->selections[index];
}

uint32 road_bind_sections(RESOURCE_CACHE_SLOT *resource, uint32 bytes, uint32 id)
{
    FUNCTION_MARKER(0x8003CFCC, "SLUS_010.53");
    static const uint32 tags[ROAD_SECTION_COUNT] = {
        [ROAD_SECTION_GROUPS] = CHUNK_GRPT,
        [ROAD_SECTION_SUBRECORDS] = CHUNK_SUBT,
        [ROAD_SECTION_PIECES] = CHUNK_SLCT,
        [ROAD_SECTION_INTERVALS] = CHUNK_XSIH,
        [ROAD_SECTION_SURFACES] = CHUNK_XSDH,
        [ROAD_SECTION_AI] = CHUNK_XSAI,
        [ROAD_SECTION_DISTANCES] = CHUNK_DIST,
        [ROAD_SECTION_SEGMENTS] = CHUNK_SEG,
        [ROAD_SECTION_BGDT] = CHUNK_BGDT,
        [ROAD_SECTION_BSDT] = CHUNK_BSDT,
        [ROAD_SECTION_BZDT] = CHUNK_BZDT,
        [ROAD_SECTION_NMBD] = CHUNK_NMBD,
    };
    TRACK_MAP_BLOCK *record = track_map_find_btt(id & 0xFFFF);
    uint8 *buffer = resource->buffer_base ? resource->buffer_base + 32 : NULL;
    uint32 offset = 108, length, bsdt_bytes = 0;
    ROAD_ZONE *zone;
    unsigned bsdt_seen = 0;
    const uint8 *wire;
    const ROAD_FILE_HEADER *header;
    const uint32 *road_id;
    unsigned i;
    if (!record)
        return 0;
    XASSERT(buffer && bytes >= 108u && bytes <= RESOURCE_CACHE_BLOCK_BYTES - 32u);

    header = road_block_prepare(resource, bytes)->file;
    wire = (const uint8 *)header;
    XASSERT(!((uintptr)wire & 3u));

    road_id = &header->road_id;
    while (offset < bytes)
    {
        uint32 tag;
        XASSERT(!(offset & 3u) && bytes - offset >= 4u);

        memcpy(&tag, wire + offset, sizeof(tag));
        for (i = 0; i < ROAD_SECTION_COUNT; ++i)
        {
            if (tag == tags[i])
                break;
        }
        if (i == ROAD_SECTION_COUNT)
            break;
        XASSERT(bytes - offset >= sizeof(ROAD_SECTION_HEADER));

        switch (i)
        {
            case ROAD_SECTION_GROUPS:
                resource->road.groups = (const ROAD_GROUP *)(wire + offset + 8);
                break;
            case ROAD_SECTION_SUBRECORDS:
                resource->road.subrecords = (const ROAD_SUBRECORD *)(wire + offset + 8);
                break;
            case ROAD_SECTION_PIECES:
                resource->road.pieces = (const ROAD_PIECE *)(wire + offset + 8);
                break;
            case ROAD_SECTION_INTERVALS:
                resource->road.intervals = (const struct ROAD_INTERVAL_DATA *)(wire + offset + 8);
                break;
            case ROAD_SECTION_SURFACES:
                resource->road.surfaces = (const struct ROAD_SURFACE_DATA *)(wire + offset + 8);
                break;
            case ROAD_SECTION_AI:
                resource->road.ai = (const ROAD_JUNCTION_SURFACE *)(wire + offset + 8);
                break;
            case ROAD_SECTION_DISTANCES:
                resource->road.distances = (const ROAD_DISTANCE *)(wire + offset + 8);
                break;
            case ROAD_SECTION_SEGMENTS:
                resource->road.segments = (const ROAD_SEGMENT *)(wire + offset + 8);
                break;
            case ROAD_SECTION_BGDT:
                resource->road.bgdt = (const ROAD_JUNCTION_SELECTION *)(wire + offset + 8);
                break;
            case ROAD_SECTION_BSDT:
                resource->road.zones = (ROAD_ZONE *)(wire + offset + 8);
                break;
            case ROAD_SECTION_BZDT:
                resource->road.selections = (const union ROAD_SELECTION_RECORD *)(wire + offset + 8);
                break;
            case ROAD_SECTION_NMBD:
                resource->road.barriers = (const ROAD_BARRIER_HEADER *)(wire + offset + 8);
                break;
            default:
                XASSERT(0);
        }
        length = ((const ROAD_SECTION_HEADER *)(wire + offset))->bytes;
        XASSERT(length >= 8u && !(length & 3u) && length <= bytes - offset);

        resource->road.section_bytes[i] = length - sizeof(ROAD_SECTION_HEADER);
        if (i == ROAD_SECTION_BSDT)
        {
            bsdt_seen = 1;
            bsdt_bytes = length - 8;
        }
        offset += length;
    }
    record->slot = resource;
    if (cur_session->race_mode & 16 && buffer && *road_id == 11)
    {
        XASSERT(bsdt_seen && bsdt_bytes >= 1580u);

        zone = resource->road.zones + 39;
        zone->endpoints[0].x = 0x0B897B7D;
        zone->endpoints[0].y = 0xFFF0DC54;
        zone->endpoints[0].z = 0x1538BC84;
        zone = resource->road.zones + 10;
        zone->endpoints[0].x = 0x0B775E29;
        zone->endpoints[0].y = 0xFFF0BB49;
        zone->endpoints[0].z = 0x1515ACCF;
        zone = resource->road.zones + 25;
        zone->endpoints[0].x = 0x0B38FCEC;
        zone->endpoints[0].y = 0xFFF0BB49;
        zone->endpoints[0].z = 0x15361E79;
        zone = resource->road.zones + 34;
        zone->endpoints[0].y = zone->endpoints[1].y;
    }
    if (buffer && *road_id == 105)
    {
        XASSERT(bsdt_seen && bsdt_bytes >= 2540u);

        zone = resource->road.zones + 63;
        zone->endpoints[0].x = 0xED2431AD;
        zone->endpoints[0].y = 0xFE062800;
        zone->endpoints[0].z = 0xEBC76784;
        zone = resource->road.zones + 62;
        zone->endpoints[1].x = 0xED2431AD;
        zone->endpoints[1].y = 0xFE062800;
        zone->endpoints[1].z = 0xEBC76784;
        zone->endpoints[0].x = 0xED08D8CA;
        zone->endpoints[0].y = 0xFE0A3D4D;
        zone->endpoints[0].z = 0xEBC6469D;
        zone = resource->road.zones + 61;
        zone->endpoints[1].x = 0xED08D8CA;
        zone->endpoints[1].y = 0xFE0A3D4D;
        zone->endpoints[1].z = 0xEBC6469D;
        zone->endpoints[0].x = 0xECED651D;
        zone->endpoints[0].y = 0xFE09E617;
        zone->endpoints[0].z = 0xEBBF1AEC;
    }
    return 1;
}

const ROAD_GROUP *road_block_find_group(const ROAD_BLOCK *buffer, uint32 id)
{
    FUNCTION_MARKER(0x80039C90, "SLUS_010.53");
    uint32 index;
    sint32 count;
    if (!buffer)
        return NULL;
    XASSERT(buffer->file);

    if (buffer->file->kind != 1)
        return NULL;
    count = buffer->file->group_count;
    if (count <= 0)
        return NULL;
    for (index = 0; index < (uint32)count; ++index)
    {
        const ROAD_GROUP *group = road_block_group(buffer, index);
        if (!(group->flags | group->road_id - id))
            return group;
    }
    return NULL;
}

static void relocate_selection(ACTOR_SPATIAL *spatial, const uint8 *old_data, const uint8 *new_data)
{
    FUNCTION_MARKER(0x8003D7A8, "SLUS_010.53");
    const ROAD_SIDE_SELECTION *side = spatial->road_selection.state.side_ref;
    if (side)
    {
        uintptr offset = (uintptr)side - (uintptr)old_data;
        XASSERT((uintptr)side >= (uintptr)old_data && offset <= 16352u - 4u);
        XASSERT(!((uintptr)side < (uintptr)old_data || offset > 16348));

        spatial->road_selection.state.side_ref = (const ROAD_SIDE_SELECTION *)(new_data + offset);
    }
}

static const void *rebase_borrow(const void *record, uint32 bytes, const uint8 *old_data, const uint8 *new_data)
{
    uintptr offset = (uintptr)record - (uintptr)old_data;
    XASSERT((uintptr)record >= (uintptr)old_data && bytes <= 16352u && offset <= 16352u - bytes);

    return new_data + offset;
}

static void relocate_route(ACTOR_SPATIAL *spatial, const ROAD_BLOCK *new_block, const ROAD_BLOCK *old_block, const uint8 *old_data, const uint8 *new_data)
{
    FUNCTION_MARKER(0x8003D7C4, "SLUS_010.53");
    const ROAD_SURFACE_DATA *surface = spatial->surface_contact.state.first_surface_ref;
    XASSERT(spatial->route.state.block_ref == old_block);

    spatial->route.state.block_ref = new_block;
    spatial->route.state.route_ref = rebase_borrow(spatial->route.state.route_ref, sizeof(*spatial->route.state.route_ref), old_data, new_data);
    spatial->route.state.segment_ref = rebase_borrow(spatial->route.state.segment_ref, sizeof(*spatial->route.state.segment_ref), old_data, new_data);
    spatial->route.state.piece_ref = rebase_borrow(spatial->route.state.piece_ref, sizeof(*spatial->route.state.piece_ref), old_data, new_data);
    if (surface)
        surface = rebase_borrow(surface, sizeof(*surface), old_data, new_data);
    spatial->surface_contact.state.first_surface_ref = surface;
    if (spatial->surface_contact.state.first_interval_ref)
        spatial->surface_contact.state.first_interval_ref = rebase_borrow(spatial->surface_contact.state.first_interval_ref, sizeof(*spatial->surface_contact.state.first_interval_ref), old_data, new_data);
    if (spatial->surface_contact.state.next_surface_ref)
        spatial->surface_contact.state.next_surface_ref = rebase_borrow(spatial->surface_contact.state.next_surface_ref, sizeof(*spatial->surface_contact.state.next_surface_ref), old_data, new_data);
    if (spatial->surface_contact.state.next_interval_ref)
        spatial->surface_contact.state.next_interval_ref = rebase_borrow(spatial->surface_contact.state.next_interval_ref, sizeof(*spatial->surface_contact.state.next_interval_ref), old_data, new_data);
}

static void relocate_actor(ACTOR_SPATIAL *spatial, const ROAD_BLOCK *new_block, const ROAD_BLOCK *old_block, const uint8 *old_data, const uint8 *new_data)
{
    relocate_route(spatial, new_block, old_block, old_data, new_data);
    relocate_selection(spatial, old_data, new_data);
}

void road_block_relocate(const ROAD_BLOCK *new_block, const ROAD_BLOCK *old_block)
{
    FUNCTION_MARKER(0x8003D39C, "SLUS_010.53");
    uint32 count = 0;
    uint32 group, index;
    sint32 remaining;
    XASSERT(old_block && old_block->file && new_block && new_block->file);

    const uint8 *old_data = (const uint8 *)old_block->file;
    const uint8 *new_data = (const uint8 *)new_block->file;
    while ((sint32)count < (sint32)cur_session->player_count)
    {
        XASSERT(count < CAMERA_COUNT);

        ACTOR_SPATIAL *spatial = &cameras[count].spatial;
        if (spatial->route.state.block_ref == old_block)
            relocate_actor(spatial, new_block, old_block, old_data, new_data);
        ++count;
    }
    remaining = actor_pool_state[0].last_idx;
    index = 0;
    while (remaining >= 0)
    {
        XASSERT(index < RIDER_ACTOR_LIMIT && index < actor_pool_state[0].capacity && actor_pool_state[0].allocation.reservation);

        RIDER_ACTOR *rider = &rider_actors[index];
        RIDER_ACTOR *paired;
        RIDER_BODY_STATE *body;
        ACTOR_SPATIAL *spatial = &rider->motion.spatial;
        if ((sint16)spatial->participation_flags.word && spatial->route.state.block_ref == old_block)
        {
            relocate_actor(spatial, new_block, old_block, old_data, new_data);
            paired = rider->motion.paired_rider;
            if (paired && rider->list_node.next)
                relocate_actor(&paired->motion.spatial, new_block, old_block, old_data, new_data);
        }
        body = rider->motion.body;
        spatial = &body->spatial;
        if (body->mode - 3 < 2 && (sint16)spatial->participation_flags.word && spatial->route.state.block_ref == old_block)
            relocate_actor(spatial, new_block, old_block, old_data, new_data);
        paired = rider->motion.paired_rider;
        if (paired && rider->list_node.next && rider->motion.body->action_flags & 16)
        {
            body = paired->motion.body;
            spatial = &body->spatial;
            if (body->mode - 3 < 2 && (sint16)spatial->participation_flags.word && spatial->route.state.block_ref == old_block)
                relocate_actor(spatial, new_block, old_block, old_data, new_data);
        }
        --remaining;
        ++index;
    }
    for (group = 2; group <= 4; ++group)
    {
        remaining = actor_pool_state[group].last_idx;
        index = 0;
        while (remaining >= 0)
        {
            ACTOR_DESCRIPTOR *descriptor;
            ACTOR_SPATIAL *spatial;
            switch (group)
            {
                case 2:
                    XASSERT(index < AMBIENT_ACTOR_LIMIT && actor_pool_state[2].allocation.reservation);

                    descriptor = &ambient_actor_states[index].descriptor;
                    spatial = &ambient_actor_states[index].spatial;
                    break;
                case 3:
                    XASSERT(index < PASSING_ACTOR_LIMIT);

                    descriptor = &passing_actor_states[index].descriptor;
                    spatial = &passing_actor_states[index].spatial;
                    break;
                case 4:
                    XASSERT(index < ARENA_FORWARD_ACTOR_COUNT && actor_pool_state[4].allocation.arena);

                    descriptor = &arena_forward_actors[index].descriptor;
                    spatial = &arena_forward_actors[index].spatial;
                    break;
                default:
                    XASSERT(0);
            }
            if (descriptor->state.tag && spatial->route.state.block_ref == old_block)
                relocate_actor(spatial, new_block, old_block, old_data, new_data);
            --remaining;
            ++index;
        }
    }
    remaining = actor_pool_state[5].last_idx;
    index = 0;
    while (remaining >= 0)
    {
        XASSERT(index < ARENA_REVERSE_ACTOR_COUNT && actor_pool_state[5].allocation.arena);

        ACTOR_DESCRIPTOR *descriptor = &arena_reverse_actors[index].descriptor;
        ACTOR_SPATIAL *spatial = &arena_reverse_actors[index].spatial;
        if (descriptor->state.tag && spatial->route.state.block_ref == old_block)
            relocate_route(spatial, new_block, old_block, old_data, new_data);
        --remaining;
        ++index;
    }
    remaining = actor_pool_state[6].last_idx;
    index = 0;
    while (remaining >= 0)
    {
        XASSERT(index < COMPACT_ACTOR_LIMIT && index < actor_pool_state[6].capacity && actor_pool_state[6].allocation.reservation);

        COMPACT_ACTOR *compact = &compact_actors[index];
        if (compact->descriptor.state.tag && compact->spatial.route.state.block_ref == old_block)
            relocate_route(&compact->spatial, new_block, old_block, old_data, new_data);
        --remaining;
        ++index;
    }
}

static uint32 road_surface_classify_band(const ROAD_SURFACE_DATA *surface, uint32 position, uint32 side, ROAD_SURFACE_BAND *output);
static uint32 blend_value(uint32 weight, uint32 first, uint32 next);
static uint32 road_surface_blend_band(const ROAD_SURFACE_DATA *first, const ROAD_SURFACE_DATA *next, uint32 weight, uint32 position, uint32 side_a, uint32 side_b, uint32 reference, ROAD_SURFACE_BAND *output);

const ROAD_SURFACE_DATA *road_find_endpoint_surface(const ROAD_BLOCK *block, uint32 id, uint32 *direction_out)
{
    const TRACK_MAP_JUNCTION *header = NULL;
    const TRACK_MAP_JUNCTION_LINK *link;
    const ROAD_GROUP *route;
    const ROAD_SUBRECORD *subrecord;
    const ROAD_INTERVAL_DATA *interval;
    uint32 index;
    FUNCTION_MARKER(0x8003E1E8, "SLUS_010.53");
    if (block)
    {
        XASSERT(block->file);

        if (block->file->kind == 1 && !block->file->junction_flags)
            header = track_map_find_bit(block->file->road_id);
    }
    if (!header)
        return NULL;
    link = track_map_find_junction_link(header, id);
    if (!link)
        return NULL;
    route = road_block_find_group(block, id);
    if (!route)
        return NULL;
    if (!block->subrecords && !route->first_subrecord)
        return NULL;
    subrecord = road_block_subrecord(block, route->first_subrecord);
    if (link->direction > 0)
        index = subrecord->first_interval;
    else
        index = subrecord->first_interval + subrecord->interval_count - 1;
    interval = road_block_interval(block, index);
    if (interval->surface_index < 0)
        return NULL;
    *direction_out = link->direction;
    return road_block_surface(block, interval->surface_index);
}

static uint32 road_surface_classify_band(const ROAD_SURFACE_DATA *surface, uint32 position, uint32 side, ROAD_SURFACE_BAND *output)
{
    const ROAD_SURFACE_PROFILE *block;
    uint32 width, sign;
    FUNCTION_MARKER(0x8003E67C, "SLUS_010.53");
    sign = (sint32)position >> 31;
    position = position + sign ^ sign;
    block = &surface->profiles[side == 2 ? 1 : 0];
    width = block->main_width;
    if (((sint16)block->outer_count) > 0)
    {
        sign = (sint32)block->outer_width >> 31;
        if ((sint32)position < (sint32)(block->outer_width + sign ^ sign))
        {
            output->material = block->outer_material;
            output->kind = 5;
            return 0;
        }
    }
    if ((sint16)block->inner_count > 0)
        width = block->inner_width;
    sign = (sint32)width >> 31;
    if ((sint32)position < (sint32)(width + sign ^ sign))
    {
        output->material = 1;
        output->kind = 4;
        return 0;
    }
    sign = (sint32)block->main_width >> 31;
    if ((sint32)position < (sint32)(block->main_width + sign ^ sign))
    {
        output->material = block->main_material;
        output->kind = 1;
        return 0;
    }
    output->material = 0;
    output->kind = 0;
    return 1;
}

uint32 road_update_surface_contact(const ROAD_ROUTE *route_geometry, const ROAD_POSITION *road_position, ROAD_SURFACE_CONTACT *contact)
{
    FUNCTION_MARKER(0x8003EF34, "SLUS_010.53");
    const ROAD_BLOCK *block = route_geometry->state.block_ref;
    const ROAD_GROUP *route_group = route_geometry->state.route_ref;
    const ROAD_SUBRECORD *route_segment = route_geometry->state.segment_ref;
    XASSERT(route_group != NULL);
    XASSERT(route_group);

    uint32 route_flags = route_group->flags, interval_count = 0, interval_searched = 0, surface_flags = 0;
    const ROAD_PIECE *piece = route_geometry->state.piece_ref;
    const ROAD_INTERVAL_DATA *selected_interval, *candidate_interval;
    const ROAD_SURFACE_DATA *selected_surface = NULL;
    uint32 contact_progress, last_piece_idx, piece_idx, lateral_offset, piece_end_progress, first_interval_idx, interval_idx;
    XASSERT(route_segment != NULL);
    XASSERT(route_segment);

    if (!route_flags)
    {
        interval_count = route_segment->interval_count;
        if (((sint32)interval_count) < 0)
            interval_count = 0;
    }
    selected_interval = contact->state.first_interval_ref;
    contact_progress = road_position->progress;
    last_piece_idx = route_segment->first_piece + route_segment->piece_count - 1;
    piece_idx = road_block_piece_index(block, piece);
    lateral_offset = route_geometry->state.lateral;
    if (!(uint32)piece->index && ((sint32)contact_progress) < ((sint32)piece->progress) || piece_idx == last_piece_idx && ((sint32)(piece->progress + piece->length)) < ((sint32)contact_progress))
    {
        piece_end_progress = piece->progress + piece->length;
        contact_progress = road_position->progress;
        if (((sint32)piece_end_progress) < ((sint32)contact_progress))
            contact_progress = piece_end_progress;
        if (((sint32)piece->progress) >= ((sint32)contact_progress))
            contact_progress = piece->progress;
    }
    if (!interval_count || !contact->state.first_surface_ref)
        selected_interval = NULL;
    if (selected_interval)
    {
        if (((sint32)road_position->progress) < ((sint32)selected_interval->first_progress) || ((sint32)selected_interval->last_progress) < ((sint32)road_position->progress) || ((sint32)((uint32)selected_interval->surface_index)) < 0)
            selected_interval = NULL;
        else
            selected_surface = contact->state.first_surface_ref;
    }
    if (((sint32)interval_count) > 0 && !selected_interval)
    {
        contact_progress = ((!16) ? contact_progress : (contact_progress >> ((uint32)16) | ((contact_progress & 0x80000000) ? (0xFFFFFFFF << 16) : 0)));
        first_interval_idx = route_segment->first_interval;
        for (interval_idx = 0; ((sint32)interval_idx) < ((sint32)interval_count); ++interval_idx)
        {
            candidate_interval = road_block_interval(block, first_interval_idx + interval_idx);
            if (((sint32)contact_progress) >= ((sint32)((uint32)(sint16)(uint16)(candidate_interval->first_progress >> 16))) && ((sint32)((uint32)(sint16)(uint16)(candidate_interval->last_progress >> 16))) >= ((sint32)contact_progress))
            {
                selected_interval = candidate_interval;
                uint32 surface_idx = candidate_interval->surface_index;
                selected_surface = NULL;
                if (((sint32)surface_idx) >= 0)
                    selected_surface = road_block_surface(block, surface_idx);
                break;
            }
        }
        interval_searched = 1;
    }
    if (selected_surface)
    {
        contact->state.surface_parameter = selected_surface->parameter;
        contact->state.sides[1].width = selected_surface->profiles[1].main_width;
        contact->state.sides[1].material_word = contact->state.sides[1].material_word & 0xffff0000 | selected_surface->profiles[1].material;
        contact->state.sides[0].width = selected_surface->profiles[0].main_width;
        contact->state.sides[0].material_word = contact->state.sides[0].material_word & 0xffff0000 | selected_surface->profiles[0].material;
        surface_flags = road_surface_classify_band(selected_surface, lateral_offset, ((sint32)lateral_offset) < 0 ? 1 : 2, &contact->state.band);
    }
    uint32 prev_flags = contact->state.flags;
    contact->state.first_surface_ref = selected_surface;
    contact->state.first_interval_ref = selected_interval;
    contact->state.next_surface_ref = NULL;
    contact->state.next_interval_ref = NULL;
    contact->state.flags = prev_flags & 0xfffffff0 | surface_flags;
    return interval_searched;
}

static uint32 blend_value(uint32 weight, uint32 start_value, uint32 end_value)
{
    FUNCTION_MARKER(0x8003E61C, "SLUS_010.53");
    return (uint32)((uint64)(((sint32)(65536 - weight)) * (sint64)((sint32)start_value)) >> 16) + (uint32)((uint64)(((sint32)weight) * (sint64)((sint32)end_value)) >> 16);
}

static uint32 road_surface_blend_band(const ROAD_SURFACE_DATA *start_surface, const ROAD_SURFACE_DATA *end_surface, uint32 weight, uint32 lateral_pos, uint32 start_side, uint32 end_side, uint32 reference_pos, ROAD_SURFACE_BAND *output)
{
    const ROAD_SURFACE_PROFILE *start_profile, *end_profile;
    uint32 main_width, inner_width, start_width, end_width, sign;
    sint32 start_inner_count, end_inner_count;
    FUNCTION_MARKER(0x8003E45C, "SLUS_010.53");
    if ((sint32)(lateral_pos ^ reference_pos) < 0)
        lateral_pos = 0;
    sign = (sint32)lateral_pos >> 31;
    lateral_pos = lateral_pos + sign ^ sign;
    start_profile = &start_surface->profiles[start_side == 2 ? 1 : 0];
    end_profile = &end_surface->profiles[end_side == 2 ? 1 : 0];
    start_width = start_profile->main_width;
    end_width = end_profile->main_width;
    sign = (sint32)start_width >> 31;
    start_width = start_width + sign ^ sign;
    sign = (sint32)end_width >> 31;
    end_width = end_width + sign ^ sign;
    main_width = blend_value(weight, start_width, end_width);
    inner_width = main_width;
    start_width = start_profile->main_width;
    end_width = end_profile->main_width;
    sign = (sint32)start_width >> 31;
    start_width = start_width + sign ^ sign;
    sign = (sint32)end_width >> 31;
    end_width = end_width + sign ^ sign;
    start_inner_count = (sint16)start_profile->inner_count;
    if (start_inner_count > 0)
    {
        start_width = start_profile->inner_width;
        sign = (sint32)start_width >> 31;
        start_width = start_width + sign ^ sign;
        end_inner_count = (sint16)end_profile->inner_count;
        goto interpolate_inner;
    }
    end_inner_count = (sint16)end_profile->inner_count;
    if (end_inner_count > 0)
    {
        if (start_inner_count)
        {
            start_width = start_profile->inner_width;
            sign = (sint32)start_width >> 31;
            start_width = start_width + sign ^ sign;
            end_inner_count = (sint16)end_profile->inner_count;
        }
    interpolate_inner:
        if (end_inner_count)
        {
            end_width = end_profile->inner_width;
            sign = (sint32)end_width >> 31;
            end_width = end_width + sign ^ sign;
        }
        inner_width = blend_value(weight, start_width, end_width);
    }
    sign = (sint32)inner_width >> 31;
    if ((sint32)lateral_pos < (sint32)(inner_width + sign ^ sign))
    {
        output->material = 1;
        output->inner_width = 0;
        output->kind = 4;
        return 0;
    }
    sign = (sint32)main_width >> 31;
    if ((sint32)lateral_pos < (sint32)(main_width + sign ^ sign))
    {
        output->inner_width = inner_width;
        output->material = start_profile->main_material;
        output->kind = 1;
        return 0;
    }
    output->inner_width = main_width;
    output->material = 0;
    output->kind = 0;
    return 1;
}

uint32 road_surface_blend_contact(const ROAD_SURFACE_DATA *start_surface, const ROAD_INTERVAL_DATA *interval, uint32 start_orientation, uint32 end_orientation, const ROAD_SURFACE_DATA *end_surface, uint32 lateral_pos, uint32 weight, ROAD_SURFACE_CONTACT *output, uint32 reference_pos)
{
    const ROAD_SURFACE_PROFILE *start_profile, *end_profile;
    uint32 start_side, end_side, start_width, end_width, sign, main_width, material, band_flags, surface_parameter, prev_flags;
    FUNCTION_MARKER(0x8003ED14, "SLUS_010.53");
    start_side = (sint32)start_orientation > 0 ? 1 : 2;
    end_side = (sint32)end_orientation > 0 ? 2 : 1;
    start_profile = &start_surface->profiles[start_side == 2 ? 1 : 0];
    end_profile = &end_surface->profiles[end_side == 2 ? 1 : 0];
    start_width = start_profile->main_width;
    end_width = end_profile->main_width;
    sign = (sint32)start_width >> 31;
    start_width = start_width + sign ^ sign;
    sign = (sint32)end_width >> 31;
    end_width = end_width + sign ^ sign;
    main_width = blend_value(weight, start_width, end_width);
    material = start_profile->material;
    band_flags = road_surface_blend_band(start_surface, end_surface, weight, lateral_pos, start_side, end_side, reference_pos, &output->state.band);
    surface_parameter = blend_value(weight, start_surface->parameter, end_surface->parameter);
    output->state.sides[0].width = 0;
    output->state.sides[0].material_word = output->state.sides[0].material_word & 0xffff0000 | (uint16)0;
    output->state.sides[1].width = main_width;
    prev_flags = output->state.flags;
    output->state.surface_parameter = surface_parameter;
    output->state.first_surface_ref = start_surface;
    output->state.first_interval_ref = interval;
    output->state.next_surface_ref = end_surface;
    output->state.next_interval_ref = interval;
    output->state.flags = prev_flags & 0xFFFFFFF0 | band_flags;
    output->state.sides[1].material_word = output->state.sides[1].material_word & 0xffff0000 | ((uint16)material);
    return 0;
}

static uint32 cache_remove(uint32 id, uint32 player_idx);

TRACK_MAP_STATE track_map;

typedef struct TRACK_MAP_CHUNK_HEADER
{
    char tag[4];
    uint32 bytes;
} TRACK_MAP_CHUNK_HEADER;

typedef char track_map_chunk_header_layout[(sizeof(TRACK_MAP_CHUNK_HEADER) == 8 && offsetof(TRACK_MAP_CHUNK_HEADER, bytes) == 4) ? 1 : -1];

static uint32 cache_init(void);

uint32 track_map_uninstall_block(uint32 resource_id, uint32 player_idx)
{
    FUNCTION_MARKER(0x8003D844, "SLUS_010.53");
    uint32 id = resource_id & 0xffff;
    CAMERA *camera;
    const ROAD_BLOCK *entry;
    TRACK_MAP_BLOCK *metadata;
    TRACK_MAP_CACHE_ENTRY *slot;
    sint32 selected;
    if ((sint32)id >= ((sint16)track_map.header.btt_count))
        return 2;
    metadata = track_map_find_btt(id);
    if (!metadata || !metadata->slot)
        return 2;
    XASSERT(player_idx < CAMERA_COUNT);

    camera = &cameras[player_idx];
    entry = camera->spatial.route.state.block_ref;
    if (entry)
    {
        XASSERT(entry->file != NULL);
        XASSERT(entry->file);

        if (entry->file->road_id == id)
            return 2;
    }
    RIDER_ACTOR *owner = rider_actor_roots.players[player_idx];
    if (owner)
    {
        RIDER_BODY_STATE *body = owner->motion.body;
        XASSERT(body != NULL);
        XASSERT(body);

        if (body->mode < 3)
        {
            entry = owner->motion.spatial.route.state.block_ref;
            if (entry)
            {
                XASSERT(entry->file != NULL);
                XASSERT(entry->file);

                if (entry->file->road_id == id)
                    return 2;
            }
        }
        body = owner->motion.body;
        XASSERT(body != NULL);
        XASSERT(body);

        if (body->mode - 3 < 2)
        {
            entry = body->spatial.route.state.block_ref;
            if (entry)
            {
                XASSERT(entry->file != NULL);
                XASSERT(entry->file);

                if (entry->file->road_id == id)
                    return 2;
            }
        }
    }
    if (cur_session->race_mode & 1 && camera->director.active && session_state.race_control.outcome_flags == 1)
        return 2;
    selected = cache_remove(id, player_idx);
    if (selected >= 0 && cur_session->player_count == 2)
    {
        if (selected != 6)
        {
            XASSERT((uint32)selected < 6u);

            slot = track_map.cache + (uint32)selected;
            XASSERT(slot->active_player < 2u);

            RESOURCE_CACHE_SLOT *resource = slot->slots[slot->active_player];
            const ROAD_BLOCK *old_block = &metadata->slot->road;
            XASSERT(resource != NULL);
            XASSERT(resource);

            if (!road_bind_sections(resource, RESOURCE_CACHE_BLOCK_BYTES - 32u, id))
                return 0;
            road_block_relocate(&resource->road, old_block);
        }
        return 1;
    }
    {
        RIDER_ACTOR *refresh = rider_actor_roots.primary;
        uint32 group;
        metadata->slot = NULL;
        if (!refresh && !rider_actor_roots.secondary)
            return 1;
        rider_refresh_pool_participation();
        rider_refresh_pool_bodies();
        for (group = 0; group < 5; ++group)
        {
            sint32 remaining = actor_pool_state[group + 2].last_idx;
            uint32 index = 0;
            while (remaining >= 0)
            {
                ACTOR_SPATIAL *spatial;
                ACTOR_DESCRIPTOR *descriptor;
                switch (group)
                {
                    case 0:
                        XASSERT(index < AMBIENT_ACTOR_LIMIT && actor_pool_state[2].allocation.reservation);

                        spatial = &ambient_actor_states[index].spatial;
                        descriptor = &ambient_actor_states[index].descriptor;
                        break;
                    case 1:
                        XASSERT(index < PASSING_ACTOR_LIMIT);

                        spatial = &passing_actor_states[index].spatial;
                        descriptor = &passing_actor_states[index].descriptor;
                        break;
                    case 2:
                        XASSERT(index < ARENA_FORWARD_ACTOR_COUNT && actor_pool_state[4].allocation.arena);

                        spatial = &arena_forward_actors[index].spatial;
                        descriptor = &arena_forward_actors[index].descriptor;
                        break;
                    case 3:
                        XASSERT(index < ARENA_REVERSE_ACTOR_COUNT && actor_pool_state[5].allocation.arena);

                        spatial = &arena_reverse_actors[index].spatial;
                        descriptor = &arena_reverse_actors[index].descriptor;
                        break;
                    case 4:
                        XASSERT(index < COMPACT_ACTOR_LIMIT && index < actor_pool_state[6].capacity && actor_pool_state[6].allocation.reservation);

                        spatial = &compact_actors[index].spatial;
                        descriptor = &compact_actors[index].descriptor;
                        break;
                    default:
                        XASSERT(0);
                }
                if (descriptor->state.tag)
                {
                    uint32 participation_mask = actor_update_road_presence(spatial, descriptor);
                    spatial->participation_flags.word = spatial->participation_flags.word & 0xFFFF0000 | (uint16)participation_mask;
                    if (!(participation_mask << 16))
                        actor_pool_release(descriptor, group + 2);
                }
                --remaining;
                ++index;
            }
        }
    }
    return 1;
}

static uint32 cache_remove(uint32 id, uint32 player_idx)
{
    FUNCTION_MARKER(0x8003CB6C, "SLUS_010.53");
    uint32 index = 0;
    TRACK_MAP_CACHE_ENTRY *record = track_map.cache;
    uint32 other = player_idx ^ 1;
    if ((sint32)track_map.cache_last < 0)
        return 0xffffffff;
    for (;;)
    {
        if (record->id != 0xffffffff && record->id == id)
            break;
        ++record;
        ++index;
        if ((sint32)track_map.cache_last < (sint32)index)
            return 0xffffffff;
    }
    if (record->slots[other])
    {
        record->slots[player_idx] = NULL;
        if (record->active_player != player_idx)
            return 6;
        record->active_player = other;
        return index;
    }
    {
        uint32 count = track_map.cache_count;
        uint32 last = track_map.cache_last;
        record->id = 0xffffffff;
        record->slots[0] = NULL;
        record->slots[1] = NULL;
        track_map.cache_count = count - 1;
        if ((sint32)index >= (sint32)last && last != 0xffffffff)
        {
            do
            {
                last = track_map.cache_last;
                if (track_map.cache[last].id != 0xffffffff)
                    break;
                track_map.cache_last = last - 1;
            } while (last - 1 != 0xffffffff);
        }
    }
    return 0xffffffff;
}

uint32 track_map_set_default_position(uint32 route, uint32 progress, sint32 direction)
{
    const ROAD_BLOCK *segment;
    FUNCTION_MARKER(0x8006ACD0, "RASHCDI.BIN");
    track_map.default_position.progress = progress;
    track_map.default_position.route_key = route & 65535;
    track_map.default_position.direction = direction;
    segment = road_select_actor_block(NULL, NULL, &track_map.default_position);
    uint32 route_bound = road_route_from_block_position(segment, &track_map.default_position, &track_map.default_route);
    XASSERT(route_bound);

    return route_bound;
}

static uint32 cache_init(void)
{
    uint32 index;
    TRACK_MAP_CACHE_ENTRY *record = track_map.cache;
    FUNCTION_MARKER(0x8006A8FC, "RASHCDI.BIN");
    for (index = 0; index < 6; ++index, ++record)
    {
        record->id = 0xFFFFFFFF;
        record->active_player = 0;
        record->slots[0] = NULL;
        record->slots[1] = NULL;
    }
    track_map.cache_count = 0;
    track_map.cache_last = 0xFFFFFFFF;
    return 0xFFFFFFFF;
}

uint8 *track_map_record_bytes(const void *table, uint32 index, uint32 stride, uint32 read_bytes)
{
    uintptr table_address = (uintptr)table;
    uintptr file_address = (uintptr)track_map.file;
    sint64 offset;
    uint64 first_btt_link, link_offset, links_end;
    XASSERT(track_map.file && table && table_address >= file_address && table_address - file_address <= track_map.file_bytes);

    offset = (sint64)(table_address - file_address) + (sint32)(index * stride);
    XASSERT(offset >= 0 && (uint64)offset <= track_map.file_bytes && read_bytes <= track_map.file_bytes - (uint32)offset);

    XASSERT((uint32)offset >= track_map.header.file_header_offset + 66u || (uint32)offset + read_bytes <= track_map.header.file_header_offset + 28u);

    /* Retired mutable BTT links cannot be reinterpreted as file metadata */
    if (track_map.header.btt && track_map.header.btt_count)
    {
        first_btt_link = (uint32)((const uint8 *)track_map.header.btt - track_map.file) + 12u;
        links_end = first_btt_link + track_map.header.btt_count * 32;
        link_offset = first_btt_link;
        if ((uint32)offset > first_btt_link)
            link_offset += ((uint32)offset - first_btt_link) / 32 * 32;
        if (link_offset + 4 <= (uint32)offset)
            link_offset += 32;
        XASSERT(link_offset >= links_end || link_offset >= (uint32)offset + read_bytes || link_offset + 4u <= (uint32)offset);
    }
    return track_map.file + (uint32)offset;
}

uint32 track_map_init(void)
{
    FUNCTION_MARKER(0x8006A98C, "RASHCDI.BIN");
    track_map.reservation_addr = NULL;
    free(track_map.blocks);
    track_map.blocks = NULL;
    free(track_map.file);
    track_map.file = NULL;
    track_map.file_bytes = 0;
    track_map.header = (TRACK_MAP_HEADER){0};
    track_map.startup_word = 0;
    return cache_init();
}

static TRACK_MAP_HEADER track_map_parse(uint8 *map_bytes, uint32 file_bytes)
{
    uint32 header_offset = 0, seen_sections = 0;
    uint32 chunk_offset = 0;
    uint32 file_end_offset = file_bytes;
    uint32 chunk_length;
    uint32 payload_bytes;

    enum
    {
        MAP_NONE,
        MAP_BTT,
        MAP_BST,
        MAP_BIT,
        MAP_IPT,
        MAP_PDT,
        MAP_GPDT
    } section;

    TRACK_MAP_HEADER header = {0};
    uint32 record_count;
    const char *chunk_tag;
    FUNCTION_MARKER(0x8006A9F4, "RASHCDI.BIN");
    XASSERT(map_bytes && !((uintptr)map_bytes & 3u));

    while (chunk_offset < file_end_offset)
    {
        XASSERT(!((chunk_offset & 3) || file_end_offset - chunk_offset < 8));

        const TRACK_MAP_CHUNK_HEADER *chunk = (const TRACK_MAP_CHUNK_HEADER *)(map_bytes + chunk_offset);
        chunk_length = chunk->bytes;
        XASSERT(!(chunk_length < 8 || chunk_length > file_end_offset - chunk_offset));

        payload_bytes = chunk_length - 8;
        chunk_tag = (const char *)(map_bytes + chunk_offset);
        if (!strncmp(chunk_tag, "MAP_", 4))
        {
            XASSERT(payload_bytes >= 66u);

            header_offset = chunk_offset + 8;
            header = (TRACK_MAP_HEADER){0};
            header.file_header_offset = header_offset;
            seen_sections = 0;
        }
        else
        {
            section = MAP_NONE;
            record_count = 0;
            if (!strncmp(chunk_tag, "BTT_", 4))
            {
                section = MAP_BTT;
                record_count = payload_bytes >> 5;
            }
            else if (!strncmp(chunk_tag, "BST_", 4))
            {
                section = MAP_BST;
                record_count = payload_bytes >> 3;
            }
            else if (!strncmp(chunk_tag, "BIT_", 4))
            {
                section = MAP_BIT;
                record_count = payload_bytes / 104;
            }
            else if (!strncmp(chunk_tag, "IPT_", 4))
            {
                section = MAP_IPT;
                record_count = payload_bytes / 12;
            }
            else if (!strncmp(chunk_tag, "PDT_", 4))
            {
                section = MAP_PDT;
                record_count = payload_bytes / 12;
            }
            else if (!strncmp(chunk_tag, "GPDT", 4))
            {
                section = MAP_GPDT;
                record_count = payload_bytes / 12;
            }
            if (section != MAP_NONE)
            {
                XASSERT(header_offset);

                seen_sections |= 1u << section;
                switch (section)
                {
                    case MAP_BTT:
                        header.btt = (const TRACK_MAP_BLOCK_DATA *)(map_bytes + chunk_offset + 8);
                        header.btt_count = (uint16)record_count;
                        break;
                    case MAP_BST:
                        header.bst = (const TRACK_MAP_ENDPOINTS *)(map_bytes + chunk_offset + 8);
                        header.bst_count = (uint16)record_count;
                        break;
                    case MAP_BIT:
                        header.bit = (const TRACK_MAP_JUNCTION *)(map_bytes + chunk_offset + 8);
                        header.bit_count = (uint16)record_count;
                        break;
                    case MAP_IPT:
                        header.ipt = (const TRACK_MAP_INTERSECTION *)(map_bytes + chunk_offset + 8);
                        header.ipt_count = (uint16)record_count;
                        break;
                    case MAP_PDT:
                        header.pdt = (const TRACK_MAP_CONNECTION *)(map_bytes + chunk_offset + 8);
                        header.pdt_count = (uint16)record_count;
                        break;
                    case MAP_GPDT:
                        header.gpdt = (const TRACK_MAP_PROJECTION *)(map_bytes + chunk_offset + 8);
                        header.gpdt_count = (uint16)record_count;
                        break;
                    default:
                        break;
                }
            }
        }
        chunk_offset += chunk->bytes;
    }
    XASSERT(header_offset && seen_sections == 0x7eu);

    return header;
}

static uint32 track_map_load(const char *prefix)
{
    char path[128];
    uint8 *buffer;
    HEAP_BLOCK *reservation;
    uint32 bytes, i;
    TRACK_MAP_BLOCK *blocks;
    sint32 path_length;
    FUNCTION_MARKER(0x8006ABC8, "RASHCDI.BIN");
    XASSERT(prefix);

    path_length = snprintf(path, sizeof(path), "%s%d.MAP", prefix, ((sint32)course_asset_players(cur_session)));
    XASSERT(!(path_length < 0 || (uint32)path_length >= sizeof(path)));

    bytes = data_file_load_heap(path, &buffer, &reservation);
    XASSERT(!((sint32)bytes < 0));

    track_map.reservation_addr = reservation;
    track_map.header = track_map_parse(buffer, bytes);
    track_map.file = buffer;
    track_map.file_bytes = bytes;
    blocks = calloc(track_map.header.btt_count, sizeof(*blocks));
    XASSERT(!(track_map.header.btt_count && !blocks));

    for (i = 0; i < track_map.header.btt_count; ++i)
    {
        const TRACK_MAP_BLOCK_DATA *block_data = track_map.header.btt + i;
        XASSERT(!block_data->runtime_link_seed);

        blocks[i].data = block_data;
    }
    free(track_map.blocks);
    track_map.blocks = blocks;
    return 1;
}

uint32 track_map_load_resource(const char *prefix)
{
    FUNCTION_MARKER(0x8006AC4C, "RASHCDI.BIN");
    track_map_load(prefix);
    return 1;
}

ROAD_ROUTE *track_map_copy_default_route(ROAD_ROUTE *output)
{
    FUNCTION_MARKER(0x8006AD24, "RASHCDI.BIN");
    *output = track_map.default_route;
    return output;
}

/* Avoid MSVC 14.44 C1001 when this reset is inlined into track_map_release */
#ifdef _MSC_VER
__declspec(noinline)
#endif
static uint32
cache_clear(void)
{
    uint32 i;
    FUNCTION_MARKER(0x8006A944, "RASHCDI.BIN");
    for (i = 0; i < 6; ++i)
    {
        track_map.cache[i].id = 0xFFFFFFFF;
        track_map.cache[i].active_player = 0;
        track_map.cache[i].slots[0] = NULL;
        track_map.cache[i].slots[1] = NULL;
    }
    track_map.cache_count = 0;
    track_map.cache_last = 0xFFFFFFFF;
    return 0xFFFFFFFF;
}

static uint32 track_map_release(void)
{
    HEAP_BLOCK *reservation;
    uint32 release_reply;
    FUNCTION_MARKER(0x8006A9B8, "RASHCDI.BIN");
    cache_clear();
    reservation = track_map.reservation_addr;
    release_reply = reservation ? heap_release(reservation) : 0x80060000;
    free(track_map.blocks);
    track_map.blocks = NULL;
    track_map.header = (TRACK_MAP_HEADER){0};
    free(track_map.file);
    track_map.file = NULL;
    track_map.file_bytes = 0;
    track_map.reservation_addr = 0;
    return release_reply;
}

uint32 track_map_close(void)
{
    FUNCTION_MARKER(0x8006ACB0, "RASHCDI.BIN");
    return track_map_release();
}

uint32 track_map_cache_list(uint32 *output, sint32 limit)
{
    sint32 maximum;
    sint32 index;
    sint32 count = 0;

    FUNCTION_MARKER(0x8003C42C, "SLUS_010.53");
    if (!output)
        return 0;
    maximum = track_map.cache_last;
    for (index = 0; index <= maximum; ++index)
    {
        uint32 cached_id = track_map.cache[(uint32)index].id;

        if (cached_id == 0xFFFFFFFF)
            continue;
        if (count >= limit)
            return count;
        output[count] = cached_id;
        ++count;
    }
    return count;
}

static uint32 cache_install(uint32 id, RESOURCE_CACHE_SLOT *resource, uint32 group)
{
    FUNCTION_MARKER(0x8003CA50, "SLUS_010.53");
    SESSION_STATE *state = cur_session;
    uint32 free_index = 0xFFFFFFFF;
    uint32 i;
    TRACK_MAP_CACHE_ENTRY *record;
    for (i = 0; i < 6; ++i)
    {
        record = track_map.cache + i;
        if (record->id == id)
        {
            if (!(state->race_mode & 16) || group == record->active_player)
                return 0xFFFFFFFD;
            record->slots[group] = resource;
            return 0xFFFFFFFF;
        }
        if (free_index == 0xFFFFFFFF && record->id == 0xFFFFFFFF)
            free_index = i;
    }
    if (free_index == 0xFFFFFFFF)
        return 0;
    record = track_map.cache + free_index;
    record->id = id;
    record->active_player = group;
    record->slots[group] = resource;
    record->slots[group ^ 1] = NULL;
    i = track_map.cache_count + 1;
    group = ((sint32)free_index) < ((sint32)track_map.cache_last);
    track_map.cache_count = i;
    if (!group)
        track_map.cache_last = free_index;
    return 1;
}

TRACK_MAP_BLOCK *track_map_find_btt(uint32 id)
{
    FUNCTION_MARKER(0x80039A08, "SLUS_010.53");
    uint32 mapped, threshold;
    const TRACK_MAP_HEADER *manager;
    TRACK_MAP_BLOCK *block;
    if (((sint32)id) < 0)
        return 0;
    manager = &track_map.header;
    if (((sint32)id) >= ((sint32)((uint32)((sint16)manager->btt_count))))
        return 0;
    threshold = ((sint16)manager->bit_count);
    mapped = ((sint32)id) < ((sint32)threshold) ? id + (uint32)((sint16)manager->bst_count) : id - threshold;
    manager = &track_map.header;
    if (((sint32)mapped) >= ((sint32)((uint32)((sint16)manager->btt_count))))
        return 0;
    XASSERT(track_map.blocks && mapped < manager->btt_count);

    block = track_map.blocks + mapped;
    return block->data->id == id ? block : NULL;
}

uint32 track_map_install_block(RESOURCE_CACHE_SLOT *resource, uint32 id, uint32 group)
{
    uint32 install_status;
    FUNCTION_MARKER(0x8003CEC4, "SLUS_010.53");
    id &= 0xFFFF;
    if ((sint32)id >= ((sint16)track_map.header.btt_count))
        return 2;
    install_status = cache_install(id, resource, group);
    if ((sint32)install_status <= 0)
        return (sint32)install_status < 0 ? 0 - install_status : install_status;
    if (!road_bind_sections(resource, RESOURCE_CACHE_BLOCK_BYTES - 32u, id))
        return 0;
    if (rider_actor_roots.primary && !rider_actor_roots.primary->descriptor->finish_ticks)
        goto refresh;
    if (!rider_actor_roots.secondary || rider_actor_roots.secondary->descriptor->finish_ticks)
        return 1;
refresh:
    rider_refresh_pool_participation();
    rider_refresh_pool_bodies();
    return 1;
}

uint32 track_map_block_contains_position(const TRACK_MAP_BLOCK *map_block, const ROAD_POSITION *position)
{
    const ROAD_BLOCK *road_block;
    uint32 route_key;
    const ROAD_GROUP *group;
    sint32 progress;
    FUNCTION_MARKER(0x80039CFC, "SLUS_010.53");
    if (!position || !map_block)
        return 0;
    road_block = map_block->slot ? &map_block->slot->road : NULL;
    if (!road_block)
        return 0;
    route_key = (uint32)map_block->data->kind << 16 | ((uint16)map_block->data->route_key);
    progress = (sint16)(position->progress >> 16);
    if (!(uint32)map_block->data->kind)
        return route_key == position->route_key && progress >= ((sint16)(map_block->data->first_progress >> 16)) && progress <= ((sint16)(map_block->data->last_progress >> 16));
    if (route_key == position->route_key)
        return !map_block->data->boundary_kind;
    group = road_block_find_group(road_block, position->route_key & 0xFFFF);
    return group && !group->flags && progress >= (sint16)(group->first_progress >> 16) && progress <= (sint16)(group->last_progress >> 16);
}

const TRACK_MAP_INTERSECTION *track_map_find_ipt(uint32 id)
{
    FUNCTION_MARKER(0x80039B60, "SLUS_010.53");
    sint32 count;
    uint32 i;
    const TRACK_MAP_HEADER *manager;
    const TRACK_MAP_INTERSECTION *entry;
    if (((sint32)id) < 0)
        return 0;
    manager = &track_map.header;
    count = ((sint16)manager->ipt_count);
    for (i = 0; ((sint32)i) < count; ++i)
    {
        entry = (const TRACK_MAP_INTERSECTION *)track_map_record_bytes(manager->ipt, i, 12, 12);
        if ((uint32)entry->id == id)
        {
            return entry;
        }
    }
    return 0;
}

const TRACK_MAP_JUNCTION *track_map_find_bit(uint32 index)
{
    FUNCTION_MARKER(0x80039AFC, "SLUS_010.53");
    const TRACK_MAP_JUNCTION *record;
    const TRACK_MAP_HEADER *header;
    if (((sint32)index) < 0)
        return 0;
    header = &track_map.header;
    if (((sint32)index) >= ((sint32)((uint32)((sint16)header->bit_count))))
        return 0;
    record = (const TRACK_MAP_JUNCTION *)track_map_record_bytes(header->bit, index, 104, 104);
    return (uint32)record->id == index ? record : NULL;
}

const TRACK_MAP_ENDPOINTS *track_map_find_bst(uint32 index)
{
    FUNCTION_MARKER(0x80039AA0, "SLUS_010.53");
    const TRACK_MAP_HEADER *header = &track_map.header;
    uint32 relative = index - ((sint16)header->bit_count);
    if (((sint32)index) < 0 || ((sint32)relative) >= ((sint32)((uint32)((sint16)header->bst_count))))
        return 0;
    const TRACK_MAP_ENDPOINTS *entry = (const TRACK_MAP_ENDPOINTS *)track_map_record_bytes(header->bst, relative, 8, 2);
    if ((uint32)entry->id != index)
        return NULL;
    return (const TRACK_MAP_ENDPOINTS *)track_map_record_bytes(header->bst, relative, 8, sizeof(*entry));
}

const TRACK_MAP_PROJECTION *track_map_find_gpdt(const TRACK_MAP_CONNECTION *link)
{
    FUNCTION_MARKER(0x80039C38, "SLUS_010.53");
    uint32 index;
    const TRACK_MAP_HEADER *manager;
    if (!link)
        return 0;
    index = link->projection_index;
    if (((sint32)index) < 0)
        return 0;
    manager = &track_map.header;
    if (((sint32)index) >= ((sint32)((uint32)((sint16)manager->gpdt_count))))
        return 0;
    return (const TRACK_MAP_PROJECTION *)track_map_record_bytes(manager->gpdt, index, 12, 12);
}

uint32 track_map_collect_pdt(const TRACK_MAP_INTERSECTION *metadata, uint32 id, const TRACK_MAP_CONNECTION **output, uint32 limit)
{
    uint32 matches = 0, index = 0;
    const TRACK_MAP_HEADER *manager;
    const TRACK_MAP_CONNECTION *connection;
    FUNCTION_MARKER(0x80039BB0, "SLUS_010.53");
    if (!metadata || metadata->pdt_count <= 0)
        return 0;
    manager = &track_map.header;
    do
    {
        connection = (const TRACK_MAP_CONNECTION *)track_map_record_bytes(manager->pdt, metadata->pdt_first + index, 12, 12);
        if ((uint32)connection->road_ids[0] == id)
        {
            if ((sint32)limit < (sint32)matches)
                return UINT32_MAX;
            output[matches++] = connection;
        }
        ++index;
    } while ((sint32)index < metadata->pdt_count);
    return matches;
}

static TRACK_MAP_BLOCK *find_owner_block(sint32 owner, uint32 kind)
{
    const TRACK_MAP_HEADER *manager;
    sint32 count;
    sint32 index;
    TRACK_MAP_BLOCK *record;

    FUNCTION_MARKER(0x8003B9A8, "SLUS_010.53");
    if (owner < 0)
        return 0;
    manager = &track_map.header;
    count = (sint16)manager->btt_count;
    if (count <= 0 || (sint16)manager->bit_count <= 0)
        return 0;
    index = (sint16)manager->bst_count;
    while (index < count)
    {
        XASSERT(track_map.blocks && index >= 0 && (uint32)index < manager->btt_count);

        record = track_map.blocks + index;
        if ((sint16)((uint16)record->data->kind) == 1 && record->data->route_key == (uint32)owner && record->data->boundary_kind == kind)
            return record;
        ++index;
    }
    return 0;
}

uint32 track_map_collect_exit_roads(sint32 owner, sint32 id, uint32 *output, sint32 limit);

uint32 track_map_collect_exit_roads(sint32 owner, sint32 id, uint32 *output, sint32 limit)
{
    const ROAD_FILE_HEADER *file;
    const TRACK_MAP_INTERSECTION *metadata;
    const TRACK_MAP_BLOCK *segment;
    const TRACK_MAP_CONNECTION **candidates;
    sint32 count, index, capacity;
    FUNCTION_MARKER(0x8003BC48, "SLUS_010.53");
    if (owner < 0 || id < 0)
        return 0;
    segment = find_owner_block(owner, 0);
    if (!segment)
        return 0;
    file = segment->slot ? segment->slot->road.file : NULL;
    if (!file)
        return 0;
    metadata = track_map_find_ipt(file->road_id);
    if (!metadata)
        return 0;
    /* Allocate all metadata entries to repair the original four-slot overflow */
    capacity = metadata->pdt_count;
    candidates = malloc((uintptr)(capacity > 0 ? capacity : 1) * sizeof(*candidates));
    XASSERT(candidates);

    count = track_map_collect_pdt(metadata, id, candidates, limit);
    if (count < 0 || limit < count)
    {
        free(candidates);
        return 0;
    }
    for (index = 0; index < count; ++index)
    {
        const TRACK_MAP_CONNECTION *connection = candidates[index];
        output[index] = connection->road_ids[1];
    }
    free(candidates);
    return count;
}

const TRACK_MAP_JUNCTION_LINK *track_map_find_junction_link(const TRACK_MAP_JUNCTION *record, uint32 id)
{
    FUNCTION_MARKER(0x8003A37C, "SLUS_010.53");
    uint32 count, i;
    if (!record)
        return 0;
    count = record->link_count;
    if (((sint32)count) <= 0 || ((sint32)count) >= 5)
        return 0;
    for (i = 0; i < count; ++i)
    {
        if ((uint32)record->links[i].road_id == id)
            return &record->links[i];
    }
    return 0;
}
