#include "hd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "track_map.h"
#include "scene_render.h"
#include "scene_resources.h"
#include "session.h"
#include "common.h"
#include "camera.h"
#include "race.h"
#include "resource_stream.h"
#include "effects.h"
#include "render.h"
#include "environment.h"
#include "psx_gpu.h"
#include "model.h"

PROJECTED_WORKSPACE projected_workspace;

void projected_workspace_init(uint32 count)
{
    PROJECTED_VERTEX *records;
    uint32 *screens;
    uint8 *clips;

    FUNCTION_MARKER(0x8005D568, "RASHCDI.BIN");
    records = calloc(count, sizeof(*records));
    screens = calloc(count, sizeof(*screens));
    clips = calloc(count, sizeof(*clips));
    if (!records || !screens || !clips)
    {
        free(records);
        free(screens);
        free(clips);
        XASSERT(0);
    }
    projected_workspace_release();
    projected_workspace.records = records;
    projected_workspace.screens = screens;
    projected_workspace.clips = clips;
    projected_workspace.capacity = count;
}

void projected_workspace_release(void)
{
    free(projected_workspace.records);
    free(projected_workspace.screens);
    free(projected_workspace.clips);
    projected_workspace.records = NULL;
    projected_workspace.screens = NULL;
    projected_workspace.clips = NULL;
    projected_workspace.capacity = 0;
    projected_workspace.projected_count = 0;
}

void projected_workspace_require_span(uint32 start, uint32 count)
{
    XASSERT(!(!projected_workspace.records || start > projected_workspace.capacity || count > projected_workspace.capacity - start));
}

static uint32 classify_segment(SCENE_RESOURCE *resource, const SCENE_VERTEX_INDEX *vertex_indices, sint32 vertex_count, sint32 *avg_depth_out, sint32 *min_depth_out, sint32 *max_depth_out)
{
    uint32 common_flags = 7;
    uint32 combined_flags = 0;
    PROJECTED_VERTEX *projected_vertices = projected_workspace.records;
    uint32 depth_sum = 0;
    sint32 index;

    if (vertex_count > 0)
        projected_workspace_require_span(0, vertex_count);
    for (index = 0; index < 8; ++index)
    {
        xport_gte_write_control(index, resource->transform_words[index]);
    }
    *min_depth_out = 0xffffff;
    *max_depth_out = -641;
    for (index = 0; index < vertex_count; ++index)
    {
        sint16 vertex_index = vertex_indices[index].index_le;
        sint32 view_coords[3];
        uint32 far_flags;
        uint32 near_flags;
        uint32 scaled_z;
        uint32 absolute_z;
        uint32 sign;
        sint32 negative_absolute_z;
        sint32 wide_x;
        sint32 narrow_x;
        unsigned axis;

        const SCENE_VERTEX *vertex = scene_vertex_span(&resource->vertex_buffer, vertex_index, 1);
        xport_gte_write_data(0, vertex->words_le[0]);
        xport_gte_write_data(1, vertex->words_le[1]);
        xport_gte_execute(0x480012);
        for (axis = 0; axis != 3; ++axis)
        {
            view_coords[axis] = xport_gte_read_data(25 + axis);
            projected_vertices[((uint32)index)].coord[axis] = view_coords[axis];
        }
        if (view_coords[2] < *min_depth_out)
            *min_depth_out = view_coords[2];
        if (view_coords[2] > *max_depth_out)
            *max_depth_out = view_coords[2];
        if (index < 4)
            depth_sum += view_coords[2];
        scaled_z = (uint32)view_coords[2] << 4;
        sign = 0 - (scaled_z >> 31);
        absolute_z = scaled_z + sign ^ sign;
        negative_absolute_z = 0 - absolute_z;
        wide_x = view_coords[0] * 21u;
        narrow_x = (uint32)view_coords[0] << 4;
        far_flags = (sint32)scaled_z < -640 ? 4 : 0;
        if ((sint32)absolute_z < wide_x)
            far_flags |= 2;
        if (wide_x < negative_absolute_z)
            far_flags |= 1;
        common_flags &= far_flags;
        near_flags = (sint32)scaled_z < -640 ? 4 : 0;
        if ((sint32)absolute_z < narrow_x)
            near_flags |= 2;
        if (narrow_x < negative_absolute_z)
            near_flags |= 1;
        combined_flags |= near_flags;
    }
    *avg_depth_out = fixed_asr(depth_sum, 2);
    if (common_flags)
        return 0;
    return combined_flags ? 1 : 2;
}

static uint32 set_group_flags(SCENE_RESOURCE *resource, uint32 group_idx, uint32 flags)
{
    uint32 group_flags;

    FUNCTION_MARKER(0x80036614, "SLUS_010.53");
    group_flags = resource->group_flags | flags << (group_idx << 2 & 31);
    resource->group_flags = group_flags;
    return group_flags;
}

static uint32 scene_resources_classify_selected(sint32 selected_count, const uint32 *resource_indices, uint32 player_index)
{
    sint32 depth_threshold = cur_session->player_count == 2 ? 4800 : 9600;
    uint32 priority_count = 0;
    sint32 selection_idx;

    FUNCTION_MARKER(0x80035680, "SLUS_010.53");
    for (selection_idx = 0; selection_idx < selected_count; ++selection_idx)
    {
        uint32 resource_idx = resource_indices[(uint32)selection_idx];
        SCENE_RESOURCE *resource;
        const SCENE_MODEL_HEADER *model;
        SCENE_VERTEX_INDICES vertex_indices;
        uint32 group_count;
        uint32 priority = 0;
        uint32 group_idx;

        if (resource_idx == UINT32_MAX)
            continue;
        resource = scene_state.resources + resource_idx;
        model = resource->model;
        vertex_indices = resource->vertex_indices;
        group_count = model->road_group_count_le;
        resource->group_flags = 0;
        for (group_idx = 0; group_idx < group_count; ++group_idx)
        {
            sint32 group_index_begin = (sint16)scene_vertex_index_span(&vertex_indices, group_idx + 1, 1)->index_le;
            sint32 group_index_end = (sint16)scene_vertex_index_span(&vertex_indices, group_idx + 2, 1)->index_le;
            sint32 avg_depth;
            sint32 min_depth;
            sint32 max_depth;
            uint32 classification;
            uint32 flags;

            classification = classify_segment(resource, scene_vertex_index_span(&vertex_indices, group_index_begin, group_index_end > group_index_begin ? (uint32)(group_index_end - group_index_begin) : 0), group_index_end - group_index_begin, &avg_depth, &min_depth, &max_depth);
            if (group_idx == 1)
                resource->avg_depth = avg_depth;
            if (!classification)
            {
                set_group_flags(resource, group_idx, 0);
                continue;
            }
            else if (resource->low_faces.allocation != NULL && min_depth < depth_threshold && priority_count < 4)
            {
                priority = 1;
                flags = classification == 1 || avg_depth < 2048 ? 7 : 3;
            }
            else
            {
                flags = classification == 1 || avg_depth < 2048 ? 5 : 1;
            }
            set_group_flags(resource, group_idx, flags);
            if (avg_depth < depth_threshold)
                set_group_flags(resource, group_idx, 12);
        }
        if (priority)
            ++priority_count;
    }
    return selected_count > 0 ? 0 : 2;
}

static uint32 geometry_project_vertices(const uint32 matrix_words[8], uint32 count, const SCENE_VERTEX *vertices, PROJECTED_VERTEX *records, uint32 *screens, uint8 *clips)
{
    FUNCTION_MARKER(0x8001034C, "SLUS_010.53");
    uint32 control_word_even = matrix_words[0];
    uint32 control_word_odd;
    uint32 index;
    uint8 *clips_end;
    if (!count)
        return 0;
    for (index = 0; index < 8; index += 2)
    {
        control_word_odd = matrix_words[index + 1];
        xport_gte_write_control(index, control_word_even);
        xport_gte_write_control(index + 1, control_word_odd);
        if (index != 6)
            control_word_even = matrix_words[index + 2];
    }
    uint32 packed_xy = vertices->words_le[0];
    uint32 vertex_z = vertices->z_le;
    clips_end = clips + count;
    do
    {
        uint32 depth;
        uint32 screen;
        uint32 classification;
        uint32 screen_x_bits;
        xport_gte_write_data(0, packed_xy);
        xport_gte_write_data(1, vertex_z);
        ++vertices;
        ++screens;
        xport_gte_execute(0x180001);
        if (clips + 1 != clips_end)
        {
            packed_xy = vertices->words_le[0];
            vertex_z = vertices->z_le;
        }
        ++records;
        depth = xport_gte_read_data(27);
        screen = xport_gte_read_data(14);
        records[-1].coord[2] = depth;
        screens[-1] = screen;
        classification = ((sint32)depth < 1024 ? 32 : 0) | ((sint32)depth < 40 ? 16 : 0);
        screen_x_bits = (sint16)screen;
        classification |= (sint32)screen >> 16 > 240 ? 8 : 0;
        classification |= (screen_x_bits > 384) + (screen_x_bits >> 31);
        ++clips;
        clips[-1] = (uint8)classification;
    } while (clips != clips_end);
    return 0;
}

static uint32 geometry_project_depths(const uint32 matrix_words[8], uint32 count, const SCENE_VERTEX *vertices, PROJECTED_VERTEX *records, uint32 *screens)
{
    uint32 index;

    FUNCTION_MARKER(0x800104C8, "SLUS_010.53");
    if (!count)
        return 0;
    for (index = 0; index != 8; ++index)
    {
        xport_gte_write_control(index, matrix_words[index]);
    }
    for (index = 0; index != count; ++index)
    {
        const SCENE_VERTEX *vertex = vertices + index;

        xport_gte_write_data(0, vertex->words_le[0]);
        xport_gte_write_data(1, vertex->words_le[1]);
        xport_gte_execute(0x180001);
        screens[index] = xport_gte_read_data(14);
        records[index].coord[2] = xport_gte_read_data(27);
    }
    return 0;
}

static uint32 project_range(SCENE_RESOURCE *object, uint32 entry_index, const uint32 matrix_words[8])
{
    const SCENE_PROJECTION_RANGE *entry = scene_projection_range(&object->projection_ranges, entry_index);
    uint32 count = entry->count_le;
    uint32 index = entry->start_le >> 3;
    const SCENE_VERTEX *vertices = scene_vertex_span(&object->vertex_buffer, index, count);
    uint32 projected_count;

    FUNCTION_MARKER(0x80068D50, "RASHCDG.BIN");
    projected_workspace_require_span(index, count);
    geometry_project_vertices(matrix_words, count, vertices, projected_workspace.records + index, projected_workspace.screens + index, projected_workspace.clips + index);
    projected_count = projected_workspace.projected_count + count;
    projected_workspace.projected_count = projected_count;
    return projected_count;
}

static uint32 project_depth_range(SCENE_RESOURCE *object, uint32 entry_index, const uint32 matrix_words[8])
{
    const SCENE_PROJECTION_RANGE *entry = scene_projection_range(&object->projection_ranges, entry_index);
    uint32 count = entry->count_le;
    uint32 index = entry->start_le >> 3;
    const SCENE_VERTEX *vertices = scene_vertex_span(&object->vertex_buffer, index, count);
    uint32 projected_count;

    FUNCTION_MARKER(0x80068E2C, "RASHCDG.BIN");
    projected_workspace_require_span(index, count);
    geometry_project_depths(matrix_words, count, vertices, projected_workspace.records + index, projected_workspace.screens + index);
    projected_count = projected_workspace.projected_count + count;
    projected_workspace.projected_count = projected_count;
    return projected_count;
}

uint32 scene_resource_project(SCENE_RESOURCE *object, const uint32 matrix_words[8])
{
    uint32 entry_index = 1;
    uint32 shift = 0;
    uint32 flags = object->group_flags;
    uint32 entry_count = object->group_count;
    sint32 maximum;
    sint32 total;

    FUNCTION_MARKER(0x80068EB8, "RASHCDG.BIN");
    projected_workspace.projected_count = 0;
    project_range(object, 0, matrix_words);
    if ((flags & 0x22222222) != 0 && entry_count > 1)
    {
        while (entry_index < entry_count)
        {
            uint32 mode = flags >> (shift & 31) & 0xFu;
            if ((mode & 2) != 0)
            {
                if ((mode & 4) != 0)
                    project_range(object, entry_index, matrix_words);
                else
                    project_depth_range(object, entry_index, matrix_words);
            }
            ++entry_index;
            shift += 4;
        }
    }
    maximum = projected_workspace.peak_count;
    total = projected_workspace.projected_count;
    if (maximum < total)
        projected_workspace.peak_count = total;
    return maximum < total;
}

uint32 geometry_transform_vertices(const MATRIX *matrix, uint32 count, const SVECTOR *vertices, PROJECTED_VERTEX *records, uint32 *screens, uint8 *clips)
{
    uint32 index;
    uint32 matrix_words[8];
    uint32 x_clip_flags = 0;

    FUNCTION_MARKER(0x800220A4, "SLUS_010.53");
    memcpy(matrix_words, matrix, sizeof(matrix_words));
    for (index = 0; index != 3; ++index)
    {
        xport_gte_write_control(5 + index, matrix_words[5 + index]);
    }
    for (index = 0; index != 5; ++index)
    {
        xport_gte_write_control(index, matrix_words[index]);
    }
    /* The zero-count flush requires incoming MIPS v1 and t2 carriers */
    XASSERT(count != 0);
    for (index = 0; index < count; ++index)
    {
        uint32 vertex_words[2];
        uint32 previous_screen = xport_gte_read_data(14);
        uint32 screen;
        uint32 depth;
        uint32 x_bits;
        uint32 y_bits;
        uint32 classification;

        memcpy(vertex_words, vertices + index, sizeof(vertex_words));
        xport_gte_write_data(0, vertex_words[0]);
        xport_gte_write_data(1, vertex_words[1]);
        xport_gte_execute(0x180001);
        records[index].coord[0] = xport_gte_read_data(25);
        records[index].coord[1] = xport_gte_read_data(26);
        depth = xport_gte_read_data(27);
        records[index].coord[2] = depth;
        screen = xport_gte_read_data(14);
        screens[index] = screen;
        /* The terminal flush retains the preceding screen X in t2 */
        x_bits = ((sint16)(index + 1 == count ? previous_screen : screen));
        y_bits = ((sint16)(screen >> 16));
        x_clip_flags = ((384 - x_bits) >> 31) << 1 | x_bits >> 31;
        classification = ((depth - 1024) >> 31) << 5 | ((depth - 40) >> 31) << 4 | ((240 - y_bits) >> 31) << 3 | (y_bits >> 31) << 2 | x_clip_flags;
        clips[index] = (uint8)classification;
    }
    return x_clip_flags;
}

static sint32 rotate_scene_offset(const uint16 matrix[9], const sint32 input[3], sint32 output[3]);
void scene_resources_prepare_selected(uint32 player_index);
static uint32 scene_resource_classify_vertices(SCENE_RESOURCE *resource, const SCENE_VERTEX_INDEX *vertex_indices, sint32 vertex_count);
static void scene_resources_cull_selected(uint32 *visible_count, sint32 selected_count, uint32 *resource_indices, uint32 player_index);
static uint32 scene_resources_sort_selected(sint32 count, uint32 *indices, uint32 player_index);

static sint32 rotate_scene_offset(const uint16 matrix[9], const sint32 input[3], sint32 output[3])
{
    unsigned row;
    sint32 rotated_coord = 0;

    for (row = 0; row != 3; ++row)
    {
        /* Each term retains the low-word product before its Q12 shift */
        rotated_coord = fixed_mul_low_asr((sint16)matrix[3 * row], input[0], 12) + fixed_mul_low_asr((sint16)matrix[3 * row + 1], input[1], 12) + fixed_mul_low_asr((sint16)matrix[3 * row + 2], input[2], 12);
        output[row] = rotated_coord;
    }
    return rotated_coord;
}

void scene_resources_prepare_selected(uint32 player_index)
{
    sint32 count;
    uint32 *records;

    FUNCTION_MARKER(0x800358C0, "SLUS_010.53");
    scene_resources_select(player_index);
    count = scene_state.selection.selected_count[player_index];
    hd_scene_capture(player_index, scene_state.selection.indices[player_index], count > 0 ? (uint32)count : 0);
    if (count <= 0)
        return;
    records = scene_state.selection.indices[player_index];
    scene_resources_cull_selected(&scene_state.selection.visible_count[player_index], count, records, player_index);
    scene_resources_sort_selected(count, records, player_index);
    scene_resources_classify_selected(count, records, player_index);
}

static uint32 scene_resource_classify_vertices(SCENE_RESOURCE *resource, const SCENE_VERTEX_INDEX *vertex_indices, sint32 vertex_count)
{
    uint32 common_flags = 0xff;
    uint32 combined_flags = 0;
    sint32 index;

    FUNCTION_MARKER(0x80035040, "SLUS_010.53");
    for (index = 0; index < 8; ++index)
    {
        xport_gte_write_control(index, resource->transform_words[index]);
    }
    resource->max_depth = (uint32)-641;
    resource->min_depth = 0xffff;
    for (index = 0; index < vertex_count; ++index)
    {
        sint16 vertex_index = vertex_indices[index].index_le;
        sint32 view_coords[3];
        uint32 far_flags;
        uint32 near_flags;
        uint32 scaled_z;
        uint32 absolute_z;
        uint32 sign;
        sint32 negative_absolute_z;
        sint32 wide_x;
        sint32 narrow_x;
        unsigned axis;

        const SCENE_VERTEX *vertex = scene_vertex_span(&resource->vertex_buffer, vertex_index, 1);
        xport_gte_write_data(0, vertex->words_le[0]);
        xport_gte_write_data(1, ((sint16)vertex->z_le));
        xport_gte_execute(0x480012);
        for (axis = 0; axis != 3; ++axis)
        {
            view_coords[axis] = xport_gte_read_data(25 + axis);
        }
        if (view_coords[2] < ((sint32)((uint32)resource->min_depth)))
            resource->min_depth = view_coords[2];
        if (view_coords[2] > ((sint32)((uint32)resource->max_depth)))
            resource->max_depth = view_coords[2];
        scaled_z = (uint32)view_coords[2] << 4;
        sign = 0 - (scaled_z >> 31);
        absolute_z = scaled_z + sign ^ sign;
        negative_absolute_z = 0 - absolute_z;
        wide_x = view_coords[0] * 21u;
        narrow_x = (uint32)view_coords[0] << 4;
        far_flags = (sint32)scaled_z < -640 ? 4 : 0;
        if ((sint32)absolute_z < wide_x)
            far_flags |= 2;
        if (wide_x < negative_absolute_z)
            far_flags |= 1;
        common_flags &= far_flags;
        near_flags = (sint32)scaled_z < -640 ? 4 : 0;
        if ((sint32)absolute_z < narrow_x)
            near_flags |= 2;
        if (narrow_x < negative_absolute_z)
            near_flags |= 1;
        combined_flags |= near_flags;
    }
    if (common_flags)
        return 0;
    return combined_flags ? 1 : 2;
}

static void scene_resources_cull_selected(uint32 *visible_count, sint32 selected_count, uint32 *resource_indices, uint32 player_index)
{
    XASSERT(player_index < CAMERA_COUNT);

    RACE_VIEW *view = race_views[player_index];
    uint32 camera_scene_id = cameras[player_index].descriptor.state.scene_id;
    sint32 camera_scene_slot = -1;
    sint32 selection_idx;

    FUNCTION_MARKER(0x800353C4, "SLUS_010.53");
    scene_state.special_idx = UINT32_MAX;
    for (selection_idx = 0; selection_idx < selected_count; ++selection_idx)
    {
        uint32 *selection_entry = resource_indices + (uint32)selection_idx;
        uint32 resource_idx = *selection_entry;
        SCENE_RESOURCE *resource;
        const SCENE_MODEL_HEADER *model;
        SCENE_VERTEX_INDICES vertex_indices;
        sint32 scene_offset[3];
        sint32 view_offset[3];
        uint32 visible;
        unsigned index;

        if (resource_idx == UINT32_MAX)
            continue;
        resource = scene_state.resources + resource_idx;
        for (index = 0; index != 8; ++index)
        {
            resource->transform_words[index] = view->rotation.words[index];
        }
        model = resource->model;
        for (index = 0; index != 3; ++index)
        {
            scene_offset[index] = model->origin_le[index] - view->scaled_position[index];
        }
        rotate_scene_offset(resource->transform_coefficients, scene_offset, view_offset);
        for (index = 0; index != 3; ++index)
        {
            resource->transform_words[5 + index] = view_offset[index];
        }
        vertex_indices = resource->vertex_indices;
        {
            sint32 index_begin = (sint16)scene_vertex_index_span(&vertex_indices, 0, 1)->index_le;
            sint32 index_end = (sint16)scene_vertex_index_span(&vertex_indices, 1, 1)->index_le;

            visible = scene_resource_classify_vertices(resource, scene_vertex_index_span(&vertex_indices, index_begin, index_end > index_begin ? (uint32)(index_end - index_begin) : 0), index_end - index_begin) & 0xff;
        }
        if (resource->loaded_id == camera_scene_id)
        {
            if (((sint32)((uint32)resource->max_depth)) < 0)
                resource->max_depth = 1280;
            scene_state.special_idx = resource_idx;
            camera_scene_slot = selection_idx;
        }
        else if (!visible)
        {
            *selection_entry = UINT32_MAX;
            *visible_count -= 1;
        }
    }
    if (scene_state.special_idx != UINT32_MAX && camera_scene_slot != -1)
    {
        uint32 *camera_scene_entry = resource_indices + (uint32)camera_scene_slot;

        *camera_scene_entry = *resource_indices;
        *resource_indices = scene_state.special_idx;
        return;
    }
    return;
}

static uint32 scene_resources_sort_selected(sint32 count, uint32 *indices, uint32 player_index)
{
    CAMERA *camera;
    uint32 special;
    sint32 last_index;
    uint32 swaps;

    FUNCTION_MARKER(0x80036438, "SLUS_010.53");
    XASSERT(player_index < CAMERA_COUNT);

    camera = &cameras[player_index];
    const ROAD_PIECE *piece = camera->spatial.route.state.piece_ref;
    XASSERT(piece != NULL);
    XASSERT(piece);

    vector3_dot(piece->tangent, camera->spatial.world_basis.values + 6);
    special = scene_state.special_idx;
    if (special != UINT32_MAX)
    {
        *indices = special;
        ++indices;
        last_index = count - 2;
    }
    else
    {
        last_index = count - 1;
    }
    do
    {
        sint32 index;

        swaps = 0;
        for (index = 0; index < last_index; ++index)
        {
            uint32 *current_address = indices + (uint32)index;
            uint32 current_index = *current_address;
            sint32 next_index = index + 1;
            uint32 *next_address;
            uint32 next;
            SCENE_RESOURCE *current_record;
            SCENE_RESOURCE *next_record;
            uint32 should_swap;

            if (current_index == UINT32_MAX)
                continue;
            while (next_index < last_index && *(indices + (uint32)next_index) == UINT32_MAX)
            {
                ++next_index;
            }
            next_address = indices + (uint32)next_index;
            next = *next_address;
            if (next == UINT32_MAX)
                continue;
            current_record = scene_state.resources + current_index;
            next_record = scene_state.resources + next;
            should_swap = next_record->max_depth < current_record->max_depth;
            {
                sint32 difference = current_record->max_depth - (uint32)next_record->max_depth;
                sint32 sign = difference >> 31;

                if (((sint32)(difference + (uint32)sign ^ sign)) < 640)
                    should_swap = ((sint32)((uint32)next_record->avg_depth)) < ((sint32)((uint32)current_record->avg_depth));
            }
            if (should_swap)
            {
                *current_address = next;
                *next_address = current_index;
                ++swaps;
            }
        }
    } while (swaps);
    return last_index > 0 ? 0 : 0x800E0000;
}

enum
{
    ROAD_DEPTH_BAND_STEP = 512,
    ROAD_DEPTH_BAND_COUNT = 16
};

enum
{
    ROAD_TEXTURED_VERTEX_COUNT = 24
};

enum
{
    ROAD_FLAT_VERTEX_COUNT = 16
};

typedef struct RENDER_VERTEX
{
    sint32 x;
    sint32 y;
    sint32 z;
    uint32 reserved;
    uint32 uv;
    sint32 shade;
    uint32 screen;
    uint32 color_clip;
} RENDER_VERTEX;

typedef struct ROAD_FLAT_VERTEX
{
    sint32 x, y, z;
    uint32 screen;
    uint8 clip;
} ROAD_FLAT_VERTEX;

static const uint16 road_triangle_selectors[] = {0x314, 0x542, 0x035, 0x534};

static const uint16 road_quad_selectors[] = {0x0548, 0x5164, 0x4627, 0x8473};

static const uint32 road_detail_texture_windows[32] = {
    0xE200039C, 0xE200139C, 0xE200239C, 0xE200339C, 0xE200439C, 0xE200539C, 0xE200639C, 0xE200739C, 0xE202039C, 0xE202139C, 0xE202239C, 0xE202339C, 0xE202439C, 0xE202539C, 0xE202639C, 0xE208039C, 0xE208139C, 0xE208239C, 0xE208339C, 0xE208439C, 0xE208539C, 0xE208639C, 0xE208739C, 0xE20A039C, 0xE20A139C, 0xE20A239C, 0xE20A339C, 0xE20A439C, 0xE20A539C, 0xE20A639C, 0xE2000000, 0x00000000,
};

uint32 scene_face_texture_window(uint32 flags)
{
    return road_detail_texture_windows[(flags & 255u) >> 3];
}

static const uint32 road_texture_patterns[16] = {
    0x00000008,
    0x00000002,
    0x00000086,
    0x00000000,
    0x000000C2,
    0x00000000,
    0x00000406,
    0x00000108,
    0x00021886,
    0x00042108,
    0x00431886,
    0x00000000,
    0x004310C6,
    0x00842108,
    0x086310C6,
    0x00000406,
};

static const uint32 road_subdivision_patterns[16] = {
    0x10000000,
    0x20000000,
    0x20000000,
    0x20000000,
    0x30000020,
    0x30000000,
    0x30000080,
    0x20000000,
    0x40000280,
    0x40000000,
    0x50000280,
    0x50000000,
    0x50002800,
    0x50000000,
    0x60002800,
    0x20000000,
};

static const uint32 road_subdivision_side_color = 0x004789A2;

static const sint32 road_subdivision_steps[7] = {
    0,
    4096,
    2048,
    1365,
    1024,
    819,
    682,
};

static const uint8 road_depth_bands[ROAD_DEPTH_BAND_COUNT] = {
    1,
    1,
    1,
    1,
    1,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
};

static const uint16 road_subdivision_uv[3][2][4] = {
    {
     {0x441F, 0x4400, 0x7B1F, 0x7B00},
     {0x1010, 0x3F10, 0x10EF, 0x3FEF},
     },
    {
     {0x401F, 0x4000, 0x7B1F, 0x7B00},
     {0x1000, 0x3F00, 0x10EF, 0x3FEF},
     },
    {
     {0x441F, 0x4400, 0x7F1F, 0x7F00},
     {0x1010, 0x3F10, 0x10FF, 0x3FFF},
     },
};

static const uint32 road_texture_windows[16] = {
    0xE2000318,
    0xE2002318,
    0xE2004318,
    0xE2006318,
    0xE2040318,
    0xE2042318,
    0xE2044318,
    0xE2046318,
    0xE2080318,
    0xE2082318,
    0xE2084318,
    0xE2086318,
    0xE20C0318,
    0xE20C2318,
    0xE20C4318,
    0xE2000000,
};

static void configure_depth(void);
uint16 scene_render_depth_offset(uint32 index);
static uint32 draw_object_queues(const uint32 *indices, sint32 count, uint32 player_index);
static uint32 project_translation(sint32 x, sint32 y, sint32 z);
static uint8 classify_projected(sint32 z, uint32 screen, sint32 far_depth);
static void render_flat_quad(ROAD_FLAT_VERTEX vertices[ROAD_FLAT_VERTEX_COUNT], sint32 depth, uint32 color);
static uint16 road_subdivision_uv_word(uint32 texture_code, uint32 depth_band, uint32 corner);
static uint16 road_clut_word(uint32 index);
static void render_wrapped_subdivision(RENDER_VERTEX vertices[ROAD_TEXTURED_VERTEX_COUNT], uint32 *slot, uint32 flags, int quad);
static void build_midpoint(RENDER_VERTEX vertices[ROAD_TEXTURED_VERTEX_COUNT], uint32 output_index, uint32 edge_start_idx, uint32 edge_end_idx, uint32 rounding_bias, int adjust);
sint32 scene_render_depth_bucket(sint32 depth);
static uint32 prepare_gte_draw(void);
static uint32 draw_resource(SCENE_RESOURCE *object);
uint32 scene_render_draw_selected(uint32 player_index);
static void render_subdivide_triangle(RENDER_VERTEX vertices[ROAD_TEXTURED_VERTEX_COUNT], uint32 base_index, uint32 packed_indices, uint32 depth_shift);
static void render_subdivide_quad(RENDER_VERTEX vertices[ROAD_TEXTURED_VERTEX_COUNT], uint32 base_index, uint32 packed_indices, uint32 depth_shift);
static void render_subdivide_road_quad(RENDER_VERTEX vertices[ROAD_TEXTURED_VERTEX_COUNT], uint32 base_index, uint32 packed_indices, uint32 depth_shift);
static void render_subdivide_flat_quad(ROAD_FLAT_VERTEX vertices[ROAD_FLAT_VERTEX_COUNT], uint32 base_index, uint32 packed_indices, uint32 packet_color);
static void emit_textured_faces(SCENE_RESOURCE *object, uint32 group_index, int reject_common_clip);
static void draw_culled_textured_faces(SCENE_RESOURCE *object, uint32 group_index);
static void draw_textured_faces(SCENE_RESOURCE *object, uint32 group_index);
static uint32 road_gte_project(sint32 x, sint32 y, sint32 z);
static void road_gte_transform(const SCENE_VERTEX *source, RENDER_VERTEX *vertex);
static void render_road_flat_projection(ROAD_FLAT_VERTEX vertices[ROAD_FLAT_VERTEX_COUNT]);
static sint32 road_gte_bucket(sint32 depth);
static void road_gte_prepare(RENDER_VERTEX vertices[ROAD_TEXTURED_VERTEX_COUNT], uint32 record_index, uint32 vertex_index, uint32 uv);
static void draw_culled_shaded_faces(SCENE_RESOURCE *object, uint32 group_index);
static void draw_shaded_faces(SCENE_RESOURCE *object, uint32 group_index);
static void emit_road_quads(SCENE_RESOURCE *object, uint32 group_index, int reject_common_clip);
static void draw_culled_road_quads(SCENE_RESOURCE *object, uint32 group_index);
static void draw_road_quads(SCENE_RESOURCE *object, uint32 group_index);
static uint32 draw_groups(SCENE_RESOURCE *object);
static void draw_checker(SCENE_RESOURCE *object, RACE_CHECKER *checker);

static void configure_depth(void)
{
    scene_render.depth_buckets = (RENDER_DEPTH_BUCKETS){
        .origin = packet_queue.depth_bias,
        .shift = packet_queue.depth_shift,
        .last_bucket = packet_queue.ot_words - 2,
        .depth_offsets = {0, 2048, 4096},
        .bucket_offsets = {0, 0, 512, 768},
        .shift_offsets = {-3, -2, 0},
    };
}

uint16 scene_render_depth_offset(uint32 index)
{
    /* The first offset used the upper half of the original origin word */
    return index ? scene_render.depth_buckets.depth_offsets[index - 1] : (uint16)(scene_render.depth_buckets.origin >> 16);
}

static uint32 draw_object_queues(const uint32 *indices, sint32 count, uint32 player_index)
{
    sint32 index;

    configure_depth();
    for (index = 0; index < count; ++index)
    {
        scene_queue_draw_models(scene_state.resources[indices[index]].loaded_id, player_index);
    }
    for (index = 0; index < count; ++index)
    {
        scene_queue_draw_effects(scene_state.resources[indices[index]].loaded_id, player_index);
    }
    return 0;
}

static uint32 project_translation(sint32 x, sint32 y, sint32 z)
{
    MATRIX matrix;
    SVECTOR vertex;
    sint32 screen;
    sint32 flags;

    memset(&matrix, 0, sizeof(matrix));
    memset(&vertex, 0, sizeof(vertex));
    matrix.t[0] = x;
    matrix.t[1] = y;
    matrix.t[2] = z;
    PushMatrix();
    SetRotMatrix(&matrix);
    SetTransMatrix(&matrix);
    gte_project(&vertex, &screen, &flags);
    PopMatrix();
    return screen;
}

static uint8 classify_projected(sint32 z, uint32 screen, sint32 far_depth)
{
    uint32 clip;
    sint32 screen_y = ((sint32)screen) >> 16;
    uint32 sign = (screen & 0x8000) >> 15;

    if (z > far_depth)
        clip = 1 << 5;
    else if (z > 51199)
        clip = 1 << 6;
    else
        clip = 1 << 7;
    if (z < 10240)
        clip |= 0x10;
    if (screen_y < 0)
        clip |= 8;
    if (screen_y >= 241)
        clip |= 4;
    if ((uint16)screen < 385)
        clip |= sign;
    else
        clip |= sign + 1;
    return (uint8)clip;
}

static void render_flat_quad(ROAD_FLAT_VERTEX vertices[ROAD_FLAT_VERTEX_COUNT], sint32 depth, uint32 color)
{
    if (depth < 1600)
    {
        render_subdivide_flat_quad(vertices, 4, 0x01030200, color);
    }
    else
    {
        uint8 *cursor = scene_packet_emission.cursor;
        uint8 *packet;

        if ((sint64)(cursor - cur_render_context->packet_storage) + 24 >= packet_queue.limit_offset)
            cursor = packet_queue_reserve(cursor, 24);
        packet = cursor;
        XASSERT(cur_render_context->packet_bytes >= sizeof(POLY_F4) && (uintptr)packet >= (uintptr)cur_render_context->packet_storage && (uintptr)packet - (uintptr)cur_render_context->packet_storage <= cur_render_context->packet_bytes - sizeof(POLY_F4));

        POLY_F4 *poly = (POLY_F4 *)packet;
        poly->tag = scene_packet_emission.chain_head | 0x05000000;
        poly->rgbc.rgbc = color | 0x28000000;
        poly->p[0].xy = vertices[0].screen;
        poly->p[1].xy = vertices[1].screen;
        poly->p[2].xy = vertices[2].screen;
        poly->p[3].xy = vertices[3].screen;
        scene_packet_emission.chain_head = gpu_packet_link((uintptr)packet);
        scene_packet_emission.cursor = packet + 24;
    }
}

static uint16 road_subdivision_uv_word(uint32 texture_code, uint32 depth_band, uint32 corner)
{
    /* Texture code three shares the low halfwords of the first two pattern rows */
    if (texture_code == 3)
        return (uint16)road_subdivision_patterns[4 * depth_band + corner];
    return road_subdivision_uv[texture_code][depth_band][corner];
}

static uint16 road_clut_word(uint32 index)
{
    if (index < ROAD_CLUT_COUNT)
        return scene_render.road_clut[index];
    /* Slots 12 through 15 were zero padding before the sky view column */
    return index == 16 ? sky_state.mesh_view_column[0] : 0;
}

void scene_road_style(uint32 flags, uint32 band, SCENE_ROAD_STYLE *style)
{
    uint32 attributes = flags >> 16;
    uint32 pattern = attributes & 15u;
    uint32 textures = road_texture_patterns[pattern];
    XASSERT(style && band < 2);
    *style = (SCENE_ROAD_STYLE){0};
    style->side_marks = road_subdivision_patterns[pattern];
    style->segments = style->side_marks >> 28;
    style->side_color = road_subdivision_side_color;
    XASSERT(style->segments > 0 && style->segments <= 6);
    style->step = road_subdivision_steps[style->segments];
    for (uint32 segment = 0; segment < style->segments; ++segment)
    {
        uint32 texture = textures >> (5 * segment);
        style->clut_index[segment] = (uint8)((texture >> 2 & 3u) + 1 + (attributes >> 2 & 12u));
        for (uint32 corner = 0; corner < 4; ++corner)
        {
            style->uv[segment][corner] = road_subdivision_uv_word(texture & 3u, band, corner);
        }
    }
}

void scene_road_material(uint16 *page, uint16 cluts[17])
{
    XASSERT(page && cluts);
    *page = scene_render.road_texture_page;
    for (uint32 index = 0; index < 17; ++index)
    {
        cluts[index] = road_clut_word(index);
    }
}

void scene_checker_material(UV uv[4], uint16 *page, uint16 *clut)
{
    const RESOURCE_TEXTURE_PLACEMENT *texture = resource_texture_layout(cur_session->player_count) + 21;
    uint32 y = texture->v + ((texture->page_flags & 16u) << 4);
    XASSERT(uv && page && clut);
    *clut = (uint16)(y << 6 | (texture->page_flags & 15u) << 2 | 1u);
    *page = (uint16)((y & 256u) >> 4 | (texture->page_flags & 15u));
    uv[0] = (UV){.u = 32, .v = (uint8)(y + 2)};
    uv[1] = (UV){.u = 63, .v = (uint8)(y + 2)};
    uv[2] = (UV){.u = 63, .v = (uint8)(y + 34)};
    uv[3] = (UV){.u = 32, .v = (uint8)(y + 34)};
}

uint32 scene_road_depth_band(uint32 absolute_depth)
{
    XASSERT(absolute_depth < ROAD_DEPTH_BAND_COUNT * ROAD_DEPTH_BAND_STEP);
    return road_depth_bands[absolute_depth / ROAD_DEPTH_BAND_STEP];
}

uint32 scene_shaded_texture_window(uint32 flags)
{
    return road_texture_windows[(flags & 255u) >> 4];
}

static void render_wrapped_subdivision(RENDER_VERTEX vertices[ROAD_TEXTURED_VERTEX_COUNT], uint32 *slot, uint32 flags, int quad)
{
    uint8 *cursor = scene_packet_emission.cursor;
    uint8 *packet = cursor;
    DR_MODE *mode;
    uint32 *ordering_tag = slot;

    XASSERT(cur_render_context->packet_bytes >= sizeof(DR_MODE) && (uintptr)packet >= (uintptr)cur_render_context->packet_storage && (uintptr)packet - (uintptr)cur_render_context->packet_storage <= cur_render_context->packet_bytes - sizeof(DR_MODE));

    mode = (DR_MODE *)packet;
    mode->tag = *ordering_tag & 0xFFFFFF | 0x02000000u;
    mode->code[0] = road_texture_windows[15];
    mode->code[1] = 0;
    scene_packet_emission.chain_head = gpu_packet_link((uintptr)packet);
    if ((sint64)(packet - cur_render_context->packet_storage) + 12 >= packet_queue.limit_offset)
        cursor = packet_queue_reserve(packet, 12);
    XASSERT(cur_render_context->packet_storage && 12 <= cur_render_context->packet_bytes && (uintptr)cursor >= (uintptr)cur_render_context->packet_storage && (uintptr)cursor - (uintptr)cur_render_context->packet_storage <= cur_render_context->packet_bytes - (12));

    cursor += 12;
    scene_packet_emission.cursor = cursor;
    if (quad)
        render_subdivide_quad(vertices, 4, 0x03020100, 5 - (flags >> 16 & 0x0F));
    else
        render_subdivide_triangle(vertices, 3, 0x00020100, 5 - (flags >> 16 & 0x0F));
    packet = scene_packet_emission.cursor;
    XASSERT(cur_render_context->packet_bytes >= sizeof(DR_MODE) && (uintptr)packet >= (uintptr)cur_render_context->packet_storage && (uintptr)packet - (uintptr)cur_render_context->packet_storage <= cur_render_context->packet_bytes - sizeof(DR_MODE));

    mode = (DR_MODE *)packet;
    mode->tag = scene_packet_emission.chain_head & 0xFFFFFF | 0x02000000;
    mode->code[0] = road_texture_windows[(flags & 0xFF) >> 4];
    mode->code[1] = 0;
    scene_packet_emission.chain_head = gpu_packet_link((uintptr)packet);
    if ((sint64)(packet - cur_render_context->packet_storage) + 12 >= packet_queue.limit_offset)
        cursor = packet_queue_reserve(packet, 12);
    else
        cursor = packet;
    XASSERT(cur_render_context->packet_storage && 12 <= cur_render_context->packet_bytes && (uintptr)cursor >= (uintptr)cur_render_context->packet_storage && (uintptr)cursor - (uintptr)cur_render_context->packet_storage <= cur_render_context->packet_bytes - (12));

    cursor += 12;
    scene_packet_emission.cursor = cursor;
    *ordering_tag = scene_packet_emission.chain_head;
}

static void build_midpoint(RENDER_VERTEX vertices[ROAD_TEXTURED_VERTEX_COUNT], uint32 output_index, uint32 edge_start_idx, uint32 edge_end_idx, uint32 rounding_bias, int adjust)
{
    RENDER_VERTEX *edge_start = &vertices[edge_start_idx];
    RENDER_VERTEX *edge_end = &vertices[edge_end_idx];
    RENDER_VERTEX *midpoint_vertex = &vertices[output_index];
    uint32 depth;
    sint32 z;
    uint32 screen;
    uint32 clip;
    sint32 screen_y;

    midpoint_vertex->uv = (((edge_start->uv & 0xFFFFFEFF) + (edge_end->uv & 0xFFFFFEFF)) >> 1) + (edge_start->uv & edge_end->uv & 0x100);
    depth = fixed_asr(edge_start->shade + (uint32)edge_end->shade, 1);
    midpoint_vertex->shade = depth;
    midpoint_vertex->color_clip = midpoint_vertex->color_clip & 0xFF000000 | scene_render.colors[depth & 0xFF] & 0xFFFFFF;
    midpoint_vertex->x = fixed_asr(edge_start->x + (uint32)edge_end->x, 1);
    midpoint_vertex->y = fixed_asr(edge_start->y + (uint32)edge_end->y, 1);
    z = fixed_asr(edge_start->z + (uint32)edge_end->z, 1);
    midpoint_vertex->z = z;
    if (adjust)
    {
        uint32 scale = fixed_asr(z + rounding_bias, 8);
        uint32 delta_x = (sint16)edge_start->screen - (sint16)edge_end->screen;
        uint32 delta_y = (sint16)(edge_start->screen >> 16) - (sint16)(edge_end->screen >> 16);
        uint32 sign_x = 0 - (delta_x >> 31);
        uint32 sign_y = 0 - (delta_y >> 31);
        uint32 abs_x = delta_x + sign_x ^ sign_x;
        uint32 abs_y = delta_y + sign_y ^ sign_y;
        uint32 y_mask = fixed_asr(abs_y - 2 * abs_x, 31);
        uint32 x_mask = fixed_asr(abs_x - 2 * abs_y, 31);
        midpoint_vertex->y += (2 * scale & sign_x) - scale & y_mask;
        midpoint_vertex->x += scale + ((0 - 2 * scale) & sign_y) & x_mask;
    }
    xport_gte_write_control(5, fixed_asr(midpoint_vertex->x, 5));
    xport_gte_write_control(6, fixed_asr(midpoint_vertex->y, 5));
    xport_gte_write_control(7, fixed_asr(midpoint_vertex->z, 5));
    xport_gte_execute(0x198001);
    screen = xport_gte_read_data(14);
    midpoint_vertex->screen = screen;
    z = midpoint_vertex->z;
    if (z > 102399)
        clip = 1 << 5;
    else if (z > 51199)
        clip = 1 << 6;
    else
        clip = 1 << 7;
    if (z < 10240)
        clip |= 0x10;
    screen_y = ((sint32)screen) >> 16;
    if (screen_y < 0)
        clip |= 8;
    if (screen_y >= 241)
        clip |= 4;
    if ((uint16)screen < 385)
        clip |= screen >> 15 & 1;
    else
        clip |= (screen >> 15 & 1) + 1;
    midpoint_vertex->color_clip = midpoint_vertex->color_clip & 0xFFFFFF | (uint32)((uint8)clip) << 24;
}

sint32 scene_depth_bucket(const RENDER_DEPTH_BUCKETS *buckets, sint32 depth)
{
    sint32 bucket;
    sint32 origin = buckets->origin;

    if (origin < 4096)
    {
        sint32 exponent = buckets->shift + buckets->shift_offsets[(uint32)((depth >> 12 > 0) + (depth >> 11 > 0))];
        sint32 upper = 3 - (uint32)exponent;
        uint32 table_index = (exponent >= 0 ? (uint32)exponent : 0) + (upper < 0 ? (uint32)upper : 0);
        uint32 base = (table_index ? buckets->depth_offsets[table_index - 1] : (uint16)(buckets->origin >> 16)) + (uint32)origin;

        bucket = buckets->bucket_offsets[table_index] + (uint32)(((sint32)(depth - base)) >> (exponent & 31));
    }
    else
    {
        bucket = (sint32)((uint32)depth - (uint32)origin) >> (buckets->shift & 31);
    }
    {
        sint32 upper = buckets->last_bucket - bucket;
        return (bucket >= 0 ? (uint32)bucket : 0) + (upper < 0 ? (uint32)upper : 0);
    }
}

sint32 scene_render_depth_bucket(sint32 depth)
{
    return scene_depth_bucket(&scene_render.depth_buckets, depth);
}

static uint32 prepare_gte_draw(void)
{
    PsxGteSnapshot state;
    uint32 index;

    FUNCTION_MARKER(0x8001064C, "SLUS_010.53");
    psx_gte_snapshot(&state);
    for (index = 0; index != 4; ++index)
    {
        uint32 component = 2 * index;
        uint32 packed_rotation = (uint16)state.rotation.m[component / 3][component % 3];
        ++component;
        packed_rotation |= (uint32)(uint16)state.rotation.m[component / 3][component % 3] << 16;
        xport_gte_write_control(8 + index, packed_rotation);
    }
    xport_gte_write_control(12, state.rotation.m[2][2]);
    for (index = 0; index != 3; ++index)
    {
        xport_gte_write_control(13 + index, state.translation[index]);
    }
    for (index = 0; index != 5; ++index)
    {
        xport_gte_write_control(index, 0);
    }
    for (index = 0; index != 3; ++index)
    {
        xport_gte_write_data(9 + index, 0);
    }
    return 0;
}

static uint32 draw_resource(SCENE_RESOURCE *object)
{
    uint32 matrix_words[8];

    FUNCTION_MARKER(0x80069200, "RASHCDG.BIN");
    memcpy(matrix_words, object->transform_words, sizeof(matrix_words));
    scene_resource_project(object, matrix_words);
    draw_groups(object);
    return 1;
}

uint32 scene_render_draw_selected(uint32 player_index)
{
    uint32 far_indices[12];
    uint32 near_indices[12];
    uint32 far_count = 0;
    uint32 near_count = 0;
    sint32 far_minimum = 0x4000;
    sint32 near_minimum = 0x4000;
    sint32 far_maximum = 0;
    sint32 near_maximum = 0;
    uint32 object_count = scene_state.selection.selected_count[player_index];
    uint32 synchronized = 0;
    uint32 index;

    FUNCTION_MARKER(0x80035958, "SLUS_010.53");
    if (!object_count)
        return object_count;
    scene_resources_bind_selected_pages(player_index);
    hd_scene_materials_capture(player_index);
    /* Reload the prepared count as in the MIPS load at 800359C4 */
    object_count = scene_state.selection.selected_count[player_index];
    for (index = object_count; index != 0; --index)
    {
        sint32 object_index = scene_state.selection.indices[player_index][index - 1];
        SCENE_RESOURCE *object;
        sint32 depth;
        sint32 distance;

        if (object_index == -1)
            continue;
        object = scene_state.resources + (uint32)object_index;
        depth = object->max_depth;
        if (depth <= 0)
            continue;
        distance = object->min_depth;
        if ((object->group_flags & 0x22222222) != 0 && distance < 2048 && depth < 0x4000)
        {
            near_indices[near_count++] = object_index;
            if (distance < near_minimum)
                near_minimum = distance;
            if (depth > near_maximum)
                near_maximum = depth;
        }
        else
        {
            far_indices[far_count++] = object_index;
            if (distance < far_minimum)
                far_minimum = distance;
            if (depth > far_maximum)
                far_maximum = depth;
        }
    }
    if (far_count != 0)
    {
        packet_queue_begin(far_minimum, far_maximum);
        draw_object_queues(far_indices, far_count, player_index);
        for (index = 0; index != far_count; ++index)
        {
            configure_depth();
            draw_resource(scene_state.resources + far_indices[index]);
        }
        if (player_index == 0)
        {
            render_wait_ready();
            synchronized = 1;
            if (render_context.race_ordering.submit_state == 1)
            {
                render_context.race_ordering.submit_state = (uint32)2;
                hd_og_submit(render_context.race_ordering.viewport_ot + 4);
            }
        }
        XASSERT(cur_render_context->cur_ot_addr && packet_queue.ot_words > 0 && packet_queue.ot_words <= 1300);
        XASSERT(!(!cur_render_context->cur_ot_addr || !packet_queue.ot_words || packet_queue.ot_words > 1300));

        hd_og_submit(cur_render_context->cur_ot_addr + packet_queue.ot_words - 1);
        {
            PSX_RECT *rectangle = &packet_queue.fence_rect;
            uint32 far_fence_status = StoreImage(rectangle, packet_queue.slots[packet_queue.submit_idx].fence.words);
            if (!near_count)
                return far_fence_status;
        }
    }
    if (near_count != 0)
    {
        packet_queue_begin(near_minimum, near_maximum);
        draw_object_queues(near_indices, near_count, player_index);
        for (index = 0; index != near_count; ++index)
        {
            configure_depth();
            draw_resource(scene_state.resources + near_indices[index]);
        }
        if (player_index == 0 && !synchronized)
        {
            render_wait_ready();
            if (render_context.race_ordering.submit_state == 1)
            {
                render_context.race_ordering.submit_state = (uint32)2;
                hd_og_submit(render_context.race_ordering.viewport_ot + 4);
            }
        }
        XASSERT(cur_render_context->cur_ot_addr && packet_queue.ot_words > 0 && packet_queue.ot_words <= 1300);
        XASSERT(!(!cur_render_context->cur_ot_addr || !packet_queue.ot_words || packet_queue.ot_words > 1300));

        hd_og_submit(cur_render_context->cur_ot_addr + packet_queue.ot_words - 1);
        {
            PSX_RECT *rectangle = &packet_queue.fence_rect;
            return StoreImage(rectangle, packet_queue.slots[packet_queue.submit_idx].fence.words);
        }
    }
    return object_count;
}

static void render_subdivide_triangle(RENDER_VERTEX vertices[ROAD_TEXTURED_VERTEX_COUNT], uint32 base_index, uint32 packed_indices, uint32 depth_shift)
{
    static const uint32 edge_start_shifts[3] = {8, 16, 0};
    static const uint32 edge_end_shifts[3] = {0, 8, 16};
    uint8 indices[6];
    uint32 midpoint, triangle;

    XASSERT(!(base_index > ROAD_TEXTURED_VERTEX_COUNT - 3));

    FUNCTION_MARKER(0x8006929C, "RASHCDG.BIN");
    for (midpoint = 0; midpoint != 3; ++midpoint)
    {
        RENDER_VERTEX *edge_start = &vertices[(packed_indices >> edge_start_shifts[midpoint] & 255)];
        RENDER_VERTEX *edge_end = &vertices[(packed_indices >> edge_end_shifts[midpoint] & 255)];
        RENDER_VERTEX *midpoint_vertex = &vertices[(base_index + midpoint)];
        uint32 start_uv = edge_start->uv, end_uv = edge_end->uv;
        uint32 depth, x, y, z, scale;
        uint32 delta_x, delta_y, sign_x, sign_y, abs_x, abs_y, twice_scale;
        uint32 x_adjust, y_adjust, screen, clip;
        sint32 screen_y;

        midpoint_vertex->uv = (((start_uv & 0xFFFFFEFF) + (end_uv & 0xFFFFFEFF)) >> 1) + (start_uv & end_uv & 256);
        depth = fixed_asr(edge_start->shade + (uint32)edge_end->shade, 1);
        midpoint_vertex->shade = depth;
        midpoint_vertex->color_clip = midpoint_vertex->color_clip & 0xFF000000 | scene_render.colors[depth & 255] & 0xFFFFFF;
        midpoint_vertex->x = fixed_asr(edge_start->x + (uint32)edge_end->x, 1);
        midpoint_vertex->y = fixed_asr(edge_start->y + (uint32)edge_end->y, 1);
        z = fixed_asr(edge_start->z + (uint32)edge_end->z, 1);
        midpoint_vertex->z = z;
        scale = fixed_asr(z + 128, 8);
        twice_scale = scale << 1;
        delta_x = ((sint16)edge_start->screen) - ((sint16)edge_end->screen);
        delta_y = ((sint16)(edge_start->screen >> 16)) - ((sint16)(edge_end->screen >> 16));
        sign_x = fixed_asr(delta_x, 31);
        sign_y = fixed_asr(delta_y, 31);
        abs_x = delta_x + sign_x ^ sign_x;
        abs_y = delta_y + sign_y ^ sign_y;
        y_adjust = (twice_scale & sign_x) - scale & fixed_asr(abs_y - (abs_x << 1), 31);
        x_adjust = scale + ((0 - twice_scale) & sign_y) & fixed_asr(abs_x - (abs_y << 1), 31);
        y = midpoint_vertex->y + y_adjust;
        z = midpoint_vertex->z;
        midpoint_vertex->y = y;
        x = midpoint_vertex->x + x_adjust;
        midpoint_vertex->x = x;
        xport_gte_write_control(5, fixed_asr(x, 5));
        xport_gte_write_control(6, fixed_asr(y, 5));
        xport_gte_write_control(7, fixed_asr(z, 5));
        xport_gte_execute(0x198001);
        midpoint_vertex->screen = xport_gte_read_data(14);
        screen = midpoint_vertex->screen;
        z = midpoint_vertex->z;
        clip = (sint32)z > 102399 ? 32 : (sint32)z > 51199 ? 64 : 128;
        if ((sint32)z < 10240)
            clip |= 16;
        screen_y = (sint32)screen >> 16;
        if (screen_y < 0)
            clip |= 8;
        if (screen_y >= 241)
            clip |= 4;
        clip |= (screen & 65535) < 385 ? screen >> 15 & 1 : (screen >> 15 & 1) + 1;
        midpoint_vertex->color_clip = midpoint_vertex->color_clip & 0xFFFFFF | (uint32)((uint8)clip) << 24;
    }

    indices[0] = (uint8)packed_indices;
    indices[1] = (uint8)(packed_indices >> 8);
    indices[2] = (uint8)(packed_indices >> 16);
    indices[3] = (uint8)base_index;
    indices[4] = (uint8)(base_index + 1);
    indices[5] = (uint8)(base_index + 2);
    ++depth_shift;
    for (triangle = 0; triangle != 4; ++triangle)
    {
        uint32 selectors = road_triangle_selectors[triangle];
        uint32 v0_idx = indices[selectors >> 8];
        uint32 v1_idx = indices[selectors >> 4 & 15];
        uint32 v2_idx = indices[selectors & 15];
        RENDER_VERTEX *v0 = &vertices[v0_idx];
        RENDER_VERTEX *v1 = &vertices[v1_idx];
        RENDER_VERTEX *v2 = &vertices[v2_idx];
        uint32 v0_clip = v0->color_clip >> 24;
        uint32 v1_clip = v1->color_clip >> 24;
        uint32 v2_clip = v2->color_clip >> 24;
        uint32 clip_union = v0_clip | v1_clip | v2_clip;

        if (v0_clip & v1_clip & v2_clip & 31)
            continue;
        if (clip_union >> (depth_shift & 31) || (sint32)base_index < 12 && clip_union & 16)
            render_subdivide_triangle(vertices, base_index + 3, v0_idx | v1_idx << 8 | v2_idx << 16, depth_shift);
        else
        {
            uint8 *packet = scene_packet_emission.cursor;
            uint32 screen, color;
            if ((sint64)(packet - cur_render_context->packet_storage) + 40 >= packet_queue.limit_offset)
            {
                packet = packet_queue_reserve(packet, 40);
                scene_packet_emission.cursor = packet;
            }
            XASSERT(cur_render_context->packet_bytes >= sizeof(POLY_GT3) && (uintptr)packet >= (uintptr)cur_render_context->packet_storage && (uintptr)packet - (uintptr)cur_render_context->packet_storage <= cur_render_context->packet_bytes - sizeof(POLY_GT3));

            POLY_GT3 *poly = (POLY_GT3 *)packet;
            poly->tag = scene_packet_emission.chain_head | 0x09000000;
            poly->p[0].rgbc.rgbc = v0->color_clip & 0xFFFFFF | 0x34000000;
            poly->p[0].xy.xy = v0->screen;
            poly->p[0].uv_attr = v0->uv | scene_face_workspace.clut_bits;
            poly->p[1].rgbc.rgbc = v1->color_clip & 0xFFFFFF;
            poly->p[1].xy.xy = v1->screen;
            poly->p[1].uv_attr = v1->uv | scene_face_workspace.page_bits;
            poly->p[2].rgbc.rgbc = v2->color_clip & 0xFFFFFF;
            screen = v2->screen;
            scene_packet_emission.chain_head = gpu_packet_link((uintptr)packet);
            poly->p[2].xy.xy = screen;
            color = v2->uv;
            scene_packet_emission.cursor = packet + 40;
            poly->p[2].uv_attr = color;
        }
    }
}

static void render_subdivide_quad(RENDER_VERTEX vertices[ROAD_TEXTURED_VERTEX_COUNT], uint32 base_index, uint32 packed_indices, uint32 depth_shift)
{
    static const uint8 edge_start_selectors[5] = {0, 3, 2, 1, 4};
    static const uint8 edge_end_selectors[5] = {3, 2, 1, 0, 5};
    uint8 indices[9];
    sint32 midpoint;
    uint32 triangle;

    XASSERT(!(base_index > ROAD_TEXTURED_VERTEX_COUNT - 5));

    FUNCTION_MARKER(0x80069784, "RASHCDG.BIN");
    indices[0] = (uint8)packed_indices;
    indices[1] = (uint8)(packed_indices >> 8);
    indices[2] = (uint8)(packed_indices >> 16);
    indices[3] = (uint8)(packed_indices >> 24);
    indices[4] = (uint8)(base_index + 1);
    indices[5] = (uint8)(base_index + 3);
    for (midpoint = 4; midpoint >= 0; --midpoint)
    {
        build_midpoint(vertices, base_index + midpoint, indices[edge_start_selectors[4 - midpoint]], indices[edge_end_selectors[4 - midpoint]], 128, midpoint != 0);
    }

    indices[4] = (uint8)base_index;
    indices[5] = (uint8)(base_index + 1);
    indices[6] = (uint8)(base_index + 2);
    indices[7] = (uint8)(base_index + 3);
    indices[8] = (uint8)(base_index + 4);
    ++depth_shift;
    for (triangle = 0; triangle != 4; ++triangle)
    {
        uint32 selectors = road_quad_selectors[triangle];
        uint32 v0_idx = indices[selectors >> 12];
        uint32 v1_idx = indices[selectors >> 8 & 0xF];
        uint32 v2_idx = indices[selectors >> 4 & 0xF];
        uint32 v3_idx = indices[selectors & 0xF];
        RENDER_VERTEX *v0 = &vertices[v0_idx];
        RENDER_VERTEX *v1 = &vertices[v1_idx];
        RENDER_VERTEX *v2 = &vertices[v2_idx];
        RENDER_VERTEX *v3 = &vertices[v3_idx];
        uint32 v0_clip = v0->color_clip >> 24;
        uint32 v1_clip = v1->color_clip >> 24;
        uint32 v2_clip = v2->color_clip >> 24;
        uint32 v3_clip = v3->color_clip >> 24;
        uint32 clip_union = v0_clip | v1_clip | v2_clip | v3_clip;

        if ((v0_clip & v1_clip & v2_clip & v3_clip & 0x1F) != 0)
            continue;
        if (clip_union >> (depth_shift & 31) != 0 || ((sint32)base_index) < 19 && (clip_union & 0x10) != 0)
        {
            render_subdivide_quad(vertices, base_index + 5, v0_idx | v1_idx << 8 | v2_idx << 16 | v3_idx << 24, depth_shift);
        }
        else
        {
            uint8 *packet = scene_packet_emission.cursor;
            if ((sint64)(packet - cur_render_context->packet_storage) + 52u >= packet_queue.limit_offset)
            {
                packet = packet_queue_reserve(packet, 52);
                scene_packet_emission.cursor = packet;
            }
            XASSERT(cur_render_context->packet_bytes >= sizeof(POLY_GT4) && (uintptr)packet >= (uintptr)cur_render_context->packet_storage && (uintptr)packet - (uintptr)cur_render_context->packet_storage <= cur_render_context->packet_bytes - sizeof(POLY_GT4));

            POLY_GT4 *poly = (POLY_GT4 *)packet;
            poly->tag = scene_packet_emission.chain_head | 0x0C000000;
            poly->p[0].rgbc.rgbc = v0->color_clip & 0xFFFFFF | 0x3C000000;
            poly->p[0].xy.xy = v0->screen;
            poly->p[0].uv_attr = v0->uv | scene_face_workspace.clut_bits;
            poly->p[1].rgbc.rgbc = v1->color_clip & 0xFFFFFF;
            poly->p[1].xy.xy = v1->screen;
            poly->p[1].uv_attr = v1->uv | scene_face_workspace.page_bits;
            poly->p[2].rgbc.rgbc = v3->color_clip & 0xFFFFFF;
            poly->p[2].xy.xy = v3->screen;
            poly->p[2].uv_attr = v3->uv;
            poly->p[3].rgbc.rgbc = v2->color_clip & 0xFFFFFF;
            {
                uint32 screen = v2->screen;
                uint32 uv;
                scene_packet_emission.chain_head = gpu_packet_link((uintptr)packet);
                poly->p[3].xy.xy = screen;
                uv = v2->uv;
                scene_packet_emission.cursor = packet + 52;
                poly->p[3].uv_attr = uv;
            }
        }
    }
}

static void render_subdivide_road_quad(RENDER_VERTEX vertices[ROAD_TEXTURED_VERTEX_COUNT], uint32 base_index, uint32 packed_indices, uint32 depth_shift)
{
    static const uint8 edge_start_selectors[5] = {0, 3, 2, 1, 4};
    static const uint8 edge_end_selectors[5] = {3, 2, 1, 0, 5};
    uint8 indices[9];
    sint32 midpoint;
    uint32 triangle;

    XASSERT(!(base_index > ROAD_TEXTURED_VERTEX_COUNT - 5));

    FUNCTION_MARKER(0x80069CF0, "RASHCDG.BIN");
    indices[0] = (uint8)packed_indices;
    indices[1] = (uint8)(packed_indices >> 8);
    indices[2] = (uint8)(packed_indices >> 16);
    indices[3] = (uint8)(packed_indices >> 24);
    indices[4] = (uint8)(base_index + 1);
    indices[5] = (uint8)(base_index + 3);
    for (midpoint = 4; midpoint >= 0; --midpoint)
    {
        build_midpoint(vertices, base_index + midpoint, indices[edge_start_selectors[4 - midpoint]], indices[edge_end_selectors[4 - midpoint]], 64, midpoint != 0);
    }

    indices[4] = (uint8)base_index;
    indices[5] = (uint8)(base_index + 1);
    indices[6] = (uint8)(base_index + 2);
    indices[7] = (uint8)(base_index + 3);
    indices[8] = (uint8)(base_index + 4);
    ++depth_shift;
    for (triangle = 0; triangle != 4; ++triangle)
    {
        uint32 selectors = road_quad_selectors[triangle];
        uint32 v0_idx = indices[selectors >> 12];
        uint32 v1_idx = indices[selectors >> 8 & 0xF];
        uint32 v2_idx = indices[selectors >> 4 & 0xF];
        uint32 v3_idx = indices[selectors & 0xF];
        RENDER_VERTEX *v0 = &vertices[v0_idx];
        RENDER_VERTEX *v1 = &vertices[v1_idx];
        RENDER_VERTEX *v2 = &vertices[v2_idx];
        RENDER_VERTEX *v3 = &vertices[v3_idx];
        uint32 v0_clip = v0->color_clip >> 24;
        uint32 v1_clip = v1->color_clip >> 24;
        uint32 v2_clip = v2->color_clip >> 24;
        uint32 v3_clip = v3->color_clip >> 24;
        uint32 clip_union = v0_clip | v1_clip | v2_clip | v3_clip;

        if ((v0_clip & v1_clip & v2_clip & v3_clip & 0x1F) != 0)
            continue;
        if (clip_union >> (depth_shift & 31) != 0 || ((sint32)base_index) < 14 && (clip_union & 0x10) != 0)
        {
            render_subdivide_road_quad(vertices, base_index + 5, v0_idx | v1_idx << 8 | v2_idx << 16 | v3_idx << 24, depth_shift);
        }
        else
        {
            uint8 *packet = scene_packet_emission.cursor;
            if ((sint64)(packet - cur_render_context->packet_storage) + 52u >= packet_queue.limit_offset)
            {
                packet = packet_queue_reserve(packet, 52);
                scene_packet_emission.cursor = packet;
            }
            XASSERT(cur_render_context->packet_bytes >= sizeof(POLY_GT4) && (uintptr)packet >= (uintptr)cur_render_context->packet_storage && (uintptr)packet - (uintptr)cur_render_context->packet_storage <= cur_render_context->packet_bytes - sizeof(POLY_GT4));

            POLY_GT4 *poly = (POLY_GT4 *)packet;
            poly->tag = scene_packet_emission.chain_head | 0x0C000000;
            poly->p[0].rgbc.rgbc = v0->color_clip & 0xFFFFFF | 0x3C000000;
            poly->p[0].xy.xy = v0->screen;
            poly->p[0].uv_attr = v0->uv | scene_face_workspace.clut_bits;
            poly->p[1].rgbc.rgbc = v1->color_clip & 0xFFFFFF;
            poly->p[1].xy.xy = v1->screen;
            poly->p[1].uv_attr = v1->uv | scene_face_workspace.page_bits;
            poly->p[2].rgbc.rgbc = v3->color_clip & 0xFFFFFF;
            poly->p[2].xy.xy = v3->screen;
            poly->p[2].uv_attr = v3->uv;
            poly->p[3].rgbc.rgbc = v2->color_clip & 0xFFFFFF;
            {
                uint32 screen = v2->screen;
                uint32 uv;
                scene_packet_emission.chain_head = gpu_packet_link((uintptr)packet);
                poly->p[3].xy.xy = screen;
                uv = v2->uv;
                scene_packet_emission.cursor = packet + 52;
                poly->p[3].uv_attr = uv;
            }
        }
    }
}

static void render_subdivide_flat_quad(ROAD_FLAT_VERTEX vertices[ROAD_FLAT_VERTEX_COUNT], uint32 base_index, uint32 packed_indices, uint32 packet_color)
{
    static const uint32 edge_start_shifts[2] = {8, 24};
    static const uint32 edge_end_shifts[2] = {16, 0};
    static const uint16 quad_selectors[] = {0x0145, 0x5423};
    uint8 indices[6];
    uint32 midpoint;
    uint32 quad;

    FUNCTION_MARKER(0x8006A25C, "RASHCDG.BIN");
    for (midpoint = 0; midpoint != 2; ++midpoint)
    {
        uint32 edge_start_idx = packed_indices >> edge_start_shifts[midpoint] & 0xFFu;
        uint32 edge_end_idx = packed_indices >> edge_end_shifts[midpoint] & 0xFFu;
        ROAD_FLAT_VERTEX *edge_start = &vertices[edge_start_idx];
        ROAD_FLAT_VERTEX *edge_end = &vertices[edge_end_idx];
        ROAD_FLAT_VERTEX *midpoint_vertex = &vertices[base_index + midpoint];
        uint32 z_sum = edge_start->z + (uint32)edge_end->z;
        sint32 x = fixed_asr(edge_start->x + (uint32)edge_end->x, 1);
        sint32 y = fixed_asr(edge_start->y + (uint32)edge_end->y, 1);
        sint32 z = fixed_asr(z_sum, 1);
        uint32 screen;
        uint32 clip;
        sint32 screen_y;

        midpoint_vertex->x = x;
        midpoint_vertex->y = y;
        midpoint_vertex->z = z;
        screen = project_translation(x >> 5, y >> 5, fixed_asr(z_sum, 6));
        midpoint_vertex->screen = screen;
        if (z > 102399)
            clip = 1 << 5;
        else if (z > 51199)
            clip = 1 << 6;
        else
            clip = 1 << 7;
        if (z < 10240)
            clip |= 0x10;
        screen_y = ((sint32)screen) >> 16;
        if (screen_y < 0)
            clip |= 8;
        if (screen_y >= 241)
            clip |= 4;
        if ((uint16)screen < 385)
            clip |= screen >> 15 & 1;
        else
            clip |= (screen >> 15 & 1) + 1;
        midpoint_vertex->clip = (uint8)clip;
    }

    indices[0] = (uint8)packed_indices;
    indices[1] = (uint8)(packed_indices >> 8);
    indices[2] = (uint8)(packed_indices >> 16);
    indices[3] = (uint8)(packed_indices >> 24);
    indices[4] = (uint8)base_index;
    indices[5] = (uint8)(base_index + 1);
    for (quad = 0; quad != 2; ++quad)
    {
        uint32 selectors = quad_selectors[quad];
        uint32 v0_idx = indices[selectors >> 12];
        uint32 v1_idx = indices[selectors >> 8 & 0xF];
        uint32 v2_idx = indices[selectors >> 4 & 0xF];
        uint32 v3_idx = indices[selectors & 0xF];
        ROAD_FLAT_VERTEX *v0 = &vertices[v0_idx];
        ROAD_FLAT_VERTEX *v1 = &vertices[v1_idx];
        ROAD_FLAT_VERTEX *v2 = &vertices[v2_idx];
        ROAD_FLAT_VERTEX *v3 = &vertices[v3_idx];
        uint32 clip_union = v0->clip | v1->clip | v2->clip | v3->clip;

        if ((v0->clip & (uint32)v1->clip & v2->clip & v3->clip & 0x1F) != 0)
            continue;
        if ((clip_union & 4) != 0 && base_index < ROAD_FLAT_VERTEX_COUNT - 2)
        {
            render_subdivide_flat_quad(vertices, base_index + 2, v0_idx | v1_idx << 8 | v2_idx << 16 | v3_idx << 24, packet_color);
        }
        else
        {
            uint8 *packet = scene_packet_emission.cursor;
            if ((sint64)(packet - cur_render_context->packet_storage) + 24u >= packet_queue.limit_offset)
                packet = packet_queue_reserve(packet, 24);
            XASSERT(cur_render_context->packet_bytes >= sizeof(POLY_F4) && (uintptr)packet >= (uintptr)cur_render_context->packet_storage && (uintptr)packet - (uintptr)cur_render_context->packet_storage <= cur_render_context->packet_bytes - sizeof(POLY_F4));

            POLY_F4 *poly = (POLY_F4 *)packet;
            poly->tag = scene_packet_emission.chain_head | 0x05000000;
            poly->rgbc.rgbc = packet_color | 0x28000000;
            poly->p[0].xy = v0->screen;
            poly->p[1].xy = v1->screen;
            poly->p[2].xy = v3->screen;
            scene_packet_emission.chain_head = gpu_packet_link((uintptr)packet);
            poly->p[3].xy = v2->screen;
            scene_packet_emission.cursor = packet + 24;
        }
    }
}

static void emit_textured_faces(SCENE_RESOURCE *object, uint32 group_index, int reject_common_clip)
{
    const SCENE_FACE_GROUP *group = scene_face_group(&object->face_groups, group_index);
    uint32 triangle_count = group->triangle_count_le;
    SCENE_FACE_PAYLOAD faces = object->high_faces;
    uint32 face_offset = group->packet_offset_le;
    RENDER_CONTEXT *context = cur_render_context;
    uint32 *ordering_table = context->cur_ot_addr;
    uint8 *cursor = context->packet_cursor;
    uint32 index;

    scene_render.shade_vertices = object->vertex_buffer;
    scene_packet_emission.cursor = cursor;
    if ((sint64)(cursor - context->packet_storage) + 40 * triangle_count >= packet_queue.limit_offset)
    {
        cursor = packet_queue_reserve(cursor, 40 * triangle_count);
        scene_packet_emission.cursor = cursor;
    }
    for (index = 0; index != triangle_count; ++index, face_offset += 20)
    {
        const SCENE_TRIANGLE *face = (const SCENE_TRIANGLE *)scene_face_record(&faces, face_offset, 0);
        uint32 flags = face->header.flags_le;
        uint32 packed_indices = face->index12_le;
        uint32 vertex_idx0 = face->uv2_index0_le >> 16;
        uint32 vertex_idx1 = packed_indices & 0xFFFF;
        uint32 vertex_idx2 = packed_indices >> 16;
        uint8 *clips = projected_workspace.clips;
        uint32 *screens = projected_workspace.screens;
        PROJECTED_VERTEX *depths = projected_workspace.records;
        sint32 depth;
        sint32 other;
        sint32 bucket;
        uint32 *slot;
        uint8 *packet;

        scene_face_workspace.flags = flags;
        scene_face_workspace.texture[2].packed = face->uv2_index0_le;
        scene_face_workspace.vertices.pairs[0] = packed_indices;
        if (reject_common_clip && (clips[vertex_idx0] & clips[vertex_idx1] & clips[vertex_idx2] & 0x1Fu) != 0)
            continue;
        scene_face_workspace.texture[0].packed = face->header.uv0_le;
        scene_face_workspace.texture[1].packed = face->header.uv1_le;
        if ((flags & 4) == 0 && NormalClip(screens[vertex_idx0], screens[vertex_idx1], screens[vertex_idx2]) < 0)
            continue;
        depth = depths[vertex_idx0].coord[2];
        other = depths[vertex_idx1].coord[2];
        if (other > depth)
            depth = other;
        other = depths[vertex_idx2].coord[2];
        if (other > depth)
            depth = other;
        bucket = scene_render_depth_bucket(depth);
        XASSERT(bucket >= 0 && bucket < 1300);

        slot = ordering_table + bucket;
        packet = scene_packet_emission.cursor;
        XASSERT(context->packet_bytes >= 40 && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - 40);

        uint32 *commands = (uint32 *)packet;
        /* The leading mode command occupies the primitive view's unused tag */
        POLY_FT3 *poly = (POLY_FT3 *)(commands + 1);
        uint32 *ordering_tag = slot;
        commands[0] = *ordering_tag | 0x09000000;
        commands[1] = road_detail_texture_windows[(flags & 0xFF) >> 3];
        poly->rgbc.rgbc = scene_render.colors[flags >> 16 & 0xFF] | 0x24000000;
        poly->p[0].xy.xy = screens[vertex_idx0];
        poly->p[0].uv_attr = scene_face_workspace.texture[0].packed;
        poly->p[1].xy.xy = screens[vertex_idx1];
        poly->p[1].uv_attr = scene_face_workspace.texture[1].packed;
        poly->p[2].xy.xy = screens[vertex_idx2];
        poly->p[2].uv_attr = scene_face_workspace.texture[2].vertex.uv.uv;
        commands[9] = 0xE2000000;
        scene_packet_emission.cursor = packet + 40;
        *ordering_tag = gpu_packet_link((uintptr)packet);
    }

    {
        uint32 quad_count = group->quad_count_le;
        cursor = scene_packet_emission.cursor;
        if ((sint64)(cursor - context->packet_storage) + 48 * quad_count >= packet_queue.limit_offset)
        {
            cursor = packet_queue_reserve(cursor, 48 * quad_count);
            scene_packet_emission.cursor = cursor;
        }
        for (index = 0; index != quad_count; ++index, face_offset += 24)
        {
            const SCENE_QUAD *face = (const SCENE_QUAD *)scene_face_record(&faces, face_offset, 1);
            uint32 flags = face->header.flags_le;
            uint32 packed_uv = face->uv23_le;
            uint32 indices01 = face->index_pairs_le[0];
            uint32 indices23 = face->index_pairs_le[1];
            uint32 vertex_idx0 = indices01 & 0xFFFF;
            uint32 vertex_idx1 = indices01 >> 16;
            uint32 vertex_idx2 = indices23 & 0xFFFF;
            uint32 vertex_idx3 = indices23 >> 16;
            uint8 *clips = projected_workspace.clips;
            uint32 *screens = projected_workspace.screens;
            PROJECTED_VERTEX *depths = projected_workspace.records;
            sint32 depth;
            sint32 other;
            sint32 bucket;
            uint32 *slot;
            uint8 *packet;

            scene_face_workspace.flags = flags;
            scene_face_workspace.vertices.pairs[0] = indices01;
            scene_face_workspace.vertices.pairs[1] = indices23;
            if (reject_common_clip && (clips[vertex_idx0] & clips[vertex_idx1] & clips[vertex_idx2] & clips[vertex_idx3] & 0x1Fu) != 0)
                continue;
            scene_face_workspace.texture[0].packed = face->header.uv0_le;
            scene_face_workspace.texture[1].packed = face->header.uv1_le;
            scene_face_workspace.texture[2].packed = packed_uv;
            if ((flags & 4) == 0)
            {
                sint32 clip012 = NormalClip(screens[vertex_idx0], screens[vertex_idx1], screens[vertex_idx2]);
                xport_gte_write_data(13, screens[vertex_idx3]);
                if (clip012 < 0 && NormalClip(screens[vertex_idx0], screens[vertex_idx3], screens[vertex_idx2]) > 0)
                    continue;
            }
            depth = depths[vertex_idx0].coord[2];
            other = depths[vertex_idx1].coord[2];
            if (other > depth)
                depth = other;
            other = depths[vertex_idx2].coord[2];
            if (other > depth)
                depth = other;
            other = depths[vertex_idx3].coord[2];
            if (other > depth)
                depth = other;
            bucket = scene_render_depth_bucket(depth);
            XASSERT(bucket >= 0 && bucket < 1300);

            slot = ordering_table + bucket;
            packet = scene_packet_emission.cursor;
            XASSERT(context->packet_bytes >= 48 && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - 48);

            uint32 *commands = (uint32 *)packet;
            /* The leading mode command occupies the primitive view's unused tag */
            POLY_FT4 *poly = (POLY_FT4 *)(commands + 1);
            uint32 *ordering_tag = slot;
            commands[0] = *ordering_tag | 0x0B000000;
            commands[1] = road_detail_texture_windows[(flags & 0xFF) >> 3];
            poly->rgbc.rgbc = scene_render.colors[flags >> 16 & 0xFF] | 0x2C000000;
            poly->p[0].xy.xy = screens[vertex_idx0];
            poly->p[0].uv_attr = scene_face_workspace.texture[0].packed;
            poly->p[1].xy.xy = screens[vertex_idx1];
            poly->p[1].uv_attr = scene_face_workspace.texture[1].packed;
            poly->p[2].xy.xy = screens[vertex_idx3];
            poly->p[2].uv_attr = packed_uv >> 16;
            poly->p[3].xy.xy = screens[vertex_idx2];
            poly->p[3].uv_attr = packed_uv & 0xFFFF;
            commands[11] = 0xE2000000;
            scene_packet_emission.cursor = packet + 48;
            *ordering_tag = gpu_packet_link((uintptr)packet);
        }
    }
    context->packet_cursor = scene_packet_emission.cursor;
    return;
}

static void draw_culled_textured_faces(SCENE_RESOURCE *object, uint32 group_index)
{
    FUNCTION_MARKER(0x8006D350, "RASHCDG.BIN");
    emit_textured_faces(object, group_index, 1);
}

static void draw_textured_faces(SCENE_RESOURCE *object, uint32 group_index)
{
    FUNCTION_MARKER(0x8006DC20, "RASHCDG.BIN");
    emit_textured_faces(object, group_index, 0);
}

static uint32 road_gte_project(sint32 x, sint32 y, sint32 z)
{
    xport_gte_write_control(5, x);
    xport_gte_write_control(6, y);
    xport_gte_write_control(7, z);
    xport_gte_execute(0x198001);
    return xport_gte_read_data(14);
}

static void road_gte_transform(const SCENE_VERTEX *source, RENDER_VERTEX *vertex)
{
    xport_gte_write_data(0, source->words_le[0]);
    xport_gte_write_data(1, source->words_le[1]);
    xport_gte_execute(0x4A2012);
    vertex->x = xport_gte_read_data(25) << 8;
    vertex->y = xport_gte_read_data(26) << 8;
    vertex->z = xport_gte_read_data(27) << 8;
    vertex->screen = road_gte_project(vertex->x >> 5, vertex->y >> 5, vertex->z >> 5);
}

static void render_road_flat_projection(ROAD_FLAT_VERTEX vertices[ROAD_FLAT_VERTEX_COUNT])
{
    for (uint32 index = 0; index < 4; ++index)
    {
        ROAD_FLAT_VERTEX *vertex = &vertices[index];
        vertex->screen = road_gte_project(vertex->x >> 5, vertex->y >> 5, vertex->z >> 5);
        vertex->clip = classify_projected(vertex->z, vertex->screen, 102399);
    }
}

static sint32 road_gte_bucket(sint32 depth)
{
    sint32 base = scene_render.depth_buckets.origin;
    sint32 exponent = scene_render.depth_buckets.shift;
    sint32 bucket;
    if (base < 4096)
    {
        sint32 table_index;
        exponent += (uint32)scene_render.depth_buckets.shift_offsets[(uint32)((depth >> 12 > 0) + (depth >> 11 > 0))];
        table_index = exponent < 0 ? 0 : exponent > 3 ? 3 : exponent;
        base = (uint32)base + scene_render_depth_offset(table_index);
        bucket = fixed_asr(depth - (uint32)base, exponent & 31);
        bucket = (uint32)bucket + scene_render.depth_buckets.bucket_offsets[table_index];
    }
    else
        bucket = fixed_asr(depth - (uint32)base, exponent & 31);
    if (bucket < 0)
        bucket = 0;
    if (bucket > ((sint32)scene_render.depth_buckets.last_bucket))
        bucket = scene_render.depth_buckets.last_bucket;
    return bucket;
}

static void road_gte_prepare(RENDER_VERTEX vertices[ROAD_TEXTURED_VERTEX_COUNT], uint32 record_index, uint32 vertex_index, uint32 uv)
{
    RENDER_VERTEX vertex;
    RENDER_VERTEX *record = &vertices[record_index];
    SCENE_VERTEX_BUFFER color_table = scene_render.shade_vertices;
    SCENE_VERTEX_BUFFER source_table = scene_render.source_vertices;
    uint8 *clips = projected_workspace.clips;
    uint32 shade;
    uint32 depth_clip;

    memset(&vertex, 0, sizeof(vertex));
    road_gte_transform(scene_vertex_span(&source_table, vertex_index, 1), &vertex);
    shade = scene_vertex_span(&color_table, vertex_index, 1)->shade;
    if (vertex.z > 204799)
        depth_clip = 1 << 5;
    else if (vertex.z > 51199)
        depth_clip = 1 << 6;
    else
        depth_clip = 1 << 7;
    record->x = vertex.x;
    record->y = vertex.y;
    record->z = vertex.z;
    record->uv = uv;
    record->shade = shade;
    record->screen = vertex.screen;
    record->color_clip = scene_render.colors[shade] & 0xFFFFFF | (clips[vertex_index] | depth_clip) << 24;
}

static void draw_culled_shaded_faces(SCENE_RESOURCE *object, uint32 group_index)
{
    RENDER_VERTEX textured_vertices[ROAD_TEXTURED_VERTEX_COUNT] = {0};
    const SCENE_FACE_GROUP *group = scene_face_group(&object->face_groups, group_index);
    uint32 triangle_count = group->triangle_count_le;
    SCENE_FACE_PAYLOAD faces = object->low_faces;
    uint32 face_offset = group->packet_offset_le;
    RENDER_CONTEXT *context = cur_render_context;
    uint32 *ordering_table = context->cur_ot_addr;
    uint8 *cursor = context->packet_cursor;
    SCENE_VERTEX_BUFFER color_table = object->vertex_buffer;
    uint32 *screens = projected_workspace.screens;
    PROJECTED_VERTEX *depths = projected_workspace.records;
    uint8 *clips = projected_workspace.clips;
    uint32 item;
    uint32 index;

    FUNCTION_MARKER(0x8006A630, "RASHCDG.BIN");
    scene_packet_emission.cursor = cursor;
    scene_render.source_vertices = color_table;
    scene_render.shade_vertices = color_table;
    for (item = 0; item != triangle_count; ++item, face_offset += 20)
    {
        const SCENE_TRIANGLE *face = (const SCENE_TRIANGLE *)scene_face_record(&faces, face_offset, 0);
        uint32 flags = face->header.flags_le;
        uint32 packed_indices = face->index12_le;
        uint32 indices[3];
        uint32 clip_union;
        sint32 depth;
        sint32 bucket;
        uint32 *slot;
        uint32 *ordering_tag;

        scene_face_workspace.flags = flags;
        scene_face_workspace.texture[0].packed = face->header.uv0_le;
        scene_face_workspace.texture[1].packed = face->header.uv1_le;
        scene_face_workspace.texture[2].packed = face->uv2_index0_le;
        scene_face_workspace.vertices.pairs[0] = packed_indices;
        indices[0] = face->uv2_index0_le >> 16;
        indices[1] = packed_indices & 0xFFFF;
        indices[2] = packed_indices >> 16;
        clip_union = clips[indices[0]] | clips[indices[1]] | clips[indices[2]];
        if ((clips[indices[0]] & clips[indices[1]] & clips[indices[2]] & 0x1Fu) != 0)
            continue;
        if ((flags & 4) == 0 && NormalClip(screens[indices[0]], screens[indices[1]], screens[indices[2]]) < 0)
            continue;
        depth = depths[indices[0]].coord[2];
        if (((sint32)depths[indices[1]].coord[2]) > depth)
            depth = depths[indices[1]].coord[2];
        if (((sint32)depths[indices[2]].coord[2]) > depth)
            depth = depths[indices[2]].coord[2];
        bucket = road_gte_bucket(depth);
        XASSERT(bucket >= 0 && bucket < 1300);

        slot = ordering_table + bucket;
        ordering_tag = slot;
        if ((clip_union & 0x20) != 0)
        {
            road_gte_prepare(textured_vertices, 0, indices[0], scene_face_workspace.texture[0].vertex.uv.uv);
            road_gte_prepare(textured_vertices, 1, indices[1], scene_face_workspace.texture[1].vertex.uv.uv);
            road_gte_prepare(textured_vertices, 2, indices[2], scene_face_workspace.texture[2].vertex.uv.uv);
            scene_face_workspace.clut_bits = scene_face_workspace.texture[0].vertex.attribute << 16;
            scene_face_workspace.page_bits = scene_face_workspace.texture[1].vertex.attribute << 16;
            render_wrapped_subdivision(textured_vertices, slot, flags, 0);
            cursor = scene_packet_emission.cursor;
        }
        else
        {
            uint8 *packet;
            uint32 shade;

            if ((sint64)(cursor - context->packet_storage) + 48 >= packet_queue.limit_offset)
                cursor = packet_queue_reserve(cursor, 48);
            packet = cursor;
            XASSERT(context->packet_bytes >= 48 && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - 48);

            uint32 *commands = (uint32 *)packet;
            /* The mode command precedes the Gouraud payload and occupies its unused tag */
            POLY_GT3 *poly = (POLY_GT3 *)(commands + 1);
            commands[0] = *ordering_tag | 0x0B000000;
            commands[1] = road_texture_windows[(flags & 0xFF) >> 4];
            shade = scene_vertex_span(&color_table, indices[0], 1)->shade;
            poly->p[0].rgbc.rgbc = scene_render.colors[shade] | 0x34000000;
            poly->p[0].xy.xy = screens[indices[0]];
            poly->p[0].uv_attr = scene_face_workspace.texture[0].packed;
            shade = scene_vertex_span(&color_table, indices[1], 1)->shade;
            poly->p[1].rgbc.rgbc = scene_render.colors[shade];
            poly->p[1].xy.xy = screens[indices[1]];
            poly->p[1].uv_attr = scene_face_workspace.texture[1].packed;
            shade = scene_vertex_span(&color_table, indices[2], 1)->shade;
            poly->p[2].rgbc.rgbc = scene_render.colors[shade];
            poly->p[2].xy.xy = screens[indices[2]];
            poly->p[2].uv_attr = scene_face_workspace.texture[2].vertex.uv.uv;
            commands[11] = 0xE2000000;
            cursor = packet + 48;
            scene_packet_emission.cursor = cursor;
            *ordering_tag = gpu_packet_link((uintptr)packet);
        }
    }

    {
        uint32 quad_count = group->quad_count_le;

        if (quad_count != 0)
            face_offset += 24 * (quad_count - 1);
        for (item = 0; item != quad_count; ++item, face_offset -= 24)
        {
            const SCENE_QUAD *face = (const SCENE_QUAD *)scene_face_record(&faces, face_offset, 1);
            uint32 flags = face->header.flags_le;
            uint32 indices01 = face->index_pairs_le[0];
            uint32 indices23 = face->index_pairs_le[1];
            uint32 indices[4];
            uint32 clip_values[4];
            uint32 clip_union;
            sint32 depth;
            sint32 bucket;
            uint32 *slot;
            uint32 *ordering_tag;

            scene_face_workspace.flags = flags;
            scene_face_workspace.texture[0].packed = face->header.uv0_le;
            scene_face_workspace.texture[1].packed = face->header.uv1_le;
            scene_face_workspace.texture[2].packed = face->uv23_le;
            scene_face_workspace.vertices.pairs[0] = indices01;
            scene_face_workspace.vertices.pairs[1] = indices23;
            indices[0] = indices01 & 0xFFFF;
            indices[1] = indices01 >> 16;
            indices[2] = indices23 & 0xFFFF;
            indices[3] = indices23 >> 16;
            clip_values[0] = clips[indices[0]];
            clip_values[1] = clips[indices[1]];
            clip_values[2] = clips[indices[2]];
            clip_values[3] = clips[indices[3]];
            clip_union = clip_values[0] | clip_values[1] | clip_values[2] | clip_values[3];
            if ((clip_values[0] & clip_values[1] & clip_values[2] & clip_values[3] & 0x1F) != 0)
                continue;
            if ((flags & 4) == 0 && (clip_union & 0x10) == 0)
            {
                sint32 clip012 = NormalClip(screens[indices[0]], screens[indices[1]], screens[indices[2]]);
                xport_gte_write_data(13, screens[indices[3]]);
                if (clip012 < 0 && NormalClip(screens[indices[0]], screens[indices[3]], screens[indices[2]]) > 0)
                    continue;
            }
            depth = depths[indices[0]].coord[2];
            for (index = 1; index != 4; ++index)
            {
                if (((sint32)depths[indices[index]].coord[2]) > depth)
                    depth = depths[indices[index]].coord[2];
            }
            bucket = road_gte_bucket(depth);
            XASSERT(bucket >= 0 && bucket < 1300);

            slot = ordering_table + bucket;
            ordering_tag = slot;
            if ((clip_union & 0x20) != 0)
            {
                for (index = 0; index != 4; ++index)
                {
                    road_gte_prepare(textured_vertices, index, indices[index], (index < 3 ? scene_face_workspace.texture[index].vertex.uv.uv : scene_face_workspace.vertices.indices[0]));
                }
                scene_face_workspace.clut_bits = scene_face_workspace.texture[0].vertex.attribute << 16;
                textured_vertices[3].uv = scene_face_workspace.texture[2].vertex.attribute;
                scene_face_workspace.page_bits = scene_face_workspace.texture[1].vertex.attribute << 16;
                render_wrapped_subdivision(textured_vertices, slot, flags, 1);
                cursor = scene_packet_emission.cursor;
            }
            else
            {
                uint8 *packet;
                uint32 shade;

                if ((sint64)(cursor - context->packet_storage) + 60 >= packet_queue.limit_offset)
                    cursor = packet_queue_reserve(cursor, 60);
                packet = cursor;
                XASSERT(context->packet_bytes >= 60 && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - 60);

                uint32 *commands = (uint32 *)packet;
                /* The mode command precedes the Gouraud payload and occupies its unused tag */
                POLY_GT4 *poly = (POLY_GT4 *)(commands + 1);
                commands[0] = *ordering_tag | 0x0E000000;
                commands[1] = road_texture_windows[(flags & 0xFF) >> 4];
                shade = scene_vertex_span(&color_table, indices[0], 1)->shade;
                poly->p[0].rgbc.rgbc = scene_render.colors[shade] | 0x3C000000;
                poly->p[0].xy.xy = screens[indices[0]];
                poly->p[0].uv_attr = scene_face_workspace.texture[0].packed;
                shade = scene_vertex_span(&color_table, indices[1], 1)->shade;
                poly->p[1].rgbc.rgbc = scene_render.colors[shade];
                poly->p[1].xy.xy = screens[indices[1]];
                poly->p[1].uv_attr = scene_face_workspace.texture[1].packed;
                shade = scene_vertex_span(&color_table, indices[3], 1)->shade;
                poly->p[2].rgbc.rgbc = scene_render.colors[shade];
                poly->p[2].xy.xy = screens[indices[3]];
                poly->p[2].uv_attr = scene_face_workspace.texture[2].packed >> 16;
                shade = scene_vertex_span(&color_table, indices[2], 1)->shade;
                poly->p[3].rgbc.rgbc = scene_render.colors[shade];
                poly->p[3].xy.xy = screens[indices[2]];
                poly->p[3].uv_attr = scene_face_workspace.texture[2].packed;
                commands[14] = 0xE2000000;
                cursor = packet + 60;
                scene_packet_emission.cursor = cursor;
                *ordering_tag = gpu_packet_link((uintptr)packet);
            }
        }
    }
    context->packet_cursor = cursor;
    return;
}

static void draw_shaded_faces(SCENE_RESOURCE *object, uint32 group_index)
{
    const SCENE_FACE_GROUP *group = scene_face_group(&object->face_groups, group_index);
    SCENE_FACE_PAYLOAD faces = object->low_faces;
    uint32 face_offset = group->packet_offset_le;
    RENDER_CONTEXT *context = cur_render_context;
    uint32 *ordering_table = context->cur_ot_addr;
    uint8 *cursor = context->packet_cursor;
    uint32 *screens = projected_workspace.screens;
    PROJECTED_VERTEX *depths = projected_workspace.records;
    SCENE_VERTEX_BUFFER color_table = object->vertex_buffer;
    uint32 count = group->triangle_count_le;
    uint32 item;

    FUNCTION_MARKER(0x8006C888, "RASHCDG.BIN");
    scene_packet_emission.cursor = cursor;
    scene_render.source_vertices = color_table;
    scene_render.shade_vertices = color_table;
    for (item = 0; item != count; ++item, face_offset += 20)
    {
        const SCENE_TRIANGLE *face = (const SCENE_TRIANGLE *)scene_face_record(&faces, face_offset, 0);
        uint32 flags = face->header.flags_le;
        uint32 packed_indices = face->index12_le;
        uint32 vertex_idx0 = face->uv2_index0_le >> 16;
        uint32 vertex_idx1 = packed_indices & 0xFFFF;
        uint32 vertex_idx2 = packed_indices >> 16;
        sint32 depth;
        sint32 candidate;
        sint32 bucket;
        uint32 *ordering_tag;
        uint8 *packet;
        uint32 shade;

        scene_face_workspace.flags = flags;
        scene_face_workspace.texture[0].packed = face->header.uv0_le;
        scene_face_workspace.texture[1].packed = face->header.uv1_le;
        scene_face_workspace.texture[2].packed = face->uv2_index0_le;
        scene_face_workspace.vertices.pairs[0] = packed_indices;
        if ((flags & 4) == 0 && NormalClip(screens[vertex_idx0], screens[vertex_idx1], screens[vertex_idx2]) < 0)
            continue;
        depth = depths[vertex_idx0].coord[2];
        candidate = depths[vertex_idx1].coord[2];
        if (candidate > depth)
            depth = candidate;
        candidate = depths[vertex_idx2].coord[2];
        if (candidate > depth)
            depth = candidate;
        bucket = scene_render_depth_bucket(depth);
        XASSERT(bucket >= 0 && bucket < 1300);

        ordering_tag = (ordering_table + bucket);
        if ((sint64)(cursor - context->packet_storage) + 48 >= packet_queue.limit_offset)
            cursor = packet_queue_reserve(cursor, 48);
        packet = cursor;
        XASSERT(context->packet_bytes >= 48 && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - 48);

        uint32 *commands = (uint32 *)packet;
        /* The mode command precedes the Gouraud payload and occupies its unused tag */
        POLY_GT3 *poly = (POLY_GT3 *)(commands + 1);
        commands[0] = *ordering_tag | 0x0B000000;
        commands[1] = road_texture_windows[(flags & 0xFF) >> 4];
        shade = scene_vertex_span(&color_table, vertex_idx0, 1)->shade;
        poly->p[0].rgbc.rgbc = scene_render.colors[shade] | 0x34000000;
        poly->p[0].xy.xy = screens[vertex_idx0];
        poly->p[0].uv_attr = scene_face_workspace.texture[0].packed;
        shade = scene_vertex_span(&color_table, vertex_idx1, 1)->shade;
        poly->p[1].rgbc.rgbc = scene_render.colors[shade];
        poly->p[1].xy.xy = screens[vertex_idx1];
        poly->p[1].uv_attr = scene_face_workspace.texture[1].packed;
        shade = scene_vertex_span(&color_table, vertex_idx2, 1)->shade;
        poly->p[2].rgbc.rgbc = scene_render.colors[shade];
        poly->p[2].xy.xy = screens[vertex_idx2];
        poly->p[2].uv_attr = scene_face_workspace.texture[2].vertex.uv.uv;
        commands[11] = 0xE2000000;
        cursor = packet + 48;
        scene_packet_emission.cursor = cursor;
        *ordering_tag = gpu_packet_link((uintptr)packet);
    }

    count = group->quad_count_le;
    for (item = 0; item != count; ++item, face_offset += 24)
    {
        const SCENE_QUAD *face = (const SCENE_QUAD *)scene_face_record(&faces, face_offset, 1);
        uint32 flags = face->header.flags_le;
        uint32 indices01 = face->index_pairs_le[0];
        uint32 indices23 = face->index_pairs_le[1];
        uint32 vertex_idx0 = indices01 & 0xFFFF;
        uint32 vertex_idx1 = indices01 >> 16;
        uint32 vertex_idx2 = indices23 & 0xFFFF;
        uint32 vertex_idx3 = indices23 >> 16;
        sint32 depth;
        sint32 candidate;
        sint32 bucket;
        uint32 *ordering_tag;
        uint8 *packet;
        uint32 shade;

        scene_face_workspace.flags = flags;
        scene_face_workspace.texture[0].packed = face->header.uv0_le;
        scene_face_workspace.texture[1].packed = face->header.uv1_le;
        scene_face_workspace.texture[2].packed = face->uv23_le;
        scene_face_workspace.vertices.pairs[0] = indices01;
        scene_face_workspace.vertices.pairs[1] = indices23;
        if ((flags & 4) == 0)
        {
            sint32 clip012 = NormalClip(screens[vertex_idx0], screens[vertex_idx1], screens[vertex_idx2]);
            xport_gte_write_data(13, screens[vertex_idx3]);
            if (clip012 < 0 && NormalClip(screens[vertex_idx0], screens[vertex_idx3], screens[vertex_idx2]) > 0)
                continue;
        }
        depth = depths[vertex_idx0].coord[2];
        candidate = depths[vertex_idx1].coord[2];
        if (candidate > depth)
            depth = candidate;
        candidate = depths[vertex_idx2].coord[2];
        if (candidate > depth)
            depth = candidate;
        candidate = depths[vertex_idx3].coord[2];
        if (candidate > depth)
            depth = candidate;
        bucket = scene_render_depth_bucket(depth);
        XASSERT(bucket >= 0 && bucket < 1300);

        ordering_tag = (ordering_table + bucket);
        if ((sint64)(cursor - context->packet_storage) + 60 >= packet_queue.limit_offset)
            cursor = packet_queue_reserve(cursor, 60);
        packet = cursor;
        XASSERT(context->packet_bytes >= 60 && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - 60);

        uint32 *commands = (uint32 *)packet;
        /* The mode command precedes the Gouraud payload and occupies its unused tag */
        POLY_GT4 *poly = (POLY_GT4 *)(commands + 1);
        commands[0] = *ordering_tag | 0x0E000000;
        commands[1] = road_texture_windows[(flags & 0xFF) >> 4];
        shade = scene_vertex_span(&color_table, vertex_idx0, 1)->shade;
        poly->p[0].rgbc.rgbc = scene_render.colors[shade] | 0x3C000000;
        poly->p[0].xy.xy = screens[vertex_idx0];
        poly->p[0].uv_attr = scene_face_workspace.texture[0].packed;
        shade = scene_vertex_span(&color_table, vertex_idx1, 1)->shade;
        poly->p[1].rgbc.rgbc = scene_render.colors[shade];
        poly->p[1].xy.xy = screens[vertex_idx1];
        poly->p[1].uv_attr = scene_face_workspace.texture[1].packed;
        shade = scene_vertex_span(&color_table, vertex_idx3, 1)->shade;
        poly->p[2].rgbc.rgbc = scene_render.colors[shade];
        poly->p[2].xy.xy = screens[vertex_idx3];
        poly->p[2].uv_attr = scene_face_workspace.texture[2].packed >> 16;
        shade = scene_vertex_span(&color_table, vertex_idx2, 1)->shade;
        poly->p[3].rgbc.rgbc = scene_render.colors[shade];
        poly->p[3].xy.xy = screens[vertex_idx2];
        poly->p[3].uv_attr = scene_face_workspace.texture[2].packed;
        commands[14] = 0xE2000000;
        cursor = packet + 60;
        scene_packet_emission.cursor = cursor;
        *ordering_tag = gpu_packet_link((uintptr)packet);
    }
    context->packet_cursor = cursor;
    return;
}

static void emit_road_quads(SCENE_RESOURCE *object, uint32 group_index, int reject_common_clip)
{
    RENDER_VERTEX textured_vertices[ROAD_TEXTURED_VERTEX_COUNT] = {0};
    const SCENE_FACE_GROUP *group = scene_face_group(&object->face_groups, group_index);
    uint32 count = group->quad_count_le;
    SCENE_FACE_PAYLOAD faces = object->low_faces;
    uint32 face_offset = group->packet_offset_le;
    RENDER_CONTEXT *context = cur_render_context;
    uint32 *ordering_table = context->cur_ot_addr;
    uint8 *cursor = context->packet_cursor;
    SCENE_VERTEX_BUFFER vertex_buffer = object->vertex_buffer;
    PROJECTED_VERTEX *depths = projected_workspace.records;
    uint32 *screens = projected_workspace.screens;
    uint8 *clips = projected_workspace.clips;
    uint32 item;

    scene_packet_emission.cursor = cursor;
    scene_render.shade_vertices = vertex_buffer;
    scene_render.source_vertices = vertex_buffer;
    for (item = 0; item != count; ++item, face_offset += 24)
    {
        const SCENE_QUAD *face = (const SCENE_QUAD *)scene_face_record(&faces, face_offset, 1);
        uint32 indices01 = face->index_pairs_le[0];
        uint32 indices23 = face->index_pairs_le[1];
        uint32 indices[4];
        uint32 index;
        uint32 clip = 0x0F;
        sint32 depth;
        sint32 bucket;
        uint32 *ordering_tag;

        indices[0] = indices01 & 0xFFFF;
        indices[1] = indices01 >> 16;
        indices[2] = indices23 & 0xFFFF;
        indices[3] = indices23 >> 16;
        scene_face_workspace.vertices.pairs[0] = indices01;
        scene_face_workspace.vertices.pairs[1] = indices23;
        for (index = 0; index != 4; ++index)
        {
            clip &= clips[indices[index]];
        }
        if (reject_common_clip && clip != 0)
            continue;
        scene_face_workspace.flags = face->header.flags_le;
        scene_face_workspace.texture[0].packed = face->header.uv0_le;
        scene_face_workspace.texture[1].packed = face->header.uv1_le;
        scene_face_workspace.texture[2].packed = face->uv23_le;
        depth = depths[indices[0]].coord[2];
        for (index = 1; index != 4; ++index)
        {
            sint32 candidate = depths[indices[index]].coord[2];
            if (candidate > depth)
                depth = candidate;
        }
        if (depth <= -(ROAD_DEPTH_BAND_COUNT * ROAD_DEPTH_BAND_STEP))
            continue;
        if (depth >= 4096)
        {
            uint32 flags = (uint16)(scene_face_workspace.flags >> 16);
            uint8 *packet;
            uint32 shade;

            scene_face_workspace.texture[0].vertex.attribute = road_clut_word(flags >> 2 & 0x0C);
            scene_face_workspace.texture[1].vertex.attribute = scene_render.road_texture_page;
            if ((sint64)(cursor - context->packet_storage) + 52 >= packet_queue.limit_offset)
                cursor = packet_queue_reserve(cursor, 52);
            bucket = road_gte_bucket(depth);
            XASSERT(bucket >= 0 && bucket < 1300);

            ordering_tag = (ordering_table + bucket);
            packet = cursor;
            XASSERT(context->packet_bytes >= sizeof(POLY_GT4) && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - sizeof(POLY_GT4));

            POLY_GT4 *poly = (POLY_GT4 *)packet;
            poly->tag = *ordering_tag | 0x0C000000;
            shade = scene_vertex_span(&vertex_buffer, indices[0], 1)->shade;
            poly->p[0].rgbc.rgbc = scene_render.colors[shade] | 0x3C000000;
            poly->p[0].xy.xy = screens[indices[0]];
            poly->p[0].uv_attr = scene_face_workspace.texture[0].packed;
            shade = scene_vertex_span(&vertex_buffer, indices[1], 1)->shade;
            poly->p[1].rgbc.rgbc = scene_render.colors[shade];
            poly->p[1].xy.xy = screens[indices[1]];
            poly->p[1].uv_attr = scene_face_workspace.texture[1].packed;
            shade = scene_vertex_span(&vertex_buffer, indices[3], 1)->shade;
            poly->p[2].rgbc.rgbc = scene_render.colors[shade];
            poly->p[2].xy.xy = screens[indices[3]];
            poly->p[2].uv_attr = scene_face_workspace.texture[2].vertex.attribute;
            shade = scene_vertex_span(&vertex_buffer, indices[2], 1)->shade;
            poly->p[3].rgbc.rgbc = scene_render.colors[shade];
            poly->p[3].xy.xy = screens[indices[2]];
            poly->p[3].uv_attr = scene_face_workspace.texture[2].vertex.uv.uv;
            cursor = packet + 52;
            scene_packet_emission.cursor = cursor;
            *ordering_tag = gpu_packet_link((uintptr)packet);
        }
        else
        {
            RENDER_VERTEX vertices[18];
            VEC3 edge_step[2];
            sint16 shade_step[2];
            uint32 flags = (uint16)(scene_face_workspace.flags >> 16);
            uint32 pattern_index = flags & 0x0F;
            uint32 pattern = road_subdivision_patterns[pattern_index];
            uint32 segment_count = pattern >> 28;
            uint32 texture_pattern = road_texture_patterns[pattern_index];
            uint32 texture_group = flags >> 2 & 0x0C;
            uint32 depth_band = road_depth_bands[((uint32)(depth < 0 ? -depth : depth)) / ROAD_DEPTH_BAND_STEP];
            uint32 original_slots[4];
            uint32 step = road_subdivision_steps[segment_count];
            uint32 edge_idx;
            uint32 vertex_offset;
            uint32 pattern_shift = 0;

            memset(vertices, 0, sizeof(vertices));
            original_slots[0] = 0;
            original_slots[1] = 2 * segment_count;
            original_slots[2] = 2 * segment_count + 1;
            original_slots[3] = 1;
            bucket = road_gte_bucket(depth);
            XASSERT(bucket >= 0 && bucket < 1300);

            ordering_tag = (ordering_table + bucket);
            for (index = 0; index != 4; ++index)
            {
                RENDER_VERTEX *vertex = &vertices[original_slots[index]];
                uint32 shade;
                uint32 depth_clip;

                road_gte_transform(scene_vertex_span(&vertex_buffer, indices[index], 1), vertex);
                shade = scene_vertex_span(&vertex_buffer, indices[index], 1)->shade;
                vertex->shade = shade;
                vertex->color_clip = scene_render.colors[shade] & 0xFFFFFF;
                if (vertex->z > 204799)
                    depth_clip = 1 << 5;
                else if (vertex->z > 51199)
                    depth_clip = 1 << 6;
                else
                    depth_clip = 1 << 7;
                vertex->color_clip |= (clips[indices[index]] | depth_clip) << 24;
            }
            for (edge_idx = 0; edge_idx != 2; ++edge_idx)
            {
                RENDER_VERTEX *start = &vertices[edge_idx];
                RENDER_VERTEX *end = &vertices[2 * segment_count + edge_idx];

                edge_step[edge_idx].x = fixed_asr((end->x - (uint32)start->x) * step, 12);
                edge_step[edge_idx].y = fixed_asr((end->y - (uint32)start->y) * step, 12);
                edge_step[edge_idx].z = fixed_asr((end->z - (uint32)start->z) * step, 12);
                shade_step[edge_idx] = (sint16)fixed_asr((end->shade - (uint32)start->shade) * step, 12);
            }
            for (vertex_offset = 2; vertex_offset < 2 * segment_count; vertex_offset += 2)
            {
                for (edge_idx = 0; edge_idx != 2; ++edge_idx)
                {
                    RENDER_VERTEX *previous = &vertices[vertex_offset - 2 + edge_idx];
                    RENDER_VERTEX *vertex = &vertices[vertex_offset + edge_idx];
                    uint32 shade;

                    vertex->x = previous->x + edge_step[edge_idx].x;
                    vertex->y = previous->y + edge_step[edge_idx].y;
                    vertex->z = previous->z + edge_step[edge_idx].z;
                    vertex->screen = road_gte_project(vertex->x >> 5, vertex->y >> 5, vertex->z >> 5);
                    vertex->shade = previous->shade + shade_step[edge_idx];
                    shade = (uint8)vertex->shade;
                    vertex->color_clip = scene_render.colors[shade] & 0xFFFFFF | (uint32)classify_projected(vertex->z, vertex->screen, 102399) << 24;
                }
            }
            scene_packet_emission.chain_head = (*ordering_tag);
            for (vertex_offset = 0; vertex_offset < 2 * segment_count; vertex_offset += 2)
            {
                if ((pattern >> pattern_shift & 3u) != 0)
                {
                    ROAD_FLAT_VERTEX flat_vertices[ROAD_FLAT_VERTEX_COUNT];
                    uint32 color = road_subdivision_side_color;

                    for (edge_idx = 0; edge_idx != 2; ++edge_idx)
                    {
                        RENDER_VERTEX *source = &vertices[vertex_offset + edge_idx];
                        ROAD_FLAT_VERTEX *near_vertex = &flat_vertices[edge_idx];
                        ROAD_FLAT_VERTEX *far_vertex = &flat_vertices[edge_idx + 2];
                        sint32 x = source->x + (edge_step[edge_idx].x >> 6);
                        sint32 y = source->y + (edge_step[edge_idx].y >> 6);
                        sint32 z = source->z + (edge_step[edge_idx].z >> 6);

                        near_vertex->x = x;
                        near_vertex->y = y;
                        near_vertex->z = z;
                        far_vertex->x = x + (edge_step[edge_idx].x >> 5);
                        far_vertex->y = y + (edge_step[edge_idx].y >> 5);
                        far_vertex->z = z + (edge_step[edge_idx].z >> 5);
                    }
                    render_road_flat_projection(flat_vertices);
                    render_flat_quad(flat_vertices, depth, color);
                }
                if ((pattern >> (pattern_shift + 2) & 3u) != 0)
                {
                    ROAD_FLAT_VERTEX flat_vertices[ROAD_FLAT_VERTEX_COUNT];
                    uint32 color = road_subdivision_side_color;

                    for (edge_idx = 0; edge_idx != 2; ++edge_idx)
                    {
                        RENDER_VERTEX *source = &vertices[vertex_offset + 2 + edge_idx];
                        ROAD_FLAT_VERTEX *far_vertex = &flat_vertices[edge_idx + 2];
                        ROAD_FLAT_VERTEX *near_vertex = &flat_vertices[edge_idx];
                        sint32 x = source->x - (edge_step[edge_idx].x >> 6);
                        sint32 y = source->y - (edge_step[edge_idx].y >> 6);
                        sint32 z = source->z - (edge_step[edge_idx].z >> 6);

                        far_vertex->x = x;
                        far_vertex->y = y;
                        far_vertex->z = z;
                        near_vertex->x = x - (edge_step[edge_idx].x >> 5);
                        near_vertex->y = y - (edge_step[edge_idx].y >> 5);
                        near_vertex->z = z - (edge_step[edge_idx].z >> 5);
                    }
                    render_road_flat_projection(flat_vertices);
                    render_flat_quad(flat_vertices, depth, color);
                }
                pattern_shift += 4;
            }
            pattern_shift = 0;
            for (vertex_offset = 0; vertex_offset < 2 * segment_count; vertex_offset += 2)
            {
                uint32 clut_code = texture_pattern >> (pattern_shift + 2) & 3u;
                uint32 quad_vertex_idx;

                for (quad_vertex_idx = 0; quad_vertex_idx != 4; ++quad_vertex_idx)
                {
                    const RENDER_VERTEX *vertex = &vertices[vertex_offset + quad_vertex_idx];
                    RENDER_VERTEX *textured_vertex = &textured_vertices[quad_vertex_idx];

                    textured_vertex->x = vertex->x;
                    textured_vertex->y = vertex->y;
                    textured_vertex->z = vertex->z;
                    textured_vertex->reserved = vertex->reserved;
                    textured_vertex->uv = road_subdivision_uv_word(texture_pattern >> pattern_shift & 3u, depth_band, quad_vertex_idx);
                    textured_vertex->shade = vertex->shade;
                    textured_vertex->screen = vertex->screen;
                    textured_vertex->color_clip = vertex->color_clip;
                }
                scene_face_workspace.clut_bits = (uint32)road_clut_word(clut_code + 1 + texture_group) << 16;
                scene_face_workspace.page_bits = (uint32)scene_render.road_texture_page << 16;
                render_subdivide_road_quad(textured_vertices, 4, 0x01030200, 5);
                pattern_shift += 5;
            }
            *ordering_tag = scene_packet_emission.chain_head;
            cursor = scene_packet_emission.cursor;
        }
    }
    context->packet_cursor = cursor;
    return;
}

static void draw_culled_road_quads(SCENE_RESOURCE *object, uint32 group_index)
{
    RENDER_VERTEX textured_vertices[ROAD_TEXTURED_VERTEX_COUNT] = {0};
    const SCENE_FACE_GROUP *group = scene_face_group(&object->face_groups, group_index);
    uint32 count = group->quad_count_le;
    SCENE_FACE_PAYLOAD faces = object->low_faces;
    uint32 face_offset = group->packet_offset_le;
    RENDER_CONTEXT *context = cur_render_context;
    uint32 *ordering_table = context->cur_ot_addr;
    uint8 *cursor = context->packet_cursor;
    SCENE_VERTEX_BUFFER vertex_buffer = object->vertex_buffer;
    PROJECTED_VERTEX *depths = projected_workspace.records;
    uint32 *screens = projected_workspace.screens;
    uint8 *clips = projected_workspace.clips;
    uint32 item;

    scene_packet_emission.cursor = cursor;
    scene_render.shade_vertices = vertex_buffer;
    scene_render.source_vertices = vertex_buffer;
    FUNCTION_MARKER(0x8006E474, "RASHCDG.BIN");
    for (item = 0; item != count; ++item, face_offset += 24)
    {
        const SCENE_QUAD *face = (const SCENE_QUAD *)scene_face_record(&faces, face_offset, 1);
        uint32 indices01 = face->index_pairs_le[0];
        uint32 indices23 = face->index_pairs_le[1];
        uint32 indices[4];
        uint32 index;
        uint32 clip = 0x0F;
        sint32 depth;
        sint32 bucket;
        uint32 *ordering_tag;

        indices[0] = indices01 & 0xFFFF;
        indices[1] = indices01 >> 16;
        indices[2] = indices23 & 0xFFFF;
        indices[3] = indices23 >> 16;
        scene_face_workspace.vertices.pairs[0] = indices01;
        scene_face_workspace.vertices.pairs[1] = indices23;
        for (index = 0; index != 4; ++index)
        {
            clip &= clips[indices[index]];
        }
        if (clip != 0)
            continue;
        scene_face_workspace.flags = face->header.flags_le;
        scene_face_workspace.texture[0].packed = face->header.uv0_le;
        scene_face_workspace.texture[1].packed = face->header.uv1_le;
        scene_face_workspace.texture[2].packed = face->uv23_le;
        depth = depths[indices[0]].coord[2];
        for (index = 1; index != 4; ++index)
        {
            sint32 candidate = depths[indices[index]].coord[2];
            if (candidate > depth)
                depth = candidate;
        }
        if (depth <= -(ROAD_DEPTH_BAND_COUNT * ROAD_DEPTH_BAND_STEP))
            continue;
        if (depth >= 4096)
        {
            uint32 flags = (uint16)(scene_face_workspace.flags >> 16);
            uint8 *packet;
            uint32 shade;

            scene_face_workspace.texture[0].vertex.attribute = road_clut_word(flags >> 2 & 0x0C);
            scene_face_workspace.texture[1].vertex.attribute = scene_render.road_texture_page;
            if ((sint64)(cursor - context->packet_storage) + 52 >= packet_queue.limit_offset)
                cursor = packet_queue_reserve(cursor, 52);
            bucket = road_gte_bucket(depth);
            XASSERT(bucket >= 0 && bucket < 1300);

            ordering_tag = (ordering_table + bucket);
            packet = cursor;
            XASSERT(context->packet_bytes >= sizeof(POLY_GT4) && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - sizeof(POLY_GT4));

            POLY_GT4 *poly = (POLY_GT4 *)packet;
            poly->tag = *ordering_tag | 0x0C000000;
            shade = scene_vertex_span(&vertex_buffer, indices[0], 1)->shade;
            poly->p[0].rgbc.rgbc = scene_render.colors[shade] | 0x3C000000;
            poly->p[0].xy.xy = screens[indices[0]];
            poly->p[0].uv_attr = scene_face_workspace.texture[0].packed;
            shade = scene_vertex_span(&vertex_buffer, indices[1], 1)->shade;
            poly->p[1].rgbc.rgbc = scene_render.colors[shade];
            poly->p[1].xy.xy = screens[indices[1]];
            poly->p[1].uv_attr = scene_face_workspace.texture[1].packed;
            shade = scene_vertex_span(&vertex_buffer, indices[3], 1)->shade;
            poly->p[2].rgbc.rgbc = scene_render.colors[shade];
            poly->p[2].xy.xy = screens[indices[3]];
            poly->p[2].uv_attr = scene_face_workspace.texture[2].vertex.attribute;
            shade = scene_vertex_span(&vertex_buffer, indices[2], 1)->shade;
            poly->p[3].rgbc.rgbc = scene_render.colors[shade];
            poly->p[3].xy.xy = screens[indices[2]];
            poly->p[3].uv_attr = scene_face_workspace.texture[2].vertex.uv.uv;
            cursor = packet + 52;
            scene_packet_emission.cursor = cursor;
            *ordering_tag = gpu_packet_link((uintptr)packet);
        }
        else
        {
            RENDER_VERTEX vertices[18];
            VEC3 edge_step[2];
            sint16 shade_step[2];
            uint32 flags = (uint16)(scene_face_workspace.flags >> 16);
            uint32 pattern_index = flags & 0x0F;
            uint32 pattern = road_subdivision_patterns[pattern_index];
            uint32 segment_count = pattern >> 28;
            uint32 texture_pattern = road_texture_patterns[pattern_index];
            uint32 texture_group = flags >> 2 & 0x0C;
            uint32 depth_band = road_depth_bands[((uint32)(depth < 0 ? -depth : depth)) / ROAD_DEPTH_BAND_STEP];
            uint32 original_slots[4];
            uint32 step = road_subdivision_steps[segment_count];
            uint32 edge_idx;
            uint32 vertex_offset;
            uint32 pattern_shift = 0;

            memset(vertices, 0, sizeof(vertices));
            original_slots[0] = 0;
            original_slots[1] = 2 * segment_count;
            original_slots[2] = 2 * segment_count + 1;
            original_slots[3] = 1;
            bucket = road_gte_bucket(depth);
            XASSERT(bucket >= 0 && bucket < 1300);

            ordering_tag = (ordering_table + bucket);
            for (index = 0; index != 4; ++index)
            {
                RENDER_VERTEX *vertex = &vertices[original_slots[index]];
                uint32 shade;
                uint32 depth_clip;

                road_gte_transform(scene_vertex_span(&vertex_buffer, indices[index], 1), vertex);
                shade = scene_vertex_span(&vertex_buffer, indices[index], 1)->shade;
                vertex->shade = shade;
                vertex->color_clip = scene_render.colors[shade] & 0xFFFFFF;
                if (vertex->z > 204799)
                    depth_clip = 1 << 5;
                else if (vertex->z > 51199)
                    depth_clip = 1 << 6;
                else
                    depth_clip = 1 << 7;
                vertex->color_clip |= (clips[indices[index]] | depth_clip) << 24;
            }
            for (edge_idx = 0; edge_idx != 2; ++edge_idx)
            {
                RENDER_VERTEX *start = &vertices[edge_idx];
                RENDER_VERTEX *end = &vertices[2 * segment_count + edge_idx];

                edge_step[edge_idx].x = fixed_asr((end->x - (uint32)start->x) * step, 12);
                edge_step[edge_idx].y = fixed_asr((end->y - (uint32)start->y) * step, 12);
                edge_step[edge_idx].z = fixed_asr((end->z - (uint32)start->z) * step, 12);
                shade_step[edge_idx] = (sint16)fixed_asr((end->shade - (uint32)start->shade) * step, 12);
            }
            for (vertex_offset = 2; vertex_offset < 2 * segment_count; vertex_offset += 2)
            {
                for (edge_idx = 0; edge_idx != 2; ++edge_idx)
                {
                    RENDER_VERTEX *previous = &vertices[vertex_offset - 2 + edge_idx];
                    RENDER_VERTEX *vertex = &vertices[vertex_offset + edge_idx];
                    uint32 shade;

                    vertex->x = previous->x + edge_step[edge_idx].x;
                    vertex->y = previous->y + edge_step[edge_idx].y;
                    vertex->z = previous->z + edge_step[edge_idx].z;
                    vertex->screen = road_gte_project(vertex->x >> 5, vertex->y >> 5, vertex->z >> 5);
                    vertex->shade = previous->shade + shade_step[edge_idx];
                    shade = (uint8)vertex->shade;
                    vertex->color_clip = scene_render.colors[shade] & 0xFFFFFF | (uint32)classify_projected(vertex->z, vertex->screen, 102399) << 24;
                }
            }
            scene_packet_emission.chain_head = (*ordering_tag);
            for (vertex_offset = 0; vertex_offset < 2 * segment_count; vertex_offset += 2)
            {
                if ((pattern >> pattern_shift & 3u) != 0)
                {
                    ROAD_FLAT_VERTEX flat_vertices[ROAD_FLAT_VERTEX_COUNT];
                    uint32 color = road_subdivision_side_color;

                    for (edge_idx = 0; edge_idx != 2; ++edge_idx)
                    {
                        RENDER_VERTEX *source = &vertices[vertex_offset + edge_idx];
                        ROAD_FLAT_VERTEX *near_vertex = &flat_vertices[edge_idx];
                        ROAD_FLAT_VERTEX *far_vertex = &flat_vertices[edge_idx + 2];
                        sint32 x = source->x + (edge_step[edge_idx].x >> 6);
                        sint32 y = source->y + (edge_step[edge_idx].y >> 6);
                        sint32 z = source->z + (edge_step[edge_idx].z >> 6);

                        near_vertex->x = x;
                        near_vertex->y = y;
                        near_vertex->z = z;
                        far_vertex->x = x + (edge_step[edge_idx].x >> 5);
                        far_vertex->y = y + (edge_step[edge_idx].y >> 5);
                        far_vertex->z = z + (edge_step[edge_idx].z >> 5);
                    }
                    render_road_flat_projection(flat_vertices);
                    render_flat_quad(flat_vertices, depth, color);
                }
                if ((pattern >> (pattern_shift + 2) & 3u) != 0)
                {
                    ROAD_FLAT_VERTEX flat_vertices[ROAD_FLAT_VERTEX_COUNT];
                    uint32 color = road_subdivision_side_color;

                    for (edge_idx = 0; edge_idx != 2; ++edge_idx)
                    {
                        RENDER_VERTEX *source = &vertices[vertex_offset + 2 + edge_idx];
                        ROAD_FLAT_VERTEX *far_vertex = &flat_vertices[edge_idx + 2];
                        ROAD_FLAT_VERTEX *near_vertex = &flat_vertices[edge_idx];
                        sint32 x = source->x - (edge_step[edge_idx].x >> 6);
                        sint32 y = source->y - (edge_step[edge_idx].y >> 6);
                        sint32 z = source->z - (edge_step[edge_idx].z >> 6);

                        far_vertex->x = x;
                        far_vertex->y = y;
                        far_vertex->z = z;
                        near_vertex->x = x - (edge_step[edge_idx].x >> 5);
                        near_vertex->y = y - (edge_step[edge_idx].y >> 5);
                        near_vertex->z = z - (edge_step[edge_idx].z >> 5);
                    }
                    render_road_flat_projection(flat_vertices);
                    render_flat_quad(flat_vertices, depth, color);
                }
                pattern_shift += 4;
            }
            pattern_shift = 0;
            for (vertex_offset = 0; vertex_offset < 2 * segment_count; vertex_offset += 2)
            {
                uint32 clut_code = texture_pattern >> (pattern_shift + 2) & 3u;
                uint32 quad_vertex_idx;

                for (quad_vertex_idx = 0; quad_vertex_idx != 4; ++quad_vertex_idx)
                {
                    const RENDER_VERTEX *vertex = &vertices[vertex_offset + quad_vertex_idx];
                    RENDER_VERTEX *textured_vertex = &textured_vertices[quad_vertex_idx];

                    textured_vertex->x = vertex->x;
                    textured_vertex->y = vertex->y;
                    textured_vertex->z = vertex->z;
                    textured_vertex->reserved = vertex->reserved;
                    textured_vertex->uv = road_subdivision_uv_word(texture_pattern >> pattern_shift & 3u, depth_band, quad_vertex_idx);
                    textured_vertex->shade = vertex->shade;
                    textured_vertex->screen = vertex->screen;
                    textured_vertex->color_clip = vertex->color_clip;
                }
                scene_face_workspace.clut_bits = (uint32)road_clut_word(clut_code + 1 + texture_group) << 16;
                scene_face_workspace.page_bits = (uint32)scene_render.road_texture_page << 16;
                render_subdivide_road_quad(textured_vertices, 4, 0x01030200, 5);
                pattern_shift += 5;
            }
            *ordering_tag = scene_packet_emission.chain_head;
            cursor = scene_packet_emission.cursor;
        }
    }
    context->packet_cursor = cursor;
    return;
}

static void draw_road_quads(SCENE_RESOURCE *object, uint32 group_index)
{
    FUNCTION_MARKER(0x8006F5D0, "RASHCDG.BIN");
    emit_road_quads(object, group_index, 0);
}

static uint32 draw_groups(SCENE_RESOURCE *object)
{
    uint32 group;
    sint32 end;
    uint32 shift = 0;
    RACE_CHECKER *checker;

    FUNCTION_MARKER(0x80068FCC, "RASHCDG.BIN");
    prepare_gte_draw();
    group = 0;
    if (object->model->base_group_count_le != 0)
    {
        do
        {
            draw_culled_textured_faces(object, group);
            ++group;
        } while ((sint32)group < object->model->base_group_count_le);
    }
    group = object->model->base_group_count_le;
    end = group + object->model->road_group_count_le;
    checker = race_layout.selected_checker;
    if (checker && checker->resource_id == object->loaded_id)
    {
        if ((object->group_flags >> (4 * checker->row & 31) & 0x0Fu & 2u) != 0)
            draw_checker(object, checker);
    }
    for (; (sint32)group < end; ++group, shift += 4)
    {
        uint32 mode = object->group_flags >> (shift & 31) & 0x0Fu;

        if ((mode & 1) == 0)
            continue;
        if ((mode & 2) != 0)
        {
            if ((mode & 4) != 0)
            {
                draw_culled_road_quads(object, group + 2 * object->model->road_group_count_le);
                draw_culled_shaded_faces(object, group + object->model->road_group_count_le);
            }
            else
            {
                draw_road_quads(object, group + 2 * object->model->road_group_count_le);
                draw_shaded_faces(object, group + object->model->road_group_count_le);
            }
        }
        else if ((mode & 4) != 0)
            draw_culled_textured_faces(object, group);
        else
            draw_textured_faces(object, group);
    }
    return 0;
}

static void draw_checker(SCENE_RESOURCE *object, RACE_CHECKER *checker)
{
    RENDER_VERTEX textured_vertices[ROAD_TEXTURED_VERTEX_COUNT] = {0};
    const SCENE_MODEL_HEADER *descriptor = object->model;
    uint32 row_count = descriptor->road_group_count_le;
    uint32 row = checker->row;
    const SCENE_FACE_GROUP *group;
    uint32 quad_count;
    uint32 quad;
    const SCENE_QUAD *face;
    RENDER_CONTEXT *context = cur_render_context;
    uint32 *ordering_table = context->cur_ot_addr;
    uint8 *cursor = context->packet_cursor;
    uint8 *clips = projected_workspace.clips;
    uint32 *screens = projected_workspace.screens;
    PROJECTED_VERTEX *depths = projected_workspace.records;
    uint32 indices[4];
    uint32 index;
    const RESOURCE_TEXTURE_PLACEMENT *texture;
    uint32 texture_x;
    sint32 depth;
    sint32 bucket;
    uint32 *slot;

    FUNCTION_MARKER(0x800706A4, "RASHCDG.BIN");
    XASSERT(row_count != 0);
    if (!row_count)
        return;
    if (row >= row_count)
    {
        row = row_count - 1;
        checker->row = row;
    }
    group = scene_face_group(&object->face_groups, row + 2 * row_count + descriptor->base_group_count_le);
    quad_count = group->quad_count_le;
    XASSERT(quad_count != 0);
    if (!quad_count)
        return;
    quad = checker->quad;
    if (quad >= quad_count)
    {
        quad = quad_count - 1;
        checker->quad = quad;
    }
    face = (const SCENE_QUAD *)scene_face_record(&object->low_faces, group->packet_offset_le + 24 * quad, 1);
    scene_render.shade_vertices = object->vertex_buffer;
    scene_render.source_vertices = object->vertex_buffer;
    scene_packet_emission.cursor = cursor;
    scene_face_workspace.vertices.pairs[0] = face->index_pairs_le[0];
    scene_face_workspace.vertices.pairs[1] = face->index_pairs_le[1];
    for (index = 0; index != 4; ++index)
    {
        indices[index] = scene_face_workspace.vertices.indices[index];
    }
    if ((clips[indices[0]] & clips[indices[1]] & clips[indices[2]] & clips[indices[3]] & 0x0Fu) != 0)
        return;

    scene_face_workspace.flags = face->header.flags_le;
    scene_face_workspace.texture[0].packed = face->header.uv0_le;
    scene_face_workspace.texture[1].packed = face->header.uv1_le;
    scene_face_workspace.texture[2].packed = face->uv23_le;
    texture = resource_texture_layout(cur_session->player_count);
    texture_x = texture[21].v + ((texture[21].page_flags & 0x10u) << 4);
    scene_face_workspace.texture[0].vertex.attribute = (uint16)(texture_x << 6 | (texture[21].page_flags & 0x0Fu) << 2 | 1);
    scene_face_workspace.texture[0].vertex.uv.u = 32;
    scene_face_workspace.texture[1].vertex.attribute = (uint16)((texture_x & 0x100) >> 4 | texture[21].page_flags & 0x0F);
    scene_face_workspace.texture[1].vertex.uv.u = 63;
    scene_face_workspace.texture[0].vertex.uv.v = (uint8)(texture_x + 2);
    scene_face_workspace.texture[2].vertex.uv.u = 63;
    scene_face_workspace.texture[1].vertex.uv.v = (uint8)(texture_x + 2);
    scene_face_workspace.texture[2].uv_pair[1].u = 32;
    scene_face_workspace.texture[2].vertex.uv.v = (uint8)(texture_x + 34);
    scene_face_workspace.flags = scene_face_workspace.flags & 0xFFFF | (uint32)(uint16)3 << 16;
    scene_face_workspace.texture[2].uv_pair[1].v = (uint8)(texture_x + 34);

    depth = depths[indices[0]].coord[2];
    if (depth >= 4096)
    {
        uint8 *packet;

        if ((sint64)(cursor - context->packet_storage) + 52 >= packet_queue.limit_offset)
            cursor = packet_queue_reserve(cursor, 52);
        bucket = scene_render_depth_bucket(depth);
        XASSERT(bucket >= 0 && bucket < 1300);

        slot = ordering_table + bucket;
        packet = cursor;
        XASSERT(context->packet_bytes >= sizeof(POLY_GT4) && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - sizeof(POLY_GT4));

        POLY_GT4 *poly = (POLY_GT4 *)packet;
        poly->tag = *slot | 0x0C000000;
        for (index = 0; index != 4; ++index)
        {
            static const uint8 packet_order[4] = {0, 1, 3, 2};
            uint32 vertex = indices[packet_order[index]];
            uint32 shade = scene_vertex_span(&scene_render.shade_vertices, vertex, 1)->shade;
            uint32 color = scene_render.colors[shade] & 0xFFFFFF;

            if (index == 0)
                color |= 0x3C000000;
            poly->p[index].rgbc.rgbc = color;
            poly->p[index].xy.xy = screens[vertex];
            poly->p[index].uv_attr = index < 2 ? scene_face_workspace.texture[index].packed : (index == 2 ? scene_face_workspace.texture[2].vertex.attribute : scene_face_workspace.texture[2].vertex.uv.uv);
        }
        cursor = packet + 52;
        scene_packet_emission.cursor = cursor;
        *slot = gpu_packet_link((uintptr)packet);
    }
    else
    {
        MATRIX matrix;

        for (index = 1; index != 4; ++index)
        {
            sint32 candidate = depths[indices[index]].coord[2];
            if (candidate > depth)
                depth = candidate;
        }
        bucket = scene_render_depth_bucket(depth);
        XASSERT(bucket >= 0 && bucket < 1300);

        slot = ordering_table + bucket;
        ReadRotMatrix(&matrix);
        for (index = 0; index != 4; ++index)
        {
            RENDER_VERTEX *record = &textured_vertices[index];
            const SCENE_VERTEX *source = scene_vertex_span(&scene_render.source_vertices, indices[index], 1);
            sint32 x = (sint32)((matrix.m[0][0] * (sint16)source->x_le + (sint64)matrix.m[0][1] * (sint16)source->y_le + matrix.m[0][2] * (sint16)source->z_le) >> 12);
            sint32 y = (sint32)((matrix.m[1][0] * (sint16)source->x_le + (sint64)matrix.m[1][1] * (sint16)source->y_le + matrix.m[1][2] * (sint16)source->z_le) >> 12);
            sint32 z = (sint32)((matrix.m[2][0] * (sint16)source->x_le + (sint64)matrix.m[2][1] * (sint16)source->y_le + matrix.m[2][2] * (sint16)source->z_le) >> 12);
            uint32 shade = scene_vertex_span(&scene_render.shade_vertices, indices[index], 1)->shade;
            uint32 clip;

            x = (x + (uint32)matrix.t[0]) << 8;
            y = (y + (uint32)matrix.t[1]) << 8;
            z = (z + (uint32)matrix.t[2]) << 8;
            record->x = x;
            record->y = y;
            record->z = z;
            record->uv = (index < 3 ? scene_face_workspace.texture[index].vertex.uv.uv : scene_face_workspace.vertices.indices[0]);
            record->shade = shade;
            record->screen = project_translation(x >> 5, y >> 5, z >> 5);
            record->color_clip = record->color_clip & 0xFF000000 | scene_render.colors[shade] & 0xFFFFFF;
            if (z > 204799)
                clip = 1 << 5;
            else if (z > 51199)
                clip = 1 << 6;
            else
                clip = 1 << 7;
            record->color_clip = record->color_clip & 0xFFFFFF | (uint32)((uint8)(clips[indices[index]] | clip)) << 24;
        }
        textured_vertices[3].uv = scene_face_workspace.texture[2].vertex.attribute;
        scene_face_workspace.clut_bits = scene_face_workspace.texture[0].vertex.attribute << 16;
        scene_face_workspace.page_bits = scene_face_workspace.texture[1].vertex.attribute << 16;
        scene_packet_emission.chain_head = (*slot);
        render_subdivide_quad(textured_vertices, 4, 0x03020100, 4);
        *slot = scene_packet_emission.chain_head;
        cursor = scene_packet_emission.cursor;
    }
    context->packet_cursor = cursor;
    return;
}
