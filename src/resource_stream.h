#ifndef RESOURCE_STREAM_H
#define RESOURCE_STREAM_H

#include <stddef.h>

#include "xport.h"
#include "common.h"
#include "resource_io.h"
#include "track_map.h"

typedef struct RESOURCE_GRAPH_ROAD
{
    uint32 id, length;
    /* Previous and next junction identifiers */
    uint32 junctions[2];
} RESOURCE_GRAPH_ROAD;

typedef struct RESOURCE_GRAPH_LINK
{
    uint32 road_id;
    sint32 direction;
} RESOURCE_GRAPH_LINK;

typedef struct RESOURCE_GRAPH_JUNCTION
{
    uint32 id, link_count;
    RESOURCE_GRAPH_LINK links[4];
} RESOURCE_GRAPH_JUNCTION;

typedef char resource_graph_road_wire_size[sizeof(RESOURCE_GRAPH_ROAD) == 16 ? 1 : -1];
typedef char resource_graph_link_wire_size[sizeof(RESOURCE_GRAPH_LINK) == 8 ? 1 : -1];
typedef char resource_graph_junction_wire_size[sizeof(RESOURCE_GRAPH_JUNCTION) == 40 ? 1 : -1];

typedef struct RESOURCE_GRAPH
{
    /* Reservation preserves the original game heap allocation order */
    HEAP_BLOCK *reservation_ref;
    uint32 capacity, file_bytes;
    uint8 *file;
    const RESOURCE_GRAPH_ROAD *roads;
    const RESOURCE_GRAPH_JUNCTION *junctions;
    uint32 road_count, junction_count;
} RESOURCE_GRAPH;

typedef struct RESOURCE_ROUTE_POSITION
{
    uint32 route_id;
    uint32 position;
    uint32 direction;
} RESOURCE_ROUTE_POSITION;

typedef struct RESOURCE_ROUTE_CONTEXT
{
    uint32 player_idx;
    const ROAD_POSITION *position_source;
    RESOURCE_STREAM stream;
    uint32 preloading;
    uint32 entered_interior;
    uint32 entered_boundary;
    uint32 route_changed;
    uint32 direction_changed;
    uint32 next_route_id;
    uint32 source_mode;
    uint32 near_boundary;
    uint32 direction;
    uint32 position;
    uint32 route_id;
    uint32 reserved;
    const RESOURCE_GRAPH_ROAD *road;
    uint32 length;
    uint32 distance;
    uint32 range_end;
    uint32 has_capacity;
    RESOURCE_ROUTE_POSITION previous;
} RESOURCE_ROUTE_CONTEXT;

typedef struct SCENE_ROUTE_ENTRY
{
    uint32 resource_id, stream_offsets[2];
    sint16 route, first, last;
    uint16 resource_ids[6];
    uint8 trailer[2];
} SCENE_ROUTE_ENTRY;

typedef struct SCENE_ROUTE_TABLE
{
    /* Reservation preserves arena usage until the remaining streams migrate */
    HEAP_BLOCK *reservation_ref;
    SCENE_ROUTE_ENTRY *entries;
    uint32 entry_count, route_count;
    const SCENE_ROUTE_ENTRY *directory[61];
    const SCENE_ROUTE_ENTRY *selected[2];
} SCENE_ROUTE_TABLE;

/* Original stream index remains immutable file data */
#pragma pack(push, 1)

typedef struct RESOURCE_STREAM_INDEX_HEADER
{
    uint8 prefix[12];
    uint32 route_count_le;
    uint8 metadata[4];
    uint32 routes_offset_le, secondary_offset_le;
} RESOURCE_STREAM_INDEX_HEADER;

typedef struct RESOURCE_STREAM_INDEX_ROUTE
{
    uint32 route_id_le;
    uint32 ranges_le[2][2];
} RESOURCE_STREAM_INDEX_ROUTE;

#pragma pack(pop)

typedef char resource_stream_index_wire_sizes[(sizeof(RESOURCE_STREAM_INDEX_HEADER) == 28 && sizeof(RESOURCE_STREAM_INDEX_ROUTE) == 20) ? 1 : -1];
typedef char resource_stream_index_wire_offsets[(offsetof(RESOURCE_STREAM_INDEX_HEADER, route_count_le) == 12 && offsetof(RESOURCE_STREAM_INDEX_HEADER, routes_offset_le) == 20 && offsetof(RESOURCE_STREAM_INDEX_HEADER, secondary_offset_le) == 24 && offsetof(RESOURCE_STREAM_INDEX_ROUTE, ranges_le) == 4) ? 1 : -1];
#if defined(_MSC_VER)
typedef char resource_stream_index_byte_alignment[(__alignof(RESOURCE_STREAM_INDEX_HEADER) == 1 && __alignof(RESOURCE_STREAM_INDEX_ROUTE) == 1) ? 1 : -1];
#else
typedef char resource_stream_index_byte_alignment[(__alignof__(RESOURCE_STREAM_INDEX_HEADER) == 1 && __alignof__(RESOURCE_STREAM_INDEX_ROUTE) == 1) ? 1 : -1];
#endif

typedef struct RESOURCE_STREAM_INDEX
{
    /* Reservation preserves arena usage until the remaining streams migrate */
    HEAP_BLOCK *reservation_ref;
    uint8 *data;
    uint32 route_count;
    const RESOURCE_STREAM_INDEX_ROUTE *routes;
} RESOURCE_STREAM_INDEX;

typedef struct RESOURCE_ROUTE_STATE
{
    RESOURCE_GRAPH graph;
    RESOURCE_ROUTE_CONTEXT contexts[2];
    RESOURCE_ROUTE_CONTEXT *active;
    uint32 dispatch_idx;
    SCENE_ROUTE_TABLE scene_table;
    RESOURCE_STREAM_INDEX stream_index;
    uint32 stream_handle;
    uint32 stream_size;
    uint32 stream_pos;
} RESOURCE_ROUTE_STATE;

extern RESOURCE_ROUTE_STATE resource_route_state;
void resource_routes_reset(void);
uint32 resource_graph_load(void);
void resource_graph_release(void);
const RESOURCE_GRAPH_ROAD *resource_graph_find_road(uint32 index);
const RESOURCE_GRAPH_JUNCTION *resource_graph_find_junction(uint32 index);

typedef struct RESOURCE_ROUTE_RANGE
{
    sint16 route;
    sint16 first;
    sint16 last;
} RESOURCE_ROUTE_RANGE;

void resource_route_decode(RESOURCE_ROUTE_RANGE ranges[4], const uint8 encoded[24]);
uint32 resource_route_classify_player(uint32 type, const RESOURCE_ROUTE_RANGE ranges[4], uint32 player_index);
uint32 scene_route_ranges_exclude_player(const RESOURCE_STREAM_ROUTE_RANGE *candidates, uint32 player);

void resource_routes_open(void);

uint32 resource_routes_update(void);

uint32 resource_route_set_header_range(const RESOURCE_ROUTE_RANGE input[4], uint32 group);

void resource_route_bind_position(uint32 index, const ROAD_POSITION *position);

uint32 resource_routes_close(void);

uint32 resource_routes_preload_start(void);

enum
{
    RESOURCE_CACHE_BLOCK_BYTES = 16384,
    RESOURCE_CACHE_SLOT_COUNT = 64
};

enum CACHE_PHASE
{
    CACHE_PHASE_FREE,
    CACHE_PHASE_READY,
    CACHE_PHASE_PENDING,
    CACHE_PHASE_RESERVED
};

enum CACHE_RANGE_RESULT
{
    CACHE_RANGE_BEHIND,
    CACHE_RANGE_CURRENT,
    CACHE_RANGE_AHEAD
};

/* The common DATA header stays live when texture pairs move its bytes */
#pragma pack(push, 2)

typedef struct RESOURCE_CACHE_HEADER
{
    uint32 id_le;
    RESOURCE_ROUTE_RANGE ranges[4];
    uint32 token_le;
} RESOURCE_CACHE_HEADER;

#pragma pack(pop)

typedef char resource_cache_header_wire_size[sizeof(RESOURCE_CACHE_HEADER) == 32 ? 1 : -1];
typedef char resource_cache_header_offsets[(offsetof(RESOURCE_CACHE_HEADER, ranges) == 4 && offsetof(RESOURCE_CACHE_HEADER, token_le) == 28) ? 1 : -1];
#if defined(_MSC_VER)
typedef char resource_cache_header_halfword_alignment[__alignof(RESOURCE_CACHE_HEADER) == 2 ? 1 : -1];
#else
typedef char resource_cache_header_halfword_alignment[__alignof__(RESOURCE_CACHE_HEADER) == 2 ? 1 : -1];
#endif

typedef struct RESOURCE_CACHE_SLOT
{
    uint32 flags;
    uint32 idx;
    uint32 cached_id;
    /* Borrow the cache-owned serialized block */
    uint8 *buffer_base;
    uint8 *data;
    RESOURCE_CACHE_HEADER *header;
    /* Live four-row borrow; cache allocation owns the serialized bytes */
    const RESOURCE_STREAM_ROUTE_RANGE *ranges;
    uint32 route_offset;
    uint32 token;
    ROAD_BLOCK road;
} RESOURCE_CACHE_SLOT;

typedef struct RESOURCE_CACHE_STATS
{
    uint32 phase_count[4];
    uint32 ready_resource_count;
    uint32 ready_raw_count;
    uint32 pending_resource_count;
    uint32 pending_raw_count;
    uint32 range_result_count[3];
} RESOURCE_CACHE_STATS;

typedef struct RESOURCE_CACHE_QUEUE
{
    uint32 read_idx;
    uint32 write_idx;
    uint32 count;
    RESOURCE_CACHE_SLOT *entries[64];
} RESOURCE_CACHE_QUEUE;

typedef struct RESOURCE_CACHE_RANGE
{
    uint32 first;
    uint32 last;
} RESOURCE_CACHE_RANGE;

typedef struct RESOURCE_CACHE_STORAGE
{
    RESOURCE_CACHE_SLOT slots[RESOURCE_CACHE_SLOT_COUNT];
    RESOURCE_CACHE_SLOT *selection[64];
    uint8 *payload;
    /* Account for original heap capacity */
    HEAP_BLOCK *payload_reservation;
    uint32 payload_allocated;
    RESOURCE_CACHE_RANGE ranges[3];
    uint32 entry_count;
    uint32 reserved_count;
    uint32 post_process_requested;
    uint32 release_active;
} RESOURCE_CACHE_STORAGE;

extern RESOURCE_CACHE_STORAGE resource_cache_storage;
extern RESOURCE_CACHE_STATS resource_cache_stats;
extern RESOURCE_CACHE_QUEUE resource_cache_queue;
void resource_cache_reset(void);

uint32 resource_cache_process_queue(void);
uint32 resource_cache_is_idle(uint32 index);
void resource_cache_read_complete(uint32 index, uint32 mode, uint32 token);
uint32 resource_cache_acquire_pair(uint32 **upper_pixels_out, uint32 **lower_pixels_out, uint32 *upper_cache_idx_out, uint32 *lower_cache_idx_out, uint32 kind);
uint32 resource_cache_refresh_pair_ids(uint32 upper_cache_idx, uint32 lower_cache_idx);
uint32 resource_cache_acquire_single(uint32 **pixels_out, uint32 *cache_idx_out, uint32 kind);
uint32 resource_cache_refresh_id(uint32 index);
uint32 resource_cache_select(RESOURCE_CACHE_SLOT **selected_slots, uint32 requested_count, uint32 stream_kind, uint32 duplicate, uint32 options);
uint32 resource_cache_evict_behind(uint32 player_index);
uint32 resource_cache_release_idx_locked(uint32 index);

uint32 resource_cache_release_buffer(const uint32 *buffer);

uint32 resource_cache_count_available(uint32 player_index);

uint32 resource_cache_update_route(uint32 track, RESOURCE_CACHE_SLOT *object, uint32 group);
uint32 resource_cache_borrow_payload(uint8 **payload_out, uint32 *bytes_out);

void resource_cache_start(void);
void resource_cache_shutdown(void);

uint32 resource_cache_release_selected(RESOURCE_CACHE_SLOT *const *selected_slots, uint32 selected_count);

uint32 road_select_cache_block(const ROAD_POSITION *input, uint32 step);

typedef struct RESOURCE_TEXTURE_PLACEMENT
{
    uint8 u_words, v, page_flags;
} RESOURCE_TEXTURE_PLACEMENT;

typedef struct RESOURCE_CLUT_PLACEMENT
{
    sint16 x, y;
    uint8 columns, column_stride;
} RESOURCE_CLUT_PLACEMENT;

const RESOURCE_TEXTURE_PLACEMENT *resource_texture_layout(uint32 players);
const RESOURCE_CLUT_PLACEMENT *resource_clut_layout(uint32 players);

enum RESOURCE_PAGE_GROUP
{
    RESOURCE_PAGE_LOW_IDS,
    RESOURCE_PAGE_HIGH_IDS
};

typedef struct RESOURCE_PAGE
{
    uint32 channel;
    uint32 kind;
    uint32 resource_id;
    /* Cache-owned texture pixel borrows */
    uint32 *buffers[2];
    uint32 token;
    RESOURCE_ROUTE_RANGE ranges[4];
} RESOURCE_PAGE;

typedef struct RESOURCE_PAGE_BINDING
{
    uint32 resource_id;
    uint16 tpage;
    uint8 offset_low;
    uint8 v_offset;
} RESOURCE_PAGE_BINDING;

typedef struct RESOURCE_PAGE_STATE
{
    RESOURCE_PAGE records[48];
    /* Bank0 slot2 also holds the two-player staging ID */
    RESOURCE_PAGE_BINDING low[2][3];
    RESOURCE_PAGE_BINDING high[2][4];
    uint32 mapped_ids[32];
    uint32 page_count[2];
} RESOURCE_PAGE_STATE;

extern RESOURCE_PAGE_STATE resource_page_state;
void resource_pages_reset(void);
void resource_page_clear(RESOURCE_PAGE *cached_page);
void resource_page_bindings_init(uint32 players);
uint32 resource_page_find_binding(uint32 mode, uint32 id, uint32 group);

/* Native material workspace shared by scene faces and page selection */
typedef struct RESOURCE_MATERIAL
{
    uint16 source_page;
    uint8 texture_index;
    uint16 clut, page;
    uint8 v_offset;
} RESOURCE_MATERIAL;

void resource_page_sort_material_ids(uint32 page_ids[3], RESOURCE_PAGE *pages[3]);
uint32 resource_page_bind_high_material(RESOURCE_MATERIAL *material, const uint32 page_ids[3], RESOURCE_PAGE *const pages[3], uint32 player);
uint32 resource_page_bind_low_material(RESOURCE_MATERIAL *material, const uint32 page_ids[3], RESOURCE_PAGE *const pages[3], uint32 player);

uint32 resource_page_find_idx(uint32 resource_id, uint32 player_idx);

uint32 resource_page_install_high(uint32 *pixels, uint32 resource_id, uint32 header_token, const RESOURCE_ROUTE_RANGE route_ranges[4], uint32 group);
uint32 resource_page_install_low(uint32 *pixels, uint32 resource_id, uint32 lower_half, uint32 header_token, const RESOURCE_ROUTE_RANGE route_ranges[4], uint32 group);
uint32 resource_page_bind(uint32 channel, uint32 page_idx, uint32 page_kind, uint32 group);
uint32 resource_pages_evict_behind(uint32 player_index);

sint32 resource_page_evict_binding(uint32 binding_idx, uint32 high_page, uint32 page_idx, uint32 player_idx);
sint32 resource_page_restore_parked(uint32 high_page, uint32 player_idx);
sint32 resource_page_find_unbound_idx(uint32 owner, sint32 group);

sint32 resource_page_choose_binding(uint32 mode, uint32 group);

uint32 resource_page_uninstall_high(uint32 resource_id, uint32 player_idx);

uint32 resource_page_uninstall_packed(uint32 packed, uint32 player_idx);

#endif
