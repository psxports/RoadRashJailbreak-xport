#include "hd.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stddef.h>

#include "runtime.h"
#include "common.h"
#include "resource_io.h"
#include "xport.h"
#include "font.h"
#include "environment.h"
#include "render.h"
#include "menu_entries.h"
#include "menu_render.h"
#include "resource_decoder.h"
#include "actors.h"
#include "video.h"
#include "psx_press.h"
#include "audio.h"
#include "psx.h"
#include "menu_assets.h"
#include "menu.h"

/* WIP: IDA draft checked against F 80065768/8007A400 MIPS.
 * These functions enqueue work; queue execution is a separate dependency. */

static void decoder_output(void);
static uint32 decoder_stop(void);
static uint32 menu_asset_release(uint32 id, uint32 force);
static uint32 decoder_release(void);

MENU_ASSET menu_assets[MENU_ASSET_COUNT];
MENU_ASSET_LOADER menu_asset_loader;
const char menu_asset_path_prefix[] = "DATA\\FE\\";

const sint16 menu_shared_asset_ids[] = {17, 2, 3, 4, 5, 6, 7, 10, 11, 13, 14, 1, -1};
static const sint16 alias_assets[] = {12, -1};
static const sint16 course_assets[] = {16, -1};
static const sint16 solo_course_assets[] = {15, -1};
static const sint16 legal_assets[] = {0, -1};
static const sint16 five_o_assets[] = {19, -1};
static const sint16 controller_assets[] = {8, -1};
static const sint16 empty_assets[] = {-1};

static const sint16 *const menu_resource_list_defaults[MENU_RESOURCE_LIST_COUNT] = {NULL, NULL, NULL, legal_assets, NULL, NULL, NULL, alias_assets, course_assets, NULL, empty_assets, NULL, NULL, empty_assets, empty_assets, NULL, NULL, empty_assets, empty_assets, NULL, NULL, NULL, NULL, empty_assets, course_assets, NULL, NULL, five_o_assets, empty_assets, NULL, solo_course_assets, NULL, solo_course_assets, NULL, solo_course_assets, NULL, course_assets, empty_assets, course_assets, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, controller_assets, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL};

static const MENU_ASSET menu_asset_defaults[MENU_ASSET_COUNT] = {
    {512,  2, 0,  0, "legal.str",    0xffffffff, 0},
    {3072, 1, 0,  0, "femisc.psh",   0xffffffff, 0},
    {4352, 4, 0,  0, "FeString.loc", 0xffffffff, 0},
    {6400, 3, 1,  0, "btn_font.pfn", 0xffffffff, 0},
    {6400, 3, 2,  0, "minifont.pfn", 0xffffffff, 0},
    {6400, 3, 3,  0, "hdr_font.pfn", 0xffffffff, 0},
    {4352, 2, 2,  0, "bgrnd2.str",   0xffffffff, 0},
    {4352, 2, 3,  0, "bgrnd3.str",   0xffffffff, 0},
    {4096, 2, 4,  0, "cntrllr.str",  0xffffffff, 0},
    {4352, 2, 21, 0, "miscres.str",  0xffffffff, 0},
    {4352, 2, 5,  0, "titles.str",   0xffffffff, 0},
    {4352, 2, 6,  0, "ttl_con2.str", 0xffffffff, 0},
    {4096, 2, 8,  0, "alias.str",    0xffffffff, 0},
    {256,  2, 7,  0, "modes.str",    0xffffffff, 0},
    {4352, 2, 13, 0, "bikes.str",    0xffffffff, 0},
    {4096, 2, 23, 0, "sscourse.str", 0xffffffff, 0},
    {4096, 2, 22, 0, "fscourse.str", 0xffffffff, 0},
    {4096, 5, 0,  0, "",             0xffffffff, 0},
    {4096, 6, 0,  0, "",             0xffffffff, 0},
    {4096, 2, 14, 0, "fiveo.str",    0xffffffff, 0},
    {0,    2, 15, 0, "bust.str",     0xffffffff, 0},
    {0,    2, 16, 0, "lose.str",     0xffffffff, 0},
    {0,    2, 17, 0, "win.str",      0xffffffff, 0},
    {0,    2, 18, 0, "wreck.str",    0xffffffff, 0},
    {0,    2, 19, 0, "jailed.str",   0xffffffff, 0},
    {0,    2, 20, 0, "escape.str",   0xffffffff, 0},
    {0,    2, 9,  0, "des_win.str",  0xffffffff, 0},
    {0,    2, 10, 0, "kaf_win.str",  0xffffffff, 0},
    {0,    2, 11, 0, "des_lose.str", 0xffffffff, 0},
    {0,    2, 12, 0, "kaf_lose.str", 0xffffffff, 0},
    {0,    1, 0,  0, "sprfiveo.psh", 0xffffffff, 0},
    {0,    1, 0,  0, "sprjb.psh",    0xffffffff, 0},
    {0,    1, 0,  0, "sprscar.psh",  0xffffffff, 0},
    {0,    1, 0,  0, "sprh2h.psh",   0xffffffff, 0},
    {0,    1, 0,  0, "spropts.psh",  0xffffffff, 0},
    {0,    1, 0,  0, "sprtt.psh",    0xffffffff, 0},
    {0,    1, 0,  0, "sprtrphy.psh", 0xffffffff, 0},
};

void resource_image_cache_reset(void)
{
    FUNCTION_MARKER(0x8007A5EC, "RASHCDF.BIN");
    resource_image_cache = (RESOURCE_IMAGE_CACHE){0};
}

uint32 menu_assets_release_all(void)
{
    uint32 index;

    FUNCTION_MARKER(0x80078EF4, "RASHCDF.BIN");
    read_jobs_abort(2);
    for (index = 0; index < 37; ++index)
    {
        menu_asset_release(index, 1);
    }
    menu_asset_loader.shared_loaded = 0;
    return 0x80090000;
}

uint32 resource_decoder_shutdown(void)
{
    FUNCTION_MARKER(0x8005FB1C, "RASHCDF.BIN");
    decoder_release();
    return decoder_stop();
}

uint32 menu_assets_release_deferred(void)
{
    FUNCTION_MARKER(0x80080488, "RASHCDF.BIN");
    uint32 index = 0;
    sint32 count;
    uint8 *allocation;
    MENU_ASSET **entry = menu_asset_loader.deferred;
    MENU_ASSET *descriptor;
    (void)(uint32)DrawSync(0);
    xport_bios_enter_critical();
    count = menu_asset_loader.deferred_count;
    if (count > 0)
        do
        {
            descriptor = (*entry);
            allocation = descriptor->data;
            if (allocation)
            {
                XASSERT(!(descriptor->flags & 1u));
                XASSERT(!(descriptor->flags & 1));

                heap_release(descriptor->reservation);
                {
                    uintptr begin = (uintptr)allocation;
                    uint32 bytes = descriptor->file_bytes;
                    /* Retire CPU byte loans while keeping uploaded image metadata */
                    for (uint32 image_index = 0; image_index < 300; ++image_index)
                    {
                        RESOURCE_IMAGE *image = resource_images + image_index;
                        uintptr pointer = (uintptr)image->data;
                        if (pointer >= begin && pointer - begin < bytes)
                        {
                            image->data = NULL;
                            image->data_bytes = 0;
                        }
                    }
                    RESOURCE_DECODE_QUEUE *queues[2] = {&resource_decode_queues.before_draw, &resource_decode_queues.after_draw};
                    for (uint32 queue_index = 0; queue_index < 2; ++queue_index)
                    {
                        RESOURCE_DECODE_QUEUE *queue = queues[queue_index];
                        XASSERT(queue->count <= 6);

                        for (uint32 job_index = 0; job_index < queue->count; ++job_index)
                        {
                            RESOURCE_DECODE_JOB *job = queue->jobs + job_index;
                            uintptr pointer = (uintptr)job->payload;
                            if (pointer >= begin && pointer - begin < bytes)
                            {
                                job->payload = NULL;
                                job->payload_bytes = 0;
                            }
                        }
                    }
                }
                free(allocation);
                descriptor = (*entry);
                descriptor->data = NULL;
                descriptor->reservation = 0;
                descriptor->file_bytes = 0;
                descriptor = (*entry);
            }
            ++entry;
            ++index;
            count = menu_asset_loader.deferred_count;
            descriptor->flags = ((uint16)(descriptor->flags & 0xfffb));
        } while (((sint32)index) < count);
    menu_asset_loader.deferred_count = 0;
    host_exit_critical();
    return 0x800A0000;
}

void menu_assets_reset(void)
{
    for (uint32 index = 0; index < MENU_ASSET_COUNT; ++index)
    {
        if (!(menu_assets[index].flags & 1))
            free(menu_assets[index].data);
    }
    free(menu_asset_loader.shared_data);
    memcpy(menu_assets, menu_asset_defaults, sizeof(menu_assets));
    menu_asset_loader = (MENU_ASSET_LOADER){0};
}

uint32 menu_resources_init(void)
{
    uint32 index;
    MENU_ASSET *descriptor;

    FUNCTION_MARKER(0x80076228, "RASHCDF.BIN");
    memset(resource_images, 0, sizeof(resource_images));
    menu_asset_loader.deferred_count = 0;
    for (index = 0; index < 100; ++index)
    {
        menu_asset_loader.deferred[99 - index] = NULL;
    }
    memcpy((void *)menu_asset_loader.lists, menu_resource_list_defaults, sizeof(menu_asset_loader.lists));
    for (index = 0; index < 37; ++index)
    {
        descriptor = menu_assets + index;
        descriptor->flags = (uint16)(descriptor->flags & 0xFFF1);
    }
    return 0;
}

RESOURCE_IMAGE resource_images[300];
RESOURCE_IMAGE_CACHE resource_image_cache;

RESOURCE_DECODE_QUEUES resource_decode_queues;
RESOURCE_DECODER_STATE resource_decoder;

static const uint8 *image_span(const uint8 *file, uint32 file_bytes, uint32 offset, uint32 bytes)
{
    XASSERT(file && offset <= file_bytes && bytes <= file_bytes - offset);

    return file + offset;
}

static void decode_set_rgb24(void)
{
    FUNCTION_MARKER(0x800623F8, "RASHCDF.BIN");
    resource_decoder.input_mode = 1;
    resource_decoder.pixel_bytes = 3;
    resource_decoder.mode_latch = 1;
}

static void decode_set_rgb15(void)
{
    FUNCTION_MARKER(0x80062420, "RASHCDF.BIN");
    resource_decoder.input_mode = 2;
    resource_decoder.pixel_bytes = 2;
}

/* Validate supported native callbacks */

static void validate_decode_callback(DecDCTCallback callback)
{
    if (!callback)
        return;
    if (callback == decoder_output)
        return;
    if (callback == panorama_decode_complete)
        return;
    XASSERT(0);
}

static void validate_draw_callback(PsxInterruptCallback callback)
{
    XASSERT(!(callback));

    return;
}

static void queue_decoder_output(void)
{
    RESOURCE_DECODE_FRAME *frame = &resource_decoder.frame;
    sint32 pixels = frame->slice.w * frame->slice.h;
    XASSERT(frame->slice_pixels && frame->slice.w > 0 && frame->slice.h > 0 && (uint32)pixels <= RESOURCE_DECODE_SLICE_WORDS * 2u);

    DecDCTout(frame->slice_pixels, pixels / 2);
}

static void decoder_output(void)
{
    FUNCTION_MARKER(0x80062674, "RASHCDF.BIN");
    RESOURCE_DECODE_FRAME *frame = &resource_decoder.frame;
    gpu_upload_span(&frame->slice, (const uint8 *)frame->slice_pixels, RESOURCE_DECODE_SLICE_WORDS * sizeof(uint32));
    frame->slice.x = (sint16)(frame->slice.x + (resource_decoder.pixel_bytes << 3));
    if (frame->slice.x < frame->destination.x + frame->destination.w)
    {
        queue_decoder_output();
        return;
    }
    frame->complete = 1;
    frame->slice.x = frame->destination.x;
    frame->slice.y = frame->destination.y;
}

static uint32 decoder_start(RESOURCE_DECODE_WORKSPACE *workspace, uint32 enabled)
{
    FUNCTION_MARKER(0x800624EC, "RASHCDF.BIN");
    RESOURCE_DECODE_FRAME *frame = &resource_decoder.frame;
    DecDCTCallback previous_decode;
    PsxInterruptCallback previous_draw;
    if (!workspace)
        return 0;
    XASSERT(!frame->pending_release);

    *frame = (RESOURCE_DECODE_FRAME){.active = 1};
    resource_decoder.saved_output = NULL;
    resource_decoder.saved_input = NULL;
    resource_decoder.saved_draw = NULL;
    DrawSync(0);
    DecDCTinSync(0);
    DecDCToutSync(0);
    frame->vlc_buffers[0] = workspace->vlc[0];
    frame->vlc_buffers[1] = workspace->vlc[1];
    frame->staging = workspace->staging;
    frame->slice_pixels = workspace->slice;
    DecDCTReset(0);
    xport_bios_enter_critical();
    frame->enabled = enabled;
    previous_decode = DecDCToutCallback(enabled ? decoder_output : NULL);
    validate_decode_callback(previous_decode);
    resource_decoder.saved_output = previous_decode;
    previous_decode = DecDCTinCallback(NULL);
    validate_decode_callback(previous_decode);
    resource_decoder.saved_input = previous_decode;
    previous_draw = DrawSyncCallback(NULL);
    validate_draw_callback(previous_draw);
    resource_decoder.saved_draw = previous_draw;
    if (!enabled)
        resource_decoder.mode_latch = 0;
    else if (resource_decoder.input_mode == 1)
        resource_decoder.mode_latch = 1;
    xport_bios_exit_critical();
    return 1;
}

static uint32 decoder_stop(void)
{
    FUNCTION_MARKER(0x80062440, "RASHCDF.BIN");
    DecDCTCallback previous_decode;
    PsxInterruptCallback previous_draw;
    if (!resource_decoder.frame.active)
        return 0;
    DecDCTinSync(0);
    DecDCToutSync(0);
    DrawSync(0);
    xport_bios_enter_critical();
    previous_decode = resource_decoder.saved_output;
    validate_decode_callback(previous_decode);
    DecDCToutCallback(previous_decode);
    previous_decode = resource_decoder.saved_input;
    validate_decode_callback(previous_decode);
    DecDCTinCallback(previous_decode);
    previous_draw = resource_decoder.saved_draw;
    validate_draw_callback(previous_draw);
    DrawSyncCallback(previous_draw);
    resource_decoder.saved_output = NULL;
    resource_decoder.saved_input = NULL;
    resource_decoder.saved_draw = NULL;
    xport_bios_exit_critical();
    DecDCTReset(1);
    resource_decoder.frame.active = 0;
    free(resource_decoder.frame.pending_release);
    resource_decoder.frame.pending_release = NULL;
    resource_decoder.frame.vlc_buffers[0] = NULL;
    resource_decoder.frame.vlc_buffers[1] = NULL;
    resource_decoder.frame.staging = NULL;
    resource_decoder.frame.slice_pixels = NULL;
    return 0x60000000;
}

static void queue_wait_decoder(void)
{
    RESOURCE_DECODE_FRAME *frame = &resource_decoder.frame;
    uint32 index;
    if (frame->complete)
        return;
    for (index = 0; index <= 0x30D40; ++index)
    {
        if (frame->complete)
            break;
    }
}

#pragma pack(push, 1)

typedef struct RESOURCE_DECODE_CHUNK
{
    uint32 tag_be, size_be;
} RESOURCE_DECODE_CHUNK;

typedef struct RESOURCE_DECODE_DIMENSIONS
{
    uint16 width_be, height_be;
} RESOURCE_DECODE_DIMENSIONS;

#pragma pack(pop)

typedef char decode_chunk_wire_layout[(sizeof(RESOURCE_DECODE_CHUNK) == 8 && offsetof(RESOURCE_DECODE_CHUNK, size_be) == 4) ? 1 : -1];
typedef char decode_dimensions_wire_layout[(sizeof(RESOURCE_DECODE_DIMENSIONS) == 4 && offsetof(RESOURCE_DECODE_DIMENSIONS, height_be) == 2) ? 1 : -1];

static void decode_run(RESOURCE_DECODE_JOB *job, uint32 count)
{
    RESOURCE_DECODE_FRAME *frame = &resource_decoder.frame;
    RENDER_CONTEXT *renderer;
    RENDER_ENV *disp_env;
    uint32 height_be;
    uint32 width_be;

    uint32 initial_chunk_tag_be;
    uint32 initial_chunk_size_be;
    uint32 next_chunk_tag_be;
    uint32 next_chunk_size_be;

    RESOURCE_DECODE_CHUNK chunk;
    RESOURCE_DECODE_DIMENSIONS dimensions;
    uint32 index;
    FUNCTION_MARKER(0x800627BC, "RASHCDF.BIN");
    DecDCTReset(1);
    if (((sint32)count) <= 0)
        return;
    for (index = 0; ((sint32)index) < ((sint32)count); ++index, ++job)
    {
        const uint8 *chunk_bytes = job->payload;
        uint32 remaining = job->payload_bytes, x = job->x;
        uint32 mode = job->mode, y = job->y;
        const uint8 *payload;
        uint32 tag, size, height, width;
        image_span(chunk_bytes, remaining, 0, 8);
        payload = chunk_bytes + 8;
        uint32 offset_x = 0, offset_y = 0, format, decode_words, input_mode, vlc_idx;
        uint32 *buffer;
        if (mode)
            decode_set_rgb15();
        else
            decode_set_rgb24();
        memcpy(&chunk, chunk_bytes, sizeof(chunk));
        tag = (initial_chunk_tag_be = chunk.tag_be, (initial_chunk_tag_be >> 24 | initial_chunk_tag_be >> 8 & 0xFF00 | (initial_chunk_tag_be & 0xFF00) << 8 | initial_chunk_tag_be << 24));
        size = (initial_chunk_size_be = chunk.size_be, (initial_chunk_size_be >> 24 | initial_chunk_size_be >> 8 & 0xFF00 | (initial_chunk_size_be & 0xFF00) << 8 | initial_chunk_size_be << 24));
        while (tag != 0x4D444543)
        {
            if (tag == 0x564C4330 && !job->mode)
                resource_vlc_configure(image_span(chunk_bytes, remaining, 8, 448));
            XASSERT(size >= 8u && size <= remaining);

            chunk_bytes += size;
            remaining -= size;
            image_span(chunk_bytes, remaining, 0, 8);
            payload = chunk_bytes + 8;
            memcpy(&chunk, chunk_bytes, sizeof(chunk));
            tag = (next_chunk_tag_be = chunk.tag_be, (next_chunk_tag_be >> 24 | next_chunk_tag_be >> 8 & 0xFF00 | (next_chunk_tag_be & 0xFF00) << 8 | next_chunk_tag_be << 24));
            size = (next_chunk_size_be = chunk.size_be, (next_chunk_size_be >> 24 | next_chunk_size_be >> 8 & 0xFF00 | (next_chunk_size_be & 0xFF00) << 8 | next_chunk_size_be << 24));
        }
        XASSERT(size >= 18u && size <= remaining);

        memcpy(&dimensions, payload, sizeof(dimensions));
        height = (height_be = dimensions.height_be, (height_be >> 8 | (height_be & 0xFF) << 8));
        width = (width_be = dimensions.width_be, (width_be >> 8 | (width_be & 0xFF) << 8));
        {
            uint16 decode_header_bits;
            uint32 header;
            memcpy(&decode_header_bits, payload + 8, sizeof(decode_header_bits));
            header = decode_header_bits;
            decode_words = DecDCTBufSize(&header);
        }
        if (resource_decoder.max_decode_words < decode_words)
            resource_decoder.max_decode_words = decode_words;
        switch ((job->kind))
        {
            case 0u:
                XASSERT(frame->vlc_index < 2u);

                resource_vlc_decode(payload + 8, remaining - 16, (uint8 *)frame->vlc_buffers[frame->vlc_index], 61440);
                frame->vlc_index = 1 - frame->vlc_index;
                break;
            case 1u:
            case 3u:
            case 4u:
                if (job->kind != 4)
                {
                    renderer = cur_render_context;
                    disp_env = &renderer->env[renderer->disp_idx];
                    offset_x = ((sint16)((uint16)disp_env->draw.ofs[0]));
                    offset_y = ((sint16)((uint16)disp_env->draw.ofs[1]));
                }
                x += offset_x;
                format = resource_decoder.pixel_bytes;
                y += offset_y;
                frame->destination.x = (sint16)x;
                frame->destination.y = (sint16)y;
                frame->destination.h = (sint16)height;
                frame->slice.x = (sint16)x;
                frame->slice.y = (sint16)y;
                frame->slice.w = (sint16)(format * 8);
                frame->slice.h = (sint16)height;
                frame->destination.w = (sint16)((width * format) >> 1);
                buffer = frame->staging;
                resource_vlc_decode(payload + 8, remaining - 16, (uint8 *)buffer, 61440);
                input_mode = resource_decoder.input_mode;
                frame->complete = 0;
                XASSERT(buffer && (buffer[0] & 0xFFFFu) < RESOURCE_DECODE_BUFFER_WORDS);

                DecDCTin(buffer, input_mode);
                queue_decoder_output();
                (void)(uint32)DecDCToutSync(0);
                queue_wait_decoder();
                break;
            case 2u:
                renderer = cur_render_context;
                input_mode = resource_decoder.input_mode;
                disp_env = &renderer->env[renderer->disp_idx];
                offset_x = ((sint16)((uint16)disp_env->draw.ofs[0]));
                offset_y = ((sint16)((uint16)disp_env->draw.ofs[1]));
                format = resource_decoder.pixel_bytes;
                x += offset_x;
                y += offset_y;
                vlc_idx = frame->vlc_index;
                XASSERT(vlc_idx < 2u);

                frame->destination.h = (sint16)height;
                frame->destination.x = (sint16)x;
                frame->destination.y = (sint16)y;
                frame->slice.x = (sint16)x;
                frame->slice.y = (sint16)y;
                frame->slice.w = (sint16)(format * 8);
                frame->slice.h = (sint16)height;
                frame->complete = 0;
                frame->destination.w = (sint16)((width * format) >> 1);
                buffer = frame->vlc_buffers[1 - vlc_idx];
                XASSERT(buffer && (buffer[0] & 0xFFFFu) < RESOURCE_DECODE_BUFFER_WORDS);

                DecDCTin(buffer, input_mode);
                queue_decoder_output();
                resource_vlc_decode(payload + 8, remaining - 16, (uint8 *)frame->vlc_buffers[frame->vlc_index], 61440);
                (void)(uint32)DecDCToutSync(0);
                queue_wait_decoder();
                frame->vlc_index = 1 - frame->vlc_index;
                break;
            default:
                break;
        }
        if (job->kind >= 1 && job->kind <= 3)
            hd_ui_image_vram(&frame->destination, resource_decoder.pixel_bytes, width, height, ((sint32)job->x * 2) / (sint32)resource_decoder.pixel_bytes, (sint32)job->y);
    }
}

void resource_decode_dispatch(RESOURCE_DECODE_JOB *jobs, uint32 count)
{
    FUNCTION_MARKER(0x80062774, "RASHCDF.BIN");
    if (resource_decoder.frame.active && resource_decoder.frame.enabled)
        decode_run(jobs, count);
}

uint32 menu_assets_acquire(const sint16 *list, uint32 wait)
{
    uint32 all_loaded = 1, id;
    FUNCTION_MARKER(0x80078BD8, "RASHCDF.BIN");
    id = (uint32)*list;
    while (id != UINT32_MAX)
    {
        if (!all_loaded)
            return all_loaded;
        if (!menu_asset_load((sint16)id, wait))
            all_loaded = 0;
        ++list;
        id = (uint32)*list;
    }
    return all_loaded;
}

static uint32 menu_asset_release(uint32 id, uint32 force)
{
    MENU_ASSET *descriptor;
    uint32 file_handle, flags, subtype;
    uint8 *asset_bytes;
    uint32 *slot;
    FUNCTION_MARKER(0x80078C68, "RASHCDF.BIN");
    id = id & 0xFFFF | ((id & 0x8000) ? 0xFFFF0000 : 0);
    if (((sint32)id) >= 37)
        return 1;
    descriptor = menu_assets + (sint32)id;
    if (!force && descriptor->flags & 0x1000)
        return 1;
    read_jobs_wait(2);
    if (descriptor->data)
    {
        int pending = read_job_state.busy && read_job_state.active && read_job_state.active->buffer == descriptor->data;
        XASSERT(read_job_state.count <= 49u && read_job_state.read_idx < 50u);

        for (uint32 queued = 0; queued < read_job_state.count; ++queued)
        {
            if (read_job_state.jobs[(read_job_state.read_idx + queued) % 50].buffer == descriptor->data)
                pending = 1;
        }
        XASSERT(!pending);
    }
    file_handle = descriptor->handle;
    menu_frame_state.idle_ticks = 0;
    if (file_handle != UINT32_MAX)
    {
        data_file_close_handle(file_handle);
        descriptor->handle = (UINT32_MAX);
    }
    flags = descriptor->flags;
    asset_bytes = descriptor->data;
    descriptor->flags = (uint16)(flags & 0xFFF3);
    if (asset_bytes)
    {
        if (!(flags & 1))
        {
            heap_release(descriptor->reservation);
            {
                uintptr begin = (uintptr)asset_bytes;
                uint32 bytes = descriptor->file_bytes;
                /* Retire CPU byte loans while keeping uploaded image metadata */
                for (uint32 image_index = 0; image_index < 300; ++image_index)
                {
                    RESOURCE_IMAGE *image = resource_images + image_index;
                    uintptr pointer = (uintptr)image->data;
                    if (pointer >= begin && pointer - begin < bytes)
                    {
                        image->data = NULL;
                        image->data_bytes = 0;
                    }
                }
                RESOURCE_DECODE_QUEUE *queues[2] = {&resource_decode_queues.before_draw, &resource_decode_queues.after_draw};
                for (uint32 queue_index = 0; queue_index < 2; ++queue_index)
                {
                    RESOURCE_DECODE_QUEUE *queue = queues[queue_index];
                    XASSERT(queue->count <= 6);

                    for (uint32 job_index = 0; job_index < queue->count; ++job_index)
                    {
                        RESOURCE_DECODE_JOB *job = queue->jobs + job_index;
                        uintptr pointer = (uintptr)job->payload;
                        if (pointer >= begin && pointer - begin < bytes)
                        {
                            job->payload = NULL;
                            job->payload_bytes = 0;
                        }
                    }
                }
            }
            free(asset_bytes);
        }
        descriptor->data = NULL;
        descriptor->reservation = 0;
        descriptor->file_bytes = 0;
        descriptor->flags = (uint16)(descriptor->flags & 0xFFFE);
    }
    switch ((uint32)descriptor->kind)
    {
        case 3u:
            subtype = descriptor->subtype;
            if (subtype == 1 || subtype == 2 || subtype == 3)
            {
                slot = subtype == 1 ? &menu_font_ids[0] : subtype == 2 ? &menu_font_ids[2] : &menu_font_ids[1];
                uint32 font_slot_id = (*slot);
                if (font_slot_id != UINT32_MAX)
                {
                    XASSERT(font_slot_id < FONT_SLOT_COUNT);

                    font_slots[font_slot_id].reservation = 0;
                    font_slots[font_slot_id].header = NULL;
                }
                uint32 release_font_id = (*slot);
                if (release_font_id != UINT32_MAX)
                    font_release(release_font_id);
                *slot = UINT32_MAX;
            }
            break;
        case 4u:
            font_system.strings_reservation = NULL;
            localization_release();
            break;
        case 5u:
            menu_music_state.resource_active = (uint8)0;
            frontend_audio_close();
            break;
        case 6u:
            frontend_audio_stop(1);
            break;
        default:
            break;
    }
    return 1;
}

uint32 menu_assets_release(const sint16 *list)
{
    uint32 all_released = 1, id;
    FUNCTION_MARKER(0x80078E80, "RASHCDF.BIN");
    id = (uint32)*list;
    while (id != UINT32_MAX)
    {
        if (!all_released)
            break;
        all_released = menu_asset_release(id, 0);
        ++list;
        id = (uint32)*list;
    }
    return all_released;
}

static uint32 image_upload(RESOURCE_IMAGE *descriptor)
{
    FUNCTION_MARKER(0x80065768, "RASHCDF.BIN");
    PSX_RECT rect;
    const uint8 *pixels;
    uint32 bytes = descriptor->rectangle.w > 0 && descriptor->rectangle.h > 0 ? (uint32)descriptor->rectangle.w * (uint32)descriptor->rectangle.h * 2 : 0;
    rect = descriptor->rectangle;
    pixels = image_span(descriptor->data, descriptor->data_bytes, 16, bytes);
    return gpu_upload_native(&rect, (uint32 *)pixels);
}

/* Preserve publication order within the bounded native queue */
static void enqueue(RESOURCE_IMAGE *descriptor, const MENU_ANIMATED_SPRITE *rect, RESOURCE_DECODE_QUEUE *queue, uint32 kind)
{
    uint32 count = queue->count, y;
    RESOURCE_DECODE_JOB *job;
    XASSERT(count <= 6u);
    if (count >= 6)
        return;
    job = &queue->jobs[count];
    job->kind = kind;
    job->mode = 1;
    job->payload = descriptor->data;
    job->payload_bytes = descriptor->data_bytes;
    job->x = ((sint16)rect->x);
    y = ((sint16)rect->y);
    queue->count = count + 1;
    job->y = y;
}

static void enqueue_image(RESOURCE_IMAGE *descriptor, RESOURCE_DECODE_QUEUE *queue, uint32 kind)
{
    uint32 count = queue->count, y;
    RESOURCE_DECODE_JOB *job;
    XASSERT(count <= 6u);
    if (count >= 6)
        return;
    job = &queue->jobs[count];
    job->kind = kind;
    job->mode = 1;
    job->payload = descriptor->data;
    job->payload_bytes = descriptor->data_bytes;
    job->x = descriptor->rectangle.x;
    y = descriptor->rectangle.y;
    queue->count = count + 1;
    job->y = y;
}

static void enqueue_position(RESOURCE_IMAGE *descriptor, const PSX_RECT *position, RESOURCE_DECODE_QUEUE *queue, uint32 kind)
{
    uint32 count = queue->count, y;
    RESOURCE_DECODE_JOB *job;
    XASSERT(count <= 6u);
    if (count >= 6)
        return;
    job = &queue->jobs[count];
    job->kind = kind;
    job->mode = 1;
    job->payload = descriptor->data;
    job->payload_bytes = descriptor->data_bytes;
    job->x = position->x;
    y = position->y;
    queue->count = count + 1;
    job->y = y;
}

uint32 resource_image_prepare(RESOURCE_IMAGE *descriptor, uint32 id)
{
    FUNCTION_MARKER(0x8007A400, "RASHCDF.BIN");
    uint32 flags = descriptor->flags, y;
    const PSX_RECT *rect;
    if (!(flags & 0x10000000))
        return 0;
    if (flags & 0x40000000)
    {
        if (flags & 0x80000000)
        {
            if (flags & 0x20000000)
                return 1;
            rect = resource_image_position(id);
            enqueue_position(descriptor, rect, &resource_decode_queues.before_draw, 4);
            descriptor->flags |= 0x20000002;
            y = ((uint16)rect->y);
            descriptor->page = (uint16)((y & 0x100) >> 4 | ((uint32)((uint16)rect->x) & 0x3ff) >> 6 | 0x100 | 4 * (y & 0x200));
            descriptor->u = (uint16)(((sint16)((uint16)rect->x)) % 64);
            descriptor->v = (uint16)(((sint16)((uint16)rect->y)) % 256);
            descriptor->clut = (uint16)0;
            return 1;
        }
        rect = resource_image_position(id);
        enqueue_position(descriptor, rect, &resource_decode_queues.after_draw, 3);
        return 0;
    }
    if (!(flags & 0x20000000))
        image_upload(descriptor);
    return 1;
}

static void reset_animation(MENU_ANIMATED_SPRITE *sprite)
{
    sprite->frame_index = (uint8)0;
    sprite->delay_ticks = (uint8)0;
    sprite->u_offset = (uint8)0;
    sprite->v_offset = (uint8)0;
}

uint32 menu_draw_animated_sprite(MENU_ANIMATED_SPRITE *sprite, uint32 *link, uint32 command)
{
    uint32 id, index, flags;
    RESOURCE_IMAGE *descriptor;
    RENDER_CONTEXT *context;
    uint8 *packet;
    uint32 y;
    FUNCTION_MARKER(0x800705DC, "RASHCDF.BIN");
    id = sprite->image_id;
    for (index = 0; index < 300; ++index)
    {
        if (resource_image_tags[index] == id)
            break;
    }
    if (index == 300)
        return 1;
    descriptor = resource_images + index;
    flags = descriptor->flags;
    if (!(flags & 0x10000000))
        return 1;
    if (flags & 0x00100000)
    {
        if (resource_image_cache.primary_tag != id)
        {
            resource_image_cache.primary_tag = id;
            descriptor->flags &= 0xDFFFFFFF;
        }
        flags = descriptor->flags;
    }
    if (flags & 0x40000000)
    {
        if (!(flags & 0x80000000))
        {
            enqueue(descriptor, sprite, &resource_decode_queues.after_draw, 3);
            return 1;
        }
        if (!(flags & 0x20000000))
        {
            enqueue_image(descriptor, &resource_decode_queues.before_draw, 4);
            y = ((uint16)descriptor->rectangle.y);
            descriptor->flags |= 0x20000002;
            descriptor->page = (uint16)((y & 0x100) >> 4 | ((uint32)((uint16)descriptor->rectangle.x) & 0x3FF) >> 6 | 0x100 | (y & 0x200) << 2);
            descriptor->u = (uint16)(descriptor->rectangle.x % 64);
            descriptor->v = (uint16)((sint32)(uint32)descriptor->rectangle.y % 256);
            descriptor->clut = (uint16)0;
        }
    }
    else if (!(flags & 0x20000000))
    {
        image_upload(descriptor);
        descriptor->flags |= 0x20000000;
    }
    if (command == 1 || command == 3)
    {
        uint32 sprite_flags = sprite->flags;
        reset_animation(sprite);
        sprite->flags = ((uint8)(sprite_flags & 0x5F | (command == 3 ? 0x20 : 0)));
    }
    else if (command == 2)
        sprite->flags = ((uint8)(sprite->flags | 0x20));
    if (!(sprite->flags & 0x20))
    {
        if (sprite->frame_delay < (uint32)sprite->delay_ticks)
        {
            uint32 frame_idx = sprite->frame_index;
            sprite->delay_ticks = (uint8)0;
            frame_idx = frame_idx + 1 & 0xFF;
            sprite->frame_index = ((uint8)frame_idx);
            if (frame_idx >= (uint32)sprite->frame_count)
                sprite->flags = ((uint8)(sprite->flags | 0xA0));
            else
            {
                uint32 u_offset = sprite->u_offset;
                u_offset = u_offset + sprite->frame_width & 0xFF;
                sprite->u_offset = ((uint8)u_offset);
                if ((sint32)u_offset >= descriptor->rectangle.w)
                {
                    uint32 v_offset = sprite->v_offset;
                    v_offset += sprite->frame_height;
                    sprite->u_offset = (uint8)0;
                    sprite->v_offset = ((uint8)v_offset);
                }
            }
        }
    }
    flags = sprite->flags;
    if (flags & 0x80)
    {
        if (flags & 0x10)
        {
            reset_animation(sprite);
            sprite->flags = ((uint8)(flags & 0x5F));
        }
        else if (flags & 0x40)
        {
            uint32 sprite_flags = sprite->flags;
            reset_animation(sprite);
            sprite->flags = ((uint8)(sprite_flags & 0x7F | 0x20));
        }
        else
            return 1;
    }
    if (!(sprite->flags & 0x20))
        sprite->delay_ticks = ((uint8)(sprite->delay_ticks + 1));
    context = cur_render_context;
    packet = context->packet_cursor;
    if ((sint64)(packet - context->packet_storage) + 24 >= packet_queue.limit_offset)
    {
        packet = packet_queue_reserve(packet, 24);
        context = cur_render_context;
        context->packet_cursor = packet;
    }
    context = cur_render_context;
    packet = context->packet_cursor;
    XASSERT(context->packet_storage && 24u <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (24u));

    context->packet_cursor = packet + 24;
    XASSERT(context->packet_storage && 24 <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (24));

    uint32 *commands = (uint32 *)packet;
    /* The leading E1 command occupies the sprite view's unused tag */
    SPRT *sprt = (SPRT *)(commands + 1);
    uint32 *ordering_tag = link;
    commands[0] = *ordering_tag | 0x05000000;
    commands[1] = descriptor->page & 0x9FF | 0xE1000200;
    sprt->p[0].attr = descriptor->clut;
    sprt->rgbc.rgbc = sprite->color | 0x64000000;
    sprt->p[0].xy.x = sprite->x;
    sprt->p[0].xy.y = sprite->y;
    uint32 base_u = (uint8)descriptor->u;
    sprt->p[0].uv.u = (uint8)(base_u + sprite->u_offset);
    uint32 base_v = (uint8)descriptor->v;
    sprt->p[0].uv.v = (uint8)(base_v + sprite->v_offset);
    sprt->w = sprite->frame_width;
    sprt->h = sprite->frame_height;
    *ordering_tag = gpu_packet_link((uintptr)packet);
    return 1;
}

static void decoder_prepare(void)
{
    FUNCTION_MARKER(0x8005F9B0, "RASHCDF.BIN");
    resource_vlc_configure(NULL);
    DecDCTReset(0);
}

static uint32 decoder_release(void)
{
    HEAP_BLOCK *reservation;
    uint32 release_status;

    FUNCTION_MARKER(0x8005F9D8, "RASHCDF.BIN");
    release_status = resource_vlc_close();
    reservation = resource_decoder.workspace_reservation;
    if (reservation)
        release_status = heap_release(reservation);
    resource_decoder.workspace_reservation = 0;
    if (resource_decoder.workspace)
    {
        RESOURCE_DECODE_WORKSPACE *workspace = resource_decoder.workspace;
        XASSERT(read_job_state.count <= 49u && read_job_state.read_idx < 50u);

        if (read_job_state.read_pending && read_job_state.active)
        {
            XASSERT(read_job_state.active->buffer != (void *)workspace);
            XASSERT(!(read_job_state.active->buffer == workspace));
        }
        for (uint32 idx = 0; idx < read_job_state.count; ++idx)
        {
            const READ_JOB *job = read_job_state.jobs + (read_job_state.read_idx + idx) % 50;
            XASSERT(job->buffer != (void *)workspace);
            XASSERT(!(job->buffer == workspace));
        }
        uint32 read_idx = audio_transfer_state.read_idx;
        uint32 write_idx = audio_transfer_state.write_idx;
        XASSERT(read_idx < 8u && write_idx < 8u);

        uint32 count = write_idx - read_idx & 7;
        /* The active request has already copied its source into SPU RAM */
        uint32 pending_begin = audio_transfer_state.busy && count ? 1 : 0;
        for (uint32 idx = pending_begin; idx < count; ++idx)
        {
            uintptr payload = (uintptr)audio_transfer_state.entries[read_idx + idx & 7].payload;
            uintptr workspace_base = (uintptr)workspace;
            uint32 borrowed = payload >= workspace_base && payload - workspace_base < sizeof(*workspace);
            XASSERT(!borrowed);
        }
        if (resource_decoder.frame.active)
        {
            XASSERT(!resource_decoder.frame.pending_release);

            resource_decoder.frame.pending_release = workspace;
        }
        else
            free(workspace);
        resource_decoder.workspace = NULL;
    }
    return release_status;
}

static uint32 decoder_acquire(void)
{
    FUNCTION_MARKER(0x8005F81C, "RASHCDF.BIN");
    XASSERT(!resource_decoder.frame.pending_release);

    if (!resource_decoder.workspace)
    {
        resource_decoder.workspace_reservation = heap_alloc(RESOURCE_DECODE_WORKSPACE_BYTES, 0);
        if (resource_decoder.workspace_reservation)
        {
            resource_decoder.workspace = malloc(sizeof(*resource_decoder.workspace));
            XASSERT(resource_decoder.workspace);
        }
    }
    resource_vlc_init();
    if (resource_decoder.workspace)
    {
        decoder_prepare();
        return 1;
    }
    decoder_release();
    return 0;
}

uint32 resource_decoder_enable(uint32 enabled)
{
    FUNCTION_MARKER(0x8005FABC, "RASHCDF.BIN");
    decoder_acquire();
    return decoder_start(resource_decoder.workspace, enabled);
}

#pragma pack(push, 1)

typedef struct RESOURCE_IMAGE_DIRECTORY_ENTRY
{
    uint32 tag, offset;
} RESOURCE_IMAGE_DIRECTORY_ENTRY;

typedef struct RESOURCE_IMAGE_CHUNK_HEADER
{
    uint32 format_next;
    uint16 width, height;
    uint32 retained8;

    union
    {
        uint32 placement;

        struct
        {
            uint16 palette_x, palette_y;
        };
    };
} RESOURCE_IMAGE_CHUNK_HEADER;

#pragma pack(pop)

typedef char image_directory_wire_layout[(sizeof(RESOURCE_IMAGE_DIRECTORY_ENTRY) == 8 && offsetof(RESOURCE_IMAGE_DIRECTORY_ENTRY, offset) == 4) ? 1 : -1];
typedef char image_chunk_wire_layout[(sizeof(RESOURCE_IMAGE_CHUNK_HEADER) == 16 && offsetof(RESOURCE_IMAGE_CHUNK_HEADER, width) == 4 && offsetof(RESOURCE_IMAGE_CHUNK_HEADER, height) == 6 && offsetof(RESOURCE_IMAGE_CHUNK_HEADER, placement) == 12 && offsetof(RESOURCE_IMAGE_CHUNK_HEADER, palette_y) == 14) ? 1 : -1];

static uint32 find_image_idx(uint32 tag)
{
    uint32 index;
    for (index = 0; index < 300; ++index)
    {
        if (resource_image_tags[index] == tag)
            break;
    }
    return index;
}

static uint32 bind_image_texture(MENU_ASSET *descriptor, const uint8 *chunk_bytes, uint32 available_bytes, const uint32 *tag_address, uint32 tag, uint32 flags, uint32 y)
{
    uint32 index = find_image_idx(tag);
    RESOURCE_IMAGE *entry;
    uint16 encoded;
    uint32 width;
    uint32 height;
    if (index == 300)
        return 300;
    entry = resource_images + index;
    entry->data = chunk_bytes;
    entry->data_bytes = available_bytes;
    if (tag_address)
        tag = *tag_address;
    entry->flags = flags;
    entry->tag = tag;
    memcpy(&encoded, image_span(chunk_bytes, entry->data_bytes, 8, 2), sizeof(encoded));
    width = encoded;
    width = width >> 8 | (width & 255) << 8;
    entry->rectangle.w = ((uint16)width);
    memcpy(&encoded, image_span(chunk_bytes, entry->data_bytes, 10, 2), sizeof(encoded));
    height = encoded;
    entry->rectangle.x = ((uint16)512);
    entry->rectangle.y = ((uint16)y);
    height = height >> 8 | (height & 255) << 8;
    entry->rectangle.h = ((uint16)height);
    return height;
}

static uint32 bind_image_rect(const uint32 *tag_address, uint32 tag, uint32 splash_order)
{
    uint32 index = find_image_idx(tag);
    RESOURCE_IMAGE *entry;
    const PSX_RECT *rect;
    uint32 y;
    uint32 height;
    if (index == 300)
        return 300;
    entry = resource_images + index;
    if (splash_order)
    {
        entry->tag = tag;
        entry->data = NULL;
        entry->data_bytes = 0;
        entry->flags = 0xC0200002;
    }
    else
    {
        entry->data = NULL;
        entry->data_bytes = 0;
        tag = *tag_address;
        entry->flags = 0xC0200002;
        entry->tag = tag;
        tag = *tag_address;
    }
    rect = resource_image_position(tag);
    y = ((uint16)rect->y);
    entry->page = ((uint16)((y & 0x100) >> 4 | ((uint32)((uint16)rect->x) & 0x3FF) >> 6 | 0x100 | (y & 0x200) << 2));
    entry->u = ((uint16)((sint32)(uint32)rect->x % 64));
    entry->v = ((uint16)((sint32)(uint32)rect->y % 256));
    entry->clut = ((uint16)0);
    entry->rectangle.x = rect->x;
    entry->rectangle.y = rect->y;
    entry->rectangle.w = rect->w;
    height = ((uint16)rect->h);
    entry->rectangle.h = ((uint16)height);
    return height;
}

static uint32 images_bind_group(MENU_ASSET *descriptor)
{
    uint32 chunk_size_be;

    FUNCTION_MARKER(0x80076370, "RASHCDF.BIN");
    uint32 subtype = descriptor->subtype;
    const uint8 *chunk_bytes, *file_base;
    uint32 offset = 0;
    uint32 index;
    uint32 texture_height;
    uint32 flags;
    uint32 y;
    if (subtype >= 24)
        return 0x80060000;
    file_base = chunk_bytes = descriptor->data;
    flags = subtype < 5 ? 0xD0200000 : (subtype < 7 ? 0xD0800000 : 0xD0400000);
    y = subtype < 5 ? 0 : (subtype < 7 ? 480 : 256);
    if (subtype == 6)
        return bind_image_texture(descriptor, chunk_bytes, descriptor->file_bytes - offset, 0, 0x524C5443, flags, y);
    texture_height = 300;
    for (index = 0; index < resource_image_tag_groups[subtype].count; ++index)
    {
        const uint32 *tag_address = resource_image_tag_groups[subtype].tags + index;
        if (index)
        {
            uint32 step;
            image_span(file_base, descriptor->file_bytes, offset, 8);
            memcpy(&chunk_size_be, image_span(file_base, descriptor->file_bytes, offset + 4, 4), sizeof(chunk_size_be));
            step = chunk_size_be >> 24 | chunk_size_be >> 8 & 0xFF00 | (chunk_size_be & 0xFF00) << 8 | chunk_size_be << 24;
            XASSERT(step <= descriptor->file_bytes - offset);

            offset += step;
            chunk_bytes = image_span(file_base, descriptor->file_bytes, offset, 0);
        }
        texture_height = bind_image_texture(descriptor, chunk_bytes, descriptor->file_bytes - offset, tag_address, *tag_address, flags, y);
    }
    if (subtype == 0)
        return bind_image_rect(0, 0x484C5053, 1);
    if (subtype == 2 || subtype == 4)
    {
        const uint32 *rect_tags = subtype == 2 ? resource_image_tag_groups[1].tags : resource_image_group_tags + 2;
        uint32 rect_count = subtype == 2 ? 2 : 5;
        for (index = 0; index < rect_count; ++index)
        {
            const uint32 *tag_address = rect_tags + index;
            bind_image_rect(tag_address, *tag_address, 0);
        }
        return 0;
    }
    if (subtype == 3)
        return texture_height;
    return 0;
}

static uint32 image_tag_has_extra_flag(uint32 tag)
{
    FUNCTION_MARKER(0x8007A618, "RASHCDF.BIN");
    switch (tag)
    {
        case 0x53414853:
        case 0x53414353:
        case 0x5341424A:
        case 0x53414848:
        case 0x53415243:
        case 0x53414F35:
        case 0x53415252:
        case 0x53415454:
            return 1;
        default:
            return 0;
    }
}

static uint32 images_bind_directory(MENU_ASSET *descriptor)
{
    uint32 shifted_flags = descriptor->flags >> 11;
    const uint8 *directory_bytes = descriptor->data;
    uint32 file_bytes = descriptor->file_bytes, upload = shifted_flags & 1;
    uint32 item = 0;
    uint32 entry_count;
    FUNCTION_MARKER(0x80065248, "RASHCDF.BIN");
    memcpy(&entry_count, image_span(directory_bytes, file_bytes, 8, 4), sizeof(entry_count));
    if ((sint32)entry_count <= 0)
        return shifted_flags;
    do
    {
        const RESOURCE_IMAGE_DIRECTORY_ENTRY *record;
        const RESOURCE_IMAGE_CHUNK_HEADER *image_header;
        const uint8 *image;
        uint32 image_offset, image_bytes;
        uint32 tag, index = 0, format;
        XASSERT(file_bytes >= 16 && item < (file_bytes - 16) / 8);

        record = (const RESOURCE_IMAGE_DIRECTORY_ENTRY *)image_span(directory_bytes, file_bytes, 16 + 8 * item, 8);
        image_offset = record->offset;
        image = image_span(directory_bytes, file_bytes, image_offset, 0);
        image_bytes = file_bytes - image_offset;
        image_header = (const RESOURCE_IMAGE_CHUNK_HEADER *)image;
        tag = record->tag;
        const PSX_RECT *rectangle_address;
        RESOURCE_IMAGE *entry;
        while (index < 300 && resource_image_tags[index] != tag)
        {
            ++index;
        }
        if (index != 300)
        {
            entry = resource_images + index;
            entry->tag = tag;
            format = *image_span(image, image_bytes, 0, 1);
            entry->data = image;
            entry->data_bytes = image_bytes;
            entry->format = (uint16)format;
            rectangle_address = resource_image_position(record->tag);
            if (rectangle_address)
            {
                format = *image_span(image, image_bytes, 0, 1);
                if (format == 0x40 || format == 0x41 || format == 0x42)
                {
                    uint32 packed_xy = ((uint16)rectangle_address->x) | (uint32)(uint16)rectangle_address->y << 16;
                    uint32 packed_wh = ((uint16)rectangle_address->w) | (uint32)(uint16)rectangle_address->h << 16;
                    uint32 width;
                    image_span(image, image_bytes, 4, 2);
                    width = image_header->width;
                    sint32 x;
                    uint32 page, flags;
                    (entry->rectangle.x = (sint16)packed_xy, entry->rectangle.y = (sint16)(packed_xy >> 16));
                    (entry->rectangle.w = (sint16)packed_wh, entry->rectangle.h = (sint16)(packed_wh >> 16));
                    x = entry->rectangle.x;
                    page = (uint16)entry->rectangle.y;
                    entry->rectangle.w = (sint16)width;
                    page = (page & 0x100) >> 4 | ((uint16)entry->rectangle.x & 0x3FF) >> 6 | (page & 0x200) << 2;
                    if (format == 0x41)
                        page |= 0x80;
                    else if (format == 0x42)
                        page |= 0x100;
                    image_span(image, image_bytes, 6, 2);
                    uint32 height = image_header->height;
                    entry->page = (uint16)page;
                    if (format == 0x42)
                        entry->clut = (uint16)0;
                    entry->rectangle.h = (sint16)height;
                    x %= 64;
                    entry->u = (uint16)((uint32)x * (format == 0x40 ? 4 : format == 0x41 ? 2 : 1));
                    flags = entry->flags;
                    entry->v = (uint16)(entry->rectangle.y % 256);
                    if (format != 0x40)
                    {
                        flags |= format == 0x41 ? 1 : 2;
                        entry->flags = flags;
                    }
                    if (upload)
                    {
                        PSX_RECT rectangle;
                        rectangle.x = entry->rectangle.x;
                        rectangle.y = entry->rectangle.y;
                        rectangle.w = entry->rectangle.w;
                        if (format == 0x40)
                            rectangle.w >>= 2;
                        else if (format == 0x41)
                            rectangle.w >>= 1;
                        rectangle.h = entry->rectangle.h;
                        LoadImagePSX(&rectangle, (uint32 *)image_span(image, image_bytes, 16, rectangle.w > 0 && rectangle.h > 0 ? (uint32)rectangle.w * (uint32)rectangle.h * 2 : 0));
                    }
                    if (format != 0x42)
                    {
                        uint32 offset;
                        image_span(image, image_bytes, 0, 4);
                        offset = image_header->format_next >> 8;
                        image_span(image, image_bytes, offset, 0);
                        image += offset;
                        image_bytes -= offset;
                        image_header = (const RESOURCE_IMAGE_CHUNK_HEADER *)image;
                        if (offset && *image_span(image, image_bytes, 0, 1) == 0x23 && upload)
                        {
                            PSX_RECT rectangle;
                            image_span(image, image_bytes, 12, 4);
                            rectangle.x = image_header->placement & 0xFFF;
                            image_span(image, image_bytes, 14, 2);
                            rectangle.y = image_header->palette_y & 0xFFF;
                            image_span(image, image_bytes, 4, 2);
                            rectangle.w = image_header->width;
                            image_span(image, image_bytes, 6, 2);
                            rectangle.h = image_header->height;
                            LoadImagePSX(&rectangle, (uint32 *)image_span(image, image_bytes, 16, rectangle.w > 0 && rectangle.h > 0 ? (uint32)rectangle.w * (uint32)rectangle.h * 2 : 0));
                            image_span(image, image_bytes, 12, 4);
                            entry->clut = (uint16)((image_header->placement >> 16 & 0xFFF) << 6 | image_header->placement >> 4 & 63);
                        }
                    }
                }
                {
                    uint32 flags = entry->flags | 0x10000000;
                    entry->flags = flags;
                    entry->flags = (upload ? flags | 0x20000000 : flags & 0xDFFFFFFF);
                    if (image_tag_has_extra_flag(entry->tag))
                        entry->flags |= 0x100000;
                }
            }
        }
        ++item;
        memcpy(&entry_count, image_span(directory_bytes, file_bytes, 8, 4), sizeof(entry_count));
    } while ((sint32)item < (sint32)entry_count);
    return 0;
}

static void release_image_tags(const uint32 *tags, uint32 count)
{
    uint32 index;
    for (index = 0; index < count; ++index)
    {
        uint32 tag = tags[index];
        uint32 entry;
        for (entry = 0; entry < 300; ++entry)
        {
            if (resource_image_tags[entry] == tag)
                break;
        }
        if (entry != 300)
        {
            RESOURCE_IMAGE *flags = resource_images + entry;
            flags->flags &= ~0x10000000;
        }
    }
}

static void release_image_subtype(uint32 subtype)
{
    uint32 id;
    if (subtype == 22)
    {
        release_image_tags(resource_image_tag_groups[22].tags, 57);
        id = 16;
    }
    else if (subtype == 23)
    {
        release_image_tags(resource_image_tag_groups[23].tags, 36);
        id = 15;
    }
    else
    {
        release_image_tags(resource_image_group_tags + 2, 5);
        release_image_tags(resource_image_tag_groups[4].tags, 12);
        id = 8;
    }
    menu_asset_release(id, 1);
}

static void append_asset_path(char path[128], uint32 *length, const char *source)
{
    for (;;)
    {
        uint32 character = (uint8)*source++;
        if (!character)
        {
            path[*length] = '\0';
            return;
        }
        /* TODO The original formatter assumes both strings fit its local buffer */
        XASSERT(*length < 127);
        path[(*length)++] = (char)character;
    }
}

uint32 menu_asset_load(sint16 id, uint32 wait)
{
    MENU_ASSET *descriptor;
    uint32 allocation_size = 0, handle;
    uint8 *asset_bytes;
    READ_JOB read_job = {0};
    uint32 path_length = 0;
    char path[128];

    FUNCTION_MARKER(0x800782B0, "RASHCDF.BIN");
    if (id >= 37)
        return 0;
    descriptor = menu_assets + id;
    if (descriptor->flags & 0xE)
        return 1;
    if ((uint32)descriptor->kind == 5)
    {
        frontend_audio_init();
        menu_music_state.resource_active = ((uint8)1);
        descriptor->flags = ((uint16)(descriptor->flags | 4));
        return 1;
    }
    if ((uint32)descriptor->kind == 6)
        return 1;
    if ((uint32)descriptor->kind == 2)
    {
        sint32 prev_subtype = ((sint8)menu_asset_loader.shared_subtype[0]);
        switch ((uint32)descriptor->subtype)
        {
            case 4:
                if (prev_subtype == 22 || prev_subtype == 23)
                    release_image_subtype(prev_subtype);
                menu_asset_loader.shared_subtype[0] = ((uint8)4);
                allocation_size = 250000;
                break;
            case 22:
                if (prev_subtype == 23 || prev_subtype == 4)
                    release_image_subtype(prev_subtype);
                menu_asset_loader.shared_subtype[0] = ((uint8)22);
                allocation_size = 250000;
                break;
            case 23:
                if (prev_subtype == 22 || prev_subtype == 4)
                    release_image_subtype(prev_subtype);
                menu_asset_loader.shared_subtype[0] = ((uint8)23);
                allocation_size = 250000;
                break;
            case 8:
                if (((sint8)menu_asset_loader.shared_subtype[1]) == 14)
                {
                    release_image_tags(resource_image_tag_groups[14].tags, 6);
                    menu_asset_release(19, 1);
                }
                menu_asset_loader.shared_subtype[1] = ((uint8)8);
                allocation_size = 50000;
                break;
            case 14:
                if (((sint8)menu_asset_loader.shared_subtype[1]) == 8)
                {
                    release_image_tags(resource_image_tag_groups[8].tags, 8);
                    menu_asset_release(12, 1);
                }
                menu_asset_loader.shared_subtype[1] = ((uint8)14);
                allocation_size = 50000;
                break;
            default:
                break;
        }
    }
    append_asset_path(path, &path_length, menu_asset_path_prefix);
    append_asset_path(path, &path_length, descriptor->filename);

    handle = data_file_open_device(path, data_file_service.default_device);
    descriptor->handle = handle;
    if (((sint32)handle) < 0)
        return 1;
    descriptor->file_bytes = data_file_get_size(handle);
    if (!allocation_size)
        allocation_size = descriptor->file_bytes;
    if (descriptor->file_bytes > allocation_size)
        descriptor->file_bytes = allocation_size;
    descriptor->size = allocation_size;
    if (descriptor->flags & 0x100 && menu_asset_loader.alloc_remaining >= allocation_size)
    {
        descriptor->data = menu_asset_loader.alloc_cursor;
        descriptor->reservation = 0;
        menu_asset_loader.alloc_remaining -= allocation_size;
        if (descriptor->size)
            menu_asset_loader.alloc_cursor += descriptor->size;
        descriptor->flags = ((uint16)(descriptor->flags | 1));
    }
    else
    {
        descriptor->reservation = heap_alloc(allocation_size, 1);
        asset_bytes = NULL;
        if (descriptor->reservation)
        {
            asset_bytes = malloc(allocation_size ? allocation_size : 1);
            XASSERT(asset_bytes);
        }
        descriptor->data = asset_bytes;
    }
    if (!descriptor->data)
        goto failed_read;
    read_job.kind = 512;
    read_job.handle = descriptor->handle;
    read_job.token = id;
    read_job.callback = read_job_complete_resource;
    read_job.size = descriptor->size;
    read_job.buffer = descriptor->data;
    descriptor->flags = ((uint16)(descriptor->flags | 8));

    if (read_jobs_enqueue(&read_job) == 0xFFFFFF9C)
    {
        if (read_jobs_wait(2))
        {
            menu_frame_state.idle_ticks = 0;
            descriptor->flags = ((uint16)(descriptor->flags & 0xFFF7));
            goto failed_read;
        }
        if (read_jobs_enqueue(&read_job) == 0xFFFFFF9C)
        {
            descriptor->flags = ((uint16)(descriptor->flags & 0xFFF7));
            goto failed_read;
        }
    }
    if (descriptor->flags & 0x200 || wait)
    {
        read_jobs_wait(2);
        menu_frame_state.idle_ticks = 0;
    }
    return 1;

failed_read:
    data_file_close_handle(descriptor->handle);
    descriptor->handle = UINT32_MAX;
    if (!(descriptor->flags & 1))
    {
        if (descriptor->reservation)
            heap_release(descriptor->reservation);
        free(descriptor->data);
    }
    descriptor->data = NULL;
    descriptor->reservation = 0;
    descriptor->file_bytes = 0;
    descriptor->flags &= ~(1 | 8u);
    return 1;
}

uint32 menu_asset_complete(MENU_ASSET *descriptor)
{
    uint32 flags = descriptor->flags;

    FUNCTION_MARKER(0x800781A8, "RASHCDF.BIN");
    if (!(flags & 8))
        return 0;
    data_file_close_handle(descriptor->handle);
    flags = descriptor->flags;
    descriptor->handle = (UINT32_MAX);
    descriptor->flags = ((uint16)((flags | 4) & 0xFFF7));
    switch ((uint32)descriptor->kind)
    {
        case 1:
            images_bind_directory(descriptor);
            break;
        case 2:
            images_bind_group(descriptor);
            break;
        case 3:
            font_register_menu(descriptor);
            break;
        case 4:
            localization_bind(descriptor->data, descriptor->file_bytes, descriptor->reservation);
            break;
        default:
            break;
    }
    uint32 defer_release = descriptor->flags & 0x400;
    if (defer_release)
    {
        uint32 count = menu_asset_loader.deferred_count;
        menu_asset_loader.deferred[count] = descriptor;
        menu_asset_loader.deferred_count = count + 1;
        return 0x800A0970;
    }
    return defer_release;
}

uint32 resource_image_prepare_background(RESOURCE_IMAGE *descriptor, uint32 id)
{
    uint32 target_tags[4] = {0x4C554742, 0x52554742, 0x4C4C4742, 0x524C4742};
    uint32 search_tags[4];
    uint32 part, index, cached_tag, prepare_status = 1;
    RESOURCE_IMAGE *image;
    uint32 alternate = id == 0x32434142;
    FUNCTION_MARKER(0x80078F44, "RASHCDF.BIN");
    switch (id)
    {
        case 0x32434142u:
            target_tags[0] = 0x4C553242;
            target_tags[1] = 0x52553242;
            target_tags[2] = 0x4C4C3242;
            target_tags[3] = 0x524C3242;
            break;
        case 0x484C5053u:
            target_tags[0] = 0x4C55474C;
            target_tags[1] = 0x5255474C;
            target_tags[2] = 0x4C4C474C;
            target_tags[3] = 0x524C474C;
            break;
        case 0x31304744u:
            target_tags[1] = 0x52553144;
            target_tags[2] = 0x4C544744;
            target_tags[3] = 0x524C3144;
            break;
        case 0x32304744u:
            target_tags[1] = 0x52553244;
            target_tags[2] = 0x4C544744;
            target_tags[3] = 0x524C3244;
            break;
        case 0x33304744u:
            target_tags[1] = 0x52553344;
            target_tags[2] = 0x4C544744;
            target_tags[3] = 0x524C3344;
            break;
        case 0x31304E41u:
            target_tags[1] = 0x52553153;
            target_tags[2] = 0x4B485344;
            target_tags[3] = 0x524C3153;
            break;
        case 0x32304E41u:
            target_tags[1] = 0x52553253;
            target_tags[2] = 0x4B485344;
            target_tags[3] = 0x524C3253;
            break;
    }
    for (part = 0; part < 4; ++part)
    {
        search_tags[part] = target_tags[part];
    }
    if (alternate)
    {
        search_tags[0] = 0x4C554742;
        search_tags[1] = 0x52554742;
        search_tags[2] = 0x4C4C4742;
    }
    for (part = 0; part < 4; ++part)
    {
        cached_tag = resource_image_cache.background_quadrants[part];
        if (cached_tag == target_tags[part] || alternate && part < 3 && cached_tag == search_tags[part])
            continue;
        for (index = 0; index < 300; ++index)
        {
            if (resource_image_tags[index] == search_tags[part])
                break;
        }
        if (index == 300)
            continue;
        image = resource_images + index;
        image->flags &= 0xDFFFFFFF;
        prepare_status = resource_image_prepare(image, target_tags[part]);
        if (prepare_status != 1)
            return prepare_status;
        if (alternate && part == 3)
        {
            resource_image_cache.background_quadrants[0] = target_tags[0];
            resource_image_cache.background_quadrants[1] = target_tags[1];
            resource_image_cache.background_quadrants[2] = target_tags[2];
        }
        resource_image_cache.background_quadrants[part] = target_tags[part];
    }
    resource_image_cache.background_tag = id;
    return prepare_status;
}

/* IDA draft reduced to ID/address switch by exact MIPS interval audit.
 * See status/menu/resource-lookup/audit.json; second original argument unused. */

const uint32 resource_image_tags[300] = {0x4E4E5442, 0x484E5442, 0x57414C42, 0x57415242, 0x4E544253, 0x48544253, 0x57524155, 0x57524144, 0x5752414C, 0x57524152, 0x484C5053, 0x4C55474C, 0x5255474C, 0x4C4C474C, 0x524C474C, 0x31434142, 0x32434142, 0x31304744, 0x32304744, 0x33304744, 0x31304E41, 0x32304E41, 0x4C554742, 0x52554742, 0x4C4C4742, 0x524C4742, 0x4C553242, 0x52553242, 0x4C4C3242, 0x524C3242, 0x4C544744, 0x4B485344, 0x52553144, 0x524C3144, 0x52553244, 0x524C3244, 0x52553344, 0x524C3344, 0x52553153, 0x524C3153, 0x52553253, 0x524C3253, 0x45564946, 0x53504F43, 0x4C554B53, 0x454D4954, 0x4E49414D, 0x544C554D, 0x4E54504F, 0x544C5352, 0x53504152, 0x52414353, 0x4C474E53, 0x59505254, 0x4C49414A, 0x44414F4C, 0x45564153, 0x53494F4E, 0x454B554A, 0x524C5443, 0x44455243, 0x524E4E57, 0x52534F4C, 0x44545342, 0x444B5257, 0x504C564C, 0x474C5252, 0x474C424A, 0x474C4F35, 0x474C5454, 0x474C4848, 0x474C5243, 0x474C4353, 0x474C4853, 0x474C5954,
                                         0x474C4E43, 0x504C5447, 0x504C5444, 0x504C424A, 0x45525153, 0x47495254, 0x4C435243, 0x585F504A, 0x4455504A, 0x524C504A, 0x4B48434E, 0x42554C43, 0x444F4F57, 0x52414243, 0x4E414843, 0x45504950, 0x444F5250, 0x4E555453, 0x59525053, 0x4F4C4148, 0x53415252, 0x5341424A, 0x53414F35, 0x53415454, 0x53414848, 0x53415243, 0x53414353, 0x53414853, 0x44474E47, 0x4B474E47, 0x31534544, 0x32534544, 0x33534544, 0x3146414B, 0x3246414B, 0x3346414B, 0x31524744, 0x32524744, 0x31544C44, 0x32544C44, 0x31504344, 0x32504344, 0x3152474B, 0x3252474B, 0x31544C4B, 0x32544C4B, 0x3150434B, 0x3250434B, 0x31415053, 0x32415053, 0x33415053, 0x31425053, 0x32425053, 0x33425053, 0x31415243, 0x32415243, 0x33415243, 0x31425243, 0x32425243, 0x33425243, 0x31535053, 0x32535053, 0x33535053, 0x31535243, 0x32535243, 0x33535243, 0x31504F43, 0x32504F43, 0x33504F43, 0x31305250, 0x32305250, 0x33305250, 0x34305250, 0x35305250, 0x36305250,
                                         0x31304C4A, 0x32304C4A, 0x33304C4A, 0x34304C4A, 0x35304C4A, 0x36304C4A, 0x53444C4A, 0x414B4C4A, 0x31305345, 0x32305345, 0x33305345, 0x34305345, 0x35305345, 0x36305345, 0x31305542, 0x32305542, 0x33305542, 0x34305542, 0x35305542, 0x36305542, 0x37305542, 0x38305542, 0x39305542, 0x30315542, 0x31315542, 0x31304F4C, 0x32304F4C, 0x33304F4C, 0x34304F4C, 0x35304F4C, 0x31304E57, 0x32304E57, 0x33304E57, 0x34304E57, 0x35304E57, 0x31305257, 0x32305257, 0x33305257, 0x34305257, 0x35305257, 0x3130424A, 0x3230424A, 0x3330424A, 0x3430424A, 0x3530424A, 0x3630424A, 0x3730424A, 0x3830424A, 0x31305450, 0x32305450, 0x31305053, 0x32305053, 0x31305346, 0x32305346, 0x33305346, 0x34305346, 0x35305346, 0x36305346, 0x37305346, 0x38305346, 0x39305346, 0x30315346, 0x31315346, 0x32315346, 0x33315346, 0x34315346, 0x35315346, 0x36315346, 0x37315346, 0x38315346, 0x39315346, 0x30325346, 0x31325346, 0x32325346, 0x33325346,
                                         0x34325346, 0x35325346, 0x36325346, 0x37325346, 0x38325346, 0x39325346, 0x30335346, 0x38335346, 0x39335346, 0x30345346, 0x31345346, 0x32345346, 0x33345346, 0x34345346, 0x35345346, 0x36345346, 0x37345346, 0x38345346, 0x39345346, 0x30355346, 0x31355346, 0x32355346, 0x33355346, 0x34355346, 0x35355346, 0x36355346, 0x37355346, 0x38355346, 0x39355346, 0x30365346, 0x31365346, 0x32365346, 0x33365346, 0x34365346, 0x31305353, 0x32305353, 0x33305353, 0x34305353, 0x35305353, 0x36305353, 0x37305353, 0x38305353, 0x39305353, 0x30315353, 0x31315353, 0x32315353, 0x33315353, 0x34315353, 0x35315353, 0x36315353, 0x37315353, 0x38315353, 0x38335353, 0x39335353, 0x30345353, 0x31345353, 0x32345353, 0x33345353, 0x34345353, 0x35345353, 0x36345353, 0x37345353, 0x38345353, 0x39345353, 0x30355353, 0x31355353, 0x32355353, 0x33355353, 0x34355353, 0x35355353, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000};

const uint32 resource_image_group_tags[284] = {0x32434142, 0x31434142, 0x31304744, 0x32304744, 0x33304744, 0x31304E41, 0x32304E41, 0x4C55474C, 0x5255474C, 0x4C4C474C, 0x524C474C, 0x4C554742, 0x52554742, 0x4C4C4742, 0x524C4742, 0x524C3242, 0x4C544744, 0x4B485344, 0x52553144, 0x524C3144, 0x52553244, 0x524C3244, 0x52553344, 0x524C3344, 0x52553153, 0x524C3153, 0x52553253, 0x524C3253, 0x45564946, 0x53504F43, 0x4C554B53, 0x4C49414A, 0x4E49414D, 0x544C554D, 0x4E54504F, 0x544C5352, 0x53504152, 0x52414353, 0x4C474E53, 0x59505254, 0x454D4954, 0x44414F4C, 0x45564153, 0x53494F4E, 0x454B554A, 0x44455243, 0x524E4E57, 0x52534F4C, 0x44545342, 0x444B5257, 0x504C564C, 0x474C5252, 0x474C5243, 0x474C4F35, 0x474C5454, 0x474C4848, 0x474C424A, 0x474C4353, 0x474C4853, 0x474C5954, 0x474C4E43, 0x504C5447, 0x504C5444, 0x504C424A, 0x44474E47, 0x4B474E47, 0x31534544, 0x32534544, 0x33534544, 0x3146414B, 0x3246414B,
                                               0x3346414B, 0x31524744, 0x31544C44, 0x31504344, 0x31304E57, 0x32304E57, 0x33304E57, 0x34304E57, 0x35304E57, 0x31305450, 0x31305053, 0x3152474B, 0x31544C4B, 0x3150434B, 0x31304E57, 0x32304E57, 0x33304E57, 0x34304E57, 0x35304E57, 0x31305450, 0x31305053, 0x32524744, 0x32544C44, 0x32504344, 0x32305450, 0x32305053, 0x31304F4C, 0x32304F4C, 0x33304F4C, 0x34304F4C, 0x35304F4C, 0x3252474B, 0x32544C4B, 0x3250434B, 0x32305450, 0x32305053, 0x31304F4C, 0x32304F4C, 0x33304F4C, 0x34304F4C, 0x35304F4C, 0x31415243, 0x32415243, 0x33415243, 0x31425243, 0x32425243, 0x33425243, 0x31415053, 0x32415053, 0x33415053, 0x31425053, 0x32425053, 0x33425053, 0x31535053, 0x32535053, 0x33535053, 0x31535243, 0x32535243, 0x33535243, 0x31504F43, 0x32504F43, 0x33504F43, 0x31305250, 0x32305250, 0x33305250, 0x34305250, 0x35305250, 0x36305250, 0x31304C4A, 0x32304C4A, 0x33304C4A,
                                               0x34304C4A, 0x35304C4A, 0x36304C4A, 0x53444C4A, 0x414B4C4A, 0x31305345, 0x32305345, 0x33305345, 0x34305345, 0x35305345, 0x36305345, 0x31305542, 0x32305542, 0x33305542, 0x34305542, 0x35305542, 0x36305542, 0x37305542, 0x38305542, 0x39305542, 0x30315542, 0x31315542, 0x31304F4C, 0x32304F4C, 0x33304F4C, 0x34304F4C, 0x35304F4C, 0x31304E57, 0x32304E57, 0x33304E57, 0x34304E57, 0x35304E57, 0x31305257, 0x32305257, 0x33305257, 0x34305257, 0x35305257, 0x3130424A, 0x3230424A, 0x3330424A, 0x3430424A, 0x3530424A, 0x3630424A, 0x3730424A, 0x3830424A, 0x31305450, 0x32305450, 0x31305053, 0x32305053, 0x31305346, 0x32305346, 0x33305346, 0x34305346, 0x35305346, 0x36305346, 0x37305346, 0x38305346, 0x39305346, 0x30315346, 0x31315346, 0x32315346, 0x33315346, 0x34315346, 0x35315346, 0x36315346, 0x37315346, 0x38315346, 0x39315346, 0x30325346, 0x31325346, 0x32325346,
                                               0x33325346, 0x34325346, 0x35325346, 0x36325346, 0x37325346, 0x38325346, 0x39325346, 0x30335346, 0x38335346, 0x39335346, 0x30345346, 0x31345346, 0x32345346, 0x33345346, 0x34345346, 0x35345346, 0x36345346, 0x37345346, 0x38345346, 0x39345346, 0x30355346, 0x31355346, 0x32355346, 0x33355346, 0x34355346, 0x35355346, 0x36355346, 0x37355346, 0x38355346, 0x39355346, 0x30365346, 0x31365346, 0x32365346, 0x33365346, 0x34365346, 0x31305353, 0x32305353, 0x33305353, 0x34305353, 0x35305353, 0x36305353, 0x37305353, 0x38305353, 0x39305353, 0x30315353, 0x31315353, 0x32315353, 0x33315353, 0x34315353, 0x35315353, 0x36315353, 0x37315353, 0x38315353, 0x38335353, 0x39335353, 0x30345353, 0x31345353, 0x32345353, 0x33345353, 0x34345353, 0x35345353, 0x36345353, 0x37345353, 0x38345353, 0x39345353, 0x30355353, 0x31355353, 0x32355353, 0x33355353, 0x34355353, 0x35355353};

const RESOURCE_IMAGE_TAG_GROUP resource_image_tag_groups[24] = {
    {resource_image_group_tags + 7,   4 },
    {resource_image_group_tags + 0,   2 },
    {resource_image_group_tags + 11,  4 },
    {resource_image_group_tags + 15,  1 },
    {resource_image_group_tags + 16,  12},
    {resource_image_group_tags + 28,  23},
    {0,                               1 },
    {resource_image_group_tags + 51,  13},
    {resource_image_group_tags + 64,  8 },
    {resource_image_group_tags + 72,  10},
    {resource_image_group_tags + 82,  10},
    {resource_image_group_tags + 92,  10},
    {resource_image_group_tags + 102, 10},
    {resource_image_group_tags + 112, 21},
    {resource_image_group_tags + 133, 6 },
    {resource_image_group_tags + 153, 11},
    {resource_image_group_tags + 164, 5 },
    {resource_image_group_tags + 169, 5 },
    {resource_image_group_tags + 174, 5 },
    {resource_image_group_tags + 139, 8 },
    {resource_image_group_tags + 147, 6 },
    {resource_image_group_tags + 179, 12},
    {resource_image_group_tags + 191, 57},
    {resource_image_group_tags + 248, 36},
};

static const PSX_RECT resource_image_positions[34] = {
    {512, 462, 164, 18 },
    {676, 462, 164, 18 },
    {674, 430, 38,  14 },
    {674, 446, 38,  14 },
    {512, 398, 54,  64 },
    {566, 398, 54,  64 },
    {636, 430, 38,  16 },
    {636, 446, 38,  16 },
    {620, 430, 16,  16 },
    {620, 446, 16,  16 },
    {512, 480, 336, 32 },
    {512, 0,   512, 240},
    {512, 256, 256, 112},
    {512, 368, 16,  12 },
    {538, 368, 16,  12 },
    {564, 368, 16,  12 },
    {590, 368, 16,  12 },
    {616, 368, 16,  12 },
    {642, 368, 16,  12 },
    {512, 0,   256, 128},
    {768, 0,   256, 128},
    {512, 128, 256, 128},
    {768, 128, 256, 128},
    {720, 96,  304, 144},
    {768, 256, 46,  32 },
    {768, 288, 46,  32 },
    {768, 320, 46,  32 },
    {768, 352, 46,  32 },
    {768, 384, 46,  32 },
    {814, 256, 46,  32 },
    {814, 288, 46,  32 },
    {814, 320, 46,  32 },
    {814, 352, 46,  32 },
    {814, 384, 46,  32 },
};

const PSX_RECT *resource_image_position(uint32 id)
{
    FUNCTION_MARKER(0x8007A6C0, "RASHCDF.BIN");
    switch (id)
    {
        case 0x4E4E5442:
            return &resource_image_positions[0];
        case 0x484E5442:
            return &resource_image_positions[1];
        case 0x4E544253:
            return &resource_image_positions[2];
        case 0x48544253:
            return &resource_image_positions[3];
        case 0x57414C42:
            return &resource_image_positions[4];
        case 0x57415242:
            return &resource_image_positions[5];
        case 0x57524155:
            return &resource_image_positions[6];
        case 0x57524144:
            return &resource_image_positions[7];
        case 0x5752414C:
            return &resource_image_positions[8];
        case 0x57524152:
            return &resource_image_positions[9];
        case 0x44414F4C:
        case 0x44455243:
        case 0x444B5257:
        case 0x44545342:
        case 0x454B554A:
        case 0x454D4954:
        case 0x45564153:
        case 0x45564946:
        case 0x4C474E53:
        case 0x4C49414A:
        case 0x4C554B53:
        case 0x4E49414D:
        case 0x4E54504F:
        case 0x504C564C:
        case 0x52414353:
        case 0x524C5443:
        case 0x524E4E57:
        case 0x52534F4C:
        case 0x53494F4E:
        case 0x53504152:
        case 0x53504F43:
        case 0x544C5352:
        case 0x544C554D:
        case 0x59505254:
            return &resource_image_positions[10];
        case 0x31304744:
        case 0x31304E41:
        case 0x31434142:
        case 0x32304744:
        case 0x32304E41:
        case 0x32434142:
        case 0x33304744:
        case 0x484C5053:
            return &resource_image_positions[11];
        case 0x30315346:
        case 0x30315353:
        case 0x30315542:
        case 0x30325346:
        case 0x30335346:
        case 0x30345346:
        case 0x30345353:
        case 0x30355346:
        case 0x30355353:
        case 0x30365346:
        case 0x3130424A:
        case 0x31304C4A:
        case 0x31304E57:
        case 0x31304F4C:
        case 0x31305053:
        case 0x31305250:
        case 0x31305257:
        case 0x31305345:
        case 0x31305346:
        case 0x31305353:
        case 0x31305450:
        case 0x31305542:
        case 0x31315346:
        case 0x31315353:
        case 0x31315542:
        case 0x31325346:
        case 0x31345346:
        case 0x31345353:
        case 0x31355346:
        case 0x31355353:
        case 0x31365346:
        case 0x31415053:
        case 0x31415243:
        case 0x31425053:
        case 0x31425243:
        case 0x3146414B:
        case 0x31504344:
        case 0x3150434B:
        case 0x31504F43:
        case 0x31524744:
        case 0x3152474B:
        case 0x31534544:
        case 0x31535053:
        case 0x31535243:
        case 0x31544C44:
        case 0x31544C4B:
        case 0x3230424A:
        case 0x32304C4A:
        case 0x32304E57:
        case 0x32304F4C:
        case 0x32305053:
        case 0x32305250:
        case 0x32305257:
        case 0x32305345:
        case 0x32305346:
        case 0x32305353:
        case 0x32305450:
        case 0x32305542:
        case 0x32315346:
        case 0x32315353:
        case 0x32325346:
        case 0x32345346:
        case 0x32345353:
        case 0x32355346:
        case 0x32355353:
        case 0x32365346:
        case 0x32415053:
        case 0x32415243:
        case 0x32425053:
        case 0x32425243:
        case 0x3246414B:
        case 0x32504344:
        case 0x3250434B:
        case 0x32504F43:
        case 0x32524744:
        case 0x3252474B:
        case 0x32534544:
        case 0x32535053:
        case 0x32535243:
        case 0x32544C44:
        case 0x32544C4B:
        case 0x3330424A:
        case 0x33304C4A:
        case 0x33304E57:
        case 0x33304F4C:
        case 0x33305250:
        case 0x33305257:
        case 0x33305345:
        case 0x33305346:
        case 0x33305353:
        case 0x33305542:
        case 0x33315346:
        case 0x33315353:
        case 0x33325346:
        case 0x33345346:
        case 0x33345353:
        case 0x33355346:
        case 0x33355353:
        case 0x33365346:
        case 0x33415053:
        case 0x33415243:
        case 0x33425053:
        case 0x33425243:
        case 0x3346414B:
        case 0x33504F43:
        case 0x33534544:
        case 0x33535053:
        case 0x33535243:
        case 0x3430424A:
        case 0x34304C4A:
        case 0x34304E57:
        case 0x34304F4C:
        case 0x34305250:
        case 0x34305257:
        case 0x34305345:
        case 0x34305346:
        case 0x34305353:
        case 0x34305542:
        case 0x34315346:
        case 0x34315353:
        case 0x34325346:
        case 0x34345346:
        case 0x34345353:
        case 0x34355346:
        case 0x34355353:
        case 0x34365346:
        case 0x3530424A:
        case 0x35304C4A:
        case 0x35304E57:
        case 0x35304F4C:
        case 0x35305250:
        case 0x35305257:
        case 0x35305345:
        case 0x35305346:
        case 0x35305353:
        case 0x35305542:
        case 0x35315346:
        case 0x35315353:
        case 0x35325346:
        case 0x35345346:
        case 0x35345353:
        case 0x35355346:
        case 0x35355353:
        case 0x3630424A:
        case 0x36304C4A:
        case 0x36305250:
        case 0x36305345:
        case 0x36305346:
        case 0x36305353:
        case 0x36305542:
        case 0x36315346:
        case 0x36315353:
        case 0x36325346:
        case 0x36345346:
        case 0x36345353:
        case 0x36355346:
        case 0x3730424A:
        case 0x37305346:
        case 0x37305353:
        case 0x37305542:
        case 0x37315346:
        case 0x37315353:
        case 0x37325346:
        case 0x37345346:
        case 0x37345353:
        case 0x37355346:
        case 0x3830424A:
        case 0x38305346:
        case 0x38305353:
        case 0x38305542:
        case 0x38315346:
        case 0x38315353:
        case 0x38325346:
        case 0x38335346:
        case 0x38335353:
        case 0x38345346:
        case 0x38345353:
        case 0x38355346:
        case 0x39305346:
        case 0x39305353:
        case 0x39305542:
        case 0x39315346:
        case 0x39325346:
        case 0x39335346:
        case 0x39335353:
        case 0x39345346:
        case 0x39345353:
        case 0x39355346:
        case 0x414B4C4A:
        case 0x44474E47:
        case 0x474C424A:
        case 0x474C4353:
        case 0x474C4848:
        case 0x474C4853:
        case 0x474C4E43:
        case 0x474C4F35:
        case 0x474C5243:
        case 0x474C5252:
        case 0x474C5454:
        case 0x474C5954:
        case 0x4B474E47:
        case 0x504C424A:
        case 0x504C5444:
        case 0x504C5447:
        case 0x53444C4A:
            return &resource_image_positions[12];
        case 0x45525153:
            return &resource_image_positions[13];
        case 0x47495254:
            return &resource_image_positions[14];
        case 0x4C435243:
            return &resource_image_positions[15];
        case 0x585F504A:
            return &resource_image_positions[16];
        case 0x4455504A:
            return &resource_image_positions[17];
        case 0x524C504A:
            return &resource_image_positions[18];
        case 0x4C553242:
        case 0x4C554742:
        case 0x4C55474C:
            return &resource_image_positions[19];
        case 0x52553144:
        case 0x52553153:
        case 0x52553242:
        case 0x52553244:
        case 0x52553253:
        case 0x52553344:
        case 0x52554742:
        case 0x5255474C:
            return &resource_image_positions[20];
        case 0x4B485344:
        case 0x4C4C3242:
        case 0x4C4C4742:
        case 0x4C4C474C:
        case 0x4C544744:
            return &resource_image_positions[21];
        case 0x524C3144:
        case 0x524C3153:
        case 0x524C3244:
        case 0x524C3253:
        case 0x524C3344:
        case 0x524C4742:
        case 0x524C474C:
            return &resource_image_positions[22];
        case 0x524C3242:
            return &resource_image_positions[23];
        case 0x4B48434E:
            return &resource_image_positions[24];
        case 0x42554C43:
            return &resource_image_positions[25];
        case 0x444F4F57:
            return &resource_image_positions[26];
        case 0x52414243:
            return &resource_image_positions[27];
        case 0x4E414843:
            return &resource_image_positions[28];
        case 0x45504950:
            return &resource_image_positions[29];
        case 0x444F5250:
            return &resource_image_positions[30];
        case 0x4E555453:
            return &resource_image_positions[31];
        case 0x59525053:
            return &resource_image_positions[32];
        case 0x4F4C4148:
            return &resource_image_positions[33];
        default:
            return 0;
    }
}
