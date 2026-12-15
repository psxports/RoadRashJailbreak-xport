#ifndef PASSING_ACTORS_H
#define PASSING_ACTORS_H

#include <stddef.h>

#include "xport.h"
#include "actors.h"
#include "model.h"

enum
{
    PASSING_ACTOR_LIMIT = 16
};

typedef union PASSING_ACTOR_CONTROL
{
    uint8 bytes[8];
    uint32 words[2];

    struct
    {
        uint32 stopped_ticks;
        uint8 lane_side, behavior_flags, contact_flags, rider_index;
    } state;
} PASSING_ACTOR_CONTROL;

/* Byte and word aliases must address the same local native payload */
typedef char passing_control_layout[(sizeof(PASSING_ACTOR_CONTROL) == 8 && offsetof(PASSING_ACTOR_CONTROL, state.stopped_ticks) == 0 && offsetof(PASSING_ACTOR_CONTROL, state.lane_side) == 4 && offsetof(PASSING_ACTOR_CONTROL, state.behavior_flags) == 5 && offsetof(PASSING_ACTOR_CONTROL, state.contact_flags) == 6 && offsetof(PASSING_ACTOR_CONTROL, state.rider_index) == 7) ? 1 : -1];

typedef struct PASSING_ACTOR_STATE
{
    /* Common spatial core and distinct passing movement control */
    MODEL_BINDING model;
    ACTOR_DESCRIPTOR descriptor;
    ACTOR_SPATIAL spatial;
    PASSING_ACTOR_CONTROL control;
} PASSING_ACTOR_STATE;

extern PASSING_ACTOR_STATE passing_actor_states[PASSING_ACTOR_LIMIT];
void passing_actor_clear(PASSING_ACTOR_STATE *state);
void passing_actor_reset_all(void);

sint32 passing_nearest_geometry_kind_zero(const ACTOR_SPATIAL *src, uint32 *stopped_out);

uint32 passing_update_spawns(uint32 delta);

struct SCENE_PASSING_PLACEMENT;

PASSING_ACTOR_STATE *passing_actor_spawn_from_placement(const struct SCENE_PASSING_PLACEMENT *specification, const struct RIDER_ACTOR *src_rider);
PASSING_ACTOR_STATE *passing_spawn_obstacle_for_rider(const struct RIDER_ACTOR *rider, const struct RIDER_ACTOR *src_rider);
void passing_actor_update_all(uint32 delta);

#endif
