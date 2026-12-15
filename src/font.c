#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "font.h"
#include "xport.h"
#include "render.h"
#include "psx.h"
#include "common.h"
#include "resource_io.h"
#include "session.h"
#include "menu_assets.h"
#include "resource_stream.h"
#include "menu_render.h"

/* Native font files, glyphs and GPU uploads */

/* SLUS_010.53:80053A68, sixteen packed CLUT colors */
const uint32 font_default_palette[8] = {0x88420000, 0x98C69084, 0x294A2108, 0x39CE318C, 0x4E734631, 0x5EF756B5, 0x6F7B6739, 0x7FFF77BD};

uint32 font_release_menu(void)
{
    uint32 index;

    FUNCTION_MARKER(0x80065C38, "RASHCDF.BIN");
    if (font_system.initialized)
    {
        for (index = 0; index < 4; ++index)
        {
            font_release(index);
        }
        font_system.current_font = NULL;
        font_system.last_slot = 0;
        if (font_system.strings)
            free(font_system.strings->file_allocation);
        free(font_system.strings);
        font_system.strings = NULL;
        font_system.palette_count = (uint16)0;
    }
    localization_release();
    font_system.initialized = 0;
    return 0x80060000;
}

uint32 font_init_menu(void)
{
    uint32 index;
    const RESOURCE_TEXTURE_PLACEMENT *descriptor;
    uint32 page_flags;
    uint32 race_font_v;

    FUNCTION_MARKER(0x80065B10, "RASHCDF.BIN");
    if (!font_system.initialized)
    {
        font_system.initialized = 1;
        for (index = 0; index < 4; ++index)
        {
            font_slots[index].loaded = (uint8)0;
            font_slots[index].reservation = 0;
            free(font_slots[index].allocation);
            font_slots[index].allocation = NULL;
            font_slots[index].header = NULL;
            font_slots[index].glyphs = NULL;
            font_slots[index].image = NULL;
            font_slots[index].image_bytes = 0;
        }
        font_system.current_font = NULL;
        font_system.last_slot = 0;
        font_system.palette_count = (uint16)0;
        if (font_system.strings)
            free(font_system.strings->file_allocation);
        free(font_system.strings);
        font_system.strings = NULL;
        font_system.strings_reservation = NULL;
        descriptor = resource_texture_layout(cur_session->player_count);
        font_system.race_x = (uint16)(((uint32)descriptor[19].page_flags & 15) << 6);
        page_flags = descriptor[19].page_flags;
        race_font_v = descriptor[19].v;
        font_system.menu_x = (uint16)960;
        font_system.menu_y = (uint16)256;
        font_system.race_y = (uint16)(race_font_v + ((page_flags & 16) << 4));
    }
    menu_font_ids[2] = 0xFFFFFFFF;
    menu_font_ids[1] = 0xFFFFFFFF;
    menu_font_ids[0] = 0xFFFFFFFF;
    return 0x8009C5B4;
}

static uint32 upload_palette(const uint32 source[8], uint32 x, uint32 y)
{
    PSX_RECT rectangle;
    uint32 index, address, packed;
    FUNCTION_MARKER(0x8002CA64, "SLUS_010.53");
    if (font_system.palette_count >= 4)
        font_system.palette_count = (uint16)0;
    rectangle.w = 16;
    index = font_system.palette_count;
    rectangle.y = (sint16)y;
    rectangle.h = 1;
    address = x + (index << 4);
    font_system.palette_count = ((uint16)(index + 1));
    rectangle.x = (sint16)address;
    /* The SDK input is read-only despite its mutable prototype */
    LoadImagePSX(&rectangle, (uint32 *)source);
    packed = y << 6 | address >> 4 & 63;
    font_system.clut[(sint32)index] = ((uint16)packed);
    return index;
}

FONT_SYSTEM_STATE font_system = {.race_font_id = UINT32_MAX};
uint32 menu_font_ids[3];
FONT_SLOT font_slots[FONT_SLOT_COUNT];

typedef struct FONT_BITMAP_HEADER
{
    uint32 format;
    uint16 width, height;
    uint32 retained_word, placement;
} FONT_BITMAP_HEADER;

typedef char font_bitmap_header_size[sizeof(FONT_BITMAP_HEADER) == 16 ? 1 : -1];

static void bind_font_file(FONT_SLOT *entry, HEAP_BLOCK *reservation, const FONT_FILE_HEADER *header, uint32 header_bytes, uint8 *image, uint32 image_bytes)
{
    XASSERT(header && header_bytes >= 32u && !((uintptr)header & 3u));

    uint32 end = header->image_offset;
    uint32 offset = header->glyphs_offset;
    uint32 bytes = 11 * header->glyph_count;
    XASSERT(end >= 32u && end <= header_bytes && offset >= 32u && offset <= end && bytes <= end - offset);

    entry->reservation = reservation;
    entry->header = header;
    entry->glyphs = (const FONT_GLYPH *)((const uint8 *)header + offset);
    entry->image = image;
    entry->image_bytes = image_bytes;
}

static void upload_font_pixels(PSX_RECT *rect, uint8 *pixels, uint32 bytes)
{
    uint32 required = rect->w > 0 && rect->h > 0 ? (uint32)rect->w * rect->h * 2 : 0;
    XASSERT(pixels && !((uintptr)pixels & 3u) && required <= bytes);

    LoadImagePSX(rect, (uint32 *)pixels);
}

void font_release(uint32 index)
{
    FUNCTION_MARKER(0x8002C9D4, "SLUS_010.53");
    XASSERT(index < FONT_SLOT_COUNT);

    FONT_SLOT *address = &font_slots[index];
    HEAP_BLOCK *allocation;
    if (address->loaded)
    {
        allocation = address->reservation;
        if (allocation)
            heap_release(allocation);
    }
    address = &font_slots[index];
    address->loaded = (uint8)0;
    address->reserved = (uint8)0;
    address->mode = (uint8)0;
    address->reservation = NULL;
    free(address->allocation);
    address->allocation = NULL;
    address->header = NULL;
    address->glyphs = NULL;
    address->image = NULL;
    address->image_bytes = 0;
}

static void upload_race_bitmap(FONT_BITMAP_HEADER *image, uint32 bytes, uint16 output[16])
{
    FONT_BITMAP_HEADER *palette;
    uint32 packed;
    PSX_RECT rectangle;
    FUNCTION_MARKER(0x80061258, "RASHCDI.BIN");
    if (((uint8)image->format) != 64)
        return;
    output[8] = image->placement & 0xFFF;
    output[9] = image->placement >> 16 & 0xFFF;
    output[10] = image->width;
    output[14] = (output[9] & 256) >> 4 | (output[8] & 1023) >> 6 | 4 * (output[9] & 512);
    output[11] = image->height;
    packed = image->placement & 0xFFF;
    output[12] = (uint16)(4 * (packed - (packed & 0x1FC0)));
    packed = image->placement >> 16 & 0xFFF;
    output[13] = (uint16)(packed - (packed & 0x1F00));
    rectangle.x = output[8];
    rectangle.y = output[9];
    rectangle.w = (sint16)output[10] >> 2;
    rectangle.h = output[11];
    upload_font_pixels(&rectangle, (uint8 *)image + 16, bytes - 16);
    packed = image->format >> 8;
    if (!packed)
        return;
    uint32 palette_byte_offset = packed << 4;
    XASSERT(palette_byte_offset < bytes);

    uint8 *palette_data = (uint8 *)image + palette_byte_offset;
    if (*palette_data != 35)
        return;
    XASSERT(bytes - palette_byte_offset >= 16u);

    palette = (FONT_BITMAP_HEADER *)palette_data;
    rectangle.x = palette->placement & 0xFFF;
    rectangle.y = palette->placement >> 16 & 0xFFF;
    rectangle.w = palette->width;
    rectangle.h = palette->height;
    upload_font_pixels(&rectangle, (uint8 *)palette + 16, bytes - palette_byte_offset - 16);
    output[15] = (palette->placement >> 16 & 0xFFF) << 6 | palette->placement >> 4 & 63;
    return;
}

static void upload_menu_bitmap(FONT_BITMAP_HEADER *image, uint32 bytes, uint16 output[16])
{
    FUNCTION_MARKER(0x80065FB0, "RASHCDF.BIN");
    if (((uint8)image->format) == 0x40)
    {
        PSX_RECT rectangle;
        uint32 y, width, palette_offset;
        output[8] = image->placement & 0xFFF;
        output[9] = image->placement >> 16 & 0xFFF;
        y = output[9];
        output[10] = image->width;
        width = image->height;
        output[14] = (y & 0x100) >> 4 | (output[8] & 0x3FF) >> 6 | (y & 0x200) << 2;
        output[11] = (uint16)width;
        output[12] = (image->placement & 63) * 4;
        output[13] = image->placement >> 16 & 255;
        rectangle.x = output[8];
        rectangle.y = output[9];
        rectangle.w = (sint16)output[10] >> 2;
        rectangle.h = output[11];
        upload_font_pixels(&rectangle, (uint8 *)image + 16, bytes - 16);
        palette_offset = image->format >> 8;
        if (palette_offset)
        {
            uint32 palette_byte_offset = palette_offset << 4;
            XASSERT(palette_byte_offset < bytes);

            uint8 *palette_data = (uint8 *)image + palette_byte_offset;
            if (*palette_data == 0x23)
            {
                XASSERT(bytes - palette_byte_offset >= 16u);

                FONT_BITMAP_HEADER *palette = (FONT_BITMAP_HEADER *)palette_data;
                rectangle.x = palette->placement & 0xFFF;
                rectangle.y = palette->placement >> 16 & 0xFFF;
                rectangle.w = palette->width;
                rectangle.h = palette->height;
                upload_font_pixels(&rectangle, (uint8 *)palette + 16, bytes - palette_byte_offset - 16);
                output[15] = (palette->placement >> 16 & 0xFFF) << 6 | palette->placement >> 4 & 63;
            }
        }
    }
    return;
}

static uint32 upload_race_font(sint32 slot)
{
    uint16 texture[16] = {0};
    FONT_SLOT *entry;
    FONT_BITMAP_HEADER *image;
    uint32 y;
    uint32 height;
    FUNCTION_MARKER(0x80061430, "RASHCDI.BIN");
    slot = (sint8)slot;
    XASSERT((uint32)slot < FONT_SLOT_COUNT);

    entry = &font_slots[(uint32)slot];
    XASSERT(entry && entry->image && entry->image_bytes >= 16u && !((uintptr)entry->image & 3u));

    image = (FONT_BITMAP_HEADER *)entry->image;
    image->placement = image->placement & 0xFFFFF000 | font_system.race_x & 0xFFF;
    y = font_system.race_y;
    image = (FONT_BITMAP_HEADER *)entry->image;
    image->placement = image->placement & 0xF000FFFF | (y & 0xFFF) << 16;
    height = ((FONT_BITMAP_HEADER *)entry->image)->height;
    font_system.current_font = entry;
    font_system.race_y = (uint16)(y + height);
    upload_race_bitmap((FONT_BITMAP_HEADER *)entry->image, entry->image_bytes, texture);
    entry = font_system.current_font;
    entry->texture_page = texture[14];
    entry->texture_u = (uint8)texture[12];
    font_system.current_font->texture_v = (uint8)texture[13];
    font_system.current_font->palette_index = (uint8)0;
    font_system.current_font->mode = (uint8)3;
    return 3;
}

static uint32 upload_menu_font(sint32 slot)
{
    uint16 texture[16] = {0};
    FONT_BITMAP_HEADER *image;
    uint32 packed, y;
    FONT_SLOT *entry;
    FUNCTION_MARKER(0x80066188, "RASHCDF.BIN");
    slot = (sint8)slot;
    XASSERT((uint32)slot < FONT_SLOT_COUNT);

    font_system.current_font = &font_slots[(uint32)slot];
    if (!font_system.palette_count)
    {
        uint32 palette_slot = upload_palette(font_default_palette, ((sint16)font_system.menu_x), ((sint16)font_system.menu_y));
        font_system.current_font->palette_index = (uint8)palette_slot;
        font_system.menu_y = (uint16)(font_system.menu_y + 1);
    }
    entry = font_system.current_font;
    packed = font_system.menu_x;
    XASSERT(entry && entry->image && entry->image_bytes >= 16u && !((uintptr)entry->image & 3u));

    image = (FONT_BITMAP_HEADER *)entry->image;
    y = font_system.menu_y;
    image->placement = image->placement & 0xFFFFF000 | packed & 0xFFF;
    image = (FONT_BITMAP_HEADER *)entry->image;
    image->placement = image->placement & 0xF000FFFF | (y & 0xFFF) << 16;
    image = (FONT_BITMAP_HEADER *)entry->image;
    font_system.menu_y = (uint16)(y + ((FONT_BITMAP_HEADER *)entry->image)->height);
    /* Initialize semantic output for unsupported original image formats */
    upload_menu_bitmap(image, entry->image_bytes, texture);
    entry = font_system.current_font;
    entry->texture_page = texture[14];
    entry->texture_u = (uint8)texture[12];
    font_system.current_font->texture_v = (uint8)texture[13];
    font_system.current_font->palette_index = (uint8)0;
    font_system.current_font->mode = (uint8)3;
    return 3;
}

sint32 font_load_race(const char *name, uint32 upload, uint32 split)
{
    sint32 font_idx = -1;
    sint32 candidate_idx;
    FONT_SLOT *font;
    uint32 file_handle;
    HEAP_BLOCK *header_reservation = NULL;
    HEAP_BLOCK *pixel_reservation = NULL;
    uint32 bytes;
    uint32 header_bytes;
    uint32 pixel_bytes;
    uint32 glyph_idx;
    const FONT_GLYPH *glyph;
    FONT_FILE_HEADER *header_data = NULL;
    uint8 *pixel_data = NULL;
    FONT_FILE_HEADER file_header;
    int length;
    char path[128];
    FUNCTION_MARKER(0x80061528, "RASHCDI.BIN");
    if (!font_system.palette_count)
    {
        uint32 palette = upload_palette(font_default_palette, ((sint16)font_system.race_x), ((sint16)font_system.race_y));
        FONT_SLOT *current_font = font_system.current_font;
        if (current_font)
            current_font->palette_index = (uint8)palette;
        font_system.race_y = (uint16)(font_system.race_y + 1);
    }
    candidate_idx = font_system.last_slot + 1;
    if (candidate_idx < 0 || candidate_idx >= 4)
        candidate_idx = 0;
    if (!((sint8)font_slots[(uint32)candidate_idx].loaded))
        font_idx = candidate_idx;
    else
        for (candidate_idx = 0; candidate_idx < 4; ++candidate_idx)
        {
            if (!((sint8)font_slots[(uint32)candidate_idx].loaded))
            {
                font_idx = candidate_idx;
                break;
            }
        }
    // Reject a full table before replacing the previously selected font
    if (font_idx == -1)
        return -1;
    length = snprintf(path, sizeof(path), "DATA\\%s", name);
    XASSERT(!(length < 0 || length >= (int)sizeof(path)));

    if (split)
    {
        file_handle = data_file_open_device(path, data_file_service.default_device);
        if ((sint32)file_handle < 0)
            return -1;
        if (data_file_read_bytes(file_handle, &file_header, 32) != 32)
            goto failed_read;
        header_bytes = file_header.image_offset;
        pixel_bytes = file_header.bytes - header_bytes;
        if (header_bytes < 32 || (sint32)pixel_bytes < 0)
            goto failed_read;
        header_reservation = heap_alloc(header_bytes, 1);
        if (!header_reservation)
            goto failed_read;
        header_data = malloc(header_bytes);
        XASSERT(header_data);

        memcpy(header_data, &file_header, 32);
        bytes = header_bytes - 32;
        if (data_file_read_bytes(file_handle, (uint8 *)header_data + 32, bytes) != bytes)
            goto failed_read;
        pixel_reservation = heap_alloc(pixel_bytes, 1);
        if (!pixel_reservation)
            goto failed_read;
        pixel_data = malloc(pixel_bytes ? pixel_bytes : 1);
        if (!pixel_data)
            goto failed_read;
        if (data_file_read_bytes(file_handle, pixel_data, pixel_bytes) != pixel_bytes)
            goto failed_read;
        data_file_close_handle(file_handle);
    }
    else
    {
        file_handle = data_file_open_default(path);
        if (file_handle == UINT32_MAX)
        {
            data_file_close_result(file_handle);
            return 0;
        }
        DATA_FILE *file = &data_files[file_handle];
        header_reservation = heap_alloc(file->size, 0);
        if (header_reservation)
        {
            header_data = malloc(file->size ? file->size : 1);
            XASSERT(header_data);

            bytes = data_file_read_count(file_handle, file->size, header_data);
        }
        else
            bytes = UINT32_MAX;
        data_file_close_result(file_handle);
        if ((sint32)bytes < 0)
        {
            free(header_data);
            return 0;
        }
        header_bytes = bytes;
        XASSERT(header_data && header_bytes >= 32u);

        XASSERT(header_data->image_offset <= bytes);

        pixel_data = (uint8 *)header_data + header_data->image_offset;
        pixel_bytes = bytes - header_data->image_offset;
    }
    font = &font_slots[(uint32)font_idx];
    font_system.last_slot = font_idx;
    font_system.current_font = font;
    font->loaded = (uint8)1;
    bind_font_file(font, header_reservation, header_data, header_bytes, pixel_data, pixel_bytes);
    font->allocation = (uint8 *)header_data;
    if (split || upload)
    {
        if (((sint8)cur_session->mode) == 2)
            upload_menu_font(font_idx);
        else
            upload_race_font(font_idx);
        if (split)
        {
            heap_release(pixel_reservation);
            free(pixel_data);
            font_slots[(uint32)font_idx].image = NULL;
            font_slots[(uint32)font_idx].image_bytes = 0;
        }
    }
    font = font_system.current_font;
    if (font && ((sint8)font->loaded) == 1)
    {
        font->max_height = (uint16)0;
        font->max_advance = (uint16)0;
        for (glyph_idx = 0; glyph_idx < font->header->glyph_count; ++glyph_idx)
        {
            glyph = font->glyphs + glyph_idx;
            if (((sint16)font->max_height) < glyph->height)
                font->max_height = glyph->height;
            if (((sint16)font->max_advance) < glyph->advance)
                font->max_advance = glyph->advance;
        }
    }
    return (sint8)font_idx;

failed_read:
    data_file_close_handle(file_handle);
    if (pixel_reservation)
        heap_release(pixel_reservation);
    if (header_reservation)
        heap_release(header_reservation);
    free(pixel_data);
    free(header_data);
    return -1;
}

uint32 font_register_menu(MENU_ASSET *descriptor)
{
    sint32 selected = -1;
    uint32 candidate;
    uint8 *font_bytes;
    FONT_SLOT *cursor;
    FONT_SLOT *entry;
    FUNCTION_MARKER(0x80065CA8, "RASHCDF.BIN");
    if (!font_system.palette_count)
    {
        uint32 palette_slot = upload_palette(font_default_palette, ((sint16)font_system.menu_x), ((sint16)font_system.menu_y));
        FONT_SLOT *current_font = font_system.current_font;
        if (current_font)
            current_font->palette_index = (uint8)palette_slot;
        font_system.menu_y = (uint16)(font_system.menu_y + 1);
    }
    candidate = font_system.last_slot + 1;
    if ((sint32)candidate >= 4)
        candidate = 0;
    XASSERT(candidate < FONT_SLOT_COUNT);

    if (!((sint8)font_slots[candidate].loaded))
        selected = candidate;
    else
    {
        cursor = &font_slots[0];
        for (candidate = 0; candidate < 4; ++candidate, ++cursor)
        {
            if (!((sint8)cursor->loaded))
            {
                selected = candidate;
                break;
            }
        }
    }
    font_bytes = descriptor->data;
    selected = (sint8)selected;
    if (selected != -1)
    {
        entry = &font_slots[(uint32)selected];
        font_system.last_slot = selected;
        font_system.current_font = entry;
        entry->loaded = (uint8)1;
        entry = font_system.current_font;
        uint32 file_bytes = descriptor->file_bytes;
        XASSERT(file_bytes >= 32u);

        FONT_FILE_HEADER *header = (FONT_FILE_HEADER *)font_bytes;
        XASSERT(header && header->image_offset <= file_bytes);

        entry->allocation = NULL;
        bind_font_file(entry, descriptor->reservation, header, file_bytes, (uint8 *)header + header->image_offset, file_bytes - header->image_offset);
        if (descriptor->flags & 0x800)
            upload_menu_font(selected);
    }
    if ((uint32)descriptor->subtype == 1)
        menu_font_ids[0] = selected;
    else if ((uint32)descriptor->subtype == 2)
        menu_font_ids[2] = selected;
    else if ((uint32)descriptor->subtype == 3)
        menu_font_ids[1] = selected;
    entry = font_system.current_font;
    if (entry && ((sint8)entry->loaded) == 1)
    {
        const FONT_FILE_HEADER *header = entry->header;
        entry->max_height = (uint16)0;
        entry->max_advance = (uint16)0;
        if (header->glyph_count)
        {
            uint32 index = 0;
            do
            {
                const FONT_GLYPH *item = entry->glyphs + index;
                if (((sint16)entry->max_height) < item->height)
                    entry->max_height = item->height;
                if (((sint16)entry->max_advance) < item->advance)
                    entry->max_advance = item->advance;
                header = entry->header;
                ++index;
            } while (index < header->glyph_count);
        }
    }
    return selected;
}

static const FONT_GLYPH *find_sorted_glyph(uint32 ch, const FONT_GLYPH *table, uint32 count)
{
    FUNCTION_MARKER(0x8002D1F8, "SLUS_010.53");
    ch &= 255;
    while (count)
    {
        const FONT_GLYPH *item = table + (count >> 1);
        if (ch == (uint32)item->code)
            return item;
        if (ch > (uint32)item->code)
        {
            table = item + 1;
            --count;
        }
        count >>= 1;
    }
    return NULL;
}

const FONT_GLYPH *font_find_glyph(uint32 ch, const FONT_SLOT *font)
{
    FUNCTION_MARKER(0x8002D1A0, "SLUS_010.53");
    XASSERT(font && font->header && font->glyphs);

    ch &= 255;
    uint32 index = ch - 32;
    if (index < font->header->glyph_count && font->glyphs[index].code == ch)
        return font->glyphs + index;
    return find_sorted_glyph(ch, font->glyphs, font->header->glyph_count);
}

uint32 font_measure_text(uint32 font, const uint8 *text)
{
    FUNCTION_MARKER(0x8002D0D8, "SLUS_010.53");
    uint32 total = 0;
    uint32 i;
    sint32 n;
    const FONT_GLYPH *glyph;
    FONT_SLOT *record;
    if (font == 0xffffffff)
        return 0;
    XASSERT(font < FONT_SLOT_COUNT);

    record = &font_slots[font];
    n = (uint32)strlen((const char *)text);
    for (i = 0; ((sint32)i) < n; ++i)
    {
        glyph = font_find_glyph(text[i], record);
        if (glyph)
            total += ((sint8)((uint8)glyph->advance));
    }
    return ((sint16)total);
}

uint32 font_draw_text(uint32 font, const uint8 *text, uint32 x, uint32 y, uint32 *link, uint32 color)
{
    FUNCTION_MARKER(0x8002CDC8, "SLUS_010.53");
    uint32 clut;
    uint32 page;
    uint32 n;
    uint32 space = 8;
    const FONT_GLYPH *glyph;
    RENDER_CONTEXT *context;
    uint8 *packet;
    uint8 *cursor;
    uint32 i;
    uint32 emitted = 0;
    FONT_SLOT *record;
    if (font == 0xffffffff)
        return 0xffffffff;
    y &= 65535;
    XASSERT(font < FONT_SLOT_COUNT);

    record = &font_slots[font];
    clut = font_system.clut[(sint32)((uint32)(sint8)record->palette_index)];
    page = record->texture_page;
    n = (uint32)strlen((const char *)text);
    glyph = font_find_glyph(32, record);
    if (glyph)
        space = ((sint8)((uint8)glyph->advance));
    context = cur_render_context;
    cursor = context->packet_cursor;
    if ((sint64)(cursor - context->packet_storage) + 40 * n >= packet_queue.limit_offset)
    {
        cursor = packet_queue_reserve(cursor, 40 * n);
        cur_render_context->packet_cursor = cursor;
    }
    packet = cur_render_context->packet_cursor;
    color |= 0x2e000000;
    for (i = 0; ((sint32)i) < ((sint32)n); ++i)
    {
        uint32 ch = text[i], left, right, top, bottom, u0, u1, v0, v1, h, dx, dy;
        if (ch == 32)
        {
            x += space;
            continue;
        }
        glyph = font_find_glyph(ch, record);
        if (!glyph)
            continue;
        ++emitted;
        dx = ((sint8)((uint8)glyph->offset_x));
        dy = ((sint8)((uint8)glyph->offset_y));
        u0 = record->texture_u + glyph->u;
        v0 = record->texture_v;
        h = glyph->height;
        left = ((sint16)(x + dx));
        right = ((sint16)(x + dx + glyph->width));
        u1 = u0 + glyph->width & 255;
        u0 &= 255;
        v0 += glyph->v;
        v1 = (v0 + h & 255) << 8;
        v0 = (v0 & 255) << 8;
        /* MIPS ORs SIGN-extended x into packed XY. Do not mask it to 16 bits:
         * negative x intentionally reproduces the original upper-half effect. */
        XASSERT(context->packet_storage && sizeof(POLY_FT4) <= context->packet_bytes && (uintptr)packet >= (uintptr)context->packet_storage && (uintptr)packet - (uintptr)context->packet_storage <= context->packet_bytes - (sizeof(POLY_FT4)));

        POLY_FT4 *poly = (POLY_FT4 *)packet;
        uint32 *ordering_tag = link;
        poly->tag = *ordering_tag | 0x09000000;
        poly->rgbc.rgbc = color;
        top = (y + dy) << 16;
        bottom = (y + dy + h) << 16;
        poly->p[0].xy.xy = left | top;
        poly->p[1].xy.xy = right | top;
        poly->p[0].uv_attr = u0 | v0 | clut << 16;
        poly->p[2].xy.xy = left | bottom;
        poly->p[2].uv_attr = u0 | v1;
        poly->p[3].xy.xy = right | bottom;
        poly->p[3].uv_attr = u1 | v1;
        poly->p[1].uv_attr = u1 | v0 | page << 16;
        *ordering_tag = gpu_packet_link((uintptr)poly);
        x += ((sint8)((uint8)glyph->advance));
        packet += 40;
    }
    context = cur_render_context;
    cursor = context->packet_cursor;
    XASSERT(context->packet_storage && 40 <= context->packet_bytes && (uintptr)cursor >= (uintptr)context->packet_storage && (uintptr)cursor - (uintptr)context->packet_storage <= context->packet_bytes - (40));

    context->packet_cursor = cursor + 40 * emitted;
    return 40 * emitted;
}

uint32 font_draw_aligned(uint32 font, const uint8 *text, const uint16 rectangle[4], uint32 *link, uint32 color, uint32 mode)
{
    uint32 x, y, width, text_width;
    FUNCTION_MARKER(0x8002CC74, "SLUS_010.53");
    if (mode > 2)
        return 2;
    if (!mode)
    {
        x = ((sint16)rectangle[0]);
        y = ((sint16)rectangle[1]);
    }
    else
    {
        text_width = font_measure_text(font, text);
        if (mode == 1)
        {
            x = rectangle[0];
            width = rectangle[2];
            y = ((sint16)rectangle[1]);
        }
        else
        {
            width = rectangle[2];
            x = rectangle[0];
            y = ((sint16)rectangle[1]);
            text_width = ((sint32)text_width) >> 1;
            width = ((sint32)(width << 16)) >> 17;
        }
        x = ((sint16)(uint16)(x + width - text_width));
    }
    return font_draw_text(font, text, x, y, link, color);
}

uint32 font_init_race(void)
{
    uint32 index;
    const RESOURCE_TEXTURE_PLACEMENT *table;
    uint32 flags;

    FUNCTION_MARKER(0x80063C20, "RASHCDI.BIN");
    if (font_system.initialized)
        return 1;
    font_system.initialized = 1;
    for (index = 0; index < 4; ++index)
    {
        font_slots[index].loaded = (uint8)0;
        font_slots[index].reservation = 0;
        free(font_slots[index].allocation);
        font_slots[index].allocation = NULL;
        font_slots[index].header = NULL;
        font_slots[index].glyphs = NULL;
        font_slots[index].image = NULL;
        font_slots[index].image_bytes = 0;
    }
    font_system.current_font = NULL;
    font_system.last_slot = 0;
    font_system.palette_count = (uint16)0;
    if (font_system.strings)
        free(font_system.strings->file_allocation);
    free(font_system.strings);
    font_system.strings = NULL;
    font_system.strings_reservation = NULL;
    table = resource_texture_layout(cur_session->player_count);
    font_system.race_x = (uint16)((table[19].page_flags & 15u) << 6);
    flags = table[19].page_flags;
    index = table[19].v;
    font_system.menu_x = (uint16)960;
    font_system.menu_y = (uint16)256;
    font_system.race_y = (uint16)(index + 16 * (flags & 16));
    return 0x80060000;
}

uint32 font_release_race(void)
{
    uint32 i;
    FUNCTION_MARKER(0x80063D24, "RASHCDI.BIN");
    if (font_system.initialized)
    {
        for (i = 0; i < 4; ++i)
        {
            font_release(i);
        }
        font_system.current_font = NULL;
        font_system.last_slot = 0;
        if (font_system.strings)
            free(font_system.strings->file_allocation);
        free(font_system.strings);
        font_system.strings = NULL;
        font_system.palette_count = (uint16)0;
    }
    localization_release();
    font_system.initialized = 0;
    return 0x80060000;
}

/* Literal word-wrap state and signed truncation from F:80066318 MIPS. */

uint32 text_draw_wrapped(uint32 font, uint8 *text, const uint16 rect[4], uint32 gap, uint32 *link, uint32 color)
{
    FUNCTION_MARKER(0x80066318, "RASHCDF.BIN");
    uint32 step;
    uint32 length = 0;
    uint32 space = 8;
    uint32 last_break = 0;
    uint32 word_width = 0;
    uint32 width = 0;
    uint32 index = 0;
    uint32 start = 0;
    uint32 y;
    sint32 bottom;
    FONT_SLOT *record;
    const FONT_GLYPH *glyph;
    if (font == 0xffffffff)
        return 0xffffffff;
    XASSERT(font < FONT_SLOT_COUNT);

    record = &font_slots[font];
    step = record->max_height + gap;
    while (text[length])
    {
        ++length;
    }
    glyph = font_find_glyph(32, record);
    if (glyph)
        space = ((sint8)((uint8)glyph->advance));
    y = ((sint16)rect[1]);
    bottom = y + ((sint16)rect[3]);
    while (((sint32)index) < ((sint32)length))
    {
        uint32 character = text[index];
        if (character == 10)
        {
            if (width)
                start = index + 1;
            y += step;
            if (bottom < ((sint32)(((sint16)y) + ((uint32)((sint16)step)))))
                break;
        }
        else
        {
            if (character == 32)
            {
                width += space;
                word_width = 0;
                last_break = index;
            }
            else
            {
                glyph = font_find_glyph(character, record);
                if (glyph)
                {
                    uint32 advance = ((sint8)((uint8)glyph->advance));
                    width += advance;
                    word_width += advance;
                }
            }
            if (((sint16)rect[2]) < ((sint32)width))
            {
                uint32 saved;
                if (!last_break)
                    last_break = index;
                saved = text[last_break];
                text[last_break] = 0;
                font_draw_text(font, text + start, ((sint16)rect[0]), ((sint16)y), link, color);
                y += step;
                text[last_break] = (uint8)saved;
                if (bottom < ((sint32)(((sint16)y) + ((uint32)((sint16)step)))))
                    break;
                start = last_break + 1;
                width = word_width;
            }
        }
        ++index;
    }
    if (!width)
        return y << 16;
    if (bottom < ((sint32)(((sint16)y) + ((uint32)((sint16)step)))))
        return 1;
    return font_draw_text(font, text + start, ((sint16)rect[0]), ((sint16)y), link, color);
}

static uint32 text_draw_wrapped_id(uint32 font, uint32 id, const uint16 rect[4], uint32 gap, uint32 *link, uint32 color);

typedef struct LOCALIZATION_FILE_HEADER
{
    uint32 retained_prefix[4], section_offset, retained_section[3];
    sint32 count;
} LOCALIZATION_FILE_HEADER;

typedef char localization_file_header_size[sizeof(LOCALIZATION_FILE_HEADER) == 36 ? 1 : -1];

void text_draw_id(uint32 font, uint32 id, uint32 x, uint32 y, uint32 *link, uint32 color)
{
    FUNCTION_MARKER(0x8002CD78, "SLUS_010.53");
    const LOCALIZATION_TABLE *table = font_system.strings;
    if (table)
    {
        XASSERT(table && (uint32)(id) < table->count);

        font_draw_text(font, table->strings[id], ((sint16)x), ((sint16)y), link, color);
    }
}

uint32 text_draw_aligned_id(uint32 font_id, uint32 string_id, const uint16 rect[4], uint32 *ordering_link, uint32 color, uint32 layout_mode)
{
    uint32 box_width_bits;

    FUNCTION_MARKER(0x8002CB08, "SLUS_010.53");
    uint8 *text;
    const LOCALIZATION_TABLE *localization;
    uint32 x, y, text_width, box_width;
    if (layout_mode > 3)
        return 3;
    if (layout_mode == 3)
    {
        if (!(session_state.initialized_groups & 16))
            return 0;
        return text_draw_wrapped_id(font_id, string_id, rect, 0, ordering_link, color);
    }
    if (layout_mode == 0)
    {
        x = ((sint16)rect[0]);
        y = ((sint16)rect[1]);
        localization = font_system.strings;
        XASSERT(localization && (uint32)(string_id) < localization->count);

        text = localization->strings[string_id];
    }
    else
    {
        localization = font_system.strings;
        XASSERT(localization && (uint32)(string_id) < localization->count);

        text = localization->strings[string_id];
        text_width = font_measure_text(font_id, text);
        x = rect[0];
        box_width = rect[2];
        y = ((sint16)rect[1]);
        if (layout_mode == 2)
        {
            text_width = text_width >> 1 | text_width & 0x80000000;
            box_width = (box_width_bits = ((sint16)box_width), (box_width_bits >> 1 | box_width_bits & 0x80000000));
        }
        x = ((sint16)(x + box_width - text_width));
        localization = font_system.strings;
        XASSERT(localization && (uint32)(string_id) < localization->count);

        text = localization->strings[string_id];
    }
    return font_draw_text(font_id, text, x, y, ordering_link, color);
}

uint32 localization_bind(uint8 *file, uint32 bytes, HEAP_BLOCK *reservation)
{
    XASSERT(file && bytes >= 36u && !((uintptr)file & 3u));

    const LOCALIZATION_FILE_HEADER *header = (const LOCALIZATION_FILE_HEADER *)file;
    uint32 base = header->section_offset;
    FUNCTION_MARKER(0x80065F4C, "RASHCDF.BIN");
    font_system.strings_reservation = reservation;
    sint32 signed_count = header->count;
    XASSERT(base <= bytes - 16u && !((base + 16u) & 3u) && signed_count >= 0);

    uint32 start = base + 16;
    uint32 count = signed_count;
    XASSERT(start >= 36u && count <= (bytes - start) / 4u);

    uint32 end = start + 4 * count;
    const uint32 *offsets = (const uint32 *)(file + start);
    uint64 allocation_bytes = sizeof(LOCALIZATION_TABLE) + (uint64)count * sizeof(uint8 *);
    XASSERT(allocation_bytes <= (uint64)((size_t)-1));

    LOCALIZATION_TABLE *table = malloc((size_t)allocation_bytes);
    XASSERT(table);

    table->count = count;
    table->file_allocation = NULL;
    for (uint32 index = 0; index < count; ++index)
    {
        uint32 offset = offsets[index];
        XASSERT(offset < bytes - base);

        uint32 position = base + offset;
        const uint8 *terminator = memchr(file + position, 0, bytes - position);
        XASSERT(terminator);

        uint32 string_end = (uint32)(terminator - file) + 1u;
        XASSERT(string_end <= start || position >= end);

        table->strings[index] = file + position;
    }
    LOCALIZATION_TABLE *previous = font_system.strings;
    font_system.strings = table;
    if (previous)
        free(previous->file_allocation);
    free(previous);
    return 0x80060000;
}

uint32 localization_load(const char *name)
{
    char path[128];
    uint32 bytes_read;
    uint8 *file_data = NULL;
    sint32 length;

    FUNCTION_MARKER(0x80063D94, "RASHCDI.BIN");
    length = snprintf(path, sizeof(path), "DATA\\%s", name);
    XASSERT(length >= 0 && (uint32)length < sizeof(path));
    {
        uint32 file_handle = data_file_open(path);
        font_system.strings_reservation = 0;
        bytes_read = UINT32_MAX;
        if (file_handle != UINT32_MAX)
        {
            DATA_FILE *file_record = &data_files[file_handle];
            font_system.strings_reservation = heap_alloc(file_record->size, 0);
            if (font_system.strings_reservation)
            {
                file_data = malloc(file_record->size ? file_record->size : 1);
                XASSERT(file_data);

                bytes_read = data_file_read(file_handle, file_data, file_record->size);
            }
        }
        data_file_close(file_handle);
    }
    if ((sint32)bytes_read < 0)
    {
        free(file_data);
        return bytes_read;
    }
    uint32 status = localization_bind(file_data, bytes_read, font_system.strings_reservation);
    font_system.strings->file_allocation = file_data;
    return status;
}

void localization_release(void)
{
    FUNCTION_MARKER(0x8002C9A8, "SLUS_010.53");
    HEAP_BLOCK *address = font_system.strings_reservation;
    if (address)
    {
        heap_release(address);
        font_system.strings_reservation = NULL;
    }
    if (font_system.strings)
        free(font_system.strings->file_allocation);
    free(font_system.strings);
    font_system.strings = NULL;
}

static uint32 text_draw_wrapped_id(uint32 font, uint32 id, const uint16 rect[4], uint32 gap, uint32 *link, uint32 color)
{
    const LOCALIZATION_TABLE *table;
    FUNCTION_MARKER(0x800662CC, "RASHCDF.BIN");
    table = font_system.strings;
    if (!table)
        return 0x80060000; /* v0 retains the entry LUI result. */
    gap &= 65535;
    if (gap >= 32768)
        gap |= 0xffff0000;
    XASSERT(table && (uint32)(id) < table->count);

    return text_draw_wrapped(font, table->strings[id], rect, gap, link, color);
}

uint32 text_measure_id(uint32 font, uint32 string_id)
{
    FUNCTION_MARKER(0x8002D0A8, "SLUS_010.53");
    const LOCALIZATION_TABLE *table = font_system.strings;
    XASSERT(table && (uint32)(string_id) < table->count);

    return font_measure_text(font, table->strings[string_id]);
}
