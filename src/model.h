#ifndef MODEL_H
#define MODEL_H

#include "common.h"

typedef struct MODEL_BINDING MODEL_BINDING;

struct GEOMETRY_PIECE;
struct GEOMETRY_MODEL;
struct HD_MODEL_STATE;

typedef struct MODEL_TRANSFORM
{
    const struct GEOMETRY_PIECE *piece;
    uint8 piece_provided;
    sint16 rotation[9];
} MODEL_TRANSFORM;

typedef struct MODEL_TRANSFORM_BUFFER MODEL_TRANSFORM_BUFFER;

typedef struct MODEL_TRANSFORM_RANGE
{
    MODEL_TRANSFORM *records;
    uint32 count;
    MODEL_TRANSFORM_BUFFER *allocation;
} MODEL_TRANSFORM_RANGE;

enum
{
    MODEL_SHARED_TRANSFORM_COUNT = 18
};

const struct GEOMETRY_PIECE *model_transform_piece(const MODEL_TRANSFORM_RANGE *range, uint32 row);
sint16 *model_transform_rotation(const MODEL_TRANSFORM_RANGE *range, uint32 row);
void model_transform_set_piece(const MODEL_TRANSFORM_RANGE *range, uint32 row, const struct GEOMETRY_PIECE *piece);
void model_transform_identity(MODEL_TRANSFORM *record);

MODEL_TRANSFORM_RANGE model_transform_buffer_create(uint32 record_count);
uint32 model_release_transforms(MODEL_BINDING *binding);
void model_transform_buffers_reset(void);
MODEL_TRANSFORM_RANGE model_transform_shared_range(uint32 first_transform);
uint32 model_transform_shared_index(const MODEL_TRANSFORM_RANGE *range);
void model_transform_shared_records_reset(void);

struct ANIMATION_INSTANCE;

typedef struct MODEL_CHILD
{
    struct MODEL_BINDING *model;
    uint32 kind;
} MODEL_CHILD;

struct GEOMETRY_CATALOGUE_ENTRY;
struct MODEL_LOD_PROFILE;

struct RIDER_ACTOR;
struct RIDER_BODY_STATE;
struct AMBIENT_ACTOR_STATE;
struct PASSING_ACTOR_STATE;
struct ARENA_ACTOR;
struct TRAFFIC_ACTOR_CONTROL;
struct ACTOR_SPATIAL;
union ACTOR_DESCRIPTOR;

typedef enum MODEL_OWNER_KIND
{
    MODEL_OWNER_NONE,
    MODEL_OWNER_RIDER,
    MODEL_OWNER_BODY,
    MODEL_OWNER_AMBIENT,
    MODEL_OWNER_PASSING,
    MODEL_OWNER_ARENA,
    MODEL_OWNER_TRAFFIC,
    MODEL_OWNER_ATTACHMENT,
    MODEL_OWNER_COUNT
} MODEL_OWNER_KIND;

typedef struct MODEL_OWNER
{
    MODEL_OWNER_KIND kind;

    union
    {
        struct RIDER_ACTOR *rider;
        struct RIDER_BODY_STATE *body;
        struct AMBIENT_ACTOR_STATE *ambient;
        struct PASSING_ACTOR_STATE *passing;
        struct ARENA_ACTOR *arena;
        struct TRAFFIC_ACTOR_CONTROL *traffic;
    } actor;
} MODEL_OWNER;

struct MODEL_BINDING
{
    struct HD_MODEL_STATE *hd;
    const struct GEOMETRY_MODEL *geometry;
    struct GEOMETRY_CATALOGUE_ENTRY *catalogue;
    MODEL_TRANSFORM_RANGE transforms;
    uint32 flags, radius, scale;
    const struct MODEL_LOD_PROFILE *lod;
    struct MODEL_BINDING *next;
    uint32 view_distance[2];
    uint16 material;
    struct MODEL_BINDING *parent;
    MODEL_CHILD children[2];
    /* Packed coefficients, padding and translation share one live GTE payload */
    uint32 view_words[8];

    union
    {
        uint32 basis_words[8];
        sint16 basis_coefficients[9];
    };

    VEC3 display_position, view_position;
    sint16 local_offset[3];
    uint8 part_idx, transform_mode;
    /* Visibility, geometry preparation and render reuse share the original byte */
    uint8 render_flags;
    uint8 lod_idx[2];
    /* Stable native embedding retained across model payload clears */
    MODEL_OWNER owner;
    /* FF is the empty head; commands pack their next index into six bits */
    uint8 effect_head;
};

#if USE_NET
uint32 model_rider_material(uint32 rider);
#endif
uint32 model_get_dimensions(const MODEL_BINDING *binding, uint32 index, uint32 output[3]);
uint32 model_select_material(MODEL_BINDING *binding, uint32 id);
uint32 model_select_geometry(MODEL_BINDING *binding, uint32 kind, uint32 selector, uint32 allocate);
uint32 model_attach_child(MODEL_BINDING *parent, MODEL_BINDING *child, uint32 kind, uint32 index);
void model_detach_child(MODEL_BINDING *parent, MODEL_BINDING *expected, uint32 index);
uint32 model_select_part(MODEL_BINDING *binding, uint32 part_idx);
struct ANIMATION_INSTANCE **model_owner_animation_link(MODEL_BINDING *binding);
struct ACTOR_SPATIAL *model_owner_spatial(const MODEL_BINDING *binding);
union ACTOR_DESCRIPTOR *model_owner_descriptor(const MODEL_BINDING *binding);
void model_bindings_reset_links(void);
void model_binding_clear(MODEL_BINDING *binding);

struct MODEL_BINDING;

typedef struct MODEL_LOD_RANGE
{
    sint32 farther, nearer;
} MODEL_LOD_RANGE;

typedef struct MODEL_LOD_PROFILE
{
    const MODEL_LOD_RANGE *ranges;
    uint32 count;
} MODEL_LOD_PROFILE;

extern const MODEL_LOD_PROFILE model_lod_profiles[4];

uint32 model_lod_joint_mask(uint32 index);

uint32 model_update_lod(struct MODEL_BINDING *binding, uint32 players);

enum
{
    MODEL_VEHICLE_MATERIAL_START = 2,
    MODEL_VEHICLE_MATERIAL_COUNT = 24,
    MODEL_PEDESTRIAN_MATERIAL_START = MODEL_VEHICLE_MATERIAL_START + MODEL_VEHICLE_MATERIAL_COUNT,
    MODEL_PEDESTRIAN_MATERIAL_COUNT = 8,
    MODEL_MATERIAL_COUNT = MODEL_PEDESTRIAN_MATERIAL_START + MODEL_PEDESTRIAN_MATERIAL_COUNT
};

typedef struct MODEL_MATERIAL
{
    uint8 id, slot, u, v;
    uint16 layout, page_x, page, clut;
} MODEL_MATERIAL;

typedef struct MODEL_MATERIALS
{
    MODEL_MATERIAL entries[MODEL_MATERIAL_COUNT];
    MODEL_MATERIAL *rim;
    uint32 vehicle_count, pedestrian_count, next_clut;
    uint8 rider_clut_base[2];
} MODEL_MATERIALS;

extern MODEL_MATERIALS model_materials;
sint32 model_material_index(uint32 id);

uint32 model_material_load_defaults(void);
uint32 model_material_generate_pattern(uint32 players);
uint32 model_material_load_texture(uint8 *texture_chunk, uint32 chunk_bytes);
uint32 model_material_load_chunks(uint8 *chunk_data, sint32 chunk_bytes);
uint32 model_material_rider_clut_base(uint32 player);

extern const uint8 body_initial_materials[21];

typedef struct ACTOR_RENDER_QUEUE
{
    struct MODEL_BINDING *head;
} ACTOR_RENDER_QUEUE;

extern ACTOR_RENDER_QUEUE actor_render_queue;

uint32 model_prepare_view(struct MODEL_BINDING *binding, uint32 player_index);
sint32 model_rotation_from_angles(sint32 pitch, sint32 yaw, sint32 roll, sint16 output[9]);
void scene_queue_draw_models(uint32 owner, uint32 player_index);

uint32 model_render_queue_clear(void);

uint32 model_contact_effect_active(const MODEL_BINDING *binding);

const struct ACTOR_SPATIAL *model_shadow_plane(const MODEL_BINDING *binding, const sint32 **position, const sint16 **direction);

#endif
