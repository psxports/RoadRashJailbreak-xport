#ifndef ENVIRONMENT_H
#define ENVIRONMENT_H

#include <stddef.h>

#include "xport.h"
#include "common.h"
#include "psx.h"
#include "input.h"
#include "traffic.h"

typedef struct PANORAMA_CONTROL
{
    uint32 allocation_bytes, selected_resource_word, route_id, route_position;
    uint16 selected_cache_idx, active_cache_idx, decoded_pair_idx, decode_mode;
    volatile uint32 decode_state;
    uint16 direction, pending_columns, boundary_mode, resource_count;

    union
    {
        uint32 ring_counts;

        struct
        {
            uint16 ring_row, active_rows;
        };
    };

    uint16 capacity_rows, previous_view_start, ring_bounds[2];
    uint16 view_start, view_end, loaded_start, loaded_end;
    uint16 read_x, read_y, write_x, write_y;
    uint16 column_end_y[4];
} PANORAMA_CONTROL;

#pragma pack(push, 1)

typedef struct PANORAMA_ROUTE_RANGE
{
    uint16 route_le, start_le, length_le;
} PANORAMA_ROUTE_RANGE;

#pragma pack(pop)

typedef char panorama_route_wire_layout[(sizeof(PANORAMA_ROUTE_RANGE) == 6 && offsetof(PANORAMA_ROUTE_RANGE, start_le) == 2 && offsetof(PANORAMA_ROUTE_RANGE, length_le) == 4) ? 1 : -1];
#if defined(_MSC_VER)
typedef char panorama_route_byte_alignment[__alignof(PANORAMA_ROUTE_RANGE) == 1 ? 1 : -1];
#else
typedef char panorama_route_byte_alignment[__alignof__(PANORAMA_ROUTE_RANGE) == 1 ? 1 : -1];
#endif

typedef struct PANORAMA_CHUNK
{
    const uint8 *data;
    uint32 bytes;
} PANORAMA_CHUNK;

typedef struct PANORAMA_CACHE_ENTRY
{
    uint8 *data;
    uint32 data_bytes, resource_id;
    const PANORAMA_ROUTE_RANGE *ranges;
} PANORAMA_CACHE_ENTRY;

typedef struct PANORAMA_TABLES
{
    uint8 first_tile[110], tile_count[110];
    uint16 pixel_offset[110], mask_offset[110];
    PANORAMA_CACHE_ENTRY cache[20];
    PANORAMA_CHUNK chunks[59];
} PANORAMA_TABLES;

/* Both views describe the same MDEC/GPU image bytes on supported little-endian targets */
typedef union PANORAMA_IMAGE_WORKSPACE
{
    uint32 words[2208];
    uint16 pixels[4416];
} PANORAMA_IMAGE_WORKSPACE;

typedef union PANORAMA_UV_DESCRIPTOR
{
    struct
    {
        uint8 u0, v0;
        uint16 clut;
        uint8 u1, v1;
        uint16 tpage;
        uint8 u2, v2, u3, v3;
    };

    uint32 words[3];
} PANORAMA_UV_DESCRIPTOR;

typedef struct PANORAMA_STREAM_STATE
{
    /* Native reservation preserves the original workspace budget */
    HEAP_BLOCK *heap_reservation;
    uint32 origin_x, origin_y;
    PANORAMA_CONTROL control;
    PANORAMA_TABLES tables;
    PANORAMA_IMAGE_WORKSPACE image;
    PANORAMA_UV_DESCRIPTOR uv[192];
} PANORAMA_STREAM_STATE;

extern PANORAMA_STREAM_STATE panorama_stream;

void panorama_decode_complete(void);

void panorama_stream_init(uint32 players);
void panorama_stream_close(void);

uint32 panorama_cache_install(uint8 *buffer, uint32 buffer_bytes, const PANORAMA_ROUTE_RANGE input[4], uint32 resource_id);
uint32 panorama_cache_uninstall(const uint8 *entry);
void panorama_update_view(uint32 player_index);

void panorama_draw(void);

typedef struct SKY_COLOR
{
    uint8 component[4];
} SKY_COLOR;

typedef struct SKY_STATE
{
    uint32 enabled, yaw, pitch;
    uint32 mesh_enabled, mesh_step, mesh_height;
    uint16 mesh_view_column[2];
    PANORAMA_UV_DESCRIPTOR mesh_uv[4];
    SVECTOR mesh_vertices[50];
    uint16 corner[4][2];
    SKY_COLOR corner_color[4], horizon_color[2], vertical_color[2];
} SKY_STATE;

extern SKY_STATE sky_state;

static inline uint32 sky_color_word(const SKY_COLOR *color)
{
    return (uint32)color->component[0] | ((uint32)color->component[1] << 8) | ((uint32)color->component[2] << 16) | ((uint32)color->component[3] << 24);
}

uint32 sky_mesh_disable(void);
void sky_reset(void);
void sky_init(void);

uint32 sky_mesh_load(uint8 *mesh_file, uint32 file_bytes, uint32 player_count);

typedef struct HORIZON_TILE
{
    union
    {
        struct
        {
            uint8 u, v;
            uint16 clut;
        };

        uint32 uv_attr;
    };

    uint32 draw_mode, palette_idx;
    char name[32];
} HORIZON_TILE;

typedef struct HORIZON_DEFINITION
{
    uint32 retained_word;
    sint16 y_offset;
    uint16 retained_half;
    uint32 color;
    HORIZON_TILE tiles[32];
    sint16 tile_map[27][2];
} HORIZON_DEFINITION;

typedef char horizon_definition_wire_layout[sizeof(HORIZON_TILE) == 44 && offsetof(HORIZON_TILE, name) == 12 && offsetof(HORIZON_DEFINITION, tiles) == 12 && offsetof(HORIZON_DEFINITION, tile_map) == 1420 && sizeof(HORIZON_DEFINITION) == 1528 ? 1 : -1];

typedef struct HORIZON_STATE
{
    uint32 enabled, color;
    sint16 y_offset;
    HORIZON_TILE tiles[32];
    sint16 tile_map[27][2];
    uint16 span, center_x[2], phase_x[27];
} HORIZON_STATE;

extern HORIZON_STATE horizon_state;
void horizon_reset(void);
uint32 horizon_load(const HORIZON_DEFINITION *definition);

uint32 horizon_init(uint32 players);

void horizon_draw_tiles(uint32 player_index);

typedef struct SUN_STATE
{
    uint32 color, flare_color, flare_command, shadow_color, flags;
    /* Fourth halfwords retain the original projection/GTE padding */
    uint16 project_pos[4];
    sint16 direction[4];
    uint32 light_rgb[3], diffuse_rgb[3], ambient_scale;
    uint32 texture_color, texture_inverse;
    uint16 texture_idx;
} SUN_STATE;

extern SUN_STATE sun_state;

void sun_project(const uint16 position[4], uint32 *link, uint32 player_index);
void sun_draw_flare_mesh(const uint32 *center_xy, const uint32 *center_rgbc, uint32 *ordering_slot);
void sun_reset(void);

enum
{
    ENVIRONMENT_MATERIAL_COUNT = 16
};

/* ENV.EN wire fields retain the native little-endian traffic record layout */
typedef struct ENVIRONMENT_FILE_DATA
{
    uint8 tuning[204];
    uint8 traffic_choice_count, traffic_choices[16], traffic_variant_counts[6];
    uint8 traffic_variant_models[180], reserved;
    TRAFFIC_MOTION traffic_motion_records[40];
} ENVIRONMENT_FILE_DATA;

typedef char ENVIRONMENT_FILE_SIZE_CHECK[(sizeof(ENVIRONMENT_FILE_DATA) == 12888 && offsetof(ENVIRONMENT_FILE_DATA, traffic_motion_records) == 408) ? 1 : -1];

extern ENVIRONMENT_FILE_DATA environment_file_data;

typedef struct ENVIRONMENT_TUNING
{
    uint32 surface_grip[ENVIRONMENT_MATERIAL_COUNT];
    uint32 surface_drive[ENVIRONMENT_MATERIAL_COUNT];
    uint32 rider_drag, body_drag;
    uint32 collision_pitch_min, collision_pitch_max, collision_speed, boost_ticks;
    PAD_AXIS_CURVE steer_curve, drive_curve;
    uint16 axis_deadzone, axis_step;
    uint32 linked_peer_min_speed, linked_self_min_speed;
    uint32 linked_range, linked_default_range, linked_pull, linked_damping;
} ENVIRONMENT_TUNING;

extern ENVIRONMENT_TUNING environment_tuning;
void environment_tuning_load(void);

uint32 background_init(void);
uint32 background_close(void);
uint32 background_draw(uint32 player_index);

#endif
