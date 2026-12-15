#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "runtime.h"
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

static int frame_started;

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
    scene_packet_emission = (SCENE_PACKET_EMISSION){0};
    scene_face_workspace = (SCENE_FACE_WORKSPACE){0};
    render_context.psyq = (GpuPsyqNativeState){0};
    SetVideoMode(0);
    CdSyncCallback(NULL);
    CdReadyCallback(NULL);
    pad_serial_timing = (PAD_SERIAL_TIMING){0};
    free(fight_data.events);
    free(fight_data.file);
    fight_data = (FIGHT_DATA){0};
    animation_actions_reset();
    host->callback_active = 0;
    host_context_bind(host);
    /* Initialize native BSS owners and heap reservations before main */
    police_riders = (POLICE_RIDER_STATE){0};
    heap_state_reset(heap_begin, stack_top_offset - 8 - stack_reserve - (heap_begin & 0x1FFFFFFF));
    menu_assets_reset();
    resource_cache_reset();
    fixed_normalization = (FIXED_NORMALIZATION){0};
    resource_pages_reset();
    read_jobs_reset();
    resource_streams_reset();
    audio_stream_reset_state();
    audio_transfer_state = (AUDIO_TRANSFER_STATE){0};
    audio_device_callbacks = (AUDIO_DEVICE_CALLBACK_STATE){0};
    memset(resource_images, 0, sizeof(resource_images));
    resource_image_cache = (RESOURCE_IMAGE_CACHE){0};
    resource_decode_queues = (RESOURCE_DECODE_QUEUES){0};
    DecDCTReset(1);
    free(resource_decoder.workspace);
    free(resource_decoder.frame.pending_release);
    resource_decoder = (RESOURCE_DECODER_STATE){0};
    free(resource_vlc_state.long_table);
    free(resource_vlc_state.short_table);
    resource_vlc_state = (RESOURCE_VLC_STATE){0};
    data_file_service = (DATA_FILE_SERVICE){0};
    menu_video_state = (MENU_VIDEO_STATE){0};
    menu_frame_state = (MENU_FRAME_STATE){0};
    vblank_state = (VBLANK_STATE){0};
    menu_stat_panel_state = (MENU_STAT_PANEL_STATE){0};
    menu_selection_state = (MENU_SELECTION_STATE){0};
    resource_choices_reset();
    packet_queue = (PACKET_QUEUE){
        .ot_words = 1300, .limit_offset = PACKET_MARK_UNSET, .end_offset = PACKET_MARK_UNSET, .slots = {{.mark_offset = PACKET_MARK_UNSET}, {.mark_offset = PACKET_MARK_UNSET}, {.mark_offset = PACKET_MARK_UNSET}, {.mark_offset = PACKET_MARK_UNSET}}
    };
    render_context = (RENDER_CONTEXT){.projection_distance = 270u};
    actor_render_queue = (ACTOR_RENDER_QUEUE){0};
    game_timer = (GAME_TIMER){0};
    effect_pool = (EFFECT_POOL){0};
    memset(effect_textures, 0, sizeof(effect_textures));
    race_hud = (RACE_HUD_STATE){.display_mode = UINT32_MAX, .packets_enabled = 1};
    cur_render_context = NULL;
    session_state = (SESSION_STATE){.initialized_groups = 1u, .race_timing = {.time_limit_ticks = 36000u}};
    cur_session = NULL;
    if (font_system.strings)
        free(font_system.strings->file_allocation);
    free(font_system.strings);
    font_system = (FONT_SYSTEM_STATE){.race_font_id = UINT32_MAX};
    memset(menu_font_ids, 0, sizeof(menu_font_ids));
    for (uint32 font_idx = 0; font_idx < FONT_SLOT_COUNT; ++font_idx)
    {
        free(font_slots[font_idx].allocation);
    }
    memset(font_slots, 0, sizeof(font_slots));
    menu_entries_reset();
    menu_headers_reset();
    menu_callbacks = (MENU_CALLBACKS){0};
    menu_routes = (MENU_ROUTES){0};
    menu_draw_state = (MENU_DRAW_STATE){0};
    menu_result_message = (MENU_RESULT_MESSAGE){0};
    menu_statistics = (MENU_STATISTICS){0};
    menu_options_state = (MENU_OPTIONS_STATE){0};
    memset(player_profiles, 0, sizeof(player_profiles));
    player_ranking = (PLAYER_RANKING){0};
    game_progress = (GAME_PROGRESS){0};
    game_options = (GAME_OPTIONS){0};
    audio_preferences = (AUDIO_PREFERENCES){0};
    memset(opponent_inventory, 0, sizeof(opponent_inventory));
    memset(rider_states, 0, sizeof(rider_states));
    memset(rider_state_indices, 0, sizeof(rider_state_indices));
    memset(rider_actor_ids, 0, sizeof(rider_actor_ids));
    rider_tuning_reset();
    race_rules_reset();
    track_map = (TRACK_MAP_STATE){0};
    race_layout_release_intersections();
    race_layout = (RACE_LAYOUT_STATE){0};
    collision_state = (COLLISION_STATE){0};
    memset(collision_player_barriers, 0, sizeof(collision_player_barriers));
    rider_physics = (RIDER_PHYSICS_POOL){0};
    rider_actor_roots = (RIDER_ACTOR_ROOTS){0};
    traffic_state = (TRAFFIC_STATE){0};
    free(mission_placements.stages[1].entries);
    mission_placements.stages[1].entries = NULL;
    free(mission_placements.stages[0].entries);
    mission_placements.stages[0].entries = NULL;
    mission_placements = (MISSION_PLACEMENT_STATE){0};
    environment_file_data = (ENVIRONMENT_FILE_DATA){0};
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
    camera_scene_data = (CAMERA_SCENE_DATA){0};
    rider_lists = (RIDER_LISTS){0};
    memcpy(leaderboards, leaderboard_defaults, sizeof(leaderboards));
    menu_navigation_state = (MENU_NAVIGATION_STATE){0};
    menu_volume_state = (MENU_VOLUME_STATE){0};
    memcpy(menu_volume_state.saved, menu_volume_defaults, sizeof(menu_volume_defaults));
    menu_keyboard_state = (MENU_KEYBOARD_STATE){0};
    memcpy(menu_keyboard_state.text, "________", 9);
    free(audio_bank_state.slots);
    audio_bank_state = (AUDIO_BANK_STATE){0};
    free(audio_voice_state.voices);
    audio_voice_state = (AUDIO_VOICE_STATE){0};
    free(frontend_audio_state.buffers[0]);
    free(frontend_audio_state.buffers[1]);
    free(frontend_audio_state.bank_header);
    frontend_audio_state = (FRONTEND_AUDIO_STATE){0};
    menu_music_state = (MENU_MUSIC_STATE){0};
    audio_level_state = (AUDIO_LEVEL_STATE){0};
    for (uint32 slot_idx = 0; slot_idx < 9; ++slot_idx)
    {
        free(race_audio_slot_state.slots[slot_idx].header.data);
    }
    race_audio_slot_state = (RACE_AUDIO_SLOT_STATE){0};
    free(race_audio_banks.common_header.data);
    free(race_audio_banks.vehicles_header.data);
    free(race_audio_banks.cues_header.data);
    race_audio_banks = (RACE_AUDIO_BANK_STATE){0};
    race_audio_delayed_state = (RACE_AUDIO_DELAY_STATE){0};
    free(race_audio_spatial.voices[0]);
    free(race_audio_spatial.voices[1]);
    free(race_audio_spatial.listeners);
    race_audio_spatial = (RACE_AUDIO_SPATIAL_STATE){0};
    XASSERT(race_audio_players.capacity <= 2u);

    if (race_audio_players.items)
        for (uint32 player_idx = 0; player_idx < race_audio_players.capacity; ++player_idx)
        {
            free(race_audio_players.items[player_idx].header.data);
        }
    free(race_audio_players.items);
    race_audio_players = (RACE_AUDIO_PLAYER_STATE){0};
    resource_routes_reset();
    pad_control = (PAD_CONTROL_STATE){0};
    environment_tuning = (ENVIRONMENT_TUNING){0};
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
    actor_arena = (ACTOR_ARENA){0};
    actor_pool_lifecycle = (ACTOR_POOL_LIFECYCLE){0};
    actor_spawn_rules = (ACTOR_POOL_SPAWN_RULES){0};
    geometry_selection = (GEOMETRY_SELECTION){0};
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
    actor_attachment_pool = (ACTOR_ATTACHMENT_POOL){0};
    free(animation_pool.instances);
    for (uint32 resource_idx = 0; resource_idx < ANIMATION_RESOURCE_SLOTS; ++resource_idx)
    {
        free(animation_pool.resources[resource_idx].file);
    }
    animation_pool = (ANIMATION_POOL){0};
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
    panorama_stream = (PANORAMA_STREAM_STATE){0};
    random_seed(0);
    frame_started = 0;
    return gpu_bind_psyq_state(&gpu_state) && data_files_init();
}

void pad_port_read(uint32 controller, uint8 packet[4])
{
    uint32 buttons = PadRead(controller);
    packet[0] = 0;
    packet[1] = 0x41;
    packet[2] = (uint8)(~buttons >> 8);
    packet[3] = (uint8)~buttons;
}

int runtime_frame(void)
{
    if (frame_started)
    {
        if (!gpu_present())
            return 0;
        VSync(0);
    }
    gpu_begin();
    frame_started = 1;
    return 1;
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

    (uint32) SetRCnt(0xF2000002, (uint16)0xFFFF, 4096);
    (uint32) ResetRCnt(0xF2000002);
    (uint32) StartRCnt(0xF2000002);
    host_exit_critical();
    game_timer.ticks = (uint32)0;
    game_timer.wraps = (uint32)0;
    return 0;
}

void game_wait_events(void)
{
    psx_native_poll_events();
    audio_spu_complete();
    /* Yield until the next real display field while native devices complete */
    VSync(0);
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
