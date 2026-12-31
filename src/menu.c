#include "hd.h"
#include "online.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#include "menu.h"
#include "audio.h"
#include "menu_entries.h"
#include "save.h"
#include "session.h"
#include "xport.h"
#include "common.h"
#include "runtime.h"
#include "menu_render.h"
#include "render.h"
#include "video.h"
#include "menu_assets.h"
#include "psx.h"
#include "resource_io.h"
#include "menu_input.h"
#include "actors.h"
#include "font.h"
#include "input.h"
#include "race.h"
#include "race_hud.h"

/* F80080274: original menu loop. Callee return registers are all discarded. */

static uint32 menu_init(void);
static void menu_finish_iteration(void);
static uint32 menu_run(void);

MENU_FRAME_STATE menu_frame_state;

static void menu_init_display(void)
{
    RENDER_CONTEXT *context;
    uint32 *ordering_table;

    FUNCTION_MARKER(0x800805C8, "RASHCDF.BIN");
    cur_render_context->disp_idx = (uint8)0;
    cur_render_context->draw_idx = (uint8)1;
    cur_render_context->startup_latch = (uint8)0;
    cur_render_context->ready = (uint8)1;
    context = cur_render_context;
    context->packet_cursor = context->packet_storage;
    screen_clear();
    render_set_viewport(0, 0, 512, 240);
    render_set_background(1, 0, 0, 0);
    render_clear_ready();
    render_wait_ready();
    vblank_begin_menu();
    SetDispMask(1);
    packet_queue_rewind();
    menu_draw_state.present_no = 0;
    menu_draw_state.buffer_idx = 0;
    XASSERT(render_context.ordering_tables);

    menu_draw_state.primary_ot = render_context.ordering_tables->menu_primary[0];
    gpu_clear_ot(menu_draw_state.primary_ot, 72);
    ordering_table = render_context.ordering_tables->menu_secondary[menu_draw_state.buffer_idx];
    menu_draw_state.secondary_ot = ordering_table;
    gpu_clear_ot(ordering_table, 72);
}

static uint32 menu_prepare_runtime(void)
{
    FUNCTION_MARKER(0x80080544, "RASHCDF.BIN");
    cur_session->pad_count = 4;
    menu_init_display();
    resource_image_cache_reset();
    font_init_menu();
    resource_choices_bind_roots();
    session_reset_timing();
    pad_input_set_mode(&pad_sampled[0], 0);
    pad_input_set_mode(&pad_sampled[1], 0);
    resource_decoder_enable(1);
    resource_decode_queues.before_draw.count = 0;
    resource_decode_queues.after_draw.count = 0;
    return menu_resources_init();
}

static uint32 menu_release_runtime(void)
{
    FUNCTION_MARKER(0x80080220, "RASHCDF.BIN");
    menu_assets_release_all();
    font_release_menu();
    resource_decoder_shutdown();
    vblank_begin_game();
    render_set_viewport(0, 0, 384, 240);
    return loading_bar_begin(1);
}

static void menu_apply_race(void)
{
#if USE_NET
    if (online_active())
    {
        session_init_startup_defaults();
        online_apply_options();
        cur_session->mode = 1;
        runtime_reset_frame_sample();
        random_seed(0);
    }
#endif
    race_setup_apply_menu();
#if USE_NET
    if (online_active() && game_options.mode == 4)
    {
        cur_session->player_count = 2;
        player_profiles[1].vehicle_variant = 2;
    }
#endif
}

uint32 menu_run_startup(void)
{
    FUNCTION_MARKER(0x8007FEDC, "RASHCDF.BIN");
    session_init_startup_defaults();
    game_settings_reset();
    game_settings_set_defaults();
    menu_prepare_runtime();
    menu_init();
#ifndef AP_WEB
    menu_reset_hierarchy(0);
#else
    menu_reset_hierarchy(1);
#endif
    menu_reset_choices();
    if (!online_active())
        menu_run();
    menu_apply_race();
    return menu_release_runtime();
}

static uint32 menu_init(void)
{
    uint32 random;
    uint32 attempt;
    uint32 index;
    FUNCTION_MARKER(0x800665E8, "RASHCDF.BIN");
    menu_selection_state.cur_id = (uint16)0;
    menu_frame_state.idle_ticks = 0;
    menu_frame_state.transition_ticks = 0;
    menu_options_state.leaderboard_course = (uint8)56;
    menu_selection_state.next_id = (uint16)0;
    menu_video_state.flags = (uint16)0;
    menu_navigation_state.actions = (uint8)0;
    menu_draw_state.layer = (uint8)0;
    menu_video_state.transition_delay = (uint8)0;
    resource_selection_state.previous_option = 0;
    resource_selection_state.current_option = 0;
    menu_selection_state.current_entry = 0;
    menu_selection_state.previous_entry = 0;
    resource_selection_state.current_root = 0;
    menu_navigation_state.player = (uint8)0;
    random = runtime_frame_sample() & 255;
    random_seed((3305 * random) >> 6);
    for (attempt = 0; attempt < 200; ++attempt)
    {
        random = random_next() % 18;
        menu_music_state.selected_track = (uint8)random;
        if (audio_preferences.music_enabled[random])
            break;
    }

    menu_asset_loader.shared_subtype[0] = (uint8)0xFF;
    menu_asset_loader.shared_subtype[1] = (uint8)0xFF;
    menu_result_message.detail_image = 300;
    menu_result_message.outcome_image = 300;
    menu_music_state.resource_active = (uint8)0;
    menu_music_state.play_issued = (uint8)0;
    menu_options_state.choice_only = (uint8)0;
    menu_music_state.preview_enabled = (uint8)0;
    menu_result_message.text_id = (uint16)0;
    memset(menu_statistics.interactions, 0, sizeof(menu_statistics.interactions));
    menu_statistics.interaction_ticks = 0;
    memset(menu_statistics.winnings_display, 0, sizeof(menu_statistics.winnings_display));
    menu_statistics.winnings_ticks = 0;
    menu_statistics.event_round = 0;
    menu_statistics.placements[0] = 0;
    menu_statistics.placements[1] = 0;

    menu_statistics.career_ticks = (uint8)0;
    if (!menu_asset_loader.shared_data)
    {
        menu_asset_loader.shared_data = malloc(MENU_SHARED_ASSET_BYTES);
        XASSERT(menu_asset_loader.shared_data);
    }
    menu_asset_loader.alloc_cursor = menu_asset_loader.shared_data;
    menu_asset_loader.alloc_remaining = MENU_SHARED_ASSET_BYTES;
    for (index = 0; index < 3; ++index)
    {
        menu_stat_panel_state.displayed[2 - index] = 0;
    }

    menu_callbacks_init_input();
    return menu_callbacks_init_draw();
}

static void menu_present(void)
{
    FUNCTION_MARKER(0x800803FC, "RASHCDF.BIN");
    uint32 sequence, index;
    uint32 *ot;
    hd_ui_observe(menu_draw_state.primary_ot + 71);
    DrawOTag(menu_draw_state.primary_ot + 71);
    sequence = menu_draw_state.present_no + 1;
    index = sequence & 1;
    XASSERT(render_context.ordering_tables);

    ot = render_context.ordering_tables->menu_primary[index];
    menu_draw_state.present_no = sequence;
    menu_draw_state.primary_ot = ot;
    menu_draw_state.buffer_idx = index;
    menu_draw_state.secondary_ot = render_context.ordering_tables->menu_secondary[index]; /* JAL delay slot */
    gpu_clear_ot(ot, 72);
    gpu_clear_ot(menu_draw_state.secondary_ot, 72);
}

static void menu_render_frame(void)
{
    FUNCTION_MARKER(0x80066C34, "RASHCDF.BIN");
    uint32 index;
    MENU_HEADER *menu;
    uint32 flags;
    const sint16 *resource;
    MENU_UPDATE_FN fn;
    menu_selection_state.walk_id = ((uint16)0);
    do
    {
        index = ((sint16)menu_selection_state.walk_id);
        if (index != ((uint32)(sint16)menu_selection_state.cur_id))
        {
            menu = menu_headers[index];
            if (menu->phase)
            {
                fn = menu_callbacks.prepare[index];
                if (fn)
                    (void)fn(menu);
                else
                    menu->phase = ((uint16)0);
            }
            else
            {
                flags = menu->flags;
                if (flags & 2)
                {
                    fn = menu_callbacks.draw[index];
                    if (fn)
                        (void)fn(menu);
                }
                else if (flags & 4)
                {
                    resource = menu_asset_loader.lists[menu->kind];
                    menu->flags = ((uint16)(flags & 0xfffb));
                    menu_assets_release(resource);
                }
            }
        }
        menu_selection_state.walk_id = ((uint16)(menu_selection_state.walk_id + 1));
    } while (((sint32)((uint32)(sint16)menu_selection_state.walk_id)) < 59);
    index = ((sint16)menu_selection_state.cur_id);
    menu_selection_state.walk_id = ((uint16)index);
    menu = menu_headers[index];
    flags = menu->flags;
    if (!(flags & 4))
    {
        resource = menu_asset_loader.lists[menu->kind];
        if (resource && menu_assets_acquire(resource, flags >> 14 & 1))
            menu->flags = ((uint16)(menu->flags | 4));
    }
    if (!menu_asset_loader.shared_loaded)
    {
        flags = menu->flags;
        if (flags & 0x1000 && menu_assets_acquire(menu_shared_asset_ids, flags >> 13 & 1))
            menu_asset_loader.shared_loaded = 1;
    }
    index = ((sint16)menu_selection_state.cur_id);
    menu_selection_state.walk_id = ((uint16)index);
    menu = menu_headers[index];
    if (menu->phase)
    {
        if (menu->flags & 0x8000)
        {
            read_jobs_wait(2);
            menu_frame_state.idle_ticks = 0;
        }
        fn = menu_callbacks.prepare[((uint32)(sint16)menu_selection_state.walk_id)];
        if (fn)
            (void)fn(menu);
        else
            menu->phase = ((uint16)0);
    }
    else if (menu->flags & 2)
    {
        fn = menu_callbacks.draw[index];
        if (fn)
            (void)fn(menu);
    }
}

#if USE_NET
enum
{
    MULTIPLAYER_MENU = 29,
    FIRST_CHOICE = 2,
    SECOND_CHOICE = 3
};

static enum
{
    MULTIPLAYER_SPLIT,
    MULTIPLAYER_ROOT,
    MULTIPLAYER_ONLINE
} multiplayer_page;

const char *menu_multiplayer_label(const MENU_HEADER *menu, const MENU_ENTRY *entry)
{
    if (menu->kind == 30 && multiplayer_page == MULTIPLAYER_ONLINE)
    {
        if (entry == menu->entries + 3 || entry == menu->entries + 4)
            return "";
        if (entry->kind == 9)
            return entry->rect_label->label_id == 1548 ? ": Back" : ": Select";
    }
    if (menu->kind != MULTIPLAYER_MENU || multiplayer_page == MULTIPLAYER_SPLIT)
        return NULL;
    if (multiplayer_page == MULTIPLAYER_ONLINE && online_ui_caption())
        return online_ui_caption();
    if (entry->kind == 9)
    {
        if (entry->rect_label->label_id == 1548)
            return ": Back";
        return NULL;
    }
    if (multiplayer_page == MULTIPLAYER_ONLINE)
        return NULL;
    if (entry == menu->entries + FIRST_CHOICE)
        return "Online";
    if (entry == menu->entries + SECOND_CHOICE)
        return "Split Screen";
    return "";
}

const char *menu_multiplayer_help(const MENU_HEADER *menu)
{
    if (menu->kind != MULTIPLAYER_MENU || multiplayer_page == MULTIPLAYER_SPLIT)
        return NULL;
    if (multiplayer_page == MULTIPLAYER_ONLINE)
    {
        if (online_ui_mode_row() == 3)
            return "Two sidecars race head to head with computer passengers.";
        if (online_ui_mode_row() == 4)
            return "Set the fastest time. Both riders race together without traffic.";
        return NULL;
    }
    return menu->selected == SECOND_CHOICE ? "Two riders, two controllers." : "Race another rider online.";
}

static uint32 menu_multiplayer_input(MENU_HEADER *menu)
{
    if (multiplayer_page == MULTIPLAYER_ONLINE)
    {
        menu_frame_state.idle_ticks = 0;
        if (!online_ui_input())
            multiplayer_page = MULTIPLAYER_ROOT;
        menu->selected = FIRST_CHOICE + online_ui_mode_row();
        return 2;
    }
    uint32 player;
    for (player = 0; player < 2; ++player)
    {
        const PAD_BUTTON *buttons = pad_latched[player].buttons;
        if ((sint8)buttons[6].event <= 0 && (multiplayer_page == MULTIPLAYER_SPLIT || (sint8)buttons[5].event <= 0))
            continue;
        frontend_audio_play_effect(3);
        if (multiplayer_page == MULTIPLAYER_ROOT)
        {
            menu_selection_state.next_id = (uint16)menu_routes.back[MULTIPLAYER_MENU];
            menu_navigation_state.actions = 4;
            return 1;
        }
        menu->selected = SECOND_CHOICE;
        multiplayer_page = MULTIPLAYER_ROOT;
        return 2;
    }
    if (multiplayer_page == MULTIPLAYER_SPLIT)
        return menu_input_default(menu);
    for (player = 0; player < 2; ++player)
    {
        const PAD_BUTTON *buttons = pad_latched[player].buttons;
        if (buttons[2].event || buttons[3].event)
        {
            menu->selected = menu->selected == FIRST_CHOICE ? SECOND_CHOICE : FIRST_CHOICE;
            frontend_audio_play_effect(0);
            return 2;
        }
        if ((sint8)buttons[7].event > 0)
        {
            frontend_audio_play_effect(2);
            multiplayer_page = menu->selected == FIRST_CHOICE ? MULTIPLAYER_ONLINE : MULTIPLAYER_SPLIT;
            if (multiplayer_page == MULTIPLAYER_ONLINE)
                online_ui_begin();
            menu->selected = FIRST_CHOICE;
            return 2;
        }
    }
    return 0;
}
#endif

static uint32 menu_prepare_iteration(void)
{
    uint32 sequence;
    RENDER_CONTEXT *ctx;
    uint32 tick;
    pad_process_input();
    render_update_timing();
    sequence = packet_queue.submit_idx;
    ctx = cur_render_context;
    sequence ^= 1;
    packet_queue.submit_idx = sequence;
    packet_queue.scan_idx = sequence;
    tick = packet_queue.frame_no;
    XASSERT(sequence < PACKET_SLOT_COUNT);

    packet_queue.slots[sequence].frame_no = tick;
    packet_queue.slots[sequence].mark_offset = (sint32)(ctx->packet_cursor - ctx->packet_storage) - 60;
    menu_update();
    menu_render_frame();
    if (menu_video_state.transition_delay > 0 && menu_video_state.transition_delay < 128)
        menu_video_state.transition_delay = (uint8)(menu_video_state.transition_delay - 1);
    else
    {
        render_clear_ready();
        return 1;
    }
    return 0;
}

static void menu_iteration(void)
{
    if (menu_prepare_iteration())
    {
        render_wait_ready();
        menu_frame_state.present_ticks = 0;
    }
    menu_finish_iteration();
}

static void menu_finish_iteration(void)
{
    uint32 count;
    count = resource_decode_queues.before_draw.count;
    if (count)
        resource_decode_dispatch(resource_decode_queues.before_draw.jobs, count);
    hd_ui_observe(menu_draw_state.secondary_ot + 71);
    DrawOTag(menu_draw_state.secondary_ot + 71);
    menu_finish_transition();
    DrawSync(0);
    count = resource_decode_queues.after_draw.count;
    if (count)
        resource_decode_dispatch(resource_decode_queues.after_draw.jobs, count);
    menu_fmv_present();
    menu_assets_release_deferred();
    resource_decode_queues.before_draw.count = 0;
    resource_decode_queues.after_draw.count = 0;
    menu_present();
}

static uint32 menu_run(void)
{
    FUNCTION_MARKER(0x80080274, "RASHCDF.BIN");
    runtime_loop_begin(2);
    while (cur_session->mode == 2)
    {
        uint32 step, steps, fields_per_step;
        if (!runtime_frame())
        {
            runtime_loop_end();
            return 0;
        }
#if USE_NET
        online_ui_frame();
#endif
        fields_per_step = menu_video_state.transition_delay > 0 && menu_video_state.transition_delay < 128 ? 1 : (menu_video_state.flags & 1 ? 4 : 2);
        steps = runtime_logic_steps(fields_per_step);
        for (step = 0; step < steps && cur_session->mode == 2; ++step)
        {
            runtime_logic_begin_step();
            menu_iteration();
            if (!runtime_logic_end_step())
                break;
            if (fields_per_step != (menu_video_state.transition_delay > 0 && menu_video_state.transition_delay < 128 ? 1u : (menu_video_state.flags & 1 ? 4u : 2u)))
                break;
        }
        if (!runtime_present())
        {
            runtime_loop_end();
            return 0;
        }
    }
    runtime_loop_end();
    return 2;
}

uint32 menu_run_session(void)
{
    sint32 menu, linked;
    uint32 next;
    FUNCTION_MARKER(0x8007FF4C, "RASHCDF.BIN");
    menu_prepare_runtime();
    menu_init();
#if USE_NET
    if (online_ui_resuming())
    {
        multiplayer_page = MULTIPLAYER_ONLINE;
        menu = MULTIPLAYER_MENU;
    }
    else
#endif
        if (session_state.race_control.demo_mode)
    {
        game_options.demo_menu = (uint8)(game_options.demo_menu + 1);
        if (((sint8)game_options.demo_menu) >= 38)
            game_options.demo_menu = (uint8)32;
        race_setup_restore_after_demo();
        menu = ((sint8)game_options.return_menu);
    }
    else
    {
        game_options.flags = (uint8)(game_options.flags & 0xC7);
        game_options.session_setting = game_options.saved_session_setting;
        switch (game_options.mode)
        {
            case 1:
                game_options.changed = (uint8)1;
                menu = game_progress_apply_tour_result();
                break;
            case 4:
                menu_selection_state.time_trial_complete = (uint8)0;
                if (game_options.turn_complete)
                {
                    menu_selection_state.time_trial_complete = (uint8)1;
                    menu_selection_state.return_id = (uint16)24;
                    if (leaderboard_qualifies(((sint8)game_options.course_id), player_profiles[0].result_ticks))
                    {
                        game_options.changed = (uint8)1;
                        menu = 52;
                    }
                    else
                    {
                        menu = 24;
                        menu_reset_time_trial_setup(24);
                    }
                }
                else
                {
                    next = game_options.active_player + 1 & 255;
                    menu_selection_state.next_player = (uint8)next;
                    menu = next < game_options.player_count ? 40 : 38;
                    menu_selection_state.time_trial_complete = (uint8)(next >= game_options.player_count);
                    menu_selection_state.return_id = (uint16)menu;
                    if (leaderboard_qualifies(((sint8)game_options.course_id), player_profiles[game_options.active_player].result_ticks))
                    {
                        game_options.changed = (uint8)1;
                        menu = 52;
                    }
                    else if (menu_selection_state.time_trial_complete)
                        menu_reset_time_trial_setup(38);
                }
                break;
            case 8:
                game_options.changed = (uint8)1;
                menu = game_progress_apply_course_result();
                break;
            case 16:
                menu = 30;
                break;
            case 17:
                menu = 32;
                break;
            case 24:
                menu = 34;
                break;
            case 32:
                game_options.changed = (uint8)1;
                menu = game_progress_apply_race_result();
                break;
            default:
                menu = 4;
                break;
        }
    }
    resource_choices_sync_from_settings();
    menu_reset_hierarchy((sint16)menu);
    linked = ((sint16)menu_headers[(uint32)menu]->parent);
    while (linked != -1)
    {
        menu_open(linked);
        linked = ((sint16)menu_headers[(uint32)linked]->parent);
    }
    menu_run();
    menu_apply_race();
    return menu_release_runtime();
}

/* Shared predicate follows the same ordered MIPS block in both functions.
 * IDA's unsigned byte for the player index is wrong: MIPS uses LB. The
 * resource mode is loaded once by the caller, before scanning entries. */
MENU_NAVIGATION_STATE menu_navigation_state;

uint32 menu_find_choice_entry(MENU_HEADER *menu, uint32 subtype)
{
    FUNCTION_MARKER(0x8006C700, "RASHCDF.BIN");
    sint32 count = ((sint16)menu->count), wanted = ((sint16)subtype), i;
    MENU_ENTRY *entry;
    if (count <= 0)
        return 0xffffffff;
    entry = menu->entries;
    for (i = 0; i < count; ++i, entry += 1)
    {
        sint32 type = ((sint16)entry->kind);
        if (type >= 12 && type < 14 && entry->choice_label->selector == wanted)
            return i;
    }
    return 0xffffffff;
}

uint32 menu_find_default_entry(MENU_HEADER *menu)
{
    FUNCTION_MARKER(0x80080A70, "RASHCDF.BIN");
    MENU_ENTRY *list = menu->entries;
    uint32 count;
    uint32 index;
    if (!list)
        return 0;
    count = menu->count;
    if (!count || count >= 32768)
        return 0;
    for (index = 0; index < count; ++index, list += 1)
    {
        if (list->flags & 0x1000)
            return index;
    }
    return 0;
}

uint32 menu_find_first_entry(MENU_HEADER *menu)
{
    FUNCTION_MARKER(0x80080ACC, "RASHCDF.BIN");
    MENU_ENTRY *list = menu->entries;
    uint32 count;
    uint32 mode;
    uint32 index;
    if (!list)
        return 0;
    count = menu->count;
    if (!count || count >= 32768)
        return 0;
    mode = game_options.mode;
    for (index = 0; index < count; ++index, list += 1)
    {
        if ((uint32)list->kind != 12 && (uint32)list->kind != 13 && (uint32)list->kind != 17)
            continue;
        if (list->navigation_flags & 0x40000000 && (uint32)pad_ports[0].type >> 4 != 8)
            continue;
        if (list->navigation_flags & 0x02000000 && pad_actuators[((uint32)(sint8)menu_navigation_state.player)].phase != 1)
            continue;
        if (list->navigation_flags & 0x10000000 && !game_options.option_latch)
            continue;
        if (list->navigation_flags & 0x08000000 && mode != 4)
            continue;
        if (list->navigation_flags & 0x04000000 && mode == 4)
            continue;
        return index;
    }
    return 0;
}

static int selectable(MENU_ENTRY *entry, uint32 mode)
{
    if ((uint32)entry->kind != 12 && (uint32)entry->kind != 13 && (uint32)entry->kind != 17 || entry->navigation_flags & 0x40000000 && pad_ports[0].type >> 4 != 8)
        return 0;
    if (entry->navigation_flags & 0x02000000)
    {
        if (pad_actuators[(uint32)((uint32)menu_navigation_state.player < 128 ? (sint32)(uint32)menu_navigation_state.player : (sint32)(uint32)menu_navigation_state.player - 256)].phase != 1)
            return 0;
    }
    if (entry->navigation_flags & 0x10000000 && !game_options.option_latch || entry->navigation_flags & 0x08000000 && mode != 4 || entry->navigation_flags & 0x04000000 && mode == 4)
        return 0;
    return 1;
}

/* F:8006C3A4, 436 bytes. The 0x7fff sentinel resets selection before
 * comparison, so it reports the unchanged-selection sound for index zero.
 * The selected halfword is stored AFTER the sound call, as in the original. */
uint32 menu_select_next_entry(MENU_HEADER *menu)
{
    FUNCTION_MARKER(0x8006C3A4, "RASHCDF.BIN");
    sint32 prev_entry = ((sint16)menu->selected), next_entry = prev_entry + 1;
    uint32 sound_handle, event = 4;
    if (prev_entry == 0x7fff)
    {
        menu->selected = (uint16)0;
        next_entry = 0;
    }
    else if (next_entry >= ((sint16)menu->count))
        next_entry = 0;
    prev_entry = ((sint16)menu->selected);
    if (next_entry != prev_entry)
    {
        uint32 mode = game_options.mode;
        sint32 offset = next_entry;
        do
        {
            if (selectable(menu->entries + ((sint32)((uint32)offset)), mode))
                break;
            ++next_entry;
            offset = (uint32)offset + 1;
            if (next_entry >= ((sint16)menu->count))
            {
                next_entry = 0;
                offset = 0;
            }
        } while (next_entry != prev_entry);
        event = next_entry == ((sint16)menu->selected) ? 4 : 0;
    }
    sound_handle = frontend_audio_play_effect(event);
    menu->selected = (uint16)next_entry;
    return sound_handle;
}

/* F:8006C558, 424 bytes. Unlike the forward scan, the sentinel resets to
 * zero and then decrements/wraps, selecting the last eligible entry. */
uint32 menu_select_prev_entry(MENU_HEADER *menu)
{
    FUNCTION_MARKER(0x8006C558, "RASHCDF.BIN");
    sint32 prev_entry = ((sint16)menu->selected), next_entry = prev_entry - 1;
    uint32 sound_handle, event = 4;
    if (prev_entry == 0x7fff)
    {
        menu->selected = (uint16)0;
        prev_entry = ((sint16)menu->selected);
        next_entry = prev_entry - 1;
    }
    if (next_entry < 0)
        next_entry = ((sint16)menu->count) - 1;
    if (next_entry != prev_entry)
    {
        uint32 mode = game_options.mode;
        do
        {
            if (selectable((menu->entries + ((sint32)((uint32)next_entry))), mode))
                break;
            --next_entry;
            if (next_entry < 0)
                next_entry = ((sint16)menu->count) - 1;
        } while (next_entry != prev_entry);
        event = next_entry == ((sint16)menu->selected) ? 4 : 0;
    }
    sound_handle = frontend_audio_play_effect(event);
    menu->selected = (uint16)next_entry;
    return sound_handle;
}

/* Menu hierarchy transition. Original flags, parent order and reloads retained. */

MENU_SELECTION_STATE menu_selection_state;

uint32 menu_open(uint32 id)
{
    MENU_HEADER *const *menu_slot;
    MENU_HEADER *menu;

    FUNCTION_MARKER(0x800809A8, "RASHCDF.BIN");
    menu_slot = menu_headers + id;
    menu = *menu_slot;
    menu->flags = (uint16)(menu->flags | 3);
    menu = *menu_slot;
    menu->phase = (uint16)0x7FFF;
    return 0x7FFF;
}

uint32 menu_reset_hierarchy(sint16 id)
{
    MENU_HEADER *const *menu_table;
    uint32 index;
    MENU_HEADER *menu;
    MENU_HEADER *const *menu_slot;

    FUNCTION_MARKER(0x800809E0, "RASHCDF.BIN");
    menu_table = menu_headers;
    for (index = 0; index < 59; ++index)
    {
        menu_slot = menu_table + index;
        menu = *menu_slot;
        menu->flags = (uint16)(menu->flags & 0xFF00);
        menu = *menu_slot;
        menu->phase = (uint16)0;
    }
    menu_selection_state.cur_id = id;
    menu_selection_state.next_id = id;
    menu = menu_headers[((uint32)((sint32)id))];
    menu_selection_state.current_menu = menu;
    return menu_open(id);
}

static uint32 menu_reset_entry_selections(void)
{
    uint32 index;
    MENU_HEADER *menu;
    uint32 selection;

    FUNCTION_MARKER(0x80080C50, "RASHCDF.BIN");
    for (index = 0; index < 59; ++index)
    {
        menu = menu_headers[index];
        menu_selection_state.current_menu = menu;
        if (menu)
        {
            selection = menu_find_default_entry(menu);
            menu = menu_selection_state.current_menu;
            menu->selected = (uint16)selection;
        }
    }
    return 0;
}

uint32 menu_reset_choices(void)
{
    uint8 saved_track;
    uint32 availability_status;

    FUNCTION_MARKER(0x80080C04, "RASHCDF.BIN");
    saved_track = menu_music_state.selected_track;
    menu_reset_entry_selections();
    resource_choices_set_mode_mask(0);
    availability_status = resource_choices_apply_available();
    menu_music_state.selected_track = saved_track;
    return availability_status;
}

static uint32 menu_apply_transition(void)
{
    MENU_HEADER *const *menu_table;

    FUNCTION_MARKER(0x80066EF8, "RASHCDF.BIN");
    uint32 current = ((sint16)menu_selection_state.cur_id);
    uint32 next = ((sint16)menu_selection_state.next_id);
    uint32 shared = 0;
    MENU_HEADER *menu;
    MENU_HEADER *ancestor;
    if (current == next)
        return next;
    menu_frame_state.idle_ticks = 0;
    menu_frame_state.transition_ticks = 0;
    if (current != 0xffffffff)
    {
        menu_table = menu_headers;
        do
        {
            next = ((sint16)menu_selection_state.next_id);
            menu = menu_table[current];
            while (next != 0xffffffff)
            {
                ancestor = menu_table[next];
                if (current == next)
                {
                    shared = 1;
                    break;
                }
                next = ((sint16)ancestor->parent);
            }
            if (!shared)
            {
                menu->flags = ((uint16)(menu->flags & 0xfffc));
                if (!menu->phase)
                    menu->phase = ((uint16)0x7ffe);
            }
            current = ((sint16)menu->parent);
        } while (current != 0xffffffff);
    }
    menu = menu_headers[((uint32)(sint16)menu_selection_state.next_id)];
    if (!(menu->flags & 3) && !menu->phase)
        menu->phase = ((uint16)0x7fff);
    current = ((sint16)menu_selection_state.cur_id);
    if (current == 4)
    {
        game_options.saved_menu = ((uint8)current);
        current = ((sint16)menu_selection_state.cur_id);
    }
    if (((sint32)current) >= 5 && (((sint32)current) < 8 || current == 29))
        menu_reset_race_setup(((sint16)menu_selection_state.next_id));
    if ((uint32)menu_selection_state.cur_id == 4)
    {
        menu = menu_headers[((uint32)(sint16)menu_selection_state.next_id)];
        uint32 default_entry = menu_find_default_entry(menu);
        menu = menu_headers[((uint32)(sint16)menu_selection_state.next_id)];
        menu->selected = ((uint16)default_entry);
    }
    next = menu_selection_state.next_id;
#if USE_NET
    if (next == MULTIPLAYER_MENU && !(current == 30 && multiplayer_page == MULTIPLAYER_ONLINE))
        multiplayer_page = current == 4 ? MULTIPLAYER_ROOT : MULTIPLAYER_SPLIT;
#endif
    menu_table = menu_headers;
    menu_selection_state.cur_id = ((uint16)next);
    menu = menu_table[((next < 32768) ? next : (next | 0xffff0000))];
    uint32 active_flags = menu->flags | 3;
    menu_selection_state.current_menu = menu;
    menu->flags = ((uint16)active_flags);
    return active_flags;
}

uint32 menu_finish_transition(void)
{
    FUNCTION_MARKER(0x8006711C, "RASHCDF.BIN");
    menu_selection_state.previous_entry = menu_selection_state.current_entry;
    if ((uint32)menu_selection_state.cur_id == 5 || (uint32)menu_selection_state.cur_id == 29)
    {
        game_options.changed = ((uint8)0);
        game_options.player_count = ((uint8)1);
        game_options.difficulty = ((uint8)0);
        game_progress_clear_courses();
    }
    return menu_apply_transition();
}

/* Main update hierarchy, actual zero-game-argument F800667E4 entry. */

uint32 menu_update(void)
{
    FUNCTION_MARKER(0x800667E4, "RASHCDF.BIN");
    MENU_HEADER *menu;
    MENU_ENTRY *list;
    RESOURCE_ROOT *root;
    uint32 done = 0;
    uint32 enabled;
    uint32 request = 1;
    MENU_UPDATE_FN fn;
    menu_navigation_state.actions = ((uint8)0);
    if (pad_latched[0].bits || pad_latched[1].bits)
        menu_frame_state.idle_ticks = 0;
    menu_selection_state.walk_id = menu_selection_state.cur_id;
    menu = menu_headers[((((uint32)menu_selection_state.cur_id) < 32768) ? ((uint32)menu_selection_state.cur_id) : (((uint32)menu_selection_state.cur_id) | 0xffff0000))];
    menu_selection_state.current_menu = menu;
    switch ((uint32)menu_selection_state.cur_id)
    {
        case 0:

        case 1:

        case 2:

        case 6:

        case 11:

        case 12:

        case 15:

        case 16:

        case 19:

        case 20:

        case 22:

        case 58:
            if (menu_music_state.play_issued)
            {
                frontend_audio_stop(1);
                menu_music_state.play_issued = ((uint8)0);
            }
            request = 0;
            break;

        case 3:
            request = 0;
            break;

        case 4:

        case 5:

        case 29:
            game_options.option_latch = ((uint8)0);
            break;

        case 40:
            game_options.active_player = menu_selection_state.next_player;
            break;

        default:
            break;
    }

    if (request && menu_music_state.resource_active && !menu_music_state.play_issued && !(menu_video_state.flags & 1))
    {
        frontend_audio_play(menu_music_state.selected_track);
        menu_music_state.play_issued = ((uint8)1);
    }
    if (menu_video_state.flags & 4)
        menu_video_apply_stop_request();
    menu = menu_selection_state.current_menu;
#if USE_NET
    if (menu->kind == 30 && online_ui_picker())
    {
        menu_frame_state.idle_ticks = 0;
        online_ui_pick_input(menu);
        return 4;
    }
#endif
    list = menu->entries;
    menu_selection_state.current_entry = list ? (list + ((sint32)((uint32)(sint16)menu->selected))) : 0;
    resource_select_entry(menu_selection_state.current_entry);
    root = resource_selection_state.current_root;
    if (root)
    {
        fn = menu_callbacks.resource_input[((uint32)(sint8)root->kind)];
        if (fn)
        {
            done = fn(menu_selection_state.current_menu);
        }
    }
    menu_slider_bind(menu_selection_state.current_entry);
    while (((uint32)menu_selection_state.walk_id) != 65535 && !done)
    {
        menu = menu_headers[((uint32)(sint16)menu_selection_state.walk_id)];
        fn = menu_callbacks.input[((uint32)(sint16)menu->kind)];
        menu_selection_state.current_menu = menu;
        if (fn)
        {
            done = fn(menu);
        }
        menu_selection_state.walk_id = menu_selection_state.current_menu->parent;
    }

    enabled = 0;
    if (game_options.mode == 32)
        enabled = menu_keyboard_state.unlock_flags & 1;
    if (game_options.mode == 1)
        enabled = menu_keyboard_state.unlock_flags & 2;
    if (game_options.mode == 8)
        enabled = menu_keyboard_state.unlock_flags & 4;
    if (enabled && (pad_latched[0].buttons[8].event || pad_latched[0].buttons[10].event))
    {
        uint32 left = pad_latched[0].buttons[8].event;
        game_options.event_round = ((uint8)0);
        game_options.flags = ((uint8)(game_options.flags | 24));
        game_progress_clear_courses();
        game_options.difficulty = ((uint8)(left ? (((uint32)game_options.difficulty == 2) ? 0 : (((uint32)game_options.difficulty == 4) ? 2 : 4)) : (((uint32)game_options.difficulty == 2) ? 4 : (((uint32)game_options.difficulty == 4) ? 0 : 2))));
    }
    resource_refresh_menu();
    resource_choice_set_game_mode(menu_selection_state.current_entry);
    resource_choice_apply(resource_selection_state.current_root);
    if (((sint32)menu_frame_state.idle_ticks) < 1801)
        return 4;
    if (((uint32)menu_selection_state.cur_id) == 4)
        menu_selection_state.next_id = ((uint16)58);
    return 58;
}

/* Information string descriptor selection, checked against F MIPS. */

uint32 menu_vehicle_type_label(sint32 player)
{
    FUNCTION_MARKER(0x80072A60, "RASHCDF.BIN");
    return player == 1 ? 252 : 246;
}

uint32 menu_vehicle_variant_label(sint32 player, sint32 option)
{
    FUNCTION_MARKER(0x80072A80, "RASHCDF.BIN");
    if (player == 1)
        return option == 1 ? 282 : option == 2 ? 288 : 276;
    return option == 1 ? 264 : option == 2 ? 270 : 258;
}

uint32 menu_rider_label(sint32 rider)
{
    FUNCTION_MARKER(0x80071FDC, "RASHCDF.BIN");
    return (uint32)rider < 21 ? 1005 + 3 * (uint32)rider : 0xFFFFFFFF;
}

uint32 menu_course_label(sint32 track)
{
    uint32 index = (uint32)track - 1;
    FUNCTION_MARKER(0x800720B4, "RASHCDF.BIN");
    if (((sint8)game_options.local_players) != 2)
        return 6 * index + 405;
    if ((sint32)index >= 19)
        index -= 19;
    return 6 * index + 789;
}

static MENU_INFO_TEXT *menu_info_text_set_label(MENU_INFO_TEXT *text, uint32 label_id)
{
    text->label_id = (uint16)label_id;
    return text;
}

MENU_INFO_TEXT *menu_info_text_for_selector(uint32 selector)
{
    FUNCTION_MARKER(0x80063C7C, "RASHCDF.BIN");
    MENU_ENTRY *entry;
    const RESOURCE_RECORD *record;
    uint32 label_id, viewport_mode, player_count, team_setting;
    switch (selector & 65535)
    {
        case 14:
            if ((uint32)menu_selection_state.walk_id != (uint32)menu_selection_state.cur_id)
                return 0;
            entry = menu_selection_state.current_entry;
            if (!entry || ((uint32)entry->kind) != 12)
                return 0;
            label_id = 0;
            if (menu_choice_label_kind(entry) == 1)
            {
                if ((uint32)game_options.difficulty == 1)
                    label_id = 1545;
                else if ((uint32)game_options.difficulty == 3)
                    label_id = 1546;
                else if ((uint32)game_options.difficulty == 5)
                    label_id = 1547;
            }
            if (!label_id)
                label_id = ((uint16)menu_selection_state.current_entry->choice_label->label_id) + 1;
            menu_info_text_set_label(&menu_info_texts[738], label_id);
            menu_info_texts[738].mode = 3;
            menu_info_texts[738].color = 0xA08C8C;
            return &menu_info_texts[738];
        case 32:
            viewport_mode = game_options.viewport_mode;
            if (viewport_mode != 0 && viewport_mode != 2)
                return 0;
            return menu_info_text_set_label(&menu_info_texts[737], viewport_mode == 2 ? 201 : 200);
        case 33:
            return menu_info_text_set_label(&menu_info_texts[737], (uint32)game_options.session_setting ? 6 : 7);
        case 34:
            label_id = menu_difficulty_label(((sint8)game_options.difficulty), game_options.mode);
            return menu_info_text_set_label(&menu_info_texts[732], label_id);
        case 35:
            return menu_info_text_set_label(&menu_info_texts[733], (uint32)game_options.opponents ? 6 : 7);
        case 36:
            return menu_info_text_set_label(&menu_info_texts[734], (uint32)game_options.traffic ? 6 : 7);
        case 37:
            return menu_info_text_set_label(&menu_info_texts[735], (uint32)game_options.police ? 6 : 7);
        case 38:
            player_count = game_options.player_count;
            return menu_info_text_set_label(&menu_info_texts[736], player_count >= 2 && player_count <= 6 ? player_count + 7 : 8);
        case 39:
            return menu_info_text_set_label(&menu_info_texts[737], (uint32)audio_preferences.music_enabled[menu_music_state.selected_track] ? 6 : 7);
        case 41:
        case 42:
            team_setting = ((selector & 65535) == 41 ? player_profiles[0].team_setting : player_profiles[1].team_setting);
            return menu_info_text_set_label(&menu_info_texts[737], team_setting == 1 ? 196 : team_setting == 2 ? 197 : 198);
        case 43:
            return menu_info_text_set_label(&menu_info_texts[734], (uint32)audio_preferences.sound_mode ? 184 : 183);
        case 44:
            return menu_info_text_set_label(&menu_info_texts[737], (uint32)player_profiles[((uint32)(sint8)menu_navigation_state.player)].player_option ? 6 : 7);
        case 56:
            return menu_info_text_set_label(&menu_info_texts[734], (uint32)menu_navigation_state.confirm_choice ? 4 : 5);
        default:
            record = resource_record_find_subtype(selector);
            return record ? record->text : 0;
    }
}

uint32 menu_choice_label_kind(MENU_ENTRY *entry)
{
    FUNCTION_MARKER(0x80072100, "RASHCDF.BIN");
    static const uint8 kinds[80] = {
        0, 1, 9, 9, 3, 9, 9, 9, 0, 7, 7, 1, 6, 4, 9, 1, 9, 4, 6, 2, 0, 9, 9, 9, 6, 1, 7, 9, 9, 9, 9, 9, 0, 9, 6, 4, 1, 5, 0, 9, 6, 4, 1, 5, 1, 6, 4, 0, 9, 6, 4, 9, 1, 5, 9, 0, 9, 6, 9, 2, 9, 1, 4, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 0, 9, 8, 8,
    };
    if ((uint32)entry->kind != 12 && (uint32)entry->kind != 13)
        return 0xffffffff;
    return (uint32)entry->choice_label->selector < 80 ? kinds[entry->choice_label->selector] : 9;
}

uint32 menu_difficulty_label(uint32 difficulty, uint32 game_mode)
{
    uint32 label = 1535;
    FUNCTION_MARKER(0x80071F0C, "RASHCDF.BIN");
    switch (difficulty)
    {
        case 2:
        case 3:
            label = 1536;
            break;
        case 4:
        case 5:
            label = 1537;
            break;
    }
    return label + (game_mode == 1 ? 3 : 0);
}

/* F6883C: player/mode reset, reconciled with full MIPS switch. */

uint32 menu_reset_time_trial_setup(uint32 id)
{
    uint32 index;
    PLAYER_PROFILE *profile;
    RESOURCE_ROOT *resource;
    MENU_HEADER *menu;
    FUNCTION_MARKER(0x80068688, "RASHCDF.BIN");
    game_progress_clear_courses();
    game_options.event_round = (uint8)0;
    player_profiles[0].prev_rider = (uint8)127;
    player_profiles[1].prev_rider = (uint8)127;
    game_options.flags = (uint8)48;
    game_options.progress_state = (uint8)0;
    game_options.turn_complete = (uint8)0;
    menu_selection_state.return_id = (uint16)40;
    game_options.result_page = (uint8)0;
    menu_selection_state.time_trial_complete = (uint8)0;
    for (index = 0; index < 6; ++index)
    {
        profile = &player_profiles[index];
        profile->inventory_mask = 0;
        profile->selected_item = 0;
        profile->selected_amount = 0;
        profile->packed_amounts = 0;
        profile->capacity_bonus = 0;
        profile->result_counter = 0;
    }

    memset(opponent_inventory, 0, sizeof(opponent_inventory));
    game_progress.players[0] = (PROGRESS_TOTALS){0};
    if (id != 38)
    {
        game_options.turn_complete = (uint8)1;
        menu_selection_state.return_id = (uint16)24;
    }
    resource = resource_directory[8];
    uint32 course_id = ((sint8)game_options.course_id);
    game_options.active_player = (uint8)0;
    menu_selection_state.next_player = (uint8)0;
    resource_choice_select_value(resource, course_id);
    resource_choice_select_value(resource_directory[7], ((sint8)player_profiles[0].rider));
    resource_choice_select_value(resource_directory[13], ((sint8)game_options.police));
    resource_choice_select_value(resource_directory[12], ((sint8)game_options.traffic));
    resource_choice_select_value(resource_directory[11], ((sint8)game_options.opponents));
    resource_choice_select_value(resource_directory[6], ((sint8)game_options.difficulty));
    resource_choice_select_value(resource_directory[9], game_options.player_count);
    menu = menu_headers[id];
    uint32 default_entry = menu_find_default_entry(menu);
    menu = menu_headers[id];
    menu->selected = (uint16)default_entry;
    return default_entry;
}

static void select_resource_option(RESOURCE_ROOT **resource_slot, uint32 option_value)
{
    resource_choice_select_value(*resource_slot, option_value);
}

static uint32 select_default_entry(uint32 menu_id)
{
    MENU_HEADER *menu = menu_headers[menu_id];
    uint32 default_entry = menu_find_default_entry(menu);
    menu = menu_headers[menu_id];
    menu->selected = ((uint16)default_entry);
    return default_entry;
}

uint32 menu_reset_race_setup(uint32 id)
{
    FUNCTION_MARKER(0x8006883C, "RASHCDF.BIN");
    uint32 profile_idx;
    RESOURCE_ROOT **player1_rider_slot;
    uint32 vehicle_type;
    uint32 default_entry;
    game_progress_clear_courses();
    game_options.event_round = ((uint8)0);
    player_profiles[0].prev_rider = ((uint8)127);
    player_profiles[1].prev_rider = ((uint8)127);
    game_options.flags = ((uint8)48);
    game_options.progress_state = ((uint8)0);
    game_options.turn_complete = ((uint8)0);
    menu_selection_state.return_id = ((uint16)40);
    game_options.result_page = ((uint8)0);
    for (profile_idx = 0; profile_idx < 6; ++profile_idx)
    {
        player_profiles[profile_idx].inventory_mask = 0;
        player_profiles[profile_idx].selected_item = 0;
        player_profiles[profile_idx].selected_amount = 0;
        player_profiles[profile_idx].packed_amounts = 0;
        player_profiles[profile_idx].capacity_bonus = 0;
        player_profiles[profile_idx].result_counter = 0;
    }

    memset(opponent_inventory, 0, sizeof(opponent_inventory));
    game_progress.players[0] = (PROGRESS_TOTALS){0};
    game_progress.players[1] = (PROGRESS_TOTALS){0};
    switch (id)
    {
        case 7:
            game_options.mode = 32;
            game_options.local_players = ((uint8)1);
            player_profiles[0].vehicle_type = ((uint8)0);
            select_resource_option(&resource_directory[0], 0);
            player_profiles[0].vehicle_variant = ((uint8)0);
            select_resource_option(&resource_directory[1], 0);
            select_resource_option(&resource_directory[2], 0);
            select_default_entry(id);

        case 8:
            game_options.mode = 32;
            game_options.option_latch = ((uint8)1);
            game_options.local_players = ((uint8)1);
            game_options.changed = ((uint8)0);
            game_options.difficulty = ((uint8)0);
            vehicle_type = ((sint8)player_profiles[0].vehicle_type);
            game_options.course_id = ((uint8)4);
            if (vehicle_type == 1)
            {
                player_profiles[0].rider = ((uint8)9);
                if (((uint32)((sint8)player_profiles[0].vehicle_variant)) == 1)
                    game_options.result_page = ((uint8)2);
            }
            else
                player_profiles[0].rider = ((uint8)0);
            select_resource_option(&resource_directory[3], ((sint8)game_options.course_id));
            select_resource_option(&resource_directory[4], 0);
            select_resource_option(&resource_directory[2], 9);
            break;

        case 24:
            game_options.mode = 4;
            menu_selection_state.time_trial_complete = ((uint8)0);
            game_options.turn_complete = ((uint8)1);
            menu_selection_state.return_id = ((uint16)24);

        case 38:
            game_options.mode = 4;
            menu_selection_state.time_trial_complete = ((uint8)0);
            game_options.local_players = ((uint8)1);
            game_options.course_id = ((uint8)56);
            player_profiles[0].rider = ((uint8)0);
            game_options.active_player = ((uint8)0);
            game_options.difficulty = ((uint8)0);
            menu_selection_state.next_player = ((uint8)0);
            game_options.police = ((uint8)1);
            game_options.traffic = ((uint8)1);
            game_options.opponents = ((uint8)1);
            select_resource_option(&resource_directory[8], 56);
            select_resource_option(&resource_directory[7], ((sint8)player_profiles[0].rider));
            select_resource_option(&resource_directory[13], ((sint8)game_options.police));
            select_resource_option(&resource_directory[12], ((sint8)game_options.traffic));
            select_resource_option(&resource_directory[11], ((sint8)game_options.opponents));
            select_resource_option(&resource_directory[6], ((sint8)game_options.difficulty));
            select_resource_option(&resource_directory[9], game_options.player_count);
            break;

        case 27:
            game_options.mode = 1;
            game_options.option_latch = ((uint8)1);
            game_options.local_players = ((uint8)1);
            game_options.changed = ((uint8)0);
            game_options.difficulty = ((uint8)0);
            player_profiles[0].vehicle_type = ((uint8)2);
            game_options.course_id = ((uint8)38);
            player_profiles[0].rider = ((uint8)18);
            select_default_entry(id);
            return game_progress_clear_tours();

        case 30:

        case 32:
            game_options.mode = ((id == 30) ? 16 : 17);
            game_options.local_players = ((uint8)2);
            game_options.course_id = ((uint8)((id == 30) ? 1 : 38));
            game_options.changed = ((uint8)0);
            player_profiles[0].rider = ((uint8)((id == 30) ? 0 : 18));
            player_profiles[1].rider = ((uint8)9);
            select_resource_option((id == 30) ? (&resource_directory[15]) : (&resource_directory[18]), (id == 30) ? 1 : 38);
            select_resource_option((id == 30) ? (&resource_directory[16]) : (&resource_directory[19]), ((sint8)player_profiles[0].rider));
            player1_rider_slot = (id == 30) ? (&resource_directory[17]) : ((((sint32)((uint32)((sint8)player_profiles[0].rider))) < 18) ? (&resource_directory[20]) : (&resource_directory[21]));
            select_resource_option(player1_rider_slot, ((sint8)player_profiles[1].rider));
            select_resource_option(&resource_directory[6], ((sint8)game_options.difficulty));
            break;

        case 34:
            game_options.mode = 24;
            game_options.course_id = ((uint8)1);
            game_options.changed = ((uint8)0);
            game_options.local_players = ((uint8)2);
            player_profiles[0].rider = ((uint8)7);
            player_profiles[1].rider = ((uint8)7);
            select_resource_option(&resource_directory[15], 1);
            select_resource_option(&resource_directory[24], ((sint8)player_profiles[0].rider));
            select_resource_option(&resource_directory[25], ((sint8)player_profiles[1].rider));
            select_resource_option(&resource_directory[6], ((sint8)game_options.difficulty));
            default_entry = select_default_entry(id);
            player_profiles[0].team_setting = ((uint8)2);
            player_profiles[1].team_setting = ((uint8)2);
            return default_entry;

        case 36:
            game_options.mode = 8;
            game_options.changed = ((uint8)0);
            game_options.option_latch = ((uint8)1);
            game_options.local_players = ((uint8)1);
            game_options.difficulty = ((uint8)0);
            game_options.course_id = ((uint8)4);
            player_profiles[0].rider = ((uint8)7);
            player_profiles[1].rider = ((uint8)7);
            select_resource_option(&resource_directory[22], 4);
            select_resource_option(&resource_directory[23], ((sint8)player_profiles[0].rider));
            default_entry = select_default_entry(id);
            player_profiles[0].team_setting = ((uint8)1);
            return default_entry;

        default:
            return (id - 7 < 32) ? 0x80068e68 : 0x80060000;
    }

    return select_default_entry(id);
}

static uint32 menu_loading_update(MENU_HEADER *menu);
static uint32 menu_loading_draw(MENU_HEADER *menu);

typedef struct MENU_LOADING_FRAME
{
    uint32 bytes;
    uint32 offset;
} MENU_LOADING_FRAME;

_Static_assert(sizeof(MENU_LOADING_FRAME) == 8, "TCM frame row size");

MENU_CALLBACKS menu_callbacks;

MENU_ROUTES menu_routes;

uint32 menu_callbacks_init_input(void)
{
    uint32 index;

    FUNCTION_MARKER(0x80068E88, "RASHCDF.BIN");
    for (index = 0; index < 81; ++index)
    {
        menu_routes.entry_forward[80 - index] = 0xFFFFFFFF;
    }
    menu_routes.entry_forward[2] = 5;
    menu_routes.entry_forward[3] = 29;
    menu_routes.entry_forward[4] = 42;
    menu_routes.entry_forward[5] = 6;
    menu_routes.entry_forward[7] = 24;
    menu_routes.entry_forward[6] = 27;
    menu_routes.entry_forward[27] = 30;
    menu_routes.entry_forward[28] = 32;
    menu_routes.entry_forward[29] = 36;
    menu_routes.entry_forward[30] = 34;
    menu_routes.entry_forward[31] = 38;
    menu_routes.entry_forward[63] = 43;
    menu_routes.entry_forward[64] = 44;
    menu_routes.entry_forward[65] = 45;
    menu_routes.entry_forward[66] = 46;
    menu_routes.entry_forward[70] = 50;
    menu_routes.entry_forward[69] = 47;
    menu_routes.entry_forward[68] = 48;
    menu_routes.entry_forward[67] = 49;
    menu_routes.entry_forward[71] = 51;
    menu_routes.entry_forward[8] = 8;
    menu_routes.entry_forward[14] = 9;
    menu_routes.entry_forward[20] = 25;
    menu_routes.entry_forward[60] = 39;
    menu_routes.entry_forward[32] = 31;
    menu_routes.entry_forward[55] = 40;
    menu_routes.entry_forward[11] = 57;
    menu_routes.entry_forward[25] = 57;
    menu_routes.entry_forward[15] = 57;
    menu_routes.entry_forward[19] = 26;
    menu_routes.entry_forward[36] = 57;
    menu_routes.entry_forward[61] = 57;
    menu_routes.entry_forward[59] = 26;
    menu_routes.entry_forward[38] = 33;
    menu_routes.entry_forward[42] = 57;
    menu_routes.entry_forward[44] = 57;
    menu_routes.entry_forward[47] = 35;
    menu_routes.entry_forward[52] = 57;
    for (index = 0; index < 81; ++index)
    {
        menu_routes.entry_focus[80 - index] = 0xFFFFFFFF;
    }
    menu_routes.entry_focus[9] = 8;
    menu_routes.entry_focus[10] = 8;
    menu_routes.entry_focus[12] = 11;
    menu_routes.entry_focus[13] = 11;
    menu_routes.entry_focus[26] = 25;
    menu_routes.entry_focus[16] = 15;
    menu_routes.entry_focus[17] = 15;
    menu_routes.entry_focus[18] = 15;
    menu_routes.entry_focus[33] = 32;
    menu_routes.entry_focus[34] = 32;
    menu_routes.entry_focus[35] = 32;
    menu_routes.entry_focus[37] = 36;
    menu_routes.entry_focus[39] = 38;
    menu_routes.entry_focus[40] = 38;
    menu_routes.entry_focus[41] = 38;
    menu_routes.entry_focus[43] = 42;
    menu_routes.entry_focus[45] = 44;
    menu_routes.entry_focus[46] = 44;
    menu_routes.entry_focus[48] = 47;
    menu_routes.entry_focus[49] = 47;
    menu_routes.entry_focus[50] = 47;
    menu_routes.entry_focus[51] = 47;
    menu_routes.entry_focus[53] = 52;
    menu_routes.entry_focus[54] = 52;
    menu_routes.entry_focus[56] = 55;
    menu_routes.entry_focus[57] = 55;
    menu_routes.entry_focus[58] = 55;
    menu_routes.entry_focus[62] = 61;
    for (index = 0; index < 6; ++index)
    {
        menu_routes.object_focus[5 - index] = 0xFFFFFFFF;
    }
    for (index = 0; index < 59; ++index)
    {
        menu_routes.forward[58 - index] = 0xFFFFFFFF;
    }
    menu_routes.forward[0] = 1;
    menu_routes.forward[1] = 3;
    menu_routes.forward[3] = 2;
    menu_routes.forward[6] = 7;
    menu_routes.forward[12] = 13;
    menu_routes.forward[16] = 17;
    menu_routes.forward[20] = 21;
    menu_routes.forward[21] = 22;
    menu_routes.forward[11] = 10;
    menu_routes.forward[15] = 10;
    menu_routes.forward[19] = 10;
    menu_routes.forward[28] = 27;
    menu_routes.forward[37] = 36;
    menu_routes.forward[39] = 38;
    menu_routes.forward[2] = 4;
    menu_routes.forward[22] = 4;
    menu_routes.forward[10] = 8;
    menu_routes.forward[13] = 8;
    menu_routes.forward[14] = 8;
    menu_routes.forward[17] = 8;
    menu_routes.forward[18] = 8;
    menu_routes.forward[23] = 8;
    menu_routes.forward[51] = 42;
    menu_routes.forward[50] = 42;
    menu_routes.forward[48] = 42;
    menu_routes.forward[47] = 42;
    menu_routes.forward[49] = 42;
    menu_routes.forward[25] = 24;
    menu_routes.forward[26] = 24;
    menu_routes.forward[41] = 40;
    menu_routes.forward[9] = 8;
    menu_routes.forward[56] = 42;
    menu_routes.forward[58] = 4;
    for (index = 0; index < 59; ++index)
    {
        menu_routes.back[58 - index] = 0xFFFFFFFF;
    }
    menu_routes.back[6] = 5;
    menu_routes.back[7] = 5;
    menu_routes.back[8] = 5;
    menu_routes.back[24] = 5;
    menu_routes.back[27] = 5;
    menu_routes.back[31] = 30;
    menu_routes.back[35] = 34;
    menu_routes.back[30] = 29;
    menu_routes.back[36] = 29;
    menu_routes.back[34] = 29;
    menu_routes.back[32] = 29;
    menu_routes.back[38] = 29;
    menu_routes.back[33] = 32;
    menu_routes.back[39] = 38;
    menu_routes.back[40] = 38;
    menu_routes.back[9] = 8;
    menu_routes.back[5] = 4;
    menu_routes.back[29] = 4;
    menu_routes.back[42] = 4;
    menu_routes.back[25] = 24;
    menu_routes.back[43] = 42;
    menu_routes.back[44] = 42;
    menu_routes.back[45] = 42;
    menu_routes.back[46] = 42;
    menu_routes.back[51] = 42;
    menu_routes.back[50] = 42;
    menu_routes.back[47] = 42;
    menu_routes.back[48] = 42;
    menu_routes.back[49] = 42;
    menu_routes.back[26] = 24;
    menu_routes.back[41] = 40;
    menu_routes.back[56] = 42;
    menu_routes.back[58] = 4;
    for (index = 0; index < 59; ++index)
    {
        menu_callbacks.input[58 - index] = menu_input_default;
    }
#if USE_NET
    menu_callbacks.input[MULTIPLAYER_MENU] = menu_multiplayer_input;
#endif
    menu_callbacks.input[0] = menu_advance_after_movie;
    menu_callbacks.input[3] = menu_advance_after_delay;
    menu_callbacks.input[42] = menu_input_submenu;
    menu_callbacks.input[53] = menu_input_dismiss;
    menu_callbacks.input[54] = menu_input_confirmation;
    menu_callbacks.input[55] = menu_input_confirmation;
    menu_callbacks.input[49] = menu_player_options;
    menu_callbacks.input[51] = menu_mode_options;
    menu_callbacks.input[48] = menu_volume_options;
    menu_callbacks.input[47] = menu_music_options;
    menu_callbacks.input[50] = menu_input_scrolling_panel;
    menu_callbacks.input[21] = menu_input_scrolling_panel;
    menu_callbacks.input[52] = menu_record_name;
    menu_callbacks.input[56] = menu_code_input;
    menu_callbacks.input[26] = menu_leaderboard_options;
    menu_callbacks.input[57] = menu_loading_update;
    menu_callbacks.input[1] = menu_input_attract;
    menu_callbacks.input[2] = menu_input_attract;
    menu_callbacks.input[6] = menu_input_attract;
    menu_callbacks.input[12] = menu_input_attract;
    menu_callbacks.input[16] = menu_input_attract;
    menu_callbacks.input[20] = menu_input_attract;
    menu_callbacks.input[22] = menu_input_attract;
    menu_callbacks.input[11] = menu_input_attract;
    menu_callbacks.input[15] = menu_input_attract;
    menu_callbacks.input[19] = menu_input_attract;
    menu_callbacks.input[25] = menu_race_options;
    menu_callbacks.input[39] = menu_race_options;
    menu_callbacks.input[58] = menu_input_attract;
    for (index = 0; index < 37; ++index)
    {
        menu_callbacks.resource_input[36 - index] = menu_input_resource;
    }
    menu_callbacks.resource_input[31] = menu_audio_selector;
    return 0x8006BE84;
}

uint32 menu_callbacks_init_draw(void)
{
    uint32 index;

    FUNCTION_MARKER(0x8006D174, "RASHCDF.BIN");
    for (index = 0; index < 59; ++index)
    {
        menu_callbacks.prepare[index] = menu_draw_phase;
        menu_callbacks.draw[index] = menu_draw_layer;
    }
    menu_callbacks.prepare[6] = menu_fullscreen_play;
    menu_callbacks.draw[6] = menu_fullscreen_tick;
    menu_callbacks.prepare[0] = menu_fullscreen_play;
    menu_callbacks.draw[0] = menu_fullscreen_tick;
    menu_callbacks.prepare[1] = menu_fullscreen_play;
    menu_callbacks.draw[1] = menu_fullscreen_tick;
    menu_callbacks.prepare[2] = menu_fullscreen_play;
    menu_callbacks.draw[2] = menu_fullscreen_tick;
    menu_callbacks.prepare[12] = menu_fullscreen_play;
    menu_callbacks.draw[12] = menu_fullscreen_tick;
    menu_callbacks.prepare[16] = menu_fullscreen_play;
    menu_callbacks.draw[16] = menu_fullscreen_tick;
    menu_callbacks.prepare[20] = menu_fullscreen_play;
    menu_callbacks.draw[20] = menu_fullscreen_tick;
    menu_callbacks.prepare[22] = menu_fullscreen_play;
    menu_callbacks.draw[22] = menu_fullscreen_tick;
    menu_callbacks.prepare[11] = menu_fullscreen_play;
    menu_callbacks.draw[11] = menu_fullscreen_tick;
    menu_callbacks.prepare[15] = menu_fullscreen_play;
    menu_callbacks.draw[15] = menu_fullscreen_tick;
    menu_callbacks.prepare[19] = menu_fullscreen_play;
    menu_callbacks.draw[19] = menu_fullscreen_tick;
    menu_callbacks.prepare[58] = menu_fullscreen_play;
    menu_callbacks.draw[58] = menu_fullscreen_tick;
    menu_callbacks.prepare[57] = menu_loading_draw;
    menu_callbacks.draw[57] = menu_loading_draw;
    menu_callbacks.prepare[51] = menu_slide_phase;
    menu_callbacks.draw[51] = menu_draw_offset;
    menu_callbacks.prepare[25] = menu_slide_phase;
    menu_callbacks.draw[25] = menu_draw_offset;
    menu_callbacks.prepare[39] = menu_slide_phase;
    menu_callbacks.draw[39] = menu_draw_offset;
    menu_callbacks.prepare[53] = menu_slide_phase;
    menu_callbacks.draw[53] = menu_draw_offset;
    menu_callbacks.prepare[54] = menu_slide_phase;
    menu_callbacks.draw[54] = menu_draw_offset;
    menu_callbacks.prepare[55] = menu_slide_phase;
    menu_callbacks.draw[55] = menu_draw_offset;
    for (index = 0; index < 20; ++index)
    {
        menu_callbacks.entry_prepare[index] = 0;
        menu_callbacks.entry_draw[index] = 0;
    }
    menu_callbacks.entry_prepare[1] = menu_prepare_movie;
    menu_callbacks.entry_draw[1] = menu_draw_movie;
    menu_callbacks.entry_prepare[2] = menu_video_draw_entry;
    menu_callbacks.entry_draw[2] = menu_video_draw_entry;
    menu_callbacks.entry_prepare[3] = menu_video_draw_entry;
    menu_callbacks.entry_draw[3] = menu_video_draw_entry;
    menu_callbacks.entry_prepare[5] = menu_video_draw_entry;
    menu_callbacks.entry_draw[5] = menu_video_draw_entry;
    menu_callbacks.entry_prepare[4] = menu_video_draw_entry;
    menu_callbacks.entry_draw[4] = menu_video_draw_entry;
    menu_callbacks.entry_prepare[6] = menu_video_draw_entry;
    menu_callbacks.entry_draw[6] = menu_video_draw_entry;
    menu_callbacks.entry_prepare[7] = menu_draw_sprite_entry;
    menu_callbacks.entry_draw[7] = menu_draw_sprite_entry;
    menu_callbacks.entry_prepare[8] = menu_draw_resource_sprite;
    menu_callbacks.entry_draw[8] = menu_draw_resource_sprite;
    menu_callbacks.entry_prepare[9] = menu_draw_sprite_label;
    menu_callbacks.entry_draw[9] = menu_draw_sprite_label;
    menu_callbacks.entry_prepare[11] = menu_draw_frame_entry;
    menu_callbacks.entry_draw[11] = menu_draw_frame_entry;
    menu_callbacks.entry_prepare[12] = menu_draw_choice_label;
    menu_callbacks.entry_draw[12] = menu_draw_choice_label;
    menu_callbacks.entry_prepare[13] = menu_draw_choice_arrows;
    menu_callbacks.entry_draw[13] = menu_draw_choice_arrows;
    menu_callbacks.entry_prepare[14] = menu_draw_text_label;
    menu_callbacks.entry_draw[14] = menu_draw_text_label;
    menu_callbacks.entry_prepare[15] = menu_draw_rect_label;
    menu_callbacks.entry_draw[15] = menu_draw_rect_label;
    menu_callbacks.entry_prepare[16] = info_panel_draw;
    menu_callbacks.entry_draw[16] = info_panel_draw;
    menu_callbacks.entry_prepare[17] = menu_draw_slider_panel;
    menu_callbacks.entry_draw[17] = menu_draw_slider_panel;
    menu_callbacks.entry_prepare[18] = menu_draw_rider_stats;
    menu_callbacks.entry_draw[18] = menu_draw_rider_stats;
    return 0x80070580;
}

static uint32 menu_loading_update_transition(void)
{
    FUNCTION_MARKER(0x8006C354, "RASHCDF.BIN");
    menu_frame_state.idle_ticks = 0;
    if (menu_video_state.flags & 1)
    {
        menu_video_state.flags = (uint16)(menu_video_state.flags | 4);
        menu_video_state.transition_delay = (uint8)1;
    }
    else
    {
        menu_video_state.transition_delay = (uint8)0;
        cur_session->mode = (uint8)3;
    }
    return 0;
}

static uint32 menu_loading_draw_image(void)
{
    char path[128];
    uint32 frame_count_word;
    MENU_LOADING_FRAME frames[100];
    uint32 success = 1;
    uint8 *image = NULL;
    HEAP_BLOCK *image_reservation = NULL;
    uint32 descriptor;
    uint32 frame_bytes;
    uint32 queue;
    RENDER_CONTEXT *context;
    uint8 *packet;
    DRAWENV *rectangle;
    sint32 selected, frame_count, path_length;
    PSX_RECT area;
    FUNCTION_MARKER(0x8006E008, "RASHCDF.BIN");
    if (menu_video_state.transition_delay)
        return success;
    menu_assets_release_all();
    if (game_options.mode & 16)
    {
        path_length = snprintf(path, sizeof(path), "DATA\\FE\\ssload.tcm");
        selected = ((sint8)game_options.course_id);
        if (selected >= 38)
            selected -= 19;
        --selected;
    }
    else
    {
        path_length = snprintf(path, sizeof(path), "DATA\\FE\\fsload.tcm");
        selected = (session_state.race_control.demo_mode ? ((sint8)game_options.demo_menu) : ((sint8)game_options.course_id)) - 1;
    }
    XASSERT(path_length >= 0 && path_length < (sint32)sizeof(path));
    descriptor = data_file_open_device(path, data_file_service.default_device);
    if ((sint32)descriptor < 0)
        success = 0;
    if (success)
    {
        if (data_file_read_bytes(descriptor, &frame_count_word, sizeof(frame_count_word)) != 4)
        {
            data_file_close_handle(descriptor);
            success = 0;
        }
        else
        {
            frame_count = frame_count_word;
            /* Reject the original off-by-one and negative frame-count defects */
            if (frame_count < 0 || frame_count >= 101 || selected < 0 || selected >= frame_count)
            {
                DEBUG_FPRINTF(stderr, "Invalid loading frame: requested=%d count=%d\n", selected, frame_count);
                data_file_close_handle(descriptor);
                success = 0;
            }
            else
            {
                uint32 table_bytes = (uint32)frame_count * 8;
                if (data_file_read_bytes(descriptor, frames, table_bytes) != table_bytes)
                {
                    data_file_close_handle(descriptor);
                    success = 0;
                }
                else
                {
                    frame_bytes = frames[selected].bytes;
                    data_file_seek_handle(descriptor, frames[selected].offset, 0);
                    image_reservation = heap_alloc(frame_bytes, 1);
                    if (!image_reservation)
                        success = 0;
                    else
                    {
                        image = malloc(frame_bytes ? frame_bytes : 1);
                        XASSERT(image);

                        if (data_file_read_bytes(descriptor, image, frame_bytes) != frame_bytes)
                            success = 0;
                    }
                    data_file_close_handle(descriptor);
                }
            }
        }
    }
    DrawSync(0);
    if (!runtime_loop_active())
        VSync(0);
    screen_clear();
    render_set_viewport(0, 0, 384, 240);
    render_clear_ready();
    render_wait_ready();
    context = cur_render_context;
    rectangle = &context->env[context->disp_idx].draw;
    area.x = rectangle->clip.x;
    area.y = rectangle->clip.y;
    area.w = 384;
    area.h = 240;
    packet = context->packet_cursor;
    if ((sint64)(packet - context->packet_storage) + 12 >= packet_queue.limit_offset)
    {
        packet = packet_queue_reserve(packet, 12);
        cur_render_context->packet_cursor = packet;
    }
    context = cur_render_context;
    packet = context->packet_cursor;
    XASSERT(context->packet_storage && 12 <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (12));

    context->packet_cursor = packet + 12;
    XASSERT(context->packet_storage && sizeof(DR_AREA) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(DR_AREA)));

    SetDrawArea((DR_AREA *)packet, &area);
    XASSERT(context->packet_storage && sizeof(DR_AREA) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(DR_AREA)));

    DrawPrim((DR_AREA *)packet);
    if (success)
    {
        queue = resource_decode_queues.before_draw.count;
        /* Keep corrupted queue counts outside the fixed six-entry array */
        if ((sint32)queue >= 0 && (sint32)queue < 6)
        {
            RESOURCE_DECODE_JOB *entry = &resource_decode_queues.before_draw.jobs[queue];
            entry->kind = 3;
            entry->payload = image;
            entry->payload_bytes = frame_bytes;
            entry->mode = 1;
            entry->x = 0;
            entry->y = 0;
            resource_decode_queues.before_draw.count = queue + 1;
        }
        queue = resource_decode_queues.before_draw.count;
        if (queue)
            resource_decode_dispatch(resource_decode_queues.before_draw.jobs, queue);
        resource_decode_queues.before_draw.count = 0;
        DrawSync(0);
        hd_ui_capture_end();
        if (!runtime_loop_active())
            VSync(0);
    }
    if (image_reservation)
        heap_release(image_reservation);
    free(image);
    return success;
}

static uint32 menu_loading_update(MENU_HEADER *menu)
{
    return menu_loading_update_transition();
}

static uint32 menu_loading_draw(MENU_HEADER *menu)
{
    return menu_loading_draw_image();
}
