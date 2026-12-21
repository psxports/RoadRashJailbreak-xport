#ifndef EFFECTS_H
#define EFFECTS_H

#include "common.h"
#include "xport.h"
#include "scene_resources.h"
#include "scene_render.h"
#include "model.h"
#include "psx.h"
#include "runtime.h"

struct MODEL_BINDING;
struct EFFECT_MODEL_ATTACHMENT;
struct ACTOR_SPATIAL;
union ACTOR_DESCRIPTOR;
struct RIDER_ACTOR;

enum
{
    EFFECT_COUNT = 20,
    EFFECT_FRAME_COUNT = 4
};

enum EFFECT_SPRITE_PHASE
{
    EFFECT_SPRITE_PHASE_YELLOW,
    EFFECT_SPRITE_PHASE_BLUE,
    EFFECT_SPRITE_PHASE_RED,
    EFFECT_SPRITE_PHASE_COUNT
};

typedef union EFFECT_CACHE
{
    PROJECTED_VERTEX vertex;

    struct
    {
        uint16 center[4];
        uint32 radius, depth;
    } sprite;
} EFFECT_CACHE;

typedef union EFFECT_ANIMATION
{
    uint32 frame_period;

    struct
    {
        uint8 tex_id, phase;
        /* Upper period bits survive partial texture/phase writes across slot reuse */
        uint16 period_hi;
    } sprite;
} EFFECT_ANIMATION;

typedef struct EFFECT
{
    uint32 command;
    VEC3 target_pos, pos, delta;
    uint32 start_ticks, duration;
    uint16 angle, spin;
    uint8 flags, jitter;
    uint16 radius;
    uint32 jitter_amplitude;
    uint16 proj[3], vertex_indices[2];
    EFFECT_CACHE cache;
    EFFECT_ANIMATION animation;
    uint32 frame_ticks;
    uint8 frame_tex[EFFECT_FRAME_COUNT], frame, frame_count;
} EFFECT;

typedef struct EFFECT_POOL
{
    EFFECT entries[EFFECT_COUNT];
    EFFECT *scan_base;
    uint32 render_phase, spawn_ticks;
} EFFECT_POOL;

extern EFFECT_POOL effect_pool;

sint32 effect_capture_chain(struct MODEL_BINDING *binding);

uint32 effect_pool_prepare_scene(void);

uint32 rider_has_boost_attachment(const struct RIDER_ACTOR *rider, uint32 side);

uint32 effect_spawn_boost(struct RIDER_ACTOR *rider, uint32 side, uint32 kind);

void effect_draw_part_glow(struct MODEL_BINDING *binding, uint32 player_index);
void effect_draw_part_rect(struct MODEL_BINDING *binding, uint32 player_index);
void effect_draw_cached_shadow(struct MODEL_BINDING *binding, uint32 player_index, const sint32 position[3], const sint16 direction[3]);
void scene_queue_draw_effects(uint32 owner, uint32 player_index);

uint32 effect_spawn_burst(struct MODEL_BINDING *binding, uint32 subtype, uint32 duration, uint32 effect_flags);
uint32 effect_spawn_splash(struct RIDER_ACTOR *rider, uint32 subtype);
uint32 effect_spawn_trail(struct RIDER_ACTOR *rider, uint32 subtype);

void effect_reset_sprite_flags(struct MODEL_BINDING *binding);
void effect_clear_chain(struct MODEL_BINDING *binding);
uint32 effect_spawn(struct MODEL_BINDING *binding, uint32 subtype, uint32 duration, uint32 kind, uint32 flags);
uint32 effect_spawn_sprite_set(struct MODEL_BINDING *binding);

struct RIDER_BODY_STATE;
struct AMBIENT_ACTOR_STATE;

enum
{
    ACTOR_ATTACHMENT_SLOTS = 8
};

typedef struct ACTOR_ATTACHMENT_POOL
{
    uint32 used_mask;
} ACTOR_ATTACHMENT_POOL;

extern ACTOR_ATTACHMENT_POOL actor_attachment_pool;
extern MODEL_BINDING attachment_model_bindings[ACTOR_ATTACHMENT_SLOTS];

uint32 actor_attachment_claim(struct AMBIENT_ACTOR_STATE *ambient, uint32 kind, uint32 identity);

uint32 rider_item_detach(struct RIDER_BODY_STATE *body);

uint32 rider_item_attach(struct RIDER_BODY_STATE *body, uint32 mode);

struct PAD_INPUT;
uint32 rider_cycle_sel_item(const struct PAD_INPUT *input, struct RIDER_ACTOR *rider, sint32 direction);

typedef struct EFFECT_VERTEX_ROUTE
{
    sint8 transform_index, vertex_count, first_vertex, second_vertex;
} EFFECT_VERTEX_ROUTE;

typedef struct EFFECT_MODEL_ATTACHMENT
{
    sint8 part_index;
    const EFFECT_VERTEX_ROUTE *route;
} EFFECT_MODEL_ATTACHMENT;

enum
{
    EFFECT_TEXTURE_COUNT = 11,
    EFFECT_TEXTURE_CLUT_COUNT = 4
};

typedef struct EFFECT_TEXTURE
{
    uint32 u, v, w, h;
    uint16 tpage, clut_count;
    uint16 clut[EFFECT_TEXTURE_CLUT_COUNT];
} EFFECT_TEXTURE;

extern EFFECT_TEXTURE effect_textures[EFFECT_TEXTURE_COUNT];
const EFFECT_MODEL_ATTACHMENT *effect_render_attachment(const struct MODEL_BINDING *binding, const EFFECT *effect);
uint32 effect_sprite_color(uint32 phase);

void effect_draw_shadow(struct MODEL_BINDING *binding, uint32 player_index, const sint32 position[3], const sint16 direction[3]);
uint32 effect_textures_load(uint8 *data, uint32 bytes);

enum
{
    FLARE_VERTEX_COUNT = 20,
    FLARE_INDEX_ROW_COUNT = 5,
    FLARE_FACE_COUNT = 8
};

typedef struct FLARE_VERTEX
{
    uint16 coord[4];
} FLARE_VERTEX;

extern const FLARE_VERTEX flare_vertices[FLARE_VERTEX_COUNT];
extern const sint16 flare_mesh_indices[FLARE_INDEX_ROW_COUNT][FLARE_FACE_COUNT];

enum
{
    FLARE_PLAYER_COUNT = 2,
    FLARE_SAMPLE_COUNT = 25,
    FLARE_DESCRIPTOR_COUNT = 9
};

typedef union FLARE_SCREEN
{
    uint32 word;
    uint16 coord[2];
} FLARE_SCREEN;

typedef union FLARE_READBACK
{
    uint32 words[13];
    /* The last halfword is retained padding, outside the25 visibility samples */
    uint16 pixels[26];
} FLARE_READBACK;

typedef struct FLARE_DESCRIPTOR
{
    uint32 position_weight, size_scale;
    RGBC color;
    uint8 kind, reserved[3];
} FLARE_DESCRIPTOR;

typedef struct LENS_FLARE_STATE
{
    uint32 translation[FLARE_PLAYER_COUNT][4];
    FLARE_SCREEN screen[FLARE_PLAYER_COUNT];
    FLARE_READBACK readback[FLARE_PLAYER_COUNT];
    uint32 scale;
    FLARE_DESCRIPTOR *descriptors;
    uint8 visible[FLARE_PLAYER_COUNT];
} LENS_FLARE_STATE;

extern LENS_FLARE_STATE lens_flare;
extern FLARE_DESCRIPTOR flare_descriptors[FLARE_DESCRIPTOR_COUNT];
void lens_flare_reset(void);

/* Points and colors use SDK values; OT links retain GPU encoding */

uint32 flare_draw_opaque_quad(const XY *quad, const RGBC *color, uint32 *link);

uint32 flare_draw_textured_rect(const XY *xy, const RGBC *color, uint32 width, uint32 height, uint8 type, uint32 *link);

uint32 flare_draw_fan(const XY *xy, const RGBC *color, uint32 *link);
uint32 lens_flare_init(void);
uint32 lens_flare_draw(const uint32 *point, uint32 *ordering_slot, uint32 player_index);
uint32 lens_flare_readback(uint32 slot, const DRAWENV *draw);

const sint32 *effect_render_offset(uint32 subtype);
const UV *effect_render_uv(uint32 frame);
sint32 effect_render_material(const struct MODEL_BINDING *binding);

#endif
