#ifndef RACE_H
#define RACE_H

#include "xport.h"
#include "audio.h"
#include "psx.h"

void race_setup_apply_menu(void);
uint32 race_setup_restore_after_demo(void);

uint32 race_setup_begin_race(void);
uint32 race_setup_release_resources(void);
void race_setup_restore_inventories(void);

uint32 race_frame_update(void);

uint32 race_movement_contact_block(uint32 delta);
uint32 race_movement_route_block(uint32 delta);
uint32 race_movement_surface_block(uint32 delta);
uint32 race_movement_placement_block(uint32 delta);

void race_activity_block(void);
void race_movement_activity_block(uint32 delta);
uint32 race_player_tail(uint32 delta);
uint32 race_movement_player_block(uint32 delta);

uint32 race_step_simulation(void);
uint32 scene_commit_animation_positions(void);

struct RIDER_ACTOR;

typedef union RACE_VIEW_MATRIX
{
    uint32 words[8];
    sint16 coefficients[9];
    MATRIX matrix;
} RACE_VIEW_MATRIX;

typedef struct RACE_VIEW
{
    uint32 mode, projection_distance, near_depth, far_depth;
    sint32 position[3], scaled_position[3];
    uint32 scale[3];
    RACE_VIEW_MATRIX basis, rotation;
    uint16 yaw;
} RACE_VIEW;

extern RACE_VIEW race_view_records[2];
extern RACE_VIEW *race_views[2];
void race_view_init(uint32 player);
uint32 matrix_transpose_basis(const sint16 source[9], sint16 output[9]);

uint32 race_view_prepare(uint32 argument);

uint32 race_prepare_actor_views(uint32 player_index);

uint32 scene_update_visibility(void);

void race_step_actor_simulation(uint32 delta);

uint32 race_update_stream_pause_reason(void);

enum
{
    RACE_RESULT_COUNT = 18
};

typedef struct RACE_FINISH_RECORD
{
    uint32 actor_id, rank, finished, ticks;
} RACE_FINISH_RECORD;

typedef struct RACE_RESULTS
{
    RACE_FINISH_RECORD entries[RACE_RESULT_COUNT];
} RACE_RESULTS;

extern RACE_RESULTS race_results;
void race_results_reset(void);
uint32 race_results_clear(void);
uint32 race_results_record(uint16 slot, uint32 flag);
uint32 race_results_complete(void);

enum
{
    RACE_MISSION_CHECKPOINT_COUNT = 5
};

typedef struct RACE_MISSION_CHECKPOINT
{
    uint16 route, progress;
} RACE_MISSION_CHECKPOINT;

typedef struct RACE_RULES
{
    uint32 police_enabled, traffic_enabled;
    RACE_MISSION_CHECKPOINT mission_checkpoints[RACE_MISSION_CHECKPOINT_COUNT];
    uint32 damage_divisor[3], rider_speed_scale_q7[3], actor_distance_limit_q16[3];
    uint32 time_limit_seconds[2], event_delay_ticks[2];
    /* Distance bytes retain the signed views used by mission logic */
    uint8 mission_offset, collision_speed_scale, mission_target_distance, mission_normal_offset;
    uint32 police_flash_interval_ticks[3];
    uint32 police_flash_pause_ticks[3];
    uint32 police_flash_cycles[3];
    uint32 single_pursuit_limit_seconds[3];
    uint32 versus_pursuit_limit_seconds[3];
    uint32 stationary_follow_distance[6];
    uint32 pursuit_player_start_speed[3];
    uint32 pursuit_rider_start_speed[3];
    uint32 alternate_player_start_speed[3];
    uint32 alternate_rider_start_speed[3];
    uint32 rider_spawn_interval_ticks[6];
    uint32 rider_spawn_distance[3];
    uint32 rider_spawn_probability[6];
    uint32 rider_respawn_speed[3];
    uint32 recovery_wait_ticks[3];
    uint32 outcome_speed_blend_ticks[3];
    uint32 pursuit_finish_rank_offset[3];
    uint32 following_separation_limit[3];
    uint32 race_activation_delay_q16[9];
    uint32 rider_speed_ramp_duration_q16[9];
    uint32 rider_speed_ramp_interval_q16[9];
    uint32 following_speed_margin[3];
    uint32 pursuit_intercept_distance_q16[3];
    uint32 police_speed_decay_delay_q16[3];
    uint32 police_speed_decay_interval_q16[3];
    uint32 police_speed_decay_step[3];
} RACE_RULES;

extern RACE_RULES race_rules;
void race_rules_reset(void);
uint16 race_rules_checkpoint_route(uint32 stage);
uint16 race_rules_checkpoint_progress(uint32 stage);

#endif
