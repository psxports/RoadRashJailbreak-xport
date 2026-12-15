#ifndef ARENA_ACTORS_H
#define ARENA_ACTORS_H

#include "actors.h"
#include "common.h"

struct RIDER_ACTOR;
struct SCENE_PLACEMENT;

enum
{
    ARENA_FORWARD_ACTOR_COUNT = 14,
    ARENA_REVERSE_ACTOR_COUNT = 18
};

typedef union ARENA_CONTACT_ROTATION
{
    struct
    {
        sint16 basis[9];
        uint16 hold_ticks;
    } contact;

    struct
    {
        QUAT cur;
        /* These coefficients belong to the contact basis view */
        uint16 axis_tail[2];
        QUAT target;
    } blend;
} ARENA_CONTACT_ROTATION;

typedef char arena_contact_rotation_alias[(sizeof(ARENA_CONTACT_ROTATION) == 20 && offsetof(ARENA_CONTACT_ROTATION, blend.target) == 12 && offsetof(ARENA_CONTACT_ROTATION, contact.hold_ticks) == offsetof(ARENA_CONTACT_ROTATION, blend.target) + offsetof(QUAT, w)) ? 1 : -1];

typedef struct ARENA_CONTACT_MOTION
{
    ARENA_CONTACT_ROTATION rotation;
    VEC3 position;
    uint32 flags;
    /* Q16 angular state for the matrix Y/Z input components */
    uint32 angle_y, rate_y, angle_z, rate_z;
    /* Q16 angle or transition fraction selected by the contact flags */
    uint32 phase;
} ARENA_CONTACT_MOTION;

typedef struct ARENA_ACTOR
{
    ACTOR_DESCRIPTOR descriptor;
    MODEL_BINDING model;
    ACTOR_SPATIAL spatial;
    /* Forward-pool contact state is unused by reverse actors */
    ARENA_CONTACT_MOTION contact_motion;
} ARENA_ACTOR;

extern ARENA_ACTOR arena_forward_actors[ARENA_FORWARD_ACTOR_COUNT];
extern ARENA_ACTOR arena_reverse_actors[ARENA_REVERSE_ACTOR_COUNT];

uint32 arena_actor_init_from_placement(const struct SCENE_PLACEMENT *config, ARENA_ACTOR *arena, uint32 kind, const struct RIDER_ACTOR *src_rider);
uint32 arena_forward_spawn_from_placement(const struct SCENE_PLACEMENT *config, const struct RIDER_ACTOR *src_rider);
void arena_step_forward_motion(sint32 delta);
void arena_update_forward_dynamics(sint32 delta);

void arena_actor_reset_intersections(void);
void arena_update_reverse_presence(void);
void arena_start_turn_response(ARENA_ACTOR *arena, const sint16 *travel_dir, const sint16 *support_n, const sint16 *surface_up, sint32 impact_speed);

uint32 arena_resolve_actor_bounds(const ACTOR_SPATIAL *bounds, ARENA_ACTOR *arena);
uint32 arena_apply_plane_contact(ARENA_ACTOR *arena, const sint32 origin[3], const sint16 normal[3], uint32 mode);
uint32 arena_apply_actor_contact(ARENA_ACTOR *arena, const ACTOR_SPATIAL *other, const sint16 normal[3]);
void arena_reset_descriptors(void);

#endif
