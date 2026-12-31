#ifndef SESSION_H
#define SESSION_H

#include "xport.h"

typedef struct PROGRESS_TOTALS
{
    uint16 outcomes[6];
    uint16 interactions[2];
} PROGRESS_TOTALS;

typedef struct GAME_PROGRESS
{
    PROGRESS_TOTALS players[2];
    uint8 course_flags[12], tour_flags[4];
    uint8 reserved[2];
} GAME_PROGRESS;

extern GAME_PROGRESS game_progress;

uint32 game_progress_clear_courses(void);
uint32 game_progress_clear_tours(void);

uint32 game_progress_apply_tour_result(void);
uint32 game_progress_apply_course_result(void);
uint32 game_progress_apply_race_result(void);

enum
{
    GAME_DIFFICULTY_COUNT = 6
};

typedef struct GAME_DIFFICULTY
{
    sint32 time_limit_seconds;
    uint32 rider;
    sint16 round_count, versus_round_count;
} GAME_DIFFICULTY;

extern const GAME_DIFFICULTY game_difficulty[GAME_DIFFICULTY_COUNT];

typedef struct GAME_OPTIONS
{
    uint32 mode;
    uint8 difficulty, flags, local_players, track_index, course_id;
    uint8 opponents, traffic, police, return_menu, return_entry, round, demo_menu;
    uint8 saved_menu, event_round, player_count, active_player;
    uint8 progress_state, turn_complete, viewport_mode, changed;
    uint8 session_setting, saved_session_setting, option_latch, records_loaded, result_page;
    uint8 reserved[2];
} GAME_OPTIONS;

extern GAME_OPTIONS game_options;

uint32 game_settings_set_defaults(void);
void game_settings_reset(void);

enum
{
    PLAYER_RIDER_COUNT = 21,
    PLAYER_VEHICLE_TYPE_COUNT = 3
};

typedef struct PLAYER_STATISTICS
{
    uint8 item_transfers, knockdowns;
    uint16 hit_count;
} PLAYER_STATISTICS;

typedef struct PLAYER_PROFILE
{
    uint32 result_ticks;
    uint16 reserved;
    uint8 prev_rider, rider, pad_mode, vehicle_type, vehicle_variant, reserved_tag;
    uint16 inventory_mask;
    uint8 selected_item, selected_amount;
    uint32 packed_amounts;
    uint8 capacity_bonus, team_setting, result_counter, player_option;
    PLAYER_STATISTICS statistics[2];
    uint32 result_status;
} PLAYER_PROFILE;

typedef struct PLAYER_RANKING
{
    PLAYER_PROFILE profiles[6];
    uint8 order[6];
} PLAYER_RANKING;

extern PLAYER_PROFILE player_profiles[6];
extern PLAYER_RANKING player_ranking;

struct RIDER_ACTOR;

void player_profile_set_result(struct RIDER_ACTOR *primary_rider, uint32 player);

typedef struct ITEM_INVENTORY
{
    uint16 inventory_mask;
    uint8 selected_item, selected_amount;
    uint32 packed_amounts;
} ITEM_INVENTORY;

extern ITEM_INVENTORY opponent_inventory[16];

enum
{
    SESSION_PLAYER_COUNT = 2
};

enum
{
    RACE_SPLIT_COUNT = 4
};

typedef struct RACE_TIMING_STATE
{
    uint32 time_limit_ticks, mission_start_ticks;
    /* Preserved constructor-only word; no current reader has been found */
    uint32 startup_word;
    uint32 split_pos[RACE_SPLIT_COUNT];
    uint32 split_ticks[RACE_SPLIT_COUNT];
    uint32 travel_distance[SESSION_PLAYER_COUNT];
} RACE_TIMING_STATE;

enum
{
    COMBAT_TARGET_NONE = 224
};

typedef struct COMBAT_TARGET_CACHE
{
    uint16 target_slot;
    uint32 ticks;
} COMBAT_TARGET_CACHE;

enum
{
    COMBAT_HIT_HISTORY_COUNT = 4
};

typedef struct COMBAT_HIT
{
    struct RIDER_ACTOR *attacker, *target;
    uint32 ticks;
} COMBAT_HIT;

typedef struct RACE_CONTROL_STATE
{
    uint32 outcome_flags, demo_mode;
    /* The original transition timer serves both restart countdown and completion wait */
    uint32 completion_delay, transition_ticks;
    uint32 initial_progress, extra_actors_enabled;
    uint32 update_phase, phase_ticks;
    uint32 rounds_remaining, alternate_spawn_side;
    uint32 wait_event_ticks, outcome_ticks, route_change_ticks;
    uint32 traffic_check_ticks[SESSION_PLAYER_COUNT];
    uint32 traffic_cooldown_ticks[SESSION_PLAYER_COUNT];
    /* The visibility step folds the second count into slot zero before combat uses it */
    uint16 rider_visibility_counts[SESSION_PLAYER_COUNT];
    uint32 police_flash_ticks, police_flash_sequence;
    uint32 inactive_motion_participation_seen, combat_idle_delay_ticks;
    uint32 ambient_avoidance_delay_ticks;
    COMBAT_TARGET_CACHE combat_targets[SESSION_PLAYER_COUNT];
    COMBAT_HIT combat_hits[COMBAT_HIT_HISTORY_COUNT];
    uint32 passing_elapsed_ticks, scene_service_ticks;
    uint32 last_pool3_spawn_tick, speed_bias_cache_tick, speed_bias_phase;
    uint8 last_random_turn;
    uint32 passing_actor_limits[SESSION_PLAYER_COUNT];
    uint32 passing_spawn_delays[SESSION_PLAYER_COUNT];
    uint32 passing_forward_distance, passing_reverse_distance;
    uint16 passing_probability[3];
} RACE_CONTROL_STATE;

/* Resident session, originally SLUS_010.53:800D5D38; runtime layout is native */
typedef struct SESSION_STATE
{
    uint8 mode, io_resume_mode, step_requested, restart_pending;
    uint8 race_mode, reload_flags, target_player, round_count;
    uint16 time_limit;
    uint8 team_setting[SESSION_PLAYER_COUNT];
    uint32 ticks, race_ticks, prev_ticks, frame_ticks, step_ticks, animation_ticks;
    uint16 io_pause_reason, io_pause_resolved;
    uint32 io_pause_ticks, player_count, pad_count;
    uint8 opponent_flags, mission_phase;
    uint16 difficulty_setting;
    uint32 difficulty, course_id, event_round;
    uint32 rider[SESSION_PLAYER_COUNT];
    uint32 vblank_count;
    /* Native initialization group flags, originally SLUS_010.53:8005ACA8 */
    uint32 initialized_groups;
    RACE_CONTROL_STATE race_control;
    RACE_TIMING_STATE race_timing;
} SESSION_STATE;

extern SESSION_STATE session_state;
extern SESSION_STATE *cur_session;

#if USE_NET
uint32 online_course_players(void);
#endif

static inline uint32 course_asset_players(const SESSION_STATE *state)
{
#if USE_NET
    uint32 family = online_course_players();
    if (family)
        return family;
#endif
    return state->player_count;
}

void session_init_startup_defaults(void);

#endif
