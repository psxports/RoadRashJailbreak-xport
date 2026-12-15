#ifndef AMBIENT_ACTORS_H
#define AMBIENT_ACTORS_H

#include "xport.h"
#include "track_map.h"
#include "actors.h"
#include "model.h"

struct RIDER_ACTOR;
struct SCENE_AMBIENT_PLACEMENT;

struct AMBIENT_ACTOR_STATE;

enum
{
    AMBIENT_ACTOR_LIMIT = 4
};

enum
{
    AMBIENT_ACTION_COUNT = 6,
    AMBIENT_ANIMATION_FIRST = 224,
    AMBIENT_ANIMATION_COUNT = 13
};

typedef struct AMBIENT_ACTION
{
    uint16 animation, next_action;
    uint8 next_variant;
} AMBIENT_ACTION;

extern AMBIENT_ACTION ambient_actions[AMBIENT_ACTION_COUNT];
extern uint16 ambient_animation_words[AMBIENT_ANIMATION_COUNT];
void ambient_actions_init(void);

typedef struct AMBIENT_ACTOR_STATE
{
    MODEL_BINDING model;
    ACTOR_DESCRIPTOR descriptor;
    ACTOR_SPATIAL spatial;
    /* Borrowed pool instance; cleared by the existing actor lifecycle */
    struct ANIMATION_INSTANCE *animation_instance;
    /* Action id and command marks retain their shared packed word */
    uint32 action_selection;
    uint32 action_ticks, flags;
    uint32 travel_limit, travel_distance;
    uint8 movement_mode, movement_flags, profile_idx, attachment_slot;
    uint32 contact_flags;
} AMBIENT_ACTOR_STATE;

extern AMBIENT_ACTOR_STATE ambient_actor_states[AMBIENT_ACTOR_LIMIT];

void ambient_actor_clear(AMBIENT_ACTOR_STATE *state);
void ambient_actor_reset_all(void);
void ambient_evict_farthest(void);

enum
{
    AMBIENT_ACTOR_PROFILE_COUNT = 19
};

typedef struct AMBIENT_ACTOR_PROFILE
{
    uint16 has_direction_variants;
    uint16 loop_animation, reaction_animation, alternate_animation;
    uint32 movement_speed, playback_speed;
} AMBIENT_ACTOR_PROFILE;

extern const AMBIENT_ACTOR_PROFILE ambient_actor_profiles[AMBIENT_ACTOR_PROFILE_COUNT];

void ambient_actor_update_all(sint32 delta);

struct AMBIENT_ACTOR_STATE *ambient_actor_spawn_from_placement(struct SCENE_AMBIENT_PLACEMENT *record, uint32 mode, const struct RIDER_ACTOR *src_rider);

void ambient_actor_move_all(sint32 delta);

void ambient_stop_attachment(AMBIENT_ACTOR_STATE *ambient);

#endif
