#include <stdio.h>
#include <stdlib.h>

#include "xport.h"
#include "online.h"
#include "font.h"
#include "menu_render.h"
#include "menu.h"
#include "menu_entries.h"
#include "psx.h"
#include "actors.h"
#include "input.h"
#include "render.h"
#include "audio.h"
#include "session.h"
#include "save.h"
#include "menu_input.h"
#include "video.h"
#include "common.h"
#include "menu_assets.h"

static uint32 menu_draw_controls_legend(MENU_HEADER *menu, MENU_ENTRY *entry);

enum
{
    MENU_CONTROL_LEGEND_FIRST_LABEL = 212,
    MENU_CONTROL_LEGEND_IMAGE_COUNT = 6
};

static const uint32 control_legend_images[MENU_CONTROL_LEGEND_IMAGE_COUNT] = {
    0x4455504A, /* JPUD */
    0x585F504A, /* JP_X */
    0x524C504A, /* JPLR */
    0x47495254, /* TRIG */
    0x45525153, /* SQRE */
    0x4C435243  /* CRCL */
};

MENU_RESULT_MESSAGE menu_result_message;

MENU_STATISTICS menu_statistics;

static uint32 draw_active_player(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 font;
    FUNCTION_MARKER(0x8007219C, "RASHCDF.BIN");
    if (!((menu->entries + ((sint32)((uint32)((sint16)menu->selected))))->flags & 256))
        return 1;
    font = menu_font_ids[0];
    if (font != UINT32_MAX)
        font_slots[font].palette_index = (uint8)0;
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, game_options.active_player + 18, rect->rectangle, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    return 1;
}

static uint32 draw_player_count(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 font;
    uint16 shifted[4];
    uint32 id;
    FUNCTION_MARKER(0x80072248, "RASHCDF.BIN");
    if (!((menu->entries + ((sint32)((uint32)((sint16)menu->selected))))->flags & 256))
        return 1;
    font = menu_font_ids[0];
    if (font != UINT32_MAX)
        font_slots[font].palette_index = (uint8)0;
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, 29, rect->rectangle, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    shifted[0] = (uint16)(rect->rectangle[0] + 95);
    shifted[1] = rect->rectangle[1];
    shifted[2] = rect->rectangle[2];
    shifted[3] = rect->rectangle[3];
    font = menu_font_ids[0];
    id = game_options.player_count + 7;
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, id, shifted, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    return 1;
}

static uint32 draw_track_setting(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 font;
    uint16 shifted[4];
    uint32 id;
    FUNCTION_MARKER(0x80072388, "RASHCDF.BIN");
    if (!((menu->entries + ((sint32)((uint32)((sint16)menu->selected))))->flags & 256))
        return 1;
    font = menu_font_ids[0];
    if (font != UINT32_MAX)
        font_slots[font].palette_index = (uint8)0;
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, 30, rect->rectangle, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    shifted[0] = (uint16)(rect->rectangle[0] + 95);
    shifted[1] = rect->rectangle[1];
    shifted[2] = rect->rectangle[2];
    shifted[3] = rect->rectangle[3];
    font = menu_font_ids[0];
    id = 297 + 6 * ((sint8)game_options.track_index);
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, id, shifted, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    return 1;
}

static uint32 draw_time_limit(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 font;
    uint16 shifted[4];
    char text[64];
    sint32 number;
    sint32 difficulty;
    FUNCTION_MARKER(0x800724D0, "RASHCDF.BIN");
    if (!((menu->entries + ((sint32)((uint32)((sint16)menu->selected))))->flags & 256))
        return 1;
    font = menu_font_ids[0];
    if (font != UINT32_MAX)
        font_slots[font].palette_index = (uint8)0;
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, 1591, rect->rectangle, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    shifted[0] = (uint16)(rect->rectangle[0] + 95);
    shifted[1] = rect->rectangle[1];
    shifted[2] = rect->rectangle[2];
    shifted[3] = rect->rectangle[3];
    difficulty = (sint8)game_options.difficulty;
    XASSERT(difficulty >= 0 && difficulty < GAME_DIFFICULTY_COUNT);
    number = game_difficulty[difficulty].time_limit_seconds;
    snprintf(text, sizeof(text), "%d:%02d", number / 60, number % 60);
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    font_draw_aligned(font, (const uint8 *)text, shifted, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    return 1;
}

static uint32 draw_round_count(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 font;
    uint16 shifted[4];
    char text[64];
    sint32 number;
    sint32 difficulty;
    FUNCTION_MARKER(0x80072668, "RASHCDF.BIN");
    if (!((menu->entries + ((sint32)((uint32)((sint16)menu->selected))))->flags & 256))
        return 1;
    font = menu_font_ids[0];
    if (font != UINT32_MAX)
        font_slots[font].palette_index = (uint8)0;
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, 1592, rect->rectangle, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    shifted[0] = (uint16)(rect->rectangle[0] + 95);
    shifted[1] = rect->rectangle[1];
    shifted[2] = rect->rectangle[2];
    shifted[3] = rect->rectangle[3];
    difficulty = (sint8)game_options.difficulty;
    XASSERT(difficulty >= 0 && difficulty < GAME_DIFFICULTY_COUNT);
    number = game_difficulty[difficulty].round_count;
    snprintf(text, sizeof(text), "%02d", number);
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    font_draw_aligned(font, (const uint8 *)text, shifted, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    return 1;
}

static uint32 draw_vehicle_type(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 font;
    uint16 shifted[4];
    uint32 id;
    FUNCTION_MARKER(0x800727C8, "RASHCDF.BIN");
    if (!((menu->entries + ((sint32)((uint32)((sint16)menu->selected))))->flags & 256))
        return 1;
    font = menu_font_ids[0];
    if (font != UINT32_MAX)
        font_slots[font].palette_index = (uint8)0;
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, 31, rect->rectangle, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    shifted[0] = (uint16)(rect->rectangle[0] + 60);
    shifted[1] = rect->rectangle[1];
    shifted[2] = rect->rectangle[2];
    shifted[3] = rect->rectangle[3];
    id = ((sint16)menu_vehicle_type_label(((sint8)player_profiles[0].vehicle_type)));
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, id, shifted, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    return 1;
}

static uint32 draw_vehicle_variant(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 font;
    uint16 shifted[4];
    uint32 id;
    FUNCTION_MARKER(0x80072910, "RASHCDF.BIN");
    if (!((menu->entries + ((sint32)((uint32)((sint16)menu->selected))))->flags & 256))
        return 1;
    font = menu_font_ids[0];
    if (font != UINT32_MAX)
        font_slots[font].palette_index = (uint8)0;
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, 32, rect->rectangle, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    shifted[0] = (uint16)(rect->rectangle[0] + 60);
    shifted[1] = rect->rectangle[1];
    shifted[2] = rect->rectangle[2];
    shifted[3] = rect->rectangle[3];
    id = ((sint16)menu_vehicle_variant_label(((sint8)player_profiles[0].vehicle_type), ((sint8)player_profiles[0].vehicle_variant)));
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, id, shifted, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    return 1;
}

static uint32 reset_panel_font_pal(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    FUNCTION_MARKER(0x800758D4, "RASHCDF.BIN");
    {
        uint32 palette_font = menu_font_ids[0];
        if (palette_font != UINT32_MAX)
            font_slots[palette_font].palette_index = (uint8)0;
    }
    return 1;
}

static uint32 draw_selector_label(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    MENU_INFO_TEXT *desc;
    FUNCTION_MARKER(0x80075AFC, "RASHCDF.BIN");
    {
        uint32 palette_font = menu_font_ids[2];
        if (palette_font != UINT32_MAX)
            font_slots[palette_font].palette_index = (uint8)0;
    }
    desc = menu_info_text_for_selector(rect->selector);
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(menu_font_ids[0], ((sint16)desc->label_id), rect->rectangle, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    return 1;
}

static uint32 draw_difficulty(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 font;
    uint32 id;
    uint16 shifted[4];
    FUNCTION_MARKER(0x80072AF4, "RASHCDF.BIN");
    if (!((menu->entries + ((sint32)((uint32)((sint16)menu->selected))))->flags & 256))
        return 1;
    font = menu_font_ids[0];
    if (font != UINT32_MAX)
        font_slots[font].palette_index = (uint8)0;
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, 24, rect->rectangle, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    shifted[0] = (uint16)(rect->rectangle[0] + 95);
    shifted[1] = rect->rectangle[1];
    shifted[2] = rect->rectangle[2];
    shifted[3] = rect->rectangle[3];
    id = ((sint16)menu_difficulty_label(((sint8)game_options.difficulty), game_options.mode));
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, id, shifted, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    return 1;
}

static uint32 draw_difficulty_wide(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 font;
    uint32 id;
    uint16 shifted[4];
    FUNCTION_MARKER(0x80072C44, "RASHCDF.BIN");
    if (!((menu->entries + ((sint32)((uint32)((sint16)menu->selected))))->flags & 256))
        return 1;
    font = menu_font_ids[0];
    if (font != UINT32_MAX)
        font_slots[font].palette_index = (uint8)0;
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, 24, rect->rectangle, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    shifted[0] = (uint16)(rect->rectangle[0] + 120);
    shifted[1] = rect->rectangle[1];
    shifted[2] = rect->rectangle[2];
    shifted[3] = rect->rectangle[3];
    id = ((sint16)menu_difficulty_label(((sint8)game_options.difficulty), game_options.mode));
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, id, shifted, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    return 1;
}

static uint32 draw_event_round(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 font;
    uint16 shifted[4];
    char text[64];
    FUNCTION_MARKER(0x80072D94, "RASHCDF.BIN");
    if (!((menu->entries + ((sint32)((uint32)((sint16)menu->selected))))->flags & 256))
        return 1;
    font = menu_font_ids[0];
    if (font != UINT32_MAX)
        font_slots[font].palette_index = (uint8)0;
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, 222, rect->rectangle, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    shifted[0] = (uint16)(rect->rectangle[0] + 120);
    shifted[1] = rect->rectangle[1];
    shifted[2] = rect->rectangle[2];
    shifted[3] = rect->rectangle[3];
    const LOCALIZATION_TABLE *localized_strings = font_system.strings;
    XASSERT(localized_strings && (uint32)(1u) < localized_strings->count);

    snprintf(text, sizeof(text), "%01d%s%01d", game_options.event_round, (const char *)localized_strings->strings[1], game_options.mode == 32 ? 9 : 6);
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    font_draw_aligned(font, (const uint8 *)text, shifted, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    return 1;
}

static uint32 draw_course(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 font;
    uint32 id;
    uint16 shifted[4];
    FUNCTION_MARKER(0x80072F2C, "RASHCDF.BIN");
    if (!((menu->entries + ((sint32)((uint32)((sint16)menu->selected))))->flags & 256))
        return 1;
    font = menu_font_ids[0];
    if (font != UINT32_MAX)
        font_slots[font].palette_index = (uint8)0;
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, 25, rect->rectangle, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    shifted[0] = (uint16)(rect->rectangle[0] + 95);
    shifted[1] = rect->rectangle[1];
    shifted[2] = rect->rectangle[2];
    shifted[3] = rect->rectangle[3];
    id = ((sint16)menu_course_label(((sint8)game_options.course_id)));
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, id, shifted, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    return 1;
}

static uint32 draw_rider(MENU_HEADER *menu, MENU_ENTRY *entry, uint32 selector)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 font;
    uint32 id;
    uint16 shifted[4];
    uint32 player;
    FUNCTION_MARKER(0x80073074, "RASHCDF.BIN");
    if (!((menu->entries + ((sint32)((uint32)((sint16)menu->selected))))->flags & 256))
        return 1;
    font = menu_font_ids[0];
    if (font != UINT32_MAX)
        font_slots[font].palette_index = (uint8)0;
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, (selector == 5 ? 26 : selector == 6 ? 27 : 28), rect->rectangle, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    shifted[0] = (uint16)(rect->rectangle[0] + 95);
    shifted[1] = rect->rectangle[1];
    shifted[2] = rect->rectangle[2];
    shifted[3] = rect->rectangle[3];
    player = selector == 5 || selector == 6 ? 0 : 1;
    if (game_options.mode == 4)
        player = game_options.active_player;
    id = ((sint16)menu_rider_label(((sint8)player_profiles[player].rider)));
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, id, shifted, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    return 1;
}

static uint32 draw_team_setting(MENU_HEADER *menu, MENU_ENTRY *entry, uint32 selector)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 font;
    uint32 id;
    uint16 shifted[4];
    sint32 status;
    FUNCTION_MARKER(0x80073234, "RASHCDF.BIN");
    if (!((menu->entries + ((sint32)((uint32)((sint16)menu->selected))))->flags & 256))
        return 1;
    font = menu_font_ids[0];
    if (font != UINT32_MAX)
        font_slots[font].palette_index = (uint8)0;
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, 199, rect->rectangle, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    shifted[0] = (uint16)(rect->rectangle[0] + 95);
    shifted[1] = rect->rectangle[1];
    shifted[2] = rect->rectangle[2];
    shifted[3] = rect->rectangle[3];
    status = ((sint8)player_profiles[(selector != 8)].team_setting);
    id = status == 1 ? 196 : status == 2 ? 197 : 198;
    font = menu_font_ids[0];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, id, shifted, (menu_draw_state.primary_ot + ot_index), rect->color, rect->mode);
    return 1;
}

static uint32 menu_statistics_draw_career(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 *link;
    uint32 id;
    uint16 position[4];
    char text[128];
    FUNCTION_MARKER(0x80074194, "RASHCDF.BIN");
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    link = menu_draw_state.primary_ot + ot_index;
    {
        uint32 palette_font = menu_font_ids[0];
        if (palette_font != UINT32_MAX)
            font_slots[palette_font].palette_index = (uint8)0;
    }
    position[0] = (uint16)(rect->rectangle[0] + 10);
    position[1] = rect->rectangle[1];
    position[2] = rect->rectangle[2];
    position[3] = rect->rectangle[3];
    text_draw_aligned_id(menu_font_ids[0], 1541, position, link, rect->color, rect->mode);
    position[0] = (uint16)(position[0] + 160);
    id = ((sint16)menu_difficulty_label(((sint8)game_options.difficulty), game_options.mode));
    text_draw_aligned_id(menu_font_ids[0], id, position, link, rect->color, rect->mode);
    if (((sint16)menu_statistics.event_round) < game_options.event_round)
    {
        menu_statistics.career_ticks = (uint8)(menu_statistics.career_ticks + 1);
        if (((sint8)menu_statistics.career_ticks) >= 6)
        {
            menu_statistics.career_ticks = (uint8)0;
            menu_statistics.event_round = (uint16)(menu_statistics.event_round + 1);
        }
    }
    position[0] = (uint16)(rect->rectangle[0] + 10);
    position[1] = (uint16)(position[1] + 14);
    text_draw_aligned_id(menu_font_ids[0], ((sint16)(menu_statistics.event_round + 1510)), position, link, rect->color, rect->mode);
    if (((sint16)menu_statistics.event_round) != game_options.event_round)
        return 1;
    if (((sint16)menu_statistics.placements[0]) < ((sint16)game_progress.players[0].outcomes[0]))
    {
        menu_statistics.career_ticks = (uint8)(menu_statistics.career_ticks + 1);
        if (((sint8)menu_statistics.career_ticks) >= 6)
        {
            menu_statistics.career_ticks = (uint8)0;
            menu_statistics.placements[0] = (uint16)(menu_statistics.placements[0] + 1);
        }
    }
    position[1] = (uint16)(position[1] + 14);
    text_draw_aligned_id(menu_font_ids[0], 1517, position, link, rect->color, rect->mode);
    position[0] = (uint16)(position[0] + 160);
    snprintf(text, sizeof(text), "%02d", ((sint16)menu_statistics.placements[0]));
    font_draw_aligned(menu_font_ids[0], (const uint8 *)text, position, link, rect->color, rect->mode);
    if (((sint16)menu_statistics.event_round) != game_options.event_round || ((sint16)menu_statistics.placements[0]) != ((sint16)game_progress.players[0].outcomes[0]))
        return 1;
    if (((sint16)menu_statistics.placements[1]) < ((sint16)game_progress.players[0].outcomes[1]))
    {
        menu_statistics.career_ticks = (uint8)(menu_statistics.career_ticks + 1);
        if (((sint8)menu_statistics.career_ticks) >= 6)
        {
            menu_statistics.career_ticks = (uint8)0;
            menu_statistics.placements[1] = (uint16)(menu_statistics.placements[1] + 1);
        }
    }
    position[0] = (uint16)(rect->rectangle[0] + 10);
    position[1] = (uint16)(position[1] + 14);
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(menu_font_ids[0], 1518, position, menu_draw_state.primary_ot + ot_index, rect->color, rect->mode);
    position[0] = (uint16)(position[0] + 160);
    snprintf(text, sizeof(text), "%02d", ((sint16)menu_statistics.placements[1]));
    font_draw_aligned(menu_font_ids[0], (const uint8 *)text, position, link, rect->color, rect->mode);
    return 1;
}

static uint32 draw_leaderboard(void)
{
    sint32 ot_idx;
    uint32 *ordering_link;
    uint32 row;
    uint32 column;
    uint32 rider_label_id;
    const LEADERBOARD_ENTRY *leaderboard_entry;
    sint32 minutes, seconds, hundredths;
    uint16 column_bounds[5][4] = {
        {31,  75, 120, 120},
        {53,  75, 120, 120},
        {189, 75, 120, 120},
        {340, 75, 120, 120},
        {419, 75, 120, 120},
    };
    char text[128];
    FUNCTION_MARKER(0x80074C9C, "RASHCDF.BIN");
    ot_idx = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_idx >= 0 && ot_idx < 72);

    ordering_link = menu_draw_state.primary_ot + ot_idx;
    {
        uint32 palette_font = menu_font_ids[2];
        if (palette_font != UINT32_MAX)
            font_slots[palette_font].palette_index = (uint8)0;
    }
    for (column = 0; column < 5; ++column)
    {
        text_draw_aligned_id(menu_font_ids[2], 225 + column, column_bounds[column], ordering_link, 0xB9A096, 0);
    }
    leaderboard_entry = leaderboards[(uint32)((sint8)menu_options_state.leaderboard_course) - 56].entries;
    for (row = 0; row < 8; ++row, ++leaderboard_entry)
    {
        for (column = 0; column < 5; ++column)
        {
            column_bounds[column][1] = (uint16)(column_bounds[column][1] + 14);
        }
        snprintf(text, sizeof(text), "%d", row + 1);
        font_draw_aligned(menu_font_ids[2], (const uint8 *)text, column_bounds[0], ordering_link, 0xB9A096, 0);
        font_draw_aligned(menu_font_ids[2], (const uint8 *)leaderboard_entry->name, column_bounds[1], ordering_link, 0x286EB4, 0);
        rider_label_id = menu_rider_label((sint8)leaderboard_entry->rider);
        text_draw_aligned_id(menu_font_ids[2], rider_label_id, column_bounds[2], ordering_link, 0x286EB4, 0);
        if ((sint32)leaderboard_entry->ticks == 9999)
            snprintf(text, sizeof(text), "00:00.00");
        else
        {
            minutes = (sint32)leaderboard_entry->ticks / 18000;
            seconds = (sint32)leaderboard_entry->ticks / 300 - 60 * minutes;
            hundredths = (sint32)leaderboard_entry->ticks / 3 - 100 * ((sint32)leaderboard_entry->ticks / 300);
            snprintf(text, sizeof(text), "%02d:%02d.%02d", minutes, seconds, hundredths);
        }
        font_draw_aligned(menu_font_ids[2], (const uint8 *)text, column_bounds[3], ordering_link, 0x286EB4, 0);
        if (leaderboard_entry->options[2])
            text_draw_aligned_id(menu_font_ids[2], 230, column_bounds[4], ordering_link, 0x286EB4, 0);
        if (leaderboard_entry->options[0])
            text_draw_aligned_id(menu_font_ids[2], 231, column_bounds[4], ordering_link, 0x286EB4, 0);
        if (leaderboard_entry->options[1])
            text_draw_aligned_id(menu_font_ids[2], 232, column_bounds[4], ordering_link, 0x286EB4, 0);
    }
    return 1;
}

static uint32 draw_music_tracks(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    MENU_INFO_PANEL *rect = entry->info_panel;
    MENU_INFO_TEXT *desc;
    uint32 *link;
    uint32 *image_link;
    uint32 *arrow_link;
    uint32 *ot_base;
    sint32 ot_index;
    uint32 current;
    uint32 row;
    uint32 selected;
    sint32 previous;
    sint32 count;
    uint16 position[4];
    MENU_SPRITE image;
    MENU_SPRITE arrow;
    FUNCTION_MARKER(0x80075D0C, "RASHCDF.BIN");
    ot_base = menu_draw_state.primary_ot;
    ot_index = (sint8)menu_draw_state.layer;
    XASSERT(ot_base && ot_index + 1 >= 0 && ot_index + 4 < 72);

    image_link = ot_base + (ot_index + 4);
    arrow_link = ot_base + (ot_index + 3);
    link = ot_base + (ot_index + 1);
    image.color = 0x808080;
    image.x = (uint16)27;
    arrow.color = 0x808080;
    {
        uint32 palette_font = menu_font_ids[1];
        if (palette_font != UINT32_MAX)
            font_slots[palette_font].palette_index = (uint8)0;
    }
    position[0] = rect->rectangle[0];
    position[1] = rect->rectangle[1];
    position[2] = 40;
    position[3] = rect->rectangle[3];
    text_draw_aligned_id(1, 1558, position, link, 0xB9A096, 2);
    position[0] = (uint16)(rect->rectangle[0] + 95);
    position[2] = 160;
    text_draw_aligned_id(1, 1559, position, link, 0xB9A096, 2);
    position[0] = (uint16)(rect->rectangle[0] + 255);
    position[2] = 220;
    text_draw_aligned_id(1, 1560, position, link, 0xB9A096, 2);
    position[1] = (uint16)(position[1] + 20);
    previous = (sint8)resource_directory[31]->selected;
    selected = menu_music_state.selected_track;
    count = 0;
    while (count < ((sint8)menu_options_state.track_scroll))
    {
        current = resource_choice_prev_index(resource_directory[31]);
        ++count;
        resource_directory[31]->selected = (uint8)current;
    }

    {
        uint32 palette_font = menu_font_ids[2];
        if (palette_font != UINT32_MAX)
            font_slots[palette_font].palette_index = (uint8)0;
    }
    resource_selection_state.current_root = resource_directory[31];
    for (row = 0; row < 5; ++row)
    {
        menu_music_state.selected_track = (resource_directory[31]->options + ((sint32)((uint32)((sint8)resource_directory[31]->selected))))->value;
        position[0] = rect->rectangle[0];
        position[2] = 40;
        desc = menu_info_text_for_selector(39);
        if (desc)
        {
            image.y = (uint16)(position[1] - 3);
            if (previous == ((sint8)resource_directory[31]->selected))
            {
                text_draw_aligned_id(menu_font_ids[2], ((sint16)desc->label_id), position, link, 0xA08C8C, 2);
                image.image_id = 0x48544253;
                menu_draw_sprite(menu, &image, image_link);
                arrow.image_id = 0x5752414C;
                arrow.x = (uint16)13;
                arrow.y = (uint16)(position[1] - 3);
                menu_draw_sprite(menu, &arrow, arrow_link);
                arrow.image_id = 0x57524152;
                arrow.x = (uint16)68;
                arrow.y = (uint16)(position[1] - 3);
                menu_draw_sprite(menu, &arrow, arrow_link);
            }
            else
            {
                image.image_id = 0x4E544253;
                menu_draw_sprite(menu, &image, image_link);
                text_draw_aligned_id(menu_font_ids[2], ((sint16)desc->label_id), position, link, 0x286EB4, 2);
            }
        }
        position[0] = (uint16)(rect->rectangle[0] + 95);
        position[2] = 160;
        desc = menu_info_text_for_selector(57);
        if (desc)
        {
            text_draw_aligned_id(menu_font_ids[2], ((sint16)desc->label_id), position, link, ((previous == ((sint8)resource_directory[31]->selected)) ? 0xA08C8C : 0x286EB4), 2);
        }
        position[0] = (uint16)(rect->rectangle[0] + 255);
        position[2] = 220;
        desc = menu_info_text_for_selector(58);
        if (desc)
        {
            text_draw_aligned_id(menu_font_ids[2], ((sint16)desc->label_id), position, link, ((previous == ((sint8)resource_directory[31]->selected)) ? 0xA08C8C : 0x286EB4), 2);
        }
        current = resource_choice_next_index(resource_directory[31]);
        resource_directory[31]->selected = (uint8)current;
        position[1] = (uint16)(position[1] + 14);
    }

    resource_directory[31]->selected = (uint8)previous;
    menu_music_state.selected_track = (uint8)selected;
    desc = menu_info_text_for_selector(59);
    if (desc)
    {
        position[0] = 45;
        position[1] = 150;
        position[2] = 428;
        position[3] = 80;
        text_draw_aligned_id(menu_font_ids[2], ((sint16)desc->label_id), position, link, 0xA08C8C, 3);
    }
    resource_selection_state.current_root = 0;
    return 1;
}

static uint32 draw_scrolling_credits(MENU_HEADER *menu, MENU_INFO_PANEL *rectangle)
{
    sint32 ot_index;
    RENDER_CONTEXT *context;
    DRAWENV *view;
    uint32 *link;
    uint32 visible = 0;
    uint32 cursor;
    uint32 bottom;
    uint32 label;
    sint32 offset_x, offset_y;
    uint16 position[4];
    FUNCTION_MARKER(0x80070DD4, "RASHCDF.BIN");
    context = cur_render_context;
    view = &context->env[context->draw_idx].draw;
    offset_x = view->ofs[0];
    offset_y = view->ofs[1];
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    link = menu_draw_state.primary_ot + ot_index;
    render_draw_area(offset_x, offset_y, 512, 240, link);
    if (((sint16)menu->phase) == 32767)
    {
        menu_draw_state.info_scroll_y = (uint16)230;
        rectangle->delay_ticks = (uint8)0;
    }
    else if ((sint8)rectangle->delay_ticks < (sint8)rectangle->delay_limit)
        rectangle->delay_ticks = (uint8)(rectangle->delay_ticks + 1);
    else
    {
        menu_draw_state.info_scroll_y = (uint16)(menu_draw_state.info_scroll_y - ((sint8)rectangle->scroll_step));
        rectangle->delay_ticks = (uint8)0;
    }
    cursor = menu_draw_state.info_scroll_y;
    position[0] = rectangle->rectangle[0];
    position[2] = rectangle->rectangle[2];
    bottom = rectangle->rectangle[1] + rectangle->rectangle[3];
    {
        uint32 palette_font = menu_font_ids[2];
        if (palette_font != UINT32_MAX)
            font_slots[palette_font].palette_index = (uint8)0;
    }
    for (label = 1596; label < 1945; ++label)
    {
        if ((sint16)cursor >= (sint16)bottom)
            break;
        if (((sint16)cursor) + (sint8)rectangle->line_height >= (sint16)rectangle->rectangle[1])
        {
            ++visible;
            position[1] = (uint16)cursor;
            position[3] = (uint16)(bottom - cursor);
            text_draw_aligned_id(menu_font_ids[2], label, position, link, rectangle->color, rectangle->mode);
        }
        cursor += ((sint8)rectangle->line_height);
    }
    render_draw_area((sint16)rectangle->rectangle[0] + offset_x, (sint16)rectangle->rectangle[1] + offset_y, (sint16)rectangle->rectangle[2], (sint16)rectangle->rectangle[3], link);
    if ((sint16)menu_draw_state.info_scroll_y < (sint16)bottom && !visible)
        menu_video_state.flags = (uint16)(menu_video_state.flags | 8);
    return 1;
}

static uint32 menu_statistics_draw_interactions(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *panel = entry->info_panel;
    uint32 *ot_entry;
    uint32 row;
    uint32 column;
    uint32 prev_row;
    uint32 stat_row;
    sint32 interaction_stat0;
    sint32 interaction_stat1;
    uint16 *disp_stats;
    uint16 position[4];
    char text[128];
    FUNCTION_MARKER(0x80073BAC, "RASHCDF.BIN");
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    ot_entry = menu_draw_state.primary_ot + ot_index;
    {
        uint32 palette_font = menu_font_ids[0];
        if (palette_font != UINT32_MAX)
            font_slots[palette_font].palette_index = (uint8)0;
    }
    position[0] = (uint16)(panel->rectangle[0] + 120);
    position[1] = panel->rectangle[1];
    position[2] = panel->rectangle[2];
    position[3] = panel->rectangle[3];
    text_draw_aligned_id(menu_font_ids[0], 1519, position, ot_entry, panel->color, panel->mode);
    position[0] = (uint16)(panel->rectangle[0] + 170);
    text_draw_aligned_id(menu_font_ids[0], 1520, position, ot_entry, panel->color, panel->mode);
    position[0] = (uint16)(panel->rectangle[0] + 10);
    for (row = 0; row < 3; ++row)
    {
        position[1] = (uint16)(position[1] + 14);
        text_draw_aligned_id(menu_font_ids[0], 1521 + row, position, ot_entry, panel->color, panel->mode);
    }
    position[1] = (uint16)(panel->rectangle[1] + 14);
    for (row = 0; row < 3; ++row)
    {
        for (prev_row = 0; prev_row < row; ++prev_row)
        {
            disp_stats = menu_statistics.interactions[prev_row];
            interaction_stat0 = (prev_row == 1 ? player_profiles[0].statistics[0].hit_count : prev_row == 0 ? player_profiles[0].statistics[0].item_transfers : player_profiles[0].statistics[0].knockdowns);
            interaction_stat1 = (prev_row == 1 ? player_profiles[0].statistics[1].hit_count : prev_row == 0 ? player_profiles[0].statistics[1].item_transfers : player_profiles[0].statistics[1].knockdowns);
            if (((sint16)(*disp_stats)) != interaction_stat0 || ((sint16)disp_stats[1]) != interaction_stat1)
                return 1;
        }
        disp_stats = menu_statistics.interactions[row];
        stat_row = row;
        interaction_stat0 = (stat_row == 1 ? player_profiles[0].statistics[0].hit_count : stat_row == 0 ? player_profiles[0].statistics[0].item_transfers : player_profiles[0].statistics[0].knockdowns);
        interaction_stat1 = (stat_row == 1 ? player_profiles[0].statistics[1].hit_count : stat_row == 0 ? player_profiles[0].statistics[1].item_transfers : player_profiles[0].statistics[1].knockdowns);
        if (((sint16)(*disp_stats)) < interaction_stat0 || ((sint16)disp_stats[1]) < interaction_stat1)
        {
            menu_statistics.interaction_ticks = (uint16)(menu_statistics.interaction_ticks + 1);
            if (((sint16)menu_statistics.interaction_ticks) >= 6)
            {
                menu_statistics.interaction_ticks = (uint16)0;
                if (((sint16)(*disp_stats)) < interaction_stat0)
                    (*disp_stats) = (uint16)((*disp_stats) + 1);
                if (((sint16)disp_stats[1]) < (stat_row == 1 ? player_profiles[0].statistics[1].hit_count : stat_row == 0 ? player_profiles[0].statistics[1].item_transfers : player_profiles[0].statistics[1].knockdowns))
                    disp_stats[1] = (uint16)(disp_stats[1] + 1);
            }
        }
        for (column = 0; column < 2; ++column)
        {
            position[0] = (uint16)(panel->rectangle[0] + (column ? 170 : 120));
            snprintf(text, sizeof(text), "%02d", ((sint16)disp_stats[column]));
            font_draw_aligned(menu_font_ids[0], (const uint8 *)text, position, ot_entry, 0x1C058E, panel->mode);
        }
        position[1] = (uint16)(position[1] + 14);
    }
    return 1;
}

static uint32 draw_inventory(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    uint32 *link;
    uint32 label_id;
    uint32 stocked_item_count = 0;
    uint32 item;
    uint32 amount;
    uint32 x;
    uint32 y;
    const uint32 item_images[9] = {0x4E414843, 0x42554C43, 0x45504950, 0x444F4F57, 0x4B48434E, 0x52414243, 0x444F5250, 0x4E555453, 0x59525053};
    uint16 label_bounds[4] = {30, 69, 107, 130}, value_bounds[4] = {170, 69, 110, 130};
    MENU_SPRITE image, halo;
    MENU_FRAME frame = {0};
    char text[128];
    FUNCTION_MARKER(0x80074554, "RASHCDF.BIN");
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    link = menu_draw_state.primary_ot + ot_index;
    {
        uint32 palette_font = menu_font_ids[0];
        if (palette_font != UINT32_MAX)
            font_slots[palette_font].palette_index = (uint8)0;
    }
    entry->info_panel->color = 0xFF00FF;
    label_id = ((sint16)menu_vehicle_variant_label(((sint8)player_profiles[0].vehicle_type), ((sint8)player_profiles[0].vehicle_variant)));
    text_draw_aligned_id(menu_font_ids[0], 218, label_bounds, link, 0x286EB4, 0);
    text_draw_aligned_id(menu_font_ids[0], label_id, value_bounds, link, 0xB9A096, 0);
    label_id = ((sint16)menu_vehicle_type_label(((sint8)player_profiles[0].vehicle_type)));
    label_bounds[1] += 14;
    value_bounds[1] += 14;
    text_draw_aligned_id(menu_font_ids[0], 219, label_bounds, link, 0x286EB4, 0);
    text_draw_aligned_id(menu_font_ids[0], label_id, value_bounds, link, 0xB9A096, 0);
    label_bounds[1] += 14;
    value_bounds[1] += 14;
    text_draw_aligned_id(menu_font_ids[0], 220, label_bounds, link, 0x286EB4, 0);
    label_id = menu_difficulty_label(((sint8)game_options.difficulty), game_options.mode);
    text_draw_aligned_id(menu_font_ids[0], label_id, value_bounds, link, 0xB9A096, 0);
    label_id = menu_rider_label(((sint8)player_profiles[0].rider));
    label_bounds[1] += 14;
    value_bounds[1] += 14;
    text_draw_aligned_id(menu_font_ids[0], 221, label_bounds, link, 0x286EB4, 0);
    text_draw_aligned_id(menu_font_ids[0], label_id, value_bounds, link, 0xB9A096, 0);
    label_bounds[1] += 14;
    value_bounds[1] += 14;
    snprintf(text, sizeof(text), "%1d/9", game_options.event_round);
    text_draw_aligned_id(menu_font_ids[0], 222, label_bounds, link, 0x286EB4, 0);
    font_draw_aligned(menu_font_ids[0], (const uint8 *)text, value_bounds, link, 0xB9A096, 0);
    label_bounds[1] += 14;
    value_bounds[1] += 14;
    text_draw_aligned_id(menu_font_ids[0], 1584, label_bounds, link, 0x286EB4, 0);
    label_bounds[0] = 200;
    value_bounds[0] = 170;
    snprintf(text, sizeof(text), "%1d", player_profiles[0].capacity_bonus);
    text_draw_aligned_id(menu_font_ids[0], (player_profiles[0].capacity_bonus == 1 ? 1585 : 1586), label_bounds, link, 0xB9A096, 0);
    font_draw_aligned(menu_font_ids[0], (const uint8 *)text, value_bounds, link, 0xB9A096, 0);
    label_bounds[0] = 295;
    value_bounds[0] = 265;
    for (item = 6; item > 0; --item)
    {
        if (player_profiles[0].packed_amounts >> (4 * (item - 1)) & 15)
            ++stocked_item_count;
    }
    snprintf(text, sizeof(text), "%1d", stocked_item_count);
    text_draw_aligned_id(menu_font_ids[0], stocked_item_count == 1 ? 1587 : 1588, label_bounds, link, 0xB9A096, 0);
    font_draw_aligned(menu_font_ids[0], (const uint8 *)text, value_bounds, link, 0xB9A096, 0);
    label_bounds[0] = 0;
    label_bounds[2] = 512;
    label_bounds[1] += 14;
    value_bounds[1] += 20;
    text_draw_aligned_id(menu_font_ids[0], 223, label_bounds, link, 0x286EB4, 2);
    image.color = 0x01808080;
    halo.image_id = 0x4F4C4148;
    halo.color = 0x03808080;
    for (item = 0; item < 9; ++item)
    {
        x = 57 * item + 11;
        y = label_bounds[1] + 20;
        image.x = (uint16)x;
        image.y = (uint16)y;
        if (player_profiles[0].inventory_mask >> item & 1)
        {
            image.image_id = item_images[item];
            amount = item < 6 ? player_profiles[0].packed_amounts >> (4 * item) & 15 : 0;
            if (amount)
            {
                halo.x = (uint16)x;
                halo.y = (uint16)y;
                value_bounds[0] = (uint16)(x + 36);
                value_bounds[1] = (uint16)(y + 24);
                snprintf(text, sizeof(text), "%1d", amount);
                font_draw_aligned(menu_font_ids[0], (const uint8 *)text, value_bounds, link, 0xB9A096, 0);
                menu_draw_sprite(menu, &image, link);
                menu_draw_sprite(menu, &halo, link);
            }
            else
                menu_draw_sprite(menu, &image, link);
        }
        frame.outer.mode = (uint16)0;
        frame.outer.color = 0x1E1414;
        frame.outer.left = (uint16)(x - 4);
        frame.outer.top = (uint16)(y - 2);
        frame.outer.right = (uint16)(x + 50);
        frame.outer.bottom = (uint16)(y + 34);
        frame.inner.mode = (uint16)1;
        frame.inner.color = 0x1E1414;
        frame.inner.left = (uint16)x;
        frame.inner.top = (uint16)y;
        frame.inner.right = (uint16)(x + 46);
        frame.inner.bottom = (uint16)(y + 32);
        frame.flags = (uint16)1;
        menu_draw_frame(menu, &frame, link);
    }
    return 1;
}

static uint32 menu_statistics_draw_winnings(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 *link;
    uint32 row;
    uint32 next;
    uint16 *display;
    const uint16 *target;
    sint32 current, desired, step;
    uint16 position[4];
    char text[128];
    FUNCTION_MARKER(0x800733BC, "RASHCDF.BIN");
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    link = menu_draw_state.primary_ot + ot_index;
    {
        uint32 palette_font = menu_font_ids[0];
        if (palette_font != UINT32_MAX)
            font_slots[palette_font].palette_index = (uint8)0;
    }
    position[0] = (uint16)(rect->rectangle[0] + 5);
    position[1] = rect->rectangle[1];
    position[2] = 42;
    position[3] = rect->rectangle[3];
    for (row = 0; row < 3; ++row)
    {
        text_draw_aligned_id(menu_font_ids[0], 1531 + row, position, link, rect->color, rect->mode);
        if (row != 2)
            position[1] = (uint16)(position[1] + 14);
    }
    position[0] = (uint16)(rect->rectangle[0] + 160);
    position[1] = rect->rectangle[1];
    for (row = 0; row < 3; ++row)
    {
        if (row == 1 && ((sint16)menu_statistics.winnings_display[0]) != ((sint16)menu_statistics.winnings_target[0]))
            continue;
        if (row == 2 && (menu_statistics.winnings_display[0] != menu_statistics.winnings_target[0] || menu_statistics.winnings_display[1] != menu_statistics.winnings_target[1]))
            return 1;
        if (row)
        {
            position[0] = (uint16)(rect->rectangle[0] + 160);
            position[1] = (uint16)(position[1] + 14);
        }
        display = menu_statistics.winnings_display + row;
        target = menu_statistics.winnings_target + row;
        current = ((sint16)(*display));
        desired = ((sint16)(*target));
        step = 0;
        if (row < 2)
        {
            if (current < desired - 90)
                step = 90;
            else if (current < desired - 15)
                step = 15;
            else if (current < desired)
                step = 1;
            else if (desired + 90 < current)
                step = -90;
            else if (desired < current)
                step = -1;
        }
        else
        {
            if (current < desired - 15)
                step = 15;
            else if (current < desired - 450)
                step = 450;
            else if (current < desired - 90)
                step = 90;
            else if (current < desired)
                step = 1;
            else if (desired + 450 < current)
                step = -450;
            else if (desired + 90 < current)
                step = -90;
            else if (desired < current)
                step = -1;
        }
        if (step)
        {
            menu_statistics.winnings_ticks = (uint16)(menu_statistics.winnings_ticks + 1);
            if (((sint16)menu_statistics.winnings_ticks) > 0)
            {
                next = (*display) + (uint32)step;
                (*display) = (uint16)next;
                menu_statistics.winnings_ticks = (uint16)0;
                frontend_audio_play_effect((sint16)next == desired ? 14 : 13);
            }
        }
        snprintf(text, sizeof(text), "%d", ((sint16)(*display)));
        font_draw_aligned(menu_font_ids[0], (const uint8 *)text, position, link, 0x1C058E, 1);
    }
    if (menu_statistics.winnings_display[0] != menu_statistics.winnings_target[0] || menu_statistics.winnings_display[1] != menu_statistics.winnings_target[1] || ((sint16)menu_statistics.winnings_display[2]) != ((sint16)menu_statistics.winnings_target[2]) || !((sint16)menu_statistics.reward_text[0]))
        return 1;
    position[0] = (uint16)(rect->rectangle[0] + 5);
    position[1] = (uint16)(position[1] + 28);
    text_draw_aligned_id(menu_font_ids[0], 1534, position, link, rect->color, rect->mode);
    position[0] = (uint16)(rect->rectangle[0] + 114);
    text_draw_aligned_id(menu_font_ids[0], ((sint16)menu_statistics.reward_text[0]), position, link, 0x1C058E, rect->mode);
    if (menu_statistics.reward_text[1])
    {
        position[0] = (uint16)(rect->rectangle[0] + 5);
        position[1] = (uint16)(position[1] - 14);
        text_draw_aligned_id(menu_font_ids[0], 1534, position, link, rect->color, rect->mode);
        position[0] = (uint16)(rect->rectangle[0] + 114);
        text_draw_aligned_id(menu_font_ids[0], ((sint16)menu_statistics.reward_text[1]), position, link, 0x1C058E, rect->mode);
    }
    return 1;
}

uint32 info_panel_draw(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    MENU_INFO_TEXT *desc;
    uint32 font;
    uint32 id;
    uint32 color;
    uint32 mode;
    uint32 selector;
    FUNCTION_MARKER(0x8006FAC8, "RASHCDF.BIN");
    if (entry->flags & 32 && !(menu->flags & 2))
        return 1;
    if (menu_font_ids[2] == UINT32_MAX || !((sint8)font_slots[menu_font_ids[2]].loaded))
        return 1;
    if (menu_font_ids[1] == UINT32_MAX || !((sint8)font_slots[menu_font_ids[1]].loaded))
        return 1;
    selector = entry->info_panel->selector;
#if USE_NET
    if (selector == 14)
    {
        const char *help = menu_multiplayer_help(menu);
        if (help)
        {
            uint8 text[96];
            snprintf((char *)text, sizeof(text), "%s", help);
            font = menu_font_ids[0];
            if (font != UINT32_MAX)
            {
                font_slots[font].palette_index = 0;
                text_draw_wrapped(font, text, rect->rectangle, 1, menu_draw_state.primary_ot + menu_draw_state.layer + 1, 0xA08C8C);
            }
            return 1;
        }
    }
#endif
    if (entry->flags & 8192)
    {
        switch (selector)
        {
            case 1:
                draw_difficulty(menu, entry);
                return 1;
            case 2:
                draw_difficulty_wide(menu, entry);
                return 1;
            case 3:
                draw_event_round(menu, entry);
                return 1;
            case 4:
                draw_course(menu, entry);
                return 1;
            case 10:
                menu_draw_controls_legend(menu, entry);
                return 1;
            case 15:
                draw_active_player(menu, entry);
                return 1;
            case 16:
                draw_player_count(menu, entry);
                return 1;
            case 17:
                draw_track_setting(menu, entry);
                return 1;
            case 18:
                draw_time_limit(menu, entry);
                return 1;
            case 19:
                draw_round_count(menu, entry);
                return 1;
            case 20:
                draw_vehicle_type(menu, entry);
                return 1;
            case 21:
                draw_vehicle_variant(menu, entry);
                return 1;
            case 27:
                menu_statistics_draw_winnings(menu, entry);
                return 1;
            case 28:
                menu_statistics_draw_interactions(menu, entry);
                return 1;
            case 29:
                menu_statistics_draw_career(menu, entry);
                return 1;
            case 30:
                draw_inventory(menu, entry);
                return 1;
            case 40:
                draw_music_tracks(menu, entry);
                return 1;
            case 55:
                menu_draw_keyboard(menu, entry);
                return 1;
            case 56:
                draw_selector_label(menu, entry);
                return 1;
            case 5:
            case 6:
            case 7:
                draw_rider(menu, entry, selector);
                return 1;
            case 8:
            case 9:
                draw_team_setting(menu, entry, selector);
                return 1;
            case 31:
                reset_panel_font_pal(menu, entry);
                return 1;
            case 47:
                draw_scrolling_credits(menu, rect);
                return 1;
            case 54:
                draw_leaderboard();
                return 1;
            case 26:
                break;
            default:
                return 1;
        }
        if (!((sint16)menu_result_message.text_id))
            return 1;
        font = menu_font_ids[0];
        if (font != UINT32_MAX)
            font_slots[font].palette_index = (uint8)0;
        font = menu_font_ids[0];
        color = rect->color;
        id = ((sint16)menu_result_message.text_id);
        mode = rect->mode;
    }
    else
    {
        desc = menu_info_text_for_selector(selector);
        if (!desc)
            return 1;
        font = menu_font_ids[0];
        if (font != UINT32_MAX)
            font_slots[font].palette_index = (uint8)0;
        font = menu_font_ids[0];
        id = ((sint16)desc->label_id);
        color = desc->color;
        mode = ((sint8)desc->mode);
    }
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    text_draw_aligned_id(font, id, rect->rectangle, (menu_draw_state.primary_ot + ot_index), color, mode);
    return 1;
}

static uint32 menu_draw_controls_legend(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_INFO_PANEL *rect = entry->info_panel;
    uint32 *link;
    uint32 label;
    uint16 labels[4];
    MENU_SPRITE image;
    FUNCTION_MARKER(0x8007593C, "RASHCDF.BIN");
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    link = menu_draw_state.primary_ot + ot_index;
    {
        uint32 palette_font = menu_font_ids[2];
        if (palette_font != UINT32_MAX)
            font_slots[palette_font].palette_index = (uint8)0;
    }
    labels[0] = (uint16)(rect->rectangle[0] + 16);
    labels[1] = rect->rectangle[1];
    labels[2] = rect->rectangle[2];
    labels[3] = rect->rectangle[3];
    text_draw_aligned_id(menu_font_ids[0], 211, rect->rectangle, link, 0xB9A096, 2);
    image.image_id = 300;
    image.color = 0x808080;
    labels[1] = (uint16)(labels[1] + 14);
    image.x = rect->rectangle[0];
    image.y = labels[1];
    for (label = MENU_CONTROL_LEGEND_FIRST_LABEL; label < MENU_CONTROL_LEGEND_FIRST_LABEL + MENU_CONTROL_LEGEND_IMAGE_COUNT; ++label)
    {
        image.image_id = control_legend_images[label - MENU_CONTROL_LEGEND_FIRST_LABEL];
        ot_index = (sint8)menu_draw_state.layer + 5;
        XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

        menu_draw_sprite(menu, &image, menu_draw_state.primary_ot + ot_index);
        text_draw_aligned_id(menu_font_ids[2], label, labels, link, rect->color, rect->mode);
        labels[1] = (uint16)(labels[1] + 12);
        image.y = (uint16)(image.y + 12);
    }
    return 1;
}

static uint32 draw_pad_sprite(MENU_HEADER *menu, MENU_ENTRY *entry, const MENU_RESOURCE_SPRITE *data);

uint32 menu_draw_choice_label(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;

    FUNCTION_MARKER(0x8006F764, "RASHCDF.BIN");
    MENU_CHOICE_LABEL *label = entry->choice_label;
    MENU_SPRITE *highlight = entry->highlight;
    uint32 color;
    uint32 image;
    uint32 font;
    uint32 *link;
    FONT_SLOT *record;
#if USE_NET
    const char *caption = menu_multiplayer_label(menu, entry);
    if (caption && !*caption)
        return 1;
#endif
    int eligible = 1;
    if (entry->flags & 32 && !(menu->flags & 2))
        return 1;
    if ((menu->entries + ((sint32)((uint32)((sint32)((sint16)menu->selected))))) == entry)
    {
        image = highlight->image_id ? 0x484E5442 : 0;
        color = label->selected_color;
    }
    else
    {
        if ((uint32)entry->kind != 12 && (uint32)entry->kind != 13 && (uint32)entry->kind != 17)
            eligible = 0;
        if (eligible)
        {
            if (entry->navigation_flags & 0x40000000 && (uint32)pad_ports[0].type >> 4 != 8)
                eligible = 0;
            if (eligible && entry->navigation_flags & 0x02000000 && pad_actuators[((uint32)(sint8)menu_navigation_state.player)].phase != 1)
                eligible = 0;
            if (eligible && entry->navigation_flags & 0x10000000 && !game_options.option_latch)
                eligible = 0;
            if (eligible && entry->navigation_flags & 0x08000000 && game_options.mode != 4)
                eligible = 0;
            if (eligible && entry->navigation_flags & 0x04000000 && game_options.mode == 4)
                eligible = 0;
        }
        image = highlight->image_id ? 0x4E4E5442 : 0;
        color = (eligible ? label->normal_color : label->disabled_color);
    }
    highlight->image_id = image;
    font = menu_font_ids[0];
    record = font != UINT32_MAX ? &font_slots[font] : NULL;
    if (font != UINT32_MAX && record->loaded)
    {
        ot_index = (sint8)menu_draw_state.layer + 2;
        XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

        link = menu_draw_state.primary_ot + ot_index;
        record->palette_index = (uint8)0;
#if USE_NET
        if (caption)
            font_draw_text(font, (const uint8 *)caption, label->x, label->y, link, color);
        else
#endif
            text_draw_id(menu_font_ids[0], label->label_id, ((sint16)label->x), ((sint16)label->y), link, color);
    }
    ot_index = (sint8)menu_draw_state.layer + 4;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    return menu_draw_sprite(menu, highlight, (menu_draw_state.primary_ot + ot_index));
}

uint32 menu_draw_choice_arrows(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    uint32 label_status;
    sint32 ot_idx;
    uint32 *ot;
    sint32 entry_idx;
    uint32 *ot_entry;
    MENU_ENTRY *prev_entry;
    uint32 left_status;
    uint32 right_status;
    FUNCTION_MARKER(0x8006EF30, "RASHCDF.BIN");
    if (entry->flags & 0x20 && !(menu->flags & 2))
        return 1;
    label_status = menu_draw_choice_label(menu, entry);
    if (!label_status)
        return label_status;
    ot_idx = (sint8)menu_draw_state.layer;
    ot = menu_draw_state.primary_ot;
    entry_idx = ((sint16)menu->selected);
    ot_idx += 3;
    XASSERT(ot && ot_idx >= 0 && ot_idx < 72);

    ot_entry = ot + ot_idx;
    if ((menu->entries + entry_idx) != entry)
        return label_status;
    if (((sint32)((uint32)(sint8)resource_selection_state.available_count)) < 2)
        return label_status;
    if ((uint32)menu_navigation_state.actions == 0x40)
    {
        left_status = menu_draw_animated_sprite(&entry->choice_arrows->sprites[0], ot_entry, 1);
        return left_status & menu_draw_animated_sprite(&entry->choice_arrows->sprites[1], ot_entry, 0);
    }
    if ((uint32)menu_navigation_state.actions == 0x80)
    {
        left_status = menu_draw_animated_sprite(&entry->choice_arrows->sprites[0], ot_entry, 0);
        if (!left_status)
            return left_status;
        return menu_draw_animated_sprite(&entry->choice_arrows->sprites[1], ot_entry, 1);
    }
    prev_entry = menu_selection_state.previous_entry;
    if (prev_entry != entry)
    {
        left_status = menu_draw_animated_sprite(&entry->choice_arrows->sprites[0], ot_entry, 3);
        right_status = menu_draw_animated_sprite(&entry->choice_arrows->sprites[1], ot_entry, 3);
    }
    else
    {
        left_status = menu_draw_animated_sprite(&prev_entry->choice_arrows->sprites[0], ot_entry, 0);
        right_status = menu_draw_animated_sprite(&prev_entry->choice_arrows->sprites[1], ot_entry, 0);
    }
    return left_status & right_status;
}

uint32 menu_draw_rider_stats(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    const MENU_STAT_PANEL *panel = entry->stat_panel;
    RENDER_CONTEXT *context;
    uint8 *tiles;
    uint8 *lines;
    TILE *tile;
    LINE_F5 *line;
    uint32 *ordering_tag;
    uint32 row;
    FONT_SLOT *font_record;
    const MENU_STAT_RANGE *parameters;
    uint32 *state;
    uint32 *ot;
    uint32 *font_ot;
    uint32 slot;
    uint32 y;
    uint32 x;
    uint32 upper_y;
    sint32 current;
    sint32 desired;
    uint32 lower;
    uint32 upper;
    sint32 numerator;
    uint32 width;
    sint32 character, divisor;
    FUNCTION_MARKER(0x8006F0B8, "RASHCDF.BIN");
    slot = menu_choice_label_kind(menu->entries + ((sint32)((uint32)((sint16)menu->selected))));
    if (slot == 4)
        character = ((sint8)player_profiles[0].rider);
    else if (slot == 5)
        character = ((sint8)player_profiles[1].rider);
    else
        return 1;
    font_record = menu_font_ids[0] != UINT32_MAX ? &font_slots[menu_font_ids[0]] : NULL;
    if (menu_font_ids[0] == UINT32_MAX || !((sint8)font_record->loaded))
        return 1;
    font_record->palette_index = (uint8)0;
    y = panel->y;
    sint32 ot_index = (sint8)menu_draw_state.layer;
    XASSERT(menu_draw_state.primary_ot && ot_index + 1 >= 0 && ot_index + 5 < 72);

    ot = menu_draw_state.primary_ot + (ot_index + 5);
    font_ot = menu_draw_state.primary_ot + (ot_index + 1);
    context = cur_render_context;
    tiles = context->packet_cursor;
    if ((sint64)(tiles - context->packet_storage) + 96 >= packet_queue.limit_offset)
    {
        tiles = packet_queue_reserve(tiles, 96);
        cur_render_context->packet_cursor = tiles;
    }
    context = cur_render_context;
    tiles = context->packet_cursor;
    XASSERT(context->packet_storage && 96 <= context->packet_bytes && (uintptr)tiles >= (uintptr)context->packet_storage && (uintptr)tiles - (uintptr)context->packet_storage <= context->packet_bytes - (96));

    context->packet_cursor = tiles + 96;
    if ((sint64)(tiles - context->packet_storage) + 192 >= packet_queue.limit_offset)
    {
        lines = packet_queue_reserve(tiles + 96, 96);
        cur_render_context->packet_cursor = lines;
    }
    context = cur_render_context;
    lines = context->packet_cursor;
    XASSERT(context->packet_storage && 96 <= context->packet_bytes && (uintptr)lines >= (uintptr)context->packet_storage && (uintptr)lines - (uintptr)context->packet_storage <= context->packet_bytes - (96));

    context->packet_cursor = lines + 96;
    XASSERT(context->packet_storage && sizeof(TILE) <= context->packet_bytes && (uintptr)tiles >= (uintptr)context->packet_storage && (uintptr)tiles - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(TILE)));

    tile = (TILE *)tiles;
    XASSERT(context->packet_storage && sizeof(LINE_F5) <= context->packet_bytes && (uintptr)lines >= (uintptr)context->packet_storage && (uintptr)lines - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(LINE_F5)));

    line = (LINE_F5 *)lines;
    ordering_tag = ot;
    for (row = 0; row < 3; ++row)
    {
        parameters = menu_stat_ranges + row;
        state = menu_stat_panel_state.displayed + row;
        text_draw_id(menu_font_ids[0], ((sint16)parameters->label_id), ((sint16)panel->label_x), ((sint16)y), font_ot, panel->label_color);
        setLineF5(line);
        line->tag = *ordering_tag | 0x07000000;
        line->rgbc.rgbc = 0x4C010101;
        x = ((sint16)panel->bar_x);
        upper_y = ((uint32)((sint16)y) + 8) << 16;
        line->p[0].xy = x | y << 16;
        line->p[1].xy = ((sint16)panel->bar_x) + 120 | y << 16;
        line->p[2].xy = ((sint16)panel->bar_x) + 120 | upper_y;
        line->p[3].xy = ((sint16)panel->bar_x) | upper_y;
        line->p[4].xy = ((sint16)panel->bar_x) | y << 16;
        *ordering_tag = gpu_packet_link((uintptr)lines);
        lines += sizeof(*line);
        ++line;
        current = (*state);
        desired = rider_stat_targets[character][row];
        if (current < desired)
        {
            lower = parameters->minimum;
            if (current < (sint32)lower)
                *state = lower;
            *state += 1;
        }
        else if (desired < current)
        {
            upper = parameters->maximum;
            if ((sint32)upper < current)
                *state = upper;
            *state -= 1;
        }
        upper = parameters->maximum;
        numerator = ((uint16)(*state) - (uint16)parameters->minimum & 0xFFFF) * 120;
        divisor = upper - parameters->minimum;
        /* MIPS DIV returns minus one for a nonnegative dividend and zero divisor */
        width = divisor ? (uint32)(numerator / divisor) : 0xFFFFFFFF;
        setTile(tile);
        tile[0].tag = *ordering_tag | 0x03000000;
        tile[0].rgbc.rgbc = panel->filled_color | 0x62000000;
        tile[0].p[0].x = panel->bar_x;
        tile[0].p[0].y = ((uint16)y);
        tile[0].w = ((uint16)width);
        tile[0].h = 8;
        *ordering_tag = gpu_packet_link((uintptr)tiles);
        setTile(tile + 1);
        tile[1].tag = gpu_packet_link((uintptr)tiles) | 0x03000000;
        tile[1].rgbc.rgbc = panel->empty_color | 0x62000000;
        tile[1].p[0].y = ((uint16)y);
        tile[1].w = ((uint16)(120 - width));
        tile[1].h = 8;
        tile[1].p[0].x = ((uint16)(panel->bar_x + width));
        *ordering_tag = gpu_packet_link((uintptr)(tiles + sizeof(*tile)));
        y = y + panel->row_step & 0xFFFF;
        tiles += 2 * sizeof(*tile);
        tile += 2;
    }
    return 1;
}

uint32 menu_draw_sprite_label(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_SPRITE *image = entry->sprite;

    FUNCTION_MARKER(0x8006E7A4, "RASHCDF.BIN");
    uint32 font;
    uint32 color;
    uint32 id;
    uint32 mode;
    if (entry->flags & 32 && !(menu->flags & 2))
        return 1;
#if USE_NET
    const char *caption = menu_multiplayer_label(menu, entry);
    if (caption && !*caption)
        return 1;
#endif
    font = menu_font_ids[2];
    if (font != UINT32_MAX && font_slots[font].loaded)
    {
        color = entry->rect_label->color;
        id = entry->rect_label->label_id;
        mode = entry->rect_label->mode;
        ot_index = (sint8)menu_draw_state.layer + 1;
        XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

#if USE_NET
        if (caption)
            font_draw_aligned(font, (const uint8 *)caption, entry->rect_label->rectangle, menu_draw_state.primary_ot + ot_index, color, mode);
        else
#endif
            text_draw_aligned_id(font, id, entry->rect_label->rectangle, (menu_draw_state.primary_ot + ot_index), color, mode);
    }
    ot_index = (sint8)menu_draw_state.layer + 5;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    return menu_draw_sprite(menu, image, (menu_draw_state.primary_ot + ot_index));
}

uint32 menu_draw_sprite(MENU_HEADER *menu, const MENU_SPRITE *image, uint32 *link)
{
    sint32 ot_index;
    FUNCTION_MARKER(0x800700F0, "RASHCDF.BIN");

    uint32 id = image->image_id;
    uint32 index;
    uint32 flags;
    uint32 image_ready = 1;
    uint8 *packet;
    RENDER_CONTEXT *context;
    uint32 width;
    RESOURCE_IMAGE *descriptor;
    uint32 *cache = NULL;
    int wide;
    for (index = 0; index < 300; ++index)
    {
        if (resource_image_tags[index] == id)
            break;
    }
    if (index == 300)
        return 1;
    descriptor = resource_images + index;
    width = ((uint16)descriptor->rectangle.w);
    wide = width >= 257 && width < 32768;
    flags = descriptor->flags;
    if (flags & 0x00100000)
    {
        if (resource_image_cache.primary_tag != id)
        {
            if (!(flags & 0x10000000))
                image_ready = 0;
            else
                cache = &resource_image_cache.primary_tag;
        }
    }
    else if (flags & 0x00200000)
    {
        ot_index = (sint8)menu->enter_layer + 7;
        XASSERT(menu_draw_state.secondary_ot && ot_index >= 0 && ot_index < 72);

        link = menu_draw_state.secondary_ot + ot_index;
        if (resource_image_cache.background_tag != id)
            image_ready = resource_image_prepare_background(descriptor, id);
    }
    else if (flags & 0x00400000)
    {
        if (menu_video_state.flags & 1)
        {
            ot_index = (sint8)menu->enter_layer + 5;
            XASSERT(menu_draw_state.secondary_ot && ot_index >= 0 && ot_index < 72);

            link = menu_draw_state.secondary_ot + ot_index;
        }
        if (resource_image_cache.movie_layer_tag != id)
            cache = &resource_image_cache.movie_layer_tag;
    }
    else if (flags & 0x00800000)
    {
        ot_index = (sint8)menu->enter_layer + 6;
        XASSERT(menu_draw_state.secondary_ot && ot_index >= 0 && ot_index < 72);

        link = menu_draw_state.secondary_ot + ot_index;
        if (resource_image_cache.foreground_layer_tag != id)
            cache = &resource_image_cache.foreground_layer_tag;
    }
    else if (flags & 0x10000000)
        image_ready = resource_image_prepare(descriptor, id);
    else
        image_ready = 0;
    if (cache)
    {
        descriptor->flags = flags & 0xdfffffff;
        image_ready = resource_image_prepare(descriptor, image->image_id);
        if (!image_ready)
            return 0;
        *cache = image->image_id;
    }
    if (!image_ready)
        return 0;
    context = cur_render_context;
    packet = context->packet_cursor;
    if ((sint64)(packet - context->packet_storage) + 48 >= packet_queue.limit_offset)
    {
        uint8 *replacement = packet_queue_reserve(packet, 48);
        cur_render_context->packet_cursor = replacement;
    }
    context = cur_render_context;
    packet = context->packet_cursor;
    XASSERT(context->packet_storage && 48 <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (48));

    context->packet_cursor = packet + 48; /* Reserve 48 even for one 24-byte packet. */
    XASSERT(context->packet_storage && 24 <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (24));

    uint32 *commands = (uint32 *)packet;
    /* The leading E1 command occupies the sprite view's unused tag */
    SPRT *sprt = (SPRT *)(commands + 1);
    uint32 *ordering_tag = link;
    commands[0] = *ordering_tag | 0x05000000;
    commands[1] = descriptor->page & 0x9ff | 0xe1000200;
    sprt->p[0].attr = descriptor->clut;
    sprt->rgbc.rgbc = image->color | 0x64000000;
    sprt->p[0].xy.x = image->x;
    sprt->p[0].xy.y = image->y;
    sprt->p[0].uv.u = ((uint8)descriptor->u);
    sprt->p[0].uv.v = ((uint8)descriptor->v);
    sprt->w = (sint16)(wide ? 256 : (uint32)(uint16)descriptor->rectangle.w);
    sprt->h = descriptor->rectangle.h;
    *ordering_tag = gpu_packet_link((uintptr)packet);
    if (wide)
    {
        uint32 format, y;
        packet += 24;
        XASSERT(context->packet_storage && 24 <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (24));

        commands = (uint32 *)packet;
        sprt = (SPRT *)(commands + 1);
        commands[0] = *ordering_tag | 0x05000000;
        sprt->p[0].attr = descriptor->clut;
        sprt->rgbc.rgbc = image->color | 0x64000000;
        sprt->p[0].xy.x = (sint16)(image->x + 256);
        sprt->p[0].xy.y = image->y;
        sprt->p[0].uv.u = ((uint8)descriptor->u);
        sprt->p[0].uv.v = ((uint8)descriptor->v);
        sprt->w = (sint16)(descriptor->rectangle.w - 256);
        sprt->h = descriptor->rectangle.h;
        format = descriptor->flags & 3;
        if (format == 3)
            format = (uint32)descriptor->page >> 7 & 3;
        XASSERT(format < 3);

        if (format != 3)
        {
            y = ((uint16)descriptor->rectangle.y);
            commands[1] = 0xe1000200 | format << 7 | (y & 256) >> 4 | ((uint32)(uint16)descriptor->rectangle.x + (64 << format) & 1023) >> 6 | (y & 512) * 4;
        }
        *ordering_tag = gpu_packet_link((uintptr)packet);
    }
    return image_ready;
}

uint32 menu_draw_sprite_entry(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    MENU_SPRITE *image = entry->sprite;

    FUNCTION_MARKER(0x8006E894, "RASHCDF.BIN");
    if (entry->flags & 32 && !(menu->flags & 2))
        return 1;
    ot_index = (sint8)menu_draw_state.layer + 7;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    return menu_draw_sprite(menu, image, (menu_draw_state.primary_ot + ot_index));
}

static MENU_ENTRY *selected_entry(MENU_HEADER *menu)
{
    return menu->entries + (sint16)menu->selected;
}

static void set_sprite_pos(const MENU_RESOURCE_SPRITE *sprite_layout, MENU_SPRITE *image)
{
    image->x = sprite_layout->x;
    image->color = 0x808080;
    image->y = sprite_layout->y;
}

uint32 menu_draw_resource_sprite(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    FUNCTION_MARKER(0x8006E8FC, "RASHCDF.BIN");
    MENU_RESOURCE_SPRITE *sprite_layout = entry->resource_sprite;
    const RESOURCE_RECORD *record;
    MENU_SPRITE *source_sprite = NULL;
    uint32 id = 0;
    uint32 kind;
    uint32 *link;
    MENU_SPRITE local_sprite;
    if (entry->flags & 32 && !(menu->flags & 2))
        return 1;
    switch ((uint32)((uint16)sprite_layout->selector))
    {
        case 48:
        {
            MENU_ENTRY *choice = selected_entry(menu);
            RESOURCE_ROOT *saved_root = resource_selection_state.current_root;
            const RESOURCE_OPTION *saved_option = resource_selection_state.current_option;
            uint32 saved_available_count = resource_selection_state.available_count;
            resource_select_entry(choice);
            record = resource_record_find_subtype(sprite_layout->selector);
            source_sprite = record ? record->sprite : 0;
            if (source_sprite)
            {
                source_sprite->x = sprite_layout->x;
                source_sprite->y = sprite_layout->y;
            }
            resource_selection_state.current_root = saved_root;
            resource_selection_state.current_option = saved_option;
            resource_selection_state.available_count = ((uint8)saved_available_count);
            if (!source_sprite)
                return 1;
            break;
        }

        case 49:
            if (sprite_layout->flags & 0x1000 && !(selected_entry(menu)->flags & 0x100))
                return 1;
            set_sprite_pos(sprite_layout, &local_sprite);
            if (menu_choice_label_kind(selected_entry(menu)) == 2)
                id = 0x474C5954;
            else
            {
                switch ((game_options.mode))
                {
                    case 1:

                    case 17:
                        id = 0x474C4F35;
                        break;

                    case 4:
                        id = 0x474C5454;
                        break;

                    case 8:

                    case 24:
                        id = 0x474C4353;
                        break;

                    case 16:
                        id = 0x474C4848;
                        break;

                    case 32:
                        switch ((uint32)game_options.difficulty)
                        {
                            case 1:
                                id = 0x504C5447;
                                break;

                            case 3:
                                id = 0x504C5444;
                                break;

                            case 5:
                                id = 0x504C424A;
                                break;

                            default:
                                id = 0x474C424A;
                                break;
                        }

                        break;

                    default:
                        return 1;
                }
            }
            break;

        case 50:
            return draw_pad_sprite(menu, entry, sprite_layout);

        case 51:
            kind = menu_choice_label_kind(selected_entry(menu));
            id = (kind == 3) ? 0x474C4E43 : 0x474C5252;
            set_sprite_pos(sprite_layout, &local_sprite);
            break;

        case 52:

        case 53:
            id = (((uint32)((uint16)sprite_layout->selector)) == 52 ? menu_result_message.detail_image : menu_result_message.outcome_image);
            if (id == 300)
                return 1;
            set_sprite_pos(sprite_layout, &local_sprite);
            break;

        default:
            return 1;
    }

    ot_index = (sint8)menu_draw_state.layer + 6;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    link = menu_draw_state.primary_ot + ot_index;
    if (source_sprite)
        return menu_draw_sprite(menu, source_sprite, link);
    local_sprite.image_id = id;
    return menu_draw_sprite(menu, &local_sprite, link);
}

static uint32 draw_rectangle(const MENU_RECTANGLE *rectangle, uint32 *link)
{
    RENDER_CONTEXT *context;
    uint8 *packet;
    uint8 *replacement;
    uint32 mode;
    FUNCTION_MARKER(0x8006EE20, "RASHCDF.BIN");
    mode = 2 * (rectangle->mode & 1);
    context = cur_render_context;
    packet = context->packet_cursor;
    if ((sint64)(packet - context->packet_storage) + 24 >= packet_queue.limit_offset)
    {
        replacement = packet_queue_reserve(packet, 24);
        cur_render_context->packet_cursor = replacement;
    }
    context = cur_render_context;
    packet = context->packet_cursor;
    XASSERT(context->packet_storage && 24 <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (24));

    context->packet_cursor = packet + 24;
    XASSERT(context->packet_storage && sizeof(POLY_F4) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(POLY_F4)));

    POLY_F4 *poly = (POLY_F4 *)packet;
    uint32 *ordering_tag = link;
    poly->tag = *ordering_tag | 0x05000000;
    poly->rgbc.rgbc = (mode | 0x28) << 24 | rectangle->color;
    poly->p[0].xy = ((sint16)rectangle->left) | (uint32)((sint16)rectangle->top) << 16;
    poly->p[1].xy = ((sint16)rectangle->right) | (uint32)((sint16)rectangle->top) << 16;
    poly->p[2].xy = ((sint16)rectangle->left) | (uint32)((sint16)rectangle->bottom) << 16;
    poly->p[3].xy = ((sint16)rectangle->right) | (uint32)((sint16)rectangle->bottom) << 16;
    *ordering_tag = gpu_packet_link((uintptr)poly);
    return 1;
}

uint32 menu_draw_frame(MENU_HEADER *menu, const MENU_FRAME *frame, uint32 *link)
{
    MENU_RECTANGLE rectangle = {0};
    FUNCTION_MARKER(0x8006ECDC, "RASHCDF.BIN");
    rectangle.mode = frame->outer.mode;
    rectangle.color = frame->outer.color;
    rectangle.left = frame->outer.left;
    rectangle.right = frame->outer.right;
    rectangle.top = frame->outer.top;
    rectangle.bottom = frame->inner.top;
    draw_rectangle(&rectangle, link);
    rectangle.top = frame->inner.bottom;
    rectangle.bottom = frame->outer.bottom;
    draw_rectangle(&rectangle, link);
    rectangle.top = frame->inner.top;
    rectangle.bottom = frame->inner.bottom;
    rectangle.left = frame->outer.left;
    rectangle.right = frame->inner.left;
    draw_rectangle(&rectangle, link);
    rectangle.left = frame->inner.right;
    rectangle.right = frame->outer.right;
    draw_rectangle(&rectangle, link);
    if (!(frame->flags & 1))
        draw_rectangle(&frame->inner, link);
    return 1;
}

uint32 menu_draw_keyboard(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    uint32 *link;
    uint32 *packet_link;
    RENDER_CONTEXT *context;
    uint8 *packet;
    uint8 *replacement;
    uint32 x;
    uint32 y;
    uint32 width;
    uint32 column;
    uint32 row;
    uint32 color;
    uint32 item;
    uint16 position[4] = {160, 57, 24, 14}, key[4] = {148, 85, 24, 14};
    uint8 text[3] = {'A', 0, 0};
    FUNCTION_MARKER(0x80075098, "RASHCDF.BIN");

    {
        uint32 palette_font = menu_font_ids[0];
        if (palette_font != UINT32_MAX)
            font_slots[palette_font].palette_index = (uint8)0;
    }
    ot_index = (sint8)menu_draw_state.layer + 1;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    link = menu_draw_state.primary_ot + ot_index;
    x = (uint16)(148 + 24 * menu_keyboard_state.column);
    y = (uint16)(85 + 14 * menu_keyboard_state.row);
    context = cur_render_context;
    packet = context->packet_cursor;
    if ((sint64)(packet - context->packet_storage) + 48 >= packet_queue.limit_offset)
    {
        replacement = packet_queue_reserve(packet, 48);
        cur_render_context->packet_cursor = replacement;
    }
    context = cur_render_context;
    packet = context->packet_cursor;
    XASSERT(context->packet_storage && 48 <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (48));

    context->packet_cursor = packet + 48;
    ot_index = (sint8)menu_draw_state.layer + 5;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    packet_link = menu_draw_state.primary_ot + ot_index;
    XASSERT(context->packet_storage && sizeof(POLY_F4) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(POLY_F4)));

    POLY_F4 *poly = (POLY_F4 *)packet;
    uint32 *ordering_tag = packet_link;
    setPolyF4(poly);
    if (menu_keyboard_state.row == 4)
    {
        column = menu_keyboard_state.column;
        XASSERT(!(column >= 9));

        if (column < 2)
        {
            x = 148;
            width = 36;
        }
        else if (column == 2)
        {
            x = 184;
            width = 36;
        }
        else if (column < 5)
        {
            x = 220;
            width = 48;
        }
        else if (column < 7)
        {
            x = 268;
            width = 48;
        }
        else
        {
            x = 316;
            width = 48;
        }
        x = (uint16)(x + 1);
        y = (uint16)(y - 2);
        poly->p[0].x = (sint16)x;
        poly->p[0].y = (sint16)y;
        poly->p[1].x = (sint16)(x + width);
        poly->p[1].y = (sint16)y;
        poly->p[2].x = (sint16)x;
        poly->p[2].y = (sint16)(y + 14);
        poly->p[3].x = (sint16)(x + width);
        poly->p[3].y = (sint16)(y + 14);
    }
    else
    {
        x = (uint16)(x + 1);
        y = (uint16)(y - 2);
        poly->p[0].x = (sint16)x;
        poly->p[0].y = (sint16)y;
        poly->p[1].x = (sint16)(x + 25);
        poly->p[1].y = (sint16)y;
        poly->p[2].x = (sint16)x;
        poly->p[2].y = (sint16)(y + 14);
        poly->p[3].x = (sint16)(x + 24);
        poly->p[3].y = (sint16)(y + 14);
    }
    poly->rgbc.r = 128;
    poly->rgbc.g = 128;
    poly->rgbc.b = 255;
    poly->rgbc.code |= 2;
    poly->tag = poly->tag & 0xFF000000 | *ordering_tag & 0xFFFFFF;
    *ordering_tag = *ordering_tag & 0xFF000000 | gpu_packet_link((uintptr)poly);
    packet += 24;
    x = 161 + 24 * menu_keyboard_state.cursor;
    y = 54;
    XASSERT(context->packet_storage && sizeof(POLY_F4) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(POLY_F4)));

    poly = (POLY_F4 *)packet;
    setPolyF4(poly);
    poly->p[0].x = (sint16)x;
    poly->p[0].y = (sint16)y;
    poly->p[1].x = (sint16)(x + 24);
    poly->p[1].y = (sint16)y;
    poly->p[2].x = (sint16)x;
    poly->p[2].y = (sint16)(y + 14);
    poly->p[3].x = (sint16)(x + 24);
    poly->p[3].y = (sint16)(y + 14);
    poly->rgbc.r = 128;
    poly->rgbc.g = 128;
    poly->rgbc.b = 255;
    poly->rgbc.code |= 2;
    poly->tag = poly->tag & 0xFF000000 | *ordering_tag & 0xFFFFFF;
    *ordering_tag = *ordering_tag & 0xFF000000 | gpu_packet_link((uintptr)poly);
    for (column = 0; column < 8; ++column)
    {
        text[0] = menu_keyboard_state.text[column];
        font_draw_aligned(menu_font_ids[0], text, position, link, 0xB9A096, 2);
        position[0] = (uint16)(position[0] + 24);
    }
    for (row = 0; row < 4; ++row)
    {
        key[1] = (uint16)(85 + 14 * row);
        for (column = 0; column < 9; ++column)
        {
            key[0] = (uint16)(148 + 24 * column);
            text[0] = menu_keyboard_keys[9 * row + column];
            font_draw_aligned(menu_font_ids[0], text, key, link, (uint32)(column == menu_keyboard_state.column && row == menu_keyboard_state.row ? 0x40ACFF : 0x606060), 2);
        }
    }
    key[0] = 148;
    key[1] = 141;
    key[2] = 36;
    for (item = 0; item < 5; ++item)
    {
        if (item == 0)
            column = menu_keyboard_state.column < 2;
        else if (item == 1)
            column = menu_keyboard_state.column == 2;
        else
            column = menu_keyboard_state.column - (2 * item - 1) < 2;
        color = column && menu_keyboard_state.row == 4 ? (item == 4 ? 0xC4C4C4 : 0x40ACFF) : 0x606060;
        if (item < 2)
        {
            text[0] = menu_keyboard_keys[36 + item];
            font_draw_aligned(menu_font_ids[0], text, key, link, color, 2);
        }
        else
        {
            key[2] = 48;
            text_draw_aligned_id(menu_font_ids[0], 231 + item, key, link, color, 2);
        }
        key[0] = (uint16)(key[0] + key[2]);
    }
    return 1;
}

uint32 menu_draw_text_label(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    FUNCTION_MARKER(0x8006F9A4, "RASHCDF.BIN");
    FONT_SLOT *status = menu_font_ids[2] != UINT32_MAX ? &font_slots[menu_font_ids[2]] : NULL;
    if (menu_font_ids[2] != UINT32_MAX && ((sint8)status->loaded))
    {
        status->palette_index = (uint8)0;
        ot_index = (sint8)menu_draw_state.layer + 1;
        XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

        text_draw_id(menu_font_ids[2], entry->text_label->label_id, ((sint16)entry->text_label->x), ((sint16)entry->text_label->y), (menu_draw_state.primary_ot + ot_index), entry->text_label->color);
    }
    return 1;
}

uint32 menu_prepare_movie(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    FUNCTION_MARKER(0x8006E3BC, "RASHCDF.BIN");
    if (menu->flags & 2)
        return menu_preview_start(entry->movie);
    return menu_video_stop();
}

uint32 menu_draw_movie(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    FUNCTION_MARKER(0x8006E400, "RASHCDF.BIN");
    return menu_preview_tick(entry->movie);
}

uint32 menu_draw_frame_entry(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    FUNCTION_MARKER(0x8006ECA0, "RASHCDF.BIN");
    ot_index = (sint8)menu_draw_state.layer + 5;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    return menu_draw_frame(menu, entry->frame, (menu_draw_state.primary_ot + ot_index));
}

uint32 menu_draw_rect_label(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    FUNCTION_MARKER(0x8006FA38, "RASHCDF.BIN");
    FONT_SLOT *status = menu_font_ids[2] != UINT32_MAX ? &font_slots[menu_font_ids[2]] : NULL;
    if (menu_font_ids[2] != UINT32_MAX && ((sint8)status->loaded))
    {
        status->palette_index = (uint8)0;
        uint32 color = entry->rect_label->color;
        uint32 mode = entry->rect_label->mode;
        ot_index = (sint8)menu_draw_state.layer + 1;
        XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

        text_draw_aligned_id(menu_font_ids[2], entry->rect_label->label_id, entry->rect_label->rectangle, (menu_draw_state.primary_ot + ot_index), color, mode);
    }
    return 1;
}

uint32 menu_draw_slider_panel(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    sint32 ot_index;
    FUNCTION_MARKER(0x8006F4A0, "RASHCDF.BIN");
    const MENU_SLIDER_PANEL *panel = entry->slider_panel;
    uint32 arrow_draw_status = 1;
    uint32 filled_width = 0;
    if (panel->flags & 1)
        arrow_draw_status = menu_draw_choice_arrows(menu, entry);
    ot_index = (sint8)menu_draw_state.layer + 5;
    XASSERT(menu_draw_state.primary_ot && ot_index >= 0 && ot_index < 72);

    uint32 *link = menu_draw_state.primary_ot + ot_index;
    MENU_SLIDER *slider = menu_slider_find(panel);
    if (slider)
    {
        sint32 numerator = ((uint16)((uint16)slider->level - (uint16)slider->min)) * ((sint16)panel->width);
        sint32 divisor = slider->max - slider->min;
        if (!divisor)
            filled_width = numerator < 0 ? 1 : UINT32_MAX;
        else if (numerator == INT32_MIN && divisor == -1)
            filled_width = (uint32)INT32_MIN;
        else
            filled_width = numerator / divisor;
    }
    RENDER_CONTEXT *context = cur_render_context;
    uint8 *packet = context->packet_cursor;
    if ((sint64)(packet - context->packet_storage) + 32 >= packet_queue.limit_offset)
    {
        packet = packet_queue_reserve(packet, 32);
        cur_render_context->packet_cursor = packet;
    }
    context = cur_render_context;
    packet = context->packet_cursor;
    XASSERT(context->packet_storage && 32 <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (32));

    context->packet_cursor = packet + 32;
    XASSERT(context->packet_storage && sizeof(LINE_F5) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(LINE_F5)));

    LINE_F5 *line = (LINE_F5 *)packet;
    uint32 *ordering_tag = link;
    line->rgbc.rgbc = 0x4C010101;
    line->tag = *ordering_tag | 0x07000000;
    uint32 x = ((sint16)panel->x);
    uint32 y = ((sint16)panel->y);
    line->p[0].xy = x | y << 16;
    x = ((sint16)panel->x) + ((sint16)panel->width);
    y = ((sint16)panel->y);
    line->p[1].xy = x | y << 16;
    x = ((sint16)panel->x) + ((sint16)panel->width);
    y = ((sint16)panel->y) + ((sint16)panel->height);
    line->p[2].xy = x | y << 16;
    y = ((sint16)panel->y) + ((sint16)panel->height);
    x = ((sint16)panel->x);
    line->p[3].xy = x | y << 16;
    x = ((sint16)panel->x);
    y = ((sint16)panel->y);
    line->pad = 0x55555555;
    line->p[4].xy = x | y << 16;
    *ordering_tag = gpu_packet_link((uintptr)packet);
    context = cur_render_context;
    packet = context->packet_cursor;
    if ((sint64)(packet - context->packet_storage) + 32 >= packet_queue.limit_offset)
    {
        packet = packet_queue_reserve(packet, 32);
        cur_render_context->packet_cursor = packet;
    }
    context = cur_render_context;
    packet = context->packet_cursor;
    XASSERT(context->packet_storage && 32 <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (32));

    context->packet_cursor = packet + 32;
    XASSERT(context->packet_storage && sizeof(TILE) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(TILE)));

    TILE *tile = (TILE *)packet;
    tile[0].tag = *ordering_tag | 0x03000000;
    tile[0].rgbc.rgbc = panel->filled_color | 0x62000000;
    tile[0].p[0].x = panel->x;
    y = panel->y;
    tile[0].w = ((uint16)filled_width);
    tile[0].p[0].y = ((uint16)y);
    tile[0].h = panel->height;
    *ordering_tag = gpu_packet_link((uintptr)packet);
    tile[1].tag = gpu_packet_link((uintptr)packet) | 0x03000000;
    tile[1].rgbc.rgbc = panel->empty_color | 0x62000000;
    tile[1].p[0].x = ((uint16)(panel->x + filled_width));
    tile[1].p[0].y = panel->y;
    tile[1].w = ((uint16)(panel->width - filled_width));
    tile[1].h = panel->height;
    *ordering_tag = gpu_packet_link((uintptr)(packet + 16));
    return arrow_draw_status;
}

static uint32 draw_pad_sprite(MENU_HEADER *menu, MENU_ENTRY *entry, const MENU_RESOURCE_SPRITE *sprite_layout)
{
    sint32 ot_index;
    MENU_SPRITE image;
    sint32 selected;
    MENU_ENTRY *entries;
    uint32 *link;
    uint32 kind;
    uint32 mode;
    uint32 id = 0x31434142;
    FUNCTION_MARKER(0x80075BD0, "RASHCDF.BIN");
    image.x = sprite_layout->x;
    image.color = 0x808080;
    image.y = sprite_layout->y;
    selected = ((sint16)menu->selected);
    entries = menu->entries;
    ot_index = ((sint8)menu->enter_layer) + 7;
    XASSERT(menu_draw_state.secondary_ot && ot_index >= 0 && ot_index < 72);

    link = menu_draw_state.secondary_ot + ot_index;
    kind = menu_choice_label_kind(entries + selected);
    if (kind == 8 || kind == 0xffffffff)
    {
        mode = ((sint8)player_profiles[((uint32)((sint8)menu_navigation_state.player))].pad_mode);
        switch (mode)
        {
            case 1:
                id = 0x32304744;
                break;
            case 2:
                id = 0x33304744;
                break;
            case 3:
                id = 0x31304E41;
                break;
            case 4:
                id = 0x32304E41;
                break;
            default:
                id = 0x31304744;
                break;
        }
    }
    image.image_id = id;
    return menu_draw_sprite(menu, &image, link);
}

/* Original menu table calls use the two game arguments */

static uint32 menu_draw_entries(MENU_HEADER *menu);

MENU_DRAW_STATE menu_draw_state;

uint32 menu_draw_phase(MENU_HEADER *menu)
{
    FUNCTION_MARKER(0x8006D5B0, "RASHCDF.BIN");
    if (menu->flags & 2)
    {
        menu_draw_state.layer = menu->enter_layer;
        menu_draw_entries(menu);
        menu->phase = (uint16)0;
    }
    else if (menu->phase == 32766)
    {
        menu->phase = (uint16)1;
        menu_draw_state.layer = menu->exit_layer;
        menu_draw_entries(menu);
    }
    else
        menu->phase = (uint16)0;
    return 0;
}

uint32 menu_draw_offset(MENU_HEADER *menu)
{
    sint32 layer;
    uint32 *primary_link;
    uint32 *secondary_link;
    RENDER_CONTEXT *context;
    uint8 *packet;
    uint32 layer_status;
    sint16 offset[2];
    DR_OFFSET *commands;
    DR_OFFSET *command;
    uint32 *ot_entry;
    FUNCTION_MARKER(0x8006D658, "RASHCDF.BIN");
    menu_draw_state.offset_x = 230;
    menu_draw_state.offset_y = 111;
    layer = (sint8)menu->enter_layer;
    XASSERT(menu_draw_state.primary_ot && layer >= 0 && layer < 72);

    primary_link = menu_draw_state.primary_ot + layer;
    XASSERT(menu_draw_state.secondary_ot && layer >= 0 && layer < 72);

    secondary_link = menu_draw_state.secondary_ot + layer;
    context = cur_render_context;
    packet = context->packet_cursor;
    if ((sint64)(packet - context->packet_storage) + 48 >= packet_queue.limit_offset)
    {
        packet = packet_queue_reserve(packet, 48);
        cur_render_context->packet_cursor = packet;
    }
    context = cur_render_context;
    packet = context->packet_cursor;
    XASSERT(context->packet_storage && 48u <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (48u));

    context->packet_cursor = packet + 48;
    offset[0] = context->env[context->draw_idx].draw.ofs[0];
    offset[1] = context->env[context->draw_idx].draw.ofs[1];
    XASSERT(context->packet_storage && sizeof(DR_OFFSET) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(DR_OFFSET)));

    commands = (DR_OFFSET *)packet;
    command = commands;
    SetDrawOffset(command, offset);
    ot_entry = primary_link;
    command->tag = command->tag & 0xFF000000 | *ot_entry & 0xFFFFFF;
    *ot_entry = *ot_entry & 0xFF000000 | gpu_packet_link((uintptr)command);
    packet += 12;
    command = commands + 1;
    SetDrawOffset(command, offset);
    ot_entry = secondary_link;
    command->tag = command->tag & 0xFF000000 | *ot_entry & 0xFFFFFF;
    *ot_entry = *ot_entry & 0xFF000000 | gpu_packet_link((uintptr)command);
    packet += 12;
    layer_status = menu_draw_layer(menu);
    offset[1] = ((uint16)(offset[1] + menu_draw_state.offset_y));
    offset[0] = ((uint16)(offset[0] + menu_draw_state.offset_x));
    layer = (sint8)menu->enter_layer + 8;
    XASSERT(menu_draw_state.primary_ot && layer >= 0 && layer < 72);

    primary_link = menu_draw_state.primary_ot + layer;
    XASSERT(menu_draw_state.secondary_ot && layer >= 0 && layer < 72);

    secondary_link = menu_draw_state.secondary_ot + layer;
    command = commands + 2;
    SetDrawOffset(command, offset);
    ot_entry = primary_link;
    command->tag = command->tag & 0xFF000000 | *ot_entry & 0xFFFFFF;
    *ot_entry = *ot_entry & 0xFF000000 | gpu_packet_link((uintptr)command);
    packet += 12;
    command = commands + 3;
    SetDrawOffset(command, offset);
    ot_entry = secondary_link;
    command->tag = command->tag & 0xFF000000 | *ot_entry & 0xFFFFFF;
    *ot_entry = *ot_entry & 0xFF000000 | gpu_packet_link((uintptr)command);
    return layer_status;
}

uint32 menu_slide_phase(MENU_HEADER *menu)
{
    sint32 layer;
    RENDER_CONTEXT *context;
    uint8 *packet;
    uint32 *link;
    sint16 offset[2];
    DR_OFFSET *commands;
    DR_OFFSET *command;
    uint32 *ot_entry;
    FUNCTION_MARKER(0x8006D8B4, "RASHCDF.BIN");
    if (menu->flags & 2)
        menu->phase = (uint16)(((sint16)menu->phase) == 0x7FFF ? 1 : ((uint16)menu->phase) + 1);
    else
        menu->phase = (uint16)(((sint16)menu->phase) == 0x7FFE ? 15 : ((uint16)menu->phase) - 1u);
    /* The full signed16 phase domain keeps this product in signed32 */
    menu_draw_state.offset_x = (uint16)(512 + -282 * ((sint16)menu->phase) / 16);
    menu_draw_state.offset_y = 111;
    if (menu->flags & 2)
        menu_draw_state.layer = menu->enter_layer;
    else
        menu_draw_state.layer = menu->exit_layer;
    layer = (sint8)menu_draw_state.layer + 0;
    XASSERT(menu_draw_state.primary_ot && layer >= 0 && layer < 72);

    link = menu_draw_state.primary_ot + layer;
    context = cur_render_context;
    packet = context->packet_cursor;
    if ((sint64)(packet - context->packet_storage) + 24 >= packet_queue.limit_offset)
    {
        packet = packet_queue_reserve(packet, 24);
        cur_render_context->packet_cursor = packet;
    }
    context = cur_render_context;
    packet = context->packet_cursor;
    XASSERT(context->packet_storage && 24u <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (24u));

    context->packet_cursor = packet + 24;
    offset[0] = context->env[context->draw_idx].draw.ofs[0];
    offset[1] = context->env[context->draw_idx].draw.ofs[1];
    XASSERT(context->packet_storage && sizeof(DR_OFFSET) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(DR_OFFSET)));

    commands = (DR_OFFSET *)packet;
    command = commands;
    SetDrawOffset(command, offset);
    ot_entry = link;
    command->tag = command->tag & 0xFF000000 | *ot_entry & 0xFFFFFF;
    *ot_entry = *ot_entry & 0xFF000000 | gpu_packet_link((uintptr)command);
    packet += 12;
    if (menu->flags & 2 || ((sint16)menu->phase))
        menu_draw_entries(menu);
    layer = (sint8)menu_draw_state.layer + 8;
    XASSERT(menu_draw_state.primary_ot && layer >= 0 && layer < 72);

    link = menu_draw_state.primary_ot + layer;
    offset[0] = ((uint16)(offset[0] + menu_draw_state.offset_x));
    offset[1] = ((uint16)(offset[1] + menu_draw_state.offset_y));
    command = commands + 1;
    SetDrawOffset(command, offset);
    ot_entry = link;
    command->tag = command->tag & 0xFF000000 | *ot_entry & 0xFFFFFF;
    *ot_entry = *ot_entry & 0xFF000000 | gpu_packet_link((uintptr)command);
    if (((sint16)menu->phase) >= 16)
        menu->phase = (uint16)0;
    return 1;
}

static uint32 menu_draw_entries(MENU_HEADER *menu)
{
    FUNCTION_MARKER(0x8006D3E0, "RASHCDF.BIN");
    MENU_ENTRY_FN *table = (sint32)((sint16)menu->phase) ? menu_callbacks.entry_prepare : menu_callbacks.entry_draw;
    uint32 index = 0;
    sint32 offset = 0;
    sint32 count;
    if (!menu->entries)
        return 0;
#if USE_NET
    if (menu->kind == 29 && !menu->phase && online_ui_draw(menu))
        return 0;
#endif
    count = ((sint16)menu->count);
    if (count <= 0)
        return count;
    do
    {
        MENU_ENTRY *entry = menu->entries + ((sint32)((uint32)offset));
#if USE_NET
        if (menu->kind == 30 && online_ui_picker())
            entry = online_ui_picker_entry(entry);
#endif
        MENU_ENTRY_FN function = table[(uint32)((sint32)((sint16)entry->kind))];
        if (function)
        {
            if ((entry->draw_flags & 0x3f00) >> 8 & 1u << ((uint32)((sint32)(sint8)game_options.difficulty) & 31))
            {
                if (entry->draw_flags & 0x02000000 && pad_actuators[((uint32)((sint32)(sint8)menu_navigation_state.player))].phase != 1)
                    goto next;
                if (entry->draw_flags & 0x08000000 && game_options.mode != 4)
                    goto next;
                if (entry->draw_flags & 0x04000000 && game_options.mode == 4)
                    goto next;
                if (entry->draw_flags & 0x10000000 && !game_options.option_latch)
                    goto next;
                if (entry->draw_flags & 0x80000000 && ((sint16)menu_selection_state.cur_id) != ((sint16)menu_selection_state.walk_id))
                    goto next;
                (void)function(menu, entry);
            }
        }
    next:
        count = ((sint16)menu->count);
        ++index;
        offset = (uint32)offset + 1;
    } while (((sint32)index) < count);
    return 0; /* Final SLT overwrites any renderer return. */
}

uint32 menu_draw_layer(MENU_HEADER *menu)
{
    FUNCTION_MARKER(0x8006D630, "RASHCDF.BIN");
    menu_draw_state.layer = menu->enter_layer;
    menu_draw_entries(menu);
    return 1;
}
