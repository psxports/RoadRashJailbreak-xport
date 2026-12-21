#ifndef RENDER_H
#define RENDER_H

#include <stddef.h>

#include "xport.h"
#include "runtime.h"
#include "psx.h"
#include "psx_gpu.h"
#include "common.h"

enum
{
    PACKET_SLOT_COUNT = 4,
    PACKET_FENCE_WORDS = 16,
    PACKET_FENCE_PIXELS = 32
};

/* Unpublished marks sort before the valid base-60 boundary */
enum
{
    PACKET_MARK_UNSET = -61
};

/* StoreImage writes a complete RGB555 row; the CPU polls its first word */
typedef union PACKET_FENCE_IMAGE
{
    uint32 words[PACKET_FENCE_WORDS];
    uint16 pixels[PACKET_FENCE_PIXELS];
} PACKET_FENCE_IMAGE;

typedef struct PACKET_SLOT
{
    sint32 mark_offset;
    uint32 frame_no;
    PACKET_FENCE_IMAGE fence;
} PACKET_SLOT;

typedef struct PACKET_QUEUE
{
    /* Marks may precede the ring by60 bytes; never form pointers to them */
    sint32 limit_offset, end_offset;
    uint32 depth_bias, depth_shift, ot_words;
    uint32 submit_idx, scan_idx, frame_no;
    PSX_RECT fence_rect;
    PACKET_SLOT slots[PACKET_SLOT_COUNT];
} PACKET_QUEUE;

extern PACKET_QUEUE packet_queue;
uint8 *packet_queue_reserve(uint8 *cursor, uint32 bytes);

uint32 packet_queue_init(void);
uint32 packet_queue_close(void);
uint32 packet_queue_begin(sint32 minimum, sint32 maximum);
void packet_queue_rewind(void);

enum
{
    RENDER_ENV_COUNT = 2,
    RENDER_OT_COUNT = 4
};

enum
{
    RENDER_VIEW_COUNT = 3,
    RENDER_VIEW_PLAYER_COUNT = 2
};

typedef struct RENDER_VIEW
{
    PSX_RECT clip[RENDER_VIEW_PLAYER_COUNT];
    DVECTOR gte_offset[RENDER_VIEW_PLAYER_COUNT];
} RENDER_VIEW;

/* The pointer-free native record also matches the first76 file bytes */
typedef struct RENDER_VIEW_CONFIG
{
    uint32 index;
    RENDER_VIEW views[RENDER_VIEW_COUNT];
} RENDER_VIEW_CONFIG;

typedef char RENDER_VIEW_CONFIG_SIZE_CHECK[sizeof(RENDER_VIEW_CONFIG) == 76 ? 1 : -1];

typedef struct RENDER_ENV
{
    DRAWENV draw;
    DISPENV disp;
} RENDER_ENV;

typedef struct RACE_ORDERING_STATE
{
    volatile uint32 submit_state;
    uint8 buffer_idx;
    uint32 *player_hud_ot[2];
    uint32 *text_ot, *viewport_ot;
    uint32 *effect_ot[2];
    uint32 *single_ot, *frame_ot;
} RACE_ORDERING_STATE;

/* Registered GPU tag arrays; CPU roots are native pointers */
typedef struct RENDER_ORDERING_TABLES
{
    uint32 viewport[2][2][5];
    uint32 single[2][2];
    uint32 frame[2][12];
    uint32 menu_primary[2][72], menu_secondary[2][72];
} RENDER_ORDERING_TABLES;

struct MODEL_BINDING;

typedef struct LOADING_BAR_STATE
{
    volatile uint32 mode;
    volatile uint32 cur_x, start_x, phase, finish_requested;
} LOADING_BAR_STATE;

/* Persistent GPU wire packets with registered native storage */
typedef struct RENDER_FIXED_PACKETS
{
    POLY_F4 hud_background, result_background;
    DR_MODE hud_draw_mode, hud_separator, frame_draw_mode;
    POLY_F4 pause_main_background, pause_confirm_background;
    DR_MOVE barrier_nop, barrier_copy;
    POLY_F4 split_separator;
} RENDER_FIXED_PACKETS;

/* Resident control originally800D6CB8; SDK payloads retain their own layout */
typedef struct RENDER_CONTEXT
{
    uint32 startup_word;
    uint8 ready, disp_idx, draw_idx, startup_latch;
    uint32 width, height;
    uint32 frame_cycle, prev_ticks;
    RENDER_VIEW_CONFIG view_config;
    const RENDER_VIEW *active_view;
    RENDER_ENV env[RENDER_ENV_COUNT];
    PSX_RECT clear_rect;
    uint8 *packet_storage, *packet_cursor;
    uint32 packet_bytes;
    RENDER_ORDERING_TABLES *ordering_tables;
    RENDER_FIXED_PACKETS *fixed_packets;
    uint8 ot_count;
    uint32 *ot_addr[RENDER_OT_COUNT];
    uint32 *cur_ot_addr;
    DRAWENV *active_draw;
    RACE_ORDERING_STATE race_ordering;
    LOADING_BAR_STATE loading_bar;
    uint32 projection_offset[2];
    uint32 projection_distance;
    GpuPsyqNativeState psyq;
} RENDER_CONTEXT;

extern RENDER_CONTEXT render_context;
extern RENDER_CONTEXT *cur_render_context;

uint32 render_update_timing(void);
void render_logic_field(void);
void render_publish_ready(void);

uint32 loading_bar_begin(uint32 mode);
uint32 loading_bar_draw(void);
uint32 loading_bar_finish(void);

void render_init(void);

void render_set_projection_distance(uint32 distance);
void render_set_projection_size(uint32 x, uint32 y);

uint32 render_clear_ready(void);
void render_race_ordering_init(void);
void render_race_ordering_begin(void);
void render_draw_background(uint32 player_index);
void render_draw_flare(uint32 player_index);
uint32 render_frame_hook(void);
uint32 render_draw_area(sint32 x, sint32 y, sint32 width, sint32 height, uint32 *ordering_slot);

void render_view_select(uint32 index);
uint32 render_view_index(void);

void session_reset_timing(void);

uint32 render_draw_frame_border(uint32 red, uint32 green, uint32 blue, uint32 *ordering_slot, sint32 left, sint32 top, sint32 right, sint32 bottom);

void render_views_reload(void);
uint32 render_wait_ready(void);

uint32 render_set_background(uint32, uint32, uint32, uint32);
uint32 screen_clear(void);
uint32 render_set_viewport(uint32 x, uint32 y, uint32 width, uint32 height);
uint32 loading_text_load(void);

uint32 loading_bar_load_graphic(void);

typedef struct TEXTURE_IMAGE
{
    uint32 mode;
    uint8 *file;
    uint32 file_bytes;
    /* Rectangle borrows retain edits to the serialized input */
    uint8 *pixels_rectangle, *clut_rectangle;
    const uint8 *pixels, *clut;
} TEXTURE_IMAGE;

void texture_image_read(TEXTURE_IMAGE *image, uint8 *file, uint32 bytes, uint32 offset);
/* Load transfers image->file ownership; free it after the heap reservation */
uint32 texture_image_load(const char *path, HEAP_BLOCK **reservation, TEXTURE_IMAGE *image);
uint32 texture_image_upload(const TEXTURE_IMAGE *image, const PSX_RECT *rectangle, uint32 palette);
uint32 road_textures_load(uint8 *data, uint32 bytes);

uint32 *gpu_clear_ot(uint32 *ordering, uint32 count);
uint32 gpu_upload_native(const PSX_RECT *rect, uint32 pixels[]);
uint32 gpu_upload_span(const PSX_RECT *rect, const uint8 *pixels, uintptr bytes);
void gpu_environment(uint32 environment_command);

typedef void (*VBLANK_HANDLER)(void);

typedef struct VBLANK_STATE
{
    VBLANK_HANDLER volatile handler;
    volatile uint32 parity;
    volatile uint8 enabled;
} VBLANK_STATE;

extern VBLANK_STATE vblank_state;

uint32 display_callbacks_init(void);
uint32 display_callbacks_stop(void);

uint32 vblank_begin_game(void);
void vblank_begin_menu(void);

#endif
