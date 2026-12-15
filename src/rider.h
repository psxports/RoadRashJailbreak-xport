#ifndef RIDER_H
#define RIDER_H

#include <stddef.h>

#include "xport.h"
#include "actors.h"
#include "model.h"
#include "common.h"

typedef struct POLICE_RIDER_TEMPLATE
{
    uint8 damage_factor, base_strength, strength_limit, strength;
    uint8 reaction_levels, behavior_levels, base_durability, selected_item;
    uint16 inventory_mask;
    uint32 max_speed;
} POLICE_RIDER_TEMPLATE;

typedef struct POLICE_RIDER_STATE
{
    uint32 active_count, total_count, target_player_mask;
    uint8 template_valid;
    POLICE_RIDER_TEMPLATE defaults;
} POLICE_RIDER_STATE;

extern POLICE_RIDER_STATE police_riders;
struct RIDER_ACTOR;

uint32 police_capture_rider_defaults(const struct RIDER_ACTOR *rider);

struct RIDER_ACTOR *police_find_inactive_rider(void);

uint32 police_mark_packed_targets(uint32 packed);

uint32 police_update_respawns(uint32 delta, uint32 enabled);

uint32 police_adjust_active_count(uint32 change);

struct RIDER_BODY_STATE;

typedef struct RIDER_MOTION
{
    MODEL_BINDING model;
    ACTOR_DESCRIPTOR descriptor;
    /* Borrowed pool instance; cleared by the existing actor lifecycle */
    struct ANIMATION_INSTANCE *animation_instance;
    struct RIDER_BODY_STATE *body;
    struct RIDER_ACTOR *paired_rider;
    ACTOR_SPATIAL spatial;
    /* Road projection borrow ends when numeric bounds replace the scratch geometry */
    const struct ROAD_PIECE *ahead_piece;
    /* Contact power and collision flags share the original state word */
    uint32 impact_state;
    uint32 input_flags;
    uint32 state_flags;
    uint32 mode_flags;
    sint32 speed;
    uint32 speed_sq;
} RIDER_MOTION;

void rider_motion_reset_all(void);

void rider_update_pair_route(struct RIDER_ACTOR *rider);
uint32 rider_update_pair_routes(void);
uint32 rider_update_environment_flags(void);
uint32 rider_update_race_progress(void);
uint32 rider_update_road_surfaces(void);
uint32 rider_has_road_link(const struct RIDER_ACTOR *rider);

uint32 rider_update_motion_list(struct RIDER_ACTOR *rider);
uint32 rider_update_displacement_motion(struct RIDER_ACTOR *rider);
void rider_motion_update_all(sint32 delta);

uint32 rider_begin_paired_recovery(struct RIDER_ACTOR *actor_rider_owner);

void rider_update_route_dir(void);

uint32 rider_reset_motion(struct RIDER_ACTOR *object_rider_owner);
uint32 rider_reset_road_basis(struct RIDER_ACTOR *rider);
uint32 rider_align_road_heading(struct RIDER_ACTOR *rider);

typedef union RIDER_PITCH
{
    struct
    {
        sint32 rate, accel, origin;
        uint32 ticks;
    } motion;

    /* Basis mode retains the high halves of acceleration and sample time */
    struct
    {
        ACTOR_DIRECTION row2;
        uint16 retained_accel_hi;
        ACTOR_DIRECTION row1;
        uint16 retained_ticks_hi;
    } basis;
} RIDER_PITCH;

typedef char rider_pitch_alias_layout[sizeof(RIDER_PITCH) == 16 && offsetof(RIDER_PITCH, motion.rate) == 0 && offsetof(RIDER_PITCH, motion.accel) == 4 && offsetof(RIDER_PITCH, motion.origin) == 8 && offsetof(RIDER_PITCH, motion.ticks) == 12 && offsetof(RIDER_PITCH, basis.row2) == 0 && offsetof(RIDER_PITCH, basis.row1) == 8 ? 1 : -1];

typedef struct RIDER_CONTROLS
{
    uint32 steer_accel;
    uint32 drive_command;
    uint32 drive_limit;
    uint32 brake_command;
    uint32 brake_limit;
    uint32 engine_rpm;
    uint32 lean_input;
    uint32 lean_lift;
    uint32 pitch_angle;
    RIDER_PITCH pitch;
} RIDER_CONTROLS;

struct PAD_INPUT;
uint32 rider_input_chord_recent_release(const struct PAD_INPUT *input, uint32 selector);
uint32 rider_input_primary_held(const struct PAD_INPUT *input, uint32 selector);
uint32 rider_input_primary_released(const struct PAD_INPUT *input, uint32 selector);
void rider_apply_action_input(const struct PAD_INPUT *input, struct RIDER_ACTOR *rider);

uint32 rider_update_boost_input(struct RIDER_ACTOR *actor_rider_owner, uint32 delta);
uint32 rider_update_control_forces(struct RIDER_ACTOR *primary_rider);

typedef struct RIDER_DYNAMICS
{
    sint32 bank_angle;
    sint32 bank_rate;
    sint32 bank_target;
    uint32 bank_filter;
    sint32 steer_angle;
    sint32 steer_rate;
    sint32 steer_accel;
    sint32 steer_origin;
    sint32 steer_reference;
    sint32 steer_blend;
    sint32 heading_angle;
    sint32 heading_rate;
    sint32 heading_accel;
    sint32 heading_target;
    sint32 yaw_angle;
    uint32 brake_slip;
    uint32 drive_slip;
    uint32 event_time;
    sint32 roll_angle;
    uint32 lean_bias;
    uint32 angular_limit;
    uint32 control_lock_time;
    uint32 effect_time;
    uint32 effect_duration;
    uint32 side_gravity;
    uint32 brake_load;
    uint32 friction_force;
    uint32 rolling_force;
    uint32 base_drag;
    uint32 net_drag;
    uint32 surface_offset;
    uint32 body_offset;
    VEC3 gravity;
    uint32 contact_projection[2];
} RIDER_DYNAMICS;

uint32 rider_update_bank_steering(struct RIDER_ACTOR *rider);
uint32 race_step_rider_motion(sint32 delta);

uint32 rider_begin_mode_transition(struct RIDER_ACTOR *actor_rider_owner);
uint32 rider_update_steering_dynamics(struct RIDER_ACTOR *primary_rider);
void rider_update_motion_response(struct RIDER_ACTOR *rider, uint32 delta);
uint32 rider_publish_paired_motion_response(struct RIDER_ACTOR *actor_rider_owner);
uint32 rider_response_blend_limit(sint32 speed_limit, sint32 target_speed, sint32 phase);

union ACTOR_DESCRIPTOR;
struct ACTOR_SPATIAL;
struct ROAD_ZONE;
struct ROAD_PIECE;

typedef enum RIDER_SUPPORT_KIND
{
    RIDER_SUPPORT_NONE,
    RIDER_SUPPORT_ACTOR,
    RIDER_SUPPORT_ZONE,
    RIDER_SUPPORT_PIECE
} RIDER_SUPPORT_KIND;

/* Borrow the live source; the tag distinguishes unrelated resource and actor layouts */
typedef struct RIDER_SUPPORT
{
    RIDER_SUPPORT_KIND kind;

    union
    {
        struct
        {
            const union ACTOR_DESCRIPTOR *descriptor;
            const struct ACTOR_SPATIAL *spatial;
        } actor;
        struct ROAD_ZONE *zone;
        const struct ROAD_PIECE *piece;
    } source;
} RIDER_SUPPORT;

/* Identity comparisons do not reinterpret a road record as an actor */
static inline int rider_support_is_actor(const RIDER_SUPPORT *support, const union ACTOR_DESCRIPTOR *descriptor)
{
    return support->kind == RIDER_SUPPORT_ACTOR && support->source.actor.descriptor == descriptor;
}

static inline int rider_support_same(const RIDER_SUPPORT *stored_support, const RIDER_SUPPORT *candidate)
{
    if (stored_support->kind != candidate->kind)
        return 0;
    switch (stored_support->kind)
    {
        case RIDER_SUPPORT_NONE:
            return 1;
        case RIDER_SUPPORT_ACTOR:
            return stored_support->source.actor.descriptor == candidate->source.actor.descriptor;
        case RIDER_SUPPORT_ZONE:
            return stored_support->source.zone == candidate->source.zone;
        case RIDER_SUPPORT_PIECE:
            return stored_support->source.piece == candidate->source.piece;
    }
    return 0;
}

typedef struct RIDER_POSE
{
    VEC3 pivot_pos;

    /* Ground displacement reuses the first six basis halfwords */
    union
    {
        struct
        {
            ACTOR_DIRECTION side, up, forward;
        } basis;

        sint16 basis_coefficients[9];
        uint16 motion_delta_halves[6];
    };

    sint16 support_n[3], steer_dir[3], steer_angle;
    RIDER_SUPPORT ground_ref, contact_ref;
    uint16 wheel_angle[2], wheel_bias, ground_pitch, lean_rate, lean_angle;
    uint8 boost_count, gear;
    uint8 visibility_level, visibility_rank;
} RIDER_POSE;

typedef char rider_pose_basis_alias_layout[sizeof(((RIDER_POSE *)0)->basis) == 18 && offsetof(RIDER_POSE, basis.up) == offsetof(RIDER_POSE, basis) + 6 && offsetof(RIDER_POSE, basis.forward) == offsetof(RIDER_POSE, basis) + 12 && offsetof(RIDER_POSE, basis_coefficients) == offsetof(RIDER_POSE, basis) && offsetof(RIDER_POSE, motion_delta_halves) == offsetof(RIDER_POSE, basis) && offsetof(RIDER_POSE, support_n) == offsetof(RIDER_POSE, basis) + 18 ? 1 : -1];

uint32 rider_pose_motion_delta(const RIDER_POSE *pose, uint32 axis);
void rider_pose_set_motion_delta(RIDER_POSE *pose, uint32 axis, uint32 motion_delta);

uint32 rider_update_wheel_pose(struct RIDER_ACTOR *rider, uint32 delta);
uint32 rider_update_ground_orientation(struct RIDER_ACTOR *rider);

typedef struct RIDER_CONTACT
{
    sint32 cached_speed;
    ACTOR_DIRECTION cached_dir, target_dir;
    uint16 side_speed;
    VEC3 target_pos, blend_delta;
    uint32 blend_rate, blend_phase;
    uint32 contact_ids;
    uint32 secondary_surface_result;
} RIDER_CONTACT;

struct AMBIENT_ACTOR_STATE;
struct PASSING_ACTOR_STATE;

uint32 rider_resolve_pair_response(struct RIDER_ACTOR *actor, struct RIDER_ACTOR *other, uint32 actor_face, uint32 other_face, sint16 normal[3]);
struct RIDER_ACTOR *actor_project_pair_contact(struct RIDER_ACTOR *actor, struct RIDER_ACTOR *other, uint32 paired_mask, uint32 heading_delta, sint32 forward_offset, sint32 lateral_offset, uint32 *actor_face, uint32 *other_face, sint32 translation[3]);

uint32 rider_resolve_passing_contact(struct RIDER_ACTOR *rider, struct PASSING_ACTOR_STATE *obstacle, uint32 actor_face, uint32 other_face, sint32 translation[3]);
uint32 rider_resolve_surface_impact(struct RIDER_ACTOR *rider, const struct ACTOR_SPATIAL *surface_spatial, const union ACTOR_DESCRIPTOR *surface_descriptor, uint32 actor_face, uint32 surface_face, sint32 translation[3], sint16 normal[3]);
void rider_resolve_box_surface_contact(struct RIDER_ACTOR *rider, const struct ACTOR_SPATIAL *surface_spatial, const union ACTOR_DESCRIPTOR *surface_descriptor);
uint32 actor_resolve_airborne_contact(struct RIDER_BODY_STATE *body, struct AMBIENT_ACTOR_STATE *ambient);
uint32 rider_resolve_vertical_contact(struct RIDER_ACTOR *rider);
uint32 rider_resolve_surface_plane_contact(struct RIDER_ACTOR *rider, const struct ACTOR_SPATIAL *contact_spatial, const union ACTOR_DESCRIPTOR *contact_descriptor, sint16 normal[3], uint32 mode, uint32 force, sint32 translation[3]);
void rider_resolve_dynamic_actor_contact(struct RIDER_ACTOR *primary, struct RIDER_BODY_STATE *other_body, struct AMBIENT_ACTOR_STATE *other_ambient);

uint32 rider_resolve_tilted_surface_contact(struct RIDER_ACTOR *rider, const struct ACTOR_SPATIAL *surface_spatial, sint32 radius, sint32 translation[3], uint32 *power);
void rider_resolve_actor_motion_contact(struct RIDER_ACTOR *actor_rider_owner, const struct ACTOR_SPATIAL *surface_spatial, const union ACTOR_DESCRIPTOR *surface_descriptor);

uint32 rider_turn_to_direction(struct RIDER_ACTOR *primary_rider, uint32 current);
uint32 rider_collision_feedback(struct RIDER_ACTOR *rider, const struct RIDER_BODY_STATE *other, sint32 impact_speed, sint32 full_scale_speed, sint32 limit_divisor);

uint32 rider_apply_collision_damage(struct RIDER_ACTOR *actor_rider_owner, sint32 amount, sint32 ratio, sint32 divisor, sint32 mode);

uint32 rider_apply_contact_normal(struct RIDER_ACTOR *primary_rider, RIDER_SUPPORT contact, sint16 normal[3], sint32 mode);
uint32 rider_resolve_surface_contact(struct RIDER_ACTOR *rider, sint16 normal[3], uint32 contact_flags, sint32 surface_speed, struct ROAD_ZONE *surface, sint32 translation[3]);

void rider_apply_contact_blend(struct RIDER_ACTOR *rider, const VEC3 *target, const ACTOR_DIRECTION *direction, const sint32 *magnitude, uint32 slow_blend);
uint32 rider_update_contact_motion(struct RIDER_ACTOR *rider);
uint32 rider_project_motion_on_surface(struct RIDER_ACTOR *rider, const sint32 position[3]);

enum
{
    RIDER_EVENT_CAPACITY = 16
};

typedef struct RIDER_EVENT
{
    uint16 code, arg, timer, stamp;
} RIDER_EVENT;

struct TRACK_MAP_INTERSECTION;

typedef struct RIDER_EVENT_QUEUE
{
    RIDER_EVENT packets[RIDER_EVENT_CAPACITY];
    uint16 control_timer;
    uint8 count;
    const struct TRACK_MAP_INTERSECTION *route_intersection;
    uint8 route_choice;
} RIDER_EVENT_QUEUE;

void rider_update_target_event(struct RIDER_ACTOR *rider);
uint32 rider_reset_finish_events(struct RIDER_ACTOR *rider);
uint32 rider_event_enqueue(struct RIDER_ACTOR *rider, RIDER_EVENT *event, uint32 mode);

/* Packet access excludes the one-past position */
void rider_events_clear(RIDER_EVENT_QUEUE *queue);
RIDER_EVENT *rider_event_at(RIDER_EVENT_QUEUE *queue, uint32 index);
uint8 rider_event_count(const RIDER_EVENT_QUEUE *queue);
void rider_event_set_count(RIDER_EVENT_QUEUE *queue, uint8 count);

uint32 rider_events_step_frame(uint32 delta);

void rider_enter_wait(struct RIDER_ACTOR *rider);
void rider_pop_event(struct RIDER_ACTOR *rider);

void rider_begin_finish(struct RIDER_ACTOR *rider, uint32 reason);

typedef struct RIDER_SPEED_CONTROL
{
    uint32 target_distance, target_speed_sq, target_speed;
    uint8 flags, speed_bias;
} RIDER_SPEED_CONTROL;

uint32 rider_update_follow_speed(struct RIDER_ACTOR *rider, struct RIDER_ACTOR *other, sint32 delta);
uint32 rider_update_route_target(struct RIDER_ACTOR *rider);
uint32 rider_compute_target_speed(struct RIDER_ACTOR *rider, uint32 delta);
uint32 rider_update_target_speed(struct RIDER_ACTOR *rider, uint32 delta);

enum
{
    RIDER_PHYSICS_COUNT = 5
};

typedef struct RIDER_PHYSICS
{
    uint32 mass;
    uint32 steering_scale;
    uint32 traction_load_scale;
    uint32 brake_force_scale;
    uint32 brake_force_divisor;
    uint32 rpm_min;
    uint32 rpm_max;
    uint32 rpm_step;
    uint32 engine_force_scale;
    uint32 lateral_grip_scale;
    uint32 brake_grip_scale;
    uint32 drive_grip_scale;
    uint32 slide_speed_threshold;
    uint32 ground_traction_min;
    uint32 slide_response_scale;
    uint32 wheelspin_response;
    uint32 braking_response;
    uint32 max_speed;
    uint32 pitch_limit;
    uint32 steering_limit;
    uint32 drag_force;
    uint32 angular_turn_limit;
    uint32 speed_drag_scale;
    uint32 left_lean_pivot_x;
    uint32 left_lean_pivot_y;
    uint32 right_lean_pivot_x;
    uint32 right_lean_pivot_y;
    uint32 ground_roll_rate;
    uint32 air_roll_rate;
    uint32 lean_response_rate;
    uint32 roll_speed_coefficient;
    uint32 steer_speed_coefficient;
    uint32 steer_speed_slope;
    uint32 steer_speed_offset;
    uint32 rolling_resistance;
    uint32 aero_resistance;
    uint32 lean_angle_offset;
    uint32 steer_force_bias;
    uint32 steer_force_scale;
    uint32 steer_force_gain;
    uint32 steer_damping;
    uint32 steer_gain;
    uint32 steer_restore;
    uint32 steer_response;
    uint32 boost_power_scale;
    uint32 throttle_rise_rate;
    uint32 throttle_fall_rate;
    uint32 brake_rise_rate;
    uint32 brake_fall_rate;
    uint32 response_low_speed;
    uint32 response_high_speed;
    uint32 turn_response_low;
    uint32 turn_response_high;
    uint32 turn_response_slope;
    uint32 lean_acceleration_low;
    uint32 lean_acceleration_high;
    uint32 lean_acceleration_slope;
    uint32 steer_acceleration_low;
    uint32 steer_acceleration_high;
    uint32 steer_acceleration_slope;
    uint32 angular_speed_limit;
    uint32 angular_force_limit;
    uint32 angular_velocity_scale;
    uint32 angular_target_scale;
    uint32 extra_lean_limit;
    uint32 lateral_speed_response;
    uint32 assisted_turn_rate;
    uint32 pitch_rate;
    uint32 pitch_damping;
    uint32 impact_angle_threshold;
    uint32 gear_ratios[10], power_curve[29];
    uint16 negative_lean_limit, positive_lean_limit, roll_lock;
    uint8 gear_count, boost_capacity;
} RIDER_PHYSICS;

typedef struct RIDER_PHYSICS_POOL
{
    RIDER_PHYSICS specs[RIDER_PHYSICS_COUNT];
    /* Native reservation preserves original specification storage budget */
    HEAP_BLOCK *reservation_addr;
    uint32 group_flags;
} RIDER_PHYSICS_POOL;

extern RIDER_PHYSICS_POOL rider_physics;
void rider_physics_decode(RIDER_PHYSICS *spec, const uint8 record[448]);
uint32 rider_physics_curve(const RIDER_PHYSICS *spec, uint32 idx);
uint32 rider_physics_drive_limit(const RIDER_PHYSICS *specification, sint32 normal_gravity, sint32 steer_angle, sint32 surface_grip);

uint32 rider_select_physics(uint32 index);
uint32 rider_physics_load_level(RIDER_PHYSICS *specs);
uint32 rider_physics_read_file(const char *path, uint8 physics_bytes[448]);

enum
{
    RIDER_KIND_COUNT = 3
};

typedef struct RIDER_KIND_TUNING
{
    sint8 relation_thresholds[2];
    sint8 other_kind_bias, same_kind_bias;
    uint8 item_priority[9];
    uint8 reaction_gate, min_target_speed_scale;
    sint8 special_kind_bias, relation_bias[2][2];
    uint32 front_range, rear_range, lateral_range;
    uint32 speed_scale;
} RIDER_KIND_TUNING;

enum
{
    RIDER_SPEED_BIAS_PHASE_COUNT = 3,
    RIDER_SPEED_BIAS_BAND_COUNT = 5,
    RIDER_STEER_REACTION_COUNT = 20,
    RIDER_STEER_TRANSITION_REACTION = 4
};

typedef struct RIDER_STEER_REACTION
{
    uint8 lock_ticks, rate, action_step;
} RIDER_STEER_REACTION;

typedef struct RIDER_AI_TUNING
{
    uint8 rank_limits[4], strategy_weights[8];
    uint32 interaction[20];
    uint32 peer_adjustments[2], self_adjustments[2], event_adjustments;
    sint8 speed_bias[RIDER_SPEED_BIAS_PHASE_COUNT][RIDER_SPEED_BIAS_BAND_COUNT][4];
    RIDER_STEER_REACTION steer_reactions[RIDER_STEER_REACTION_COUNT];
} RIDER_AI_TUNING;

extern RIDER_KIND_TUNING rider_kind_tuning[RIDER_KIND_COUNT];
extern RIDER_AI_TUNING rider_ai_tuning;

void rider_tuning_reset(void);

void rider_tuning_load_speed_scales(const uint8 *tuning_bytes, sint32 speed_scale_offset);

void rider_tuning_load_globals(void);

enum
{
    FIGHT_GROUP_COUNT = 40,
    FIGHT_RECORD_BYTES = 12
};

typedef struct FIGHT_GROUP_HEADER
{
    uint16 default_clip;
    uint8 event_count, move_count;
    uint32 events_offset, moves_offset;
} FIGHT_GROUP_HEADER;

typedef struct FIGHT_EVENT
{
    uint32 start_ticks, end_ticks, command;
} FIGHT_EVENT;

typedef struct FIGHT_MOVE
{
    uint16 clip, end_clip, response[2], hit_power;
    uint8 reach, step_frame;
} FIGHT_MOVE;

typedef char FIGHT_HEADER_SIZE_CHECK[sizeof(FIGHT_GROUP_HEADER) == FIGHT_RECORD_BYTES ? 1 : -1];
typedef char FIGHT_EVENT_SIZE_CHECK[sizeof(FIGHT_EVENT) == FIGHT_RECORD_BYTES ? 1 : -1];
typedef char FIGHT_MOVE_SIZE_CHECK[sizeof(FIGHT_MOVE) == FIGHT_RECORD_BYTES ? 1 : -1];

typedef struct FIGHT_GROUP
{
    const FIGHT_EVENT *events;
    /* Physical remainder includes following event and move records */
    const uint8 *moves;
    uint32 move_bytes;
} FIGHT_GROUP;

typedef struct FIGHT_DATA
{
    HEAP_BLOCK *reservation_addr;
    uint8 *file;
    uint32 file_bytes;
    FIGHT_GROUP groups[FIGHT_GROUP_COUNT];
    FIGHT_EVENT *events;
} FIGHT_DATA;

extern FIGHT_DATA fight_data;
HEAP_BLOCK *fight_data_load(const char *name);

enum
{
    RIDER_SETUP_RECORD_BYTES = 64,
    RIDER_SETUP_FILE_RECORDS = 27,
    RIDER_SETUP_CAPACITY = 32,
    RIDER_SETUP_FILE_BYTES = RIDER_SETUP_RECORD_BYTES * RIDER_SETUP_FILE_RECORDS
};

typedef struct RIDER_SETUP_RECORD
{
    sint8 variant;
    uint8 retained1[3];
    uint8 label_id, kind_flags, reaction_levels, reaction_period;
    uint32 attack_reach;
    uint8 mass_le[4];
    uint8 damage_factor, base_strength, strength_limit, strength;
    uint8 peer_bias[20];
    uint16 inventory_mask;
    uint8 base_durability, collision_speed_scale;
    uint8 strategy_weights[8];
    uint8 retained52, behavior_levels, rider_material, body_material;
    uint8 rider_scale[4], body_scale[4];
} RIDER_SETUP_RECORD;

typedef struct RIDER_SETUP_TABLE
{
    RIDER_SETUP_RECORD records[RIDER_SETUP_CAPACITY];
} RIDER_SETUP_TABLE;

typedef char RIDER_SETUP_RECORD_LAYOUT_CHECK[sizeof(RIDER_SETUP_RECORD) == RIDER_SETUP_RECORD_BYTES && offsetof(RIDER_SETUP_RECORD, attack_reach) == 8 && offsetof(RIDER_SETUP_RECORD, mass_le) == 12 && offsetof(RIDER_SETUP_RECORD, inventory_mask) == 40 && offsetof(RIDER_SETUP_RECORD, strategy_weights) == 44 && offsetof(RIDER_SETUP_RECORD, rider_material) == 54 && offsetof(RIDER_SETUP_RECORD, rider_scale) == 56 && offsetof(RIDER_SETUP_RECORD, body_scale) == 60 ? 1 : -1];
uint32 rider_setup_load(RIDER_SETUP_TABLE *setup);

/* Native rider components share one stable owner, independent of guest row layout */
typedef struct RIDER_ACTOR
{
    RIDER_MOTION motion;
    RIDER_CONTROLS controls;
    RIDER_DYNAMICS dynamics;
    RIDER_CONTACT contact;
    RIDER_EVENT_QUEUE events;
    RIDER_POSE pose;
    RIDER_SPEED_CONTROL speed;
    RIDER_PHYSICS *physics;
    RIDER_STATE *descriptor;
    RIDER_LIST_NODE list_node;
} RIDER_ACTOR;

extern RIDER_ACTOR rider_actors[RIDER_ACTOR_LIMIT];

typedef struct RIDER_MOVEMENT_QUEUE
{
    RIDER_ACTOR *riders[RIDER_ACTOR_LIMIT];
    uint32 count;
} RIDER_MOVEMENT_QUEUE;

extern RIDER_MOVEMENT_QUEUE rider_movement_queue;

void rider_actor_reset_auxiliary(void);
void rider_actor_reset_physics(void);

void rider_init_pool_velocity(void);

uint32 rider_count_kind(uint32 kind, uint32 *attached_out);
uint32 rider_find_nearest(const RIDER_ACTOR *source);

void rider_reset_pool_motion(void);
void rider_init_start_event_timers(void);

void rider_prepare_relations(RIDER_ACTOR *primary_rider);
uint32 rider_actor_spawn_paired(RIDER_ACTOR *parent, const RIDER_SETUP_TABLE *resources, uint32 variant, sint32 slot);

typedef struct RIDER_PLACEMENT
{
    sint32 lateral_offset, progress_offset;

    /* Selection becomes heading reversal immediately before construction */
    union
    {
        uint32 rider_choice;
        uint32 reverse_heading;
    };
} RIDER_PLACEMENT;

typedef char rider_placement_layout[sizeof(RIDER_PLACEMENT) == 12 && offsetof(RIDER_PLACEMENT, lateral_offset) == 0 && offsetof(RIDER_PLACEMENT, progress_offset) == 4 && offsetof(RIDER_PLACEMENT, rider_choice) == 8 && offsetof(RIDER_PLACEMENT, reverse_heading) == 8 ? 1 : -1];

RIDER_ACTOR *rider_actor_create(RIDER_PLACEMENT *placement, const RIDER_SETUP_TABLE *resources, uint32 selection, uint32 *mask_out, uint32 flags);

uint32 rider_scene_init_animations(void);
void rider_apply_participation(struct RIDER_ACTOR *rider, uint32 previous);
void rider_refresh_participation(struct RIDER_ACTOR *rider, uint32 force);
void rider_refresh_pool_participation(void);
void rider_restore_participation(struct RIDER_ACTOR *rider, uint32 reset);
uint32 rider_respawn_at_track_offset(struct RIDER_ACTOR *rider);
uint32 rider_activate_participation(struct RIDER_ACTOR *rider);

typedef struct RIDER_ACTOR_ROOTS
{
    RIDER_ACTOR *primary, *secondary;
    RIDER_ACTOR *players[2];
    uint8 team[RIDER_ACTOR_LIMIT];
} RIDER_ACTOR_ROOTS;

extern RIDER_ACTOR_ROOTS rider_actor_roots;

uint32 rider_label_choose(RIDER_ACTOR *primary_rider);

uint32 rider_resolve_peer_fight(struct RIDER_ACTOR *rider, struct RIDER_ACTOR *other, sint32 delta, uint32 flags);
uint32 rider_update_close_peer(struct RIDER_ACTOR *rider, struct RIDER_ACTOR *other, sint32 delta);
uint32 rider_update_fight_step(struct RIDER_ACTOR *rider);
uint32 rider_check_fight_contact(const struct RIDER_ACTOR *attacker, const struct RIDER_ACTOR *defender, sint32 lateral_offset, sint32 forward_offset, uint32 *hit_flags_io);
uint32 rider_begin_peer_fight(struct RIDER_ACTOR *rider, struct RIDER_ACTOR *other);
uint32 rider_prepare_fight_action(struct RIDER_ACTOR *actor_rider_owner, uint32 flags);
void rider_transfer_peer_item(struct RIDER_ACTOR *recipient, struct RIDER_ACTOR *donor, uint32 flags, uint32 *transfer_flags_io);
uint32 rider_finish_against_peer(struct RIDER_ACTOR *rider, struct RIDER_ACTOR *peer, uint32 mode);
uint32 rider_apply_combat_hit(struct RIDER_ACTOR *attacker, struct RIDER_ACTOR *defender, uint32 side_flags, uint32 hit_flags);
uint32 rider_update_peer_fight(struct RIDER_ACTOR *rider, struct RIDER_ACTOR *other);
void rider_increment_stat(struct RIDER_ACTOR *rider, uint32 kind, uint32 side);
void rider_credit_recent_hits(struct RIDER_ACTOR *target);

uint32 rider_peer_step(uint32 delta);

uint32 rider_peer_distance(const struct ACTOR_SPATIAL *subject, const struct RIDER_ACTOR *peer);
uint32 rider_peer_clearance_allowed(const struct RIDER_ACTOR *rider, const struct RIDER_ACTOR *peer, sint32 longitudinal_delta);
uint32 rider_peer_follow_allowed(const struct RIDER_ACTOR *rider, const struct RIDER_ACTOR *peer, sint32 longitudinal_delta);
uint32 rider_peer_speed_gap_allowed(const struct RIDER_ACTOR *rider, const struct RIDER_ACTOR *peer, sint32 longitudinal_delta);
uint32 rider_peer_lateral_allowed(const struct RIDER_ACTOR *rider, const struct RIDER_ACTOR *peer, sint32 longitudinal_delta);
uint32 rider_peer_response_shift(struct RIDER_ACTOR *rider, uint16 other_id, sint32 delta);
uint32 rider_peer_finish_target_allowed(const struct RIDER_ACTOR *rider, const struct RIDER_ACTOR *peer, sint32 longitudinal_delta);
uint32 rider_peer_action_allowed(const struct RIDER_ACTOR *rider, const struct RIDER_ACTOR *other, sint32 longitudinal_delta);
void rider_apply_peer_contact(struct RIDER_ACTOR *rider, struct RIDER_ACTOR *other, sint32 delta);
uint32 rider_update_peer_responses(uint32 delta, uint32 skip_mask, uint32 active_mask);

uint32 rider_compute_race_rank(struct RIDER_ACTOR *rider, uint32 rank_mode);
uint32 rider_collect_inactive(uint32 *inactive_mask);

#endif
