#ifndef TRAFFIC_H
#define TRAFFIC_H

#include <stddef.h>

#include "xport.h"
#include "common.h"
#include "model.h"

enum
{
    TRAFFIC_EVENT_LIMIT = 6
};

typedef struct TRAFFIC_EVENT
{
    uint32 road_key, position;
    uint8 selector, models[3], enabled;
    uint16 activation_range;
} TRAFFIC_EVENT;

typedef struct TRAFFIC_PREFERENCE
{
    uint8 selector, model_choice;
    uint16 activation_range;
} TRAFFIC_PREFERENCE;

typedef struct TRAFFIC_PROFILE
{
    uint32 road_key, min_position, max_position;
    uint16 variant, activation_range;
} TRAFFIC_PROFILE;

typedef struct TRAFFIC_PLACEMENT
{
    uint32 profile_count, choice_index;
    TRAFFIC_PROFILE profiles[3];
} TRAFFIC_PLACEMENT;

enum
{
    TRAFFIC_MOTION_LIMIT = 18,
    TRAFFIC_MOTION_KEYS = 7,
    TRAFFIC_MOTION_AXIS_KEYS = 21
};

typedef struct TRAFFIC_MOTION
{
    uint8 type, relative_frame, vertical_adjustment, key_count;
    uint32 durations[TRAFFIC_MOTION_KEYS];
    uint32 distance_tangents[TRAFFIC_MOTION_KEYS], distances[TRAFFIC_MOTION_KEYS];
    /* Flat axis-major arrays keep every indexed key within one actual C array */
    uint32 positions[TRAFFIC_MOTION_AXIS_KEYS], tangents[TRAFFIC_MOTION_AXIS_KEYS];
    uint32 speeds[TRAFFIC_MOTION_KEYS], roll[TRAFFIC_MOTION_KEYS];
} TRAFFIC_MOTION;

typedef char traffic_motion_wire_layout[(sizeof(TRAFFIC_MOTION) == 312 && offsetof(TRAFFIC_MOTION, durations) == 4 && offsetof(TRAFFIC_MOTION, distance_tangents) == 32 && offsetof(TRAFFIC_MOTION, distances) == 60 && offsetof(TRAFFIC_MOTION, positions) == 88 && offsetof(TRAFFIC_MOTION, tangents) == 172 && offsetof(TRAFFIC_MOTION, speeds) == 256 && offsetof(TRAFFIC_MOTION, roll) == 284) ? 1 : -1];
typedef char traffic_placement_wire_layout[(sizeof(TRAFFIC_PREFERENCE) == 4 && offsetof(TRAFFIC_PREFERENCE, activation_range) == 2 && sizeof(TRAFFIC_PROFILE) == 16 && offsetof(TRAFFIC_PROFILE, min_position) == 4 && offsetof(TRAFFIC_PROFILE, max_position) == 8 && offsetof(TRAFFIC_PROFILE, variant) == 12 && offsetof(TRAFFIC_PROFILE, activation_range) == 14) ? 1 : -1];

enum
{
    TRAFFIC_ACTOR_LIMIT = 3
};

typedef struct TRAFFIC_RENDER_BINDING
{
    MODEL_BINDING model;
    /* Selected geometry variant */
    uint32 variant;
} TRAFFIC_RENDER_BINDING;

typedef struct TRAFFIC_ACTOR_CONTROL
{
    uint16 id;
    TRAFFIC_RENDER_BINDING render;
    VEC3 anchor;
    uint32 angles[2];
    VEC3 pos;
    uint32 scene_id;
    sint16 basis[9];
    sint16 dir[3];
    uint32 speed;
    sint16 base_basis[9];
    uint8 direction_sign[2];
    uint32 segment, start_ticks, elapsed_ticks;
    /* Borrowed from the active native model array */
    TRAFFIC_MOTION *model;
} TRAFFIC_ACTOR_CONTROL;

typedef char traffic_actor_anchor_layout[sizeof(((TRAFFIC_ACTOR_CONTROL *)0)->anchor) == 3 * sizeof(sint32) && offsetof(TRAFFIC_ACTOR_CONTROL, angles) == offsetof(TRAFFIC_ACTOR_CONTROL, anchor) + sizeof(VEC3) ? 1 : -1];

typedef struct TRAFFIC_STATE
{
    /* Backend reservations preserve heap allocation and release order */
    HEAP_BLOCK *models_reservation, *actors_reservation;
    HEAP_BLOCK *transforms_reservation;
    HEAP_BLOCK *events_reservation;
    TRAFFIC_EVENT events[TRAFFIC_EVENT_LIMIT];
    TRAFFIC_PREFERENCE preferences[2];
    TRAFFIC_PLACEMENT placement;
    TRAFFIC_ACTOR_CONTROL actor_control[TRAFFIC_ACTOR_LIMIT];
    MODEL_TRANSFORM transforms[TRAFFIC_ACTOR_LIMIT];
    TRAFFIC_MOTION models[TRAFFIC_MOTION_LIMIT];
    uint32 model_capacity;
    uint32 model_count, event_count, active_count;
} TRAFFIC_STATE;

extern TRAFFIC_STATE traffic_state;

uint32 traffic_prepare_models(uint32 player_idx);
sint32 traffic_select_choice(void);
uint32 traffic_load_placement(const uint8 config_bytes[280]);
void traffic_init(void);
uint32 traffic_release(void);
void traffic_spawn_actor(uint32 selector, uint32 mode, const sint32 position[3], const sint16 rotation[9], TRAFFIC_MOTION *config);
uint32 traffic_step(sint32 delta);

#endif
