#ifndef MENU_ASSETS_H
#define MENU_ASSETS_H

#include "xport.h"
#include "common.h"
#include "menu_entries.h"
#include "runtime.h"
#include "psx_press.h"
#include "psx.h"

enum
{
    MENU_ASSET_COUNT = 37,
    MENU_ASSET_DEFERRED_COUNT = 100,
    MENU_SHARED_ASSET_BYTES = 183144
};

typedef struct MENU_ASSET
{
    uint16 flags;
    uint8 kind, subtype;
    uint8 *data;
    char filename[16];
    uint32 handle, size;
    uint32 file_bytes;
    /* Original heap budget metadata, never a payload address */
    HEAP_BLOCK *reservation;
} MENU_ASSET;

enum
{
    MENU_RESOURCE_LIST_COUNT = 59
};

typedef struct MENU_ASSET_LOADER
{
    MENU_ASSET *deferred[MENU_ASSET_DEFERRED_COUNT];
    uint32 deferred_count;
    uint8 shared_subtype[2];
    uint8 *shared_data, *alloc_cursor;
    uint32 alloc_remaining;
    const sint16 *lists[MENU_RESOURCE_LIST_COUNT];
    uint32 shared_loaded;
} MENU_ASSET_LOADER;

extern MENU_ASSET menu_assets[MENU_ASSET_COUNT];
extern MENU_ASSET_LOADER menu_asset_loader;
extern const char menu_asset_path_prefix[];
void menu_assets_reset(void);
uint32 menu_resources_init(void);
extern const sint16 menu_shared_asset_ids[];

typedef struct RESOURCE_IMAGE
{
    uint32 flags, tag;
    const uint8 *data;
    uint32 data_bytes;
    PSX_RECT rectangle;
    uint16 u, v, page, clut, format, reserved;
} RESOURCE_IMAGE;

extern RESOURCE_IMAGE resource_images[300];

typedef struct RESOURCE_IMAGE_CACHE
{
    uint32 primary_tag, movie_layer_tag, background_tag;
    uint32 background_quadrants[4];
    uint32 foreground_layer_tag;
} RESOURCE_IMAGE_CACHE;

extern RESOURCE_IMAGE_CACHE resource_image_cache;

enum
{
    RESOURCE_DECODE_BUFFER_WORDS = 15360,
    RESOURCE_DECODE_SLICE_WORDS = 2880,
    RESOURCE_DECODE_WORKSPACE_BYTES = 195840
};

typedef struct RESOURCE_DECODE_WORKSPACE
{
    uint32 vlc[2][RESOURCE_DECODE_BUFFER_WORDS];
    uint32 staging[RESOURCE_DECODE_BUFFER_WORDS];
    uint32 slice[RESOURCE_DECODE_SLICE_WORDS];
} RESOURCE_DECODE_WORKSPACE;

typedef char resource_decode_workspace_size[sizeof(RESOURCE_DECODE_WORKSPACE) == RESOURCE_DECODE_WORKSPACE_BYTES ? 1 : -1];

typedef struct RESOURCE_DECODE_FRAME
{
    PSX_RECT destination;
    PSX_RECT slice;
    uint32 *slice_pixels, *vlc_buffers[2], *staging;
    uint32 vlc_index;
    /* Release transfers ownership here until MDEC output has stopped */
    RESOURCE_DECODE_WORKSPACE *pending_release;
    volatile uint32 complete;
    uint32 enabled;
    uint8 active;
} RESOURCE_DECODE_FRAME;

typedef struct RESOURCE_DECODER_STATE
{
    RESOURCE_DECODE_WORKSPACE *workspace;
    /* Original heap budget metadata, never a payload address */
    HEAP_BLOCK *workspace_reservation;
    RESOURCE_DECODE_FRAME frame;
    DecDCTCallback saved_output;
    DecDCTCallback saved_input;
    PsxInterruptCallback saved_draw;
    uint32 mode_latch;
    uint32 input_mode;
    uint32 pixel_bytes;
    uint32 max_decode_words;
} RESOURCE_DECODER_STATE;

extern RESOURCE_DECODER_STATE resource_decoder;

typedef struct RESOURCE_DECODE_JOB
{
    const uint8 *payload;
    uint32 payload_bytes;
    uint32 kind;
    uint32 mode;
    uint32 x;
    uint32 y;
} RESOURCE_DECODE_JOB;

typedef struct RESOURCE_DECODE_QUEUE
{
    RESOURCE_DECODE_JOB jobs[6];
    uint32 count;
} RESOURCE_DECODE_QUEUE;

typedef struct RESOURCE_DECODE_QUEUES
{
    RESOURCE_DECODE_QUEUE before_draw;
    RESOURCE_DECODE_QUEUE after_draw;
} RESOURCE_DECODE_QUEUES;

extern RESOURCE_DECODE_QUEUES resource_decode_queues;

void resource_decode_dispatch(RESOURCE_DECODE_JOB *jobs, uint32 count);

uint32 resource_decoder_enable(uint32 enabled);

uint32 menu_assets_acquire(const sint16 *list, uint32 wait);

uint32 menu_assets_release(const sint16 *list);

uint32 resource_image_prepare(RESOURCE_IMAGE *descriptor, uint32 id);
uint32 menu_draw_animated_sprite(MENU_ANIMATED_SPRITE *sprite, uint32 *link, uint32 command);

uint32 menu_assets_release_deferred(void);

void resource_image_cache_reset(void);
uint32 menu_assets_release_all(void);
uint32 resource_decoder_shutdown(void);

uint32 menu_asset_load(sint16 id, uint32 wait);
uint32 menu_asset_complete(MENU_ASSET *descriptor);
uint32 resource_image_prepare_background(RESOURCE_IMAGE *descriptor, uint32 id);

extern const uint32 resource_image_tags[300];

typedef struct RESOURCE_IMAGE_TAG_GROUP
{
    const uint32 *tags;
    uint32 count;
} RESOURCE_IMAGE_TAG_GROUP;

extern const uint32 resource_image_group_tags[284];
extern const RESOURCE_IMAGE_TAG_GROUP resource_image_tag_groups[24];

const PSX_RECT *resource_image_position(uint32 id);

typedef struct RESOURCE_RECORD
{
    uint16 kind, subtype;
    MENU_INFO_TEXT *text;
    MENU_SPRITE *sprite;
    MENU_MOVIE *movie;
} RESOURCE_RECORD;

const RESOURCE_RECORD *resource_record_find_subtype(uint32 subtype);
MENU_MOVIE *resource_record_find_movie(void);

#endif
