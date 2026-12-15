#ifndef MISSION_PLACEMENTS_H
#define MISSION_PLACEMENTS_H

#include "xport.h"
#include "common.h"

enum
{
    MISSION_PLACEMENT_STAGES = 2
};

struct PASSING_ACTOR_STATE;
struct RIDER_ACTOR;

typedef struct MISSION_PLACEMENT
{
    uint32 lateral, progress, attributes;
} MISSION_PLACEMENT;

typedef struct MISSION_PLACEMENT_STAGE
{
    /* Reserve original heap capacity for these entries */
    HEAP_BLOCK *reservation_ref;
    uint32 count;
    MISSION_PLACEMENT *entries;
} MISSION_PLACEMENT_STAGE;

typedef struct MISSION_PLACEMENT_STATE
{
    MISSION_PLACEMENT_STAGE stages[MISSION_PLACEMENT_STAGES];
    struct PASSING_ACTOR_STATE *first_passing_actor;
    struct RIDER_ACTOR *leader;
    VEC3 exit_camera_position;
    uint32 travel_direction;
} MISSION_PLACEMENT_STATE;

extern MISSION_PLACEMENT_STATE mission_placements;
uint32 mission_placements_load(const char *configuration_path);
uint32 mission_placements_release(void);

uint32 mission_update_race_phase(void);

#endif
