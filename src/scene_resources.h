#ifndef SCENE_RESOURCES_H
#define SCENE_RESOURCES_H

#include <stddef.h>

#include "xport.h"
#include "psx.h"
#include "resource_io.h"
#include "resource_stream.h"

void scene_render_special_material(RESOURCE_MATERIAL *material);

uint32 gamebin_load(void);

/* Serialized placement fields stay live in their owning DATA cache block */
typedef struct SCENE_PLACEMENT
{
    uint16 kind_le, selector_le, marker_le, map_block_le;
    uint32 route_key_le;
    uint16 orientation_flags_le;
    sint16 orientation_le[3];
    sint32 position_le[3];
    uint32 lateral_le, progress_le;
    uint32 z_spread_le, x_spread_le, spawn_threshold_le;
    uint32 reserved_le[2];
    uint16 direction_le, participation_flags_le;
} SCENE_PLACEMENT;

typedef struct SCENE_PASSING_PLACEMENT
{
    SCENE_PLACEMENT placement;
    uint16 turn_le, reserved_le;
} SCENE_PASSING_PLACEMENT;

/* The constructor consumes this prefix of the 76-byte ambient file row */
typedef struct SCENE_AMBIENT_PLACEMENT
{
    SCENE_PLACEMENT placement;
    uint32 travel_limit_le;
} SCENE_AMBIENT_PLACEMENT;

typedef struct SCENE_COMPACT_PLACEMENT
{
    SCENE_PLACEMENT placement;
    /* Shape one and shape two interpret these six words differently */
    uint32 shape_le[6];
} SCENE_COMPACT_PLACEMENT;

typedef struct SCENE_OBJECT_HEADER
{
    uint16 counts_le[5], reserved_le;
    uint32 resource_id_le;
    uint32 prefix_le[5];
    uint32 table_offsets_le[5];
} SCENE_OBJECT_HEADER;

typedef struct SCENE_OBJECT_GROUP
{
    SCENE_PLACEMENT *records;
    const uint16 *count_le;
    /* The five file groups have distinct serialized row widths */
    uint32 record_bytes, capacity;
} SCENE_OBJECT_GROUP;

enum
{
    SCENE_OBJECT_GROUP_COUNT = 5
};

typedef struct SCENE_OBJECT_TABLES
{
    const SCENE_OBJECT_HEADER *header;
    uint8 *allocation;
    uint32 bytes;
    SCENE_OBJECT_GROUP groups[SCENE_OBJECT_GROUP_COUNT];
} SCENE_OBJECT_TABLES;

typedef char scene_placement_wire_size[sizeof(SCENE_PLACEMENT) == 64 ? 1 : -1];
typedef char scene_placement_route_offset[offsetof(SCENE_PLACEMENT, route_key_le) == 8 ? 1 : -1];
typedef char scene_placement_position_offset[offsetof(SCENE_PLACEMENT, position_le) == 20 ? 1 : -1];
typedef char scene_placement_direction_offset[offsetof(SCENE_PLACEMENT, direction_le) == 60 ? 1 : -1];
typedef char scene_placement_flags_offset[offsetof(SCENE_PLACEMENT, participation_flags_le) == 62 ? 1 : -1];
typedef char scene_passing_placement_wire_size[sizeof(SCENE_PASSING_PLACEMENT) == 68 ? 1 : -1];
typedef char scene_ambient_placement_prefix_size[sizeof(SCENE_AMBIENT_PLACEMENT) == 68 ? 1 : -1];
typedef char scene_compact_placement_wire_size[sizeof(SCENE_COMPACT_PLACEMENT) == 88 ? 1 : -1];
typedef char scene_object_header_wire_size[sizeof(SCENE_OBJECT_HEADER) == 56 ? 1 : -1];
typedef char scene_object_links_offset[offsetof(SCENE_OBJECT_HEADER, table_offsets_le) == 36 ? 1 : -1];

uint32 scene_resources_update_spawns(void);

struct SCENE_RESOURCE;

/* Scene-file vertices carry a live shade byte in the second GTE word */
#pragma pack(push, 1)

typedef union SCENE_VERTEX
{
    struct
    {
        uint16 x_le, y_le, z_le;
        uint8 shade, retained;
    };

    uint16 coord_le[3];
    uint32 words_le[2];
} SCENE_VERTEX;

#pragma pack(pop)

typedef char scene_vertex_wire_size[sizeof(SCENE_VERTEX) == 8 ? 1 : -1];

typedef struct SCENE_VERTEX_BUFFER
{
    const uint8 *allocation;
    uint32 bytes, origin;
} SCENE_VERTEX_BUFFER;

const SCENE_VERTEX *scene_vertex_span(const SCENE_VERTEX_BUFFER *buffer, sint32 first_vertex, uint32 count);

#pragma pack(push, 1)

typedef struct SCENE_VERTEX_INDEX
{
    uint16 index_le;
} SCENE_VERTEX_INDEX;

#pragma pack(pop)

typedef struct SCENE_VERTEX_INDICES
{
    const uint8 *allocation;
    uint32 bytes, origin;
} SCENE_VERTEX_INDICES;

typedef char scene_vertex_index_wire_size[sizeof(SCENE_VERTEX_INDEX) == 2 ? 1 : -1];
typedef char scene_vertex_coordinate_offsets[(offsetof(SCENE_VERTEX, y_le) == 2 && offsetof(SCENE_VERTEX, z_le) == 4) ? 1 : -1];
typedef char scene_vertex_payload_offsets[(offsetof(SCENE_VERTEX, shade) == 6 && offsetof(SCENE_VERTEX, retained) == 7) ? 1 : -1];
#if defined(_MSC_VER)
typedef char scene_vertex_byte_alignment[__alignof(SCENE_VERTEX) == 1 ? 1 : -1];
typedef char scene_vertex_index_byte_alignment[__alignof(SCENE_VERTEX_INDEX) == 1 ? 1 : -1];
#else
typedef char scene_vertex_byte_alignment[__alignof__(SCENE_VERTEX) == 1 ? 1 : -1];
typedef char scene_vertex_index_byte_alignment[__alignof__(SCENE_VERTEX_INDEX) == 1 ? 1 : -1];
#endif
const SCENE_VERTEX_INDEX *scene_vertex_index_span(const SCENE_VERTEX_INDICES *table, sint32 first_entry, uint32 count);

/* Serialized scalar records retain byte alignment in DATA */
#pragma pack(push, 1)

typedef struct SCENE_PROJECTION_RANGE
{
    uint32 start_le, count_le;
} SCENE_PROJECTION_RANGE;

#pragma pack(pop)

typedef struct SCENE_PROJECTION_RANGES
{
    const SCENE_PROJECTION_RANGE *records;
    uint32 capacity;
} SCENE_PROJECTION_RANGES;

#pragma pack(push, 1)

typedef struct SCENE_FACE_GROUP
{
    uint32 packet_offset_le, triangle_count_le, quad_count_le;
} SCENE_FACE_GROUP;

#pragma pack(pop)

typedef struct SCENE_FACE_GROUPS
{
    const SCENE_FACE_GROUP *records;
    uint32 capacity;
} SCENE_FACE_GROUPS;

typedef char scene_projection_range_wire_size[sizeof(SCENE_PROJECTION_RANGE) == 8 ? 1 : -1];
typedef char scene_face_group_wire_size[sizeof(SCENE_FACE_GROUP) == 12 ? 1 : -1];
typedef char scene_projection_range_count_offset[offsetof(SCENE_PROJECTION_RANGE, count_le) == 4 ? 1 : -1];
typedef char scene_face_group_count_offsets[(offsetof(SCENE_FACE_GROUP, triangle_count_le) == 4 && offsetof(SCENE_FACE_GROUP, quad_count_le) == 8) ? 1 : -1];
#if defined(_MSC_VER)
typedef char scene_projection_range_byte_alignment[__alignof(SCENE_PROJECTION_RANGE) == 1 ? 1 : -1];
typedef char scene_face_group_byte_alignment[__alignof(SCENE_FACE_GROUP) == 1 ? 1 : -1];
#else
typedef char scene_projection_range_byte_alignment[__alignof__(SCENE_PROJECTION_RANGE) == 1 ? 1 : -1];
typedef char scene_face_group_byte_alignment[__alignof__(SCENE_FACE_GROUP) == 1 ? 1 : -1];
#endif
const SCENE_PROJECTION_RANGE *scene_projection_range(const SCENE_PROJECTION_RANGES *table, uint32 index);
const SCENE_FACE_GROUP *scene_face_group(const SCENE_FACE_GROUPS *table, uint32 index);

/* These serialized geometry faces are separate from emitted GPU primitives */
#pragma pack(push, 1)

typedef struct SCENE_FACE_HEADER
{
    union
    {
        uint32 flags_le;
        uint16 flags_half_le[2];
        uint8 flags_bytes[4];
    };

    union
    {
        uint32 uv0_le;

        struct
        {
            UV uv0;
            uint16 attribute0_le;
        };
    };

    union
    {
        uint32 uv1_le;

        struct
        {
            UV uv1;
            uint16 attribute1_le;
        };
    };
} SCENE_FACE_HEADER;

typedef struct SCENE_TRIANGLE
{
    SCENE_FACE_HEADER header;

    union
    {
        struct
        {
            UV uv2;
            uint16 indices_le[3];
        };

        struct
        {
            uint32 uv2_index0_le, index12_le;
        };
    };
} SCENE_TRIANGLE;

typedef struct SCENE_QUAD
{
    SCENE_FACE_HEADER header;

    union
    {
        struct
        {
            UV uv2, uv3;
        };

        uint32 uv23_le;
    };

    union
    {
        uint16 indices_le[4];
        uint32 index_pairs_le[2];
    };
} SCENE_QUAD;

#pragma pack(pop)

typedef union SCENE_FACE_TEXTURE_WORD
{
    uint32 packed;

    struct
    {
        UV uv;
        uint16 attribute;
    } vertex;

    /* The third word carries uv2/uv3, or uv2 and the first triangle index */
    UV uv_pair[2];
} SCENE_FACE_TEXTURE_WORD;

typedef struct SCENE_FACE_WORKSPACE
{
    uint32 clut_bits, page_bits, flags;
    SCENE_FACE_TEXTURE_WORD texture[3];

    union
    {
        uint32 pairs[2];
        uint16 indices[4];
    } vertices;
} SCENE_FACE_WORKSPACE;

typedef char scene_face_texture_word_layout[(sizeof(SCENE_FACE_TEXTURE_WORD) == 4 && offsetof(SCENE_FACE_TEXTURE_WORD, vertex.attribute) == 2) ? 1 : -1];
extern SCENE_FACE_WORKSPACE scene_face_workspace;

typedef struct SCENE_FACE_PAYLOAD
{
    uint8 *allocation;
    uint32 bytes, origin;
} SCENE_FACE_PAYLOAD;

typedef char scene_triangle_wire_size[sizeof(SCENE_TRIANGLE) == 20 ? 1 : -1];
typedef char scene_quad_wire_size[sizeof(SCENE_QUAD) == 24 ? 1 : -1];
typedef char scene_face_header_wire_size[sizeof(SCENE_FACE_HEADER) == 12 ? 1 : -1];
typedef char scene_face_header_offsets[(offsetof(SCENE_FACE_HEADER, uv0_le) == 4 && offsetof(SCENE_FACE_HEADER, uv1_le) == 8 && offsetof(SCENE_FACE_HEADER, attribute0_le) == 6 && offsetof(SCENE_FACE_HEADER, attribute1_le) == 10) ? 1 : -1];
typedef char scene_triangle_wire_offsets[(offsetof(SCENE_TRIANGLE, uv2) == 12 && offsetof(SCENE_TRIANGLE, indices_le) == 14 && offsetof(SCENE_TRIANGLE, uv2_index0_le) == 12 && offsetof(SCENE_TRIANGLE, index12_le) == 16) ? 1 : -1];
typedef char scene_quad_wire_offsets[(offsetof(SCENE_QUAD, uv2) == 12 && offsetof(SCENE_QUAD, uv3) == 14 && offsetof(SCENE_QUAD, indices_le) == 16 && offsetof(SCENE_QUAD, index_pairs_le) == 16) ? 1 : -1];
#if defined(_MSC_VER)
typedef char scene_face_byte_alignment[(__alignof(SCENE_FACE_HEADER) == 1 && __alignof(SCENE_TRIANGLE) == 1 && __alignof(SCENE_QUAD) == 1) ? 1 : -1];
#else
typedef char scene_face_byte_alignment[(__alignof__(SCENE_FACE_HEADER) == 1 && __alignof__(SCENE_TRIANGLE) == 1 && __alignof__(SCENE_QUAD) == 1) ? 1 : -1];
#endif
SCENE_FACE_HEADER *scene_face_record(const SCENE_FACE_PAYLOAD *payload, uint32 offset, unsigned quad);

typedef struct SCENE_MODEL_HEADER
{
    uint32 retained_le;
    uint16 base_group_count_le, road_group_count_le;
    uint32 origin_le[3], reserved_le[3];
    uint32 section_offsets_le[8];
} SCENE_MODEL_HEADER;

typedef char scene_model_header_wire_size[sizeof(SCENE_MODEL_HEADER) == 64 ? 1 : -1];
SCENE_PLACEMENT *scene_placement_at(const SCENE_OBJECT_GROUP *group, uint32 index);

/* Variable contact rows begin with flags/count followed by face-index lists */
typedef struct SCENE_CONTACT_TABLE
{
    const uint8 *records;
    uint32 bytes;
} SCENE_CONTACT_TABLE;

typedef struct SCENE_SURFACE_HULL
{
    SCENE_VERTEX_BUFFER vertices;
    SCENE_FACE_PAYLOAD faces;
    uint32 face_offset;
} SCENE_SURFACE_HULL;

typedef struct SCENE_RESOURCE
{
    uint32 resource_id;
    uint32 loaded_id;
    uint32 flags;
    const SCENE_MODEL_HEADER *model;
    SCENE_OBJECT_TABLES objects;
    SCENE_CONTACT_TABLE contacts;
    SCENE_VERTEX_BUFFER vertex_buffer;
    SCENE_PROJECTION_RANGES projection_ranges;
    SCENE_FACE_GROUPS face_groups;
    SCENE_VERTEX_INDICES vertex_indices;
    SCENE_FACE_PAYLOAD high_faces, low_faces;
    /* Borrow the cache range rows until the scene is uninstalled */
    const RESOURCE_STREAM_ROUTE_RANGE *route_ranges;

    /* Packed GTE control words retain every coefficient and padding bit */
    union
    {
        uint32 transform_words[8];
        uint16 transform_coefficients[9];
    };

    sint32 max_depth;
    sint32 min_depth;
    sint32 avg_depth;
    uint32 group_flags;
    uint32 *route_offset;
    uint8 group_count;
    uint8 face_group_count;
    uint32 page_ids[2][2];
    RESOURCE_PAGE *page_refs[2][2];
} SCENE_RESOURCE;

typedef char scene_transform_union_layout[(sizeof(((SCENE_RESOURCE *)0)->transform_words) == 32 && sizeof(((SCENE_RESOURCE *)0)->transform_coefficients) == 18 && offsetof(SCENE_RESOURCE, transform_words) == offsetof(SCENE_RESOURCE, transform_coefficients)) ? 1 : -1];

typedef struct SCENE_SELECTION
{
    uint32 indices[2][12];
    uint32 selected_count[2];
    uint32 visible_count[2];
    uint32 deferred_ids[6];
    uint32 requested_count;
    uint32 deferred_count;
} SCENE_SELECTION;

typedef struct SCENE_STATE
{
    SCENE_RESOURCE resources[24];
    SCENE_SELECTION selection;
    uint32 loaded_resource_count;
    uint32 special_idx;
} SCENE_STATE;

typedef struct RENDER_DEPTH_BUCKETS
{
    uint32 origin, shift, last_bucket;
    uint16 bucket_offsets[4];
    sint8 shift_offsets[3];
    uint16 depth_offsets[3];
} RENDER_DEPTH_BUCKETS;

enum
{
    ROAD_CLUT_COUNT = 12
};

typedef struct PLANAR_SHADOW_CACHE
{
    uint32 refresh_count, refresh_group;
    sint16 rotation[3][3];
    sint32 translation[3], reciprocal;
} PLANAR_SHADOW_CACHE;

/* Encoded GPU links stay 32-bit; packet construction state is native */
typedef struct SCENE_PACKET_EMISSION
{
    uint8 *cursor;
    uint32 chain_head;
} SCENE_PACKET_EMISSION;

extern SCENE_PACKET_EMISSION scene_packet_emission;

typedef struct SCENE_RENDER_STATE
{
    RENDER_DEPTH_BUCKETS depth_buckets;
    PLANAR_SHADOW_CACHE planar_shadow;
    uint32 colors[256];
    /* The shade resource carries32 packed template words after its color table */
    uint32 template_words[32];
    uint16 material_page, remap_clut;
    uint16 road_texture_page;
    uint16 road_clut[ROAD_CLUT_COUNT];
    uint32 material_v;
    SCENE_VERTEX_BUFFER source_vertices, shade_vertices;
} SCENE_RENDER_STATE;

void scene_resource_set_object_marker(SCENE_RESOURCE *resource, uint32 object_kind, uint32 placement_idx, uint32 marker);

extern SCENE_RENDER_STATE scene_render;
extern SCENE_STATE scene_state;
void scene_resources_reset(void);

SCENE_RESOURCE *scene_resource_find_loaded(uint32 scene_id, uint32 group);
SCENE_RESOURCE *scene_resource_find_other_player(uint32 id, uint32 group);

uint32 scene_resource_install(uint8 *payload, uint32 scene_id, uint32 payload_kind, const RESOURCE_STREAM_ROUTE_RANGE *route_ranges, uint32 *route_offset, uint32 group, const RESOURCE_CACHE_SLOT *cache_slot);
uint32 scene_resource_uninstall(uint32 scene_id, uint32 payload_kind, uint32 group);

enum
{
    SCENE_PLAYER_ROAD_CAPACITY = 3
};
struct RIDER_ACTOR;

uint32 scene_resources_select(uint32 player_index);

uint32 scene_resources_use_page(uint32 page_id, const uint32 *resource_indices, sint32 resource_count, uint32 mode);
void scene_resources_init_hook(void);
uint32 scene_resources_prepare_render(void);

uint32 scene_resources_unbind_page(uint32 page_id, uint32 mode, uint32 group);
uint32 scene_resources_unlink_page(sint32 page_id, uint32 group);

uint32 scene_resources_bind_selected_pages(uint32 group);

uint32 scene_resources_bind_materials(uint32 mode, uint32 group);
uint32 scene_resources_link_page(RESOURCE_PAGE *page, uint32 mode, uint32 group);
struct ACTOR_SPATIAL;
uint32 scene_render_surface_hull(const struct ACTOR_SPATIAL *spatial, const sint32 position[3], uint32 player, SCENE_SURFACE_HULL *hull, sint32 origin[3]);
uint32 scene_query_surface_contact(struct ACTOR_SPATIAL *spatial, const uint32 view_distance[2], const sint32 position[3], sint32 output[3], sint16 normal_out[3], uint32 prior);

#endif
