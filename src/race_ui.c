#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "race_audio.h"
#include "xport.h"
#include "font.h"
#include "rider.h"
#include "race_ui.h"
#include "actors.h"
#include "session.h"
#include "input.h"
#include "render.h"
#include "audio_stream.h"
#include "audio.h"
#include "race.h"
#include "psx.h"
#include "menu_render.h"
#include "common.h"
#include "camera.h"
#include "save.h"

PAUSE_MENU_STATE pause_menu_state;

void pause_menu_reset(void)
{
    pause_menu_state = (PAUSE_MENU_STATE){
        .main = {3, 0},
          .quit = {2, 0},
          .restart = {2, 0}
    };
}

static void set_finish_rank(RIDER_STATE *rider)
{
    uint32 rank = UINT8_MAX;
    if (rider->finish_ticks)
    {
        rank = rider->rank;
        if (((sint32)actor_pool_state[0].first_free) < (sint32)rank)
            rank = UINT8_MAX;
    }
    rider->rank = (uint8)rank;
}

static void reset_pause_state(uint8 game_mode)
{
    SESSION_STATE *state = cur_session;

    pause_menu_state.page = (uint8)0;
    pause_menu_state.initialized = (uint8)0;
    pad_control.pause_player = 0;
    state->io_pause_resolved = (uint16)0;
    state->mode = game_mode;
}

static uint32 poll_main(void)
{
    PAD_INPUT *input = &pad_latched[pad_control.pause_player];
    PAUSE_MENU_SELECTION *selection = pause_menu_state.active;

    FUNCTION_MARKER(0x8001DA7C, "SLUS_010.53");
    if (((sint8)input->buttons[12].event) > 0 && !pad_control.missing_controller)
        return 7;
    if (input->buttons[2].event)
    {
        uint16 selection_idx = (uint16)(selection->index - 1);
        selection->index = selection_idx;
        if ((sint16)selection_idx < 0)
            selection->index = ((uint16)(selection->count - 1));
        return 5;
    }
    if (input->buttons[3].event)
    {
        uint16 selection_idx = (uint16)(selection->index + 1);
        selection->index = selection_idx;
        if ((sint16)selection_idx >= (sint16)selection->count)
            selection->index = (uint16)0;
        return 5;
    }
    if (((sint8)input->buttons[7].event) > 0)
        return 4;
    if (((sint8)input->buttons[6].event) > 0)
        return 6;
    return 2;
}

static uint32 poll_confirm(void)
{
    PAD_INPUT *input = &pad_latched[pad_control.pause_player];
    PAUSE_MENU_SELECTION *selection = pause_menu_state.active;

    FUNCTION_MARKER(0x8001DB90, "SLUS_010.53");
    if (((sint8)input->buttons[12].event) > 0)
        return 7;
    if (input->buttons[0].event)
    {
        uint16 selection_idx = (uint16)(selection->index - 1);
        selection->index = selection_idx;
        if ((sint16)selection_idx < 0)
            selection->index = ((uint16)(selection->count - 1));
        return 5;
    }
    if (input->buttons[1].event)
    {
        uint16 selection_idx = (uint16)(selection->index + 1);
        selection->index = selection_idx;
        if ((sint16)selection_idx >= (sint16)selection->count)
            selection->index = (uint16)0;
        return 5;
    }
    if (((sint8)input->buttons[7].event) > 0)
        return 4;
    if (((sint8)input->buttons[6].event) > 0)
        return 6;
    return 2;
}

static uint32 handle_main(void)
{
    uint32 pause_action = poll_main();
    uint16 selection = pause_menu_state.main.index;

    FUNCTION_MARKER(0x8002DC1C, "SLUS_010.53");
    if (pause_action == 4)
    {
        if (selection == 1)
        {
            pause_menu_state.page = (uint8)1;
            race_audio_play_positioned_sound(0, 0, 60, 0);
            pause_menu_state.quit.index = (uint16)0;
        }
        else if (selection == 2)
        {
            pause_menu_state.page = (uint8)2;
            race_audio_play_positioned_sound(0, 0, 60, 0);
            pause_menu_state.restart.index = (uint16)0;
        }
        else
        {
            reset_pause_state(1);
            race_audio_play_positioned_sound(0, 0, 107, 0);
            audio_levels_suspend(0);
            audio_stream_mute(0);
            return 3;
        }
    }
    else if (pause_action == 5)
        race_audio_play_positioned_sound(0, 0, 107, 0);
    else if (pause_action == 6 || pause_action == 7)
    {
        reset_pause_state(1);
        race_audio_play_positioned_sound(0, 0, 107, 0);
        audio_levels_suspend(0);
        audio_stream_mute(0);
        return 3;
    }
    return pause_action;
}

static uint32 handle_confirm(void)
{
    uint32 pause_action = poll_confirm();
    uint32 sound_id;

    FUNCTION_MARKER(0x8002DD80, "SLUS_010.53");
    if (pause_action == 4)
    {
        if ((sint16)pause_menu_state.active->index == 0)
        {
            pause_action = 0;
            sound_id = 73;
        }
        else if ((sint16)pause_menu_state.active->index == 1)
        {
            pause_action = 1;
            sound_id = 66;
        }
        else
            return pause_action;
    }
    else if (pause_action == 5)
        sound_id = 107;
    else if (pause_action == 6)
    {
        pause_menu_state.page = (uint8)0;
        sound_id = 73;
    }
    else
        return pause_action;
    race_audio_play_positioned_sound(0, 0, sound_id, 0);
    return pause_action;
}

static uint32 draw_confirm(uint32 string_id)
{
    static const uint8 separator[] = "\\";
    uint32 font = font_system.race_font_id;
    uint32 *packets = render_context.race_ordering.frame_ot;
    uint32 *link = packets + 3;
    sint32 x;
    sint16 selection;

    FUNCTION_MARKER(0x8002D9E8, "SLUS_010.53");
    XASSERT(render_context.fixed_packets);

    POLY_F4 *background = &render_context.fixed_packets->pause_confirm_background;
    uint32 background_address = gpu_packet_link((uintptr)background);
    uint32 *ordering_tag = packets + 4;
    background->tag = *ordering_tag | 0x05000000;
    *ordering_tag = background_address & 0x00FFFFFF;
    text_draw_id(font, string_id, 96, 155, link, 0x0014506E);
    x = (sint16)(text_measure_id(font, string_id) + 102);
    selection = pause_menu_state.active->index;
    if (selection != 0 && selection != 1)
        return 0x002B0000;
    text_draw_id(font, 9, x, 155, link, selection ? 0x002B2B6F : 0x00505A50);
    x = (sint16)(x + 4 + text_measure_id(font, 9));
    font_draw_text(font, separator, x, 155, link, 0x00505A50);
    text_draw_id(font, 10, (uint32)(sint16)(x + 4), 155, link, selection ? 0x00505A50 : 0x00348A32);
    return 0;
}

static uint32 draw_main(void)
{
    uint32 *packets = render_context.race_ordering.frame_ot;
    uint16 rect[4];
    sint16 selection = pause_menu_state.main.index;
    uint32 text_packet_bytes;

    FUNCTION_MARKER(0x8002D718, "SLUS_010.53");
    XASSERT(render_context.fixed_packets);

    POLY_F4 *background = &render_context.fixed_packets->pause_main_background;
    uint32 background_address = gpu_packet_link((uintptr)background);
    uint32 *ordering_tag = packets + 6;
    background->tag = *ordering_tag | 0x05000000;
    *ordering_tag = background_address & 0x00FFFFFF;
    rect[0] = (uint16)86;
    rect[1] = (uint16)72;
    rect[2] = (uint16)212;
    rect[3] = (uint16)110;
    text_packet_bytes = text_draw_aligned_id(font_system.race_font_id, 0, rect, render_context.race_ordering.frame_ot + 5, 0x0014506E, 2);
    rect[1] = (uint16)94;
    if (selection == 0)
    {
        text_packet_bytes = text_draw_aligned_id(font_system.race_font_id, 2, rect, render_context.race_ordering.frame_ot + 5, 0x00348A32, 2);
        rect[1] = (uint16)109;
        text_packet_bytes = text_draw_aligned_id(font_system.race_font_id, 3, rect, render_context.race_ordering.frame_ot + 5, 0x00505A50, 2);
        rect[1] = (uint16)124;
        text_packet_bytes = text_draw_aligned_id(font_system.race_font_id, 4, rect, render_context.race_ordering.frame_ot + 5, 0x00505A50, 2);
    }
    else if (selection == 1)
    {
        text_packet_bytes = text_draw_aligned_id(font_system.race_font_id, 2, rect, render_context.race_ordering.frame_ot + 5, 0x00505A50, 2);
        rect[1] = (uint16)109;
        text_packet_bytes = text_draw_aligned_id(font_system.race_font_id, 3, rect, render_context.race_ordering.frame_ot + 5, 0x002B2B6F, 2);
        rect[1] = (uint16)124;
        text_packet_bytes = text_draw_aligned_id(font_system.race_font_id, 4, rect, render_context.race_ordering.frame_ot + 5, 0x00505A50, 2);
    }
    else if (selection == 2)
    {
        text_packet_bytes = text_draw_aligned_id(font_system.race_font_id, 2, rect, render_context.race_ordering.frame_ot + 5, 0x00505A50, 2);
        rect[1] = (uint16)109;
        text_packet_bytes = text_draw_aligned_id(font_system.race_font_id, 3, rect, render_context.race_ordering.frame_ot + 5, 0x00505A50, 2);
        rect[1] = (uint16)124;
        text_packet_bytes = text_draw_aligned_id(font_system.race_font_id, 4, rect, render_context.race_ordering.frame_ot + 5, 0x0014506E, 2);
    }
    return text_packet_bytes;
}

uint32 pause_menu_update(void)
{
    SESSION_STATE *state;
    uint32 pause_action = 2;

    FUNCTION_MARKER(0x8002D2F4, "SLUS_010.53");
    if (!pause_menu_state.initialized)
    {
        pause_menu_state.page = (uint8)0;
        pause_menu_state.initialized = (uint8)0;
        pause_menu_state.main.index = (uint16)0;
        race_audio_play_positioned_sound(0, 0, 107, 0);
        audio_stream_mute(((sint8)cur_session->mode) == 3);
        pause_menu_state.initialized = (uint8)1;
        return 1;
    }
    render_draw_frame_border(0, 0, 128, render_context.race_ordering.frame_ot + 6, 86, 65, 298, 175);
    if ((sint8)pause_menu_state.page == 0)
    {
        pause_menu_state.active = &pause_menu_state.main;
        pause_action = handle_main();
    }
    else if ((sint8)pause_menu_state.page == 1)
    {
        pause_menu_state.active = &pause_menu_state.quit;
        pause_action = handle_confirm();
        if (pause_action == 1)
        {
            pause_action = 3;
            state = cur_session;
            pause_menu_state.page = (uint8)0;
            pause_menu_state.initialized = (uint8)0;
            pad_control.pause_player = 0;
            result_screen_state.quit_requested = (uint8)1;
            state->io_pause_resolved = (uint16)0;
            if (state->race_mode & 0x10)
            {
                XASSERT(actor_pool_state[0].allocation.reservation && (uint32)1 < actor_pool_state[0].capacity && (uint32)1 < RIDER_ACTOR_LIMIT);

                set_finish_rank(rider_actors[0].descriptor);
                set_finish_rank(rider_actors[1].descriptor);
            }
            else if (state->race_mode & 4 || state->race_mode & 0x22)
            {
                XASSERT(actor_pool_state[0].allocation.reservation && (uint32)0 < actor_pool_state[0].capacity && (uint32)0 < RIDER_ACTOR_LIMIT);

                rider_actors[0].descriptor->rank = UINT8_MAX;
            }
            race_results_complete();
            state = cur_session;
            state->mode = (uint8)6;
            result_screen_state.primary_color = 0x00101010;
            result_screen_state.secondary_color = 0x00101010;
        }
        else if (!pause_action)
            pause_menu_state.page = (uint8)0;
        draw_confirm(5);
    }
    else if ((sint8)pause_menu_state.page == 2)
    {
        pause_menu_state.active = &pause_menu_state.restart;
        pause_action = handle_confirm();
        if (pause_action == 1)
        {
            pause_action = 3;
            state = cur_session;
            pause_menu_state.page = (uint8)0;
            pause_menu_state.initialized = (uint8)0;
            pad_control.pause_player = 0;
            state->io_pause_resolved = (uint16)0;
            state->mode = (uint8)5;
        }
        else if (!pause_action)
            pause_menu_state.page = (uint8)0;
        draw_confirm(7);
    }
    draw_main();
    state = cur_session;
    if (((sint8)state->mode) == 4)
    {
        if (((sint32)(state->ticks - state->io_pause_ticks)) < 3001)
            text_draw_id(font_system.race_font_id, 14, 75, 120, render_context.race_ordering.frame_ot + 2, 0x002020AA);
        else
        {
            text_draw_id(font_system.race_font_id, 11, 65, 120, render_context.race_ordering.frame_ot + 2, 0x002020AA);
            text_draw_id(font_system.race_font_id, 12, 75, 140, render_context.race_ordering.frame_ot + 2, 0x002020AA);
        }
    }
    if (cur_session->io_pause_resolved)
        text_draw_id(font_system.race_font_id, 13, 100, 160, render_context.race_ordering.frame_ot + 2, 0x00348A32);
    if (cur_session->race_mode & 0x10)
        render_draw_area((sint16)(uint16)render_context.psyq.draw_cache.clip.x, (sint16)(uint16)render_context.psyq.draw_cache.clip.y, 384, 240, render_context.race_ordering.frame_ot + 6);
    if (pause_action != 3)
        pause_menu_state.initialized = (uint8)1;
    return 1;
}

uint32 pause_menu_begin(void)
{
    FUNCTION_MARKER(0x8002D2E0, "SLUS_010.53");
    pause_menu_state.page = (uint8)0;
    pause_menu_state.initialized = (uint8)0;
    pause_menu_state.main.index = (uint16)0;
    return 0x80050000;
}

static void result_screen_draw_mode(uint32 order[3], uint32 position, uint32 dimensions);
static uint32 draw_series(uint32 order[3], uint32 position, uint32 dimensions);
static uint32 draw_combat(void);
static uint32 draw_podium(uint32 order[3], uint32 position, uint32 dimensions);
static uint32 draw_headings(uint32 position, uint32 dimensions);
static uint32 draw_rider(uint32 position, uint32 dimensions, struct RIDER_ACTOR *actor, uint32 color);
static uint32 draw_player(uint32 position, uint32 dimensions, struct RIDER_ACTOR *primary_rider);
static void draw_challenge(uint32 position, uint32 dimensions, uint32 mode);
static uint32 draw_combat_pair(void);
static uint32 draw_combat_solo(void);
static uint32 draw_time_trial(uint32 position, uint32 dimensions);
static uint32 draw_versus(uint32 order[3], uint32 position, uint32 dimensions);

static const uint32 result_empty_order[3] = {224, 224, 224};
static const char result_format_integer[] = "%d";
static const char result_format_named_time[] = "%s %02d:%02d.%02d";
static const char result_format_result_time[] = "%s %s %02d:%02d.%02d";
static const char result_format_rounds_time[] = "%s %d  %s %d %s %02d:%02d.%02d";
static const char result_format_text[] = "%s";
static const char result_format_ratio[] = "%d / %d";
static const char result_format_time[] = "%02d:%02d:%02d";
static const char result_format_name[] = "%s%s";

RESULT_SCREEN_STATE result_screen_state;

void result_screen_reset(void)
{
    result_screen_state = (RESULT_SCREEN_STATE){.first_frame = 1};
}

static uint32 build_order(uint32 order[3])
{
    uint32 count, index = 0, position, more_riders;
    RIDER_ACTOR *actor;
    FUNCTION_MARKER(0x800C6358, "RASHCDG.BIN");
    count = actor_pool_state[0].active_count;
    if ((sint32)count <= 0)
        return count;
    XASSERT(actor_pool_state[0].allocation.reservation && count <= actor_pool_state[0].capacity && count <= RIDER_ACTOR_LIMIT);

    actor = rider_actors;
    do
    {
        RIDER_STATE *rider_state = actor->descriptor;
        position = rider_state->rank - 1;
        if (position < 3)
        {
            position = rider_state->rank - 1;
            order[position] = index;
        }
        ++index;
        more_riders = (sint32)index < (sint32)count;
        ++actor;
    } while (more_riders);
    return more_riders;
}

static uint32 result_screen_layout(uint16 rect[4])
{
    uint32 *ordering;
    uint32 heading_y;
    FUNCTION_MARKER(0x800C63CC, "RASHCDG.BIN");
    ordering = render_context.race_ordering.text_ot;
    rect[0] = (uint16)67;
    rect[1] = (uint16)41;
    rect[2] = (uint16)248;
    rect[3] = (uint16)148;
    render_draw_frame_border(0, 0, 0, ordering + 1, 57, 36, 326, 204);
    ordering = render_context.race_ordering.text_ot;
    XASSERT(render_context.fixed_packets);

    POLY_F4 *background = &render_context.fixed_packets->result_background;
    uint32 background_addr = gpu_packet_link((uintptr)background);
    background->tag = ordering[1] | 0x05000000;
    ordering[1] = background_addr & 0x00FFFFFF;
    text_draw_aligned_id(font_system.race_font_id, 94, rect, ordering, 0x14506E, 2);
    ordering = render_context.race_ordering.text_ot;
    rect[1] = (uint16)(rect[1] + 150);
    text_draw_aligned_id(font_system.race_font_id, 107, rect, ordering, 0x6E5050, 2);
    heading_y = rect[1] - 150;
    rect[1] = (uint16)heading_y;
    return heading_y;
}

uint32 result_screen_update(void)
{
    uint32 order[3], position, dimensions;
    uint16 rect[4];
    DRAWENV environment;
    FUNCTION_MARKER(0x800C5918, "RASHCDG.BIN");
    order[0] = result_empty_order[0];
    order[1] = result_empty_order[1];
    order[2] = result_empty_order[2];
    build_order(order);
    result_screen_state.secondary_color = ((sint32)result_screen_state.secondary_color > 0x101088 ? 0x101010 : result_screen_state.secondary_color + 7);
    result_screen_state.primary_color = ((sint32)result_screen_state.primary_color > 0x888080 ? 0x101010 : result_screen_state.primary_color + 0x70606);
    result_screen_layout(rect);
    position = rect[0] | (uint32)rect[1] << 16;
    dimensions = rect[2] | (uint32)rect[3] << 16;
    if (cur_session->race_mode & 0x22)
        result_screen_draw_mode(order, position, dimensions);
    else if (cur_session->race_mode & 4)
        draw_time_trial(position, dimensions);
    else if (cur_session->race_mode & 1)
        draw_combat();
    else if (cur_session->race_mode & 0x10)
        draw_versus(order, position, dimensions);
    else if (cur_session->race_mode & 8)
        draw_series(order, position, dimensions);
    if (cur_session->race_mode & 0x10)
    {
        GetDrawEnv(&environment);
        render_draw_area((sint16)(uint16)environment.clip.x, (sint16)(uint16)environment.clip.y, 384, 240, render_context.race_ordering.text_ot + 1);
    }
    if (result_screen_state.continue_requested)
    {
        cur_session->mode = (uint8)2;
        result_screen_state.quit_requested = (uint8)0;
        result_screen_state.message_ready = (uint8)0;
        result_screen_state.continue_requested = 0;
        result_screen_state.message_idx = 0;
    }
    result_screen_state.first_frame = (uint8)0;
    return 0x80060000;
}

static void result_screen_draw_mode(uint32 order[3], uint32 position, uint32 dimensions)
{
    FUNCTION_MARKER(0x800C64F4, "RASHCDG.BIN");
    if ((uint32)cur_session->race_mode == 36)
    {
        draw_challenge(position, dimensions, 0);
        return;
    }
    if ((uint32)cur_session->race_mode == 33)
    {
        draw_challenge(position, dimensions, 1);
        return;
    }
    if ((uint32)cur_session->race_mode == 44)
    {
        draw_challenge(position, dimensions, 2);
        return;
    }
    draw_podium(order, position, dimensions);
}

static uint32 draw_series(uint32 order[3], uint32 position, uint32 dimensions)
{
    uint32 flags;
    FUNCTION_MARKER(0x800C65A0, "RASHCDG.BIN");
    flags = cur_session->race_mode;
    if (flags & 8)
        return draw_podium(order, position, dimensions);
    if (flags & 0x18)
        return draw_versus(order, position, dimensions);
    return flags & 0x18;
}

static uint32 draw_combat(void)
{
    FUNCTION_MARKER(0x800C6FAC, "RASHCDG.BIN");
    if (cur_session->race_mode & 0x10)
        return draw_combat_pair();
    return draw_combat_solo();
}

static uint32 draw_podium(uint32 order[3], uint32 position, uint32 dimensions)
{
    RIDER_ACTOR *actor;
    uint32 index;
    uint32 identity;
    RIDER_STATE *flags;
    uint32 row;
    uint16 x = (uint16)position;
    sint16 y = (sint16)((position >> 16) + 15);
    int has_player = 0;
    FUNCTION_MARKER(0x800C6634, "RASHCDG.BIN");
    draw_headings(x | (uint32)(uint16)y << 16, dimensions);
    for (index = 0; index < 3; ++index)
    {
        identity = order[index];
        if (identity == 224)
            continue;
        XASSERT(actor_pool_state[0].allocation.reservation && identity < actor_pool_state[0].capacity && identity < RIDER_ACTOR_LIMIT);

        actor = &rider_actors[identity];
        if (actor->motion.descriptor.state.tag < cur_session->player_count)
        {
            has_player = 1;
            player_profile_set_result(actor, 0);
        }
        draw_rider(x | (uint32)(uint16)(uint32)(y + 15 * actor->descriptor->rank) << 16, dimensions, actor, 0x505A50);
    }
    if (has_player)
        return 0x80060000;
    XASSERT(actor_pool_state[0].allocation.reservation && actor_pool_state[0].capacity > 0);

    actor = rider_actors;
    player_profile_set_result(actor, 0);
    if (result_screen_state.quit_requested)
    {
        flags = actor->descriptor;
        result_screen_state.quit_requested = (uint8)0;
        flags->rank = (uint8)255;
        player_profile_set_result(actor, 0);
        row = y + 75;
    }
    else
        row = y + 60;
    return draw_player(x | (uint32)(uint16)row << 16, dimensions, actor);
}

static uint32 draw_headings(uint32 position, uint32 dimensions)
{
    uint16 rect[4];
    sint32 step = (sint16)dimensions / 3;
    uint32 two_player_mode;
    FUNCTION_MARKER(0x800C5B5C, "RASHCDG.BIN");
    rect[0] = (uint16)position;
    rect[1] = (uint16)(position >> 16);
    rect[2] = (uint16)dimensions;
    rect[3] = (uint16)(dimensions >> 16);
    rect[2] = (uint16)step;
    two_player_mode = cur_session->race_mode & 0x10;
    if (two_player_mode)
        return two_player_mode;
    text_draw_aligned_id(font_system.race_font_id, 97, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
    rect[0] = (uint16)(rect[0] + step);
    text_draw_aligned_id(font_system.race_font_id, 95, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
    rect[0] = (uint16)(rect[0] + step);
    return text_draw_aligned_id(font_system.race_font_id, 96, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
}

static uint32 draw_time(sint32 time, uint32 mode, uint32 position, uint32 dimensions, uint32 color)
{
    uint8 text[128];
    uint16 rect[4];
    sint32 minutes = time / 18000;
    sint32 seconds = time / 300;
    sint32 remainder_seconds;
    sint32 hundredths;
    FUNCTION_MARKER(0x800C83D8, "RASHCDG.BIN");
    remainder_seconds = seconds - 60 * minutes;
    hundredths = time / 3 - 100 * seconds;
    rect[0] = (uint16)position;
    rect[1] = (uint16)(position >> 16);
    rect[2] = (uint16)dimensions;
    rect[3] = (uint16)(dimensions >> 16);
    snprintf((char *)text, sizeof(text), result_format_time, minutes, remainder_seconds, hundredths);
    return font_draw_aligned(font_system.race_font_id, text, rect, render_context.race_ordering.text_ot, color, mode);
}

static uint32 draw_rider(uint32 position, uint32 dimensions, RIDER_ACTOR *actor, uint32 color)
{
    uint16 rect[4];
    uint8 text[128];
    RIDER_STATE *flags;
    uint32 label;
    sint32 step;
    FUNCTION_MARKER(0x800C5C68, "RASHCDG.BIN");
    XASSERT(actor);

    if (actor->motion.descriptor.state.tag < cur_session->player_count)
        return draw_player(position, dimensions, actor);
    step = (sint16)dimensions / 3;
    rect[0] = (uint16)position;
    rect[1] = (uint16)(position >> 16);
    rect[2] = (uint16)dimensions;
    rect[3] = (uint16)(dimensions >> 16);
    rect[2] = (uint16)step;
    flags = actor->descriptor;
    label = flags->label_id;
    snprintf((char *)text, sizeof(text), result_format_integer, (sint32)flags->rank);
    font_draw_aligned(font_system.race_font_id, text, rect, render_context.race_ordering.text_ot, color, 2);
    rect[0] = (uint16)(rect[0] + step);
    text_draw_aligned_id(font_system.race_font_id, label, rect, render_context.race_ordering.text_ot, color, 2);
    rect[0] = (uint16)(rect[0] + step);
    return draw_time(actor->descriptor->finish_ticks, 2, rect[0] | (uint32)rect[1] << 16, rect[2] | (uint32)rect[3] << 16, color);
}

static uint32 draw_player(uint32 position, uint32 dimensions, RIDER_ACTOR *primary_rider)
{
    uint16 rect[4];
    uint8 text[128];
    RIDER_STATE *rider_state;
    uint32 color;
    uint32 label;
    uint32 combat_stats[6];
    uint32 row_start_x;
    uint32 row;
    sint32 step = ((sint16)dimensions) / 3;
    FUNCTION_MARKER(0x800C5DF0, "RASHCDG.BIN");
    rect[0] = (uint16)position;
    rect[1] = (uint16)(position >> 16);
    rect[2] = (uint16)dimensions;
    rect[3] = (uint16)(dimensions >> 16);
    rect[2] = (uint16)step;
    rider_state = primary_rider->descriptor;
    if (((uint8)(rider_state->rank + 2)) < 2)
    {
        text_draw_aligned_id(font_system.race_font_id, rider_state->rank - 226, rect, render_context.race_ordering.text_ot, result_screen_state.secondary_color, 2);
        rect[0] = (uint16)(rect[0] + 2 * step);
        text_draw_aligned_id(font_system.race_font_id, primary_rider->descriptor->rank - 226, rect, render_context.race_ordering.text_ot, result_screen_state.secondary_color, 2);
        color = result_screen_state.secondary_color;
    }
    else
    {
        snprintf((char *)text, sizeof(text), result_format_integer, (sint32)rider_state->rank);
        font_draw_aligned(font_system.race_font_id, text, rect, render_context.race_ordering.text_ot, result_screen_state.primary_color, 2);
        rect[0] = (uint16)(rect[0] + 2 * step);
        draw_time(primary_rider->descriptor->finish_ticks, 2, rect[0] | ((uint32)rect[1]) << 16, rect[2] | ((uint32)rect[3]) << 16, result_screen_state.primary_color);
        color = result_screen_state.primary_color;
    }
    label = 169;
    if (!(cur_session->race_mode & 8))
        label = primary_rider->descriptor->label_id;
    rect[0] = (uint16)(rect[0] - step);
    text_draw_aligned_id(font_system.race_font_id, label, rect, render_context.race_ordering.text_ot, color, 2);
    if (((uint8)(primary_rider->descriptor->rank + 2)) < 2)
        return 0x80060000;
    if (cur_session->race_mode & 8)
    {
        combat_stats[0] = player_profiles[0].statistics[0].hit_count + player_profiles[2].statistics[0].hit_count;
        combat_stats[1] = player_profiles[0].statistics[0].knockdowns + player_profiles[2].statistics[0].knockdowns;
        combat_stats[2] = player_profiles[0].statistics[0].item_transfers + player_profiles[2].statistics[0].item_transfers;
        combat_stats[3] = player_profiles[0].statistics[1].hit_count + player_profiles[2].statistics[1].hit_count;
        combat_stats[4] = player_profiles[0].statistics[1].knockdowns + player_profiles[2].statistics[1].knockdowns;
        combat_stats[5] = player_profiles[0].statistics[1].item_transfers + player_profiles[2].statistics[1].item_transfers;
    }
    else
    {
        combat_stats[1] = player_profiles[0].statistics[0].knockdowns;
        combat_stats[0] = player_profiles[0].statistics[0].hit_count;
        combat_stats[2] = player_profiles[0].statistics[0].item_transfers;
        combat_stats[3] = player_profiles[0].statistics[1].hit_count;
        combat_stats[4] = player_profiles[0].statistics[1].knockdowns;
        combat_stats[5] = player_profiles[0].statistics[1].item_transfers;
    }
    rect[1] = (uint16)131;
    rect[0] = (uint16)(rect[0] - step);
    text_draw_aligned_id(font_system.race_font_id, 179, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
    rect[0] = (uint16)(rect[0] + 2 * step);
    text_draw_aligned_id(font_system.race_font_id, 180, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
    for (row = 0; row < 3; ++row)
    {
        rect[1] = (uint16)(146 + 15 * row);
        rect[0] = (uint16)(rect[0] - 2 * step);
        snprintf((char *)text, sizeof(text), result_format_integer, (sint32)combat_stats[row]);
        font_draw_aligned(font_system.race_font_id, text, rect, render_context.race_ordering.text_ot, 0x505A50, 2);
        rect[0] = (uint16)(rect[0] + step);
        text_draw_aligned_id(font_system.race_font_id, 175 + row, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
        rect[0] = (uint16)(rect[0] + step);
        snprintf((char *)text, sizeof(text), result_format_integer, (sint32)combat_stats[row + 3]);
        font_draw_aligned(font_system.race_font_id, text, rect, render_context.race_ordering.text_ot, 0x505A50, 2);
    }

    row_start_x = rect[0] - 2 * step;
    rect[0] = (uint16)row_start_x;
    return row_start_x;
}

static void draw_challenge(uint32 position, uint32 dimensions, uint32 mode)
{
    uint16 rect[4];
    uint8 text[128];
    RIDER_ACTOR *player = NULL;
    RIDER_ACTOR *actor;
    uint32 count;
    uint32 players;
    uint32 index;
    RIDER_STATE *rider_state;
    uint32 rank;
    uint32 line0_id = 0, line1_id = 0, name_id;
    const LOCALIZATION_TABLE *table;
    const uint8 *suffix, *name;
    sint16 y = (sint16)((position >> 16) + 15);
    FUNCTION_MARKER(0x800C84F8, "RASHCDG.BIN");
    rect[0] = (uint16)position;
    rect[1] = (uint16)(position >> 16);
    rect[1] = y;
    rect[2] = (uint16)dimensions;
    rect[3] = (uint16)(dimensions >> 16);
    count = actor_pool_state[0].active_count;
    if ((sint32)count > 0)
    {
        players = cur_session->player_count;
        XASSERT(actor_pool_state[0].allocation.reservation && count <= actor_pool_state[0].capacity && count <= RIDER_ACTOR_LIMIT);

        actor = rider_actors;
        for (index = 0; (sint32)index < (sint32)count; ++index)
        {
            if (actor->motion.descriptor.state.tag < players)
                player = actor;
            ++actor;
        }
    }
    XASSERT(player);
    rider_state = player->descriptor;
    rank = rider_state->rank;
    mode &= 255;
    if ((uint8)(rank + 2) < 2)
    {
        draw_player(rect[0] | (uint32)rect[1] << 16, dimensions, player);
        if (mode != 2)
            goto finish;
        line0_id = 127;
        line1_id = 128;
    }
    else if (result_screen_state.quit_requested)
    {
        rider_state = player->descriptor;
        result_screen_state.quit_requested = (uint8)0;
        rider_state->rank = (uint8)255;
        player_profile_set_result(player, 0);
        draw_player(rect[0] | (uint32)rect[1] << 16, dimensions, player);
        goto finish;
    }
    else if (!mode)
    {
        line0_id = rank == 251 ? 119 : 121;
        line1_id = line0_id + 1;
    }
    else if (mode == 1)
    {
        if (rank != 250 && rank != 248)
            goto finish;
        line0_id = rank == 250 ? 123 : 125;
        line1_id = line0_id + 1;
    }
    else if (mode == 2)
    {
        if (rank == 250)
        {
            if ((uint32)cur_session->mission_phase == 0)
                line1_id = 131;
            else if ((uint32)cur_session->mission_phase == 1)
            {
                line0_id = 129;
                line1_id = 130;
            }
            else
                goto finish;
        }
        else if (rank == 249)
        {
            name_id = rider_state->label_id;
            table = font_system.strings;
            XASSERT(table && (uint32)(name_id) < table->count);

            name = table->strings[name_id];
            XASSERT(table && (uint32)(132u) < table->count);

            suffix = table->strings[132];
            snprintf((char *)text, sizeof(text), result_format_name, (const char *)name, (const char *)suffix);
            rect[1] = (uint16)(y + 45);
            font_draw_aligned(font_system.race_font_id, text, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
            line1_id = 133;
        }
        else
            goto finish;
    }
    else
        goto finish;
    if (line0_id)
    {
        rect[1] = (uint16)(y + 45);
        text_draw_aligned_id(font_system.race_font_id, line0_id, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
    }
    rect[1] = (uint16)(y + 60);
    text_draw_aligned_id(font_system.race_font_id, line1_id, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
finish:
    player_profile_set_result(player, 0);
}

static uint32 draw_combat_pair(void)
{
    uint16 rect[4] = {67, 56, 248, 148};
    uint8 time_text[128];
    RIDER_ACTOR *riders;
    RIDER_ACTOR *result_rider;
    RIDER_ACTOR *other_rider;
    RIDER_STATE *rider_state;
    const LOCALIZATION_TABLE *table;
    const uint8 *headline;
    const uint8 *time_label;
    sint32 minutes;
    sint32 total_seconds;
    sint32 seconds;
    sint32 hundredths;
    FUNCTION_MARKER(0x800C6FF8, "RASHCDG.BIN");
    XASSERT(actor_pool_state[0].allocation.reservation && actor_pool_state[0].capacity > 0);

    riders = rider_actors;
    if (riders->motion.descriptor.state.geometry_kind < 18)
    {
        result_rider = riders + 1;
        other_rider = riders;
    }
    else
    {
        result_rider = riders;
        other_rider = riders + 1;
    }
    player_profile_set_result(rider_actors, 0);
    XASSERT(actor_pool_state[0].allocation.reservation && actor_pool_state[0].capacity > 1);

    player_profile_set_result(rider_actors + 1, 1);
    rect[1] = (uint16)101;
    rider_state = result_rider->descriptor;
    if ((uint32)rider_state->rank == 252 || (uint32)rider_state->rank == 253)
    {
        minutes = (sint32)rider_state->finish_ticks / 18000;
        total_seconds = (sint32)rider_state->finish_ticks / 300;
        seconds = total_seconds - 60 * (uint32)minutes;
        hundredths = (sint32)rider_state->finish_ticks / 3 - 100 * (uint32)total_seconds;
        table = font_system.strings;
        if ((uint32)rider_state->rank == 252)
        {
            XASSERT(table && (uint32)(156u) < table->count);

            headline = table->strings[156];
            XASSERT(table && (uint32)(157u) < table->count);

            const uint8 *time_prefix = table->strings[157];
            XASSERT(table && (uint32)(142u) < table->count);

            time_label = table->strings[142];
            snprintf((char *)time_text, sizeof(time_text), result_format_result_time, (const char *)time_prefix, (const char *)time_label, minutes, seconds, hundredths);
        }
        else
        {
            XASSERT(table && (uint32)(158u) < table->count);

            headline = table->strings[158];
            XASSERT(table && (uint32)(142u) < table->count);

            time_label = table->strings[142];
            snprintf((char *)time_text, sizeof(time_text), result_format_named_time, (const char *)time_label, minutes, seconds, hundredths);
        }
        font_draw_aligned(font_system.race_font_id, headline, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
        rect[1] = (uint16)116;
        return font_draw_aligned(font_system.race_font_id, time_text, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
    }
    table = font_system.strings;
    if ((uint32)other_rider->descriptor->rank == 250 || (uint32)other_rider->descriptor->rank == 255)
    {
        XASSERT(table && (uint32)(161u) < table->count);

        return font_draw_aligned(font_system.race_font_id, table->strings[161], rect, render_context.race_ordering.text_ot, 0x14506E, 2);
    }
    XASSERT(table && (uint32)(159u) < table->count);

    headline = table->strings[159];
    XASSERT(table && (uint32)(160u) < table->count);

    const uint8 *detail_line = table->strings[160];
    font_draw_aligned(font_system.race_font_id, headline, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
    rect[1] = (uint16)116;
    return font_draw_aligned(font_system.race_font_id, detail_line, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
}

static uint32 draw_combat_solo(void)
{
    uint16 rect[4] = {67, 56, 248, 148};
    uint8 title_text[128], detail_text[128];
    RIDER_ACTOR *result_rider;
    RIDER_STATE *rider_state;
    const LOCALIZATION_TABLE *table;
    const uint8 *detail_message;
    const uint8 *time_label;
    uint32 message_roll;
    uint32 message_idx;
    sint32 round_count;
    const uint8 *title_line, *detail_line;
    sint32 minutes;
    sint32 total_seconds;
    sint32 seconds;
    sint32 hundredths;
    FUNCTION_MARKER(0x800C7510, "RASHCDG.BIN");
    result_rider = rider_actors;
    XASSERT(actor_pool_state[0].allocation.reservation && actor_pool_state[0].capacity > 0);

    player_profile_set_result(result_rider, 0);
    rect[1] = (uint16)101;
    rider_state = result_rider->descriptor;
    if ((uint8)(rider_state->rank + 2) < 2)
        return draw_player(rect[0] | (uint32)rect[1] << 16, rect[2] | (uint32)rect[3] << 16, result_rider);
    if (result_screen_state.quit_requested)
    {
        rider_state = result_rider->descriptor;
        result_screen_state.quit_requested = (uint8)0;
        rider_state->rank = (uint8)255;
        player_profile_set_result(result_rider, 0);
        return draw_player(rect[0] | (uint32)rect[1] << 16, rect[2] | (uint32)rect[3] << 16, result_rider);
    }
    minutes = (sint32)rider_state->finish_ticks / 18000;
    total_seconds = (sint32)rider_state->finish_ticks / 300;
    seconds = total_seconds - 60 * (uint32)minutes;
    hundredths = (sint32)rider_state->finish_ticks / 3 - 100 * (uint32)total_seconds;
    table = font_system.strings;
    if ((uint32)rider_state->rank == 252)
    {
        XASSERT(table && (uint32)(149u) < table->count);

        const uint8 *result_prefix = table->strings[149];
        XASSERT(table && (uint32)(142u) < table->count);

        time_label = table->strings[142];
        if (!result_screen_state.message_ready)
        {
            message_roll = random_next();
            result_screen_state.message_ready = (uint8)1;
            result_screen_state.message_idx = message_roll % 6;
        }
        message_idx = result_screen_state.message_idx;
        table = font_system.strings;
        XASSERT(table && (uint32)(150u + message_idx) < table->count);

        detail_message = table->strings[150 + message_idx];
        snprintf((char *)title_text, sizeof(title_text), result_format_result_time, (const char *)result_prefix, (const char *)time_label, minutes, seconds, hundredths);
        title_line = title_text;
        detail_line = detail_message;
    }
    else if ((uint32)rider_state->rank == 253)
    {
        XASSERT(table && (uint32)(140u) < table->count);

        const uint8 *round_prefix = table->strings[140];
        XASSERT(table && (uint32)(141u) < table->count);

        const uint8 *round_suffix = table->strings[141];
        XASSERT(table && (uint32)(142u) < table->count);

        time_label = table->strings[142];
        round_count = cur_session->round_count;
        snprintf((char *)title_text, sizeof(title_text), result_format_rounds_time, (const char *)round_prefix, round_count, (const char *)round_suffix, round_count, (const char *)time_label, minutes, seconds, hundredths);
        if (!result_screen_state.message_ready)
        {
            message_roll = random_next();
            result_screen_state.message_ready = (uint8)1;
            result_screen_state.message_idx = message_roll % 6;
        }
        message_idx = result_screen_state.message_idx;
        table = font_system.strings;
        XASSERT(table && (uint32)(143u + message_idx) < table->count);

        detail_message = table->strings[143 + message_idx];
        snprintf((char *)detail_text, sizeof(detail_text), result_format_text, (const char *)detail_message);
        title_line = title_text;
        detail_line = detail_text;
    }
    else
    {
        XASSERT(table && (uint32)(134u) < table->count);

        const uint8 *headline = table->strings[134];
        if (!result_screen_state.message_ready)
        {
            message_roll = random_next();
            result_screen_state.message_ready = (uint8)1;
            result_screen_state.message_idx = message_roll % 5;
        }
        message_idx = result_screen_state.message_idx;
        table = font_system.strings;
        XASSERT(table && (uint32)(135u + message_idx) < table->count);

        detail_message = table->strings[135 + message_idx];
        title_line = headline;
        detail_line = detail_message;
    }
    font_draw_aligned(font_system.race_font_id, title_line, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
    rect[1] = (uint16)116;
    return font_draw_aligned(font_system.race_font_id, detail_line, rect, render_context.race_ordering.text_ot, 0x6E5050, 2);
}

static uint32 draw_time_trial(uint32 position, uint32 dimensions)
{
    uint16 rect[4];
    uint8 record_text[24], rank_text[128];
    PLAYER_PROFILE swap_profile, *sort_entry, *candidate_entry;
    const PLAYER_PROFILE *display_profile;
    RIDER_ACTOR *result_rider;
    RIDER_STATE *rider_state;
    sint32 record_ticks;
    uint32 text_color = 0x505A50;
    const LEADERBOARD *leaderboard;
    uint32 row_idx, candidate_idx, next_rank = 1, selected_row;
    uint32 row_player, candidate_player, has_next_row = 0;
    sint16 header_y = (sint16)((position >> 16) + 15);
    sint32 column_width;
    sint32 minutes;
    sint32 total_seconds;
    sint32 seconds;
    sint32 hundredths;
    FUNCTION_MARKER(0x800C67FC, "RASHCDG.BIN");
    rect[0] = (uint16)position;
    rect[1] = (uint16)(position >> 16);
    rect[1] = header_y;
    rect[2] = (uint16)dimensions;
    rect[3] = (uint16)(dimensions >> 16);
    result_rider = rider_actors;
    leaderboard = &leaderboards[(uint32)((sint8)game_options.course_id) - 56];
    record_ticks = leaderboard->entries[0].ticks;
    XASSERT(actor_pool_state[0].allocation.reservation && actor_pool_state[0].capacity > 0);

    rider_state = result_rider->descriptor;
    if ((uint32)rider_state->rank == 255)
        result_rider->descriptor->finish_ticks = 99999999;
    else if ((uint32)rider_state->rank == 250 || (uint32)rider_state->rank == 254)
    {
        rider_state = result_rider->descriptor;
        if ((uint32)rider_state->rank == 255)
            result_rider->descriptor->finish_ticks = 99999999;
        else if ((uint32)rider_state->rank == 254)
            rider_state->finish_ticks = 99999998;
        else if ((uint32)rider_state->rank == 250)
            rider_state->finish_ticks = 99999999;
    }
    else
    {
        if (record_ticks >= (sint32)rider_state->finish_ticks)
        {
            record_ticks = rider_state->finish_ticks;
            result_screen_state.record_status = (uint8)1;
        }
        else if ((sint32)leaderboard->entries[7].ticks >= (sint32)rider_state->finish_ticks)
            result_screen_state.record_status = (uint8)2;
    }
    minutes = record_ticks / 18000;
    total_seconds = record_ticks / 300;
    seconds = total_seconds - 60 * (uint32)minutes;
    hundredths = record_ticks / 3 - 100 * (uint32)total_seconds;
    const LOCALIZATION_TABLE *localized_strings = font_system.strings;
    XASSERT(localized_strings && (uint32)(168u) < localized_strings->count);

    snprintf((char *)record_text, sizeof(record_text), result_format_named_time, (const char *)localized_strings->strings[168], minutes, seconds, hundredths);
    if ((uint32)result_screen_state.record_status == 1)
    {
        text_draw_aligned_id(font_system.race_font_id, 118, rect, render_context.race_ordering.text_ot, result_screen_state.primary_color, 2);
        text_color = result_screen_state.primary_color;
    }
    else if ((uint32)result_screen_state.record_status == 2)
        text_draw_aligned_id(font_system.race_font_id, 117, rect, render_context.race_ordering.text_ot, result_screen_state.primary_color, 2);
    rect[1] = (uint16)(header_y + 15);
    font_draw_aligned(font_system.race_font_id, record_text, rect, render_context.race_ordering.text_ot, text_color, 2);
    player_profile_set_result(result_rider, game_options.active_player);
    for (row_idx = 0; row_idx < (uint32)game_options.active_player + 1; ++row_idx)
    {
        player_ranking.profiles[row_idx] = player_profiles[row_idx];
        player_ranking.order[row_idx] = (uint8)row_idx;
    }
    selected_row = game_options.active_player;
    for (row_idx = 0; row_idx < (uint32)game_options.active_player + 1; ++row_idx)
    {
        sort_entry = &player_ranking.profiles[row_idx];
        for (candidate_idx = row_idx + 1; candidate_idx < (uint32)game_options.active_player + 1; ++candidate_idx)
        {
            candidate_entry = &player_ranking.profiles[candidate_idx];
            if ((sint32)candidate_entry->result_ticks >= (sint32)sort_entry->result_ticks)
                continue;
            swap_profile = *candidate_entry;
            *candidate_entry = *sort_entry;
            *sort_entry = swap_profile;
            row_player = player_ranking.order[row_idx];
            candidate_player = player_ranking.order[candidate_idx];
            player_ranking.order[candidate_idx] = (uint8)row_player;
            player_ranking.order[row_idx] = (uint8)candidate_player;
            if (candidate_idx == selected_row)
                selected_row = row_idx;
        }
        if (sort_entry->result_status != 250 && sort_entry->result_status != 255 && sort_entry->result_status != 254)
            sort_entry->result_status = (uint8)next_rank++;
    }
    column_width = (sint16)dimensions / 3;
    rect[2] = (uint16)column_width;
    for (row_idx = 0; row_idx < (uint32)game_options.active_player + 1; ++row_idx)
    {
        display_profile = &player_ranking.profiles[row_idx];
        text_color = row_idx == selected_row ? result_screen_state.primary_color : 0x14506E;
        rect[1] = (uint16)(header_y + 30 + 15 * row_idx);
        rect[0] = (uint16)67;
        uint32 row_status = display_profile->result_status;
        if (row_status == 250 || row_status == 255 || row_status == 254)
            text_draw_aligned_id(font_system.race_font_id, row_status == 254 ? 28 : 29, rect, render_context.race_ordering.text_ot, result_screen_state.secondary_color, 2);
        else
        {
            snprintf((char *)rank_text, sizeof(rank_text), result_format_integer, (sint32)row_status);
            font_draw_aligned(font_system.race_font_id, rank_text, rect, render_context.race_ordering.text_ot, text_color, 2);
        }
        rect[0] = (uint16)(rect[0] + column_width);
        text_draw_aligned_id(font_system.race_font_id, player_ranking.order[row_idx] + 162, rect, render_context.race_ordering.text_ot, result_screen_state.secondary_color, 2);
        rect[0] = (uint16)(rect[0] + column_width);
        row_status = display_profile->result_status;
        if (row_status == 250 || row_status == 255 || row_status == 254)
            text_draw_aligned_id(font_system.race_font_id, row_status == 254 ? 28 : 29, rect, render_context.race_ordering.text_ot, result_screen_state.secondary_color, 2);
        else
            draw_time(display_profile->result_ticks, 2, rect[0] | (uint32)rect[1] << 16, rect[2] | (uint32)rect[3] << 16, result_screen_state.secondary_color);
        has_next_row = row_idx + 1 < (uint32)game_options.active_player + 1;
    }
    return has_next_row;
}

static uint32 draw_integer(sint32 number, uint32 mode, uint32 position, uint32 dimensions)
{
    uint8 text[128];
    uint16 rect[4];
    FUNCTION_MARKER(0x800C836C, "RASHCDG.BIN");
    rect[0] = (uint16)position;
    rect[1] = (uint16)(position >> 16);
    rect[2] = (uint16)dimensions;
    rect[3] = (uint16)(dimensions >> 16);
    snprintf((char *)text, sizeof(text), result_format_integer, number);
    return font_draw_aligned(font_system.race_font_id, text, rect, render_context.race_ordering.text_ot, 0x505A50, mode);
}

static uint32 draw_versus(uint32 order[3], uint32 position, uint32 dimensions)
{
    uint16 rect[4], columns[2][4];
    uint8 text[128];
    uint32 stats[2][2][3];
    RIDER_ACTOR *actor;
    RIDER_ACTOR *actors[2];
    uint32 identity;
    uint32 index;
    uint32 player;
    uint32 kind;
    uint32 metric;
    RIDER_STATE *flags;
    uint32 row, cooperative;
    sint32 step = (sint16)dimensions / 3;
    sint32 height = (sint16)(dimensions >> 16) / 2;
    FUNCTION_MARKER(0x800C79D4, "RASHCDG.BIN");
    rect[0] = (uint16)position;
    rect[1] = (uint16)(position >> 16);
    rect[1] = (uint16)(rect[1] + 15);
    rect[2] = (uint16)dimensions;
    rect[3] = (uint16)(dimensions >> 16);
    draw_headings(rect[0] | (uint32)rect[1] << 16, dimensions);
    for (index = 0; index < 3; ++index)
    {
        identity = order[index];
        if (identity == 224)
            continue;
        XASSERT(actor_pool_state[0].allocation.reservation && identity < actor_pool_state[0].capacity && identity < RIDER_ACTOR_LIMIT);

        actor = &rider_actors[identity];
        if (actor->motion.descriptor.state.tag < cur_session->player_count)
            player_profile_set_result(actor, identity);
    }
    XASSERT(actor_pool_state[0].allocation.reservation && actor_pool_state[0].capacity > 0);

    actors[0] = rider_actors;
    player_profile_set_result(actors[0], 0);
    XASSERT(actor_pool_state[0].allocation.reservation && actor_pool_state[0].capacity > 1);

    actors[1] = actors[0] + 1;
    player_profile_set_result(actors[1], 1);
    for (player = 0; player < 2; ++player)
    {
        columns[player][0] = (uint16)(rect[0] + 2 * step * player);
        columns[player][1] = rect[1];
        columns[player][2] = (uint16)step;
        columns[player][3] = (uint16)height;
    }
    cooperative = cur_session->race_mode & 8;
    text_draw_aligned_id(font_system.race_font_id, cooperative ? 169 : 171, columns[0], render_context.race_ordering.text_ot, 0x14506E, 0);
    text_draw_aligned_id(font_system.race_font_id, cooperative ? 170 : 172, columns[1], render_context.race_ordering.text_ot, 0x14506E, 1);
    for (kind = 0; kind < 2; ++kind)
    {
        for (metric = 0; metric < 3; ++metric)
        {
            for (player = 0; player < 2; ++player)
            {
                stats[player][kind][metric] = (metric == 0 ? player_profiles[player].statistics[kind].hit_count : metric == 1 ? player_profiles[player].statistics[kind].knockdowns : player_profiles[player].statistics[kind].item_transfers);
                if (cooperative)
                    stats[player][kind][metric] += (metric == 0 ? player_profiles[player + 2].statistics[kind].hit_count : metric == 1 ? player_profiles[player + 2].statistics[kind].knockdowns : player_profiles[player + 2].statistics[kind].item_transfers);
            }
        }
    }
    for (row = 0; row < 2; ++row)
    {
        rect[1] = (uint16)(rect[1] + 15);
        columns[0][1] = rect[1];
        columns[1][1] = rect[1];
        text_draw_aligned_id(font_system.race_font_id, 173 + row, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
        for (player = 0; player < 2; ++player)
        {
            flags = actors[player]->descriptor;
            if ((uint8)(flags->rank + 2) < 2)
                text_draw_aligned_id(font_system.race_font_id, flags->rank - 226, columns[player], render_context.race_ordering.text_ot, 0x505A50, 2);
            else if (!row)
                draw_integer(flags->rank, 2, columns[player][0] | (uint32)columns[player][1] << 16, columns[player][2] | (uint32)columns[player][3] << 16);
            else
                draw_time(flags->finish_ticks, 2, columns[player][0] | (uint32)columns[player][1] << 16, columns[player][2] | (uint32)columns[player][3] << 16, 0x505A50);
        }
    }
    for (row = 0; row < 3; ++row)
    {
        rect[1] = (uint16)(rect[1] + 15);
        columns[0][1] = rect[1];
        columns[1][1] = rect[1];
        text_draw_aligned_id(font_system.race_font_id, 175 + row, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
        for (player = 0; player < 2; ++player)
        {
            snprintf((char *)text, sizeof(text), result_format_ratio, (sint32)stats[player][0][row], (sint32)stats[player][1][row]);
            font_draw_aligned(font_system.race_font_id, text, columns[player], render_context.race_ordering.text_ot, 0x505A50, 2);
        }
    }
    rect[1] = (uint16)(rect[1] + 30);
    columns[0][1] = rect[1];
    columns[1][1] = rect[1];
    text_draw_aligned_id(font_system.race_font_id, 178, rect, render_context.race_ordering.text_ot, 0x14506E, 2);
    if (result_screen_state.first_frame)
    {
        if ((uint8)(actors[0]->descriptor->rank + 2) < 2)
        {
            if ((uint32)actors[1]->descriptor->rank < 247)
                player_profiles[1].result_counter = (uint8)(player_profiles[1].result_counter + 1);
        }
        else
        {
            if ((uint32)actors[0]->descriptor->rank < (uint32)actors[1]->descriptor->rank)
                player_profiles[0].result_counter = (uint8)(player_profiles[0].result_counter + 1);
            else if ((uint8)(actors[1]->descriptor->rank + 2) >= 2 && (uint32)actors[1]->descriptor->rank < (uint32)actors[0]->descriptor->rank)
                player_profiles[1].result_counter = (uint8)(player_profiles[1].result_counter + 1);
        }
    }
    draw_integer(((sint8)player_profiles[0].result_counter), 2, columns[0][0] | (uint32)columns[0][1] << 16, columns[0][2] | (uint32)columns[0][3] << 16);
    draw_integer(((sint8)player_profiles[1].result_counter), 2, columns[1][0] | (uint32)columns[1][1] << 16, columns[1][2] | (uint32)columns[1][3] << 16);
    result_screen_state.quit_requested = (uint8)0;
    return 0x80060000;
}

uint32 result_screen_begin(void)
{
    FUNCTION_MARKER(0x80063C00, "RASHCDI.BIN");
    render_context.race_ordering.text_ot = NULL;
    result_screen_state.first_frame = (uint8)1;
    result_screen_state.record_status = (uint8)0;
    return 0x80060000;
}
