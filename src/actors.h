#ifndef ACTORS_H
#define ACTORS_H

#include <stddef.h>

#include "xport.h"
#include "common.h"
#include "psx.h"
#include "track_map.h"
#include "model.h"
#include "session.h"
#include "scene_resources.h"

struct RIDER_ACTOR;

typedef struct RIDER_LIST_NODE
{
    struct RIDER_LIST_NODE *next, *prev;
    struct RIDER_ACTOR *rider;
} RIDER_LIST_NODE;

typedef struct RIDER_LISTS
{
    RIDER_LIST_NODE heads[5];
} RIDER_LISTS;

extern RIDER_LISTS rider_lists;
void rider_lists_reset(void);

uint32 packed_rider_list_insert(uint16 rider_slot, uint32 *packed_out);

enum
{
    RIDER_STATE_COUNT = 20,
    RIDER_ACTOR_LIMIT = 18
};

typedef struct RIDER_STATE
{
    uint8 flags, kind_flags;
    uint8 reaction_levels, reaction_period;
    uint32 reaction_ticks, attack_reach;
    uint8 damage_factor, base_strength, strength_limit, strength;
    uint8 peer_bias[RIDER_STATE_COUNT];
    uint8 base_durability, durability, label_id;
    uint8 strategy_weights[8];
    uint8 action, behavior_levels;
    uint16 spawn_tick_hi, hit_sources, hit_targets;
    uint8 event_marks, collision_speed_scale, last_source, last_target;
    ITEM_INVENTORY inventory;
    uint8 rank;
    uint32 finish_ticks;
} RIDER_STATE;

extern RIDER_STATE rider_states[RIDER_STATE_COUNT];
extern uint8 rider_state_indices[RIDER_ACTOR_LIMIT];
extern uint8 rider_actor_ids[RIDER_STATE_COUNT];

uint32 rider_levels_step(uint8 *levels, uint32 step);
uint32 rider_levels_adjust(uint8 *levels, sint32 delta);

uint32 rider_choose_strategy(RIDER_STATE *rider);
uint32 rider_choose_item(RIDER_STATE *rider);

typedef union ACTOR_DESCRIPTOR
{
    uint32 words[3];
    uint8 bytes[12];

    struct
    {
        uint16 tag, attributes;
        uint32 scene_id, geometry_kind;
    } state;
} ACTOR_DESCRIPTOR;

/* Packed local views retain the original fixed-width field boundaries */
typedef char actor_descriptor_layout[(sizeof(ACTOR_DESCRIPTOR) == 12 && offsetof(ACTOR_DESCRIPTOR, state.tag) == 0 && offsetof(ACTOR_DESCRIPTOR, state.attributes) == 2 && offsetof(ACTOR_DESCRIPTOR, state.scene_id) == 4 && offsetof(ACTOR_DESCRIPTOR, state.geometry_kind) == 8) ? 1 : -1];

struct SCENE_PLACEMENT;

struct COMPACT_ACTOR;

enum
{
    ACTOR_PROXIMITY_DISTANCE_Q16 = 0x00500000
};

enum
{
    ACTOR_PROXIMITY_PLAYERS = 2,
    ACTOR_PROXIMITY_SLOTS = 32,
    ACTOR_PROXIMITY_GROUPS = 3
};

typedef struct ACTOR_PROXIMITY_ENTRY
{
    uint16 slot;
    struct ACTOR_PROXIMITY_ENTRY *next;
    uint32 distance;
} ACTOR_PROXIMITY_ENTRY;

typedef struct ACTOR_PROXIMITY_GROUP
{
    uint32 count;
    ACTOR_PROXIMITY_ENTRY *head;
} ACTOR_PROXIMITY_GROUP;

typedef struct ACTOR_PROXIMITY_PLAYER
{
    uint32 slot_count;
    /* Native reservation preserves original allocation order */
    HEAP_BLOCK *reservation_addr;
    ACTOR_PROXIMITY_GROUP groups[ACTOR_PROXIMITY_GROUPS];
    ACTOR_PROXIMITY_ENTRY entries[ACTOR_PROXIMITY_SLOTS];
} ACTOR_PROXIMITY_PLAYER;

extern ACTOR_PROXIMITY_PLAYER proximity_players[ACTOR_PROXIMITY_PLAYERS];

void actor_proximity_rebuild(void);
void actor_proximity_evict(const struct SCENE_PLACEMENT *identity, uint32 player);

struct RIDER_BODY_STATE;
struct AMBIENT_ACTOR_STATE;
struct MODEL_BINDING;
uint32 rider_body_update_ground_state(struct RIDER_BODY_STATE *body, sint32 delta);
void actor_update_ground_motion(struct RIDER_BODY_STATE *body, struct AMBIENT_ACTOR_STATE *ambient, sint32 delta);
uint32 actor_update_ground_animation(struct MODEL_BINDING *binding);

struct SCENE_COMPACT_PLACEMENT;

enum
{
    ACTOR_POOL_COUNT = 7
};

typedef struct ACTOR_POOL_DESC
{
    uint32 *active_count;
    uint32 *last_idx;
} ACTOR_POOL_DESC;

typedef struct ACTOR_POOL_STATE
{
    uint32 active_count, first_free, last_idx;
    uint8 capacity, allocation_count;

    /* Pool kind selects heap ownership or a fixed native arena */
    union
    {
        HEAP_BLOCK *reservation;
        struct ARENA_ACTOR *arena;
    } allocation;

    /* Player presence in slots 0/1 and shared presence in slot 2 */
    uint32 player_presence_counts[3];
} ACTOR_POOL_STATE;

typedef struct ACTOR_ARENA
{
    uint32 free_bytes, first_transform;
} ACTOR_ARENA;

typedef struct ACTOR_POOL_LIFECYCLE
{
    uint8 riders_ready, models_ready, pools_ready;
} ACTOR_POOL_LIFECYCLE;

typedef struct ACTOR_POOL_SPAWN_RULES
{
    uint32 ambient_limit;
} ACTOR_POOL_SPAWN_RULES;

extern ACTOR_POOL_SPAWN_RULES actor_spawn_rules;
extern ACTOR_POOL_LIFECYCLE actor_pool_lifecycle;
extern ACTOR_ARENA actor_arena;
extern ACTOR_POOL_STATE actor_pool_state[ACTOR_POOL_COUNT];
extern ACTOR_POOL_DESC actor_pools[ACTOR_POOL_COUNT];
union ACTOR_DESCRIPTOR;
uint32 actor_pool_release(union ACTOR_DESCRIPTOR *descriptor, uint32 kind);
void actor_pools_allocate_secondary(void);
void actor_pools_init(void);
uint32 actor_pools_prepare_models(const uint8 placement_bytes[280]);
uint32 rider_pool_load(const uint8 *placement_bytes, sint32 bytes);

uint32 actor_pools_release(void);

struct RIDER_ACTOR *rider_actor_claim_slot(sint32 slot);
struct RIDER_BODY_STATE *rider_body_claim_slot(sint32 slot);

uint32 compact_actor_can_spawn(uint32 player);
struct COMPACT_ACTOR *compact_actor_spawn_from_placement(const struct SCENE_COMPACT_PLACEMENT *record, const struct RIDER_ACTOR *src_rider);
uint32 arena_reverse_spawn_from_placement(const struct SCENE_PLACEMENT *config, const struct RIDER_ACTOR *src_rider);

void scene_release_actors(uint32 scene_id, uint32 player_idx);

uint32 actor_pool_can_spawn(uint32 index);

struct CAMERA;

struct ACTOR_SPATIAL;

typedef union ACTOR_DIRECTION
{
    sint16 values[3];

    struct
    {
        sint16 x, y, z;
    };
} ACTOR_DIRECTION;

typedef union ACTOR_ORIENTATION
{
    sint16 values[9];
    MATRIX matrix;
} ACTOR_ORIENTATION;

typedef union ACTOR_MOVEMENT
{
    sint32 values[3];

    struct
    {
        sint32 x, y, z;
    };

    /* Launch direction shares the displacement storage */
    ACTOR_DIRECTION launch_dir;
    /* Follow mode reuses the first word for angle response */
    uint32 angle_response;
} ACTOR_MOVEMENT;

typedef char actor_vector3_layout[sizeof(VEC3) == 12 && offsetof(VEC3, x) == 0 && offsetof(VEC3, y) == 4 && offsetof(VEC3, z) == 8 ? 1 : -1];
typedef char actor_direction_layout[sizeof(ACTOR_DIRECTION) == 6 && offsetof(ACTOR_DIRECTION, x) == 0 && offsetof(ACTOR_DIRECTION, y) == 2 && offsetof(ACTOR_DIRECTION, z) == 4 ? 1 : -1];
typedef char actor_movement_layout[sizeof(ACTOR_MOVEMENT) == 12 && offsetof(ACTOR_MOVEMENT, x) == 0 && offsetof(ACTOR_MOVEMENT, y) == 4 && offsetof(ACTOR_MOVEMENT, z) == 8 ? 1 : -1];

typedef union ACTOR_BOUNDS_BASIS
{
    sint16 coefficients[9];

    struct
    {
        ACTOR_DIRECTION width_axis, height_axis, length_axis;
    };
} ACTOR_BOUNDS_BASIS;

typedef union ACTOR_GEOMETRY
{
    /* Collision vertices, action bounds and contact planes share one payload */
    VEC3 vertices[8];

    struct
    {
        VEC3 vertices[4];
        VEC3 center_offset;
        ACTOR_BOUNDS_BASIS basis;
    } action;

    struct
    {
        VEC3 vertices[6];
        ACTOR_DIRECTION probe_normal;
        ACTOR_DIRECTION support_normal;
        VEC3 probe_origin;
    } surface;
} ACTOR_GEOMETRY;

typedef char actor_bounds_basis_layout[sizeof(ACTOR_BOUNDS_BASIS) == 9 * sizeof(sint16) && offsetof(ACTOR_BOUNDS_BASIS, height_axis) == sizeof(ACTOR_DIRECTION) && offsetof(ACTOR_BOUNDS_BASIS, length_axis) == 2 * sizeof(ACTOR_DIRECTION) ? 1 : -1];
typedef char actor_geometry_action_layout[offsetof(ACTOR_GEOMETRY, action.center_offset) == 4 * sizeof(VEC3) && offsetof(ACTOR_GEOMETRY, action.basis) == 5 * sizeof(VEC3) ? 1 : -1];
typedef char actor_geometry_surface_layout[sizeof(ACTOR_GEOMETRY) == 8 * sizeof(VEC3) && offsetof(ACTOR_GEOMETRY, surface.probe_normal) == 6 * sizeof(VEC3) && offsetof(ACTOR_GEOMETRY, surface.support_normal) == 6 * sizeof(VEC3) + sizeof(ACTOR_DIRECTION) && offsetof(ACTOR_GEOMETRY, surface.probe_origin) == 7 * sizeof(VEC3) ? 1 : -1];

typedef struct ACTOR_COLLISION
{
    uint32 heading, heading_cosine, heading_sine;
    uint32 half_width, half_length, height;
    VEC3 origin;
    ACTOR_ORIENTATION basis;
    uint8 material, response;
    sint32 surface_result;
} ACTOR_COLLISION;

typedef union ACTOR_PARTICIPATION_FLAGS
{
    uint32 word;

    struct
    {
        uint16 active_flags;
        uint16 placement_flags;
    } parts;
} ACTOR_PARTICIPATION_FLAGS;

typedef char actor_participation_flags_size[sizeof(ACTOR_PARTICIPATION_FLAGS) == 4 ? 1 : -1];
typedef char actor_participation_flags_offset[offsetof(ACTOR_PARTICIPATION_FLAGS, parts.placement_flags) == 2 ? 1 : -1];

typedef struct ACTOR_SPATIAL
{
    VEC3 position;
    ACTOR_GEOMETRY geometry;
    ACTOR_COLLISION collision;
    uint32 mass;
    /* Activity and contact flags retain their combined word view */
    ACTOR_PARTICIPATION_FLAGS participation_flags;
    sint32 race_progress;
    ROAD_POSITION road_position;
    ROAD_ROUTE route;
    ROAD_SURFACE_CONTACT surface_contact;
    ROAD_SELECTION road_selection;
    ROAD_INTERSECTION_REFERENCE intersection;
    ACTOR_ORIENTATION world_basis;
    ACTOR_DIRECTION direction;
    ACTOR_MOVEMENT movement;
    VEC3 previous_position;
    sint32 speed;
    ACTOR_MOTION_RESPONSE motion_response;
} ACTOR_SPATIAL;

typedef struct COMPACT_ACTOR
{
    ACTOR_DESCRIPTOR descriptor;
    ACTOR_SPATIAL spatial;
} COMPACT_ACTOR;

enum
{
    COMPACT_ACTOR_LIMIT = 32
};

extern COMPACT_ACTOR compact_actors[COMPACT_ACTOR_LIMIT];

/* Compact descriptors are pool6 roots, not ordinary actor roots */
void compact_actor_reset_all(void);

struct RIDER_MOTION;

/* Borrow position12, geometry96 and tag2 bytes; return the captured actor kind */
uint32 actor_translate_vectors(sint32 position[3], VEC3 *vertices, const uint16 *actor_tag, struct RIDER_ACTOR *rider, const sint32 delta[3]);

void actor_spatial_clear_layout_intersections(void);
void compact_actor_reset_intersections(void);

/* Only file borrows end with the cache allocation */
void actor_spatial_invalidate_road_cache(void);

/* Native geometry and surface borrows retain live actor-specific fields */
uint32 actor_update_bounds(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, struct RIDER_MOTION *rider_motion);
uint32 actor_update_action_bounds(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, uint32 *action_selection);

uint32 actor_update_surface_origin(struct ACTOR_SPATIAL *spatial, const uint32 view_distance[2]);

void actor_rebuild_collision_basis(struct ACTOR_SPATIAL *spatial);

uint32 actor_route_is_blocked(const struct ACTOR_SPATIAL *spatial, const union ACTOR_DESCRIPTOR *descriptor);

uint32 actor_translate_bounds(struct MODEL_BINDING *binding, struct CAMERA *camera, const sint32 delta[3], uint32 mark_dirty);

uint32 actor_apply_banked_position(struct ACTOR_SPATIAL *spatial, sint32 angle);

uint32 actor_init_collision_bounds(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, const MODEL_BINDING *model, uint32 index);

uint32 actor_refresh_scene_block(ACTOR_DESCRIPTOR *descriptor, ACTOR_SPATIAL *spatial, const MODEL_BINDING *model);

void compact_actor_clear_scene_marker(COMPACT_ACTOR *actor, uint32 player);
void compact_update_road_presence(void);
uint32 actor_update_camera_visibility(ACTOR_SPATIAL *spatial, uint32 view_distance[2], sint32 lateral_limit, sint32 distance_limit);
uint32 point_is_near_player(uint32 kind, const sint32 point[3], uint32 group, uint32 extra, uint32 extended);
uint32 compact_update_player_presence(uint32 id, uint32 group);
uint32 actor_reset_spatial_basis(ACTOR_SPATIAL *state);

uint32 actor_snap_to_surface(ACTOR_SPATIAL *spatial, const uint32 view_distance[2], uint32 owner_flags);

#endif
