#ifndef FONT_H
#define FONT_H

#include "xport.h"
#include "runtime.h"
#include "common.h"

enum
{
    FONT_SLOT_COUNT = 4
};

typedef struct FONT_FILE_HEADER
{
    uint32 tag, bytes;
    uint16 format, glyph_count;
    uint32 retained_words[2], glyphs_offset, retained_word, image_offset;
} FONT_FILE_HEADER;

typedef struct FONT_GLYPH
{
    uint8 code, retained_byte, width, height, u, retained_u, v, retained_v;
    sint8 advance, offset_x, offset_y;
} FONT_GLYPH;

typedef char font_file_header_size[sizeof(FONT_FILE_HEADER) == 32 ? 1 : -1];
typedef char font_glyph_size[sizeof(FONT_GLYPH) == 11 ? 1 : -1];

typedef struct FONT_SLOT
{
    uint8 loaded, reserved, mode, palette_index;
    HEAP_BLOCK *reservation;
    /* Race files own this allocation; menu fonts borrow MENU_ASSET data */
    uint8 *allocation;
    const FONT_FILE_HEADER *header;
    const FONT_GLYPH *glyphs;
    uint8 *image;
    uint32 image_bytes;
    uint16 texture_page;
    uint8 texture_u, texture_v;
    uint16 max_height, max_advance;
} FONT_SLOT;

extern FONT_SLOT font_slots[FONT_SLOT_COUNT];

struct LOCALIZATION_TABLE;

typedef struct FONT_SYSTEM_STATE
{
    uint32 initialized, last_slot;
    HEAP_BLOCK *strings_reservation;
    struct LOCALIZATION_TABLE *strings;
    uint16 clut[4];
    uint16 menu_x, menu_y, race_x, race_y, palette_count;
    uint32 race_font_id;
    FONT_SLOT *current_font;
} FONT_SYSTEM_STATE;

extern FONT_SYSTEM_STATE font_system;
extern uint32 menu_font_ids[3];

struct MENU_ASSET;
const FONT_GLYPH *font_find_glyph(uint32 ch, const FONT_SLOT *font);
sint32 font_load_race(const char *name, uint32 upload, uint32 split);
uint32 font_register_menu(struct MENU_ASSET *descriptor);
void font_release(uint32 index);

extern const uint32 font_default_palette[8];

uint32 font_measure_text(uint32 font, const uint8 *text);
uint32 font_draw_text(uint32 font, const uint8 *text, uint32 x, uint32 y, uint32 *link, uint32 color);
uint32 font_draw_aligned(uint32 font, const uint8 *text, const uint16 rectangle[4], uint32 *link, uint32 color, uint32 mode);

uint32 font_init_menu(void);

uint32 font_release_menu(void);
uint32 font_init_race(void);
uint32 font_release_race(void);

uint32 text_draw_wrapped(uint32 font, uint8 *text, const uint16 rect[4], uint32 gap, uint32 *link, uint32 color);

typedef struct LOCALIZATION_TABLE
{
    uint32 count;
    /* NULL for MENU_ASSET borrows; race tables own their file bytes */
    uint8 *file_allocation;
    uint8 *strings[];
} LOCALIZATION_TABLE;

uint32 localization_bind(uint8 *file, uint32 bytes, HEAP_BLOCK *reservation);
uint32 localization_load(const char *name);
void localization_release(void);

void text_draw_id(uint32 font, uint32 id, uint32 x, uint32 y, uint32 *link, uint32 color);
uint32 text_draw_aligned_id(uint32 font_id, uint32 string_id, const uint16 rect[4], uint32 *ordering_link, uint32 color, uint32 layout_mode);
uint32 text_measure_id(uint32 font, uint32 string_id);

#endif
