#ifndef TRACK_MAP_H
#define TRACK_MAP_H

#include <stddef.h>

#include "xport.h"
#include "common.h"

struct ROAD_INTERSECTION_REFERENCE;

typedef struct RACE_CHECKPOINT_POSITION
{
    uint32 route;
    uint32 progress;
    sint32 direction;
    uint32 link;
} RACE_CHECKPOINT_POSITION;

typedef struct RACE_CHECKER
{
    uint32 resource_id;
    uint32 row;
    uint32 quad;
} RACE_CHECKER;

typedef struct RACE_INTERSECTION_LINK
{
    uint32 road;
    sint32 direction;
    uint32 length;
    sint16 previous_junction;
    sint16 next_junction;
} RACE_INTERSECTION_LINK;

typedef struct RACE_INTERSECTION
{
    uint32 id;
    uint32 base_distance, junction_distance;
    uint32 link_count, road_count;
    RACE_INTERSECTION_LINK links[4];
    uint32 roads[4], connections[4];
    uint16 member_mask;
    int populated;
} RACE_INTERSECTION;

typedef struct ROAD_INTERSECTION_REFERENCE
{
    /* Borrowed layout record, cleared before its allocation is released */
    RACE_INTERSECTION *record;
} ROAD_INTERSECTION_REFERENCE;

typedef struct RACE_LAYOUT_STATE
{
    uint32 rmagic;
    uint16 course_count, vehicle_density, vehicle_rate;
    uint16 reactive_density, reactive_rate, intersection_count;
    RACE_CHECKPOINT_POSITION start, finish;
    RACE_CHECKER start_checker, finish_checker;
    RACE_CHECKER *selected_checker;
    int checkers_live;
    int has_finish;
    RACE_INTERSECTION *intersections;
} RACE_LAYOUT_STATE;

extern RACE_LAYOUT_STATE race_layout;

void race_layout_release(void);
void race_layout_release_intersections(void);
void race_layout_select_checker(uint32 resource_id);

static inline int road_intersection_present(ROAD_INTERSECTION_REFERENCE intersection)
{
    return intersection.record != NULL;
}

int road_intersection_find_link(ROAD_INTERSECTION_REFERENCE intersection, uint32 road, RACE_INTERSECTION_LINK *link);
uint32 road_intersection_id(ROAD_INTERSECTION_REFERENCE intersection);
uint32 road_intersection_base_distance(ROAD_INTERSECTION_REFERENCE intersection);
uint32 road_intersection_junction_distance(ROAD_INTERSECTION_REFERENCE intersection);
uint32 road_intersection_road_count(ROAD_INTERSECTION_REFERENCE intersection);
uint32 road_intersection_road(ROAD_INTERSECTION_REFERENCE intersection, uint32 index);
uint32 road_intersection_connection(ROAD_INTERSECTION_REFERENCE intersection, uint32 index);
uint16 road_intersection_members(ROAD_INTERSECTION_REFERENCE intersection);
void road_intersection_set_members(ROAD_INTERSECTION_REFERENCE intersection, uint16 members);
uint32 race_layout_prepare(const char *prefix);

struct ROAD_INTERSECTION_REFERENCE road_intersection_find(uint32 id);
uint32 road_intersection_has_road(struct ROAD_INTERSECTION_REFERENCE intersection, uint32 road_id);
struct ROAD_INTERSECTION_REFERENCE road_intersection_find_road(uint32 road_id);
struct ROAD_INTERSECTION_REFERENCE road_intersection_find_connected(struct ROAD_INTERSECTION_REFERENCE origin_intersection, uint32 intersection_id);
struct ROAD_INTERSECTION_REFERENCE road_intersection_find_road_link(uint32 road_id);

struct ROAD_BLOCK;
struct ROAD_GROUP;

enum ROAD_SECTION
{
    ROAD_SECTION_GROUPS,
    ROAD_SECTION_SUBRECORDS,
    ROAD_SECTION_PIECES,
    ROAD_SECTION_INTERVALS,
    ROAD_SECTION_SURFACES,
    ROAD_SECTION_AI,
    ROAD_SECTION_DISTANCES,
    ROAD_SECTION_SEGMENTS,
    ROAD_SECTION_BGDT,
    ROAD_SECTION_BSDT,
    ROAD_SECTION_BZDT,
    ROAD_SECTION_NMBD,
    ROAD_SECTION_COUNT
};

/* Fixed ROAD file header; serialized section seeds are never runtime pointers */
typedef struct ROAD_FILE_HEADER
{
    uint32 road_id, parameter, junction_id, junction_flags;
    sint16 kind, group_count, subrecord_count, piece_count;
    sint16 interval_count, surface_count, distance_count, segment_count;
    uint32 parameters[3];
    uint32 section_seeds[8];
    uint32 metadata[4];
    uint32 extended_section_seeds[4];
} ROAD_FILE_HEADER;

typedef char road_file_header_wire_size[(sizeof(ROAD_FILE_HEADER) == 108 && offsetof(ROAD_FILE_HEADER, kind) == 16 && offsetof(ROAD_FILE_HEADER, distance_count) == 28 && offsetof(ROAD_FILE_HEADER, section_seeds) == 44 && offsetof(ROAD_FILE_HEADER, extended_section_seeds) == 92) ? 1 : -1];

/* Mutable BSDT file record; coordinate words retain their Q16 bit patterns */
typedef struct ROAD_ZONE
{
    uint16 parameter, flags;
    uint32 retained_word;
    VEC3 endpoints[2];
    sint16 normal[3], normal_parameter;
} ROAD_ZONE;

typedef char road_zone_wire_size[(sizeof(ROAD_ZONE) == 40 && offsetof(ROAD_ZONE, endpoints) == 8 && offsetof(ROAD_ZONE, normal) == 32) ? 1 : -1];

/* Fixed GRPT rows; progress values retain their packed Q16 words */
typedef struct ROAD_GROUP
{
    uint16 parameter;
    sint16 flags;
    uint32 parameters[2], road_id;
    sint16 retained[2], first_subrecord, subrecord_count;
    uint32 first_progress, last_progress;
} ROAD_GROUP;

typedef struct ROAD_SUBRECORD
{
    uint32 parameters[2];
    sint16 first_piece, piece_count;
    uint32 first_progress;
    sint16 interval_count, first_interval;
    sint16 first_distance, distance_count;
    uint32 parameter24;
} ROAD_SUBRECORD;

/* The two sides select consecutive BZDT records */
typedef struct ROAD_SIDE_SELECTION
{
    uint8 first_selection, selection_count;
} ROAD_SIDE_SELECTION;

typedef struct ROAD_JUNCTION_SELECTION
{
    uint8 source_kind, retained1, match_kind, junction_index;
    sint16 first_zone;
    uint8 zone_count, retained7, road_ids[2], retained10[10];
} ROAD_JUNCTION_SELECTION;

typedef char road_selection_wire_sizes[(sizeof(ROAD_SIDE_SELECTION) == 2 && sizeof(ROAD_JUNCTION_SELECTION) == 20 && offsetof(ROAD_JUNCTION_SELECTION, first_zone) == 4 && offsetof(ROAD_JUNCTION_SELECTION, road_ids) == 8) ? 1 : -1];

typedef struct ROAD_PIECE
{
    sint16 index;
    sint16 normal[3];
    sint16 side_axis[3], tangent[3];
    VEC3 origin;
    uint32 length;
    sint16 tangent_angle;
    sint8 curve_coefficients[2];
    uint32 progress;
    ROAD_SIDE_SELECTION side_selection[2];
    uint8 barrier_reach[2];
    sint16 support_direction;
} ROAD_PIECE;

typedef struct ROAD_SEGMENT
{
    uint32 parameter, road_id, parameters[3];
} ROAD_SEGMENT;

typedef char road_segment_wire_size[(sizeof(ROAD_SEGMENT) == 20 && offsetof(ROAD_SEGMENT, road_id) == 4) ? 1 : -1];

typedef struct ROAD_JUNCTION_SURFACE
{
    uint32 parameter;
    sint16 surface_indices[2];
    uint16 parameter8;
    sint16 road_ids[2];
    uint16 retained14[3];
} ROAD_JUNCTION_SURFACE;

typedef char road_junction_surface_wire_size[(sizeof(ROAD_JUNCTION_SURFACE) == 20 && offsetof(ROAD_JUNCTION_SURFACE, surface_indices) == 4 && offsetof(ROAD_JUNCTION_SURFACE, road_ids) == 10) ? 1 : -1];

typedef struct ROAD_JUNCTION_BARRIER
{
    sint16 road_ids[2];
    uint32 position[3];
    sint16 normal[3], parameter22;
} ROAD_JUNCTION_BARRIER;

typedef struct ROAD_BARRIER_HEADER
{
    uint16 parameter;
    sint16 count;
} ROAD_BARRIER_HEADER;

typedef char road_barrier_wire_sizes[(sizeof(ROAD_JUNCTION_BARRIER) == 24 && offsetof(ROAD_JUNCTION_BARRIER, position) == 4 && offsetof(ROAD_JUNCTION_BARRIER, normal) == 16 && sizeof(ROAD_BARRIER_HEADER) == 4) ? 1 : -1];

typedef struct ROAD_DISTANCE
{
    sint16 parameter, piece_offset;
} ROAD_DISTANCE;

typedef char road_group_wire_size[(sizeof(ROAD_GROUP) == 32 && offsetof(ROAD_GROUP, flags) == 2 && offsetof(ROAD_GROUP, road_id) == 12 && offsetof(ROAD_GROUP, first_subrecord) == 20 && offsetof(ROAD_GROUP, first_progress) == 24) ? 1 : -1];
typedef char road_subrecord_wire_size[(sizeof(ROAD_SUBRECORD) == 28 && offsetof(ROAD_SUBRECORD, first_piece) == 8 && offsetof(ROAD_SUBRECORD, first_progress) == 12 && offsetof(ROAD_SUBRECORD, first_interval) == 18 && offsetof(ROAD_SUBRECORD, first_distance) == 20) ? 1 : -1];
typedef char road_piece_wire_size[(sizeof(ROAD_PIECE) == 52 && offsetof(ROAD_PIECE, normal) == 2 && offsetof(ROAD_PIECE, side_axis) == 8 && offsetof(ROAD_PIECE, tangent) == 14 && offsetof(ROAD_PIECE, origin) == 20 && offsetof(ROAD_PIECE, length) == 32 && offsetof(ROAD_PIECE, tangent_angle) == 36 && offsetof(ROAD_PIECE, curve_coefficients) == 38 && offsetof(ROAD_PIECE, progress) == 40 && offsetof(ROAD_PIECE, side_selection) == 44 && offsetof(ROAD_PIECE, barrier_reach) == 48 && offsetof(ROAD_PIECE, support_direction) == 50) ? 1 : -1];
typedef char road_distance_wire_size[sizeof(ROAD_DISTANCE) == 4 ? 1 : -1];

struct ROAD_INTERVAL_DATA;
struct ROAD_SURFACE_DATA;
union ROAD_SELECTION_RECORD;

typedef struct ROAD_BLOCK
{
    /* The cache allocation owns these live DATA bytes */
    const ROAD_FILE_HEADER *file;
    uint32 bytes;
    const ROAD_GROUP *groups;
    const ROAD_SUBRECORD *subrecords;
    const ROAD_PIECE *pieces;
    const struct ROAD_INTERVAL_DATA *intervals;
    const struct ROAD_SURFACE_DATA *surfaces;
    const ROAD_JUNCTION_SURFACE *ai;
    const ROAD_DISTANCE *distances;
    const ROAD_SEGMENT *segments;
    const ROAD_JUNCTION_SELECTION *bgdt;
    ROAD_ZONE *zones;
    const union ROAD_SELECTION_RECORD *selections;
    const ROAD_BARRIER_HEADER *barriers;
    uint32 section_bytes[ROAD_SECTION_COUNT];
} ROAD_BLOCK;

const ROAD_GROUP *road_block_group(const ROAD_BLOCK *block, uint32 index);
const ROAD_SUBRECORD *road_block_subrecord(const ROAD_BLOCK *block, uint32 index);
const ROAD_PIECE *road_block_piece(const ROAD_BLOCK *block, uint32 index);
uint32 road_block_piece_index(const ROAD_BLOCK *block, const ROAD_PIECE *piece);
const ROAD_DISTANCE *road_block_distance(const ROAD_BLOCK *block, uint32 index);
const ROAD_SEGMENT *road_block_segment(const ROAD_BLOCK *block, uint32 index);
ROAD_ZONE *road_block_zone(const ROAD_BLOCK *block, uint32 index);
const union ROAD_SELECTION_RECORD *road_block_selection(const ROAD_BLOCK *block, uint32 index);

const struct ROAD_INTERVAL_DATA *road_block_interval(const ROAD_BLOCK *block, uint32 index);
const struct ROAD_SURFACE_DATA *road_block_surface(const ROAD_BLOCK *block, uint32 index);

struct RESOURCE_CACHE_SLOT;

uint32 road_bind_sections(struct RESOURCE_CACHE_SLOT *resource, uint32 bytes, uint32 id);
const struct ROAD_GROUP *road_block_find_group(const struct ROAD_BLOCK *buffer, uint32 id);

void road_block_relocate(const ROAD_BLOCK *new_block, const ROAD_BLOCK *old_block);

struct ROAD_SUBRECORD;
struct ROAD_PIECE;
struct ROAD_SIDE_SELECTION;
struct TRACK_MAP_INTERSECTION;
struct TRACK_MAP_CONNECTION;

typedef struct ROAD_SURFACE_BAND
{
    uint16 kind, material;
    uint32 inner_width;
} ROAD_SURFACE_BAND;

typedef struct ROAD_SURFACE_SIDE
{
    uint32 width, retained_word;
    /* The material occupies the low half; retain the other half on partial stores */
    uint32 material_word;
} ROAD_SURFACE_SIDE;

/* XSDH profiles retain unobserved file parameters alongside live band fields */
typedef struct ROAD_SURFACE_PROFILE
{
    uint16 retained0, inner_count, material, outer_count;
    uint32 main_width;
    uint16 retained12[3], main_material;
    uint32 retained20, inner_width;
    uint32 retained28[11];
    uint32 outer_width, retained76;
    uint16 retained80, outer_material;
    uint32 retained84[11];
} ROAD_SURFACE_PROFILE;

typedef struct ROAD_SURFACE_DATA
{
    uint32 header, parameter;
    ROAD_SURFACE_PROFILE profiles[2];
} ROAD_SURFACE_DATA;

typedef struct ROAD_INTERVAL_DATA
{
    uint32 header;
    sint16 surface_index;
    uint16 control;
    uint32 first_progress, last_progress;
} ROAD_INTERVAL_DATA;

typedef char road_surface_data_wire_size[sizeof(ROAD_SURFACE_DATA) == 264 ? 1 : -1];
typedef char road_surface_profile_wire_size[sizeof(ROAD_SURFACE_PROFILE) == 128 ? 1 : -1];
typedef char road_surface_profile_counts[(offsetof(ROAD_SURFACE_PROFILE, inner_count) == 2 && offsetof(ROAD_SURFACE_PROFILE, material) == 4 && offsetof(ROAD_SURFACE_PROFILE, outer_count) == 6) ? 1 : -1];
typedef char road_surface_profile_widths[(offsetof(ROAD_SURFACE_PROFILE, main_width) == 8 && offsetof(ROAD_SURFACE_PROFILE, inner_width) == 24 && offsetof(ROAD_SURFACE_PROFILE, outer_width) == 72) ? 1 : -1];
typedef char road_surface_profile_materials[(offsetof(ROAD_SURFACE_PROFILE, main_material) == 18 && offsetof(ROAD_SURFACE_PROFILE, outer_material) == 82 && offsetof(ROAD_SURFACE_DATA, profiles) == 8) ? 1 : -1];
#if defined(_MSC_VER)
typedef char road_surface_wire_alignment[(__alignof(ROAD_SURFACE_PROFILE) == 4 && __alignof(ROAD_SURFACE_DATA) == 4) ? 1 : -1];
#else
typedef char road_surface_wire_alignment[(__alignof__(ROAD_SURFACE_PROFILE) == 4 && __alignof__(ROAD_SURFACE_DATA) == 4) ? 1 : -1];
#endif
typedef char road_interval_data_wire_size[sizeof(ROAD_INTERVAL_DATA) == 16 ? 1 : -1];

typedef struct ROAD_SURFACE_CONTACT
{
    struct
    {
        const ROAD_SURFACE_DATA *first_surface_ref;
        const ROAD_INTERVAL_DATA *first_interval_ref;
        const ROAD_SURFACE_DATA *next_surface_ref;
        const ROAD_INTERVAL_DATA *next_interval_ref;
        uint32 flags;
        ROAD_SURFACE_BAND band;
        ROAD_SURFACE_SIDE sides[2];
        uint32 surface_parameter;
    } state;
} ROAD_SURFACE_CONTACT;

typedef struct ROAD_POSITION
{
    /* The route key retains its packed identifier and kind */
    uint32 route_key;
    sint32 direction;
    uint32 progress;
} ROAD_POSITION;

typedef struct ROAD_ROUTE
{
    struct
    {
        /* ROAD cache and MAP file borrows retain their separate owners */
        const struct ROAD_BLOCK *block_ref;
        const struct ROAD_GROUP *route_ref;
        const struct ROAD_SUBRECORD *segment_ref;
        const struct ROAD_PIECE *piece_ref;
        sint32 lateral, progress;
        const struct TRACK_MAP_INTERSECTION *intersection_ref;
        const struct TRACK_MAP_CONNECTION *connection_ref;
    } state;
} ROAD_ROUTE;

typedef union ROAD_SELECTION_RECORD
{
    uint32 word;

    struct
    {
        sint16 first_segment;
        uint8 source_kind, segment_count;
    } fields;
} ROAD_SELECTION_RECORD;

typedef char road_selection_record_wire_size[sizeof(ROAD_SELECTION_RECORD) == 4 ? 1 : -1];

typedef struct ROAD_SELECTION
{
    struct
    {
        /* Copied pointers retain aliases to the source owner's embedded record */
        const struct ROAD_SIDE_SELECTION *side_ref;
        const ROAD_SELECTION_RECORD *record_ref;
        ROAD_SELECTION_RECORD record;
    } state;
} ROAD_SELECTION;

typedef union ACTOR_MOTION_RESPONSE
{
    uint32 words[2];

    struct
    {
        /* Actor modes reuse these signed response words */
        sint32 parameter, accumulator;
    } state;
} ACTOR_MOTION_RESPONSE;

const struct ROAD_SURFACE_DATA *road_find_endpoint_surface(const struct ROAD_BLOCK *block, uint32 id, uint32 *direction_out);
uint32 road_update_surface_contact(const ROAD_ROUTE *route_geometry, const ROAD_POSITION *road_position, ROAD_SURFACE_CONTACT *contact);
uint32 road_surface_blend_contact(const struct ROAD_SURFACE_DATA *start_surface, const struct ROAD_INTERVAL_DATA *interval, uint32 start_orientation, uint32 end_orientation, const struct ROAD_SURFACE_DATA *end_surface, uint32 lateral_pos, uint32 weight, ROAD_SURFACE_CONTACT *output, uint32 reference_pos);

enum
{
    TRACK_MAP_CACHE_COUNT = 6
};

/* Serialized BTT record borrowed from the live MAP buffer */
typedef struct TRACK_MAP_BLOCK_DATA
{
    uint32 id;
    sint16 kind;
    uint8 opaque[6];
    /* Serialized runtime-link seed is zero in admitted MAP assets */
    uint32 runtime_link_seed;
    uint32 route_key, first_progress, last_progress, boundary_kind;
} TRACK_MAP_BLOCK_DATA;

typedef char track_map_block_wire_size[sizeof(TRACK_MAP_BLOCK_DATA) == 32 ? 1 : -1];

/* Live file metadata and the physical cache owner have separate lifetimes */
typedef struct TRACK_MAP_BLOCK
{
    const TRACK_MAP_BLOCK_DATA *data;
    struct RESOURCE_CACHE_SLOT *slot;
} TRACK_MAP_BLOCK;

/* The BST query can also expose the original pre-table byte view */
typedef struct TRACK_MAP_ENDPOINTS
{
    sint16 id, forward, backward;
    uint16 opaque;
} TRACK_MAP_ENDPOINTS;

typedef struct TRACK_MAP_INTERSECTION
{
    sint16 id;
    sint16 route_id;
    uint8 opaque[2];
    sint16 pdt_first, pdt_count;
    uint16 tail;
} TRACK_MAP_INTERSECTION;

typedef struct TRACK_MAP_PROJECTION
{
    uint16 opaque_head;
    sint16 route_index, segment_index, selection_flag, direction;
    uint16 opaque_tail;
} TRACK_MAP_PROJECTION;

/* Serialized BIT records borrowed from the live MAP allocation */
typedef struct TRACK_MAP_JUNCTION_LINK
{
    sint16 next_block, direction, road_id;
    sint16 plane[3];
    VEC3 position;
} TRACK_MAP_JUNCTION_LINK;

typedef struct TRACK_MAP_JUNCTION
{
    sint16 id, link_count;
    uint16 opaque;
    sint16 default_block;
    TRACK_MAP_JUNCTION_LINK links[4];
} TRACK_MAP_JUNCTION;

/* Serialized PDT connection, not a retained native route owner */
typedef struct TRACK_MAP_CONNECTION
{
    uint16 opaque_head;
    sint16 projection_index;
    uint16 opaque_middle;
    sint16 direction;
    sint16 road_ids[2];
} TRACK_MAP_CONNECTION;

typedef struct TRACK_MAP_CACHE_ENTRY
{
    uint32 id, active_player;
    struct RESOURCE_CACHE_SLOT *slots[2];
} TRACK_MAP_CACHE_ENTRY;

typedef struct TRACK_MAP_HEADER
{
    uint32 file_header_offset;
    const TRACK_MAP_BLOCK_DATA *btt;
    const TRACK_MAP_ENDPOINTS *bst;
    const TRACK_MAP_JUNCTION *bit;
    const TRACK_MAP_INTERSECTION *ipt;
    const TRACK_MAP_CONNECTION *pdt;
    const TRACK_MAP_PROJECTION *gpdt;
    uint16 btt_count, bst_count, bit_count;
    uint16 ipt_count, pdt_count, gpdt_count;
} TRACK_MAP_HEADER;

typedef struct TRACK_MAP_STATE
{
    TRACK_MAP_HEADER header;
    TRACK_MAP_BLOCK *blocks;
    uint8 *file;
    uint32 file_bytes;
    HEAP_BLOCK *reservation_addr;
    uint32 startup_word;
    ROAD_POSITION default_position;
    ROAD_ROUTE default_route;
    TRACK_MAP_CACHE_ENTRY cache[TRACK_MAP_CACHE_COUNT];
    uint32 cache_count, cache_last;
} TRACK_MAP_STATE;

extern TRACK_MAP_STATE track_map;

uint32 track_map_init(void);

uint8 *track_map_record_bytes(const void *table, uint32 index, uint32 stride, uint32 read_bytes);

uint32 track_map_close(void);

uint32 track_map_uninstall_block(uint32 resource_id, uint32 player_idx);

uint32 track_map_cache_list(uint32 *output, sint32 limit);
uint32 track_map_install_block(struct RESOURCE_CACHE_SLOT *resource, uint32 id, uint32 group);

uint32 track_map_collect_pdt(const TRACK_MAP_INTERSECTION *metadata, uint32 id, const TRACK_MAP_CONNECTION **output, uint32 limit);
const TRACK_MAP_PROJECTION *track_map_find_gpdt(const TRACK_MAP_CONNECTION *link);
const TRACK_MAP_ENDPOINTS *track_map_find_bst(uint32 index);
const TRACK_MAP_JUNCTION *track_map_find_bit(uint32 index);
const TRACK_MAP_INTERSECTION *track_map_find_ipt(uint32 id);
TRACK_MAP_BLOCK *track_map_find_btt(uint32 id);
uint32 track_map_set_default_position(uint32 route, uint32 progress, sint32 direction);
uint32 track_map_load_resource(const char *prefix);
ROAD_ROUTE *track_map_copy_default_route(ROAD_ROUTE *output);
uint32 track_map_block_contains_position(const TRACK_MAP_BLOCK *map_block, const ROAD_POSITION *position);

uint32 track_map_collect_exit_roads(sint32 owner, sint32 id, uint32 *output, sint32 limit);

const TRACK_MAP_JUNCTION_LINK *track_map_find_junction_link(const TRACK_MAP_JUNCTION *record, uint32 id);

#endif
