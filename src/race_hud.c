#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "track_map.h"
#include "session.h"
#include "online.h"
#include "race_audio.h"
#include "rider.h"
#include "race_hud.h"
#include "hd.h"
#include "actors.h"
#include "ambient_actors.h"
#include "rider_body.h"
#include "render.h"
#include "font.h"
#include "save.h"
#include "resource_stream.h"
#include "resource_io.h"
#include "common.h"
#include "psx_gpu.h"
#include "audio.h"
#include "road_route.h"
#include "race.h"

static const RACE_HUD_TEMPLATE *race_hud_template(uint32 idx);
static uint32 set_template(RACE_HUD_PACKET *packet, const RACE_HUD_TEMPLATE *template_data);
static uint32 format_time(sint32 time_q8, RACE_HUD_PACKET *packets);
static uint32 rider_query_hud_route_flags(struct RIDER_ACTOR *rider);

RACE_HUD_STATE race_hud = {.display_mode = UINT32_MAX, .packets_enabled = 1};
static const uint32 race_hud_packet_words[RACE_HUD_PACKET_KIND_COUNT] = {4, 3, 2};

static uint32 init_pal(RACE_HUD_PALETTE *pal, sint32 index);
static uint32 apply_pal(RACE_HUD_TEMPLATE *entry, const RACE_HUD_PALETTE *pal);
static uint32 write_panel(RACE_HUD_PACKET *packet, const uint8 color[3]);
static uint32 reset_minimap_clip(uint32 player_index);
static RIDER_ACTOR *choose_opponent(RIDER_ACTOR *rider);
static void update_animations(RIDER_ACTOR *rider, RACE_HUD_PACKET *packets, RACE_HUD_PANEL *animation, uint32 player_index, uint32 hide_second);
static uint32 emit_flat_quad(const uint16 vertices[8], const uint8 color[3], uint32 mode, uint32 player_index);
static uint32 draw_minimap_marker(sint32 position_x, sint32 position_z, sint32 angle, uint32 player_index, uint32 marker_type);
static uint32 draw_minimap_riders(const ACTOR_SPATIAL *subject, uint32 type_filter, sint32 angle, uint32 player_index);
static uint32 draw_minimap_state(RIDER_ACTOR *rider, uint32 player_index, uint32 inhibited);
static uint32 draw_minimap(RIDER_ACTOR *rider, uint32 player_index);
static void draw_rider_labels(RACE_HUD_PACKET *state, uint32 player_index, RACE_HUD_PANEL *configuration);
static uint32 link_packet(uint32 *ordering_slot, RACE_HUD_PACKET *packet);
static void init_template_packet(RACE_HUD_PACKET *packet, const RACE_HUD_TEMPLATE *entry);
static void init_digit_packet(RACE_HUD_PACKET *packet, uint32 digit);
static uint32 draw_outcome(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_BLINK *state, RIDER_ACTOR *rider);
static uint32 stop_transition_voice(void);
static uint32 draw_speed(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, RIDER_ACTOR *rider);
static uint32 draw_rank_state(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, RIDER_ACTOR *rider, uint32 flags, uint32 player_index, RACE_HUD_BLINK *blink_state, SESSION_STATE *game_state);
static uint32 draw_rank(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, RIDER_ACTOR *rider, uint32 flags, uint32 player_index, RACE_HUD_BLINK *blink_state);
static sint32 clamp_meter(sint32 meter_level);
static void update_meter_packet(RACE_HUD_PACKET *packet, sint32 meter_level, RACE_HUD_BLINK *blink_state, SESSION_STATE *game_state);
static uint32 link_packet_range(uint32 *ordering_slot, RACE_HUD_PACKET *tag_packet, RACE_HUD_PACKET *first_packet);
static uint32 draw_opponent_state(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, RIDER_ACTOR *rider, uint32 player_index, RACE_HUD_PANEL *configuration, RACE_HUD_BLINK *blink_state, uint32 display_flags);
static uint32 draw_opponent(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, RIDER_ACTOR *rider, uint32 player_index, RACE_HUD_PANEL *configuration, RACE_HUD_BLINK *blink_state);
static uint32 draw_target_distance(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, RIDER_ACTOR *rider, uint32 player_index);
static uint8 *alloc_packet(uint32 bytes);
static uint32 emit_panel_quad(uint32 *ordering_slot, sint32 first_x, sint32 first_y, sint32 second_x, sint32 second_y);
static uint32 draw_time_limit(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_BLINK *state, RACE_HUD_DISPLAY *cache, RIDER_ACTOR *rider);
static uint32 draw_split_times(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_BLINK *state, RIDER_ACTOR *rider, uint32 suppressed);
static uint32 emit_line(uint32 *ordering_slot, sint32 first_x, sint32 first_y, sint32 second_x, sint32 second_y);
static uint32 link_count_digits(uint32 *ordering_slot, RACE_HUD_PACKET *packets, sint32 count);
static uint32 draw_hit_count(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_BLINK *state, RIDER_ACTOR *rider, uint32 player_index, uint32 suppressed);
static void draw_input_hint(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, struct RIDER_ACTOR *rider, uint32 input_flags, RACE_HUD_BLINK *animation, uint32 player_index);
static uint32 draw_players(uint32 enabled);

static uint32 select_disp_mode(void)
{
    uint32 display;

    FUNCTION_MARKER(0x8005EBDC, "RASHCDI.BIN");
    display = render_view_index();
    race_hud.display_mode = (cur_session->player_count == 2 ? display : 0xFFFFFFFF);
    return 0x80060000;
}

uint32 race_hud_init_packets(void)
{
    RACE_HUD_PACKET *buffer;
    uint32 players;
    SESSION_STATE *state;
    uint32 index;
    uint32 display;
    FUNCTION_MARKER(0x8005ED94, "RASHCDI.BIN");
    players = cur_session->player_count;
    XASSERT(players > 0 && players <= RACE_HUD_PLAYER_COUNT);
    XASSERT(!(!players || players > RACE_HUD_PLAYER_COUNT));

    buffer = (RACE_HUD_PACKET *)gpu_packet_alloc(players * RACE_HUD_PACKET_COUNT * (uint32)sizeof(*buffer));
    race_hud.packet_storage = buffer;
    race_hud.packet_players = buffer ? players : 0;
    if (!buffer)
        return 0;
    state = cur_session;
    for (index = 0; ((sint32)index) < ((sint32)state->player_count); ++index)
    {
        XASSERT(index < race_hud.packet_players);

        race_hud.player_suppressed[index] = 0;
        race_hud.packets[index] = buffer;
        buffer += RACE_HUD_PACKET_COUNT;
    }

    race_hud.palette_count = 0;
    for (index = 0; index < RACE_HUD_PALETTE_COUNT; ++index)
    {
        race_hud.pals[index].clut = 65535;
        race_hud.pals[index].tpage = 65535;
    }

    for (index = 0; index < RACE_HUD_TEMPLATE_COUNT; ++index)
    {
        race_hud.templates[index].clut = 65535;
        race_hud.templates[index].tpage = 65535;
    }

    state = cur_session;
    for (index = 0; ((sint32)index) < ((sint32)state->player_count); ++index)
    {
        XASSERT(index < race_hud.packet_players);

        uint32 slot;
        for (slot = 0; slot < 110; ++slot)
        {
            race_hud.template_refs[RACE_HUD_PACKET_COUNT * index + slot] = NULL;
            race_hud.packets[index][slot].tile.p[0].xy = 0;
            race_hud.packets[index][slot].tile.wh = 0;
            RACE_HUD_PACKET_LAYOUT *layout = &race_hud.packet_layout[RACE_HUD_PACKET_COUNT * index + slot];
            layout->bounds.height = (uint16)0;
            layout->bounds.width = (uint16)0;
        }
    }

    race_hud.opponent[1] = NULL;
    race_hud.opponent[0] = NULL;
    race_hud.enabled = 1;
    race_hud.frame_no = 0;
    select_disp_mode();
    display = render_view_index();
    race_hud.display_mode = ((cur_session->player_count == 2) ? display : 0xFFFFFFFF);
    return 0x80060000;
}

static uint32 parse_csv_row(char *row_bytes, uint32 available_bytes, uint16 output[5])
{
    char *fields[5];
    char token[81];
    uint32 field_count = 0;
    uint32 row_length = 0;
    uint32 field_idx;

    FUNCTION_MARKER(0x8005F104, "RASHCDI.BIN");
    while (row_length < available_bytes && row_length < 80)
    {
        uint8 character = (uint8)row_bytes[row_length];
        if (character == 13)
            break;
        if (character == 44)
        {
            if (field_count < 5)
                fields[field_count] = row_bytes + row_length + 1;
            ++field_count;
            row_bytes[row_length] = 0;
        }
        ++row_length;
    }
    for (field_idx = 0; field_idx < 5; ++field_idx)
    {
        if (field_idx < field_count)
        {
            uint32 span = available_bytes - (uint32)(fields[field_idx] - row_bytes);
            if (span > 80)
                span = 80;
            /* Retain atoi whitespace behavior across CRLF within the file span */
            memcpy(token, fields[field_idx], span);
            token[span] = 0;
            output[field_idx] = (uint16)atoi(token);
        }
        else
            output[field_idx] = 0;
    }
    return row_length + 2 < available_bytes ? row_length + 2 : available_bytes;
}

static uint32 load_layout(const char *path)
{
    HEAP_BLOCK *buffer = NULL;
    uint32 bytes;
    char *input = NULL;
    char *cursor;
    uint32 index;
    uint32 field;
    uint32 group;
    uint32 row;
    sint32 player;
    uint16 row_fields[5];
    FUNCTION_MARKER(0x8005F1E4, "RASHCDI.BIN");
    {
        uint32 file_handle = data_file_open(path);
        buffer = 0;
        bytes = UINT32_MAX;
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
    if ((sint32)bytes <= 0 || !buffer)
    {
        free(input);
        return 0;
    }
    cursor = input;
    cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
    race_hud.palette_origin[0] = row_fields[0];
    race_hud.palette_origin[1] = row_fields[1];
    cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
    for (player = 0; player < ((sint32)cur_session->player_count); ++player)
    {
        XASSERT((uint32)player < RACE_HUD_PLAYER_COUNT);

        RACE_HUD_BLINK *blink_base = race_hud.blink[(uint32)player];
        for (group = 0; group < 3; ++group)
        {
            RACE_HUD_BLINK *blink_entry = blink_base + (group == 0 ? 0 : group == 1 ? 4 : 6);
            memset(blink_entry, 0, sizeof(*blink_entry));
            blink_entry->on_ticks = row_fields[0];
            blink_entry->off_ticks = row_fields[1];
            blink_entry->delay_ticks = row_fields[2];
            blink_entry->duration_ticks = row_fields[3];
        }
    }

    cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
    for (player = 0; player < ((sint32)cur_session->player_count); ++player)
    {
        XASSERT((uint32)player < RACE_HUD_PLAYER_COUNT);

        RACE_HUD_BLINK *blink_entry = &race_hud.blink[(uint32)player][1];
        memset(blink_entry, 0, sizeof(*blink_entry));
        blink_entry->on_ticks = row_fields[0];
        blink_entry->off_ticks = row_fields[1];
        blink_entry->delay_ticks = row_fields[2];
        blink_entry->duration_ticks = row_fields[3];
    }

    cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
    for (player = 0; player < ((sint32)cur_session->player_count); ++player)
    {
        XASSERT((uint32)player < RACE_HUD_PLAYER_COUNT);

        RACE_HUD_BLINK *blink_entry = &race_hud.blink[(uint32)player][2];
        memset(blink_entry, 0, sizeof(*blink_entry));
        blink_entry->on_ticks = row_fields[0];
        blink_entry->off_ticks = row_fields[1];
        blink_entry->delay_ticks = row_fields[2];
        blink_entry->duration_ticks = row_fields[3];
    }

    cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
    for (player = 0; player < ((sint32)cur_session->player_count); ++player)
    {
        XASSERT((uint32)player < RACE_HUD_PLAYER_COUNT);

        RACE_HUD_BLINK *blink_entry = &race_hud.blink[(uint32)player][5];
        memset(blink_entry, 0, sizeof(*blink_entry));
        blink_entry->on_ticks = row_fields[0];
        blink_entry->off_ticks = row_fields[1];
        blink_entry->delay_ticks = row_fields[2];
        blink_entry->duration_ticks = row_fields[3];
    }

    cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
    for (player = 0; player < ((sint32)cur_session->player_count); ++player)
    {
        XASSERT((uint32)player < RACE_HUD_PLAYER_COUNT);

        RACE_HUD_BLINK *blink_entry = &race_hud.blink[(uint32)player][3];
        memset(blink_entry, 0, sizeof(*blink_entry));
        blink_entry->on_ticks = row_fields[0];
        blink_entry->off_ticks = row_fields[1];
        blink_entry->delay_ticks = row_fields[2];
        blink_entry->duration_ticks = row_fields[3];
    }

    cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
    for (player = 0; player < ((sint32)cur_session->player_count); ++player)
    {
        XASSERT((uint32)player < RACE_HUD_PLAYER_COUNT);

        for (field = 0; field < 5; ++field)
        {
            race_hud.panels[(uint32)player][0].config[field] = row_fields[field];
        }
    }

    cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
    for (player = 0; player < ((sint32)cur_session->player_count); ++player)
    {
        XASSERT((uint32)player < RACE_HUD_PLAYER_COUNT);

        for (field = 0; field < 5; ++field)
        {
            race_hud.panels[(uint32)player][1].config[field] = row_fields[field];
        }
    }

    for (player = 0; player < ((sint32)cur_session->player_count); ++player)
    {
        XASSERT((uint32)player < RACE_HUD_PLAYER_COUNT);

        cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
        race_hud.pursuit_anchor[(uint32)player][RACE_HUD_PURSUIT_DISTANCE][0] = row_fields[0];
        race_hud.pursuit_anchor[(uint32)player][RACE_HUD_PURSUIT_DISTANCE][1] = row_fields[1];
        cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
        race_hud.pursuit_anchor[(uint32)player][RACE_HUD_PURSUIT_NITRO][0] = row_fields[0];
        race_hud.pursuit_anchor[(uint32)player][RACE_HUD_PURSUIT_NITRO][1] = row_fields[1];
        cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
        race_hud.pursuit_anchor[(uint32)player][RACE_HUD_PURSUIT_TIMER][0] = row_fields[0];
        race_hud.pursuit_anchor[(uint32)player][RACE_HUD_PURSUIT_TIMER][1] = row_fields[1];
        cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
        race_hud.pursuit_anchor[(uint32)player][RACE_HUD_PURSUIT_RADAR][0] = row_fields[0];
        race_hud.pursuit_anchor[(uint32)player][RACE_HUD_PURSUIT_RADAR][1] = row_fields[1];
    }

    cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
    race_hud.palette_count = row_fields[0];
    XASSERT(race_hud.palette_count <= RACE_HUD_PALETTE_COUNT);
    if (race_hud.palette_count > RACE_HUD_PALETTE_COUNT)
    {
        heap_release(buffer);
        free(input);
        return 0;
    }
    for (index = 0; ((sint32)index) < ((sint32)race_hud.palette_count); ++index)
    {
        cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
        RACE_HUD_PALETTE *pal = &race_hud.pals[index];
        pal->u = row_fields[0];
        pal->v = row_fields[1];
        pal->csv_value = row_fields[2];
    }

    for (index = 0; index < RACE_HUD_TEMPLATE_COUNT; ++index)
    {
        cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
        RACE_HUD_TEMPLATE *entry = &race_hud.templates[index];
        entry->uv[0][0] = row_fields[0];
        entry->uv[0][1] = row_fields[1];
        entry->uv[1][0] = row_fields[0] + row_fields[2] - 1;
        entry->uv[1][1] = row_fields[1];
        entry->uv[2][0] = row_fields[0];
        entry->uv[2][1] = row_fields[1] + row_fields[3] - 1;
        entry->uv[3][0] = row_fields[0] + row_fields[2] - 1;
        entry->uv[3][1] = row_fields[1] + row_fields[3] - 1;
        entry->width = row_fields[2];
        entry->height = row_fields[3];
        entry->pal_idx = row_fields[4];
    }

    for (player = 0; player < ((sint32)cur_session->player_count); ++player)
    {
        XASSERT((uint32)player < RACE_HUD_PLAYER_COUNT);

        RACE_HUD_PACKET_LAYOUT *layouts = &race_hud.packet_layout[player * RACE_HUD_PACKET_COUNT];
        for (row = 0; row < RACE_HUD_PACKET_COUNT; ++row)
        {
            RACE_HUD_PACKET_LAYOUT *layout = &layouts[row];
            cursor += parse_csv_row(cursor, bytes - ((uint32)(cursor - input)), row_fields);
            if (row_fields[4] >= RACE_HUD_PACKET_KIND_COUNT)
            {
                heap_release(buffer);
                free(input);
                return 0;
            }

            if (row == RACE_HUD_RANK_SLASH_PACKET && !row_fields[4] && (row_fields[2] == 62 || row_fields[2] == 72))
                row_fields[2] = RACE_HUD_SMALL_SLASH_TEMPLATE;

            layout->bounds.x = row_fields[0];
            layout->template_index = -1;
            layout->semitrans = (sint16)0;
            layout->bounds.y = row_fields[1];
            if (!row_fields[4])
                layout->template_index = (sint8)row_fields[2];
            if (row_fields[4] != 2)
                layout->semitrans = (sint16)(row_fields[3] & 1);
            layout->kind = (sint8)row_fields[4];
        }
    }

    heap_release(buffer);
    free(input);
    return 1;
}

static uint32 load_texture(void)
{
    char path[128];
    const char *file_name;
    uint8 *buffer;
    uint32 capacity;
    int length;
    PSX_RECT rectangle;
    FUNCTION_MARKER(0x8005EF48, "RASHCDI.BIN");
    file_name = cur_session->player_count == 1 ? "DASH1P.TEX" : "DASH2P.TEX";
    length = snprintf(path, sizeof(path), "%s\\%s", "DATA", file_name);
    XASSERT(!(length < 0 || length >= (int)sizeof(path)));

    rectangle.x = 960;
    rectangle.y = 0;
    rectangle.w = 64;
    rectangle.h = 256;
    if (!resource_cache_borrow_payload(&buffer, &capacity) || (sint32)data_file_read_path(path, data_file_service.default_device, buffer) < 0)
        return 4294967295;
    rectangle.h = 216;
    LoadImagePSX(&rectangle, (uint32 *)buffer);
    return DrawSync(0);
}

static uint32 init_pal(RACE_HUD_PALETTE *pal, sint32 index)
{
    uint32 x;
    uint32 y;
    uint32 clut;
    FUNCTION_MARKER(0x8005F9EC, "RASHCDI.BIN");
    x = race_hud.palette_origin[0] + (((uint32)index & 3) << 6);
    pal->tpage = ((pal->u >> 2) + 960 & 1023) >> 6;
    x = ((sint16)(x / 4 + 960));
    y = ((sint16)(race_hud.palette_origin[1] + (uint32)(index >> 2)));
    clut = getClut(x, y);
    pal->clut = clut;
    return clut;
}

static uint32 apply_pal(RACE_HUD_TEMPLATE *entry, const RACE_HUD_PALETTE *pal)
{
    uint32 bottom_v;
    FUNCTION_MARKER(0x8005EFFC, "RASHCDI.BIN");
    entry->tpage = pal->tpage;
    entry->clut = pal->clut;
    entry->uv[0][0] += pal->u;
    entry->uv[0][1] += pal->v;
    entry->uv[1][0] += pal->u;
    entry->uv[1][1] += pal->v;
    entry->uv[2][0] += pal->u;
    entry->uv[2][1] += pal->v;
    entry->uv[3][0] += pal->u;
    bottom_v = entry->uv[3][1] + pal->v;
    entry->uv[3][1] = bottom_v;
    return bottom_v;
}

uint32 race_hud_load_assets(void)
{
    const char *layout_filename;
    RACE_HUD_PACKET *packet;
    RACE_HUD_PACKET *player_packets;
    sint32 anchor_dx;
    sint32 anchor_dy;
    sint32 packet_y;
    sint32 player;
    sint32 sprite;
    char path[136];
    int length;
    FUNCTION_MARKER(0x8005FA88, "RASHCDI.BIN");
    if (!race_hud.enabled)
        return 0;
    if (cur_session->player_count == 1)
        layout_filename = "DASH1P.CSV";
    else if (race_hud.display_mode == 2)
        layout_filename = "DASH2PS.CSV";
    else
        layout_filename = race_hud.display_mode ? ("DASH2PV.CSV") : ("DASH2PH.CSV");
    length = snprintf(path, sizeof(path), "%s\\%s", "DATA", layout_filename);
    XASSERT(!(length < 0 || length >= ((int)(sizeof(path)))));

    const uint32 layout_loaded = load_layout(path);
    XASSERT(layout_loaded);
    (void)layout_loaded;

    load_texture();
    for (uint32 pal_idx = 0; ((sint32)pal_idx) < ((sint32)race_hud.palette_count); ++pal_idx)
    {
        init_pal(&race_hud.pals[pal_idx], pal_idx);
    }

    for (uint32 template_idx = 0; template_idx < RACE_HUD_TEMPLATE_COUNT; ++template_idx)
    {
        RACE_HUD_TEMPLATE *template_data = &race_hud.templates[template_idx];
        XASSERT(template_data->pal_idx < RACE_HUD_PALETTE_COUNT);

        apply_pal(template_data, &race_hud.pals[template_data->pal_idx]);
    }

    for (player = 0; player < ((sint32)cur_session->player_count); ++player)
    {
        XASSERT((uint32)player < race_hud.packet_players && (uint32)player < RACE_HUD_PLAYER_COUNT && race_hud.packets[player]);

        player_packets = race_hud.packets[player];
        for (uint32 packet_idx = 0; packet_idx < 110; ++packet_idx)
        {
            packet = player_packets + packet_idx;
            RACE_HUD_PACKET_LAYOUT *layout = &race_hud.packet_layout[(uint32)(packet - race_hud.packet_storage)];
            sprite = layout->template_index;
            if (sprite >= 0)
                set_template(packet, race_hud_template(sprite));
        }

        if ((uint32)cur_session->race_mode == 33 || cur_session->race_mode & 1 && ((sint32)cur_session->rider[player]) >= 18)
        {
            RACE_HUD_PACKET_LAYOUT *pursuit_layout = &race_hud.packet_layout[(uint32)((player_packets + 95) - race_hud.packet_storage)];
            anchor_dx = ((sint16)race_hud.pursuit_anchor[player][RACE_HUD_PURSUIT_DISTANCE][0]) - ((uint16)pursuit_layout->bounds.x);
            anchor_dy = ((sint16)race_hud.pursuit_anchor[player][RACE_HUD_PURSUIT_DISTANCE][1]) - ((uint16)pursuit_layout->bounds.y);
            for (uint32 packet_idx = 95; packet_idx < 100; ++packet_idx)
            {
                packet = player_packets + packet_idx;
                RACE_HUD_PACKET_LAYOUT *layout = &race_hud.packet_layout[(uint32)(packet - race_hud.packet_storage)];
                packet_y = ((uint16)layout->bounds.y) + anchor_dy;
                layout->bounds.x = (sint16)(((uint16)layout->bounds.x) + anchor_dx);
                layout->bounds.y = (sint16)packet_y;
            }

            if (cur_session->race_mode != 33)
            {
                RACE_HUD_PACKET_LAYOUT *nitro_layout = &race_hud.packet_layout[(uint32)((player_packets + 84) - race_hud.packet_storage)];
                anchor_dx = ((sint16)race_hud.pursuit_anchor[player][RACE_HUD_PURSUIT_NITRO][0]) - ((uint16)nitro_layout->bounds.x);
                anchor_dy = ((sint16)race_hud.pursuit_anchor[player][RACE_HUD_PURSUIT_NITRO][1]) - ((uint16)nitro_layout->bounds.y);
                for (uint32 packet_idx = 84; packet_idx < 94; ++packet_idx)
                {
                    packet = player_packets + packet_idx;
                    RACE_HUD_PACKET_LAYOUT *layout = &race_hud.packet_layout[(uint32)(packet - race_hud.packet_storage)];
                    packet_y = ((uint16)layout->bounds.y) + anchor_dy;
                    layout->bounds.x = (sint16)(((uint16)layout->bounds.x) + anchor_dx);
                    layout->bounds.y = (sint16)packet_y;
                }

                RACE_HUD_PACKET_LAYOUT *timer_layout = &race_hud.packet_layout[(uint32)((player_packets + 53) - race_hud.packet_storage)];
                anchor_dx = ((sint16)race_hud.pursuit_anchor[player][RACE_HUD_PURSUIT_TIMER][0]) - ((uint16)timer_layout->bounds.x);
                anchor_dy = ((sint16)race_hud.pursuit_anchor[player][RACE_HUD_PURSUIT_TIMER][1]) - ((uint16)timer_layout->bounds.y);
                for (uint32 packet_idx = 53; packet_idx < 60; ++packet_idx)
                {
                    packet = player_packets + packet_idx;
                    RACE_HUD_PACKET_LAYOUT *layout = &race_hud.packet_layout[(uint32)(packet - race_hud.packet_storage)];
                    packet_y = ((uint16)layout->bounds.y) + anchor_dy;
                    layout->bounds.x = (sint16)(((uint16)layout->bounds.x) + anchor_dx);
                    layout->bounds.y = (sint16)packet_y;
                }
            }
            sint32 radar_y = ((sint16)race_hud.pursuit_anchor[player][RACE_HUD_PURSUIT_RADAR][1]);
            RACE_HUD_PACKET_LAYOUT *radar_layout = &race_hud.packet_layout[(uint32)((player_packets + 104) - race_hud.packet_storage)];
            radar_layout->bounds.x = race_hud.pursuit_anchor[player][RACE_HUD_PURSUIT_RADAR][0];
            radar_layout->bounds.y = (sint16)radar_y;
        }
    }

    race_hud.assets_loaded = 1;
    return 1;
}

static uint32 write_panel(RACE_HUD_PACKET *packet, const uint8 color[3])
{
    uint32 coordinates;
    uint32 high;
    FUNCTION_MARKER(0x80060028, "RASHCDI.BIN");
    RACE_HUD_PACKET_LAYOUT *layout = &race_hud.packet_layout[(uint32)(packet - race_hud.packet_storage)];
    coordinates = ((uint16)layout->bounds.x) | ((uint32)((uint16)layout->bounds.y)) << 16;
    high = ((uint32)layout->bounds.height) << 16;
    packet->tile.rgbc.rgbc = ((uint32)layout->semitrans) << 25 | ((uint32)color[2]) << 16 | ((uint32)color[1]) << 8 | color[0] | 0x60000000;
    packet->tile.p[0].xy = coordinates;
    packet->tile.wh = layout->bounds.width | high;
    return high;
}

static uint32 prepare_packets(void)
{
    uint32 more_players;
    uint32 divisor;
    uint32 player;
    uint32 i;
    const RACE_HUD_TEMPLATE *packet_template;
    uint32 *const *ordering;
    sint32 remaining;
    FUNCTION_MARKER(0x8005FE24, "RASHCDI.BIN");
    uint32 hud_enabled = race_hud.enabled;
    if (!hud_enabled)
        return hud_enabled;
    race_hud.split_idx = 0;
    divisor = ((sint32)session_state.race_control.initial_progress) / 4;
    session_state.race_timing.split_ticks[3] = 0;
    session_state.race_timing.split_pos[3] = 0;
    for (i = 0; i < 3; ++i)
    {
        session_state.race_timing.split_pos[i] = divisor + (2 - i) * divisor;
        session_state.race_timing.split_ticks[i] = 0;
    }

    uint32 packets_enabled = race_hud.packets_enabled;
    if (!packets_enabled)
        return packets_enabled;
    uint32 player_count = cur_session->player_count;
    if (((sint32)player_count) <= 0)
        return player_count;
    player = 0;
    do
    {
        XASSERT(player < race_hud.packet_players && player < RACE_HUD_PLAYER_COUNT && race_hud.packet_storage && race_hud.packets[player]);

        ordering = &render_context.race_ordering.effect_ot[player];
        for (remaining = RACE_HUD_PACKET_COUNT - 1; remaining >= 0; --remaining)
        {
            RACE_HUD_PACKET *packet = race_hud.packets[player] + remaining;
            uint32 *ordering_tag = *ordering;
            RACE_HUD_PACKET_LAYOUT *layout = &race_hud.packet_layout[RACE_HUD_PACKET_COUNT * player + remaining];
            if (!layout->kind)
            {
                SPRT *sprt = &packet->sprt;
                sprt->tag = *ordering_tag | 0x4000000;
                sprt->rgbc.rgbc = ((uint32)layout->semitrans) << 25 | 0x64808080;
                packet_template = race_hud.template_refs[RACE_HUD_PACKET_COUNT * player + remaining];
                XASSERT(packet_template != NULL);
                XASSERT(packet_template);

                sprt->p[0].uv_attr = packet_template->uv[0][0] | (uint32)packet_template->uv[0][1] << 8 | (uint32)packet_template->clut << 16;
            }
            else
            {
                if (layout->kind == 1)
                {
                    TILE *tile = &packet->tile;
                    tile->tag = *ordering_tag | 0x3000000;
                    tile->rgbc.rgbc = ((uint32)layout->semitrans) << 25 | 0x60808080;
                }
                else
                {
                    DR_MODE *mode = &packet->mode;
                    (void)SetDrawMode(mode, 1, 1, 15, NULL);
                    mode->tag = *ordering_tag | 0x2000000;
                }
            }
            *ordering_tag = gpu_packet_link((uintptr)packet);
        }

        ++player;
        more_players = ((sint32)player) < ((sint32)cur_session->player_count);
    } while (more_players);
    return more_players;
}

static uint32 set_map_scale(uint32 map_height_q16)
{
    uint32 map_scale;
    FUNCTION_MARKER(0x8005ED4C, "RASHCDI.BIN");
    map_scale = (sint32)map_height_q16 > 0 ? fixed_unsigned_ratio(map_height_q16, 0xC80000) : 0 - fixed_unsigned_ratio(0 - map_height_q16, 0xC80000);
    race_hud.map_scale = map_scale;
    return map_scale;
}

static uint32 cache_layout(void)
{
    SESSION_STATE *owner;
    uint32 player;
    RACE_HUD_MAP_AREA *output;
    uint32 i;
    FUNCTION_MARKER(0x8005EC20, "RASHCDI.BIN");
    owner = cur_session;
    for (player = 0; ((sint32)player) < ((sint32)owner->player_count); ++player)
    {
        XASSERT(player < race_hud.packet_players && player < RACE_HUD_PLAYER_COUNT);

        output = &race_hud.map_area[player];
        RACE_HUD_PACKET_LAYOUT *map_layout = &race_hud.packet_layout[RACE_HUD_PACKET_COUNT * player + 104];
        for (i = 0; i < 4; ++i)
        {
            output->words[i] = map_layout->bounds.words[i];
        }

        output->center_x = (sint16)(map_layout->bounds.x + (map_layout->bounds.width >> 1));
        output->center_y = (sint16)(map_layout->bounds.y + (map_layout->bounds.height >> 1));
    }

    XASSERT(race_hud.packet_players > 0);
    XASSERT(race_hud.packet_players);

    RACE_HUD_PACKET_LAYOUT *primary_map_layout = &race_hud.packet_layout[104];
    set_map_scale(((uint32)primary_map_layout->bounds.height) << 16);
    for (i = 0; i < 15; ++i)
    {
        const LOCALIZATION_TABLE *localized_strings = font_system.strings;
        XASSERT(localized_strings && (uint32)(15u + i) < localized_strings->count);

        race_hud.message_widths[i] = font_measure_text(font_system.race_font_id, localized_strings->strings[15 + i]);
    }

    return 0;
}

uint32 race_hud_reset_display(void)
{
    static const uint16 bars[4] = {53, 60, 67, 74};
    static const uint16 separators[6] = {58, 59, 65, 66, 72, 73};
    static const uint16 labels[4] = {25, 30, 39, 44};
    static const uint16 panel_packets[6] = {19, 22, 27, 33, 36, 41};
    static const uint16 linked_height_packets[6] = {28, 23, 20, 42, 37, 34};
    static const uint16 gray_packets[4] = {72, 73, 79, 80};
    uint8 color[4];
    uint32 player;
    RACE_HUD_PACKET *packets;
    uint32 i;
    uint32 j;
    SESSION_STATE *owner;
    uint32 offset;
    const LEADERBOARD *board;
    FUNCTION_MARKER(0x80060088, "RASHCDI.BIN");
    for (i = 0; i < 4; ++i)
    {
        color[i] = (uint8)((uint32)0x00948463 >> (8 * i));
    }

    for (player = 0; ((sint32)player) < ((sint32)cur_session->player_count); ++player)
    {
        XASSERT(player < race_hud.packet_players && player < RACE_HUD_PLAYER_COUNT && race_hud.packets[player]);

        packets = race_hud.packets[player];
        RACE_HUD_BLINK *blink = race_hud.blink[player];
        blink[0].tick = 0;
        blink[0].visible = 0;
        blink[0].toggle_count = 0;
        blink[3].tick = 0;
        blink[3].visible = 0;
        blink[3].toggle_count = 0;
        blink[4].tick = 0;
        blink[4].visible = 0;
        blink[4].toggle_count = 0;
        blink[1].tick = 0;
        blink[1].visible = 0;
        blink[1].toggle_count = 0;

        RACE_HUD_PANEL *panels = race_hud.panels[player];
        panels->first_packet = 17;
        panels->last_packet = 30;
        panels[1].first_packet = 31;
        panels->mode = 0;
        panels->progress = 0;
        panels[1].mode = 0;
        panels[1].progress = 0;
        panels[1].last_packet = 44;
        RACE_HUD_DISPLAY *display = &race_hud.display[player];
        display->rank = 0;
        display->boost_count = 0;
        display->speed = 0;
        display->distance = 0;

        session_state.race_timing.travel_distance[player] = 0;
        display->target_distance = 0;
        display->item = 0;
        display->opponent_item = 0;
        display->linked_item = 0;
        display->opponent_linked_item = 0;
        display->strength = 0;
        display->input_status = 0;
        display->linked_strength = 0;
        display->opponent_linked_strength = 0;
        display->durability = 0;
        display->opponent_strength = 0;
        display->opponent_durability = 0;

        display->transition_variant = 0xFFFFFFFF;
        display->selected_rider = NULL;
        display->time_q8 = UINT32_MAX;
        for (i = 0; i < sizeof(display->reserved) / sizeof(display->reserved[0]); ++i)
        {
            display->reserved[i] = UINT32_MAX;
        }

        for (i = 0; i < 5; ++i)
        {
            for (j = 0; j < 4; ++j)
            {
                set_template(packets + bars[j] + i, race_hud_template(5));
            }
        }

        for (i = 0; i < 6; ++i)
        {
            set_template(packets + separators[i], race_hud_template(15));
        }

        for (i = 0; i < 4; ++i)
        {
            set_template(packets + labels[i], race_hud_template(61));
        }

        set_template(packets + 104, race_hud_template(18));
        for (i = 0; i < 6; ++i)
        {
            set_template(packets + panel_packets[i], race_hud_template(17));
        }
    }

    prepare_packets();
    for (player = 0; ((sint32)player) < ((sint32)cur_session->player_count); ++player)
    {
        XASSERT(player < race_hud.packet_players && player < RACE_HUD_PLAYER_COUNT && race_hud.packets[player]);

        packets = race_hud.packets[player];
        for (i = 0; i < 6; ++i)
        {
            write_panel(packets + panel_packets[i], color);
        }

        RACE_HUD_PACKET_LAYOUT *panel_layout = &race_hud.packet_layout[(uint32)((packets + 19) - race_hud.packet_storage)];
        uint32 panel_height = panel_layout->bounds.height;
        for (i = 0; i < 6; ++i)
        {
            RACE_HUD_PACKET_LAYOUT *linked_panel_layout = &race_hud.packet_layout[(uint32)((packets + linked_height_packets[i]) - race_hud.packet_storage)];
            linked_panel_layout->bounds.height = (uint16)panel_height;
        }

        owner = cur_session;
        if (owner->race_mode & 4 && (uint32)owner->race_mode != 36)
        {
            offset = owner->course_id - 56;
            board = &leaderboards[offset];
            format_time(((sint32)(board->split_ticks[3] << 8)) / 300, packets + 60);
            board = &leaderboards[cur_session->course_id - 56];
            format_time(((sint32)(board->split_ticks[0] << 8)) / 300, packets + 67);
            board = &leaderboards[cur_session->course_id - 56];
            format_time(((sint32)(board->split_ticks[0] << 8)) / 300, packets + 74);
        }
        if ((uint32)cur_session->race_mode == 44 || (uint32)cur_session->race_mode == 36)
            format_time(((sint32)(session_state.race_timing.time_limit_ticks << 8)) / 300, packets + 53);
        for (i = 0; i < 5; ++i)
        {
            RGBC *rgbc0 = &packets[67 + i].sprt.rgbc;
            RGBC *rgbc1 = &packets[74 + i].sprt.rgbc;
            rgbc0->r = 128;
            rgbc0->g = 128;
            rgbc0->b = 0;
            rgbc1->r = 129;
            rgbc1->g = 128;
            rgbc1->b = 0;
        }

        for (i = 0; i < 4; ++i)
        {
            RGBC *rgbc = &packets[gray_packets[i]].sprt.rgbc;
            rgbc->r = 128;
            rgbc->g = 128;
            rgbc->b = 0;
        }

        race_hud.player_latch[player] = 0;
    }

    return cache_layout();
}

void race_hud_close(void)
{
    RACE_HUD_PACKET *packet_storage;
    FUNCTION_MARKER(0x8005F0B8, "RASHCDI.BIN");
    packet_storage = race_hud.packet_storage;
    race_hud.enabled = 0;
    memset((void *)race_hud.template_refs, 0, sizeof(race_hud.template_refs));
    if (!packet_storage)
        return;
    gpu_packet_free(packet_storage);
    race_hud.packets[0] = NULL;
    race_hud.packet_storage = NULL;
    race_hud.packet_players = 0;
    race_hud.packets[1] = NULL;
    return;
}

static uint32 link_packet_idx(uint32 *ordering_slot, RACE_HUD_PACKET *packets, uint32 next_index, uint32 packet_index)
{
    RACE_HUD_PACKET *packet = packets + packet_index;
    uint32 *packet_tag = &packet->tag;
    uint32 *ordering_tag = ordering_slot;
    RACE_HUD_PACKET_LAYOUT *layout = &race_hud.packet_layout[(uint32)(packet - race_hud.packet_storage)];
    sint32 type = layout->kind;
    uint32 next_packet_byte_offset = 36 * next_index;
    FUNCTION_MARKER(0x8005FA68, "RASHCDG.BIN");
    *packet_tag = race_hud_packet_words[type] << 24 | (*ordering_tag);
    *ordering_tag = gpu_packet_link((uintptr)(packets + next_index));
    return next_packet_byte_offset;
}

static uint32 reset_minimap_clip(uint32 player_index)
{
    sint32 x = (sint16)(uint16)render_context.psyq.draw_cache.clip.x;
    sint32 y = (sint16)(uint16)render_context.psyq.draw_cache.clip.y;
    uint32 *ordering_slot = render_context.race_ordering.player_hud_ot[player_index];

    FUNCTION_MARKER(0x800C5618, "RASHCDG.BIN");
    return render_draw_area(x, y, 384, 240, ordering_slot);
}

static uint32 draw_target_label(uint32 *packet_base, RACE_HUD_PACKET *label_packet, uint32 player_index)
{
    uint32 selected = cur_session->target_player;
    XASSERT(actor_pool_state[0].allocation.reservation && selected < actor_pool_state[0].capacity && selected < RIDER_ACTOR_LIMIT);

    RIDER_ACTOR *player = &rider_actors[selected];
    RIDER_STATE *descriptor = player->descriptor;
    XASSERT(descriptor);

    FUNCTION_MARKER(0x8005FAC4, "RASHCDG.BIN");
    RACE_HUD_PACKET_LAYOUT *label_layout = &race_hud.packet_layout[(uint32)(label_packet - race_hud.packet_storage)];
    uint8 *hd_text_begin0 = cur_render_context->packet_cursor;
    text_draw_id(font_system.race_font_id, descriptor->label_id, label_layout->bounds.x, label_layout->bounds.y, render_context.race_ordering.player_hud_ot[player_index], 0x00808080);
    hd_ui_hud_span(hd_text_begin0, cur_render_context->packet_cursor, race_hud.display_mode == 2 ? (player_index ? HD_UI_CANVAS_RIGHT : HD_UI_CANVAS_LEFT) : HD_UI_RIGHT, player_index);
    return 0;
}

static RIDER_ACTOR *choose_opponent(RIDER_ACTOR *rider)
{
    sint32 count = actor_pool_state[0].active_count;
    SESSION_STATE *game_state = cur_session;
    uint32 actor_id = rider->motion.descriptor.state.tag;
    uint32 route_limited = actor_route_is_blocked(&rider->motion.spatial, &rider->motion.descriptor);
    uint32 best_distance = 0x7FFF0000;
    sint32 best_index = -1;
    sint32 index;

    FUNCTION_MARKER(0x8008B84C, "RASHCDG.BIN");
    for (index = 0; index < count; ++index)
    {
        RIDER_ACTOR *candidate;
        RIDER_STATE *descriptor;

        XASSERT(actor_pool_state[0].allocation.reservation && (uint32)index < actor_pool_state[0].capacity && (uint32)index < RIDER_ACTOR_LIMIT);

        candidate = &rider_actors[index];
        descriptor = candidate->descriptor;
        if ((uint32)candidate->motion.descriptor.state.tag != actor_id)
        {
            uint32 eligible = (uint32)candidate->motion.descriptor.state.tag < game_state->player_count;

            if (!eligible)
            {
                XASSERT(descriptor);

                eligible = (descriptor->kind_flags & 0xFu) != 2 || candidate->speed.flags & 0x10;
            }
            if (eligible && (!route_limited || candidate->motion.spatial.road_position.route_key == rider->motion.spatial.road_position.route_key))
            {
                uint32 delta = (candidate->motion.spatial.race_progress - (uint32)rider->motion.spatial.race_progress) << 4;
                uint32 distance = (sint32)delta < 0 ? 0 - delta : delta;

                if (distance < best_distance)
                {
                    best_distance = distance;
                    best_index = index;
                }
            }
        }
    }
    return best_index < 0 ? NULL : &rider_actors[best_index];
}

static uint32 shift_packets(RACE_HUD_PACKET *packets, sint32 dy, sint32 packet_idx, sint32 last_packet)
{
    uint32 range_complete = last_packet < packet_idx;
    FUNCTION_MARKER(0x8005F9B0, "RASHCDG.BIN");
    if (range_complete)
        return range_complete;
    XASSERT(packet_idx >= 0 && last_packet < RACE_HUD_PACKET_COUNT);

    while (packet_idx <= last_packet)
    {
        RACE_HUD_PACKET *packet = packets + packet_idx;
        uint32 storage_idx = (uint32)(packet - race_hud.packet_storage);
        RACE_HUD_PACKET_LAYOUT *layout = &race_hud.packet_layout[storage_idx];
        layout->bounds.y = (sint16)((uint16)((uint16)layout->bounds.y + dy));
        if (!layout->kind)
        {
            const RACE_HUD_TEMPLATE *source = race_hud.template_refs[storage_idx];
            XASSERT(source);

            uint32 packed = source->width | (uint32)source->height << 16;
            packet->sprt.p[0].xy.xy = layout->bounds.xy;
            setWH(&packet->sprt, source->width, source->height);
            layout->bounds.wh = packed;
        }
        if (layout->kind == 1)
            packet->tile.p[0].xy = (uint16)layout->bounds.x | (uint32)(uint16)layout->bounds.y << 16;
        ++packet_idx;
        range_complete = last_packet < packet_idx;
    }
    return range_complete;
}

static uint32 set_minimap_clip(uint32 player_index)
{
    RENDER_CONTEXT *context = cur_render_context;
    uint32 selected = context->disp_idx;
    DRAWENV *draw = &context->env[selected].draw;
    const RACE_HUD_MAP_AREA *area = &race_hud.map_area[player_index];
    sint32 x = (sint16)((uint16)area->x + ((uint16)draw->ofs[0]));
    sint32 y = (sint16)((uint16)area->y + ((uint16)draw->ofs[1]));

    FUNCTION_MARKER(0x800C5558, "RASHCDG.BIN");
    return render_draw_area(x, y, (sint16)(uint16)area->width, (sint16)(uint16)area->height, render_context.race_ordering.player_hud_ot[player_index]);
}

static uint32 update_panel(RACE_HUD_PACKET *packets, RACE_HUD_PANEL *state, uint32 reverse)
{
    sint32 mode = state->mode;
    sint32 progress = state->progress;
    sint32 step;

    FUNCTION_MARKER(0x8005F834, "RASHCDG.BIN");
    if (mode == 0)
    {
        progress = reverse ? 0 : progress + 1;
        state->progress = progress;
        if (progress != ((sint32)state->delay_ticks))
            return 1;
        state->mode = 1;
        state->progress = 0;
        return 1;
    }
    if (mode == 1)
    {
        if (reverse)
        {
            state->mode = 3;
            return 3;
        }
        step = ((sint32)state->travel) - progress;
        if (((sint32)state->extend_step) < step)
            step = state->extend_step;
        shift_packets(packets, (sint16)(step * state->delta_y), state->first_packet, state->last_packet);
        progress += step;
        state->progress = progress;
        if (progress != ((sint32)state->travel))
            return progress;
        state->mode = 2;
        state->progress = 0;
        return 2;
    }
    if (mode == 2)
    {
        if (reverse)
        {
            state->mode = 3;
            state->progress = state->travel;
        }
        return 3;
    }
    if (mode == 3)
    {
        step = progress;
        if (((sint32)state->retract_step) < step)
            step = state->retract_step;
        shift_packets(packets, (sint16)(0 - step * state->delta_y), state->first_packet, state->last_packet);
        progress -= step;
        state->progress = progress;
        if (!progress)
        {
            state->mode = 0;
            state->progress = 0;
        }
        return progress;
    }
    return 3;
}

static void update_animations(RIDER_ACTOR *rider, RACE_HUD_PACKET *packets, RACE_HUD_PANEL *animation, uint32 player_index, uint32 hide_second)
{
    SESSION_STATE *game_state = cur_session;

    FUNCTION_MARKER(0x80063408, "RASHCDG.BIN");
    if (((sint8)game_state->mode) != 1 || rider->descriptor->flags & 0x40)
        return;
    update_panel(packets, animation, (uint32)(race_hud.refresh_requested[player_index] || session_state.race_control.demo_mode || race_hud.player_suppressed[player_index]));
    update_panel(packets, animation + 1, (uint32)(hide_second || session_state.race_control.demo_mode || race_hud.player_suppressed[player_index]));
    race_hud.refresh_requested[player_index] = 0;
    return;
}

static uint32 emit_flat_quad(const uint16 vertices[8], const uint8 color[3], uint32 mode, uint32 player_index)
{
    RENDER_CONTEXT *context = cur_render_context;
    uint8 *packet = context->packet_cursor;
    uint32 *ordering_slot = render_context.race_ordering.player_hud_ot[player_index];
    uint32 index;
    POLY_F4 *poly;
    uint32 *ordering_tag;
    static const uint8 order[8] = {0, 1, 2, 3, 6, 7, 4, 5};

    if ((sint64)(packet - context->packet_storage) + 24 >= packet_queue.limit_offset)
        packet = packet_queue_reserve(packet, 24);
    XASSERT(context->packet_storage && sizeof(POLY_F4) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(POLY_F4)));

    poly = (POLY_F4 *)packet;
    ordering_tag = ordering_slot;
    poly->tag = *ordering_tag | 0x05000000;
    poly->rgbc.rgbc = (mode | 0x29) << 24 | (uint32)color[2] << 16 | (uint32)color[1] << 8 | color[0];
    *ordering_tag = gpu_packet_link((uintptr)packet);
    for (index = 0; index < 4; ++index)
    {
        poly->p[index].x = vertices[order[2 * index]];
        poly->p[index].y = vertices[order[2 * index + 1]];
    }
    context = cur_render_context;
    XASSERT(context->packet_storage && 24 <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (24));

    hd_ui_hud_region(packet, 24, race_hud.display_mode == 2 ? (player_index ? HD_UI_CANVAS_RIGHT : HD_UI_CANVAS_LEFT) : HD_UI_RIGHT, player_index);
    context->packet_cursor = packet + 24;
    return 0x800D6CB8;
}

static uint32 draw_minimap_marker(sint32 position_x, sint32 position_z, sint32 angle, uint32 player_index, uint32 marker_type)
{
    static const uint8 marker_colors[][3] = {
        {255, 255, 255},
        {255, 0,   255},
        {255, 255, 0  },
        {196, 0,   0  },
        {0,   0,   255},
        {255, 0,   255},
    };

    sint32 x = (sint32)fixed_mul(race_hud.map_scale, position_x);
    sint32 y = (sint32)fixed_mul(race_hud.map_scale, position_z);
    uint32 packed = ((uint16)rsin(angle & 0xFFF)) | (uint32)(uint16)rcos(angle & 0xFFF) << 16;
    sint32 sine = (sint16)packed * 16;
    sint32 cosine = (sint16)(packed >> 16) * 16;
    sint32 rotated_x = (uint32)fixed_mul(cosine, x) - (uint32)fixed_mul(sine, y);
    sint32 rotated_y = (uint32)fixed_mul(sine, x) + (uint32)fixed_mul(cosine, y);
    const RACE_HUD_MAP_AREA *area = &race_hud.map_area[player_index];
    sint32 center_x = (sint16)((uint16)area->center_x + (uint32)(rotated_x >> 16));
    sint32 center_y = (sint16)((uint16)area->center_y - (uint32)(rotated_y >> 16));
    sint16 vertices[8];
    sint32 half_width;
    sint32 half_height;

    if (center_x < (sint16)(uint16)area->x || center_x > (sint16)(uint16)area->x + (sint16)(uint16)area->width - 1 || center_y < (sint16)(uint16)area->y || center_y > (sint16)(uint16)area->y + (sint16)(uint16)area->height - 1)
        return 1;
    half_width = marker_type ? (marker_type == 5 ? 2 : 1) : 3;
    half_height = marker_type ? (marker_type == 5 ? 3 : 2) : 3;
    vertices[0] = (sint16)(marker_type ? center_x - half_width : center_x);
    vertices[1] = (sint16)(center_y - half_height);
    vertices[2] = (sint16)(marker_type ? center_x + half_width : center_x);
    vertices[3] = (sint16)(center_y - half_height);
    vertices[4] = (sint16)(center_x + half_width);
    vertices[5] = (sint16)(center_y + half_height);
    vertices[6] = (sint16)(center_x - half_width);
    vertices[7] = (sint16)(center_y + half_height);
    XASSERT(!(marker_type >= sizeof(marker_colors) / sizeof(marker_colors[0])));

    return emit_flat_quad((const uint16 *)vertices, marker_colors[marker_type], 0, player_index);
}

static uint32 update_blink(RACE_HUD_BLINK *state)
{
    SESSION_STATE *game_state = cur_session;
    uint32 interval = (state->visible ? state->on_ticks : state->off_ticks);
    uint32 current = game_state->race_ticks;
    uint32 anchor = state->anchor_tick;
    sint32 delta = anchor ? ((sint32)(current - anchor)) : 0;
    uint32 in_or_after = 1;
    uint32 outside = 0;
    uint32 mode = game_state->mode;

    FUNCTION_MARKER(0x80013E64, "SLUS_010.53");
    if (mode - 3 < 2)
        return 1;
    if (delta)
    {
        uint32 reaches = 0;

        in_or_after = (sint32)state->delay_ticks >= delta;
        if ((sint32)state->delay_ticks < delta)
            reaches = ((sint32)((sint32)state->delay_ticks + state->duration_ticks)) >= delta;
        if (!in_or_after)
            outside = !reaches;
    }
    if (in_or_after && ((sint32)(state->tick + interval)) < ((sint32)current))
    {
        sint32 count = ((sint32)state->toggle_count) + 1;

        state->visible ^= 1;
        state->toggle_count = count;
        state->tick = current;
        if (count >= 17)
        {
            state->toggle_count = -60;
            return (uint32)-60;
        }
        return 1;
    }
    if (anchor)
    {
        uint32 window_not_expired = !outside;

        if (!in_or_after)
        {
            state->visible = window_not_expired;
            if (outside)
                state->anchor_tick = 0;
        }
        return window_not_expired;
    }
    return 0;
}

static const RACE_HUD_TEMPLATE *race_hud_template(uint32 idx)
{
    return idx < RACE_HUD_TEMPLATE_COUNT ? &race_hud.templates[idx] : NULL;
}

static uint32 set_template(RACE_HUD_PACKET *packet, const RACE_HUD_TEMPLATE *template_data)
{
    RACE_HUD_PACKET_LAYOUT *layout = &race_hud.packet_layout[(uint32)(packet - race_hud.packet_storage)];
    sint32 state = layout->kind;
    uint32 packed;
    FUNCTION_MARKER(0x80013AF8, "SLUS_010.53");
    if (state == 0 || state == 1)
    {
        XASSERT(template_data != NULL);
        XASSERT(template_data);
    }
    if (state == 1)
    {
        layout->bounds.width = template_data->width;
        layout->bounds.height = template_data->height;
        return template_data->height;
    }
    if (state != 0)
        return 1;
    race_hud.template_refs[(uint32)(packet - race_hud.packet_storage)] = template_data;
    layout->bounds.width = template_data->width;
    layout->bounds.height = template_data->height;
    packed = template_data->width | ((uint32)template_data->height) << 16;
    SPRT *sprt = &packet->sprt;
    sprt->p[0].xy.xy = layout->bounds.xy;
    setWH(sprt, template_data->width, template_data->height);
    layout->bounds.wh = packed;
    return packed;
}

static uint32 draw_minimap_riders(const ACTOR_SPATIAL *subject, uint32 type_filter, sint32 angle, uint32 player_index)
{
    uint32 index = 0;
    sint32 remaining = (*actor_pools[0].last_idx);
    RACE_HUD_BLINK *marker_state = race_hud.blink[player_index];

    FUNCTION_MARKER(0x800C569C, "RASHCDG.BIN");
    while (remaining >= 0)
    {
        RIDER_ACTOR *rider;
        XASSERT(actor_pool_state[0].allocation.reservation && index < actor_pool_state[0].capacity && index < RIDER_ACTOR_LIMIT);

        rider = &rider_actors[index];
        uint32 owner = rider->motion.descriptor.state.tag;

        if ((uint16)rider->motion.spatial.participation_flags.word && owner != player_index)
        {
            const RIDER_BODY_STATE *body = rider_body_require(rider->motion.body);
            const ACTOR_SPATIAL *source = body->mode < 3 ? &rider->motion.spatial : &body->spatial;
            sint32 relative_x = source->position.x - subject->position.x;
            sint32 relative_z = source->position.z - subject->position.z;
            SESSION_STATE *game_state = cur_session;
            uint32 marker_type = 0;
            uint32 flags = game_state->race_mode;
            int draw = 1;

            if (owner >= game_state->player_count || player_index != owner)
            {
                XASSERT(rider->descriptor);

                uint32 type = rider->descriptor->kind_flags & 0xF;

                if (type == (type_filter & 0xF))
                    marker_type = 2;
                else if (type == 2)
                    marker_type = 4;
                else
                    marker_type = flags == 44 ? 4 : 3;
            }
            if (flags & 0x10 && owner == (player_index ^ 1))
                draw = 0;
            else if (flags & 1 && owner != player_index && owner == game_state->target_player)
                draw = 0;
            if (!draw)
            {
                update_blink(marker_state + 2);
                marker_type = 5;
                draw = marker_state[2].visible != 0;
            }
            if (draw)
                draw_minimap_marker(relative_x, relative_z, angle, player_index, marker_type);
        }
        --remaining;
        ++index;
    }
    return draw_minimap_marker(0, 0, angle, player_index, 0);
}

static uint32 draw_minimap_state(RIDER_ACTOR *rider, uint32 player_index, uint32 inhibited)
{
    const RIDER_BODY_STATE *body;
    const ACTOR_SPATIAL *subject;
    uint32 active;
    sint32 angle;

    FUNCTION_MARKER(0x800C52A8, "RASHCDG.BIN");
    if (inhibited)
        return inhibited;
    inhibited = race_hud.player_suppressed[player_index];
    if (inhibited)
        return inhibited;
    body = rider_body_require(rider->motion.body);
    active = body->mode < 3;
    subject = active ? &rider->motion.spatial : &body->spatial;
    if (!subject)
        return active;
    active = (uint16)subject->participation_flags.word;
    if (!active)
        return active;
    reset_minimap_clip(player_index);
    angle = fixed_atan2_angle(subject->world_basis.values[6] * 16, subject->world_basis.values[8] * 16);
    if (angle < 0)
        angle += 4096;
    XASSERT(rider->descriptor);

    draw_minimap_riders(subject, rider->descriptor->kind_flags, angle, player_index);
    return set_minimap_clip(player_index);
}

static uint32 draw_minimap(RIDER_ACTOR *rider, uint32 player_index)
{
    FUNCTION_MARKER(0x800C52A0, "RASHCDG.BIN");
    return draw_minimap_state(rider, player_index, session_state.race_control.demo_mode);
}

static void draw_rider_labels(RACE_HUD_PACKET *packets, uint32 player_index, RACE_HUD_PANEL *configuration)
{
    uint32 *ordering_slot = render_context.race_ordering.player_hud_ot[player_index];
    RIDER_ACTOR *selected;
    RIDER_ACTOR *other;
    FUNCTION_MARKER(0x80061E50, "RASHCDG.BIN");
    if (configuration->mode != 2)
    {
        RIDER_ACTOR *primary = rider_actor_roots.primary;
        uint32 selected_index;
        XASSERT(primary);

        selected_index = (uint32)(primary - rider_actors) + player_index;
        XASSERT(actor_pool_state[0].allocation.reservation && selected_index < actor_pool_state[0].capacity && selected_index < RIDER_ACTOR_LIMIT);

        selected = &rider_actors[selected_index];
        XASSERT(selected->descriptor);

        RACE_HUD_PACKET_LAYOUT *player_label_layout = &race_hud.packet_layout[(uint32)((packets + 17) - race_hud.packet_storage)];
        uint8 *hd_label_begin = cur_render_context->packet_cursor;
        text_draw_id(font_system.race_font_id, selected->descriptor->label_id, player_label_layout->bounds.x, player_label_layout->bounds.y, ordering_slot, 0x00808080);
        hd_ui_hud_span(hd_label_begin, cur_render_context->packet_cursor, HD_UI_LEFT, player_index);
    }
    other = race_hud.opponent[player_index];
    if (other && configuration[1].mode != 2)
    {
        RACE_HUD_PACKET_LAYOUT *opponent_label_layout = &race_hud.packet_layout[(uint32)((packets + 31) - race_hud.packet_storage)];
        uint8 *hd_label_begin = cur_render_context->packet_cursor;
        text_draw_id(font_system.race_font_id, other->descriptor->label_id, opponent_label_layout->bounds.x, opponent_label_layout->bounds.y, ordering_slot, 0x00808080);
        hd_ui_hud_span(hd_label_begin, cur_render_context->packet_cursor, HD_UI_RIGHT, player_index);
    }
}

static uint32 link_packet(uint32 *ordering_slot, RACE_HUD_PACKET *packet)
{
    uint32 *packet_tag = &packet->tag;
    uint32 *ordering_tag = ordering_slot;
    RACE_HUD_PACKET_LAYOUT *layout = &race_hud.packet_layout[(uint32)(packet - race_hud.packet_storage)];
    sint32 type = layout->kind;
    uint32 tag = race_hud_packet_words[type] << 24 | (*ordering_tag);
    *packet_tag = tag;
    *ordering_tag = gpu_packet_link((uintptr)packet);
    return tag;
}

static void init_template_packet(RACE_HUD_PACKET *packet, const RACE_HUD_TEMPLATE *entry)
{
    uint32 packed;
    RACE_HUD_PACKET_LAYOUT *layout = &race_hud.packet_layout[(uint32)(packet - race_hud.packet_storage)];
    if (layout->kind != 0)
        return;
    XASSERT(entry != NULL);
    XASSERT(entry);

    SPRT *sprt = &packet->sprt;
    packed = entry->width | ((uint32)entry->height) << 16;
    sprt->p[0].uv_attr = entry->uv[0][0] | (uint32)entry->uv[0][1] << 8 | (uint32)entry->clut << 16;
    sprt->p[0].xy.xy = layout->bounds.xy;
    setWH(sprt, entry->width, entry->height);
    layout->bounds.wh = packed;
}

static void init_digit_packet(RACE_HUD_PACKET *packet, uint32 digit)
{
    init_template_packet(packet, race_hud_template(5 + digit));
}

static uint32 format_time(sint32 time_q8, RACE_HUD_PACKET *packets)
{
    sint32 minute_tens;
    sint32 minute_units;
    sint32 second_tens;
    sint32 second_units;
    sint32 tenths;
    sint32 remainder_q8;

    FUNCTION_MARKER(0x80013B90, "SLUS_010.53");
    if (time_q8 < 0 || time_q8 > RACE_HUD_TIME_LIMIT_Q8)
        return 0;
    minute_tens = (time_q8 / 600) >> 8;
    remainder_q8 = time_q8 - 153600 * minute_tens;
    minute_units = (remainder_q8 / 60) >> 8;
    remainder_q8 -= 15360 * minute_units;
    second_tens = (remainder_q8 / 10) >> 8;
    remainder_q8 -= 2560 * second_tens;
    second_units = remainder_q8 >> 8;
    tenths = (10 * (remainder_q8 - (second_units << 8))) >> 8;
    if (tenths >= 10)
        tenths = 0;
    init_template_packet(packets, race_hud_template(5u + minute_tens));
    init_template_packet(packets + 1, race_hud_template(5u + minute_units));
    init_template_packet(packets + 2, race_hud_template(5u + second_tens));
    init_template_packet(packets + 3, race_hud_template(5u + second_units));
    init_template_packet(packets + 4, race_hud_template(5u + tenths));
    return second_units & 1;
}

static uint32 draw_outcome(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_BLINK *state, RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x8005FE58, "RASHCDG.BIN");
    if (rider->motion.descriptor.state.geometry_kind < 18)
    {
        uint32 toggle_count = state[4].toggle_count;
        if (((sint32)toggle_count) <= 0)
        {
            state[4].toggle_count = 0;
            return toggle_count;
        }
        update_blink(state + 4);
        uint32 visible = state[4].visible;
        if (visible)
            return link_packet(ordering_slot, packets + 4);
        return visible;
    }
    if (!(((sint32)state[3].toggle_count) < 3 ? state[3].visible : 1))
        return 0x80060000;
    uint32 below_outcome_min = session_state.race_control.outcome_flags < 2;
    if (below_outcome_min)
        return below_outcome_min;
    uint32 below_outcome_max = session_state.race_control.outcome_flags < 9;
    if (below_outcome_max)
        return link_packet(ordering_slot, packets + 1);
    return below_outcome_max;
}

static uint32 stop_transition_voice(void)
{
    uint32 stop_reply;

    FUNCTION_MARKER(0x80016528, "SLUS_010.53");
    stop_reply = audio_voice_stop(race_audio_slot_state.split_screen_voice);
    race_audio_slot_state.split_screen_voice = (uint32)0;
    return stop_reply;
}

static uint32 draw_transition(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *hud_display, struct RIDER_ACTOR *rider)
{
    RACE_HUD_PACKET *packet = packets + 52;
    RIDER_STATE *rider_state = rider->descriptor;
    FUNCTION_MARKER(0x8005FF84, "RASHCDG.BIN");
    if ((rider_state->flags & 0x60) == 0x40)
    {
        sint32 whole_transition_ticks = (sint32)session_state.race_control.transition_ticks >> 16;
        sint32 variant_limit_delta = 2 - whole_transition_ticks;
        sint32 variant = whole_transition_ticks + (((sint32)session_state.race_control.transition_ticks < 0) ? (-whole_transition_ticks) : 0) + 1;
        const RACE_HUD_TEMPLATE *transition_template;
        if (variant_limit_delta < 0)
            variant += variant_limit_delta;
        transition_template = race_hud_template(57u + variant);
        RACE_HUD_PACKET_LAYOUT *transition_layout = &race_hud.packet_layout[(uint32)(packet - race_hud.packet_storage)];
        if (transition_layout->kind == 0)
        {
            XASSERT(transition_template != NULL);
            XASSERT(transition_template);

            uint32 packed_uv_clut = transition_template->uv[0][0] | (uint32)transition_template->uv[0][1] << 8 | (uint32)transition_template->clut << 16;
            uint32 packed_xy = transition_layout->bounds.xy;
            uint32 width;
            uint32 height;
            uint32 packed_size;
            sint32 packet_kind;
            packet->sprt.p[0].uv_attr = packed_uv_clut;
            width = transition_template->width;
            height = transition_template->height;
            packet_kind = transition_layout->kind;
            packet->sprt.p[0].xy.xy = packed_xy;
            packed_size = width | height << 16;
            if (packet_kind)
                packet->tile.wh = packed_size;
            else
                setWH(&packet->sprt, width, height);
            transition_layout->bounds.wh = packed_size;
        }
        if (hud_display->transition_variant != ((uint32)variant))
        {
            race_audio_play_positioned_sound(0, 0, 76, 0);
            race_audio_play_positioned_sound(0, 0, 75, 0);
            race_audio_play_positioned_sound(0, 0, 29, 0);
        }
        hud_display->transition_variant = variant;
        return link_packet(ordering_slot, packet);
    }
    if (hud_display->transition_variant)
    {
        if ((cur_session->race_mode & 1u) == 0)
        {
            race_audio_play_positioned_sound(0, 0, 65, 0);
            race_audio_play_positioned_sound(0, 0, 106, 0);
            race_audio_play_positioned_sound(0, 0, 80, 0);
        }
        uint32 stop_reply = stop_transition_voice();
        hud_display->transition_variant = 0;
        return stop_reply;
    }
    return 0x80060000;
}

static uint32 draw_speed(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, RIDER_ACTOR *rider)
{
    const RIDER_BODY_STATE *body = rider_body_require(rider->motion.body);
    sint32 speed_q8 = (body->mode - 3 < 2) ? 0 : (rider->motion.spatial.speed >> 8);
    RACE_HUD_PACKET *first_packet = packets + 10;
    RACE_HUD_PACKET *last_packet = packets + 12;
    FUNCTION_MARKER(0x80060178, "RASHCDG.BIN");
    if (state->speed != ((uint32)speed_q8))
    {
        sint32 display_speed_q8 = (sint32)fixed_mul(speed_q8, 146599);
        uint32 speed_hundreds;
        uint32 speed_tens;
        uint32 speed_units;
        state->speed = speed_q8;
        if (display_speed_q8 < 0)
            display_speed_q8 = 0;
        speed_hundreds = display_speed_q8 / 25600u;
        display_speed_q8 -= (sint32)(25600 * speed_hundreds);
        speed_tens = display_speed_q8 / 2560u;
        speed_units = (display_speed_q8 - 2560 * speed_tens) >> 8;
        init_digit_packet(first_packet, speed_hundreds);
        init_digit_packet(packets + 11, speed_tens);
        init_digit_packet(last_packet, speed_units);
    }
    RACE_HUD_PACKET_LAYOUT *tail_layout = &race_hud.packet_layout[(uint32)(last_packet - race_hud.packet_storage)];
    uint32 tail_tag = race_hud_packet_words[tail_layout->kind] << 24 | (*ordering_slot);
    last_packet->tag = tail_tag;
    uint32 chain_head = gpu_packet_link((uintptr)first_packet);
    *ordering_slot = chain_head;
    return chain_head;
}

static uint32 draw_distance(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, uint32 player_index)
{
    RACE_HUD_PACKET *first_packet = packets + 13;
    RACE_HUD_PACKET *last_packet = packets + 16;
    FUNCTION_MARKER(0x800603E4, "RASHCDG.BIN");
    if ((race_hud.frame_no & 7) == 7)
    {
        sint32 distance_q8 = (sint32)fixed_mul(session_state.race_timing.travel_distance[player_index], 40);
        if (state->distance != ((uint32)distance_q8))
        {
            sint32 distance_tens;
            sint32 distance_units;
            sint32 distance_tenths;
            sint32 remainder_q8;
            state->distance = distance_q8;
            if (distance_q8 >= 25600)
                distance_q8 %= 25600;
            distance_tens = (distance_q8 / 10) >> 8;
            remainder_q8 = distance_q8 - ((sint32)(2560u * distance_tens));
            distance_units = remainder_q8 >> 8;
            distance_tenths = (10 * (remainder_q8 - ((sint32)(((uint32)distance_units) << 8)))) >> 8;
            if (distance_tens >= 10)
                distance_tens = 0;
            if (distance_units >= 10)
                distance_units = 0;
            if (distance_tenths >= 10)
                distance_tenths = 0;
            init_template_packet(first_packet, race_hud_template(20u + distance_tens));
            init_template_packet(packets + 14, race_hud_template(20u + distance_units));
            init_template_packet(packets + 15, race_hud_template(53));
            init_template_packet(last_packet, race_hud_template(20u + distance_tenths));
        }
    }
    RACE_HUD_PACKET_LAYOUT *tail_layout = &race_hud.packet_layout[(uint32)(last_packet - race_hud.packet_storage)];
    uint32 tail_tag = race_hud_packet_words[tail_layout->kind] << 24 | (*ordering_slot);
    last_packet->tag = tail_tag;
    uint32 chain_head = gpu_packet_link((uintptr)first_packet);
    *ordering_slot = chain_head;
    return chain_head;
}

static uint32 draw_rank_state(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, RIDER_ACTOR *rider, uint32 flags, uint32 player_index, RACE_HUD_BLINK *blink_state, SESSION_STATE *game_state)
{
    uint32 rank;
    FUNCTION_MARKER(0x800606F8, "RASHCDG.BIN");
    if (game_state->race_mode & 4 || session_state.race_control.demo_mode || race_hud.player_suppressed[player_index] && rider->descriptor->rank != 0xFF)
        return 2147876864;
    rank = state->rank;
    if (race_hud.frame_no & 1)
    {
        uint32 nearest;
        uint32 distance = road_distance_to_junction(&rider->motion.spatial.road_position, &nearest, 0);
        uint32 next_rank = rank;
        if (rider->motion.spatial.road_position.route_key >> 16 == 0 && distance > 0xA0000)
            next_rank = rider_compute_race_rank(rider, 0);
        if (next_rank != rank && ((sint32)next_rank) < 20)
        {
            uint32 digit = next_rank;
            uint32 tens = 0;
            uint32 other = actor_pool_state[0].first_free;
            uint32 other_tens = 0;
            state->rank = next_rank;
            rank = next_rank;
            if (digit >= 10)
            {
                digit -= 10;
                tens = 1;
            }
            if (tens)
                init_template_packet(packets + 45, race_hud_template(5 + tens));
            init_template_packet(packets + 46, race_hud_template(5 + digit));
            init_template_packet(packets + 47, race_hud_template(52));
            if (other >= 10)
            {
                other -= 10;
                other_tens = 1;
            }
            if (other_tens)
                init_template_packet(packets + 48, race_hud_template(20 + other_tens));
            init_template_packet(packets + 49, race_hud_template(20 + other));
        }
    }
    {
        ROAD_INTERSECTION_REFERENCE linked = rider->motion.spatial.intersection;
        uint32 low_speed = ((sint32)fixed_mul(rider->motion.spatial.race_progress, 40)) < 4096;
        uint32 enabled = road_intersection_present(linked) ? (road_intersection_members(linked) >> (rider->motion.descriptor.state.tag & 31u) & 1u) : 0;
        if (low_speed && enabled)
        {
            if (!session_state.race_control.demo_mode && !(flags & 2) && !race_hud.player_suppressed[player_index])
                update_blink(blink_state + 2);
        }
        if (!(low_speed && enabled) || blink_state[2].visible)
        {
            RACE_HUD_PACKET *packet = packets + 46;
            RACE_HUD_PACKET *chain_head = (rank < 10) ? packet : (packets + 45);
            RACE_HUD_PACKET_LAYOUT *rank_layout = &race_hud.packet_layout[(uint32)(packet - race_hud.packet_storage)];
            sint32 type = rank_layout->kind;
            packet->tag = race_hud_packet_words[type] << 24 | (*ordering_slot);
            *ordering_slot = gpu_packet_link((uintptr)chain_head);
        }
    }
    {
        RACE_HUD_PACKET *packet = packets + 49;
        RACE_HUD_PACKET *chain_head = (actor_pool_state[0].first_free < 10) ? packet : (packets + 48);
        RACE_HUD_PACKET_LAYOUT *rider_count_layout = &race_hud.packet_layout[(uint32)(packet - race_hud.packet_storage)];
        sint32 type = rider_count_layout->kind;
        packet->tag = race_hud_packet_words[type] << 24 | (*ordering_slot);
        *ordering_slot = gpu_packet_link((uintptr)chain_head);
        return link_packet(ordering_slot, packets + 47);
    }
}

static uint32 draw_rank(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, RIDER_ACTOR *rider, uint32 flags, uint32 player_index, RACE_HUD_BLINK *blink_state)
{
    FUNCTION_MARKER(0x800606F0, "RASHCDG.BIN");
    return draw_rank_state(ordering_slot, packets, state, rider, flags, player_index, blink_state, cur_session);
}

static sint32 clamp_meter(sint32 meter_level)
{
    if (meter_level < 2)
        return 2;
    if (meter_level > 127)
        return 127;
    return meter_level;
}

static void update_meter_packet(RACE_HUD_PACKET *packet, sint32 meter_level, RACE_HUD_BLINK *blink_state, SESSION_STATE *game_state)
{
    static const uint32 meter_colors[] = {0x001818A5, 0x0029D6D6, 0x00187B29};
    sint32 phase;
    uint32 width;
    if (meter_level < 33)
    {
        if (game_state->mode - 3 >= 2u)
            update_blink(blink_state + 6);
        phase = 1 - ((sint32)blink_state[6].visible);
    }
    else if (meter_level < 65)
    {
        phase = 1;
    }
    else
    {
        phase = (meter_level < 97) ? 2 : 3;
    }
    width = phase ? ((uint32)(meter_level >> 2)) : 0;
    if (phase && width < 4)
        width = 4;
    RACE_HUD_PACKET_LAYOUT *meter_layout = &race_hud.packet_layout[(uint32)(packet - race_hud.packet_storage)];
    meter_layout->bounds.width = ((uint16)width);
    if (phase > 0)
        --phase;
    packet->tile.rgbc.rgbc = 0x60000000 | (uint32)meter_layout->semitrans << 25 | meter_colors[phase];
    packet->tile.p[0].xy = ((uint16)meter_layout->bounds.x) | (uint32)(uint16)meter_layout->bounds.y << 16;
    packet->tile.wh = meter_layout->bounds.width | (uint32)meter_layout->bounds.height << 16;
}

static uint32 link_packet_range(uint32 *ordering_slot, RACE_HUD_PACKET *tag_packet, RACE_HUD_PACKET *first_packet)
{
    uint32 *packet_tag = &tag_packet->tag;
    uint32 *ordering_tag = ordering_slot;
    RACE_HUD_PACKET_LAYOUT *tail_layout = &race_hud.packet_layout[(uint32)(tag_packet - race_hud.packet_storage)];
    sint32 type = tail_layout->kind;
    uint32 tag = race_hud_packet_words[type] << 24 | (*ordering_tag);
    *packet_tag = tag;
    *ordering_tag = gpu_packet_link((uintptr)first_packet);
    return tag;
}

static uint32 update_status(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, struct RIDER_ACTOR *rider, uint32 player_index, RACE_HUD_PANEL *configuration, RACE_HUD_BLINK *blink_state, uint32 display_flags)
{
    RIDER_STATE *descriptor = rider->descriptor;
    SESSION_STATE *game_state = cur_session;
    RIDER_ACTOR *other = rider->motion.paired_rider;
    sint32 strength_level;
    sint32 durability_level;

    FUNCTION_MARKER(0x80060C18, "RASHCDG.BIN");
    if (display_flags & 1)
    {
        uint32 glyph = descriptor->inventory.selected_item;

        if (glyph != state->item)
        {
            state->item = glyph;
            init_template_packet(packets + 24, race_hud_template(41 + glyph));
            race_hud.refresh_requested[player_index] = 1;
        }
        strength_level = (descriptor->strength << 7) / (descriptor->base_strength + 1);
        durability_level = (descriptor->durability << 7) / (descriptor->base_durability + 1);
        if (descriptor->strength)
            strength_level = clamp_meter(strength_level);
        if (strength_level != ((sint32)state->strength))
        {
            state->strength = strength_level;
            race_hud.refresh_requested[player_index] = 1;
        }
        if (descriptor->durability)
            durability_level = clamp_meter(durability_level);
        else
            durability_level = 2 * (rider_body_require(rider->motion.body)->mode < 3);
        if (durability_level != ((sint32)state->durability))
        {
            state->durability = durability_level;
            race_hud.refresh_requested[player_index] = 1;
        }
        if (game_state->race_mode & 8 && other && rider->list_node.next && game_state->team_setting[player_index])
        {
            RIDER_STATE *other_descriptor = other->descriptor;
            sint32 other_meter = (other_descriptor->strength << 7) / (other_descriptor->base_strength + 1);

            if (other_descriptor->strength)
                other_meter = clamp_meter(other_meter);
            if (other_meter != ((sint32)state->linked_strength))
            {
                state->linked_strength = other_meter;
                race_hud.refresh_requested[player_index] = 1;
                update_meter_packet(packets + 28, other_meter, blink_state, game_state);
            }
            glyph = other_descriptor->inventory.selected_item;
            if (glyph != state->linked_item)
            {
                state->linked_item = glyph;
                init_template_packet(packets + 29, race_hud_template(41 + glyph));
                race_hud.refresh_requested[player_index] = 1;
            }
        }
        update_meter_packet(packets + 20, strength_level, blink_state, game_state);
        update_meter_packet(packets + 23, durability_level, blink_state, game_state);
    }
    if (configuration->mode != 2)
    {
        uint32 packet_tag = link_packet_range(ordering_slot, packets + 24, packets + 18);
        if (descriptor->inventory.selected_amount && descriptor->inventory.selected_item != 9)
            packet_tag = link_packet(ordering_slot, packets + 25);
        if (other && rider->list_node.next && game_state->team_setting[player_index])
        {
            RIDER_STATE *other_descriptor = other->descriptor;

            packet_tag = link_packet_range(ordering_slot, packets + 29, packets + 26);
            if (other_descriptor->inventory.selected_amount && other_descriptor->inventory.selected_item != 9)
                packet_tag = link_packet(ordering_slot, packets + 30);
        }
        return packet_tag;
    }
    return 2;
}

static uint32 draw_rider_panel(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, RIDER_ACTOR *primary_rider, uint32 player_index, RACE_HUD_PANEL *configuration, RACE_HUD_BLINK *blink_state)
{
    FUNCTION_MARKER(0x80060C10, "RASHCDG.BIN");
    return update_status(ordering_slot, packets, state, primary_rider, player_index, configuration, blink_state, race_hud.frame_no);
}

static uint32 draw_opponent_state(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, RIDER_ACTOR *rider, uint32 player_index, RACE_HUD_PANEL *configuration, RACE_HUD_BLINK *blink_state, uint32 display_flags)
{
    SESSION_STATE *game_state = cur_session;
    RIDER_ACTOR *selected = NULL;
    uint32 changed = 0;

    FUNCTION_MARKER(0x80061494, "RASHCDG.BIN");
    if (display_flags & 1)
    {
        uint32 queued = rider_event_count(&rider->events);
        XASSERT(queued <= RIDER_EVENT_CAPACITY);

        const RIDER_EVENT *packet = queued ? rider_event_at(&rider->events, queued - 1) : NULL;
        uint32 candidate_id;
        if (packet)
            candidate_id = packet->arg;

        if (packet && candidate_id < actor_pool_state[0].active_count && candidate_id != player_index)
        {
            changed = 1;
            race_hud.refresh_requested[player_index] = 1;
            XASSERT(actor_pool_state[0].allocation.reservation && candidate_id < actor_pool_state[0].capacity && candidate_id < RIDER_ACTOR_LIMIT);

            selected = &rider_actors[candidate_id];
        }
        else if (game_state->race_mode != 44 || game_state->mission_phase)
        {
            selected = choose_opponent(rider);
        }
        if (selected)
        {
            uint32 selected_queued = rider_event_count(&selected->events);
            XASSERT(selected_queued <= RIDER_EVENT_CAPACITY);

            const RIDER_EVENT *selected_packet = selected_queued ? rider_event_at(&selected->events, selected_queued - 1) : NULL;
            uint32 relation_id;
            if (selected_packet)
                relation_id = selected_packet->arg;
            RIDER_STATE *descriptor = selected->descriptor;
            XASSERT(descriptor);

            if (selected_packet && relation_id == rider->motion.descriptor.state.tag)
            {
                changed = 1;
                race_hud.refresh_requested[player_index] = 1;
            }
            if (state->input_status != 5 || (descriptor->kind_flags & 0xFu) == 2)
            {
                sint32 primary = (descriptor->strength << 7) / (descriptor->base_strength + 1);
                sint32 secondary = (descriptor->durability << 7) / (descriptor->base_durability + 1);
                uint32 glyph = descriptor->inventory.selected_item;

                race_hud.opponent[player_index] = selected;
                if (descriptor->strength)
                    primary = clamp_meter(primary);
                if (descriptor->durability)
                    secondary = clamp_meter(secondary);
                else
                    secondary = 2 * (rider_body_require(selected->motion.body)->mode < 3);
                if (selected != state->selected_rider)
                {
                    state->selected_rider = selected;
                    set_template(packets + 31, race_hud_template(40));
                    init_template_packet(packets + 31, race_hud_template(40));
                    changed = 1;
                }
                if (primary != ((sint32)state->opponent_strength))
                {
                    state->opponent_strength = primary;
                    changed = 1;
                }
                if (secondary != ((sint32)state->opponent_durability))
                {
                    state->opponent_durability = secondary;
                    changed = 1;
                }
                if (glyph != state->opponent_item)
                {
                    state->opponent_item = glyph;
                    init_template_packet(packets + 38, race_hud_template(41 + glyph));
                    changed = 1;
                }
            }
            else
            {
                race_hud.opponent[player_index] = NULL;
            }
        }
        else
        {
            race_hud.opponent[player_index] = NULL;
        }
    }
    selected = state->selected_rider;
    if (!selected)
        return changed;
    if (configuration[1].mode != 2)
    {
        RIDER_STATE *descriptor = selected->descriptor;
        XASSERT(descriptor);

        RIDER_ACTOR *linked;

        update_meter_packet(packets + 34, state->opponent_strength, blink_state, game_state);
        update_meter_packet(packets + 37, state->opponent_durability, blink_state, game_state);
        linked = selected->motion.paired_rider;
        if (linked && selected->list_node.next)
        {
            uint32 selected_tag = selected->motion.descriptor.state.tag;
            XASSERT(selected_tag < SESSION_PLAYER_COUNT);

            if (game_state->team_setting[selected_tag])
            {
                RIDER_STATE *linked_descriptor = linked->descriptor;
                XASSERT(linked_descriptor);

                sint32 linked_meter = (linked_descriptor->strength << 7) / (linked_descriptor->base_strength + 1);
                uint32 linked_glyph = linked_descriptor->inventory.selected_item;

                if (linked_descriptor->strength)
                    linked_meter = clamp_meter(linked_meter);
                if (linked_meter != ((sint32)state->opponent_linked_strength))
                {
                    state->opponent_linked_strength = linked_meter;
                    update_meter_packet(packets + 42, linked_meter, blink_state, game_state);
                    changed = 1;
                }
                if (linked_glyph != state->opponent_linked_item)
                {
                    state->opponent_linked_item = linked_glyph;
                    init_template_packet(packets + 43, race_hud_template(41 + linked_glyph));
                    changed = 1;
                }
                link_packet_range(ordering_slot, packets + 43, packets + 40);
                if (linked_descriptor->inventory.selected_amount && linked_glyph != 9)
                    link_packet(ordering_slot, packets + 44);
            }
        }
        link_packet_range(ordering_slot, packets + 38, packets + 32);
        if (descriptor->inventory.selected_amount && descriptor->inventory.selected_item != 9)
            link_packet(ordering_slot, packets + 39);
    }
    return changed;
}

static uint32 draw_opponent(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, RIDER_ACTOR *rider, uint32 player_index, RACE_HUD_PANEL *configuration, RACE_HUD_BLINK *blink_state)
{
    FUNCTION_MARKER(0x8006148C, "RASHCDG.BIN");
    return draw_opponent_state(ordering_slot, packets, state, rider, player_index, configuration, blink_state, race_hud.frame_no);
}

static uint32 draw_target_distance(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, RIDER_ACTOR *rider, uint32 player_index)
{
    SESSION_STATE *game_state = cur_session;
    uint32 flags = game_state->race_mode;
    RIDER_ACTOR *target = NULL;
    uint32 target_index;

    FUNCTION_MARKER(0x80061F6C, "RASHCDG.BIN");
    if (flags & 0x11)
    {
        target_index = flags & 0x10 ? player_index ^ 1 : game_state->target_player;
        if (actor_pool_state[0].allocation.reservation || target_index)
        {
            XASSERT(actor_pool_state[0].allocation.reservation && target_index < actor_pool_state[0].capacity && target_index < RIDER_ACTOR_LIMIT);

            target = &rider_actors[target_index];
        }
    }
    else
        target = race_hud.opponent[player_index];
    if (target)
    {
        uint32 difference = (target->motion.spatial.race_progress - (uint32)rider->motion.spatial.race_progress) << 4;
        uint32 arrow;
        sint32 distance;

        if (actor_route_is_blocked(&rider->motion.spatial, &rider->motion.descriptor) && rider->motion.spatial.road_position.direction > 0)
            arrow = ((sint32)difference) > 0 ? 31 : 32;
        else
            arrow = ((sint32)difference) > 0 ? 32 : 31;
        if (((sint32)difference) < 0)
            difference = 0 - difference;
        distance = (sint32)fixed_mul(difference, 40);
        if (distance <= 0x9FFFF && state->target_distance != (uint32)distance)
        {
            uint32 whole = (uint32)distance >> 16;
            uint32 remainder = distance - (whole << 16);
            uint32 tenth = (10 * remainder) >> 16;
            uint32 hundredth = (100 * (remainder - 6553 * tenth)) >> 16;

            state->target_distance = distance;
            if (hundredth >= 10)
                hundredth = 0;
            init_template_packet(packets + 95, race_hud_template(arrow));
            init_template_packet(packets + 99, race_hud_template(53));
            init_template_packet(packets + 96, race_hud_template(20 + whole));
            init_template_packet(packets + 97, race_hud_template(20 + tenth));
            init_template_packet(packets + 98, race_hud_template(20 + hundredth));
        }
        link_packet_range(ordering_slot, packets + 99, packets + 95);
        return (*ordering_slot);
    }
    return 0;
}

static uint32 draw_boosts(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, struct RIDER_ACTOR *actor_rider_owner, RACE_HUD_BLINK *animation)
{
    uint32 actor_id = actor_rider_owner->motion.descriptor.state.tag;
    sint32 current = (actor_rider_owner->motion.state_flags >> 9 & 1) + ((sint8)actor_rider_owner->pose.boost_count);
    sint32 capacity = player_profiles[actor_id].capacity_bonus;
    sint32 base = actor_rider_owner->physics->boost_capacity + ((sint8)game_options.result_page);
    sint32 total;

    FUNCTION_MARKER(0x80062368, "RASHCDG.BIN");
    if (current < capacity)
        capacity = current;
    total = base + capacity;
    if (total <= 0)
        return total < 9;
    if (total >= 9)
        total = 8;
    if (state->boost_count != (uint32)current)
    {
        sint32 index;

        state->boost_count = current;
        for (index = 0; index < total; ++index)
        {
            uint32 icon = index < total - current ? 38 : 39;

            init_template_packet(packets + 84 + (uint32)index, race_hud_template(icon));
        }
    }
    if (actor_rider_owner->motion.state_flags & 0x200)
    {
        sint32 slot = actor_rider_owner->physics->boost_capacity;
        sint32 limit = player_profiles[actor_id].capacity_bonus;

        if (limit < current)
            slot -= current - limit;
        update_blink(animation + 1);
        XASSERT(slot >= 0 && slot < RACE_HUD_PACKET_COUNT - 84);

        init_template_packet(packets + 84 + (uint32)slot, race_hud_template(38 + (animation[1].visible & 1)));
    }
    else if (animation[1].visible)
    {
        state->boost_count = UINT32_MAX;
        animation[1].visible = 0;
    }
    link_packet_range(ordering_slot, packets + (uint32)(total + 83), packets + 84);
    return (*ordering_slot);
}

static uint8 *alloc_packet(uint32 bytes)
{
    RENDER_CONTEXT *context = cur_render_context;
    uint8 *packet = context->packet_cursor;

    XASSERT(bytes <= context->packet_bytes);

    if ((sint64)(packet - context->packet_storage) + bytes >= packet_queue.limit_offset)
        packet = packet_queue_reserve(packet, bytes);
    XASSERT(context->packet_storage && bytes <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (bytes));

    context->packet_cursor = packet + bytes;
    return packet;
}

static uint32 emit_panel_quad(uint32 *ordering_slot, sint32 x0, sint32 y0, sint32 x1, sint32 y1)
{
    uint8 *packet = alloc_packet(28);
    for (uint32 hd_player = 0; hd_player < cur_session->player_count; ++hd_player)
    {
        if (ordering_slot == render_context.race_ordering.player_hud_ot[hd_player])
            hd_ui_hud_region(packet, 28, HD_UI_CENTER, hd_player);
    }

    LINE_F4 *line = (LINE_F4 *)packet;
    uint32 *ordering_tag = ordering_slot;
    uint32 old = *ordering_tag;

    line->tag = old | 0x06000000;
    line->rgbc.rgbc = 0x4C808080;
    line->p[0].xy = (uint16)x0 | (uint32)(uint16)y0 << 16;
    line->p[1].xy = (uint16)x1 | (uint32)(uint16)y0 << 16;
    line->p[2].xy = (uint16)x1 | (uint32)(uint16)y1 << 16;
    line->p[3].xy = (uint16)x0 | (uint32)(uint16)y1 << 16;
    line->pad = 0x55555555;
    *ordering_tag = gpu_packet_link((uintptr)packet);
    return gpu_packet_link((uintptr)packet);
}

static uint32 draw_rounds(uint32 *ordering_slot, RACE_HUD_PACKET *packets, uint32 suppressed, SESSION_STATE *game_state)
{
    uint32 mode_mask = game_state->race_mode & 0x10;
    uint32 panel_link;
    FUNCTION_MARKER(0x80062618, "RASHCDG.BIN");
    if (mode_mask && race_hud.display_mode == 2)
    {
        sint32 completed_rounds = game_state->round_count - ((sint32)session_state.race_control.rounds_remaining);
        uint32 tens = 0;
        uint32 digit;
        link_packet(ordering_slot, packets + 2);
        if (completed_rounds >= 10)
        {
            completed_rounds -= 10;
            tens = 1;
        }
        digit = completed_rounds;
        if (tens)
            init_template_packet(packets + 6, race_hud_template(20 + tens));
        init_template_packet(packets + 7, race_hud_template(20 + digit));
        link_packet_range(ordering_slot, packets + 7, tens ? (packets + 6) : (packets + 7));
        const uint32 *result_tag = ordering_slot;
        return *result_tag;
    }
    if (suppressed)
        return mode_mask;
    {
        uint32 count = game_state->round_count;
        RACE_HUD_PACKET_LAYOUT *box_layout = &race_hud.packet_layout[(uint32)((packets + 3) - race_hud.packet_storage)];
        sint32 width = box_layout->bounds.width;
        sint32 box_x = ((uint16)box_layout->bounds.x) - (count >> 1) * width;
        RACE_HUD_PACKET_LAYOUT *marker_layout = &race_hud.packet_layout[(uint32)((packets + 2) - race_hud.packet_storage)];
        sint32 marker_x = ((uint16)marker_layout->bounds.x) - (count >> 1) * width;
        sint32 last_x = box_x + width * ((sint32)count) - 1;
        float hd_panel_center = box_x + width * count * 0.5f;
        uint8 *hd_panel_begin = cur_render_context->packet_cursor;
        sint32 box_y = (uint16)box_layout->bounds.y;
        sint32 marker_y = (uint16)marker_layout->bounds.y;
        RACE_HUD_PACKET *source = packets + 2;
        uint32 index;
        for (index = 0; index < count; ++index)
        {
            if (index < count - session_state.race_control.rounds_remaining)
            {
                uint8 *packet = alloc_packet(20);
                RACE_HUD_PACKET_LAYOUT *source_layout = &race_hud.packet_layout[(uint32)(source - race_hud.packet_storage)];
                uint32 mode = ((sint16)((uint16)source_layout->semitrans)) ? 0x64000000 : 0x65000000;
                SPRT *sprt = (SPRT *)packet;
                uint32 *ordering_tag = ordering_slot;
                sprt->tag = (*ordering_tag) | 0x04000000;
                sprt->rgbc.rgbc = ((uint32)source_layout->semitrans) << 25 | mode;
                sprt->p[0].xy.xy = ((uint16)marker_x) | ((uint32)((uint16)marker_y)) << 16;
                const SPRT *source_sprt = &source->sprt;
                sprt->p[0].uv_attr = source_sprt->p[0].uv_attr;
                sint16 height = source_sprt->h;
                sprt->w = source_sprt->w;
                sprt->h = height;
                *ordering_tag = gpu_packet_link((uintptr)packet);
            }
            {
                uint8 *packet = alloc_packet(32);
                box_layout = &race_hud.packet_layout[(uint32)((packets + 3) - race_hud.packet_storage)];
                sint32 end_y = box_y + box_layout->bounds.height - 1;
                LINE_F5 *line = (LINE_F5 *)packet;
                uint32 *ordering_tag = ordering_slot;
                line->tag = (*ordering_tag) | 0x07000000;
                line->rgbc.rgbc = 0x4C808080;
                line->p[0].xy = ((uint16)box_x) | ((uint32)((uint16)box_y)) << 16;
                line->p[1].xy = ((uint16)(box_x + width - 1)) | ((uint32)((uint16)box_y)) << 16;
                line->p[2].xy = ((uint16)(box_x + width - 1)) | ((uint32)((uint16)end_y)) << 16;
                line->p[3].xy = ((uint16)box_x) | ((uint32)((uint16)end_y)) << 16;
                line->p[4].xy = ((uint16)box_x) | ((uint32)((uint16)box_y)) << 16;
                line->pad = 0x55555555;
                *ordering_tag = gpu_packet_link((uintptr)packet);
            }
            box_x += width;
            marker_x += width;
        }

        {
            RACE_HUD_PACKET_LAYOUT *edge_layout = &race_hud.packet_layout[(uint32)((packets + 51) - race_hud.packet_storage)];
            sint32 edge = ((uint16)edge_layout->bounds.x) + edge_layout->bounds.width;
            sint32 y = (uint16)edge_layout->bounds.y;
            box_layout = &race_hud.packet_layout[(uint32)((packets + 3) - race_hud.packet_storage)];
            emit_panel_quad(ordering_slot, edge - 3, y + 1, ((uint16)box_layout->bounds.x) - (count >> 1) * width, y + 4);
        }
        {
            RACE_HUD_PACKET_LAYOUT *reference_layout = &race_hud.packet_layout[(uint32)((packets + 50) - race_hud.packet_storage)];
            sint32 edge = (uint16)reference_layout->bounds.x;
            RACE_HUD_PACKET_LAYOUT *edge_layout = &race_hud.packet_layout[(uint32)((packets + 51) - race_hud.packet_storage)];
            sint32 y = (uint16)edge_layout->bounds.y;
            panel_link = emit_panel_quad(ordering_slot, edge + 2, y + 1, last_x, y + 4) & 0xFFFFFF;
        }
        for (uint32 player = 0; player < game_state->player_count; ++player)
        {
            if (ordering_slot == render_context.race_ordering.player_hud_ot[player])
                hd_ui_hud_centered_span(hd_panel_begin, cur_render_context->packet_cursor, hd_panel_center, player);
        }
    }
    uint32 *result_tag = ordering_slot;
    *result_tag = panel_link;
    return panel_link;
}

static uint32 draw_session_rounds(uint32 *ordering_slot, RACE_HUD_PACKET *packets, uint32 unused, uint32 suppressed)
{
    FUNCTION_MARKER(0x80062610, "RASHCDG.BIN");
    return draw_rounds(ordering_slot, packets, suppressed, cur_session);
}

static uint32 draw_time_limit(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_BLINK *state, RACE_HUD_DISPLAY *cache, RIDER_ACTOR *rider)
{
    SESSION_STATE *context = cur_session;
    uint32 active = 0;
    FUNCTION_MARKER(0x80062C40, "RASHCDG.BIN");
    if (((sint8)context->mode) == 1 && (rider->descriptor->flags & 0x40u) == 0)
    {
        sint32 remaining_time_q8 = (sint32)(((sint64)(sint32)(session_state.race_timing.time_limit_ticks - (context->race_ticks - session_state.race_timing.mission_start_ticks))) * 256 / 300);
        if (remaining_time_q8 < 0)
            remaining_time_q8 = 0;
        if (cache->time_q8 != ((uint32)remaining_time_q8))
        {
            cache->time_q8 = remaining_time_q8;
            format_time(remaining_time_q8 + 12, packets + 53);
        }
        if (remaining_time_q8 >> 8 < 31)
        {
            active = 1;
            update_blink(state + 2);
        }
    }
    if (active)
    {
        uint32 visible = state[2].visible;
        if (visible != 0)
            return visible;
    }
    {
        RACE_HUD_PACKET_LAYOUT *time_tail_layout = &race_hud.packet_layout[(uint32)((packets + 59) - race_hud.packet_storage)];
        uint32 word_count = race_hud_packet_words[time_tail_layout->kind];
        (packets + 59)->tag = word_count << 24 | (*ordering_slot);
        uint32 time_link = gpu_packet_link((uintptr)(packets + 53));
        *ordering_slot = time_link;
        return time_link;
    }
}

static uint32 draw_status_message(RACE_HUD_PACKET *packets, RACE_HUD_BLINK *state, struct RIDER_ACTOR *rider, uint32 player_index)
{
    RIDER_STATE *rider_state = rider->descriptor;
    sint32 string_id = -1;
    FUNCTION_MARKER(0x80062D9C, "RASHCDG.BIN");
    update_blink(state + 2);
    uint32 visible = state[2].visible;
    if (visible == 0)
        return visible;
    if (rider_state->rank == 254)
        string_id = 28;
    else if (rider_state->rank == 255)
        string_id = 29;
    if (string_id != -1)
    {
        sint32 width = ((sint32)race_hud.message_widths[(uint32)(string_id - 15)]) >> 1;
        RACE_HUD_PACKET_LAYOUT *status_layout = &race_hud.packet_layout[(uint32)((packets + 102) - race_hud.packet_storage)];
        uint8 *hd_text_begin0 = cur_render_context->packet_cursor;
        text_draw_id(font_system.race_font_id, string_id, ((sint16)(status_layout->bounds.x - width)), ((sint16)((uint16)status_layout->bounds.y)), render_context.race_ordering.player_hud_ot[player_index], 0x70);
        hd_ui_hud_span(hd_text_begin0, cur_render_context->packet_cursor, HD_UI_CENTER, player_index);
        return 0;
    }
    string_id = (((sint32)session_state.race_control.demo_mode) > 0) ? 26 : 27;
    if (string_id == 27)
    {
        uint32 finish_ticks = rider_state->finish_ticks;
        if (finish_ticks != 0)
            return finish_ticks;
    }
    {
        uint32 *link = render_context.race_ordering.player_hud_ot[player_index];
        RACE_HUD_PACKET_LAYOUT *message_layout0 = &race_hud.packet_layout[(uint32)((packets + 100) - race_hud.packet_storage)];
        uint8 *hd_text_begin1 = cur_render_context->packet_cursor;
        text_draw_id(font_system.race_font_id, string_id, message_layout0->bounds.x, message_layout0->bounds.y, link, 0x00808080);
        hd_ui_hud_span(hd_text_begin1, cur_render_context->packet_cursor, HD_UI_CANVAS_LEFT, player_index);
        RACE_HUD_PACKET_LAYOUT *message_layout1 = &race_hud.packet_layout[(uint32)((packets + 101) - race_hud.packet_storage)];
        uint8 *hd_text_begin2 = cur_render_context->packet_cursor;
        text_draw_id(font_system.race_font_id, string_id, message_layout1->bounds.x, message_layout1->bounds.y, link, 0x00808080);
        hd_ui_hud_span(hd_text_begin2, cur_render_context->packet_cursor, HD_UI_CANVAS_RIGHT, player_index);
    }
    return 0;
}

static void draw_outcome_message(RACE_HUD_PACKET *packets, struct RIDER_ACTOR *rider, RACE_HUD_BLINK *state, uint32 player_index)
{
    RIDER_STATE *rider_state;
    uint32 rider_kind = rider->descriptor->kind_flags & 0xF;
    uint32 font;
    RACE_HUD_PACKET *anchor;
    uint32 *ordering_slot;
    POLY_F4 *background;
    DR_MODE *draw_mode;
    uint32 *const *ordering_table_entry;
    uint32 center_x;
    uint32 center_y;
    uint32 height;
    uint32 left;
    sint32 string_id;
    sint32 line_width0;
    sint32 line_width1;
    sint32 maximum_width;
    FUNCTION_MARKER(0x80062F34, "RASHCDG.BIN");
    if (rider_kind != 2)
        return;
    if (!(session_state.race_control.outcome_flags & 0x1E))
        return;
    update_blink(state + 3);
    if (!state[3].visible)
        return;
    rider_state = rider->descriptor;
    switch (rider_state->rank)
    {
        case 252:

        case 248:
            string_id = (cur_session->race_mode == 33) ? 24 : 18;
            break;

        case 253:
            string_id = 20;
            break;

        default:
            string_id = (session_state.race_control.outcome_flags & 8) ? 15 : 22;
            break;
    }

    if (!font_system.strings)
        return;
    anchor = packets + 103;
    ordering_table_entry = &render_context.race_ordering.player_hud_ot[player_index];
    line_width1 = race_hud.message_widths[(uint32)(string_id - 14)];
    font = font_system.race_font_id;
    if (font == UINT32_MAX)
        return;
    line_width0 = race_hud.message_widths[(uint32)(string_id - 15)];
    RACE_HUD_PACKET_LAYOUT *message_layout = &race_hud.packet_layout[(uint32)(anchor - race_hud.packet_storage)];
    center_x = (uint16)message_layout->bounds.x;
    center_y = message_layout->bounds.y;
    ordering_slot = *ordering_table_entry;
    uint8 *hd_text_begin0 = cur_render_context->packet_cursor;
    text_draw_id(font, string_id, ((sint16)(center_x - (line_width0 >> 1))), center_y, ordering_slot, 0x00808080);
    hd_ui_hud_span(hd_text_begin0, cur_render_context->packet_cursor, HD_UI_CENTER, player_index);
    font = font_system.race_font_id;
    if (font == UINT32_MAX)
        return;
    message_layout = &race_hud.packet_layout[(uint32)(anchor - race_hud.packet_storage)];
    center_x = (uint16)message_layout->bounds.x;
    center_y = (uint16)message_layout->bounds.y;
    ordering_slot = *ordering_table_entry;
    uint8 *hd_text_begin1 = cur_render_context->packet_cursor;
    text_draw_id(font, (uint32)(string_id + 1), ((sint16)(center_x - (line_width1 >> 1))), ((sint16)(center_y + 2 * font_slots[font].max_height)), ordering_slot, 0x00808080);
    hd_ui_hud_span(hd_text_begin1, cur_render_context->packet_cursor, HD_UI_CENTER, player_index);
    if (string_id == 15)
    {
        sint32 line_width2;
        font = font_system.race_font_id;
        if (font == UINT32_MAX)
            return;
        line_width2 = race_hud.message_widths[2];
        message_layout = &race_hud.packet_layout[(uint32)(anchor - race_hud.packet_storage)];
        center_x = (uint16)message_layout->bounds.x;
        center_y = (uint16)message_layout->bounds.y;
        height = ((sint16)font_slots[font].max_height);
        ordering_slot = *ordering_table_entry;
        uint8 *hd_text_begin2 = cur_render_context->packet_cursor;
        text_draw_id(font, 17, ((sint16)(center_x - (line_width2 >> 1))), ((sint16)(center_y + 3 * height)), ordering_slot, 0x00808080);
        hd_ui_hud_span(hd_text_begin2, cur_render_context->packet_cursor, HD_UI_CENTER, player_index);
    }
    if (font_system.race_font_id == UINT32_MAX)
        return;
    ordering_slot = *ordering_table_entry;
    XASSERT(render_context.fixed_packets);

    background = &render_context.fixed_packets->hud_background;
    hd_ui_hud_region(background, sizeof(*background), HD_UI_CENTER, player_index);
    uint32 background_addr = gpu_packet_link((uintptr)background);
    background->tag = (*ordering_slot) | 0x05000000;
    ordering_slot = *ordering_table_entry;
    *ordering_slot = background_addr & 0x00FFFFFF;
    maximum_width = (line_width0 < line_width1) ? line_width1 : line_width0;
    message_layout = &race_hud.packet_layout[(uint32)(anchor - race_hud.packet_storage)];
    left = ((uint16)message_layout->bounds.x) - (maximum_width >> 1);
    background->p[0].x = ((uint16)left);
    center_y = (uint16)message_layout->bounds.y;
    height = font_slots[font_system.race_font_id].max_height;
    background->p[0].y = ((uint16)(center_y - height));
    left = ((uint16)message_layout->bounds.x) - (maximum_width >> 1);
    background->p[1].x = ((uint16)(left + maximum_width));
    center_y = (uint16)message_layout->bounds.y;
    height = font_slots[font_system.race_font_id].max_height;
    background->p[1].y = ((uint16)(center_y - height));
    left = ((uint16)message_layout->bounds.x) - (maximum_width >> 1);
    background->p[2].x = ((uint16)left);
    height = ((sint16)font_slots[font_system.race_font_id].max_height);
    center_y = (uint16)message_layout->bounds.y;
    background->p[2].y = ((uint16)(center_y - height + ((string_id == 15) ? 6 : 5) * height));
    left = ((uint16)message_layout->bounds.x) - (maximum_width >> 1);
    background->p[3].x = ((uint16)(left + maximum_width));
    height = ((sint16)font_slots[font_system.race_font_id].max_height);
    center_y = (uint16)message_layout->bounds.y;
    background->p[3].y = ((uint16)(center_y - height + ((string_id == 15) ? 6 : 5) * height));
    XASSERT(render_context.fixed_packets);

    draw_mode = &render_context.fixed_packets->hud_draw_mode;
    uint32 draw_mode_addr = gpu_packet_link((uintptr)draw_mode);
    (void)SetDrawMode(draw_mode, 1, 1, 15, NULL);
    ordering_slot = *ordering_table_entry;
    draw_mode->tag = (*ordering_slot) | 0x02000000;
    ordering_slot = *ordering_table_entry;
    *ordering_slot = draw_mode_addr & 0x00FFFFFF;
    return;
}

static uint32 draw_time(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *cache, RACE_HUD_BLINK *state, struct RIDER_ACTOR *rider, uint32 countdown, uint32 suppressed)
{
    RIDER_STATE *rider_state = rider->descriptor;
    SESSION_STATE *context = cur_session;
    uint32 finish_ticks = rider_state->finish_ticks;
    uint32 active = 0;
    FUNCTION_MARKER(0x80063530, "RASHCDG.BIN");
    if (finish_ticks != 0)
        return finish_ticks;
    uint32 race_active = ((sint8)context->mode) == 1;
    uint32 finish_flags;
    uint32 cached_time_q8;
    uint32 time_changed;
    uint32 format_parity;
    if (race_active)
    {
        finish_flags = rider_state->flags & 0x40;
        if (finish_flags == 0)
        {
            sint32 time_q8;
            if (countdown)
            {
                time_q8 = (sint32)(((sint64)((sint32)(session_state.race_timing.time_limit_ticks - context->race_ticks))) * 256 / 300);
                if (time_q8 < 0)
                    time_q8 = 0;
                if (time_q8 >> 8 < 31 && time_q8 > 0)
                {
                    active = 1;
                    update_blink(state + 2);
                }
            }
            else
            {
                time_q8 = (sint32)(((sint64)((sint32)context->race_ticks)) * 256 / 300);
            }
            cached_time_q8 = cache->time_q8;
            time_changed = ((uint32)time_q8) != cached_time_q8;
            if (time_changed)
            {
                cache->time_q8 = time_q8;
                format_parity = format_time(time_q8 + 12, packets + 53);
            }
        }
    }
    if (!suppressed)
    {
        uint32 toggle_count = state[4].toggle_count;
        if (((sint32)toggle_count) <= 0)
        {
            if (active)
            {
                uint32 visible = state[2].visible;
                if (visible == 0)
                    return visible;
            }
            {
                RACE_HUD_PACKET_LAYOUT *time_tail_layout = &race_hud.packet_layout[(uint32)((packets + 59) - race_hud.packet_storage)];
                uint32 word_count = race_hud_packet_words[time_tail_layout->kind];
                (packets + 59)->tag = word_count << 24 | (*ordering_slot);
                uint32 time_link = gpu_packet_link((uintptr)(packets + 53));
                *ordering_slot = time_link;
                return time_link;
            }
        }
        return toggle_count;
    }
    if (!race_active)
        return 1;
    if (finish_flags)
        return finish_flags;
    return time_changed ? format_parity : cached_time_q8;
}

static uint32 draw_split_times(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_BLINK *state, RIDER_ACTOR *rider, uint32 suppressed)
{
    uint32 checkpoint = race_hud.split_idx;
    FUNCTION_MARKER(0x800636F0, "RASHCDG.BIN");
    if (!suppressed && ((sint32)state[4].toggle_count) <= 0)
    {
        RACE_HUD_PACKET_LAYOUT *time_tail_layout = &race_hud.packet_layout[(uint32)((packets + 66) - race_hud.packet_storage)];
        uint32 word_count = race_hud_packet_words[time_tail_layout->kind];
        (packets + 66)->tag = word_count << 24 | (*ordering_slot);
        *ordering_slot = gpu_packet_link((uintptr)(packets + 60));
    }
    if (((sint32)checkpoint) < 3)
    {
        if (session_state.race_timing.split_ticks[checkpoint] == 0 && rider->motion.spatial.race_progress < ((sint32)session_state.race_timing.split_pos[checkpoint]) << 12)
        {
            SESSION_STATE *context = cur_session;
            sint32 current_time = context->race_ticks;
            sint32 target_time = leaderboards[(uint32)(((sint32)context->course_id) - 56)].split_ticks[checkpoint];
            state[5].anchor_tick = current_time;
            session_state.race_timing.split_ticks[checkpoint] = current_time;
            format_time(((sint32)(((sint64)current_time) * 256 / 300)) + 12, packets + 67);
            format_time((sint32)(((sint64)target_time) * 256 / 300), packets + 74);
            checkpoint++;
            race_hud.split_idx = checkpoint;
        }
    }
    uint32 anchor_tick = state[5].anchor_tick;
    if (anchor_tick)
    {
        uint32 blink_reply = update_blink(state + 5);
        if (!suppressed)
        {
            uint32 toggle_count = state[4].toggle_count;
            if (((sint32)toggle_count) <= 0)
            {
                uint32 visible = state[5].visible;
                if (visible)
                {
                    RACE_HUD_PACKET_LAYOUT *split_tail_layout = &race_hud.packet_layout[(uint32)((packets + 73) - race_hud.packet_storage)];
                    sint32 split_packet_kind = split_tail_layout->kind;
                    RACE_HUD_PACKET_LAYOUT *target_tail_layout = &race_hud.packet_layout[(uint32)((packets + 80) - race_hud.packet_storage)];
                    sint32 target_packet_kind = target_tail_layout->kind;
                    uint32 split_chain_head = gpu_packet_link((uintptr)(packets + 67));
                    (packets + 73)->tag = race_hud_packet_words[split_packet_kind] << 24 | (*ordering_slot);
                    *ordering_slot = split_chain_head;
                    (packets + 80)->tag = race_hud_packet_words[target_packet_kind] << 24 | split_chain_head;
                    uint32 target_link = gpu_packet_link((uintptr)(packets + 74));
                    *ordering_slot = target_link;
                    return target_link;
                }
                return visible;
            }
            return toggle_count;
        }
        return blink_reply;
    }
    return anchor_tick;
}

static uint32 emit_line(uint32 *ordering_slot, sint32 x0, sint32 y0, sint32 x1, sint32 y1)
{
    uint8 *packet = alloc_packet(16);
    for (uint32 hd_player = 0; hd_player < cur_session->player_count; ++hd_player)
    {
        if (ordering_slot == render_context.race_ordering.player_hud_ot[hd_player])
            hd_ui_hud_region(packet, 16, HD_UI_CENTER, hd_player);
    }

    LINE_F2 *line = (LINE_F2 *)packet;
    uint32 *ordering_tag = ordering_slot;

    line->tag = *ordering_tag | 0x03000000;
    line->rgbc.rgbc = 0x40808080;
    line->p[0].xy = (uint16)x0 | (uint32)(uint16)y0 << 16;
    line->p[1].xy = (uint16)x1 | (uint32)(uint16)y1 << 16;
    *ordering_tag = gpu_packet_link((uintptr)packet);
    return gpu_packet_link((uintptr)packet);
}

static uint32 link_count_digits(uint32 *ordering_slot, RACE_HUD_PACKET *packets, sint32 count)
{
    uint32 tens;
    uint32 digit;

    link_packet(ordering_slot, packets + 5);
    if (count < 20)
    {
        tens = count >= 10 ? 1 : 0;
        digit = count - (tens ? 10 : 0);
    }
    else
    {
        tens = 2;
        digit = count - 20;
    }
    if (tens)
        init_template_packet(packets + 6, race_hud_template(20 + tens));
    init_template_packet(packets + 7, race_hud_template(20 + digit));
    link_packet_range(ordering_slot, packets + 7, tens ? packets + 6 : packets + 7);
    return (*ordering_slot);
}

static uint32 draw_hit_count(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_BLINK *state, RIDER_ACTOR *rider, uint32 player_index, uint32 suppressed)
{
    SESSION_STATE *context = cur_session;
    const PLAYER_STATISTICS *related = NULL;
    sint32 count;
    FUNCTION_MARKER(0x8005F030, "RASHCDG.BIN");
    if (rider->motion.paired_rider && rider->list_node.next)
    {
        uint32 tag = rider->motion.descriptor.state.tag;
        XASSERT(tag < 4u);

        related = &player_profiles[2 + tag].statistics[0];
    }
    count = player_profiles[player_index].statistics[0].knockdowns;
    if (related)
        count += related->knockdowns;
    uint32 mode_mask = context->race_mode & 0x10;
    if (mode_mask)
    {
        if (race_hud.display_mode == 2)
            return link_count_digits(ordering_slot, packets, count);
    }
    if (suppressed)
        return mode_mask ? 2 : 0;
    uint32 toggle_count = state[4].toggle_count;
    if (((sint32)toggle_count) > 0 || count <= 0)
        return toggle_count;
    if (count >= 6)
        return link_count_digits(ordering_slot, packets, count);
    {
        RACE_HUD_PACKET_LAYOUT *box_layout = &race_hud.packet_layout[(uint32)((packets + 3) - race_hud.packet_storage)];
        sint32 width = box_layout->bounds.width;
        sint32 half_width = (count >> 1) * width;
        RACE_HUD_PACKET_LAYOUT *marker_layout = &race_hud.packet_layout[(uint32)((packets + 5) - race_hud.packet_storage)];
        sint32 sprite_x = ((uint16)marker_layout->bounds.x) - half_width;
        sint32 left = ((uint16)box_layout->bounds.x) - half_width;
        sint32 right = left + width * count - 1;
        sint32 sprite_y = (uint16)marker_layout->bounds.y;
        RACE_HUD_PACKET *source = packets + 5;
        sint32 index;
        for (index = 0; index < count; ++index)
        {
            uint8 *packet = alloc_packet(20);
            RACE_HUD_PACKET_LAYOUT *source_layout = &race_hud.packet_layout[(uint32)(source - race_hud.packet_storage)];
            sint16 semitrans = source_layout->semitrans;
            uint32 sprite_command = semitrans ? 0x64000000 : 0x65000000;
            SPRT *sprt = (SPRT *)packet;
            sprt->tag = *ordering_slot | 0x04000000;
            sprt->rgbc.rgbc = ((uint32)semitrans) << 25 | sprite_command;
            sprt->p[0].xy.xy = ((uint16)sprite_x) | ((uint32)((uint16)sprite_y)) << 16;
            sprt->p[0].uv_attr = source->sprt.p[0].uv_attr;
            sint16 source_width = source->sprt.w;
            sint16 source_height = source->sprt.h;
            setWH(sprt, source_width, source_height);
            *ordering_slot = gpu_packet_link((uintptr)packet);
            sprite_x += width;
        }

        {
            RACE_HUD_PACKET_LAYOUT *edge_layout = &race_hud.packet_layout[(uint32)((packets + 9) - race_hud.packet_storage)];
            sint32 edge = ((uint16)edge_layout->bounds.x) + edge_layout->bounds.width;
            sint32 y = (uint16)edge_layout->bounds.y;
            RACE_HUD_PACKET *reference = packets + (context->race_mode == 33 ? 50 : 8);
            RACE_HUD_PACKET_LAYOUT *reference_layout = &race_hud.packet_layout[(uint32)(reference - race_hud.packet_storage)];
            sint32 reference_x = (uint16)reference_layout->bounds.x;
            emit_line(ordering_slot, edge - 3, y + 1, left, y + 1);
            emit_line(ordering_slot, left, y + 4, edge - 1, y + 4);
            emit_line(ordering_slot, reference_x + 2, y + 1, right, y + 1);
            return emit_line(ordering_slot, right, y + 4, reference_x, y + 4);
        }
    }
}

static void draw_input_hint(uint32 *ordering_slot, RACE_HUD_PACKET *packets, RACE_HUD_DISPLAY *state, struct RIDER_ACTOR *rider, uint32 input_flags, RACE_HUD_BLINK *animation, uint32 player_index)
{
    SESSION_STATE *context = cur_session;
    RIDER_STATE *descriptor = rider->descriptor;
    uint32 status;

    FUNCTION_MARKER(0x8005FB4C, "RASHCDG.BIN");
    if (((sint8)context->mode) == 1 && (descriptor->flags & 0x40u) == 0)
    {
        status = 0;
        if (rider_body_require(rider->motion.body)->mode < 2 && session_state.race_control.demo_mode == 0 && race_hud.player_suppressed[player_index] == 0)
        {
            if (input_flags & 1)
                status = 4;
            else if (input_flags & 0x10)
                status = 3;
            else if (input_flags & 0x40)
                status = 1;
        }
        if (status != state->input_status)
        {
            state->input_status = status;
            animation->tick = 0;
            animation->visible = 0;
            animation->toggle_count = 0;
            if (status == 1)
                init_template_packet(packets + 82, race_hud_template(2));
            else if (status == 3)
                init_template_packet(packets + 83, race_hud_template(3));
            else if (status == 4)
            {
                init_template_packet(packets + 81, race_hud_template(55));
                animation->toggle_count = 0xFFFFFFF8;
            }
        }
    }
    status = state->input_status;
    if (status)
    {
        uint32 packet_index = 81;
        uint32 visible = 1;

        if (status - 4 >= 2)
        {
            packet_index = 83;
            if (status == 1)
                packet_index = 82;
        }
        update_blink(animation);
        if (((sint32)animation->toggle_count) < 0)
            visible = packet_index != 81;
        if (animation->visible && visible)
            link_packet(ordering_slot, packets + packet_index);
    }
}

static void register_hd_player_layout(RACE_HUD_PACKET *packets, uint32 player_index, uint32 pursuit_layout)
{
    HD_UI_ANCHOR sidebar = race_hud.display_mode == 2 && player_index == 1 ? HD_UI_CANVAS_RIGHT : HD_UI_CANVAS_LEFT;
    hd_ui_hud_region(packets, sizeof(*packets) * RACE_HUD_PACKET_COUNT, HD_UI_CENTER, player_index);
    if (race_hud.display_mode == 2)
        hd_ui_hud_region(packets, sizeof(*packets) * 9, sidebar, player_index);
    else
        hd_ui_hud_region(packets + 8, sizeof(*packets), HD_UI_RIGHT, player_index);
    hd_ui_hud_region(packets + 9, sizeof(*packets) * 8, sidebar, player_index);
    hd_ui_hud_region(packets + 17, sizeof(*packets) * 14, HD_UI_LEFT, player_index);
    hd_ui_hud_region(packets + 31, sizeof(*packets) * 20, HD_UI_RIGHT, player_index);
    if (race_hud.display_mode == 2)
        hd_ui_hud_region(packets + 45, sizeof(*packets) * 5, sidebar, player_index);
    hd_ui_hud_region(packets + 51, sizeof(*packets), sidebar, player_index);
    if (pursuit_layout)
        hd_ui_hud_region(packets + 53, sizeof(*packets) * 7, sidebar, player_index);
    hd_ui_hud_region(packets + 60, sizeof(*packets) * 7, HD_UI_RIGHT, player_index);
    hd_ui_hud_region(packets + 74, sizeof(*packets) * 7, HD_UI_RIGHT, player_index);
    hd_ui_hud_region(packets + 84, sizeof(*packets) * 10, sidebar, player_index);
    hd_ui_hud_region(packets + 94, sizeof(*packets) * 6, race_hud.display_mode == 2 ? sidebar : HD_UI_RIGHT, player_index);
    hd_ui_hud_region(packets + 100, sizeof(*packets), HD_UI_CANVAS_LEFT, player_index);
    hd_ui_hud_region(packets + 101, sizeof(*packets), HD_UI_CANVAS_RIGHT, player_index);
    hd_ui_hud_region(packets + 104, sizeof(*packets), race_hud.display_mode == 2 ? sidebar : HD_UI_RIGHT, player_index);
    hd_ui_hud_region(packets + 105, sizeof(*packets) * 4, HD_UI_CANVAS_STRETCH, player_index);
}

static uint32 draw_players(uint32 enabled)
{
    SESSION_STATE *context;
    sint32 player_index;

    FUNCTION_MARKER(0x8005E850, "RASHCDG.BIN");
    if (!enabled)
        return enabled;

    race_hud.frame_no += 1;
    context = cur_session;
    if ((context->race_mode & 0x10u) != 0 && race_hud.display_mode != 1)
    {
        XASSERT(render_context.fixed_packets);

        POLY_F4 *separator = &render_context.fixed_packets->split_separator;
        uint32 packet = gpu_packet_link((uintptr)separator);
        const RENDER_VIEW *viewport = render_context.active_view;
        uint32 *ordering_slot = render_context.race_ordering.player_hud_ot[0];
        sint32 separator_top = (sint16)((uint16)viewport->clip[0].h);
        sint32 separator_gap = ((sint16)((uint16)viewport->clip[1].y)) - separator_top;
        sint32 sign = separator_gap >> 31;
        sint32 separator_bottom = separator_top + (separator_gap + sign ^ sign);

        setlen(separator, 5);
        separator->rgbc.code = 40;
        separator->p[0].x = ((uint16)0);
        separator->p[0].y = ((uint16)separator_top);
        separator->p[1].x = ((uint16)384);
        separator->p[1].y = ((uint16)separator_top);
        separator->p[2].x = ((uint16)0);
        separator->p[2].y = ((uint16)separator_bottom);
        separator->p[3].x = ((uint16)384);
        separator->p[3].y = ((uint16)separator_bottom);
        hd_ui_hud_region(separator, sizeof(*separator), HD_UI_FRAME_STRETCH, 0);
        separator->tag = separator->tag & 0xFF000000 | (*ordering_slot) & 0xFFFFFF;
        *ordering_slot = (*ordering_slot) & 0xFF000000 | packet & 0xFFFFFF;
    }

    for (player_index = 0; player_index < (sint32)cur_session->player_count; ++player_index)
    {
        RIDER_ACTOR *rider;
        XASSERT((uint32)player_index < RACE_HUD_PLAYER_COUNT);
        XASSERT(!((uint32)player_index >= RACE_HUD_PLAYER_COUNT || (uint32)player_index >= race_hud.packet_players || !race_hud.packet_storage));

        rider = rider_actor_roots.players[player_index];
        XASSERT(rider);

        uint32 *ordering_slot = render_context.race_ordering.player_hud_ot[(uint32)player_index];
        RACE_HUD_PACKET *packets = race_hud.packets[(uint32)player_index];
        uint32 pursuit_layout = context->race_mode == 33 || ((context->race_mode & 1u) && context->rider[player_index] >= 18);
        register_hd_player_layout(packets, player_index, pursuit_layout);
        RACE_HUD_DISPLAY *display = &race_hud.display[(uint32)player_index];
        RACE_HUD_BLINK *state = race_hud.blink[(uint32)player_index];
        RACE_HUD_PANEL *animation = race_hud.panels[(uint32)player_index];
        uint32 status_flags = rider_query_hud_route_flags(rider);
        uint32 mode = context->race_mode;

        if (((sint8)context->mode) == 6)
        {
            if (!(mode & 0x10))
                continue;
            if (race_hud.display_mode == 2)
                link_packet_idx(ordering_slot, packets, 105, 108);
            link_packet_idx(ordering_slot, packets, 0, 0);
            continue;
        }
        {
            RIDER_STATE *descriptor = rider->descriptor;
            XASSERT(descriptor);

            uint32 suppressed = ((mode & 1) != 0 || mode == 44) && (rider->motion.input_flags & 0x08000000) != 0;

            race_hud.player_suppressed[(uint32)player_index] = suppressed;
            if ((mode & 1) != 0 && !session_state.race_control.demo_mode && mode != 44 && (descriptor->kind_flags & 0xFu) == 2 && (mode != 33 || descriptor->rank == 248))
            {
                draw_outcome_message(packets, rider, state, player_index);
                draw_outcome(ordering_slot, packets, state, rider);
            }

            if (session_state.race_control.demo_mode || suppressed || descriptor->finish_ticks)
            {
                draw_status_message(packets, state, rider, player_index);
            }
            else
            {
                draw_transition(ordering_slot, packets, display, rider);
                draw_boosts(ordering_slot, packets, display, rider, state);
                if (!(mode & 1) || mode == 33 || (descriptor->kind_flags & 0xFu) != 2)
                {
                    draw_speed(ordering_slot, packets, display, rider);
                    draw_distance(ordering_slot, packets, display, player_index);
                    link_packet_idx(ordering_slot, packets, 9, 9);
                }
                else
                {
                    draw_time_limit(ordering_slot, packets, state, display, rider);
                    link_packet_idx(ordering_slot, packets, 51, 51);
                }
                if (!(mode & 4))
                    draw_target_distance(ordering_slot, packets, display, rider, player_index);

                if ((mode & 1) != 0 && (descriptor->kind_flags & 0xFu) == 2)
                {
                    draw_target_label(ordering_slot, packets + 94, player_index);
                    draw_minimap(rider, player_index);
                    link_packet_idx(ordering_slot, packets, 50, 50);
                    link_packet_idx(ordering_slot, packets, 104, 104);
                    if (mode == 33)
                        draw_hit_count(ordering_slot, packets, state, rider, player_index, status_flags);
                    else
                        draw_session_rounds(ordering_slot, packets, player_index, status_flags);
                }
                else if ((mode & 4) != 0 && mode != 44 || mode == 44 && context->mission_phase < 2)
                {
                    draw_time(ordering_slot, packets, display, state, rider, (uint32)(mode == 44 || mode == 36), status_flags);
                    if (mode == 4)
                        draw_split_times(ordering_slot, packets, state, rider, status_flags);
                }
                else
                {
                    if (!(mode & 4))
                        draw_hit_count(ordering_slot, packets, state, rider, player_index, status_flags);
                    draw_rank(ordering_slot, packets, display, rider, status_flags, player_index, state);
                    draw_minimap(rider, player_index);
                    link_packet_idx(ordering_slot, packets, 8, 8);
                    link_packet_idx(ordering_slot, packets, 104, 104);
                }

                update_animations(rider, packets, animation, player_index, draw_opponent(ordering_slot, packets, display, rider, player_index, animation, state));
                draw_rider_panel(ordering_slot, packets, display, rider, player_index, animation, state);
                draw_rider_labels(packets, player_index, animation);
                draw_outcome(ordering_slot, packets, state, rider);
                draw_input_hint(ordering_slot, packets, display, rider, status_flags, state, player_index);
            }
        }

        if ((mode & 0x10) != 0 && race_hud.display_mode == 2)
            link_packet_idx(ordering_slot, packets, 105, 108);
        link_packet_idx(ordering_slot, packets, 0, 0);
    }

    {
        XASSERT(render_context.fixed_packets);

        DR_MODE *separator = &render_context.fixed_packets->hud_separator;
        uint32 separator_addr = gpu_packet_link((uintptr)separator);
        setlen(separator, 1);
        separator->code[0] = 0xE1000600;
        uint32 *ordering_slot = render_context.race_ordering.effect_ot[0];

        uint32 separator_tag = (*ordering_slot) | 0x01000000;
        separator->tag = separator_tag;
        *ordering_slot = separator_addr & 0x00FFFFFF;
        return separator_tag;
    }
}

uint32 race_hud_draw(void)
{
    FUNCTION_MARKER(0x8005E848, "RASHCDG.BIN");
#if USE_NET
    const char *status = online_status();
    if (status && race_hud.enabled && font_system.race_font_id < FONT_SLOT_COUNT)
        font_draw_text(font_system.race_font_id, (const uint8 *)status, 100, 8, render_context.race_ordering.player_hud_ot[0], 0x40acff);
#endif
    return draw_players(race_hud.enabled);
}

static uint32 rider_query_hud_route_flags(RIDER_ACTOR *rider);

static uint32 rider_query_hud_route_flags(RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x8003C590, "SLUS_010.53");
    XASSERT(rider != NULL);
    XASSERT(rider);

    ACTOR_SPATIAL *spatial = &rider->motion.spatial;
    uint32 flags = spatial->road_position.route_key >> 16 == 1 ? 0x80 : 0;
    if (actor_route_is_blocked(spatial, &rider->motion.descriptor) == 0 && rider->descriptor->flags & 0x80)
    {
        const ROAD_PIECE *piece = spatial->route.state.piece_ref;
        XASSERT(piece != NULL);
        XASSERT(piece);

        sint32 direction_dot_for_sign = vector3_dot(spatial->direction.values, piece->tangent);
        uint32 direction_dot_word = vector3_dot(spatial->direction.values, piece->tangent);
        if ((sint32)((direction_dot_for_sign >> 31) + direction_dot_word ^ (sint32)vector3_dot(spatial->direction.values, piece->tangent) >> 31) > 0xC000)
            flags |= 1;
    }
    if (!(flags & 1) && actor_route_is_blocked(spatial, &rider->motion.descriptor) != 0)
        flags |= 2;
    if (!(flags & 3) && spatial->road_position.route_key >> 16 == 0)
    {
        uint32 nearest;
        uint32 roads[4];
        sint32 distance = road_distance_to_junction(&spatial->road_position, &nearest, 1);
        if (nearest == UINT32_MAX)
            return flags;
        if ((sint32)race_rules.actor_distance_limit_q16[cur_session->difficulty] < distance)
            return flags;
        {
            ROAD_INTERSECTION_REFERENCE connected_intersection = road_intersection_find_connected(spatial->intersection, nearest);
            if (!road_intersection_present(connected_intersection))
                return flags;
            if (track_map_collect_exit_roads(nearest, ((uint16)spatial->road_position.route_key), roads, 3) == 2)
            {
                if (road_intersection_has_road(connected_intersection, roads[0]))
                    flags |= 0x10;
                if (road_intersection_has_road(connected_intersection, roads[1]))
                    flags |= 0x40;
            }
        }
    }
    return flags;
}
