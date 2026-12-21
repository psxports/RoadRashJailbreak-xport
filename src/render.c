#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "runtime.h"
#include "xport.h"
#include "render.h"
#include "hd.h"
#include "common.h"
#include "session.h"
#include "psx.h"
#include "race_hud.h"
#include "actors.h"
#include "menu_render.h"
#include "scene_resources.h"
#include "psx_gpu.h"
#include "menu_input.h"
#include "menu.h"
#include "environment.h"
#include "effects.h"
#include "resource_io.h"
#include "video.h"
#include "audio.h"
#include "input.h"
#include "geometry.h"
#include "race.h"
#include "race_ui.h"
#include "audio_stream.h"
#include "race_audio.h"

/* IDA draft + MIPS SLUS_010.53:80021BE8..80022018.
 * DAT names/offsets are retained. Queue field names are provisional.
 * Signed relative marks preserve address order, including the base-60 marker
 */

PACKET_QUEUE packet_queue;

static void flush_overflow(uint8 *cursor, uint32 bytes)
{
    FUNCTION_MARKER(0x80021BE8, "SLUS_010.53");
    RENDER_CONTEXT *context;
    uint32 slot;

    DEBUG_PRINTF("ERROR: Patch polygons exceeded maximum %d: attempting to flush\n", (int)((sint32)(uint32)(bytes)));
    context = (cur_render_context);
    XASSERT(context->cur_ot_addr && packet_queue.ot_words > 0 && packet_queue.ot_words <= 1300);
    XASSERT(!(!context->cur_ot_addr || !packet_queue.ot_words || packet_queue.ot_words > 1300));

    hd_og_submit(context->cur_ot_addr + packet_queue.ot_words - 1);
    (uint32) DrawSync(0); /* DrawSync(0) */
    DEBUG_PRINTF("ERROR: recovery full prim list flushed\n");
    gpu_clear_ot(cur_render_context->cur_ot_addr, (packet_queue.ot_words)); /* ClearOTagR */
    (uint32) DrawSync(0);
    context = (cur_render_context);
    packet_queue.limit_offset = packet_queue.end_offset;
    slot = (packet_queue.submit_idx);
    XASSERT(slot < PACKET_SLOT_COUNT);

    packet_queue.slots[slot].mark_offset = 0;
}

/* Both original scanning blocks start from LAST+1 on each outer iteration.
 * Do not "repair" that into CURRENT+1. No artificial retry count in game code. */
static void advance_queue(RENDER_CONTEXT *context, uint32 last, uint32 next)
{
    uint32 index = packet_queue.scan_idx;
    XASSERT(index < PACKET_SLOT_COUNT && context->ot_count > 0 && context->ot_count <= PACKET_SLOT_COUNT);
    XASSERT(!(index >= PACKET_SLOT_COUNT || !context->ot_count || context->ot_count > PACKET_SLOT_COUNT));

    if (packet_queue.frame_no - packet_queue.slots[index].frame_no >= 61)
        packet_queue.slots[index].fence.words[0] = 0;
    packet_queue.scan_idx = next;
    if (((sint32)next) >= context->ot_count)
        packet_queue.scan_idx = 0;
    index = packet_queue.scan_idx;
    while (packet_queue.slots[index].fence.words[0] == 0)
    {
        if (index == last)
            break;
        ++index;
        packet_queue.scan_idx = index;
        if (((sint32)index) >= context->ot_count)
            packet_queue.scan_idx = 0;
        index = packet_queue.scan_idx;
    }
}

uint8 *packet_queue_reserve(uint8 *cursor, uint32 bytes)
{
    FUNCTION_MARKER(0x80021C98, "SLUS_010.53");
    RENDER_CONTEXT *context;
    uint32 last;
    sint32 end;
    sint32 candidate;
    sint64 request_end;
    sint32 position;
    uint8 *storage = cur_render_context->packet_storage;
    uint32 capacity = cur_render_context->packet_bytes;
    uintptr address = (uintptr)cursor;
    uintptr begin = (uintptr)storage;
    int fits = 0;
    XASSERT(storage && capacity <= 120000 && address >= begin && address - begin <= capacity);

    XASSERT(packet_queue.scan_idx < PACKET_SLOT_COUNT && packet_queue.submit_idx < PACKET_SLOT_COUNT);

    position = (sint32)(address - begin);
    end = packet_queue.end_offset;
    if (packet_queue.limit_offset == end)
        goto wrap_buffer;
    if (packet_queue.scan_idx == packet_queue.submit_idx)
        goto final_check;
    last = packet_queue.submit_idx;
    context = cur_render_context;
    request_end = (sint64)position + bytes;
    for (;;)
    {
        advance_queue(context, last, last + 1); /* 80021E64..80021F18 */
        candidate = packet_queue.slots[packet_queue.scan_idx].mark_offset;
        if (packet_queue.limit_offset != candidate)
        {
            if (position < candidate)
                packet_queue.limit_offset = candidate;
            else
            {
                packet_queue.limit_offset = end;
                if (!(request_end < end))
                    goto wrap_buffer;
                fits = 1;
                goto final_check;
            }
        }
        if (request_end < packet_queue.limit_offset)
        {
            fits = 1;
            goto final_check;
        }
        if (packet_queue.scan_idx == last)
            break;
    }
final_check: /* 80021F80 */
    if (fits)
    {
        XASSERT(!(position < 0 || (uint32)position > capacity));

        return storage + position;
    }
    candidate = packet_queue.slots[packet_queue.scan_idx].mark_offset;
    if (packet_queue.limit_offset != candidate)
    {
        if (position < candidate)
            packet_queue.limit_offset = candidate;
        else
        {
            end = packet_queue.end_offset;
            packet_queue.limit_offset = end;
            if ((sint64)position + bytes >= end)
                goto wrap_buffer;
            fits = 1;
        }
    }
    if ((sint64)position + bytes < packet_queue.limit_offset)
        fits = 1;
    goto finish;
wrap_buffer: /* 80021CBC; return to the ring origin */
    context = cur_render_context;
    storage = context->packet_storage;
    capacity = context->packet_bytes;
    position = 0;
    request_end = (sint64)position + bytes;
    candidate = packet_queue.slots[packet_queue.scan_idx].mark_offset;
    if (request_end < candidate)
    {
        packet_queue.limit_offset = candidate;
        XASSERT(!(position < 0 || (uint32)position > capacity));

        return storage + position;
    }
    if (packet_queue.scan_idx != packet_queue.submit_idx)
    {
        last = packet_queue.submit_idx;
        for (;;)
        {
            advance_queue(context, last, last + 1); /* 80021D34..80021DE8 */
            candidate = packet_queue.slots[packet_queue.scan_idx].mark_offset;
            if (request_end < candidate)
            {
                packet_queue.limit_offset = candidate;
                fits = 1;
                break;
            }
            if (packet_queue.scan_idx == last)
                break;
        }
    }
finish: /* 80021FF8 */
    if (!fits)
        flush_overflow(storage + position, bytes);
    XASSERT(!(position < 0 || (uint32)position > capacity));

    return storage + position;
}

uint32 packet_queue_init(void)
{
    FUNCTION_MARKER(0x8001C1AC, "SLUS_010.53");
    uint32 index;
    RENDER_CONTEXT *address;
    uint32 count;
    uint32 *allocation;
    for (index = 0; index < 4; ++index)
    {
        packet_queue.slots[index].frame_no = 0;
        packet_queue.slots[index].fence.words[0] = 0;
    }
    address = cur_render_context;
    address->ot_count = (uint8)(cur_session->player_count == 1 ? 2 : 4);
    count = cur_render_context->ot_count;
    index = 0;
    if (count)
        do
        {
            XASSERT(index < RENDER_OT_COUNT);

            allocation = (uint32 *)gpu_packet_alloc(0x1450);
            XASSERT(allocation);

            address = cur_render_context;
            address->ot_addr[index] = allocation;
            count = address->ot_count;
            ++index;
        } while (((sint32)index) < ((sint32)count));
    address = cur_render_context;
    allocation = address->ot_addr[0];
    packet_queue.submit_idx = 0;
    address->cur_ot_addr = allocation;
    gpu_clear_ot(allocation, 0x514);
    return 0;
}

uint32 packet_queue_close(void)
{
    FUNCTION_MARKER(0x8001C298, "SLUS_010.53");
    RENDER_CONTEXT *render_state = cur_render_context;
    uint32 ot_idx = 0;
    uint32 ot_count;
    ot_count = render_state->ot_count;
    if (!ot_count)
        return ot_count;
    do
    {
        XASSERT(ot_idx < RENDER_OT_COUNT);

        uint32 *ordering_table = render_state->ot_addr[ot_idx];
        if (render_state->cur_ot_addr == ordering_table)
            render_state->cur_ot_addr = NULL;
        if (ordering_table)
            gpu_packet_free(ordering_table);
        render_state->ot_addr[ot_idx] = NULL;
        render_state = cur_render_context;
        ot_count = render_state->ot_count;
        ++ot_idx;
        /* The branch delay slot overwrites the comparison ot_count */
        if (!((sint32)ot_idx < (sint32)ot_count))
            return ot_idx * 4;
    } while (1);
}

uint32 packet_queue_begin(sint32 minimum, sint32 maximum)
{
    static const uint8 order_table_depth_shifts[] = {5, 6, 6, 6, 6, 7, 7, 8, 8, 8};
    RENDER_CONTEXT *display = cur_render_context;
    uint32 slot = packet_queue.submit_idx + 1;
    uint32 slot_count = display->ot_count;
    uint32 next;
    uint32 span;
    uint32 shift;
    uint32 count;
    uint32 *ot;

    FUNCTION_MARKER(0x80021988, "SLUS_010.53");
    XASSERT(slot_count > 0 && slot_count <= PACKET_SLOT_COUNT);
    XASSERT(!(!slot_count || slot_count > PACKET_SLOT_COUNT));

    if (slot >= slot_count)
        slot = 0;
    while (packet_queue.slots[slot].fence.words[0])
    {
        if (packet_queue.frame_no - packet_queue.slots[slot].frame_no >= 61)
            packet_queue.slots[slot].fence.words[0] = 0;
        else
            disp_wait_step();
    }
    if (maximum < 0)
    {
        shift = order_table_depth_shifts[0];
        packet_queue.depth_bias = 0;
        span = 1920;
    }
    else if (minimum < 0)
    {
        shift = order_table_depth_shifts[0];
        packet_queue.depth_bias = 0;
        span = maximum + 1920;
    }
    else
    {
        sint32 table_index = minimum >> 11;

        if (table_index >= 10)
            table_index = 9;
        shift = order_table_depth_shifts[table_index];
        packet_queue.depth_bias = minimum - 960;
        span = maximum - minimum + 1920;
    }
    packet_queue.depth_shift = shift;
    count = (span + (1u << shift)) >> shift;
    if (((sint32)packet_queue.depth_bias) < 4096)
        count += 768;
    packet_queue.ot_words = count;
    packet_queue.submit_idx = slot;
    next = slot + 1;
    if (next >= slot_count)
        next = 0;
    packet_queue.scan_idx = next;
    packet_queue.slots[slot].mark_offset = (sint32)(display->packet_cursor - display->packet_storage) - 60;
    while (!packet_queue.slots[next].fence.words[0] && next != slot)
    {
        ++next;
        if (next >= slot_count)
            next = 0;
        packet_queue.scan_idx = next;
    }
    packet_queue.slots[slot].fence.words[0] = 1;
    packet_queue.slots[slot].frame_no = packet_queue.frame_no;
    ot = display->ot_addr[slot];
    display->cur_ot_addr = ot;
    if (count >= 1300)
    {
        count = 1299;
        packet_queue.ot_words = count;
    }
    gpu_clear_ot(ot, count);
    return 0;
}

void packet_queue_rewind(void)
{
    RENDER_CONTEXT *context;
    FUNCTION_MARKER(0x8001BDEC, "SLUS_010.53");
    context = cur_render_context;
    context->packet_cursor = context->packet_storage;
}

static uint32 link_frame_packet(uint32 *ordering_slot, POLY_F4 *poly);
static uint32 frame_quad(POLY_F4 *poly, uint32 *ordering_slot, uint32 red, uint32 green, uint32 blue, sint32 x0, sint32 y0, sint32 x1, sint32 y1);

static uint32 load_views(void);
static void set_view_index(uint32 value);
static uint32 clear_rectangle(uint32 x, uint32 y, uint32 width, uint32 height);

RENDER_CONTEXT render_context;
RENDER_CONTEXT *cur_render_context;

uint32 render_update_timing(void)
{
    FUNCTION_MARKER(0x8001C428, "SLUS_010.53");
    SESSION_STATE *state = cur_session;
    uint32 counter = render_context.frame_cycle;
    uint32 ticks = state->ticks;
    uint32 delta;
    ++counter;
    render_context.frame_cycle = counter;
    if (counter == 60)
    {
        render_context.frame_cycle = 0;
        state->vblank_count = 0;
    }
    state = cur_session;
    delta = (uint32)state->mode - 3 < 2 ? 0 : ticks - render_context.prev_ticks;
    state->animation_ticks = delta;
    render_context.prev_ticks = ticks;
    return delta;
}

uint32 render_clear_ready(void)
{
    FUNCTION_MARKER(0x8001C3F4, "SLUS_010.53");
    RENDER_CONTEXT *context = cur_render_context;
    context->ready = (uint8)0;
    return 0x800D6CB8;
}

uint32 render_set_background(uint32 enabled, uint32 red, uint32 green, uint32 blue)
{
    FUNCTION_MARKER(0x8001BF1C, "SLUS_010.53");
    RENDER_CONTEXT *context;
    uint32 i;
    (void)(uint32)DrawSync(0);
    if (!runtime_loop_active())
        (void)(uint32)VSync(0);
    context = cur_render_context;
    if (context)
        for (i = 0; i < 2; ++i)
        {
            DRAWENV *draw = &context->env[i].draw;
            draw->isbg = (uint8)enabled;
            draw->r0 = (uint8)red;
            draw->g0 = (uint8)green;
            draw->b0 = (uint8)blue;
        }
    return 0;
}

uint32 screen_clear(void)
{
    FUNCTION_MARKER(0x80080D08, "RASHCDF.BIN");
    ClearImage(&render_context.clear_rect, 0, 0, 0);
    render_clear_ready();
    return render_wait_ready();
}

uint32 render_set_viewport(uint32 x, uint32 y, uint32 width, uint32 height)
{
    FUNCTION_MARKER(0x8001BE08, "SLUS_010.53");
    uint32 i;
    RENDER_CONTEXT *context;
    sint32 h;
    sint32 w;
    RENDER_ENV *buffer = render_context.env;
    (void)(uint32)DrawSync(0);
    if (!runtime_loop_active())
        (void)(uint32)VSync(0);
    cur_render_context = &render_context;
    render_context.width = width;
    render_context.height = height;
    for (i = 0; i < 2; ++i, ++buffer)
    {
        context = cur_render_context;
        h = context->height;
        w = context->width;
        SetDefDrawEnv((DRAWENV *)&buffer->draw, 0, 256 * i, w, h);
        context = cur_render_context;
        h = context->height;
        w = context->width;
        SetDefDispEnv((DISPENV *)&buffer->disp, 0, 256 * i, w, h);
        buffer->draw.dtd = (uint8)1;
        buffer->draw.dfe = (uint8)0;
        buffer->disp.screen.h = ((uint16)height);
        buffer->disp.screen.y = ((uint16)y);
        buffer->draw.isbg = (uint8)0;
        buffer->draw.r0 = (uint8)0;
        buffer->draw.g0 = (uint8)0;
        buffer->draw.b0 = (uint8)0;
    }
    return 0;
}

uint32 loading_bar_begin(uint32 mode)
{
    DISPENV display;
    DRAWENV draw;
    PSX_RECT rectangle;
    uint32 destination_x, destination_y, source_y, copy_status;
    FUNCTION_MARKER(0x8001BCE8, "SLUS_010.53");
    gpu_get_display_env(&display);
    GetDrawEnv(&draw);
    destination_x = draw.clip.x;
    destination_y = draw.clip.y;
    if (mode == 1)
    {
        render_context.loading_bar.cur_x = 61;
        render_context.loading_bar.start_x = 61;
        rectangle.x = 61;
        rectangle.w = 262;
        rectangle.h = 9;
        source_y = (uint16)display.disp.y;
        destination_x += 61;
        destination_y += 198;
        source_y += 216;
    }
    else
    {
        render_context.loading_bar.cur_x = 124;
        render_context.loading_bar.start_x = 124;
        rectangle.x = 122;
        rectangle.w = 140;
        rectangle.h = 20;
        source_y = (uint16)display.disp.y;
        destination_x += 122;
        destination_y += 160;
        source_y += 200;
    }
    rectangle.y = (sint16)source_y;
    copy_status = MoveImage(&rectangle, destination_x, destination_y);
    hd_loading_begin(mode, &rectangle, display.disp.y);
    render_context.loading_bar.phase = 0;
    render_context.loading_bar.mode = mode;
    render_context.loading_bar.finish_requested = 0;
    return copy_status;
}

uint32 loading_bar_draw(void)
{
    PSX_RECT source, base, restore, copy;
    DISPENV display;
    DRAWENV draw;
    POLY_F4 primitive = {0};
    uint32 copied_x, copied_y, difference, filled, excess, bottom;
    FUNCTION_MARKER(0x8001B8BC, "SLUS_010.53");
    if (render_context.loading_bar.mode == 1)
    {
        source.x = 61;
        source.y = 216;
        source.w = 262;
        source.h = 9;
        base.x = 61;
        base.y = 216;
        base.w = 262;
        base.h = 8;
    }
    else
    {
        source.x = 122;
        source.y = 200;
        source.w = 140;
        source.h = 20;
        base.x = 124;
        base.y = 213;
        base.w = 136;
        base.h = 5;
    }
    if (!render_context.loading_bar.finish_requested)
    {
        uint32 field = runtime_loop_active() ? (uint32)xport_frame() : cur_session->vblank_count;
        uint32 rounded = field / 10 * 10;
        if (field != rounded)
            return rounded;
    }
    if (!render_context.loading_bar.finish_requested && ((sint32)render_context.loading_bar.cur_x) >= ((sint32)(render_context.loading_bar.start_x + base.w)))
    {
        render_context.loading_bar.cur_x = render_context.loading_bar.start_x;
        render_context.loading_bar.phase = render_context.loading_bar.phase + 1 & 3u;
    }
    else
    {
        uint32 current = render_context.loading_bar.cur_x;
        uint32 speed = render_context.loading_bar.finish_requested;
        render_context.loading_bar.cur_x = current + 1 + ((0 - speed) & 8);
    }
    gpu_get_display_env(&display);
    GetDrawEnv(&draw);
    copied_x = (uint16)source.x + ((uint16)draw.clip.x);
    copied_y = (uint16)source.y + ((uint16)draw.clip.y);
    copy.x = (sint16)copied_x;
    copy.w = source.w;
    copy.h = source.h;
    restore.x = copy.x;
    restore.w = source.w;
    restore.h = source.h;
    copy.y = (sint16)(copied_y - 2 * source.h);
    restore.y = (sint16)copied_y;
    MoveImage(&copy, (sint16)copied_x, (sint16)copied_y);
    SetPolyF4(&primitive);
    setRGB0(&primitive, 200, 200, 200);
    SetSemiTrans(&primitive, 1);
    difference = render_context.loading_bar.cur_x - render_context.loading_bar.start_x;
    filled = difference + (((sint32)difference) < 0 ? 0 - difference : 0);
    excess = base.w - difference;
    filled += ((sint32)excess) < 0 ? excess : 0;
    bottom = (uint16)base.y + ((uint16)base.h);
    setXY4(&primitive, base.x, base.y, (uint16)base.x + filled, base.y, base.x, bottom, (uint16)base.x + filled, bottom);
    hd_loading_progress(&base, filled);
    DrawPrim(&primitive);
    return MoveImage(&restore, source.x, source.y + display.disp.y);
}

uint32 loading_bar_finish(void)
{
    uint32 mode;
    uint32 end_x;
    uint32 width;
    FUNCTION_MARKER(0x8001B868, "SLUS_010.53");
    mode = render_context.loading_bar.mode;
    end_x = 0;
    if (mode)
    {
        render_context.loading_bar.finish_requested = 1;
        width = mode == 1 ? 262 : 136;
        for (;;)
        {
            end_x = render_context.loading_bar.start_x + width - 1;
            if ((sint32)render_context.loading_bar.cur_x >= (sint32)end_x)
                break;
            game_wait_events();
        }
    }
    render_context.loading_bar.finish_requested = 0;
    render_context.loading_bar.mode = 0;
    hd_loading_end();
    return end_x;
}

static const sint16 render_packet_counts[3] = {0, 2000, 2000};

_Static_assert(sizeof(POLY_F4) == 24 && sizeof(DR_MODE) == 12, "Unexpected GPU packet wire size");

void render_init(void)
{
    RENDER_CONTEXT *context = &render_context;
    RENDER_FIXED_PACKETS *fixed;
    uint32 players;
    sint32 entries;
    uint32 size;
    uint8 *allocation;
    FUNCTION_MARKER(0x8001C004, "SLUS_010.53");
    cur_render_context = &render_context;
    context->packet_storage = NULL;
    context->packet_bytes = 0;
    context->ordering_tables = NULL;
    context->fixed_packets = NULL;
    packet_queue.frame_no = 0;
    (uint32) ResetGraph(0);
    clear_rectangle(0, 0, 1024, 512);
    context = cur_render_context;
    context->disp_idx = (uint8)0;
    context = cur_render_context;
    context->draw_idx = (uint8)1;
    context = cur_render_context;
    context->startup_latch = (uint8)0;
    context = cur_render_context;
    context->ready = (uint8)1;
    context = cur_render_context;
    context->packet_cursor = context->packet_storage;
    render_set_viewport(0, 0, 384, 240);
    SetVideoMode(0);
    context = cur_render_context;
    context->startup_word = 0;
    SetDispMask(1);
    packet_queue_rewind();
    (uint32) DrawSync(0);
    players = cur_session->player_count;
    XASSERT(players > 0 && players <= 2);
    XASSERT(!(!players || players > 2));

    size = render_packet_counts[players] * 60;
    allocation = (uint8 *)gpu_packet_alloc(size);
    XASSERT(allocation);

    context = cur_render_context;
    fixed = (RENDER_FIXED_PACKETS *)gpu_packet_alloc((uint32)sizeof(*fixed));
    XASSERT(fixed);

    context->fixed_packets = fixed;
    context->ordering_tables = (RENDER_ORDERING_TABLES *)gpu_packet_alloc((uint32)sizeof(*context->ordering_tables));
    XASSERT(context->ordering_tables);

    *fixed = (RENDER_FIXED_PACKETS){
        .hud_background = {.tag = 5u, .rgbc = {.rgbc = 0x2A080808u}},
          .result_background = {.tag = 5u, .rgbc = {.rgbc = 0x2A840808u}, .p = {{.x = 57, .y = 36}, {.x = 326, .y = 36}, {.x = 57, .y = 204}, {.x = 326, .y = 204}}},
          .pause_main_background = {.tag = 5u, .rgbc = {.rgbc = 0x2A080808u}, .p = {{.x = 86, .y = 65}, {.x = 298, .y = 65}, {.x = 86, .y = 175}, {.x = 298, .y = 175}}},
          .pause_confirm_background = {.tag = 5u, .rgbc = {.rgbc = 0x2A404040u}, .p = {{.x = 86, .y = 145}, {.x = 298, .y = 145}, {.x = 86, .y = 175}, {.x = 298, .y = 175}}},
          .barrier_nop = {.tag = 0x04FFFFFFu, .code = {0, 0, 0, 0}},
          .barrier_copy = {.code = {0x80000000u, 0, 0, 0x00010002u}},
          .split_separator = {.tag = 5u, .rgbc = {.rgbc = 0x285C1A0Cu}, .p = {{.x = 10, .y = 10}, {.x = 100, .y = 100}, {.x = 100, .y = 200}, {.x = 10, .y = 200}}}
    };
    players = cur_session->player_count;
    XASSERT(players > 0 && players <= 2);
    XASSERT(!(!players || players > 2));

    entries = render_packet_counts[players];
    context->packet_storage = allocation;
    context->packet_bytes = size;
    packet_queue.slots[0].mark_offset = 0;
    packet_queue.slots[1].mark_offset = 0;
    context->packet_cursor = allocation;
    packet_queue.end_offset = entries * 60 - 60;
    packet_queue.limit_offset = packet_queue.end_offset;
}

void render_set_projection_distance(uint32 distance)
{
    FUNCTION_MARKER(0x8002201C, "SLUS_010.53");
    if (((sint32)distance) >= 0 && distance != render_context.projection_distance)
    {
        SetGeomScreen(distance);
        render_context.projection_distance = distance;
    }
}

void render_set_projection_size(uint32 x, uint32 y)
{
    FUNCTION_MARKER(0x80022064, "SLUS_010.53");
    uint32 half_x = ((sint32)x) >> 1, half_y = ((sint32)y) >> 1;
    SetGeomOffset(half_x, half_y);
    render_context.projection_offset[1] = half_y;
    render_context.projection_offset[0] = half_x;
}

void render_race_ordering_begin(void);
void render_draw_background(uint32 player_index);
void render_draw_flare(uint32 player_index);
uint32 render_frame_hook(void);
uint32 render_draw_area(sint32 x, sint32 y, sint32 width, sint32 height, uint32 *ordering_slot);

void render_race_ordering_begin(void)
{
    SESSION_STATE *state = cur_session;
    uint32 current = render_context.race_ordering.buffer_idx ^ 1;
    uint32 index;
    uint32 *table;

    FUNCTION_MARKER(0x800C89B8, "RASHCDG.BIN");
    XASSERT(render_context.ordering_tables);

    XASSERT(current < 2);

    render_context.race_ordering.submit_state = (uint32)0;
    render_context.race_ordering.buffer_idx = ((uint8)current);
    for (index = 0; index < state->player_count; ++index)
    {
        XASSERT(index < 2);

        gpu_clear_ot(render_context.ordering_tables->viewport[current][index], 5);
        gpu_clear_ot(&render_context.ordering_tables->single[current][index], 1);
    }
    render_context.race_ordering.submit_state = (uint32)0;
    render_context.race_ordering.viewport_ot = render_context.ordering_tables->viewport[current][0];
    render_context.race_ordering.single_ot = render_context.ordering_tables->single[current];
    table = render_context.ordering_tables->frame[current];
    gpu_clear_ot(table, 12);
    render_context.race_ordering.frame_ot = table;
    render_context.race_ordering.effect_ot[0] = table + 10;
    render_context.race_ordering.effect_ot[1] = table + 9;
    render_context.race_ordering.player_hud_ot[0] = table + 8;
    render_context.race_ordering.player_hud_ot[1] = table + 7;
    render_context.race_ordering.text_ot = table;
}

void render_draw_background(uint32 player_index)
{
    sint32 view = ((sint8)render_context.race_ordering.buffer_idx);
    XASSERT(render_context.ordering_tables);

    XASSERT(view >= 0 && view < 2 && player_index < 2);

    uint32 *output = render_context.ordering_tables->viewport[view][player_index];
    RENDER_CONTEXT *context = cur_render_context;
    uint32 selected;
    DRAWENV *draw;

    FUNCTION_MARKER(0x800C8B24, "RASHCDG.BIN");
    render_context.race_ordering.submit_state = (uint32)0;
    render_context.race_ordering.viewport_ot = output;
    if (player_index || context->ready)
        selected = context->disp_idx;
    else
        selected = context->draw_idx;
    draw = &context->env[selected].draw;
    render_context.active_draw = draw;
    if (cur_session->player_count >= 2)
    {
        const PSX_RECT *offsets = &render_context.active_view->clip[player_index];

        render_draw_area((sint16)((uint16)draw->clip.x) + (sint16)((uint16)offsets->x), (sint16)((uint16)draw->clip.y) + (sint16)((uint16)offsets->y), ((sint16)((uint16)offsets->w)), ((sint16)((uint16)offsets->h)), render_context.race_ordering.viewport_ot + 4);
    }
    background_draw(player_index);
    sun_project(sun_state.project_pos, render_context.race_ordering.viewport_ot + 2, player_index);
    if (cur_render_context->ready)
    {
        render_context.race_ordering.submit_state = (uint32)2;
        hd_og_submit(render_context.race_ordering.viewport_ot + 4);
        return;
    }
    render_context.race_ordering.submit_state = (uint32)1;
}

void render_draw_flare(uint32 player_index)
{
    sint32 view = ((sint8)render_context.race_ordering.buffer_idx);
    XASSERT(render_context.ordering_tables);

    XASSERT(view >= 0 && view < 2 && player_index < 2);

    uint32 *ordering_slot = &render_context.ordering_tables->single[view][player_index];

    FUNCTION_MARKER(0x800C8CD4, "RASHCDG.BIN");
    render_context.race_ordering.single_ot = ordering_slot;
    if (lens_flare.visible[player_index])
        lens_flare_draw(&lens_flare.screen[player_index].word, ordering_slot, player_index);
    hd_og_submit(render_context.race_ordering.single_ot);
}

uint32 render_frame_hook(void)
{
    FUNCTION_MARKER(0x8001E084, "SLUS_010.53");
    return 0;
}

uint32 render_draw_area(sint32 x, sint32 y, sint32 width, sint32 height, uint32 *ordering_slot)
{
    RENDER_CONTEXT *context = cur_render_context;
    uint8 *packet = context->packet_cursor;
    uint32 ordering_word;
    DR_AREA *area;
    uint32 *ordering_tag;
    PSX_RECT rectangle;

    FUNCTION_MARKER(0x8001C304, "SLUS_010.53");
    if ((sint64)(packet - context->packet_storage) + 12 >= packet_queue.limit_offset)
        packet = packet_queue_reserve(packet, 12);
    context = cur_render_context;
    XASSERT(context->packet_storage && 12 <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (12));

    context->packet_cursor = packet + 12;
    rectangle = (PSX_RECT){(sint16)x, (sint16)y, (sint16)width, (sint16)height};
    XASSERT(context->packet_storage && sizeof(DR_AREA) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(DR_AREA)));

    area = (DR_AREA *)packet;
    ordering_tag = ordering_slot;
    SetDrawArea(area, &rectangle);
    ordering_word = *ordering_tag;
    area->tag = area->tag & 0xFF000000 | ordering_word & 0x00FFFFFF;
    ordering_word = ordering_word & 0xFF000000 | gpu_packet_link((uintptr)packet);
    *ordering_tag = ordering_word;
    return ordering_word;
}

uint32 loading_text_load(void)
{
    PSX_RECT upload_rectangle;
    TEXTURE_IMAGE image;
    HEAP_BLOCK *reservation = NULL;
    uint32 result;

    FUNCTION_MARKER(0x8001BBC0, "SLUS_010.53");
    if (!texture_image_load("DATA\\LOADTXT.TIM", &reservation, &image))
    {
        upload_rectangle.x = 122;
        upload_rectangle.y = 200;
        upload_rectangle.w = 140;
        upload_rectangle.h = 20;
        texture_image_upload(&image, &upload_rectangle, 0);
        upload_rectangle.y = 456;
        texture_image_upload(&image, &upload_rectangle, 0);
    }
    result = DrawSync(0);
    if (reservation)
        result = heap_release(reservation);
    free(image.file);
    return result;
}

void render_view_select(uint32 index)
{
    FUNCTION_MARKER(0x8001B67C, "SLUS_010.53");
    render_context.view_config.index = index;
    render_context.active_view = &render_context.view_config.views[index];
}

uint32 render_view_index(void)
{
    FUNCTION_MARKER(0x8001C498, "SLUS_010.53");
    return render_context.view_config.index;
}

void session_reset_timing(void)
{
    SESSION_STATE *state;
    FUNCTION_MARKER(0x8001B6A8, "SLUS_010.53");
    state = cur_session;
    render_context.prev_ticks = 0;
    render_context.frame_cycle = 0;
    state->ticks = 0;
    state->race_ticks = 0;
    return;
}

static uint32 link_frame_packet(uint32 *ordering_slot, POLY_F4 *poly)
{
    uint32 *ordering_tag = ordering_slot;
    uint32 *tag = &poly->tag;
    uint32 ordering = *ordering_tag;

    *tag = *tag & 0xFF000000 | ordering & 0x00FFFFFF;
    ordering = ordering & 0xFF000000 | gpu_packet_link((uintptr)poly);
    *ordering_tag = ordering;
    return ordering;
}

static uint32 frame_quad(POLY_F4 *poly, uint32 *ordering_slot, uint32 red, uint32 green, uint32 blue, sint32 x0, sint32 y0, sint32 x1, sint32 y1)
{
    setlen(poly, 5);
    poly->rgbc.r = (uint8)red;
    poly->rgbc.g = (uint8)green;
    poly->rgbc.b = (uint8)blue;
    poly->rgbc.code = 40;
    poly->p[0].x = ((uint16)x0);
    poly->p[0].y = ((uint16)y0);
    poly->p[1].x = ((uint16)x1);
    poly->p[1].y = ((uint16)y0);
    poly->p[2].x = ((uint16)x0);
    poly->p[2].y = ((uint16)y1);
    poly->p[3].x = ((uint16)x1);
    poly->p[3].y = ((uint16)y1);
    (void)setSemiTrans(poly, 1);
    return link_frame_packet(ordering_slot, poly);
}

uint32 render_draw_frame_border(uint32 red, uint32 green, uint32 blue, uint32 *ordering_slot, sint32 left, sint32 top, sint32 right, sint32 bottom)
{
    RENDER_CONTEXT *context = cur_render_context;
    uint8 *packet = context->packet_cursor;

    FUNCTION_MARKER(0x800400F4, "SLUS_010.53");
    if ((sint64)(packet - context->packet_storage) + 96 >= packet_queue.limit_offset)
        packet = packet_queue_reserve(packet, 96);
    XASSERT(cur_render_context->packet_storage && 96 <= cur_render_context->packet_bytes && (uintptr)packet >= (uintptr)cur_render_context->packet_storage && (uintptr)packet - (uintptr)cur_render_context->packet_storage <= cur_render_context->packet_bytes - (96));

    cur_render_context->packet_cursor = packet + 96;
    XASSERT(context->packet_storage && sizeof(POLY_F4) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(POLY_F4)));

    POLY_F4 *polys = (POLY_F4 *)packet;
    frame_quad(polys, ordering_slot, red, green, blue, left - 4, top - 3, right + 4, top);
    frame_quad(polys + 1, ordering_slot, red, green, blue, left - 4, bottom + 3, right + 4, bottom);
    frame_quad(polys + 2, ordering_slot, red, green, blue, left - 4, top, left, bottom);
    return frame_quad(polys + 3, ordering_slot, red, green, blue, right, top, right + 4, bottom);
}

uint32 loading_bar_load_graphic(void)
{
    PSX_RECT upload_rectangle;
    TEXTURE_IMAGE image;
    HEAP_BLOCK *reservation = NULL;
    uint32 result;

    FUNCTION_MARKER(0x8001BC54, "SLUS_010.53");
    if (!texture_image_load("DATA\\PRELOAD.TIM", &reservation, &image))
    {
        upload_rectangle.x = 160;
        upload_rectangle.y = 200;
        upload_rectangle.w = 66;
        upload_rectangle.h = 14;
        texture_image_upload(&image, &upload_rectangle, 0);
        upload_rectangle.y = 456;
        texture_image_upload(&image, &upload_rectangle, 0);
    }
    result = DrawSync(0);
    if (reservation)
        result = heap_release(reservation);
    free(image.file);
    return result;
}

static uint32 load_views(void)
{
    const char *path = "DATA\\Views.vi";
    uint32 index;
    FUNCTION_MARKER(0x8001B5EC, "SLUS_010.53");
    index = data_file_open_device(path, data_file_service.default_device);
    if (((sint32)index) < 0)
        return (uint32)DEBUG_PRINTF("Cannot open %s for reading\n", path);
    data_file_read_bytes(index, &render_context.view_config, 76);
    return data_file_close_handle(index);
}

void render_views_reload(void)
{
    uint32 previous;
    FUNCTION_MARKER(0x8001BFA8, "SLUS_010.53");
    previous = render_context.view_config.index;
    load_views();
    set_view_index(previous);
    render_context.active_view = &render_context.view_config.views[render_context.view_config.index];
}

static void set_view_index(uint32 view_idx)
{
    FUNCTION_MARKER(0x8001B670, "SLUS_010.53");
    render_context.view_config.index = view_idx;
}

static uint32 clear_rectangle(uint32 x, uint32 y, uint32 width, uint32 height)
{
    PSX_RECT rectangle;
    FUNCTION_MARKER(0x8001B6C4, "SLUS_010.53");
    rectangle.x = ((uint16)x);
    rectangle.y = ((uint16)y);
    rectangle.w = ((uint16)width);
    rectangle.h = ((uint16)height);
    return ClearImage(&rectangle, 0, 0, 0);
}

uint32 render_wait_ready(void)
{
    RENDER_CONTEXT *context;
    uint32 ready;
    FUNCTION_MARKER(0x8001C408, "SLUS_010.53");
    context = cur_render_context;
    if (runtime_loop_active())
    {
        DrawSync(0);
        render_publish_ready();
        XASSERT(context->ready);
        return context->ready;
    }
    do
    {
        ready = context->ready;
        if (!ready)
            disp_wait_step();
    } while (!ready);
    return ready;
}

void texture_image_read(TEXTURE_IMAGE *image, uint8 *file, uint32 bytes, uint32 offset)
{
    GpuTimImage decoded;
    uint32 magic;
    FUNCTION_MARKER(0x80014044, "SLUS_010.53");
    XASSERT(image && file && offset <= bytes && bytes - offset >= 4u);

    memcpy(&magic, file + offset, sizeof(magic));
    XASSERT(magic == 16u);

    const uint32 image_decoded = gpu_read_tim_body(file + offset + 4, bytes - offset - 4, &decoded);
    XASSERT(image_decoded);
    (void)image_decoded;
    image->mode = decoded.mode;
    image->file = file;
    image->file_bytes = bytes;
    image->pixels = decoded.pixel_data;
    image->clut = decoded.clut_data;
    image->pixels_rectangle = file + (decoded.pixel_data - file) - 8;
    image->clut_rectangle = decoded.clut_data ? file + (decoded.clut_data - file) - 8 : NULL;
}

uint32 texture_image_load(const char *path, HEAP_BLOCK **reservation, TEXTURE_IMAGE *image)
{
    uint32 bytes;
    uint8 *file = NULL;
    FUNCTION_MARKER(0x8001408C, "SLUS_010.53");
    XASSERT(image);

    image->file = NULL;
    {
        uint32 file_handle = data_file_open(path);
        *reservation = 0;
        bytes = UINT32_MAX;
        if (file_handle != UINT32_MAX)
        {
            DATA_FILE *file_record = &data_files[file_handle];
            *reservation = heap_alloc(file_record->size, 0);
            if (*reservation)
            {
                file = malloc(file_record->size ? file_record->size : 1);
                XASSERT(file);

                bytes = data_file_read(file_handle, file, file_record->size);
            }
        }
        data_file_close(file_handle);
    }
    if ((sint32)bytes < 0)
    {
        free(file);
        return 1;
    }
    texture_image_read(image, file, bytes, 0);
    return 0;
}

uint32 texture_image_upload(const TEXTURE_IMAGE *image, const PSX_RECT *rectangle, uint32 palette)
{
    const uint8 *pixels = palette ? image->clut : image->pixels;
    uintptr available = pixels ? image->file_bytes - (uintptr)(pixels - image->file) : 0;
    return gpu_upload_span(rectangle, pixels, available);
}

static int valid_upload(const PSX_RECT *rectangle)
{
    return rectangle->x >= 0 && rectangle->y >= 0 && rectangle->w > 0 && rectangle->h > 0 && rectangle->x + rectangle->w <= GPU_VRAM_WIDTH && rectangle->y + rectangle->h <= GPU_VRAM_HEIGHT;
}

uint32 gpu_upload_native(const PSX_RECT *rect, uint32 pixels[])
{
    PSX_RECT rectangle = *rect;
    if (!valid_upload(&rectangle))
        return (uint32)-1;
    return LoadImagePSX(&rectangle, pixels);
}

uint32 gpu_upload_span(const PSX_RECT *rect, const uint8 *pixels, uintptr bytes)
{
    PSX_RECT rectangle = *rect;
    uintptr required;
    if (!valid_upload(&rectangle))
        return (uint32)-1;
    required = (uintptr)rectangle.w * (uintptr)rectangle.h * 2u;
    XASSERT(pixels && required <= bytes && ((uintptr)pixels & 3u) == 0);

    return LoadImagePSX(&rectangle, (uint32 *)pixels);
}

uint32 *gpu_clear_ot(uint32 *ordering, uint32 count)
{
    RENDER_FIXED_PACKETS *fixed;
    ClearOTagR(ordering, count);
    fixed = render_context.fixed_packets;
    XASSERT(fixed);

    fixed->barrier_copy.tag = 0x04000000 | gpu_packet_link((uintptr)&fixed->barrier_nop);
    ordering[0] = gpu_packet_link((uintptr)&fixed->barrier_copy);
    return ordering;
}

void gpu_environment(uint32 environment_command)
{
    uint32 packet[2] = {0x01ffffff, environment_command};

    DrawPrim(packet);
}

/* Original resident/menu VBlank counters and display-ready gates. */

static void vblank_dispatch(void);
static uint32 vblank_start(void);
static uint32 set_handler(VBLANK_HANDLER callback);
static void vblank_stop(void);

typedef char vblank_draw_env_layout[(sizeof(DRAWENV) == 92) ? 1 : -1];
typedef char vblank_disp_env_layout[(sizeof(DISPENV) == 20) ? 1 : -1];

void render_publish_ready(void)
{
    RENDER_CONTEXT *ctx = cur_render_context;
    if (!ctx->ready && !DrawSync(1))
    {
        ctx = cur_render_context;
        PutDrawEnv((DRAWENV *)(&ctx->env[ctx->draw_idx].draw));
        ctx = cur_render_context;
        PutDispEnv((DISPENV *)(&ctx->env[ctx->disp_idx].disp));
        ctx = cur_render_context;
        ctx->draw_idx = ((uint8)(1 - ctx->draw_idx));
        ctx = cur_render_context;
        ctx->disp_idx = ((uint8)(1 - ctx->disp_idx));
        cur_render_context->ready = ((uint8)1);
        if (render_context.race_ordering.submit_state == 1)
        {
            uint32 *ot = render_context.race_ordering.viewport_ot;
            render_context.race_ordering.submit_state = (uint32)2;
            hd_og_submit(ot + 4);
        }
    }
}

static void game_tick(void)
{
    FUNCTION_MARKER(0x8001B700, "SLUS_010.53");
    SESSION_STATE *state = cur_session;
    uint32 ticks = state->ticks;
    packet_queue.frame_no += 1;
    audio_spu_complete();
    state->ticks = ticks + 5;
    state->vblank_count += 1;
    render_publish_ready();
    race_audio_players_tick();
    if (cur_session->vblank_count & 1)
        input_read();
    if (render_context.loading_bar.mode)
        loading_bar_draw();
}

static void menu_tick(void)
{
    FUNCTION_MARKER(0x80064C30, "RASHCDF.BIN");
    RENDER_CONTEXT *ctx = cur_render_context;
    uint32 suppress = 0;
    menu_frame_state.callback_ticks += 1;
    menu_frame_state.present_ticks += 1;
    if (!ctx->ready && menu_video_state.flags & 1 && menu_frame_state.present_ticks < 4)
    {
        ctx->ready = ((uint8)1);
        suppress = 1;
    }
    else
    {
        ctx = cur_render_context;
        if (!ctx->ready && menu_frame_state.present_ticks < 2)
        {
            ctx->ready = ((uint8)1);
            suppress = 1;
        }
    }
    game_tick();
    if (suppress)
        cur_render_context->ready = ((uint8)0);
    menu_frame_state.idle_ticks += 1;
    menu_frame_state.transition_ticks += 1;
    menu_frame_state.elapsed_ticks += 1;
    if (menu_frame_state.countdown)
        menu_frame_state.countdown -= 1;
}

void vblank_begin_menu(void)
{
    FUNCTION_MARKER(0x80064BE4, "RASHCDF.BIN");
    menu_frame_state.callback_ticks = 0;
    menu_frame_state.present_ticks = 0;
    xport_bios_enter_critical();
    vblank_start();
    set_handler(menu_tick);
    host_exit_critical();
}

VBLANK_STATE vblank_state;

static void game_vblank_callback(void)
{
    if (!runtime_loop_active())
        vblank_dispatch();
}

void render_logic_field(void)
{
    XASSERT(runtime_loop_active());
    vblank_dispatch();
}

static void game_vblank_register(PsxInterruptCallback callback)
{
    intptr previous_native = VSyncCallback(callback);
    if (previous_native)
    {
        /* Bind additional original VBlank callbacks before admitting them */
        XASSERT(previous_native == (intptr)(uintptr)game_vblank_callback);
    }
}

static void vblank_dispatch(void)
{
    uint32 next_parity;
    VBLANK_HANDLER handler;

    FUNCTION_MARKER(0x8001B500, "SLUS_010.53");
    handler = vblank_state.handler;
    if (handler)
    {
        (void)handler();
    }
    next_parity = 1 - vblank_state.parity;
    vblank_state.parity = next_parity;
}

uint32 display_callbacks_init(void)
{
    FUNCTION_MARKER(0x8001B494, "SLUS_010.53");
    vblank_state.enabled = 0;
    InitGeom();
    (uint32) ResetCallback();
    return 0;
}

uint32 display_callbacks_stop(void)
{
    FUNCTION_MARKER(0x8001B4C0, "SLUS_010.53");
    DrawSyncCallback(NULL);
    if (vblank_state.enabled)
        vblank_stop();
    return StopCallback();
}

static uint32 vblank_start(void)
{
    FUNCTION_MARKER(0x8001B564, "SLUS_010.53");
    vblank_state.parity = 0;
    vblank_state.handler = (NULL);
    game_vblank_register(game_vblank_callback);
    vblank_state.enabled = 1;
    return 1;
}

static uint32 set_handler(VBLANK_HANDLER callback)
{
    FUNCTION_MARKER(0x8001B594, "SLUS_010.53");
    if (!vblank_state.enabled || vblank_state.handler)
        return 3;
    vblank_state.handler = callback;
    return 0;
}

static void vblank_stop(void)
{
    FUNCTION_MARKER(0x8001B5C8, "SLUS_010.53");
    game_vblank_register(NULL);
    vblank_state.handler = (NULL);
    vblank_state.enabled = 0;
}

uint32 vblank_begin_game(void)
{
    uint32 registration_status;
    FUNCTION_MARKER(0x8001BDB0, "SLUS_010.53");
    xport_bios_enter_critical();
    vblank_start();
    registration_status = set_handler(game_tick);
    host_exit_critical();
    return registration_status;
}
