#include "runtime.h"
#include "hd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "race.h"
#include "audio.h"
#include "font.h"
#include "common.h"
#include "rider.h"
#include "render.h"
#include "scene_resources.h"
#include "environment.h"
#include "geometry.h"
#include "track_map.h"
#include "psx.h"
#include "camera.h"
#include "resource_io.h"
#include "mission_placements.h"
#include "resource_decoder.h"
#include "race_audio.h"
#include "effects.h"
#include "traffic.h"
#include "resource_stream.h"
#include "rider_body.h"
#include "actors.h"
#include "animation.h"
#include "xport.h"
#include "session.h"
#include "input.h"
#include "menu_input.h"
#include "menu_entries.h"
#include "audio_stream.h"
#include "model.h"
#include "race_hud.h"
#include "race_ui.h"
#include "scene_render.h"
#include "passing_actors.h"
#include "ambient_actors.h"
#include "menu.h"
#include "arena_actors.h"
#include "collision.h"
#include "road_route.h"

static void load_configuration(void);
static uint32 begin_streams(void);

static void reset_defaults(void)
{
    SESSION_STATE *state;

    FUNCTION_MARKER(0x8007F304, "RASHCDF.BIN");
    state = cur_session;
    state->reload_flags = (uint8)(state->reload_flags | 1);
    state = cur_session;
    state->reload_flags = (uint8)(state->reload_flags | 2);
    race_rules.police_enabled = 1;
    race_rules.traffic_enabled = 1;
    cur_session->opponent_flags = (uint8)3;
    cur_session->mission_phase = (uint8)0;
    cur_session->team_setting[0] = (uint8)0;
    state = cur_session;
    state->team_setting[1] = (uint8)0;
    return;
}

static uint32 target_for_course(sint32 course)
{
    FUNCTION_MARKER(0x8007F2A8, "RASHCDF.BIN");
    switch (course)
    {
        case 38:
        case 44:
        case 50:
            return 9;
        case 39:
        case 45:
        case 51:
            return 10;
        case 40:
        case 46:
        case 52:
            return 3;
        case 41:
        case 47:
        case 53:
            return 4;
        case 42:
        case 43:
        case 48:
        case 49:
        case 54:
        case 55:
            return 1;
        default:
            return 0;
    }
}

void race_setup_apply_menu(void)
{
    uint32 index;
    SESSION_STATE *state;
    uint32 mode;
    PLAYER_PROFILE *profile;
    RIDER_STATE *rider;
    SESSION_STATE *session;
    sint32 difficulty_setting;
    uint16 inventory_mask[2];
    uint8 sel_item[2];
    uint8 sel_amount[2];
    uint32 packed_amounts[2];

    FUNCTION_MARKER(0x8007F37C, "RASHCDF.BIN");
    if (session_state.race_control.demo_mode)
        return;
    reset_defaults();
    for (index = 0; index < 6; ++index)
    {
        memset(player_profiles[index].statistics, 0, sizeof(player_profiles[index].statistics));
    }
    index = 0;
    if (cur_session->pad_count)
        do
        {
            profile = &player_profiles[index];
            pad_input_set_mode(&pad_sampled[index], ((sint8)profile->pad_mode));
            uint32 actuator_enabled = ((sint8)profile->player_option);
            state = cur_session;
            pad_actuators[index].enabled = actuator_enabled;
            ++index;
        } while (index < state->pad_count);
    render_view_select(((sint8)game_options.viewport_mode));
    difficulty_setting = ((sint8)game_options.difficulty);
    state = cur_session;
    switch (difficulty_setting)
    {
        case 0:
        case 1:
            state->difficulty = 0;
            state->difficulty_setting = (uint16)0;
            break;
        case 2:
        case 3:
            state->difficulty = 1;
            state->difficulty_setting = (uint16)1;
            break;
        case 4:
            state->difficulty = 2;
            state->difficulty_setting = (uint16)2;
            break;
        case 5:
            state->difficulty_setting = (uint16)3;
            state->difficulty = 2;
            break;
        default:
            break;
    }
    cur_session->race_mode = ((uint8)game_options.mode);
    state = cur_session;
    state->course_id = ((sint8)game_options.course_id);
    state->event_round = game_options.event_round;
    state->reload_flags = (uint8)((game_options.flags & 16) ? (uint32)state->reload_flags | 1 : (uint32)state->reload_flags & 0xFE);
    state = cur_session;
    state->reload_flags = (uint8)((game_options.flags & 32) ? (uint32)state->reload_flags | 2 : (uint32)state->reload_flags & 0xFD);
    state = cur_session;
    state->rider[0] = ((sint8)player_profiles[0].rider);
    state->rider[1] = ((sint8)player_profiles[1].rider);
    if (((sint8)player_profiles[0].rider) != ((sint8)player_profiles[0].prev_rider))
    {
        state->reload_flags = (uint8)(state->reload_flags | 2);
        player_profiles[0].prev_rider = player_profiles[0].rider;
    }
    mode = game_options.mode;
    game_options.saved_session_setting = game_options.session_setting;
    if (mode == 32 && menu_keyboard_state.unlock_flags & 32)
        game_options.result_page = (uint8)4;
    if (mode == 1 || mode == 8 || mode == 32)
    {
        for (index = 0; index < (uint32)(mode == 8 ? 2 : 1); ++index)
        {
            profile = &player_profiles[index];
            inventory_mask[index] = profile->inventory_mask;
            sel_item[index] = profile->selected_item;
            sel_amount[index] = profile->selected_amount;
            packed_amounts[index] = profile->packed_amounts;
        }
        for (index = 0; index < (uint32)(mode == 8 ? 2 : 1); ++index)
        {
            rider = rider_states + index;
            rider->inventory.inventory_mask = inventory_mask[index];
            rider->inventory.selected_item = sel_item[index];
            rider->inventory.selected_amount = sel_amount[index];
            rider->inventory.packed_amounts = packed_amounts[index];
        }
    }
    switch (mode)
    {
        case 1:
            cur_session->player_count = 1;
            game_options.session_setting = (uint8)0;
            uint32 target_player = target_for_course(((sint8)game_options.course_id));
            cur_session->target_player = (uint8)target_player;
            difficulty_setting = ((sint8)game_options.difficulty);
            XASSERT(difficulty_setting >= 0 && difficulty_setting < GAME_DIFFICULTY_COUNT);
            uint32 mission_rounds = (uint8)game_difficulty[difficulty_setting].round_count;
            state = cur_session;
            game_options.round = (uint8)mission_rounds;
            state->round_count = (uint8)mission_rounds;
            difficulty_setting = ((sint8)game_options.difficulty);
            state = cur_session;
            XASSERT(difficulty_setting >= 0 && difficulty_setting < GAME_DIFFICULTY_COUNT);
            state->rider[0] = game_difficulty[difficulty_setting].rider;
            difficulty_setting = ((sint8)game_options.difficulty);
            XASSERT(difficulty_setting >= 0 && difficulty_setting < GAME_DIFFICULTY_COUNT);
            state->time_limit = (uint16)game_difficulty[difficulty_setting].time_limit_seconds;
            player_profiles[0].vehicle_variant = (uint8)2;
            return;
        case 4:
            state = cur_session;
            state->player_count = 1;
            profile = &player_profiles[game_options.active_player];
            state->rider[0] = ((sint8)profile->rider);
            game_options.session_setting = (uint8)0;
            state->reload_flags = (uint8)(state->reload_flags | 1);
            state = cur_session;
            state->reload_flags = (uint8)(state->reload_flags | 2);
            race_rules.traffic_enabled = ((sint8)game_options.traffic);
            uint32 police_enabled = ((sint8)game_options.police);
            race_rules.police_enabled = police_enabled;
            if (!police_enabled)
            {
                state = cur_session;
                state->opponent_flags = (uint8)(state->opponent_flags & 0xFD);
            }
            if (!((sint8)game_options.opponents))
            {
                state = cur_session;
                state->opponent_flags = (uint8)(state->opponent_flags & 0xFE);
            }
            player_profiles[0].vehicle_variant = (uint8)2;
            return;
        case 8:
            state = cur_session;
            state->player_count = 1;
            uint32 team_setting = player_profiles[0].team_setting;
            game_options.session_setting = (uint8)0;
            state->team_setting[0] = (uint8)team_setting;
            player_profiles[0].vehicle_variant = (uint8)2;
            player_profiles[1].vehicle_variant = (uint8)2;
            player_profiles[2].vehicle_variant = (uint8)2;
            player_profiles[3].vehicle_variant = (uint8)2;
            return;
        case 16:
            state = cur_session;
            state->reload_flags = (uint8)(state->reload_flags | 1);
            session = cur_session;
            state->player_count = 2;
            session->reload_flags = (uint8)(session->reload_flags | 2);
            player_profiles[0].vehicle_variant = (uint8)2;
            player_profiles[1].vehicle_variant = (uint8)2;
            return;
        case 17:
            state = cur_session;
            state->player_count = 2;
            difficulty_setting = ((sint8)game_options.difficulty);
            XASSERT(difficulty_setting >= 0 && difficulty_setting < GAME_DIFFICULTY_COUNT);
            uint32 versus_rounds = (uint8)game_difficulty[difficulty_setting].versus_round_count;
            game_options.round = (uint8)versus_rounds;
            state->round_count = (uint8)versus_rounds;
            state = cur_session;
            state->reload_flags = (uint8)(state->reload_flags | 1);
            state = cur_session;
            state->reload_flags = (uint8)(state->reload_flags | 2);
            cur_session->target_player = (uint8)(((sint8)player_profiles[0].rider) >= 18);
            player_profiles[0].vehicle_variant = (uint8)2;
            player_profiles[1].vehicle_variant = (uint8)2;
            return;
        case 24:
            state = cur_session;
            state->reload_flags = (uint8)(state->reload_flags | 1);
            session = cur_session;
            state->player_count = 2;
            session->reload_flags = (uint8)(session->reload_flags | 2);
            cur_session->team_setting[0] = player_profiles[0].team_setting;
            cur_session->team_setting[1] = player_profiles[1].team_setting;
            player_profiles[0].vehicle_variant = (uint8)2;
            player_profiles[1].vehicle_variant = (uint8)2;
            player_profiles[2].vehicle_variant = (uint8)2;
            player_profiles[3].vehicle_variant = (uint8)2;
            return;
        case 32:
            for (index = 0; index < 16; ++index)
            {
                rider = rider_states + index + 2;
                rider->inventory.inventory_mask = opponent_inventory[index].inventory_mask;
                rider->inventory.selected_item = opponent_inventory[index].selected_item;
                rider->inventory.selected_amount = opponent_inventory[index].selected_amount;
                rider->inventory.packed_amounts = opponent_inventory[index].packed_amounts;
            }
            difficulty_setting = ((sint8)game_options.difficulty);
            switch (difficulty_setting)
            {
                case 0:
                case 2:
                case 4:
                    cur_session->race_mode = (uint8)34;
                    break;
                case 1:
                    cur_session->race_mode = (uint8)36;
                    cur_session->time_limit = (uint16)140;
                    break;
                case 3:
                    cur_session->race_mode = (uint8)33;
                    break;
                case 5:
                    cur_session->race_mode = (uint8)44;
                    cur_session->team_setting[0] = (uint8)0;
                    cur_session->mission_phase = (uint8)0;
                    uint32 vehicle_type = ((sint8)player_profiles[0].vehicle_type);
                    race_rules.police_enabled = 0;
                    if (!vehicle_type)
                        player_profiles[0].rider = (uint8)8;
                    else if (vehicle_type == 1)
                        player_profiles[0].rider = (uint8)17;
                    cur_session->rider[0] = ((sint8)player_profiles[0].rider);
                    break;
                default:
                    break;
            }
            cur_session->player_count = 1;
            game_options.session_setting = (uint8)0;
            return;
        default:
            return;
    }
}

uint32 race_setup_restore_after_demo(void)
{
    SESSION_STATE *state;
    uint32 mode;
    uint32 return_entry;
    MENU_HEADER *menu;

    FUNCTION_MARKER(0x8007FD20, "RASHCDF.BIN");
    state = cur_session;
    mode = ((uint8)game_options.mode);
    session_state.race_control.demo_mode = 0;
    state->race_mode = (uint8)mode;
    state = cur_session;
    state->player_count = ((sint8)game_options.local_players);
    state->course_id = ((sint8)game_options.course_id);
    state->difficulty = ((sint8)game_options.difficulty);
    state->difficulty_setting = ((uint16)state->difficulty);
    state->rider[0] = ((sint8)player_profiles[0].rider);
    return_entry = game_options.return_entry;
    menu = menu_headers[(uint32)(sint32)((sint8)game_options.return_menu)];
    return_entry = ((sint8)return_entry);
    menu->selected = ((uint16)return_entry);
    return return_entry;
}

static void prepare_runtime(void)
{
    uint32 index;

    FUNCTION_MARKER(0x80063500, "RASHCDI.BIN");
    cur_session->mode = (uint8)3;
    audio_levels_suspend(1);
    audio_stream_mute(1);
    model_material_load_defaults();
    geometry_selection_init();
    effect_pool_prepare_scene();
    packet_queue_init();
    scene_resources_prepare_render();
    render_race_ordering_init();
    race_hud_init_packets();
    for (index = 0; index < 6; ++index)
    {
        memset(player_profiles[index].statistics, 0, sizeof(player_profiles[index].statistics));
    }
    font_init_race();
    pause_menu_begin();
    result_screen_begin();
    scene_resources_init_hook();
    resource_cache_start();
}

static void load_resources(void)
{
    FUNCTION_MARKER(0x800635D0, "RASHCDI.BIN");
    geometry_load_background(cur_session->difficulty);
    gamebin_load();
    geometry_load_traffic(cur_session->course_id);
    background_init();
    race_audio_load();
    race_hud_load_assets();
    font_system.race_font_id = ((sint8)font_load_race("gamefont.pfn", 1, 1));
    localization_load("gamestrg.loc");
    environment_tuning_load();
}

static void init_scene(void)
{
    SESSION_STATE *state;
    uint32 mode;
    const uint32 *table;
    RIDER_ACTOR *actor;
    RIDER_ACTOR *trailer;
    uint32 actor_count;
    uint32 display_count;
    uint32 extra;
    sint32 hazard = 1;
    FUNCTION_MARKER(0x80063670, "RASHCDI.BIN");
    session_state.race_timing.mission_start_ticks = 0;
    session_state.race_timing.startup_word = 0;
    state = cur_session;
    session_state.race_timing.time_limit_ticks = 0;
    mode = state->race_mode;
    state->race_ticks = 0;
    if (mode & 1)
    {
        table = mode & 16 ? race_rules.versus_pursuit_limit_seconds : race_rules.single_pursuit_limit_seconds;
        session_state.race_timing.time_limit_ticks = 300 * table[state->difficulty];
    }
    if (state->race_mode == 36)
        session_state.race_timing.time_limit_ticks = 300 * state->time_limit;
    if (state->race_mode == 33)
        session_state.race_timing.time_limit_ticks = 300 * race_rules.time_limit_seconds[0];
    if (state->race_mode == 44)
        session_state.race_timing.time_limit_ticks = 300 * race_rules.time_limit_seconds[1];
    animation_pool_init(&animation_pool);
    fight_data.reservation_addr = fight_data_load("DATA\\FIGHT");
    resource_graph_load();
    race_layout_prepare("DATA\\ROAD");
    begin_streams();
    resource_routes_preload_start();
    track_map_set_default_position(race_layout.start.route, race_layout.start.progress, race_layout.start.direction);
    load_configuration();
    if (cur_session->race_mode & 16)
        race_audio_select_vehicle_sample(0);
    else
    {
        hazard = traffic_select_choice();
        race_audio_select_vehicle_sample(hazard);
    }
    geometry_load_hazards(hazard);
    actor_count = actor_pool_state[1].active_count + 4 * session_state.race_control.extra_actors_enabled;
    actor_count += (uint32)cur_session->race_mode == 8 ? 2 : 1;
    if (cur_session->race_mode == 44)
        actor_count += 4;
    animation_pool_allocate(&animation_pool, actor_count);
    if (session_state.race_control.demo_mode)
        cur_session->pad_count = 4;
    else
    {
        actor = rider_actor_roots.primary;
        extra = 0;
        XASSERT(actor);

        if (rider_body_require(actor->motion.body)->action_flags & 16)
        {
            trailer = actor->motion.paired_rider;
            XASSERT(trailer);

            extra = (rider_body_require(trailer->motion.body)->action_flags & 64) == 0;
        }
        state = cur_session;
        actor = rider_actor_roots.secondary;
        if (actor)
        {
            display_count = extra + 2;
            extra = 0;
            if (rider_body_require(actor->motion.body)->action_flags & 16)
            {
                trailer = actor->motion.paired_rider;
                XASSERT(trailer);

                extra = (rider_body_require(trailer->motion.body)->action_flags & 64) == 0;
            }
            display_count += extra;
        }
        else
            display_count = extra + 1;
        state->pad_count = display_count;
        state = cur_session;
        if (state->pad_count >= 3)
            state->pad_count = 4;
    }
    if (!(cur_session->race_mode & 16))
        traffic_init();
    resource_route_bind_position(0, rider_actor_roots.primary ? &rider_actor_roots.primary->motion.spatial.road_position : NULL);
    resource_route_bind_position(1, rider_actor_roots.secondary ? &rider_actor_roots.secondary->motion.spatial.road_position : NULL);
    lens_flare_init();
    race_view_init(0);
    if (cur_session->player_count >= 2)
        race_view_init(1);
}

uint32 race_setup_begin_race(void)
{
    FUNCTION_MARKER(0x80063B90, "RASHCDI.BIN");
    cur_session->restart_pending = (uint8)1;
    session_state.race_control.extra_actors_enabled = !(cur_session->race_mode & 0x18);
    session_reset_timing();
    prepare_runtime();
    load_resources();
    init_scene();
    race_hud_reset_display();
    return vblank_begin_game();
}

static void stop_services(void)
{
    uint32 slot;
    FUNCTION_MARKER(0x8006335C, "RASHCDI.BIN");
    if (race_audio_players.items)
    {
        race_audio_player_stop(0);
        if (cur_session->player_count == 2)
            race_audio_player_stop(1);
    }
    for (slot = 0; slot < 8; ++slot)
    {
        if (race_audio_spatial.voices[0])
        {
            race_audio_spatial_stop(slot, 0);
            if (cur_session->player_count == 2)
                race_audio_spatial_stop(slot, 1);
        }
    }
    race_audio_spatial.last_throttled_sound_tick = cur_session->ticks;
    audio_voices_stop_all();
    audio_voices_reset_pool();
    animation_events_unload();
}

uint32 race_setup_release_resources(void)
{
    uint32 player;
    sint32 mode;
    FUNCTION_MARKER(0x80063A20, "RASHCDI.BIN");
    for (player = 0; player < cur_session->pad_count; ++player)
    {
        pad_motor_level(player, -1, 0);
        pad_motor_pulse(player, -1);
    }
    resource_cache_shutdown();
    heap_release(fight_data.reservation_addr);
    free(fight_data.events);
    fight_data.events = NULL;
    free(fight_data.file);
    fight_data.file = NULL;
    fight_data.file_bytes = 0;
    memset(fight_data.groups, 0, sizeof(fight_data.groups));
    track_map_close();
    race_layout_release();
    traffic_release();
    actor_pools_release();
    animation_pool_release(&animation_pool);
    geometry_catalogue_release_all();
    projected_workspace_release();
    packet_queue_close();
    race_hud_close();
    background_close();
    font_release_race();
    localization_release();
    stop_services();
    race_audio_release();
    resource_graph_release();
    mode = ((sint8)cur_session->mode);
    if (mode != 5 && mode != 2)
        return 2;
    loading_text_load();
    loading_bar_begin(2);
    panorama_stream.control.route_id = 0xFFFFFFFF;
    panorama_stream.control.route_position = 0xFFFFFFFF;
    return 0xFFFFFFFF;
}

void race_setup_restore_inventories(void)
{
    RIDER_STATE *rider;
    uint32 index;
    FUNCTION_MARKER(0x80063FA0, "RASHCDI.BIN");
    if (game_options.mode != 32)
        return;
    rider_states[0].inventory.inventory_mask = player_profiles[0].inventory_mask;
    rider_states[0].inventory.selected_item = player_profiles[0].selected_item;
    rider_states[0].inventory.selected_amount = player_profiles[0].selected_amount;
    rider_states[0].inventory.packed_amounts = player_profiles[0].packed_amounts;
    rider = rider_states + 2;
    for (index = 0; index < 16; ++index)
    {
        rider->inventory.inventory_mask = opponent_inventory[index].inventory_mask;
        rider->inventory.selected_item = opponent_inventory[index].selected_item;
        rider->inventory.selected_amount = opponent_inventory[index].selected_amount;
        rider->inventory.packed_amounts = opponent_inventory[index].packed_amounts;
        ++rider;
    }
}

static void load_configuration(void)
{
    uint8 configuration[292];
    char path[] = "DATA\\STARTDFA.BIN";
    SESSION_STATE *owner;
    uint8 *file = NULL;
    HEAP_BLOCK *reservation = NULL;
    uint32 bytes;
    uint32 selection;
    uint32 offset;
    uint32 counter;
    FUNCTION_MARKER(0x8006982C, "RASHCDI.BIN");
    owner = cur_session;
    if (owner->race_mode == 44)
    {
        owner->mission_phase = (uint8)0;
        mission_placements.travel_direction = (race_rules_checkpoint_progress(1) < race_rules_checkpoint_progress(0) ? 0xFFFFFFFF : 1);
        cur_session->team_setting[0] = (uint8)0;
        race_rules.police_enabled = 0;
    }
    actor_pools_allocate_secondary();
    actor_pools_init();
    path[sizeof("DATA\\STARTDF") - 1] = course_asset_players(cur_session) < 2 ? 'A' : 'B';
    {
        uint32 file_handle = data_file_open(path);
        reservation = 0;
        bytes = UINT32_MAX;
        if (file_handle != UINT32_MAX)
        {
            DATA_FILE *file_record = &data_files[file_handle];
            reservation = heap_alloc(file_record->size, 0);
            if (reservation)
            {
                file = malloc(file_record->size ? file_record->size : 1);
                XASSERT(file);

                bytes = data_file_read(file_handle, file, file_record->size);
            }
        }
        data_file_close(file_handle);
    }
    selection = cur_session->course_id;
    XASSERT((sint32)bytes >= 0 && reservation && selection && selection <= bytes / sizeof(configuration));
    offset = (selection - 1) * sizeof(configuration);
    memcpy(configuration, file + offset, sizeof(configuration));
    heap_release(reservation);
    free(file);
    counter = runtime_frame_sample() & 255;
    random_seed((3305 * counter) >> 6);
    rider_pool_load(configuration, sizeof(configuration));
    rider_reset_pool_motion();
    camera_init_race();
    if (cur_session->race_mode & 1)
        rider_init_pool_velocity();
    actor_pools_prepare_models(configuration);
    rider_tuning_load_speed_scales(configuration, sizeof(configuration) - 12);
    mission_placements_load(path);
    session_state.race_control.update_phase = 0;
    session_state.race_control.traffic_check_ticks[1] = 0;
    session_state.race_control.route_change_ticks = 0;
    session_state.race_control.wait_event_ticks = 0;
    session_state.race_control.outcome_ticks = 0;
    session_state.race_control.police_flash_ticks = 0;
    session_state.race_control.passing_elapsed_ticks = 0;
    session_state.race_control.scene_service_ticks = 0;
    session_state.race_control.traffic_check_ticks[0] = 0;
    session_state.race_control.phase_ticks = 0;
    session_state.race_control.traffic_cooldown_ticks[1] = 0xFFFF0000;
    session_state.race_control.traffic_cooldown_ticks[0] = 0xFFFF0000;
    session_state.race_control.last_pool3_spawn_tick = 0xFFFFFFFF;
    session_state.race_control.last_random_turn = (uint8)0;
}

static uint32 begin_streams(void)
{
    FUNCTION_MARKER(0x80022F78, "SLUS_010.53");
    if (cur_session->player_count == 1)
        music_stream_init();
    resource_routes_open();
    return read_jobs_abort(2);
}

/* Resident1432-byte race frame body. Game/SDK callees remain explicit. */

/* 80078AA8..80078B5C inside 80075EE0, not a complete function.
 * delta is the enclosing frame's stack argument at SP+0x88. */
static uint32 race_update_rider_movement(uint32 delta)
{
    sint32 remaining;
    uint32 index;
    rider_movement_queue.count = 0;
    remaining = *actor_pools[0].last_idx;
    index = 0;
    while (remaining >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && index < actor_pool_state[0].capacity && index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[index];
        if ((uint16)rider->motion.spatial.participation_flags.word)
        {
            RIDER_ACTOR *linked = rider->motion.paired_rider;
            rider->motion.spatial.previous_position = rider->motion.spatial.position;
            if (linked)
            {
                linked->motion.spatial.previous_position.x = linked->motion.spatial.position.x;
                linked = rider->motion.paired_rider;
                linked->motion.spatial.previous_position.y = linked->motion.spatial.position.y;
                linked = rider->motion.paired_rider;
                linked->motion.spatial.previous_position.z = linked->motion.spatial.position.z;
            }
            rider_update_motion_response(rider, delta);
        }
        --remaining;
        ++index;
    }
    return rider_update_pair_routes();
}

/* 80078AAC..80078B64; original entry requires a0=1F800000. */
uint32 race_movement_contact_block(uint32 delta)
{
    race_update_rider_movement(delta);
    return rider_update_road_surfaces();
}

/* 80078AB0..80078B74: original requires a0=1F800000, v1=800D0000. */
uint32 race_movement_route_block(uint32 delta)
{
    race_movement_contact_block(delta);
    rider_update_environment_flags();
    return rider_update_race_progress();
}

/* 80078AB4..80078BC8: entry a0=1F800000, v1=800D0000, s2=800CE4D0. */
uint32 race_movement_surface_block(uint32 delta)
{
    const sint32 *position;
    race_movement_route_block(delta);
    for (uint32 index = 0; index < rider_movement_queue.count; ++index)
    {
        RIDER_ACTOR *rider = rider_movement_queue.riders[index];
        position = (rider->motion.mode_flags & 0x600 ? rider->motion.spatial.position.values : rider->motion.spatial.collision.origin.values);
        rider_project_motion_on_surface(rider, position);
    }

    return 0;
}

/* 80078AB8..80078C10; entry also supplies v0=*800CE4DC. */
uint32 race_movement_placement_block(uint32 delta)
{
    race_movement_surface_block(delta);
    for (uint32 index = 0; index < rider_movement_queue.count; ++index)
    {
        rider_update_ground_orientation(rider_movement_queue.riders[index]);
    }
    return 0;
}

/* 80078ABC..80078C58; includes the independent active-object wheel pass. */
static void race_update_rider_wheels(uint32 delta)
{
    sint32 remaining;
    uint32 index;
    race_movement_placement_block(delta);
    remaining = *actor_pools[0].last_idx;
    index = 0;
    while (remaining >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && index < actor_pool_state[0].capacity && index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[index];
        if ((uint16)rider->motion.spatial.participation_flags.word)
            rider_update_wheel_pose(rider, delta);
        --remaining;
        ++index;
    }
    return;
}

/* 80078C58..80078C68: both passes reload the live actor table independently.
 * The caller's s4 is reset in the first jal delay slot; it is the subsequent
 * player-loop index, not an argument or a RAM write in this fragment. */
void race_activity_block(void)
{
    rider_refresh_pool_participation();
    rider_refresh_pool_bodies();
}

/* 80078AC0..80078C68, including all intervening movement/geometry passes. */
void race_movement_activity_block(uint32 delta)
{
    race_update_rider_wheels(delta);
    race_activity_block();
}

uint32 race_frame_update(void)
{
    sint32 view_width;
    sint32 view_height;

    FUNCTION_MARKER(0x80011C4C, "SLUS_010.53");
    SESSION_STATE *session;
    uint32 player_count;
    uint32 view_idx = 0;
    RIDER_ACTOR *player;
    RIDER_BODY_STATE *body;
    uint32 model_flags;
    RIDER_ACTOR *other;
    uint32 *ot;
    DRAWENV *draw_env;
    race_update_stream_pause_reason();
    session = cur_session;
    if (session->io_pause_reason)
    {
        if (session_state.race_control.demo_mode)
        {
            session->mode = ((uint8)2);
            cur_session->io_pause_reason = (uint16)0;
        }
        else if ((uint32)session->mode != 4)
        {
            session->io_resume_mode = session->mode;
            cur_session->mode = ((uint8)4);
            session = cur_session;
            session->io_pause_resolved = (uint16)0;
            session->io_pause_ticks = session->ticks;
            audio_levels_suspend(1);
            audio_stream_mute(1);
        }
    }
    else if ((uint32)session->mode == 4)
    {
        session->io_pause_resolved = (uint16)1;
        if ((uint32)session->io_resume_mode == 1)
        {
            session->mode = ((uint8)3);
            audio_levels_suspend(1);
            audio_stream_mute(1);
        }
        else
        {
            session->mode = session->io_resume_mode;
            audio_levels_suspend((uint32)cur_session->io_resume_mode == 3);
            audio_stream_mute((uint32)cur_session->io_resume_mode == 3);
        }
    }
    if ((uint32)cur_session->mode == 1)
    {
        race_step_simulation();
        scene_update_visibility();
    }
    animation_pool_dispatch_events(&animation_pool);
    if ((uint32)cur_session->mode == 1 || ((sint32)session_state.race_control.transition_ticks) > 0)
    {
        animation_pool_step(&animation_pool);
        scene_commit_animation_positions();
    }
    hd_pause_capture_begin();
    render_race_ordering_begin();
    player_count = cur_session->player_count;
    if (player_count)
        do
        {
            XASSERT(view_idx < CAMERA_COUNT);

            if (player_count == 2)
            {
                const PSX_RECT *clip_rect = &render_context.active_view->clip[view_idx];
                const DVECTOR *geom_offset = &render_context.active_view->gte_offset[view_idx];
                sint32 x = ((uint32)(((sint32)((uint32)((uint16)clip_rect->x) << 16)) / 65536)) + (view_width = ((sint32)((uint32)((uint16)clip_rect->w) << 16)) / 65536, ((uint32)(view_width >= 0 ? view_width / 2 : -1 - (-1 - view_width) / 2))) + ((uint32)(((sint32)((uint32)((uint16)geom_offset->vx) << 16)) / 65536));
                sint32 y = ((uint32)(((sint32)((uint32)((uint16)clip_rect->y) << 16)) / 65536)) + (view_height = ((sint32)((uint32)((uint16)clip_rect->h) << 16)) / 65536, ((uint32)(view_height >= 0 ? view_height / 2 : -1 - (-1 - view_height) / 2))) + ((uint32)(((sint32)((uint32)((uint16)geom_offset->vy) << 16)) / 65536));
                SetGeomOffset(x, y);
                if ((uint32)cur_session->race_mode != 24)
                {
                    player = rider_actor_roots.players[view_idx];
                    XASSERT(player);

                    model_flags = player->motion.model.flags;
                    if (model_flags & 2048)
                    {
                        body = player->motion.body;
                        XASSERT(body);

                        player->motion.model.flags = model_flags ^ 2048;
                        body->model.flags ^= 2048;
                        other = rider_actor_roots.players[view_idx ^ 1];
                        XASSERT(other);

                        model_flags = other->motion.model.flags;
                        body = other->motion.body;
                        XASSERT(body);

                        other->motion.model.flags = model_flags ^ 2048;
                        body->model.flags ^= 2048;
                    }
                }
            }
            race_view_prepare(view_idx);
            hd_camera_capture(view_idx);
            model_render_queue_clear();
            player = rider_actor_roots.players[view_idx];
            XASSERT(player);

            if (player->motion.descriptor.state.tag < cur_session->player_count && (uint32)rider_states[view_idx].rank == 255)
                effect_spawn_burst(&player->motion.model, 3, 600, 0);
            race_prepare_actor_views(view_idx);
            scene_resources_prepare_selected(view_idx);
            render_draw_background(view_idx);
            if (traffic_state.active_count)
                traffic_prepare_models(view_idx);
            scene_render_draw_selected(view_idx);
            render_draw_flare(view_idx);
            if (lens_flare.visible[view_idx])
                lens_flare_readback(view_idx, render_context.active_draw);
            player_count = cur_session->player_count;
            ++view_idx;
        } while (view_idx < player_count);
    SetGeomOffset(192, 120);
    render_frame_hook();
    XASSERT(render_context.fixed_packets);

    DR_MODE *draw_mode = &render_context.fixed_packets->frame_draw_mode;
    uint32 draw_mode_addr = gpu_packet_link((uintptr)draw_mode);
    (void)SetDrawMode1(draw_mode, 1, 1, 0);
    ot = render_context.race_ordering.frame_ot;
    draw_mode->tag = ot[11] | 0x01000000;
    draw_env = render_context.active_draw;
    ot[11] = draw_mode_addr & 0x00FFFFFF;
    render_draw_area(((sint32)((uint32)((uint16)draw_env->clip.x) << 16)) / 65536, ((sint32)((uint32)((uint16)draw_env->clip.y) << 16)) / 65536, 384, 240, ot + 11);
    race_hud_draw();
    session = cur_session;
    if ((uint32)session->mode == 6)
    {
        if (session->race_mode & 1 && session_state.race_control.outcome_flags)
            session_state.race_control.outcome_flags = 0;
        result_screen_update();
    }
    else if (((uint32)session->mode - 3 & 255) < 2)
        pause_menu_update();
    hd_ui_observe(render_context.race_ordering.frame_ot + 8);
    hd_og_submit(render_context.race_ordering.frame_ot + 11);
    hd_pause_capture_end();
    render_clear_ready();
    return race_audio_update();
}

/* 80078C68..80078D84: final player loop, before restoring caller registers. */
uint32 race_player_tail(uint32 delta)
{
    uint32 count;
    uint32 index = 0;
    CAMERA *player;
    RIDER_ACTOR *actor;
    RIDER_BODY_STATE *body;
    uint32 driving;
    uint32 travel_delta;
    if (!cur_session->player_count)
        return 0x800D0000;
    do
    {
        XASSERT(index < CAMERA_COUNT);

        player = &cameras[index];
        actor = rider_actor_roots.players[index];
        XASSERT(actor);

        body = actor->motion.body;
        XASSERT(body);

        driving = body->mode < 3;
        if (driving)
        {
            travel_delta = (uint32)fixed_mul(actor->motion.spatial.speed, delta);
            travel_delta = travel_delta >> 8 | ((travel_delta & 0x80000000) ? 0xff000000 : 0);
            session_state.race_timing.travel_distance[index] += travel_delta;
        }
        body = actor->motion.body;
        XASSERT(body);

        if (body->flags & 0x80000 && player->mode != 6)
        {
            if ((sint32)player->director.play_ticks > 0x30000 || driving && (sint32)actor->motion.model.view_distance[index] >= 4801)
                rider_begin_finish(actor, 10);
            else
                player->director.play_ticks += delta;
        }
        count = cur_session->player_count;
        ++index;
    } while (index < count);
    return 0;
}

/* Final section of 80075EE0, through the player loop before its epilogue. */
uint32 race_movement_player_block(uint32 delta)
{
    race_movement_activity_block(delta);
    return race_player_tail(delta);
}

void render_race_ordering_init(void)
{
    uint32 buffer;
    uint32 page;
    uint32 selected;
    uint32 *table;

    FUNCTION_MARKER(0x80063E48, "RASHCDI.BIN");
    XASSERT(render_context.ordering_tables);

    render_context.race_ordering.buffer_idx = (uint8)0;
    render_context.race_ordering.submit_state = (uint32)0;
    for (buffer = 0; buffer < 2; ++buffer)
    {
        for (page = 0; page < 2; ++page)
        {
            gpu_clear_ot(render_context.ordering_tables->viewport[page][buffer], 5);
            gpu_clear_ot(&render_context.ordering_tables->single[page][buffer], 1);
        }
    }
    selected = ((sint8)render_context.race_ordering.buffer_idx);
    render_context.race_ordering.viewport_ot = render_context.ordering_tables->viewport[selected][0];
    render_context.race_ordering.single_ot = render_context.ordering_tables->single[selected];
    gpu_clear_ot(render_context.ordering_tables->frame[0], 12);
    gpu_clear_ot(render_context.ordering_tables->frame[1], 12);
    table = render_context.ordering_tables->frame[(uint32)((sint8)render_context.race_ordering.buffer_idx)];
    render_context.race_ordering.frame_ot = table;
    render_context.race_ordering.effect_ot[0] = table + 10;
    render_context.race_ordering.effect_ot[1] = table + 9;
    render_context.race_ordering.player_hud_ot[0] = table + 8;
    render_context.race_ordering.player_hud_ot[1] = table + 7;
}

/* 80012524..80012648: MIPS-audited update dispatcher; callee proof is separate. */

uint32 race_step_simulation(void)
{
    FUNCTION_MARKER(0x80012524, "SLUS_010.53");
    SESSION_STATE *state = cur_session;
    uint32 delta = state->frame_ticks;
    uint32 scaled, index = 0, count;
    if (!delta)
    {
        state->step_ticks = 0;
        return 1;
    }
    if (((sint32)delta) >= 31)
        delta = 30;
    state->step_ticks = delta;
    scaled = 218 * delta;
    (void)0;
    state->race_ticks += delta;
    race_step_actor_simulation(scaled);
    if (!cur_session->player_count)
        return 0;
    do
    {
        CAMERA *camera;
        XASSERT(index < CAMERA_COUNT);

        camera = &cameras[index];
        camera->spatial.previous_position.z = camera->spatial.position.z;
        camera->spatial.previous_position.x = camera->spatial.position.x;
        camera->spatial.previous_position.y = camera->spatial.position.y;
        camera_update(camera, scaled);
        if (camera->flags & 256 && camera_resolve_contact(camera))
            camera_aim_step(camera);
        count = cur_session->player_count;
        ++index;
    } while (index < count);
    return 0;
}

uint32 scene_commit_animation_positions(void)
{
    uint32 count = actor_pool_state[1].active_count;
    uint32 index;
    FUNCTION_MARKER(0x8001264C, "SLUS_010.53");
    XASSERT(count <= actor_pool_state[1].capacity && count <= RIDER_ACTOR_LIMIT && (!count || actor_pool_state[1].allocation.reservation));

    for (index = 0; index < count; ++index)
    {
        RIDER_BODY_STATE *body = &rider_body_states[index];
        if (body->action_selection & 0x80000000)
        {
            body->spatial.speed = 0;
            body->spatial.position.x = body->model.display_position.x * 1024;
            body->flags |= 2;
            body->spatial.position.z = body->model.display_position.z * 1024;
        }
        body->action_selection &= 0x00FFFFFF;
    }
    if (actor_pool_state[2].allocation.reservation)
    {
        for (index = 0; index < AMBIENT_ACTOR_LIMIT; ++index)
        {
            AMBIENT_ACTOR_STATE *ambient = &ambient_actor_states[index];
            if (ambient->action_selection & 0x80000000)
            {
                if (!(ambient->spatial.surface_contact.state.flags & 1))
                {
                    ambient->spatial.position.x = ambient->model.display_position.x * 1024;
                    ambient->spatial.position.z = ambient->model.display_position.z * 1024;
                }
                ambient->contact_flags |= 2;
            }
            ambient->action_selection &= 0x00FFFFFF;
        }
    }
    return 0;
}

uint32 scene_update_visibility(void);
static uint32 update_view_distances(const sint32 position[3], uint32 distances[2]);

RACE_VIEW race_view_records[2];
RACE_VIEW *race_views[2];

uint32 matrix_transpose_basis(const sint16 source[9], sint16 output[9])
{
    uint32 basis_zz;

    FUNCTION_MARKER(0x80070F9C, "RASHCDG.BIN");
    output[0] = source[0];
    output[3] = source[1];
    output[6] = source[2];
    output[1] = source[3];
    output[4] = source[4];
    output[7] = source[5];
    output[2] = source[6];
    output[5] = source[7];
    basis_zz = (uint16)source[8];
    output[8] = (uint16)basis_zz;
    return ((sint16)basis_zz);
}

void race_view_init(uint32 player)
{
    RACE_VIEW **slot = &race_views[player];
    RACE_VIEW *entry;
    FUNCTION_MARKER(0x8005CEE0, "RASHCDI.BIN");
    *slot = &race_view_records[0];
    race_views[1] = &race_view_records[1];
    (*slot)->mode = 0;
    (*slot)->projection_distance = 237;
    (*slot)->near_depth = 40;
    (*slot)->far_depth = 32767;
    entry = *slot;
    entry->scale[2] = 64;
    entry->scale[1] = 64;
    entry->scale[0] = 64;
    (*slot)->rotation.matrix.m[0][1] = 0;
    (*slot)->rotation.matrix.m[0][2] = 0;
    (*slot)->rotation.matrix.m[1][0] = 0;
    (*slot)->rotation.matrix.m[1][2] = 0;
    (*slot)->rotation.matrix.m[2][0] = 0;
    (*slot)->rotation.matrix.m[2][1] = 0;
    (*slot)->rotation.matrix.m[0][0] = ONE;
    (*slot)->rotation.matrix.m[1][1] = ONE;
    (*slot)->rotation.matrix.m[2][2] = ONE;
    (*slot)->rotation.matrix.t[0] = 0;
    (*slot)->rotation.matrix.t[1] = 0;
    (*slot)->rotation.matrix.t[2] = 0;
    render_set_projection_distance((*slot)->projection_distance);
    render_set_projection_size(384, 240);
}

uint32 race_view_prepare(uint32 argument);
static uint32 race_view_update(uint32 player_index);
static void prepare_linked_body_view(RIDER_ACTOR *root, uint32 player_index);
uint32 race_prepare_actor_views(uint32 player_index);
static sint32 clamp(sint32 value, sint32 minimum, sint32 maximum);
static uint32 rider_prepare_model_view(struct RIDER_ACTOR *actor_rider_owner, uint32 player_index);

uint32 race_view_prepare(uint32 argument)
{
    FUNCTION_MARKER(0x8002F2E8, "SLUS_010.53");
    return race_view_update(argument);
}

static uint32 race_view_update(uint32 player_index)
{
    XASSERT(player_index < CAMERA_COUNT);

    const CAMERA *camera = &cameras[player_index];
    RACE_VIEW *record = race_views[player_index];
    uint32 index;
    uint32 yaw;

    FUNCTION_MARKER(0x8002F17C, "SLUS_010.53");
    XASSERT(record);

    matrix_transpose_basis(camera->spatial.world_basis.values, record->basis.coefficients);
    TransposeMatrix(&record->basis.matrix, &record->rotation.matrix);
    for (index = 0; index != 3; ++index)
    {
        uint32 scaled = fixed_asr(((sint16)((uint16)record->rotation.matrix.m[1][index])) * 3413, 12);

        record->rotation.matrix.m[1][index] = ((uint16)scaled);
    }
    record->position[0] = camera->spatial.position.x;
    record->position[1] = camera->spatial.position.y;
    record->position[2] = camera->spatial.position.z;
    record->scaled_position[0] = fixed_asr(record->position[0], 10);
    record->scaled_position[1] = fixed_asr(record->position[1], 10);
    record->scaled_position[2] = fixed_asr(record->position[2], 10);
    yaw = (uint16)camera->aim.yaw;
    record->yaw = ((uint16)yaw);
    return yaw;
}

static void prepare_linked_body_view(RIDER_ACTOR *root, uint32 player_index)
{
    if (!root)
        return;
    RIDER_BODY_STATE *body = root->motion.body;
    rider_body_require(body);
    if (!(body->action_flags & 0x10))
        return;
    RIDER_ACTOR *linked = root->motion.paired_rider;
    XASSERT(linked);

    body = linked->motion.body;
    rider_body_require(body);
    if (body->mode < 3)
        return;
    actor_refresh_scene_block(&body->descriptor, &body->spatial, &body->model);
    rider_body_prepare_view(body, player_index);
}

uint32 race_prepare_actor_views(uint32 player_index)
{
    sint32 remaining;
    uint32 index, group;

    FUNCTION_MARKER(0x8008D56C, "RASHCDG.BIN");
    XASSERT(player_index < CAMERA_COUNT);

    CAMERA *camera = &cameras[player_index];
    actor_refresh_scene_block(&camera->descriptor, &camera->spatial, NULL);
    remaining = actor_pool_state[0].last_idx;
    index = 0;
    while (remaining >= 0)
    {
        XASSERT(index < RIDER_ACTOR_LIMIT && index < actor_pool_state[0].capacity && actor_pool_state[0].allocation.reservation);

        RIDER_ACTOR *rider = &rider_actors[index];
        if ((uint16)rider->motion.spatial.participation_flags.word && (sint32)actor_refresh_scene_block(&rider->motion.descriptor, &rider->motion.spatial, &rider->motion.model) > 0)
            rider_prepare_model_view(rider, player_index);
        RIDER_BODY_STATE *body = rider->motion.body;
        rider_body_require(body);
        if (body->mode < 3)
            body->descriptor.state.scene_id = rider->motion.descriptor.state.scene_id;
        else if ((uint16)body->spatial.participation_flags.word && (sint32)actor_refresh_scene_block(&body->descriptor, &body->spatial, &body->model) > 0)
            rider_body_prepare_view(body, player_index);
        ++index;
        --remaining;
    }
    prepare_linked_body_view(rider_actor_roots.primary, player_index);
    prepare_linked_body_view(rider_actor_roots.secondary, player_index);
    for (group = 2; group != 6; ++group)
    {
        remaining = actor_pool_state[group].last_idx;
        index = 0;
        while (remaining >= 0)
        {
            ACTOR_DESCRIPTOR *descriptor;
            ACTOR_SPATIAL *spatial;
            MODEL_BINDING *model;
            switch (group)
            {
                case 2:
                    XASSERT(index < AMBIENT_ACTOR_LIMIT && actor_pool_state[2].allocation.reservation);

                    descriptor = &ambient_actor_states[index].descriptor;
                    spatial = &ambient_actor_states[index].spatial;
                    model = &ambient_actor_states[index].model;
                    break;
                case 3:
                    XASSERT(index < PASSING_ACTOR_LIMIT);

                    descriptor = &passing_actor_states[index].descriptor;
                    spatial = &passing_actor_states[index].spatial;
                    model = &passing_actor_states[index].model;
                    break;
                case 4:
                    XASSERT(index < ARENA_FORWARD_ACTOR_COUNT && actor_pool_state[4].allocation.arena);

                    descriptor = &arena_forward_actors[index].descriptor;
                    spatial = &arena_forward_actors[index].spatial;
                    model = &arena_forward_actors[index].model;
                    break;
                case 5:
                    XASSERT(index < ARENA_REVERSE_ACTOR_COUNT && actor_pool_state[5].allocation.arena);

                    descriptor = &arena_reverse_actors[index].descriptor;
                    spatial = &arena_reverse_actors[index].spatial;
                    model = &arena_reverse_actors[index].model;
                    break;
                default:
                    XASSERT(0);
            }
            if (descriptor->state.tag && (sint32)actor_refresh_scene_block(descriptor, spatial, model) > 0)
            {
                sint16 *output = model->basis_coefficients;
                model->display_position.x = fixed_asr(spatial->position.x, 10);
                model->display_position.y = fixed_asr(spatial->position.y, 10);
                model->display_position.z = fixed_asr(spatial->position.z, 10);
                if ((sint8)model->transform_mode != 3)
                {
                    MODEL_TRANSFORM_RANGE model_transforms = model->transforms;
                    output = model_transform_rotation(&model_transforms, 0);
                }
                matrix_transpose_basis(spatial->world_basis.values, output);
                model_prepare_view(model, player_index);
            }
            ++index;
            --remaining;
        }
    }
    return 0;
}

static sint32 clamp(sint32 value, sint32 minimum, sint32 maximum)
{
    if (value < minimum)
        return minimum;
    if (value > maximum)
        return maximum;
    return value;
}

static uint32 rider_prepare_model_view(struct RIDER_ACTOR *actor_rider_owner, uint32 player_index)
{
    RIDER_PHYSICS *specification = actor_rider_owner->physics;
    sint16 *output = actor_rider_owner->motion.model.basis_coefficients;

    FUNCTION_MARKER(0x80084E10, "RASHCDG.BIN");
    actor_rider_owner->motion.model.display_position.x = fixed_asr(actor_rider_owner->motion.spatial.position.x, 10);
    actor_rider_owner->motion.model.display_position.y = fixed_asr(actor_rider_owner->motion.spatial.position.y, 10);
    actor_rider_owner->motion.model.display_position.z = fixed_asr(actor_rider_owner->motion.spatial.position.z, 10);
    if (((sint8)actor_rider_owner->motion.model.transform_mode) != 3)
    {
        MODEL_TRANSFORM_RANGE model_transforms = actor_rider_owner->motion.model.transforms;
        output = model_transform_rotation(&model_transforms, 0);
    }
    matrix_transpose_basis(actor_rider_owner->motion.spatial.world_basis.values, output);
    if (((sint8)cur_session->mode) != 3 && ((sint8)actor_rider_owner->motion.model.part_idx) < 2)
    {
        sint32 target = 0;
        sint32 steering;
        sint32 roll = 0;
        RIDER_ACTOR *linked;

        MODEL_TRANSFORM_RANGE steering_transforms = actor_rider_owner->motion.model.transforms;
        (void)(uint32)model_rotation_from_angles(0, actor_rider_owner->pose.steer_angle, 0, model_transform_rotation(&steering_transforms, 1));
        if (!(actor_rider_owner->motion.mode_flags & 0x600))
        {
            if (actor_rider_owner->controls.lean_lift)
            {
                sint32 angle = (sint16)actor_rider_owner->pose.lean_angle;

                if ((sint32)actor_rider_owner->controls.pitch_angle > 0 || angle > 0)
                    target = specification->positive_lean_limit;
                else if ((sint32)actor_rider_owner->controls.pitch_angle < 0 || angle < 0)
                    target = specification->negative_lean_limit;
            }
            else
            {
                sint32 lower = specification->negative_lean_limit;
                sint32 upper = specification->positive_lean_limit;
                sint32 phase = fixed_asin_angle(actor_rider_owner->motion.spatial.collision.basis.values[7] * 16);
                sint32 curve = 2 * (phase - (sint16)actor_rider_owner->pose.ground_pitch);
                sint32 desired;
                sint32 velocity = actor_rider_owner->controls.lean_input;

                curve = clamp(curve, -lower, upper);
                if (actor_rider_owner->motion.state_flags & 0x20)
                    desired = upper;
                else if (actor_rider_owner->motion.state_flags & 0x40)
                    desired = -lower;
                else if (velocity > 0)
                    desired = ((sint32)fixed_mul(velocity, upper << 16)) >> 16;
                else if (velocity < 0)
                    desired = ((sint32)fixed_mul(velocity, lower << 16)) >> 16;
                else
                    desired = 0;
                target = desired;
                if ((curve ^ desired) >= 0)
                    target = desired <= 0 ? (curve < desired ? curve : desired) : (desired >= curve ? desired : curve);
            }
        }
        steering = actor_rider_owner->pose.lean_rate;
        steering += (((sint32)fixed_mul(245760, (target - (sint16)actor_rider_owner->pose.lean_angle) << 16)) - ((sint32)fixed_mul(22937, (sint16)actor_rider_owner->pose.lean_rate << 16))) >> 16;
        actor_rider_owner->pose.lean_rate = ((uint16)steering);
        actor_rider_owner->pose.lean_angle = ((uint16)(actor_rider_owner->pose.lean_angle + (sint16)steering / 20));
        linked = actor_rider_owner->motion.paired_rider;
        if (linked)
        {
            sint32 target_roll = 0;
            sint32 velocity;

            if (!(actor_rider_owner->motion.mode_flags & 0x700))
            {
                velocity = actor_rider_owner->dynamics.bank_angle;
                if (velocity <= 0)
                    target_roll = -velocity / 3;
                else
                    target_roll = ((sint32)((uint32)actor_rider_owner->motion.spatial.motion_response.state.accumulator)) / 4;
            }
            velocity = (sint32)((uint32)linked->dynamics.steer_accel) + ((sint32)fixed_mul(245760, target_roll - ((sint32)((uint32)linked->dynamics.steer_rate)))) - ((sint32)fixed_mul(0x4000, linked->dynamics.steer_accel));
            linked->dynamics.steer_accel = velocity;
            roll = clamp(((sint32)((uint32)linked->dynamics.steer_rate)) + velocity / 20, -13725, 13725);
            linked->dynamics.steer_rate = roll;
            roll = -(sint32)fixed_asr((uint32)(652 * roll), 16);
        }
        MODEL_TRANSFORM_RANGE lean_transforms = actor_rider_owner->motion.model.transforms;
        (void)(uint32)model_rotation_from_angles(((sint16)actor_rider_owner->pose.lean_angle), 0, roll, model_transform_rotation(&lean_transforms, 2));
    }
    return model_prepare_view(&actor_rider_owner->motion.model, player_index);
}

uint32 scene_update_visibility(void)
{
    uint32 rider_index = 0;
    sint32 count = *actor_pools[0].last_idx;
    uint32 players = cur_session->player_count;
    uint16 *visible_counts = session_state.race_control.rider_visibility_counts;
    uint16 prior_second = visible_counts[1];
    uint16 prior_first = (uint16)(visible_counts[0] - prior_second);

    FUNCTION_MARKER(0x8008CFDC, "RASHCDG.BIN");
    visible_counts[1] = 0;
    visible_counts[0] = 0;
    while (count-- >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && rider_index < actor_pool_state[0].capacity && rider_index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[rider_index];
        ACTOR_SPATIAL *spatial = &rider->motion.spatial;
        MODEL_BINDING *model = &rider->motion.model;
        if ((uint16)spatial->participation_flags.word)
        {
            unsigned player_index;
            update_view_distances(spatial->position.values, model->view_distance);
            model_update_lod(model, players);
            for (player_index = 0; player_index < players; ++player_index)
            {
                XASSERT(player_index < CAMERA_COUNT);

                const CAMERA *camera = &cameras[player_index];
                uint16 actor_flags = (uint16)spatial->participation_flags.word;
                if (camera->flags & 1)
                    visible_counts[player_index] = player_index ? prior_second : prior_first;
                else
                {
                    uint32 close = (sint32)(spatial->race_progress - (uint32)camera->spatial.race_progress) < 8192;
                    sint32 visibility = model->view_distance[player_index];
                    actor_flags = (uint16)(actor_flags & ~(16u << player_index));
                    spatial->participation_flags.word = spatial->participation_flags.word & 0xFFFF0000 | actor_flags;
                    if (visibility < (close ? 4096 : 768))
                    {
                        uint8 level;
                        if (!close)
                            visibility += 4096;
                        level = (uint8)(visibility >> 6);
                        if (actor_flags & 0x10 && rider->pose.visibility_level < level)
                            level = rider->pose.visibility_level;
                        rider->pose.visibility_level = level;
                        ++visible_counts[player_index];
                        spatial->participation_flags.word = spatial->participation_flags.word & 0xFFFF0000 | (uint16)((uint16)spatial->participation_flags.word | 16u << player_index);
                    }
                }
            }
        }
        {
            RIDER_BODY_STATE *body = rider->motion.body;
            XASSERT(body);

            if ((uint16)body->spatial.participation_flags.word)
            {
                if (body->mode >= 3)
                    update_view_distances(body->spatial.position.values, body->model.view_distance);
                else
                {
                    body->model.view_distance[0] = model->view_distance[0];
                    body->model.view_distance[1] = model->view_distance[1];
                }
                model_update_lod(&body->model, players);
            }
        }
        ++rider_index;
    }
    visible_counts[0] = (uint16)(visible_counts[0] + visible_counts[1]);
    {
        uint32 root_idx;
        for (root_idx = 0; root_idx < 2; ++root_idx)
        {
            RIDER_ACTOR *source_rider = root_idx ? rider_actor_roots.secondary : rider_actor_roots.primary;
            if (root_idx && !source_rider)
                continue;
            XASSERT(source_rider);
            RIDER_BODY_STATE *source_body = source_rider->motion.body;
            XASSERT(source_body);
            if (!(source_body->action_flags & 0x10))
                continue;
            RIDER_ACTOR *paired_rider = source_rider->motion.paired_rider;
            XASSERT(paired_rider);
            RIDER_BODY_STATE *paired_body = paired_rider->motion.body;
            XASSERT(paired_body);
            if (paired_body->mode < 3)
            {
                paired_body->model.view_distance[0] = source_rider->motion.model.view_distance[0];
                paired_body->model.view_distance[1] = source_rider->motion.model.view_distance[1];
            }
            else
                update_view_distances(paired_body->spatial.position.values, paired_body->model.view_distance);
            source_rider = root_idx ? rider_actor_roots.secondary : rider_actor_roots.primary;
            XASSERT(source_rider);
            paired_rider = source_rider->motion.paired_rider;
            XASSERT(paired_rider);
            paired_body = paired_rider->motion.body;
            XASSERT(paired_body);
            model_update_lod(&paired_body->model, cur_session->player_count);
        }
    }
    {
        unsigned list_index;
        for (list_index = 0; list_index < 4; ++list_index)
        {
            uint32 index = 0;
            sint32 item_count = actor_pool_state[list_index + 2].last_idx;
            while (item_count-- >= 0)
            {
                MODEL_BINDING *model;
                const ACTOR_DESCRIPTOR *descriptor;
                const ACTOR_SPATIAL *spatial;
                switch (list_index)
                {
                    case 0:
                        XASSERT(index < AMBIENT_ACTOR_LIMIT && actor_pool_state[2].allocation.reservation);

                        model = &ambient_actor_states[index].model;
                        descriptor = &ambient_actor_states[index].descriptor;
                        spatial = &ambient_actor_states[index].spatial;
                        break;
                    case 1:
                        XASSERT(index < PASSING_ACTOR_LIMIT);

                        model = &passing_actor_states[index].model;
                        descriptor = &passing_actor_states[index].descriptor;
                        spatial = &passing_actor_states[index].spatial;
                        break;
                    case 2:
                        XASSERT(index < ARENA_FORWARD_ACTOR_COUNT && actor_pool_state[4].allocation.arena);

                        model = &arena_forward_actors[index].model;
                        descriptor = &arena_forward_actors[index].descriptor;
                        spatial = &arena_forward_actors[index].spatial;
                        break;
                    case 3:
                        XASSERT(index < ARENA_REVERSE_ACTOR_COUNT && actor_pool_state[5].allocation.arena);

                        model = &arena_reverse_actors[index].model;
                        descriptor = &arena_reverse_actors[index].descriptor;
                        spatial = &arena_reverse_actors[index].spatial;
                        break;
                    default:
                        XASSERT(0);
                }
                if (descriptor->state.tag && (uint16)spatial->participation_flags.word)
                {
                    update_view_distances(spatial->position.values, model->view_distance);
                    if (list_index < 2)
                        model_update_lod(model, players);
                }
                ++index;
            }
        }
    }
    if (traffic_state.active_count)
    {
        unsigned i;
        XASSERT(traffic_state.actors_reservation);

        for (i = 0; i < TRAFFIC_ACTOR_LIMIT; ++i)
        {
            TRAFFIC_ACTOR_CONTROL *traffic = &traffic_state.actor_control[i];
            if (traffic->id)
                update_view_distances(traffic->pos.values, traffic->render.model.view_distance);
        }
    }
    return 0;
}

static uint32 update_view_distances(const sint32 position[3], uint32 distances[2])
{
    unsigned i = 0;
    uint32 more;
    FUNCTION_MARKER(0x8008DBCC, "RASHCDG.BIN");
    XASSERT(position && distances);

    distances[1] = 0x7FFFFFFF;
    do
    {
        XASSERT(i < CAMERA_COUNT);

        const CAMERA *camera = &cameras[i];
        sint32 distance = vector3_distance_estimate((position[0] - camera->spatial.position.x) >> 10, (position[1] - camera->spatial.position.y) >> 10, (position[2] - camera->spatial.position.z) >> 10);
        distances[i] = distance < 0 ? 0x7FFFFFFF : (uint32)distance;
        ++i;
        more = i < cur_session->player_count;
    } while (more);
    return more;
}

static uint32 race_update_spawns(sint32 mode, uint32 delta);

static uint32 update_police_respawns(uint32 delta);

static uint32 update_scene_services(uint32 delta)
{
    uint32 timer;
    FUNCTION_MARKER(0x8008CD88, "RASHCDG.BIN");
    timer = session_state.race_control.scene_service_ticks + delta;
    session_state.race_control.scene_service_ticks = timer;
    if ((sint32)timer >= 16384)
        scene_resources_update_spawns();
    timer = session_state.race_control.scene_service_ticks;
    uint32 interval_elapsed = (sint32)timer > 65535;
    if (interval_elapsed)
    {
        race_update_spawns(0, timer);
        uint32 passing_spawn_reply = race_update_spawns(3, session_state.race_control.scene_service_ticks);
        session_state.race_control.scene_service_ticks = 0;
        return passing_spawn_reply;
    }
    return interval_elapsed;
}

static void step_actor_motion(uint32 delta)
{
    FUNCTION_MARKER(0x8008AC80, "RASHCDG.BIN");
    passing_actor_update_all(delta);
    race_step_rider_motion(delta);
    rider_bodies_step_detached(delta);
    arena_step_forward_motion(delta);
    if (session_state.race_control.extra_actors_enabled)
        ambient_actor_move_all(delta);
    arena_update_reverse_presence();
    compact_update_road_presence();
}

static uint32 step_actor_dynamics(uint32 delta)
{
    FUNCTION_MARKER(0x8008ACE8, "RASHCDG.BIN");
    rider_motion_update_all(delta);
    arena_update_forward_dynamics(delta);
    if (session_state.race_control.extra_actors_enabled)
        ambient_actor_update_all(delta);
    return traffic_step(delta);
}

static uint32 race_update_spawns(sint32 mode, uint32 delta)
{
    FUNCTION_MARKER(0x8009B474, "RASHCDG.BIN");
    if (mode == 3)
        return passing_update_spawns(delta);
    if (mode < 4 && !mode)
        return update_police_respawns(delta);
    return mode < 4;
}

static uint32 update_police_respawns(uint32 delta)
{
    FUNCTION_MARKER(0x8009E89C, "RASHCDG.BIN");
    return police_update_respawns(delta, race_rules.police_enabled);
}

static uint32 update_start_delay(uint32 delta, RIDER_ACTOR *player)
{
    RIDER_STATE *restart_other_desc;
    RIDER_STATE *resume_player_desc;
    RIDER_STATE *resume_other_desc;

    FUNCTION_MARKER(0x8008AD40, "RASHCDG.BIN");
    RIDER_ACTOR *other;
    RIDER_STATE *restart_desc;
    uint32 timer;
    SESSION_STATE *state;
    XASSERT(player);

    if (!(player->descriptor->flags & 64))
        return 1;
    other = rider_actor_roots.secondary;
    player->dynamics.control_lock_time = 0xffff0000;
    if (other)
        other->dynamics.control_lock_time = 0xffff0000;
    player = rider_actor_roots.primary;
    XASSERT(player);

    if (player->descriptor->flags & 32)
    {
        cur_session->race_ticks = 0;
        restart_desc = player->descriptor;
        session_state.race_control.transition_ticks = 196608;
        restart_desc->flags = ((uint8)(restart_desc->flags & 223));
        other = rider_actor_roots.secondary;
        if (other)
            restart_other_desc = other->descriptor, restart_other_desc->flags = ((uint8)(restart_other_desc->flags & 223));
        return 0;
    }
    timer = session_state.race_control.transition_ticks - delta;
    session_state.race_control.transition_ticks = timer;
    if (((sint32)timer) >= 0)
        return 0;
    (resume_player_desc = player->descriptor, resume_player_desc->flags = ((uint8)(resume_player_desc->flags & 191)));
    player = rider_actor_roots.primary;
    XASSERT(player);

    other = rider_actor_roots.secondary;
    player->dynamics.control_lock_time = 0;
    if (other)
    {
        (resume_other_desc = other->descriptor, resume_other_desc->flags = ((uint8)(resume_other_desc->flags & 191)));
        rider_actor_roots.secondary->dynamics.control_lock_time = 0;
    }
    state = cur_session;
    session_state.race_control.phase_ticks = 0;
    state->race_ticks = 0;
    rider_init_start_event_timers();
    return 1;
}

static uint32 update_primary_start_delay(uint32 delta)
{
    FUNCTION_MARKER(0x8008AD38, "RASHCDG.BIN");
    return update_start_delay(delta, rider_actor_roots.primary);
}

void race_step_actor_simulation(uint32 delta)
{
    FUNCTION_MARKER(0x8008AB00, "RASHCDG.BIN");
    uint32 elapsed = session_state.race_control.phase_ticks + delta;
    session_state.race_control.phase_ticks = elapsed;
    if (session_state.race_control.update_phase)
    {
        if (((sint32)elapsed) > 32768)
        {
            rider_peer_step(elapsed);
            session_state.race_control.phase_ticks = 0;
            session_state.race_control.update_phase += 1;
        }
    }
    else if (update_primary_start_delay(delta))
    {
        if (((sint32)session_state.race_control.phase_ticks) > 32768 && ((sint32)(session_state.race_control.phase_ticks - delta)) <= 32768)
            rider_peer_step(0);
        else
        {
            if (((sint32)race_rules.race_activation_delay_q16[(cur_session->difficulty + (((uint32)cur_session->race_mode & 4) ? 6 : ((0 - ((uint32)cur_session->race_mode & 1)) & 3)))]) < ((sint32)session_state.race_control.phase_ticks))
            {
                session_state.race_control.phase_ticks = delta;
                session_state.race_control.update_phase += 1;
            }
        }
    }
    else if (!cur_session->restart_pending)
        return;
    rider_events_step_frame(delta);
    update_scene_services(delta);
    step_actor_motion(delta);
    collision_step(delta);
    step_actor_dynamics(delta);
    rider_update_post_collision(delta);
}

static uint32 refresh_player_scene_blocks(void)
{
    FUNCTION_MARKER(0x80023870, "SLUS_010.53");
    uint32 missing_scene_block;
    RIDER_ACTOR *rider = rider_actor_roots.primary;
    XASSERT(rider);

    missing_scene_block = actor_refresh_scene_block(&rider->motion.descriptor, &rider->motion.spatial, &rider->motion.model) >> 31;
    missing_scene_block |= actor_refresh_scene_block(&cameras[0].descriptor, &cameras[0].spatial, NULL) >> 31;
    if (cur_session->player_count == 2)
    {
        rider = rider_actor_roots.secondary;
        XASSERT(rider);

        missing_scene_block |= actor_refresh_scene_block(&rider->motion.descriptor, &rider->motion.spatial, &rider->motion.model) >> 31;
        missing_scene_block |= actor_refresh_scene_block(&cameras[1].descriptor, &cameras[1].spatial, NULL) >> 31;
    }
    return missing_scene_block;
}

uint32 race_update_stream_pause_reason(void)
{
    FUNCTION_MARKER(0x8002305C, "SLUS_010.53");
    uint32 read_reason, pause_reason;
    resource_routes_update();
    resource_cache_process_queue();
    if (cur_session->player_count == 1)
        music_stream_update();
    read_reason = read_jobs_watchdog();
    if (!read_reason && cur_session->mode != 4)
        return 4;
    pause_reason = 2 * (refresh_player_scene_blocks() != 0) | (read_reason == 2);
    cur_session->io_pause_reason = (uint16)pause_reason;
    return pause_reason;
}

RACE_RESULTS race_results;

void race_results_reset(void)
{
    race_results = (RACE_RESULTS){0};
}

static RIDER_ACTOR *rider_at(uint32 slot)
{
    XASSERT(!(slot >= RIDER_ACTOR_LIMIT));

    return &rider_actors[slot];
}

static uint32 contains(const RIDER_ACTOR *rider)
{
    uint32 actor_id;
    uint32 index;

    FUNCTION_MARKER(0x8003F9D8, "SLUS_010.53");
    if (!rider)
        return 0;
    actor_id = rider->motion.descriptor.state.tag;
    for (index = 0; index < 18; ++index)
    {
        if (race_results.entries[index].actor_id == actor_id)
            return 1;
    }
    return 0;
}

uint32 race_results_record(uint16 slot, uint32 flag)
{
    const RIDER_ACTOR *rider = rider_at(slot);
    const RIDER_STATE *descriptor = rider->descriptor;
    uint32 rank = descriptor->rank;

    FUNCTION_MARKER(0x8003F680, "SLUS_010.53");
    if (rank - 1 < 18)
    {
        RACE_FINISH_RECORD *record = race_results.entries + (rank - 1);
        record->actor_id = rider->motion.descriptor.state.tag;
        record->rank = rank;
        record->finished = flag;
        record->ticks = descriptor->finish_ticks;
        return descriptor->finish_ticks;
    }
    return 0x800D0000;
}

static RIDER_ACTOR *next_rider(void)
{
    sint32 last_idx = actor_pool_state[0].last_idx;
    RIDER_ACTOR *best = NULL;
    uint32 best_progress = 0;

    FUNCTION_MARKER(0x8003F8D8, "SLUS_010.53");
    for (sint32 index = 0; index <= last_idx; ++index)
    {
        RIDER_ACTOR *rider = rider_at(index);
        const RIDER_STATE *descriptor = rider->descriptor;
        uint32 actor_id = rider->motion.descriptor.state.tag;
        uint32 mode = descriptor->kind_flags & 15;
        uint32 progress = rider->motion.spatial.race_progress;

        if ((actor_id < cur_session->player_count || mode != 2) && descriptor->rank < 248 && !contains(rider) && (!best_progress || (sint32)progress < (sint32)best_progress))
        {
            best_progress = progress;
            best = rider;
        }
    }
    return best;
}

uint32 race_results_complete(void)
{
    uint32 rank = 1;
    uint32 slot;
    uint32 elapsed = cur_session->race_ticks;

    FUNCTION_MARKER(0x8003F708, "SLUS_010.53");
    for (slot = rank; slot < 19; ++slot, ++rank)
    {
        RACE_FINISH_RECORD *record = race_results.entries + (rank - 1);

        if (record->actor_id == UINT32_MAX)
            break;
        elapsed = record->ticks;
    }
    while (slot < 19)
    {
        RIDER_ACTOR *rider = next_rider();
        RIDER_STATE *descriptor;
        sint32 delta;

        if (!rider)
            break;
        descriptor = rider->descriptor;
        descriptor->rank = ((uint8)rank);
        delta = 300 * (rider->motion.spatial.race_progress >> 4) / ((58982 * ((sint32)rider->physics->max_speed >> 8)) >> 16);
        descriptor->finish_ticks = (delta < 0 ? elapsed : elapsed + delta);
        ++rank;
        ++slot;
        race_results_record(rider->motion.descriptor.state.tag, 0);
    }
    for (slot = 0; slot < 18; ++slot)
    {
        RACE_FINISH_RECORD *record = race_results.entries + slot;

        if (record->actor_id != UINT32_MAX)
        {
            RIDER_STATE *descriptor = rider_at((uint16)record->actor_id)->descriptor;

            descriptor->rank = ((uint8)record->rank);
            descriptor->finish_ticks = record->ticks;
        }
    }
    return 0;
}

uint32 race_results_clear(void)
{
    uint32 index;
    RACE_FINISH_RECORD *record = race_results.entries;
    FUNCTION_MARKER(0x8006A7C0, "RASHCDI.BIN");
    for (index = 0; index < 18; ++index, ++record)
    {
        record->actor_id = 0xFFFFFFFF;
        record->rank = 0xFFFFFFFF;
        record->finished = 0;
        record->ticks = 0;
    }
    return 0;
}
