#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "session.h"
#include "online.h"
#include "audio.h"
#include "common.h"
#include "menu_entries.h"
#include "runtime.h"
#include "race.h"
#include "race_ui.h"
#include "resource_io.h"
#include "rider.h"
#include "environment.h"
#include "font.h"
#include "menu_render.h"
#include "menu.h"
#include "animation.h"
#include "resource_decoder.h"
#include "race_audio.h"
#include "xport.h"
#include "audio_stream.h"
#include "actors.h"
#include "effects.h"
#include "render.h"
#include "psx.h"
#include "psx_gpu.h"
#include "psx_spu.h"
#include "psx_press.h"
#include "menu_input.h"
#include "passing_actors.h"
#include "menu_assets.h"
#include "video.h"
#include "input.h"
#include "geometry.h"
#include "road_route.h"
#include "camera.h"
#include "resource_stream.h"
#include "scene_resources.h"
#include "rider_body.h"
#include "collision.h"
#include "ambient_actors.h"
#include "traffic.h"
#include "track_map.h"

#if defined(_WIN32)
    #include <windows.h>
#endif
/* Native initialization and original callback bindings */

const uint32 xport_gpu_graph_type_address = 0;

SESSION_STATE session_state = {.initialized_groups = 1, .race_timing = {.time_limit_ticks = 36000}};
SESSION_STATE *cur_session;

static void session_prepare_group(uint32 group)
{
    FUNCTION_MARKER(0x800118A0, "SLUS_010.53");
    if (group != 2 && group != 4 && group != 8 && group != 16)
        return;
    if (group != 8)
        session_state.initialized_groups = 1;
    if (group == 2)
    {
        environment_file_data = (ENVIRONMENT_FILE_DATA){0};
        traffic_state.placement = (TRAFFIC_PLACEMENT){0};
    }
    if (group == 4)
    {
        memset(session_state.race_control.combat_hits, 0, sizeof(session_state.race_control.combat_hits));
        session_state.race_control.police_flash_sequence = 0;
        session_state.race_control.inactive_motion_participation_seen = 0;
        session_state.race_control.combat_idle_delay_ticks = 900;
        session_state.race_control.ambient_avoidance_delay_ticks = 300;
        scene_render.planar_shadow.refresh_count = 0;
        scene_render.planar_shadow.refresh_group = 0;
        session_state.race_control.rider_visibility_counts[1] = 0;
        session_state.race_control.rider_visibility_counts[0] = 0;
        for (uint32 player = 0; player < SESSION_PLAYER_COUNT; ++player)
        {
            session_state.race_control.combat_targets[player] = (COMBAT_TARGET_CACHE){.target_slot = COMBAT_TARGET_NONE};
        }
        player_ranking = (PLAYER_RANKING){0};
        collision_state = (COLLISION_STATE){0};
        result_screen_state.message_ready = 0;
        result_screen_state.message_idx = 0;
    }
    if (group == 16)
    {
        render_context.clear_rect = (PSX_RECT){0, 0, 512, 512};
        frontend_audio_state = (FRONTEND_AUDIO_STATE){0};
        menu_music_state = (MENU_MUSIC_STATE){0};
        menu_result_message = (MENU_RESULT_MESSAGE){0};
        menu_statistics = (MENU_STATISTICS){0};
        resource_decode_queues = (RESOURCE_DECODE_QUEUES){0};
        resource_decoder = (RESOURCE_DECODER_STATE){.input_mode = 1u, .pixel_bytes = 3u};
        menu_video_state = (MENU_VIDEO_STATE){0};
        menu_frame_state.callback_ticks = 0;
        menu_frame_state.present_ticks = 0;
        menu_frame_state.countdown = 0;
        menu_frame_state.elapsed_ticks = 0;
        menu_frame_state.transition_ticks = 0;
        memset((void *)menu_asset_loader.lists, 0, sizeof(menu_asset_loader.lists));
        menu_asset_loader.shared_loaded = 0;
        menu_selection_state = (MENU_SELECTION_STATE){0};
        resource_choices_reset();
        memset(menu_font_ids, 0, sizeof(menu_font_ids));
        menu_entries_reset();
        menu_headers_reset();
        menu_draw_state = (MENU_DRAW_STATE){0};
        menu_options_state = (MENU_OPTIONS_STATE){0};
        menu_navigation_state = (MENU_NAVIGATION_STATE){0};
        menu_volume_state = (MENU_VOLUME_STATE){0};
        memcpy(menu_volume_state.saved, menu_volume_defaults, sizeof(menu_volume_defaults));
        menu_keyboard_state.column = 0;
        menu_keyboard_state.row = 0;
        menu_keyboard_state.cursor = 0;
        memcpy(menu_keyboard_state.text, "________", 9);
        memset(menu_keyboard_state.accepted, 0, 9);
    }
    xport_bios_enter_critical();
    FlushCache();
    xport_bios_exit_critical();
    session_state.initialized_groups |= group;
}

static void card_service_init(void)
{
    FUNCTION_MARKER(0x800116B8, "SLUS_010.53");
    xport_bios_enter_critical();
    WIP_CALL3(host_context_cur(), 0x800116B8, "memory_card", 0, 0, 0);
    xport_bios_exit_critical();
}

static void card_service_stop(void)
{
    FUNCTION_MARKER(0x80011708, "SLUS_010.53");
    xport_bios_enter_critical();
    WIP_CALL3(host_context_cur(), 0x80011708, "memory_card", 0, 0, 0);
    xport_bios_exit_critical();
}

void session_init_startup_defaults(void)
{
    SESSION_STATE *session = &session_state;
    FUNCTION_MARKER(0x80011738, "SLUS_010.53");
    cur_session = session;
    session->restart_pending = (uint8)1;
    session->race_mode = (uint8)34;
    session->course_id = 4;
    session->rider[1] = 9;
    session->reload_flags = (uint8)3;
    session->round_count = (uint8)3;
    session->ticks = 0;
    session->io_pause_reason = (uint16)0;
    session->io_pause_resolved = (uint16)0;
    session->io_pause_ticks = 0;
    session->difficulty_setting = (uint16)0;
    session->difficulty = 0;
    session->event_round = 0;
    session->opponent_flags = (uint8)0;
    session->player_count = 1;
    session->rider[0] = 0;
    session->target_player = (uint8)1;
    session->time_limit = (uint16)120;
    return;
}

static uint32 init_services(void)
{
    SESSION_STATE *state;
    FUNCTION_MARKER(0x800117BC, "SLUS_010.53");
    session_init_startup_defaults();
    state = cur_session;
    state->mode = (uint8)2;
    render_init();
    if (((sint32)data_file_service_init(DATA_DEVICE_COUNT)) < 0)
        DEBUG_PRINTF("Error; on File_Init.\n");
    data_file_service.default_device = 0;
    render_views_reload();
    display_callbacks_init();
    loading_bar_load_graphic();
    if (((sint8)cur_session->mode) == 2)
        audio_levels_suspend(0);
    card_service_init();
    pad_init_devices();
    race_audio_init();
    vblank_begin_game();
    data_file_finish_init();
    audio_levels_suspend(1);
    game_timer_init();
    return read_jobs_init();
}

static uint32 close_services(void)
{
    FUNCTION_MARKER(0x800121E4, "SLUS_010.53");
    resource_vlc_close();
    card_service_stop();
    race_audio_close();
    read_jobs_shutdown(2);
    return display_callbacks_stop();
}

static uint32 game_run(void)
{
    SESSION_STATE *state;
    sint32 mode;
    FUNCTION_MARKER(0x80012224, "SLUS_010.53");
    animation_actions_init_guard();
    heap_init();
    init_services();
    fixed_normalization_init();
    state = cur_session;
    if (((sint8)state->mode) == 2)
    {
        session_prepare_group(16);
        menu_run_startup();
    }
    while ((state = cur_session)->mode)
    {
        if (((sint8)state->mode) == 2)
        {
            session_prepare_group(16);
            loading_bar_finish();
            menu_run_session();
        }
        session_prepare_group(2);
        rider_tuning_load_globals();
        do
        {
            race_setup_begin_race();
            session_prepare_group(4);
            audio_reset_spu_voices();
            if (cur_session->player_count == 1)
            {
                music_stream_start();
                audio_stream_mute(0);
            }
            rider_scene_init_animations();
            loading_bar_finish();
            state = cur_session;
            online_race_begin();
            runtime_loop_begin(1);
            for (;;)
            {
                uint32 step, steps;
                mode = ((sint8)state->mode);
                if (!mode || mode == 2 || mode == 5)
                    break;
                if (!runtime_frame())
                {
                    runtime_loop_end();
                    return 0;
                }
                steps = runtime_logic_steps(1);
                for (step = 0; step < steps; ++step)
                {
                    sint32 ready = online_step();
                    if (ready < 0)
                    {
                        runtime_loop_end();
                        return 0;
                    }
                    if (!ready)
                        break;
                    runtime_logic_begin_step();
                    pad_process_input();
                    state = cur_session;
                    if (state->restart_pending)
                    {
                        session_state.race_control.completion_delay = 0x00050000;
                        session_state.race_control.rider_visibility_counts[1] = 0;
                        session_state.race_control.rider_visibility_counts[0] = 0;
                        race_step_actor_simulation(1094);
                        camera_update(&cameras[0], 1094);
                        if (cur_session->player_count >= 2)
                            camera_update(&cameras[1], 1094);
                        scene_update_visibility();
                        animation_pool_step(&animation_pool);
                        state = cur_session;
                        state->restart_pending = (uint8)0;
                    }
                    else
                    {
                        render_update_timing();
                    }
                    race_frame_update();
                    state = cur_session;
                    if (state->step_requested)
                    {
                        state->mode = (uint8)3;
                        state = cur_session;
                        state->step_requested = (uint8)0;
                        audio_levels_suspend(1);
                        audio_stream_mute(1);
                        state = cur_session;
                    }
                    if (!runtime_logic_end_step())
                        break;
                    if (state->mode != mode)
                        break;
                }
                if (!runtime_present())
                {
                    runtime_loop_end();
                    return 0;
                }
            }
            runtime_loop_end();
            render_wait_ready();
            resource_streams_close_race();
            session_prepare_group(2);
            race_setup_release_resources();
            if (online_active() && cur_session->mode != 5)
                online_race_end();
            state = cur_session;
            if (((sint8)state->mode) != 5)
                break;
            race_setup_restore_inventories();
        } while (((sint8)cur_session->mode) == 5);
    }
    close_services();
    return 0;
}

static void native_display_wait_service(void)
{
    VSync(0);
}

void xport_main(void)
{
    HOST_CONTEXT host = {0};
    char *arguments[] = {"RRJ", NULL};
    int argc = 1;
    host.display_wait_service = native_display_wait_service;
    host_context_bind(&host);
    wip_options(&argc, arguments, &host);
    if (!runtime_init(&host))
    {
        xport_set_exit_code(2);
        return;
    }
    PadInit(0);
    if (!xport_audio_init())
    {
        xport_set_exit_code(2);
        return;
    }
    if (online_open() > 0)
        game_run();
    online_close();
    xport_audio_shutdown();
}

GAME_PROGRESS game_progress;

enum
{
    RESULT_DIFFICULTY_COUNT = 6,
    RESULT_PLACING_COUNT = 16,
    RESULT_OTHER_COUNT = 4
};

typedef enum RESULT_ITEM_CHOICE
{
    RESULT_ITEM_INITIAL,
    RESULT_ITEM_ALTERNATE,
    RESULT_ITEM_ADVANCED,
    RESULT_ITEM_FORCED,
    RESULT_ITEM_CHOICE_COUNT
} RESULT_ITEM_CHOICE;

typedef struct RESULT_REWARD_POLICY
{
    sint32 small_reward_threshold;
    sint32 reward_threshold;
    sint32 full_reward_threshold;
    sint32 capacity_step;
    sint32 capacity_step_large;
    sint32 capacity_min;
    sint32 consolation_capacity;
    sint32 capacity_limit;
    uint32 item_step;
    uint32 item_step_large;
    uint32 item_limit;
    uint32 knockdown_weight;
    uint32 item_transfer_weight;
    uint32 hit_weight;
    uint32 opponent_scale;
} RESULT_REWARD_POLICY;

static const RESULT_REWARD_POLICY result_reward_policy[RESULT_DIFFICULTY_COUNT] = {
    {399,  504,  630,  1, 2, 0, 2, 6,  1, 2, 6,  50,  15, 3,  0},
    {741,  936,  1209, 1, 2, 0, 2, 8,  1, 2, 8,  93,  32, 7,  1},
    {741,  936,  1209, 1, 2, 2, 2, 8,  1, 2, 8,  93,  32, 7,  1},
    {1197, 1512, 2016, 2, 3, 2, 2, 10, 1, 2, 10, 176, 70, 13, 1},
    {1197, 1512, 2016, 2, 3, 4, 3, 10, 1, 2, 10, 176, 70, 13, 1},
    {1197, 1512, 2016, 2, 3, 4, 3, 10, 1, 2, 10, 176, 70, 13, 1},
};

static const sint32 result_placing_winnings[RESULT_PLACING_COUNT][RESULT_DIFFICULTY_COUNT] = {
    {420, 780, 780, 1260, 1260, 1260},
    {396, 737, 737, 1190, 1190, 1190},
    {359, 666, 666, 1077, 1077, 1077},
    {298, 553, 553, 894,  894,  894 },
    {252, 468, 468, 756,  756,  756 },
    {199, 370, 370, 598,  598,  598 },
    {157, 292, 292, 472,  472,  472 },
    {126, 234, 234, 378,  378,  378 },
    {100, 187, 187, 302,  302,  302 },
    {77,  144, 144, 233,  233,  233 },
    {58,  109, 109, 176,  176,  176 },
    {46,  85,  85,  138,  138,  138 },
    {35,  66,  66,  107,  107,  107 },
    {29,  54,  54,  88,   88,   88  },
    {25,  46,  46,  75,   75,   75  },
    {-2,  -3,  -3,  -6,   -6,   -6  },
};

/* Default, wrecked, busted and status250 adjustments */
static const sint32 result_other_winnings[RESULT_OTHER_COUNT][RESULT_DIFFICULTY_COUNT] = {
    {-2,  -3,  -3,  -6,   -6,   -6  },
    {-21, -78, -78, -126, -126, -126},
    {-21, -78, -78, -126, -126, -126},
    {-21, -78, -78, -126, -126, -126},
};

static const sint32 result_item_choices[RESULT_ITEM_CHOICE_COUNT][PLAYER_VEHICLE_TYPE_COUNT][RESULT_DIFFICULTY_COUNT] = {
    {
     {0, 0, 0, 0, 0, 0},
     {5, 5, 5, 5, 5, 5},
     {0, 0, 0, 0, 0, 0},
     },
    {
     {1, 1, 3, 3, 2, 2},
     {2, 2, 2, 2, 4, 4},
     {0, 0, 0, 0, 0, 0},
     },
    {
     {0, 0, 1, 1, 4, 4},
     {2, 2, 4, 4, 8, 8},
     {0, 0, 0, 0, 0, 0},
     },
    {
     {1, 1, 6, 6, 6, 6},
     {2, 2, 7, 7, 7, 7},
     {0, 0, 0, 0, 0, 0},
     },
};

uint32 game_progress_clear_courses(void)
{
    FUNCTION_MARKER(0x8002D250, "SLUS_010.53");
    uint32 i;
    for (i = 0; i < 65; ++i)
    {
        uint8 *byte = &game_progress.course_flags[i >> 3];
        *byte = (uint8)(*byte & ~(1u << (i & 7)));
    }
    return 0;
}

uint32 game_progress_clear_tours(void)
{
    FUNCTION_MARKER(0x8002D298, "SLUS_010.53");
    uint32 index;
    for (index = 0; index < 18; ++index)
    {
        uint8 *byte = &game_progress.tour_flags[index >> 3];
        *byte = (uint8)(*byte & ~(1u << (index & 7)));
    }
    return 0;
}

static uint32 tour_range_complete(sint32 tour_idx, sint32 last_tour)
{
    FUNCTION_MARKER(0x8007E770, "RASHCDF.BIN");
    if (last_tour < tour_idx)
        return 1;
    do
    {
        if (!((uint32)game_progress.tour_flags[(uint32)(tour_idx >> 3)] >> ((uint32)tour_idx & 7) & 1))
            return 0;
        tour_idx = (uint32)tour_idx + 1;
    } while (last_tour >= tour_idx);
    return 1;
}

static uint32 is_odd_tour(sint32 track)
{
    FUNCTION_MARKER(0x8007E7EC, "RASHCDF.BIN");
    return (uint32)track < 18 && track & 1;
}

static uint32 course_range_complete(sint32 course_idx, sint32 last_course)
{
    FUNCTION_MARKER(0x8007E724, "RASHCDF.BIN");
    while (course_idx <= last_course)
    {
        uint32 completed = (uint32)game_progress.course_flags[(uint32)(course_idx >> 3)] >> ((uint32)course_idx & 7) & 1;

        course_idx = (uint32)course_idx + 1;
        if (!completed)
            return 0;
    }
    return 1;
}

uint32 game_progress_apply_tour_result(void)
{
    uint32 interaction_count0;
    uint32 completed_tour;
    uint32 message_offset;
    uint32 interaction_count1;
    uint32 message_variant;
    uint32 outcome;
    uint8 *tour_flags;
    uint32 outcome_count;
    uint32 round;
    uint32 packed_amounts;
    uint32 inventory_mask;
    uint32 sel_item;
    uint32 sel_amount;
    sint32 difficulty;

    FUNCTION_MARKER(0x8007E2C8, "RASHCDF.BIN");
    interaction_count0 = player_profiles[0].statistics[0].knockdowns;
    interaction_count1 = player_profiles[0].statistics[1].knockdowns;
    game_progress.players[0].interactions[0] = (uint16)interaction_count0;
    game_progress.players[0].interactions[1] = (uint16)interaction_count1;
    uint32 seed_tick = runtime_frame_sample() & 255;
    random_seed((3305 * seed_tick) >> 6);
    inventory_mask = rider_states[0].inventory.inventory_mask;
    sel_item = rider_states[0].inventory.selected_item;
    sel_amount = rider_states[0].inventory.selected_amount;
    packed_amounts = rider_states[0].inventory.packed_amounts;
    outcome = player_profiles[0].result_status;
    player_profiles[0].inventory_mask = (uint16)inventory_mask;
    player_profiles[0].packed_amounts = packed_amounts;
    player_profiles[0].selected_item = (uint8)sel_item;
    player_profiles[0].selected_amount = (uint8)sel_amount;
    switch (outcome)
    {
        case 250:
            outcome_count = game_progress.players[0].outcomes[3];
            menu_result_message.outcome_image = 0x52534F4C;
            game_progress.players[0].outcomes[3] = (uint16)(outcome_count + 1);
            menu_asset_load(25, 1);
            menu_result_message.detail_image = resource_image_tag_groups[20].tags[((sint8)game_options.track_index) % 6];
            message_variant = random_next() & 3;
            menu_result_message.text_id = (uint16)(1370 + 8 * ((sint8)game_options.track_index) + message_variant);
            break;
        case 252:
        case 253:
            completed_tour = game_options.track_index;
            tour_flags = &game_progress.tour_flags[(uint32)((sint32)(completed_tour << 24) >> 27)];
            *tour_flags = (uint8)(*tour_flags | 1 << (completed_tour & 7));
            menu_result_message.outcome_image = 0x524E4E57;
            round = game_options.event_round;
            outcome_count = *(outcome == 252 ? &game_progress.players[0].outcomes[0] : &game_progress.players[0].outcomes[1]);
            game_options.event_round = (uint8)(round + 1);
            *(outcome == 252 ? &game_progress.players[0].outcomes[0] : &game_progress.players[0].outcomes[1]) = (uint16)(outcome_count + 1);
            menu_asset_load(24, 1);
            if (outcome == 252)
            {
                menu_result_message.detail_image = resource_image_tag_groups[19].tags[((sint8)game_options.track_index) % 6];
                message_variant = random_next() & 3;
                menu_result_message.text_id = (uint16)(1366 + 8 * ((sint8)game_options.track_index) + message_variant);
            }
            else
            {
                message_variant = random_next() & 3;
                if (is_odd_tour(((sint8)game_options.track_index)) == 1)
                {
                    menu_result_message.detail_image = 0x414B4C4A;
                    menu_result_message.text_id = (uint16)(message_variant + 1362);
                }
                else
                {
                    menu_result_message.detail_image = 0x53444C4A;
                    menu_result_message.text_id = (uint16)(message_variant + 1358);
                }
            }
            break;
        default:
            outcome_count = game_progress.players[0].outcomes[5];
            menu_result_message.outcome_image = 0x444B5257;
            game_progress.players[0].outcomes[5] = (uint16)(outcome_count + 1);
            menu_asset_load(23, 1);
            message_offset = 4 * (random_next() % 5);
            menu_result_message.detail_image = resource_image_tag_groups[18].tags[message_offset / 4];
            message_variant = random_next() & 3;
            menu_result_message.text_id = (uint16)(message_offset + 1294 + message_variant);
            break;
    }
    difficulty = ((sint8)game_options.difficulty);
    if (difficulty == 2)
    {
        if (tour_range_complete(6, 11))
        {
            game_options.difficulty = (uint8)4;
            game_options.event_round = (uint8)0;
            game_options.flags = (uint8)(game_options.flags | 16);
        }
    }
    else if (difficulty == 0)
    {
        if (tour_range_complete(0, 5))
        {
            game_options.difficulty = (uint8)2;
            game_options.event_round = (uint8)0;
            game_options.flags = (uint8)(game_options.flags | 16);
        }
    }
    else if (difficulty == 4 && tour_range_complete(12, 17))
    {
        game_progress_clear_tours();
        game_options.difficulty = (uint8)0;
        return 21;
    }
    return 28;
}

uint32 game_progress_apply_course_result(void)
{
    uint32 inventory_mask0;
    uint32 sel_item0;
    uint32 sel_amount0;
    uint32 packed_amounts0;
    uint32 inventory_mask1;
    uint32 sel_item1;
    uint32 sel_amount1;
    uint32 packed_amounts1;
    uint32 interaction_count1;
    sint32 outcome;
    uint32 next_menu = 37;
    uint32 message_offset;
    uint32 text_id;
    sint32 difficulty;

    FUNCTION_MARKER(0x8007DDA8, "RASHCDF.BIN");
    menu_result_message.outcome_image = 300;
    game_progress.players[1].interactions[0] = player_profiles[1].statistics[0].knockdowns;
    game_progress.players[1].interactions[1] = player_profiles[1].statistics[1].knockdowns;
    game_progress.players[0].interactions[0] = player_profiles[0].statistics[0].knockdowns;
    interaction_count1 = player_profiles[0].statistics[1].knockdowns;
    inventory_mask0 = rider_states[0].inventory.inventory_mask;
    sel_item0 = rider_states[0].inventory.selected_item;
    sel_amount0 = rider_states[0].inventory.selected_amount;
    packed_amounts0 = rider_states[0].inventory.packed_amounts;
    inventory_mask1 = rider_states[1].inventory.inventory_mask;
    sel_item1 = rider_states[1].inventory.selected_item;
    sel_amount1 = rider_states[1].inventory.selected_amount;
    packed_amounts1 = rider_states[1].inventory.packed_amounts;
    player_profiles[0].inventory_mask = (uint16)inventory_mask0;
    player_profiles[0].selected_item = (uint8)sel_item0;
    player_profiles[0].selected_amount = (uint8)sel_amount0;
    player_profiles[0].packed_amounts = packed_amounts0;
    player_profiles[1].inventory_mask = (uint16)inventory_mask1;
    player_profiles[1].selected_item = (uint8)sel_item1;
    player_profiles[1].selected_amount = (uint8)sel_amount1;
    player_profiles[1].packed_amounts = packed_amounts1;
    game_progress.players[0].interactions[1] = (uint16)interaction_count1;
    random_seed((3305 * ((uint32)runtime_frame_sample() & 255)) >> 6);
    outcome = player_profiles[0].result_status;
    if (outcome == 250 || outcome >= 4 && (uint32)(outcome - 250) >= 6)
    {
        uint32 count = game_progress.players[0].outcomes[3];

        menu_result_message.outcome_image = 0x52534F4C;
        game_progress.players[0].outcomes[3] = (uint16)(count + 1);
        menu_asset_load(21, 1);
        message_offset = 4 * (random_next() % 5);
        menu_result_message.detail_image = resource_image_tag_groups[16].tags[message_offset / 4];
        text_id = message_offset + 1254 + (random_next() & 3);
    }
    else if (outcome == 251 || outcome == 252 || outcome == 253 || outcome == 255)
    {
        uint32 count = game_progress.players[0].outcomes[5];

        menu_result_message.outcome_image = 0x444B5257;
        game_progress.players[0].outcomes[5] = (uint16)(count + 1);
        menu_asset_load(23, 1);
        message_offset = 4 * (random_next() % 5);
        menu_result_message.detail_image = resource_image_tag_groups[18].tags[message_offset / 4];
        text_id = message_offset + 1274 + (random_next() & 3);
    }
    else if (outcome == 254)
    {
        uint32 count = game_progress.players[0].outcomes[4];

        menu_result_message.outcome_image = 0x44545342;
        game_progress.players[0].outcomes[4] = (uint16)(count + 1);
        menu_asset_load(20, 1);
        message_offset = 4 * (random_next() % 11);
        menu_result_message.detail_image = resource_image_tag_groups[15].tags[message_offset / 4];
        text_id = message_offset + 1314 + (random_next() & 3);
    }
    else
    {
        uint16 *counter = &game_progress.players[0].outcomes[outcome == 1 ? 0 : outcome == 2 ? 1 : 2];
        uint32 course;
        uint8 *course_flags;
        uint32 completed_courses;
        uint32 count;

        *counter = (uint16)(*counter + 1);
        course = game_options.course_id;
        course_flags = &game_progress.course_flags[(uint32)((sint32)(course << 24) >> 27)];
        completed_courses = *course_flags;
        *course_flags = (uint8)(completed_courses | 1 << (course & 7));
        count = game_options.event_round;
        menu_result_message.outcome_image = 0x524E4E57;
        game_options.event_round = (uint8)(count + 1);
        menu_asset_load(22, 1);
        message_offset = 4 * (random_next() % 5);
        menu_result_message.detail_image = resource_image_tag_groups[17].tags[message_offset / 4];
        text_id = message_offset + 1146 + (random_next() & 3);
    }
    menu_result_message.text_id = (uint16)text_id;
    difficulty = ((sint8)game_options.difficulty);
    if (difficulty == 4)
    {
        if (course_range_complete(19, 24))
        {
            uint32 course = game_options.course_id;
            uint8 *course_flags = &game_progress.course_flags[(uint32)((sint32)(course << 24) >> 27)];

            next_menu = 21;
            *course_flags = (uint8)(*course_flags & ~(1 << (course & 7)));
        }
    }
    else if (course_range_complete(difficulty == 2 ? 10 : 1, difficulty == 2 ? 15 : 6))
    {
        game_options.difficulty = (uint8)(difficulty == 2 ? 4 : 2);
        game_options.event_round = (uint8)0;
        game_options.flags = (uint8)(game_options.flags | 16);
    }
    return next_menu;
}

uint32 game_progress_apply_race_result(void)
{
    uint32 menu = 10, progress_reward = 0, placing_reward = 0, small_reward = 0, bonus = 0;
    RIDER_STATE *rider;
    uint32 index, score, extra, shift, bits;
    const RESULT_REWARD_POLICY *policy;
    const sint32 *outcome_rewards, *item_reward;
    sint32 vehicle;
    uint32 phase, message, amount, gain, comparison_gain, voice, variant;
    uint16 *output;
    sint32 outcome, kind = 2, level, item, stage, removal;
    uint16 *counter;
    uint8 *progress_byte;
    FUNCTION_MARKER(0x8007BB34, "RASHCDF.BIN");
    game_progress.players[0].interactions[0] = player_profiles[0].statistics[0].knockdowns;
    game_progress.players[0].interactions[1] = player_profiles[0].statistics[1].knockdowns;
    if (!(player_profiles[0].inventory_mask & 1) && player_profiles[0].packed_amounts & 15)
        player_profiles[0].packed_amounts &= 0xFFFFFFF0;
    player_profiles[0].inventory_mask = rider_states[0].inventory.inventory_mask;
    player_profiles[0].selected_item = rider_states[0].inventory.selected_item;
    player_profiles[0].selected_amount = rider_states[0].inventory.selected_amount;
    player_profiles[0].packed_amounts = rider_states[0].inventory.packed_amounts;
    rider = rider_states + 2;
    for (index = 0; index < 16; ++index)
    {
        opponent_inventory[index].inventory_mask = rider->inventory.inventory_mask;
        opponent_inventory[index].selected_item = rider->inventory.selected_item;
        opponent_inventory[index].selected_amount = rider->inventory.selected_amount;
        opponent_inventory[index].packed_amounts = rider->inventory.packed_amounts;
        ++rider;
    }
    random_seed((3305 * ((uint32)runtime_frame_sample() & 255)) >> 6);
    menu_result_message.detail_image = 300;
    menu_result_message.outcome_image = 300;
    menu_statistics.winnings_target[1] = (uint16)0;
    menu_statistics.winnings_target[0] = (uint16)0;
    menu_statistics.winnings_target[2] = (uint16)0;
    menu_statistics.reward_text[0] = (uint16)0;
    menu_statistics.reward_text[1] = (uint16)0;
    menu_result_message.text_id = (uint16)0;
    outcome = player_profiles[0].result_status;
    level = ((sint8)game_options.difficulty);
    XASSERT(level >= 0 && level < RESULT_DIFFICULTY_COUNT);

    policy = &result_reward_policy[level];
    if (outcome == 1 || outcome == 2 || outcome == 3 || outcome == 248 || outcome == 249 || outcome == 251)
    {
        kind = 1;
        outcome_rewards = result_placing_winnings[0];
        counter = &game_progress.players[0].outcomes[0];
        if (outcome == 2)
        {
            outcome_rewards = result_placing_winnings[1];
            counter += 1;
        }
        if (outcome == 3)
        {
            outcome_rewards = result_placing_winnings[2];
            counter += 2;
        }
        score = ((uint16)outcome_rewards[level]);
        *counter = (uint16)(*counter + 1);
        menu_statistics.winnings_target[0] = (uint16)score;
        index = game_options.course_id;
        progress_byte = &game_progress.course_flags[(uint32)((sint32)(index << 24) >> 27)];
        *progress_byte = (uint8)(*progress_byte | 1 << (index & 7));
        game_options.event_round = (uint8)(game_options.event_round + 1);
    }
    else
    {
        outcome_rewards = result_other_winnings[0];
        counter = &game_progress.players[0].outcomes[3];
        if (outcome >= 4 && outcome < 17)
            outcome_rewards = result_placing_winnings[(uint32)outcome - 1];
        else if (outcome == 250)
            outcome_rewards = result_other_winnings[3];
        else if (outcome == 254)
        {
            kind = 3;
            outcome_rewards = result_other_winnings[2];
            counter = &game_progress.players[0].outcomes[4];
        }
        else if (outcome == 252 || outcome == 253 || outcome == 255)
        {
            kind = 4;
            outcome_rewards = result_other_winnings[1];
            counter = &game_progress.players[0].outcomes[5];
        }
        score = ((uint16)outcome_rewards[level]);
        *counter = (uint16)(*counter + 1);
        menu_statistics.winnings_target[0] = (uint16)score;
    }
    menu_statistics.winnings_target[0] = (uint16)(menu_statistics.winnings_target[0] + random_next() % 9);
    extra = random_next() % 9;
    extra += (player_profiles[0].statistics[0].knockdowns - policy->opponent_scale * player_profiles[0].statistics[1].knockdowns) * policy->knockdown_weight;
    extra += (player_profiles[0].statistics[0].item_transfers - policy->opponent_scale * player_profiles[0].statistics[1].item_transfers) * policy->item_transfer_weight;
    extra += (player_profiles[0].statistics[0].hit_count - policy->opponent_scale * player_profiles[0].statistics[1].hit_count) * policy->hit_weight;
    menu_statistics.winnings_target[1] = (uint16)extra;
    menu_statistics.winnings_target[2] = (uint16)(((sint16)(uint32)menu_statistics.winnings_target[0]) + ((sint16)extra) > 0 ? (uint32)menu_statistics.winnings_target[0] + extra : 0);
    if (player_profiles[0].capacity_bonus < policy->capacity_min)
        player_profiles[0].capacity_bonus = ((uint8)policy->capacity_min);
    score = ((sint16)menu_statistics.winnings_target[2]);
    if ((sint32)score >= 63 && kind != 4 && kind != 3)
    {
        if (outcome == 248 || outcome == 251)
            bonus = 1;
        else if ((sint32)score >= policy->full_reward_threshold)
        {
            progress_reward = 1;
            placing_reward = kind == 1;
        }
        else if ((sint32)score >= policy->reward_threshold)
        {
            if (outcome < 10)
            {
                progress_reward = 1;
                game_options.progress_state = (uint8)(game_options.progress_state + 1);
            }
            else
                small_reward = 1;
        }
        else if ((sint32)score >= policy->small_reward_threshold && outcome < 11)
            small_reward = 1;
    }
    else
    {
        menu_statistics.winnings_target[1] = (uint16)0;
        menu_statistics.winnings_target[2] = (uint16)0;
        if (((sint8)game_options.progress_state) > 0)
        {
            removal = -1;
            for (item = 5; item >= 0; --item)
            {
                if (player_profiles[0].packed_amounts >> (4 * item) & 15)
                {
                    removal = item;
                    break;
                }
            }
            if (kind == 4)
            {
                if (policy->capacity_min < player_profiles[0].capacity_bonus)
                {
                    if (policy->capacity_step < player_profiles[0].capacity_bonus)
                        amount = player_profiles[0].capacity_bonus - ((uint8)policy->capacity_step);
                    else
                        amount = ((uint8)policy->capacity_min);
                    player_profiles[0].capacity_bonus = (uint8)amount;
                    menu_statistics.reward_text[0] = (uint16)1525;
                }
            }
            else if (kind == 3)
            {
                if (removal >= 0)
                {
                    player_profiles[0].packed_amounts &= ~(15 << (4 * removal));
                    if (player_profiles[0].selected_item == (uint32)removal)
                        player_profiles[0].selected_amount = (uint8)0;
                    menu_statistics.reward_text[0] = (uint16)1526;
                }
                else
                    for (item = 8; item >= 0; --item)
                    {
                        if (player_profiles[0].inventory_mask >> item & 1)
                        {
                            player_profiles[0].inventory_mask = (uint16)(player_profiles[0].inventory_mask & ~(1 << item));
                            player_profiles[0].selected_item = (uint8)9;
                            player_profiles[0].selected_amount = (uint8)0;
                            menu_statistics.reward_text[0] = (uint16)1524;
                            break;
                        }
                    }
            }
            game_options.progress_state = (uint8)(game_options.progress_state - 1);
        }
    }
    if (bonus)
    {
        if (level == 1)
            player_profiles[0].capacity_bonus = (uint8)3;
        if (level == 3)
            player_profiles[0].capacity_bonus = (uint8)6;
        menu_statistics.reward_text[0] = (uint16)1590;
    }
    for (phase = 0; phase < 3; ++phase)
    {
        if (!(phase == 0 ? small_reward : phase == 1 ? progress_reward : placing_reward))
            continue;
        if (phase)
            game_options.progress_state = (uint8)(game_options.progress_state + 1);
        stage = ((sint8)game_options.progress_state) % 8;
        game_options.progress_state = (uint8)stage;
        if (stage <= 0 || stage > 7)
        {
            game_options.progress_state = (uint8)(game_options.progress_state + 1);
            stage = 1;
        }
        output = &menu_statistics.reward_text[phase == 2];
        for (;;)
        {
            item_reward = NULL;
            gain = policy->item_step;
            comparison_gain = gain;
            if (stage == 1)
            {
                vehicle = (sint8)player_profiles[0].vehicle_type;
                XASSERT(vehicle >= 0 && vehicle < PLAYER_VEHICLE_TYPE_COUNT);

                item_reward = &result_item_choices[RESULT_ITEM_INITIAL][vehicle][level];
                if (phase && *item_reward >= 6)
                    item_reward = NULL;
                gain = comparison_gain = policy->item_step_large;
            }
            else if (stage == 2 || phase && (stage == 4 || stage == 6))
            {
                if (policy->capacity_limit >= player_profiles[0].capacity_bonus)
                {
                    gain = stage == 2 ? policy->capacity_step : policy->capacity_step_large;
                    player_profiles[0].capacity_bonus = (uint8)(player_profiles[0].capacity_bonus + ((uint8)gain));
                    (*output) = (uint16)1529;
                    break;
                }
                if (!phase || stage == 6)
                    game_options.progress_state = (uint8)(game_options.progress_state + 1);
                ++stage;
                continue;
            }
            else if (stage == 3 && !phase)
            {
                game_options.progress_state = (uint8)(game_options.progress_state + 1);
                stage = 4;
                continue;
            }
            else if (stage == 3)
            {
                vehicle = (sint8)player_profiles[0].vehicle_type;
                XASSERT(vehicle >= 0 && vehicle < PLAYER_VEHICLE_TYPE_COUNT);

                if (result_item_choices[RESULT_ITEM_INITIAL][vehicle][level] < 6)
                    item_reward = &result_item_choices[RESULT_ITEM_ALTERNATE][vehicle][level];
            }
            else if (!phase && (stage == 4 || stage == 5))
            {
                vehicle = (sint8)player_profiles[0].vehicle_type;
                XASSERT(vehicle >= 0 && vehicle < PLAYER_VEHICLE_TYPE_COUNT);

                item_reward = &result_item_choices[RESULT_ITEM_ALTERNATE][vehicle][level];
            }
            else if (stage == 5)
            {
                if (phase == 1)
                {
                    vehicle = (sint8)player_profiles[0].vehicle_type;
                    XASSERT(vehicle >= 0 && vehicle < PLAYER_VEHICLE_TYPE_COUNT);

                    item_reward = &result_item_choices[RESULT_ITEM_FORCED][vehicle][level];
                }
                else
                    item_reward = &result_item_choices[RESULT_ITEM_INITIAL][((sint8)player_profiles[0].vehicle_type) ? 0 : 1][level];
            }
            else if (phase && stage == 7)
            {
                vehicle = (sint8)player_profiles[0].vehicle_type;
                XASSERT(vehicle >= 0 && vehicle < PLAYER_VEHICLE_TYPE_COUNT);

                if (result_item_choices[RESULT_ITEM_ALTERNATE][vehicle][level] < 6)
                    item_reward = &result_item_choices[RESULT_ITEM_ADVANCED][vehicle][level];
                if (phase == 2)
                    gain = policy->item_step_large;
            }
            if (item_reward)
            {
                item = *item_reward;
                bits = player_profiles[0].inventory_mask;
                if (!(bits >> ((uint32)item & 31) & 1))
                {
                    player_profiles[0].inventory_mask = (uint16)(bits | 1u << ((uint32)item & 31));
                    (*output) = (uint16)1527;
                    break;
                }
                if (phase && !(stage == 5 && phase == 1))
                {
                    shift = 4 * (uint32)item & 31;
                    amount = (item < 8 ? player_profiles[0].packed_amounts >> shift & 15 : 0) + gain;
                    message = 1595;
                    if ((sint32)policy->item_limit >= (sint32)amount)
                        message = (sint32)(amount - comparison_gain) > 0 ? 1594 : 1528;
                    else
                        amount = policy->item_limit;
                    (*output) = (uint16)message;
                    player_profiles[0].packed_amounts &= ~(15u << shift);
                    player_profiles[0].packed_amounts |= (amount & 15) << shift;
                    if (player_profiles[0].selected_item == (uint32)item)
                        player_profiles[0].selected_amount = (uint8)amount;
                    break;
                }
            }
            if (stage == 7 || !phase && stage >= 6)
            {
                amount = player_profiles[0].capacity_bonus;
                message = policy->capacity_limit < (sint32)amount ? 1589 : 1529;
                player_profiles[0].capacity_bonus = (uint8)(amount + 1);
                (*output) = (uint16)message;
                if (phase == 2 && message == 1529)
                    game_options.progress_state = (uint8)(game_options.progress_state + 1);
                break;
            }
            game_options.progress_state = (uint8)(game_options.progress_state + 1);
            ++stage;
        }
    }
    voice = 0;
    message = 0;
    level = ((sint8)game_options.difficulty);
    switch (level)
    {
        case 1:
            menu = 14;
            if (course_range_complete(28, 28))
            {
                menu = 12;
                game_options.event_round = (uint8)0;
                game_options.difficulty = (uint8)(game_options.difficulty + 1);
                game_options.flags = (uint8)(game_options.flags | 16);
                voice = 0x3330424A;
                message = 1194;
            }
            else
            {
                voice = 0x32305450;
                message = 1198;
            }
            break;
        case 2:
            if (course_range_complete(10, 18))
            {
                menu = 15;
                game_options.difficulty = (uint8)(game_options.difficulty + 1);
                voice = 0x3130424A;
                message = 1202;
            }
            else if (kind == 1 && (game_options.event_round == 3 || game_options.event_round == 6))
            {
                voice = game_options.event_round == 3 ? 0x31305450 : 0x31305053;
                message = game_options.event_round == 3 ? 1170 : 1182;
            }
            break;
        case 3:
            menu = 18;
            if (course_range_complete(29, 29))
            {
                menu = 16;
                game_options.event_round = (uint8)0;
                game_options.difficulty = (uint8)(game_options.difficulty + 1);
                game_options.flags = (uint8)(game_options.flags | 16);
                voice = 0x3530424A;
                message = 1206;
            }
            else
            {
                voice = 0x32305053;
                message = 1210;
            }
            break;
        case 4:
            if (course_range_complete(19, 27))
            {
                menu = 19;
                game_options.difficulty = (uint8)(game_options.difficulty + 1);
                game_options.flags = (uint8)(game_options.flags | 16);
                voice = 0x3230424A;
                message = 1214;
            }
            else if (kind == 1 && (game_options.event_round == 3 || game_options.event_round == 6))
            {
                voice = game_options.event_round == 3 ? 0x31305450 : 0x31305053;
                message = game_options.event_round == 3 ? 1174 : 1186;
            }
            break;
        case 5:
            menu = 23;
            if (course_range_complete(30, 30))
            {
                menu = 20;
                index = game_options.course_id;
                progress_byte = &game_progress.course_flags[(uint32)((sint32)(index << 24) >> 27)];
                *progress_byte = (uint8)(*progress_byte & ~(1 << (index & 7)));
            }
            else
            {
                voice = 0x3830424A;
                message = 1218;
            }
            break;
        default:
            if (course_range_complete(1, 9))
            {
                menu = 11;
                game_options.difficulty = (uint8)(game_options.difficulty + 1);
                voice = 0x3430424A;
                message = 1190;
            }
            else if (kind == 1 && (game_options.event_round == 3 || game_options.event_round == 6))
            {
                voice = game_options.event_round == 3 ? 0x31305450 : 0x31305053;
                message = game_options.event_round == 3 ? 1166 : 1178;
            }
            break;
    }
    if (message)
    {
        menu_asset_load(9, 1);
        menu_result_message.detail_image = voice;
        menu_result_message.text_id = (uint16)(message + (random_next() & 3));
    }
    if (!((sint16)menu_result_message.text_id))
    {
        if (kind == 1)
        {
            index = ((sint8)player_profiles[0].vehicle_type) != 0;
            menu_asset_load(index ? 27 : 26, 1);
            variant = random_next() & 7;
            if (variant >= 3)
                variant = random_next() & 7;
            menu_result_message.detail_image = (index ? resource_image_tag_groups[10].tags : resource_image_tag_groups[9].tags)[variant];
            extra = random_next() & 3;
            message = 4 * variant + ((!index && variant < 3) ? 1122 : 1134);
        }
        else if (kind == 2)
        {
            index = ((sint8)player_profiles[0].vehicle_type) != 0;
            menu_asset_load(index ? 29 : 28, 1);
            variant = random_next() % 10;
            if (variant >= 5)
                variant = random_next() % 10;
            menu_result_message.detail_image = (index ? resource_image_tag_groups[12].tags : resource_image_tag_groups[11].tags)[variant];
            extra = random_next() & 3;
            message = 4 * variant + ((!index && variant < 3) ? 1222 : 1234);
            menu_result_message.text_id = (uint16)(message + extra);
            if (variant >= 3 && variant < 5 && player_profiles[0].capacity_bonus < 2 && !extra)
            {
                sint32 consolation_level = (sint8)game_options.difficulty;
                XASSERT(consolation_level >= 0 && consolation_level < RESULT_DIFFICULTY_COUNT);

                player_profiles[0].capacity_bonus = (uint8)(player_profiles[0].capacity_bonus + (uint8)result_reward_policy[consolation_level].consolation_capacity);
            }
        }
        else
        {
            menu_asset_load(kind == 3 ? 20 : 23, 1);
            variant = random_next() % (kind == 3 ? 11 : 5);
            menu_result_message.detail_image = (kind == 3 ? resource_image_tag_groups[15].tags : resource_image_tag_groups[18].tags)[variant];
            extra = random_next() & 3;
            message = 4 * variant + (kind == 3 ? 1314 : 1274);
        }
        if (kind != 2)
            menu_result_message.text_id = (uint16)(message + extra);
    }
    menu_result_message.outcome_image = (kind == 1 ? 0x524E4E57 : kind == 2 ? 0x52534F4C : kind == 3 ? 0x44545342 : 0x444B5257);
    return menu;
}

/* RASHCDF.BIN:80099500..80099547, six story levels and their versus rounds */
const GAME_DIFFICULTY game_difficulty[GAME_DIFFICULTY_COUNT] = {
    {180, 18, 4, 4},
    {180, 18, 4, 4},
    {255, 19, 5, 5},
    {255, 19, 5, 5},
    {335, 20, 6, 6},
    {335, 20, 6, 6},
};

GAME_OPTIONS game_options;

RACE_RULES race_rules;

uint32 game_settings_set_defaults(void)
{
    uint32 audio_level;

    FUNCTION_MARKER(0x8007FDA8, "RASHCDF.BIN");
    game_options.mode = 32;
    game_options.local_players = (uint8)1;
    game_options.difficulty = (uint8)0;
    game_options.opponents = (uint8)1;
    game_options.traffic = (uint8)1;
    game_options.police = (uint8)1;
    audio_preferences.sound_mode = (uint8)1;
    game_options.viewport_mode = (uint8)0;
    game_options.session_setting = (uint8)1;
    game_options.saved_session_setting = (uint8)1;
    game_options.option_latch = (uint8)0;
    game_options.records_loaded = (uint8)0;
    game_options.changed = (uint8)0;
    game_options.player_count = (uint8)1;
    game_options.result_page = (uint8)0;
    for (uint32 profile_idx = 0; profile_idx < 6; ++profile_idx)
    {
        player_profiles[profile_idx].player_option = (uint8)1;
        player_profiles[profile_idx].pad_mode = (uint8)0;
    }
    for (uint32 level_idx = 0; level_idx < 7; ++level_idx)
    {
        audio_level = menu_volume_state.saved[level_idx].level;
        audio_preferences.levels[level_idx] = audio_level;
        audio_levels_set(level_idx, audio_level);
    }
    for (uint32 remaining_tracks = 18; remaining_tracks != 0; --remaining_tracks)
    {
        audio_preferences.music_enabled[remaining_tracks - 1] = (uint8)1;
    }
    uint32 demo_menu = random_next() % 6 + 32;
    game_options.demo_menu = (uint8)demo_menu;
    return demo_menu;
}

void game_settings_reset(void)
{
    FUNCTION_MARKER(0x80080CC8, "RASHCDF.BIN");
    memset(player_profiles, 0, sizeof(player_profiles));
    game_progress = (GAME_PROGRESS){0};
    game_options = (GAME_OPTIONS){0};
    audio_preferences = (AUDIO_PREFERENCES){0};
    memset(opponent_inventory, 0, sizeof(opponent_inventory));
}

void race_rules_reset(void)
{
    race_rules = (RACE_RULES){
        .police_enabled = 1,
        .traffic_enabled = 1,
        .time_limit_seconds = {120, 180},
        .event_delay_ticks = {65536, 262144},
        .mission_offset = 20,
        .collision_speed_scale = 96,
        .mission_target_distance = 64,
        .mission_normal_offset = 0,
        .mission_checkpoints = {{28u, 2025u}, {28u, 1975u}, {28u, 1925u}, {27u, 700u}, {27u, 1200u}},
        .damage_divisor = {8u, 8u, 8u},
        .rider_speed_scale_q7 = {120u, 112u, 120u},
        .actor_distance_limit_q16 = {11796480u, 14745600u, 18350080u},
        .police_flash_interval_ticks = {32768u, 32768u, 32768u},
        .police_flash_pause_ticks = {327680u, 327680u, 327680u},
        .police_flash_cycles = {3u, 3u, 3u},
        .single_pursuit_limit_seconds = {140u, 140u, 140u},
        .versus_pursuit_limit_seconds = {150u, 150u, 150u},
        .stationary_follow_distance = {327680u, 327680u, 327680u, 327680u, 327680u, 327680u},
        .pursuit_player_start_speed = {1179648u, 1179648u, 1179648u},
        .pursuit_rider_start_speed = {2621440u, 2621440u, 2621440u},
        .alternate_player_start_speed = {1179648u, 1179648u, 1179648u},
        .alternate_rider_start_speed = {2621440u, 2621440u, 2621440u},
        .rider_spawn_interval_ticks = {1966080u, 1966080u, 1966080u, 3932160u, 3932160u, 3932160u},
        .rider_spawn_distance = {7864320u, 7864320u, 7864320u},
        .rider_spawn_probability = {10u, 10u, 10u, 2u, 2u, 2u},
        .rider_respawn_speed = {1179648u, 1179648u, 1179648u},
        .recovery_wait_ticks = {327680u, 327680u, 327680u},
        .outcome_speed_blend_ticks = {327680u, 327680u, 327680u},
        .pursuit_finish_rank_offset = {4u, 4u, 4u},
        .following_separation_limit = {1310720u, 1966080u, 1966080u},
        .race_activation_delay_q16 = {655360u, 1966080u, 2097152u, 655360u, 655360u, 655360u, 655360u, 655360u, 655360u},
        .rider_speed_ramp_duration_q16 = {655360u, 1572864u, 1966080u, 655360u, 1572864u, 1966080u, 655360u, 1572864u, 1966080u},
        .rider_speed_ramp_interval_q16 = {65536u, 65536u, 131072u, 65536u, 65536u, 131072u, 65536u, 65536u, 131072u},
        .following_speed_margin = {163840u, 327680u, 163840u},
        .pursuit_intercept_distance_q16 = {196608u, 196608u, 196608u},
        .police_speed_decay_delay_q16 = {1966080u, 1966080u, 1966080u},
        .police_speed_decay_interval_q16 = {655360u, 655360u, 655360u},
        .police_speed_decay_step = {10u, 10u, 10u}
    };
}

static int race_rules_checkpoint_query(uint32 stage, RACE_MISSION_CHECKPOINT *checkpoint)
{
    uint32 rule_bits;

    if (stage < RACE_MISSION_CHECKPOINT_COUNT)
    {
        *checkpoint = race_rules.mission_checkpoints[stage];
        return 1;
    }
    /* Original checkpoint indexing also reaches the following rule tables */
    if (stage - 5 < 3)
        rule_bits = race_rules.damage_divisor[stage - 5];
    else if (stage - 8 < 3)
        rule_bits = race_rules.rider_speed_scale_q7[stage - 8];
    else if (stage - 11 < 3)
        rule_bits = race_rules.actor_distance_limit_q16[stage - 11];
    else
        return 0;
    checkpoint->route = (uint16)rule_bits;
    checkpoint->progress = (uint16)(rule_bits >> 16);
    return 1;
}

uint16 race_rules_checkpoint_route(uint32 stage)
{
    RACE_MISSION_CHECKPOINT checkpoint;
    int has_checkpoint = race_rules_checkpoint_query(stage, &checkpoint);
    XASSERT(has_checkpoint);

    return checkpoint.route;
}

uint16 race_rules_checkpoint_progress(uint32 stage)
{
    RACE_MISSION_CHECKPOINT checkpoint;
    int has_checkpoint = race_rules_checkpoint_query(stage, &checkpoint);
    XASSERT(has_checkpoint);

    return checkpoint.progress;
}

PLAYER_PROFILE player_profiles[6];
PLAYER_RANKING player_ranking;

void player_profile_set_result(RIDER_ACTOR *primary_rider, uint32 player)
{
    FUNCTION_MARKER(0x800C84C0, "RASHCDG.BIN");
    player_profiles[player].result_ticks = primary_rider->descriptor->finish_ticks;
    player_profiles[player].result_status = primary_rider->descriptor->rank;
}

ITEM_INVENTORY opponent_inventory[16];
