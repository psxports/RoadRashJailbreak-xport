#ifndef COLLISION_H
#define COLLISION_H

#include "common.h"
#include "xport.h"

struct RIDER_ACTOR;
struct ARENA_ACTOR;
struct CAMERA;
struct ACTOR_SPATIAL;
union ACTOR_DESCRIPTOR;

enum
{
    COLLISION_CONTACT_COUNT = 8
};

typedef struct COLLISION_CONTACT
{
    uint16 actor_id, other_id;
    sint16 normal[3];
    uint16 flags;
    /* Only the kind8 branch borrows a BSDT record */
    struct ROAD_ZONE *zone;
    VEC3 translation;
    uint32 faces, depth;
} COLLISION_CONTACT;

enum
{
    COLLISION_GRID_ROWS = 48,
    COLLISION_GRID_COLS = 24,
    COLLISION_LINK_COUNT = 129
};

typedef struct COLLISION_LINK
{
    uint8 next, actor_id;
} COLLISION_LINK;

enum
{
    COLLISION_PLAYER_MASK_COUNT = 2,
    COLLISION_SURFACE_COUNT = 8
};

typedef struct COLLISION_PLAYER_BARRIER
{
    uint32 road_key, position[3];
    sint16 normal[3], active;
    uint32 resource_id;
} COLLISION_PLAYER_BARRIER;

typedef struct COLLISION_STATE
{
    COLLISION_CONTACT contacts[COLLISION_CONTACT_COUNT];
    uint32 contact_count, time_step;
    uint32 prev_player_links[COLLISION_PLAYER_MASK_COUNT], player_links[COLLISION_PLAYER_MASK_COUNT];
    uint16 pending_player_interactions[COLLISION_PLAYER_MASK_COUNT];
    uint32 split_flags;
    uint8 split_bias_delta[16];
    uint32 propagation_mask, surface_count;
    uint8 surface_ids[COLLISION_SURFACE_COUNT];
    uint32 origin_x[2], origin_z[2];
    /* Element128 is the initialized terminator read by the four-way traversal */
    COLLISION_LINK links[COLLISION_LINK_COUNT];
    uint8 cells[COLLISION_GRID_ROWS][COLLISION_GRID_COLS];
} COLLISION_STATE;

extern COLLISION_STATE collision_state;
/* Resident player barriers survive collision overlay reloads */
extern COLLISION_PLAYER_BARRIER collision_player_barriers[2];

enum
{
    COLLISION_SECONDARY_GROUP_COUNT = 5
};

extern const uint32 collision_record_offsets[COLLISION_SECONDARY_GROUP_COUNT];

struct RIDER_BODY_STATE;
struct AMBIENT_ACTOR_STATE;
struct PASSING_ACTOR_STATE;

typedef struct ACTOR_SWEEP_RESULT
{
    struct RIDER_ACTOR *rider;
    /* A non-rider hit selects the caller-owned other shape */
    int other;
} ACTOR_SWEEP_RESULT;

uint32 actor_apply_impact_response(struct RIDER_BODY_STATE *body, struct AMBIENT_ACTOR_STATE *ambient, const sint16 normal[3], sint32 impact_speed, const sint16 other_direction[3], uint32 same_actor, uint32 force);

uint32 actor_resolve_normal_contact(struct ACTOR_SPATIAL *spatial, const union ACTOR_DESCRIPTOR *descriptor, const sint16 normal[3], sint32 minimum);
uint32 collision_box_face_basis(const VEC3 *box, const sint16 basis[9], uint32 face, sint16 normal[3], sint32 corner[3]);
uint32 collision_find_box_vertex(const VEC3 *points, const sint16 basis[9], const VEC3 *box, uint32 excluded_faces, uint32 *face, uint32 *depth);
uint32 actor_overlap_bounds(const struct ACTOR_SPATIAL *actor, const VEC3 *other_geometry, const uint32 *other_heading, uint32 *actor_face, uint32 *other_face, sint32 translation[3]);

ACTOR_SWEEP_RESULT actor_sweep_pair(struct RIDER_ACTOR *actor, struct ACTOR_SPATIAL *other, const union ACTOR_DESCRIPTOR *other_descriptor, struct RIDER_ACTOR *other_rider, uint32 *actor_face, uint32 *other_face, sint32 translation[3], uint32 *power);
uint32 collision_resolve_box_contact(struct ARENA_ACTOR *arena, struct CAMERA *camera, const struct ACTOR_SPATIAL *bounds);
uint32 collision_merge_contact(COLLISION_CONTACT *record);
void collision_init(void);
void collision_register_surface(struct ACTOR_SPATIAL *actor, uint32 view_distance[2], const union ACTOR_DESCRIPTOR *surface);

uint32 collision_query_neighbors(uint16 *output, uint32 *count_io, const sint32 position[3], sint32 radius, uint32 mask, uint16 exclude_id);
uint32 collision_step(sint32 delta);
uint32 collision_clear_player_barrier(uint32 object, uint32 index);
void collision_cache_player_barrier(const void *definition_bytes, uint32 resource_id, uint32 player_index);

struct MODEL_BINDING;
uint32 actor_resolve_road_contact(struct MODEL_BINDING *binding, struct CAMERA *camera, uint32 mode);

uint32 collision_reflect_motion(const sint16 surface_normal[3], sint16 *direction, sint32 *speed, sint32 movement[3], sint32 response_weight, sint32 min_speed, uint32 zero_vertical);
uint32 actor_select_contact_axis(const struct ACTOR_SPATIAL *actor, struct ACTOR_SPATIAL *other, sint16 output[3]);

uint32 actor_find_penetrating_vertex(const VEC3 *points, const sint16 normal[3], const sint32 origin[3], uint32 *distance_out, uint32 *count_out);

#endif
