#ifndef SCENE_RENDER_H
#define SCENE_RENDER_H

#include "xport.h"
#include "psx.h"

union SCENE_VERTEX;
struct SCENE_RESOURCE;
struct RENDER_DEPTH_BUCKETS;

typedef struct PROJECTED_VERTEX
{
    uint32 coord[3];
} PROJECTED_VERTEX;

typedef struct PROJECTED_WORKSPACE
{
    PROJECTED_VERTEX *records;
    uint32 *screens;
    uint8 *clips;
    uint32 capacity, projected_count;
    sint32 peak_count;
} PROJECTED_WORKSPACE;

extern PROJECTED_WORKSPACE projected_workspace;
void projected_workspace_init(uint32 count);
void projected_workspace_release(void);

uint32 geometry_transform_vertices(const MATRIX *matrix, uint32 count, const SVECTOR *vertices, PROJECTED_VERTEX *records, uint32 *screens, uint8 *clips);
void projected_workspace_require_span(uint32 start, uint32 count);
uint32 scene_resource_project(struct SCENE_RESOURCE *object, const uint32 matrix_words[8]);

void scene_resources_prepare_selected(uint32 player_index);

uint16 scene_render_depth_offset(uint32 index);
uint32 scene_face_texture_window(uint32 flags);

typedef struct SCENE_ROAD_STYLE
{
    uint32 segments, side_marks, side_color;
    sint32 step;
    uint16 uv[6][4];
    uint8 clut_index[6];
} SCENE_ROAD_STYLE;

void scene_road_style(uint32 flags, uint32 band, SCENE_ROAD_STYLE *style);
void scene_road_material(uint16 *page, uint16 cluts[17]);
void scene_checker_material(UV uv[4], uint16 *page, uint16 *clut);
uint32 scene_road_depth_band(uint32 absolute_depth);
uint32 scene_shaded_texture_window(uint32 flags);
sint32 scene_depth_bucket(const struct RENDER_DEPTH_BUCKETS *buckets, sint32 depth);
sint32 scene_render_depth_bucket(sint32 depth);
uint32 scene_render_draw_selected(uint32 player_index);

#endif
