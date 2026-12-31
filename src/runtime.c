#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "runtime.h"
#include "online.h"
#include "hd.h"
#include "model.h"
#include "arena_actors.h"
#include "font.h"
#include "common.h"
#include "xport.h"
#include "rider.h"
#include "passing_actors.h"
#include "ambient_actors.h"
#include "mission_placements.h"
#include "race.h"
#include "race_ui.h"
#include "environment.h"
#include "render.h"
#include "geometry.h"
#include "traffic.h"
#include "effects.h"
#include "menu_render.h"
#include "menu.h"
#include "collision.h"
#include "track_map.h"
#include "race_hud.h"
#include "animation.h"
#include "actors.h"
#include "camera.h"
#include "rider_body.h"
#include "input.h"
#include "session.h"
#include "menu_entries.h"
#include "audio.h"
#include "save.h"
#include "menu_input.h"
#include "video.h"
#include "resource_decoder.h"
#include "menu_assets.h"
#include "race_audio.h"
#include "audio_stream.h"
#include "resource_io.h"
#include "resource_stream.h"
#include "scene_resources.h"
#include "psx_gpu.h"
#include "psx_spu.h"
#include "psx.h"

static struct
{
    HD_CLOCK clock;
    uint64 loading_field, service_field;
    uint32 active;
    uint32 movie, reseed;
    uint8 mode;
} logic_loop;

static void runtime_cleanup(void)
{
    online_close();
    hd_free();
}

int runtime_init(HOST_CONTEXT *host)
{
    /* Original CRT layout from SLUS_010.53:8004032C */
    const uint32 heap_begin = 0x800DC0C8;
    const uint32 stack_top_offset = 0x200000;
    const uint32 stack_reserve = 0x2000;
    const GpuPsyqStateBinding gpu_state = {
        .native_state = &render_context.psyq,
    };
    model_transform_buffers_reset();
    model_bindings_reset_links();
    model_transform_shared_records_reset();
    memset(&scene_packet_emission, 0, sizeof(scene_packet_emission));
    memset(&scene_face_workspace, 0, sizeof(scene_face_workspace));
    render_context.psyq = (GpuPsyqNativeState){0};
    SetVideoMode(0);
    CdSyncCallback(NULL);
    CdReadyCallback(NULL);
    memset(&pad_serial_timing, 0, sizeof(pad_serial_timing));
    free(fight_data.events);
    free(fight_data.file);
    memset(&fight_data, 0, sizeof(fight_data));
    animation_actions_reset();
    host->callback_active = 0;
    host_context_bind(host);
    /* Initialize native BSS owners and heap reservations before main */
    memset(&police_riders, 0, sizeof(police_riders));
    heap_state_reset(heap_begin, stack_top_offset - 8 - stack_reserve - (heap_begin & 0x1FFFFFFF));
    menu_assets_reset();
    resource_cache_reset();
    memset(&fixed_normalization, 0, sizeof(fixed_normalization));
    resource_pages_reset();
    read_jobs_reset();
    resource_streams_reset();
    audio_stream_reset_state();
    memset(&audio_transfer_state, 0, sizeof(audio_transfer_state));
    memset(&audio_device_callbacks, 0, sizeof(audio_device_callbacks));
    memset(resource_images, 0, sizeof(resource_images));
    memset(&resource_image_cache, 0, sizeof(resource_image_cache));
    memset(&resource_decode_queues, 0, sizeof(resource_decode_queues));
    DecDCTReset(1);
    free(resource_decoder.workspace);
    free(resource_decoder.frame.pending_release);
    memset(&resource_decoder, 0, sizeof(resource_decoder));
    free(resource_vlc_state.long_table);
    free(resource_vlc_state.short_table);
    memset(&resource_vlc_state, 0, sizeof(resource_vlc_state));
    memset(&data_file_service, 0, sizeof(data_file_service));
    memset(&menu_video_state, 0, sizeof(menu_video_state));
    memset(&menu_frame_state, 0, sizeof(menu_frame_state));
    memset(&vblank_state, 0, sizeof(vblank_state));
    memset(&menu_stat_panel_state, 0, sizeof(menu_stat_panel_state));
    memset(&menu_selection_state, 0, sizeof(menu_selection_state));
    resource_choices_reset();
    static const PACKET_QUEUE initial_packet_queue = {
        .ot_words = 1300, .limit_offset = PACKET_MARK_UNSET, .end_offset = PACKET_MARK_UNSET, .slots = {{.mark_offset = PACKET_MARK_UNSET}, {.mark_offset = PACKET_MARK_UNSET}, {.mark_offset = PACKET_MARK_UNSET}, {.mark_offset = PACKET_MARK_UNSET}}
    };
    memcpy(&packet_queue, &initial_packet_queue, sizeof(packet_queue));
    static const RENDER_CONTEXT initial_render_context = {.projection_distance = 270u};
    memcpy(&render_context, &initial_render_context, sizeof(render_context));
    memset(&actor_render_queue, 0, sizeof(actor_render_queue));
    memset(&game_timer, 0, sizeof(game_timer));
    memset(&effect_pool, 0, sizeof(effect_pool));
    memset(effect_textures, 0, sizeof(effect_textures));
    static const RACE_HUD_STATE initial_race_hud = {.display_mode = UINT32_MAX, .packets_enabled = 1};
    memcpy(&race_hud, &initial_race_hud, sizeof(race_hud));
    cur_render_context = NULL;
    static const SESSION_STATE initial_session_state = {.initialized_groups = 1u, .race_timing = {.time_limit_ticks = 36000u}};
    memcpy(&session_state, &initial_session_state, sizeof(session_state));
    cur_session = NULL;
    if (font_system.strings)
        free(font_system.strings->file_allocation);
    free(font_system.strings);
    static const FONT_SYSTEM_STATE initial_font_system = {.race_font_id = UINT32_MAX};
    memcpy(&font_system, &initial_font_system, sizeof(font_system));
    memset(menu_font_ids, 0, sizeof(menu_font_ids));
    for (uint32 font_idx = 0; font_idx < FONT_SLOT_COUNT; ++font_idx)
    {
        free(font_slots[font_idx].allocation);
    }
    memset(font_slots, 0, sizeof(font_slots));
    menu_entries_reset();
    menu_headers_reset();
    memset(&menu_callbacks, 0, sizeof(menu_callbacks));
    memset(&menu_routes, 0, sizeof(menu_routes));
    memset(&menu_draw_state, 0, sizeof(menu_draw_state));
    memset(&menu_result_message, 0, sizeof(menu_result_message));
    memset(&menu_statistics, 0, sizeof(menu_statistics));
    memset(&menu_options_state, 0, sizeof(menu_options_state));
    memset(player_profiles, 0, sizeof(player_profiles));
    memset(&player_ranking, 0, sizeof(player_ranking));
    memset(&game_progress, 0, sizeof(game_progress));
    memset(&game_options, 0, sizeof(game_options));
    memset(&audio_preferences, 0, sizeof(audio_preferences));
    memset(opponent_inventory, 0, sizeof(opponent_inventory));
    memset(rider_states, 0, sizeof(rider_states));
    memset(rider_state_indices, 0, sizeof(rider_state_indices));
    memset(rider_actor_ids, 0, sizeof(rider_actor_ids));
    rider_tuning_reset();
    race_rules_reset();
    memset(&track_map, 0, sizeof(track_map));
    race_layout_release_intersections();
    memset(&race_layout, 0, sizeof(race_layout));
    memset(&collision_state, 0, sizeof(collision_state));
    memset(collision_player_barriers, 0, sizeof(collision_player_barriers));
    memset(&rider_physics, 0, sizeof(rider_physics));
    memset(&rider_actor_roots, 0, sizeof(rider_actor_roots));
    memset(&traffic_state, 0, sizeof(traffic_state));
    free(mission_placements.stages[1].entries);
    mission_placements.stages[1].entries = NULL;
    free(mission_placements.stages[0].entries);
    mission_placements.stages[0].entries = NULL;
    memset(&mission_placements, 0, sizeof(mission_placements));
    memset(&environment_file_data, 0, sizeof(environment_file_data));
    rider_actor_reset_auxiliary();
    rider_motion_reset_all();
    rider_actor_reset_physics();
    rider_body_reset_all();
    compact_actor_reset_all();
    arena_reset_descriptors();
    for (uint32 actor_idx = 0; actor_idx < ARENA_FORWARD_ACTOR_COUNT; ++actor_idx)
    {
        memset(&arena_forward_actors[actor_idx].spatial, 0, sizeof(arena_forward_actors[actor_idx].spatial));
        memset(&arena_forward_actors[actor_idx].contact_motion, 0, sizeof(arena_forward_actors[actor_idx].contact_motion));
    }
    for (uint32 actor_idx = 0; actor_idx < ARENA_REVERSE_ACTOR_COUNT; ++actor_idx)
    {
        memset(&arena_reverse_actors[actor_idx].spatial, 0, sizeof(arena_reverse_actors[actor_idx].spatial));
        memset(&arena_reverse_actors[actor_idx].contact_motion, 0, sizeof(arena_reverse_actors[actor_idx].contact_motion));
    }
    memset(cameras, 0, sizeof(cameras));
    memset(camera_configs, 0, sizeof(camera_configs));
    memset(&camera_scene_data, 0, sizeof(camera_scene_data));
    memset(&rider_lists, 0, sizeof(rider_lists));
    memcpy(leaderboards, leaderboard_defaults, sizeof(leaderboards));
    memset(&menu_navigation_state, 0, sizeof(menu_navigation_state));
    memset(&menu_volume_state, 0, sizeof(menu_volume_state));
    memcpy(menu_volume_state.saved, menu_volume_defaults, sizeof(menu_volume_defaults));
    memset(&menu_keyboard_state, 0, sizeof(menu_keyboard_state));
    memcpy(menu_keyboard_state.text, "________", 9);
    free(audio_bank_state.slots);
    memset(&audio_bank_state, 0, sizeof(audio_bank_state));
    free(audio_voice_state.voices);
    memset(&audio_voice_state, 0, sizeof(audio_voice_state));
    free(frontend_audio_state.buffers[0]);
    free(frontend_audio_state.buffers[1]);
    free(frontend_audio_state.bank_header);
    memset(&frontend_audio_state, 0, sizeof(frontend_audio_state));
    memset(&menu_music_state, 0, sizeof(menu_music_state));
    memset(&audio_level_state, 0, sizeof(audio_level_state));
    for (uint32 slot_idx = 0; slot_idx < 9; ++slot_idx)
    {
        free(race_audio_slot_state.slots[slot_idx].header.data);
    }
    memset(&race_audio_slot_state, 0, sizeof(race_audio_slot_state));
    free(race_audio_banks.common_header.data);
    free(race_audio_banks.vehicles_header.data);
    free(race_audio_banks.cues_header.data);
    memset(&race_audio_banks, 0, sizeof(race_audio_banks));
    memset(&race_audio_delayed_state, 0, sizeof(race_audio_delayed_state));
    free(race_audio_spatial.voices[0]);
    free(race_audio_spatial.voices[1]);
    free(race_audio_spatial.listeners);
    memset(&race_audio_spatial, 0, sizeof(race_audio_spatial));
    XASSERT(race_audio_players.capacity <= 2u);

    if (race_audio_players.items)
        for (uint32 player_idx = 0; player_idx < race_audio_players.capacity; ++player_idx)
        {
            free(race_audio_players.items[player_idx].header.data);
        }
    free(race_audio_players.items);
    memset(&race_audio_players, 0, sizeof(race_audio_players));
    resource_routes_reset();
    memset(&pad_control, 0, sizeof(pad_control));
    memset(&environment_tuning, 0, sizeof(environment_tuning));
    memset(pad_ports, 0, sizeof(pad_ports));
    memset(pad_sampled, 0, sizeof(pad_sampled));
    memset(pad_latched, 0, sizeof(pad_latched));
    memset(pad_actuators, 0, sizeof(pad_actuators));
    memset(actor_pools, 0, sizeof(actor_pools));
    memset(actor_pool_state, 0, sizeof(actor_pool_state));
    ambient_actor_reset_all();
    memset(ambient_actions, 0, sizeof(ambient_actions));
    memset(ambient_animation_words, 0, sizeof(ambient_animation_words));
    passing_actor_reset_all();
    memset(&actor_arena, 0, sizeof(actor_arena));
    memset(&actor_pool_lifecycle, 0, sizeof(actor_pool_lifecycle));
    memset(&actor_spawn_rules, 0, sizeof(actor_spawn_rules));
    memset(&geometry_selection, 0, sizeof(geometry_selection));
    for (uint32 catalogue_idx = 0; catalogue_idx < GEOMETRY_CATALOGUE_COUNT; ++catalogue_idx)
    {
        if (geometry_catalogue[catalogue_idx].parts)
            for (uint32 part_idx = 0; part_idx < geometry_catalogue[catalogue_idx].part_count; ++part_idx)
            {
                free(geometry_catalogue[catalogue_idx].parts[part_idx].pieces);
            }
        free(geometry_catalogue[catalogue_idx].parts);
        geometry_catalogue[catalogue_idx].parts = NULL;
    }
    memset(geometry_catalogue, 0, sizeof(geometry_catalogue));
    memset(proximity_players, 0, sizeof(proximity_players));
    memset(&actor_attachment_pool, 0, sizeof(actor_attachment_pool));
    free(animation_pool.instances);
    for (uint32 resource_idx = 0; resource_idx < ANIMATION_RESOURCE_SLOTS; ++resource_idx)
    {
        free(animation_pool.resources[resource_idx].file);
    }
    memset(&animation_pool, 0, sizeof(animation_pool));
    animation_events_reset();
    actor_pool_state[0].last_idx = UINT32_MAX;
    actor_pool_state[1].last_idx = UINT32_MAX;
    scene_resources_reset();
    sky_reset();
    horizon_reset();
    memset(race_view_records, 0, sizeof(race_view_records));
    memset(race_views, 0, sizeof(race_views));
    race_results_reset();
    pause_menu_reset();
    result_screen_reset();
    sun_reset();
    lens_flare_reset();
    memset(&panorama_stream, 0, sizeof(panorama_stream));
    random_seed(0);
    logic_loop.active = 0;
    xport_set_cleanup(runtime_cleanup);
    return gpu_bind_psyq_state(&gpu_state) && data_files_init();
}

void pad_port_read(uint32 controller, uint8 packet[4])
{
    uint32 buttons = online_pad(controller);
    packet[0] = 0;
    packet[1] = 0x41;
    packet[2] = (uint8)(~buttons >> 8);
    packet[3] = (uint8)~buttons;
}

static uint64 entropy_field = UINT64_MAX;
static uint32 entropy_state;

void runtime_reset_frame_sample(void)
{
    entropy_field = UINT64_MAX;
}

uint32 runtime_frame_sample(void)
{
#if USE_NET
    uint64 field = online_active() ? online_field() : xport_frame();
#else
    uint64 field = xport_frame();
#endif
    if (field != entropy_field)
    {
        entropy_field = field;
        entropy_state = ((uint32)field ^ (uint32)(field >> 32)) * 2654435761u;
    }
    /* Keep cosmetic variation independent of gameplay RNG */
    entropy_state = entropy_state * 1664525u + 1013904223u;
    return entropy_state >> 24;
}

static void runtime_service_events(void)
{
    uint64 field = xport_frame();
    if (field < logic_loop.service_field || field - logic_loop.service_field > HD_MAX_FIELD_DEBT)
        psx_native_vblank_rebase();
    logic_loop.service_field = field;
    psx_native_poll_events();
}

int runtime_frame(void)
{
    XASSERT(logic_loop.active);
    runtime_service_events();
    gpu_begin();
    return xport_poll();
}

int runtime_present(void)
{
    uint64 field;
    float phase = xport_frame_fract(&field);
    XASSERT(logic_loop.active);
    return hd_frame_present(hd_clock_phase(&logic_loop.clock, field, phase));
}

void runtime_loop_begin(uint32 fields_per_step)
{
    XASSERT(!logic_loop.active);
    hd_clock_reset(&logic_loop.clock, xport_frame(), fields_per_step);
    hd_history_reset();
    hd_frame_scene(cur_session->mode != 2);
    logic_loop.mode = cur_session->mode;
    cur_session->prev_ticks = cur_session->ticks;
    render_context.prev_ticks = cur_session->ticks;
    hd_og_capture();
    gpu_frame_begin();
    logic_loop.active = 1;
    logic_loop.movie = logic_loop.reseed = 0;
}

void runtime_loop_end(void)
{
    XASSERT(logic_loop.active);
    gpu_frame_end();
    logic_loop.active = 0;
}

sint32 runtime_loop_active(void)
{
    return logic_loop.active != 0;
}

uint32 runtime_logic_steps(uint32 fields_per_step)
{
    HD_CLOCK_WORK work;
    uint64 field = xport_frame();
    XASSERT(logic_loop.active);
    if (logic_loop.mode != cur_session->mode)
    {
        hd_clock_reset(&logic_loop.clock, field, fields_per_step);
        logic_loop.mode = cur_session->mode;
        hd_history_reset();
    }
    else if (logic_loop.clock.fields_per_step != fields_per_step)
    {
        XASSERT(fields_per_step && fields_per_step <= HD_MAX_FIELD_DEBT);
        logic_loop.clock.fields_per_step = fields_per_step;
        hd_history_reset();
    }
    work = hd_clock_due(&logic_loop.clock, field);
    if (work.reset_history)
        hd_history_reset();
    return work.steps;
}

void runtime_logic_begin_step(void)
{
    uint32 field;
    XASSERT(logic_loop.active);
    hd_frame_begin();
    hd_step_begin();
    for (field = 0; field < logic_loop.clock.fields_per_step; ++field)
    {
        render_logic_field();
    }
}

uint32 runtime_logic_end_step(void)
{
    uint32 renderer_changed;
    XASSERT(logic_loop.active);
    hd_clock_advance(&logic_loop.clock, 1);
    DrawSync(0);
    hd_ui_capture_end();
    hd_og_capture();
    renderer_changed = hd_frame_commit();
    if (logic_loop.reseed || logic_loop.mode != cur_session->mode || renderer_changed)
    {
        hd_clock_reset(&logic_loop.clock, xport_frame(), logic_loop.clock.fields_per_step);
        logic_loop.mode = cur_session->mode;
        logic_loop.reseed = 0;
        hd_history_reset();
        return 0;
    }
    return 1;
}

void runtime_movie_begin(void)
{
    if (!logic_loop.active)
        return;
    XASSERT(!logic_loop.movie);
    gpu_frame_end();
    logic_loop.movie = 1;
}

void runtime_movie_end(void)
{
    if (!logic_loop.active)
        return;
    XASSERT(logic_loop.movie);
    gpu_frame_begin();
    logic_loop.movie = 0;
    logic_loop.reseed = 1;
}

static sint32 host_mmio_read(void *user, uint32 address, uint32 access_bytes, uint32 *register_value)
{
    HOST_CONTEXT *host = (HOST_CONTEXT *)user;
    uint32 counter_offset = address - 0x1f801100;
    if (address >= 0x1F801C00 && address < 0x1F801E00)
        return spu_mmio_read(NULL, address, access_bytes, register_value);
    if (!host || !register_value || counter_offset > sizeof(host->root_counters) || access_bytes > sizeof(host->root_counters) - counter_offset || access_bytes != 1 && access_bytes != 2 && access_bytes != 4)
        return 0;
    if ((counter_offset & 15) < 4 && access_bytes <= 4 - (counter_offset & 15))
    {
        uint32 counter = GetRCnt(counter_offset >> 4);
        uint32 register_byte = counter_offset & 15;
        *register_value = counter >> (8 * register_byte);
        if (access_bytes == 1)
            *register_value &= 255;
        else if (access_bytes == 2)
            *register_value &= 65535;
        return 1;
    }
    *register_value = host->root_counters[counter_offset];
    if (access_bytes > 1)
        *register_value |= (uint32)host->root_counters[counter_offset + 1] << 8;
    if (access_bytes > 2)
        *register_value |= (uint32)host->root_counters[counter_offset + 2] << 16 | (uint32)host->root_counters[counter_offset + 3] << 24;
    return 1;
}

static sint32 host_mmio_write(void *user, uint32 address, uint32 access_bytes, uint32 register_value, uint32 byte_mask)
{
    HOST_CONTEXT *host = (HOST_CONTEXT *)user;
    uint32 counter_offset = address - 0x1f801100;
    uint32 index;
    if (address >= 0x1F801C00 && address < 0x1F801E00)
        return spu_mmio_write(NULL, address, access_bytes, register_value, byte_mask);
    if (!host || counter_offset > sizeof(host->root_counters) || access_bytes > sizeof(host->root_counters) - counter_offset || access_bytes != 1 && access_bytes != 2 && access_bytes != 4)
        return 0;
    for (index = 0; index < access_bytes; ++index)
    {
        if (byte_mask & 1u << index)
            host->root_counters[counter_offset + index] = (uint8)(register_value >> (index * 8));
    }
    return 1;
}

static HOST_CONTEXT *active_host_context;

HOST_CONTEXT *host_context_cur(void)
{
    XASSERT(active_host_context);
    return active_host_context;
}

void disp_wait_step(void)
{
    if (logic_loop.active)
    {
        psx_native_poll_events();
        audio_spu_complete();
        DrawSync(0);
        return;
    }
    DISPLAY_WAIT_SERVICE service = host_context_cur()->display_wait_service;
    XASSERT(service);
    service();
}

void host_context_bind(HOST_CONTEXT *host)
{
    if (!host)
        return;
    active_host_context = host;
    cd_bind_guest(NULL);
    spu_bind_key_guest(0, 0, 0, 0, 0);
    xport_memory_bind_bios(NULL, 0);
    xport_memory_bind_mmio(0x1f801100, 0xD00, host_mmio_read, host_mmio_write, host);
}

void host_exit_critical(void)
{
    FUNCTION_MARKER(0x80043DB4, "SLUS_010.53");
    spu_dispatch_pending_irq();
    xport_bios_exit_critical();
}

GAME_TIMER game_timer;

static uint32 game_timer_tick(void)
{
    FUNCTION_MARKER(0x8001DF64, "SLUS_010.53");
    if (game_timer.ticks == 0xFFFF)
    {
        game_timer.ticks = (uint32)0;
        game_timer.wraps = game_timer.wraps + 1;
    }
    else
        game_timer.ticks = game_timer.ticks + 1;
    return 0;
}

static sint32 timer_event(void)
{
    return game_timer_tick();
}

uint32 game_timer_init(void)
{
    uint32 handle;
    FUNCTION_MARKER(0x8001DFE4, "SLUS_010.53");
    xport_bios_enter_critical();
    handle = OpenEvent(0xF2000002, 2, 4096, timer_event);
    game_timer.event_handle = handle;
    const uint32 event_enabled = EnableEvent(handle);
    XASSERT(event_enabled);
    (void)event_enabled;

    entropy_field = UINT64_MAX;
    entropy_state = 0;
    host_exit_critical();
    game_timer.ticks = (uint32)0;
    game_timer.wraps = (uint32)0;
    return 0;
}

void game_wait_events(void)
{
    uint32 temporary_scope = !logic_loop.active;
    if (temporary_scope)
        gpu_frame_begin();
    runtime_service_events();
    audio_spu_complete();
    if (logic_loop.active)
    {
        uint64 field = xport_frame();
        if (field != logic_loop.loading_field && render_context.loading_bar.mode)
        {
            logic_loop.loading_field = field;
            loading_bar_draw();
        }
    }
    else
        hd_og_capture();
    if (temporary_scope)
        gpu_frame_end();
    hd_frame_hold();
}

static int continue_wip;
static int handoff_wip;

void wip_frame(uint32 frame)
{
}

int wip_options(int *argc, char **argv, HOST_CONTEXT *host)
{
    int arg_idx, kept_arg_count = 1, debug_requested = 0, continue_requested = 0;
    for (arg_idx = 1; arg_idx < *argc; arg_idx++)
    {
        if (!strcmp(argv[arg_idx], "--wip-continue"))
            continue_requested = 1;
        else if (!strcmp(argv[arg_idx], "--debug"))
            debug_requested = 1;
        else if (!strcmp(argv[arg_idx], "--wip-log"))
        {
            return 0;
        }
        else
            argv[kept_arg_count++] = argv[arg_idx];
    }
    *argc = kept_arg_count;
    argv[kept_arg_count] = NULL;
    continue_wip = !debug_requested && (continue_requested || kept_arg_count == 1 || !strcmp(argv[1], "--menu-run"));
    return 1;
}

void wip_site(HOST_CONTEXT *host, uint32 original_pc, const char *site_kind, const char *subsystem, const char *function_name, const char *source_file, int source_line, int recoverable, const char *fallback_policy, const uint32 *call_arguments, unsigned argument_count)
{
    XASSERT((continue_wip && recoverable) || handoff_wip);
}

void wip_handoff(HOST_CONTEXT *host, uint32 original_pc, const char *subsystem, const char *function_name, const char *source_file, int source_line, const char *fallback_policy, const uint32 *call_arguments, unsigned argument_count)
{
    handoff_wip = 1;
    wip_site(host, original_pc, "function", subsystem, function_name, source_file, source_line, 0, fallback_policy, call_arguments, argument_count);
    handoff_wip = 0;
}

/* Native state uses no SDK guest-memory slots */
const uint32 xport_cd_ready_callback_address = 0;
const uint32 xport_cd_sync_callback_address = 0;

const uint32 xport_cd_status_address = 0;
const uint32 xport_cd_setloc_table_address = 0;
