#ifndef HD_H
#define HD_H

#include "xport.h"
#include "psx.h"
#include "vid.h"

enum
{
    HD_MAX_LOGIC_STEPS = 4,
    HD_MAX_FIELD_DEBT = 16
};

/* OG and HD consume the same completed logic-field cursor */
typedef struct HD_CLOCK
{
    uint64 processed_field;
    uint32 fields_per_step;
} HD_CLOCK;

typedef struct HD_CLOCK_WORK
{
    uint32 steps;
    uint32 reset_history;
} HD_CLOCK_WORK;

void hd_clock_reset(HD_CLOCK *clock, uint64 field, uint32 fields_per_step);
HD_CLOCK_WORK hd_clock_due(HD_CLOCK *clock, uint64 field);
void hd_clock_advance(HD_CLOCK *clock, uint32 steps);
float hd_clock_phase(const HD_CLOCK *clock, uint64 field, float field_phase);

typedef struct HD_POSE
{
    VECTORF position;
    QUATF orientation;
} HD_POSE;

void hd_pose_read(HD_POSE *pose, const sint32 position[3], const sint16 rotation[9]);
void hd_pose_interpolate(const HD_POSE *previous, const HD_POSE *current, float phase, HD_POSE *pose);
void hd_history_reset(void);
void hd_step_begin(void);
struct CAMERA;
void hd_camera_capture(uint32 player);
void hd_camera_history_reset(const struct CAMERA *camera);

struct MODEL_BINDING;
struct GEOMETRY_FILE;

typedef struct HD_MODEL_MATERIAL
{
    const uint32 *cluts;
    uint32 clut_count, page, uv, alternate_pages[2], alternate_uvs[2];
    uint32 color, shade_shift, gouraud;
    const uint8 *normal_shades;
    uint32 normal_shade_count;
} HD_MODEL_MATERIAL;

/* Read-only native material and articulation sources shared by both producers */
const uint32 *model_render_program(uint32 kind, uint32 pieces, uint32 *first_run, uint32 *runs);
void model_render_material(const struct MODEL_BINDING *binding, HD_MODEL_MATERIAL *material, uint32 cluts[40]);
const uint8 *model_render_attachment(const struct MODEL_BINDING *binding);
void hd_model_prepare(struct MODEL_BINDING *binding, uint32 player, const uint32 view_words[8], const sint32 world_position[3]);
void hd_model_prepare_distant(struct MODEL_BINDING *binding, uint32 player);
void hd_model_capture(struct MODEL_BINDING *binding, uint32 player, uint32 piece, const MATRIX *view_pose);
void hd_model_material(struct MODEL_BINDING *binding, uint32 player, const HD_MODEL_MATERIAL *material);
void hd_model_retire(struct MODEL_BINDING *binding);
void hd_model_preserve_lod_pose(struct MODEL_BINDING *binding);
void hd_model_history_reset(struct MODEL_BINDING *binding);
void hd_models_reset(void);
void hd_models_retire_file(struct GEOMETRY_FILE *file);
struct EFFECT;
void hd_effect_begin(const struct EFFECT *effect, uint32 player);
void hd_effect_end(void);
void hd_effect_reset(const struct EFFECT *effect);
void hd_effect_quad(const UV uv[4], uint16 page, uint16 clut, uint32 color, uint32 raw, sint32 bucket, uint32 channel);
void hd_effect_sprite_order(sint32 bucket);
void hd_model_effect_order(struct MODEL_BINDING *binding, uint32 player, sint32 bucket);
void hd_sun_capture(const uint16 position[4], uint32 player);
void hd_background_capture(uint32 player);
void hd_background_reset(void);

struct SCENE_RESOURCE;
void hd_scene_reset(void);
void hd_source_page_capture(uint32 id, const uint32 *pixels, uint32 kind, uint32 lower_half);
void hd_scene_source_capture(const struct SCENE_RESOURCE *resource, uint32 kind);
void hd_scene_low_source_release(const struct SCENE_RESOURCE *resource);
void hd_scene_invalidate(const struct SCENE_RESOURCE *resource);
void hd_scene_invalidate_all(void);
void hd_scene_retire(const struct SCENE_RESOURCE *resource);
void hd_scene_capture(uint32 player, const uint32 *resources, uint32 count);
void hd_scene_materials_capture(uint32 player);
sint32 hd_scene_draw(uint32 player, float phase, VID_RECT viewport);

/* Finish observed native GPU work before closing the UI capture */
typedef enum HD_UI_ANCHOR
{
    HD_UI_MENU,
    HD_UI_CENTER,
    HD_UI_LEFT,
    HD_UI_RIGHT,
    HD_UI_STRETCH,
    HD_UI_FRAME_STRETCH,
    HD_UI_CANVAS_LEFT,
    HD_UI_CANVAS_RIGHT,
    HD_UI_CANVAS_STRETCH
} HD_UI_ANCHOR;

void hd_ui_hud_region(const void *packet, size_t bytes, HD_UI_ANCHOR anchor, uint32 player);
void hd_ui_hud_span(const void *first, const void *last, HD_UI_ANCHOR anchor, uint32 player);
void hd_ui_hud_centered_span(const void *first, const void *last, float center_x, uint32 player);
void hd_ui_capture_begin(void);
void hd_ui_observe(const uint32 *first_tag);
void hd_ui_capture_end(void);
sint32 hd_ui_draw(sint32 width, sint32 height);
void hd_ui_image_vram(const PSX_RECT *source, uint32 pixel_bytes, uint32 width, uint32 height, sint32 x, sint32 y);
void hd_ui_image_rgb(const uint8 *pixels, uint32 bytes, uint32 width, uint32 height, sint32 x, sint32 y);

void hd_loading_begin(uint32 mode, const PSX_RECT *source, sint32 display_y);
void hd_loading_progress(const PSX_RECT *fill, uint32 width);
void hd_loading_end(void);

void hd_pause_capture_begin(void);
void hd_pause_capture_end(void);
void hd_og_submit(uint32 *ordering);

void hd_frame_scene(uint32 world);
void hd_frame_begin(void);
uint32 hd_frame_commit(void);
sint32 hd_frame_present(float phase);
sint32 hd_frame_hold(void);

/* Cache only completed OG scanout; redraw never reads a page being built */
void hd_og_capture(void);
sint32 hd_og_present(void);
void hd_free(void);

#endif
