#ifndef MENU_ENTRIES_H
#define MENU_ENTRIES_H

#include "xport.h"
#include "session.h"

typedef struct MENU_RECT_LABEL
{
    uint16 label_id, mode;
    uint16 rectangle[4];
    uint32 color;
} MENU_RECT_LABEL;

extern MENU_RECT_LABEL menu_rect_labels[60];

typedef struct MENU_TEXT_LABEL
{
    uint16 label_id, reserved_halfword, x, y;
    uint32 color, reserved_word;
} MENU_TEXT_LABEL;

extern MENU_TEXT_LABEL menu_text_labels[6];

typedef struct MENU_SPRITE
{
    uint32 image_id, color;
    uint16 x, y;
} MENU_SPRITE;

extern MENU_SPRITE menu_sprites[129];
extern MENU_SPRITE menu_highlights[94];
extern MENU_SPRITE resource_sprites[127];

typedef struct MENU_RECTANGLE
{
    uint16 reserved, mode;
    uint32 color;
    uint16 left, top, right, bottom;
} MENU_RECTANGLE;

typedef struct MENU_FRAME
{
    MENU_RECTANGLE outer, inner;
    uint16 flags;
} MENU_FRAME;

extern MENU_FRAME menu_frames[12];

typedef struct MENU_STAT_PANEL
{
    uint16 y, label_x, bar_x, row_step;
    uint32 label_color, empty_color, filled_color;
} MENU_STAT_PANEL;

extern MENU_STAT_PANEL menu_stat_panels[10];

typedef struct MENU_STAT_RANGE
{
    uint32 minimum, maximum;
    uint16 label_id, reserved;
} MENU_STAT_RANGE;

extern const MENU_STAT_RANGE menu_stat_ranges[3];
extern const uint32 rider_stat_targets[PLAYER_RIDER_COUNT][3];

typedef struct MENU_STAT_PANEL_STATE
{
    uint32 displayed[3];
} MENU_STAT_PANEL_STATE;

extern MENU_STAT_PANEL_STATE menu_stat_panel_state;

typedef struct MENU_CHOICE_LABEL
{
    uint16 reserved, selector;
    uint32 label_id, normal_color, selected_color, disabled_color;
    uint16 x, y;
} MENU_CHOICE_LABEL;

extern MENU_CHOICE_LABEL menu_choice_labels[94];

typedef struct MENU_SLIDER_PANEL
{
    uint16 focus_selector;
    uint8 slot, flags;
    uint16 x, y, width, height;
    uint32 empty_color, filled_color;
} MENU_SLIDER_PANEL;

extern MENU_SLIDER_PANEL menu_slider_panels[6];

typedef struct MENU_ANIMATED_SPRITE
{
    uint32 image_id, color;
    uint16 x, y;
    uint8 frame_count, frame_width, frame_height, frame_delay;
    uint8 frame_index, delay_ticks, u_offset, v_offset, flags, reserved[3];
} MENU_ANIMATED_SPRITE;

typedef struct MENU_CHOICE_ARROWS
{
    MENU_ANIMATED_SPRITE sprites[2];
} MENU_CHOICE_ARROWS;

extern MENU_CHOICE_ARROWS menu_choice_arrows[94];

typedef struct MENU_INFO_PANEL
{
    uint16 rectangle[4], selector, mode;
    uint32 color, reserved_word;
    uint8 line_height, delay_limit, scroll_step, delay_ticks;
} MENU_INFO_PANEL;

extern MENU_INFO_PANEL menu_info_panels[177];

typedef struct MENU_MOVIE
{
    uint32 clip_id, display_mode;
    uint16 legacy_control, repeat, x, y;
    uint32 frame_count, reserved_word;
} MENU_MOVIE;

extern MENU_MOVIE menu_movies[53];

typedef struct MENU_RESOURCE_SPRITE
{
    uint16 x, y, selector, flags;
} MENU_RESOURCE_SPRITE;

extern MENU_RESOURCE_SPRITE menu_resource_sprites[46];

typedef struct MENU_INFO_TEXT
{
    uint16 label_id;
    uint8 mode, reserved;
    uint32 color;
} MENU_INFO_TEXT;

extern MENU_INFO_TEXT menu_info_texts[739];

typedef struct MENU_ENTRY
{
    uint32 navigation_flags, draw_flags;
    uint16 kind, flags;
    uint32 reserved;
    MENU_RECT_LABEL *rect_label;
    MENU_TEXT_LABEL *text_label;
    MENU_SPRITE *sprite;
    MENU_FRAME *frame;
    MENU_STAT_PANEL *stat_panel;
    MENU_CHOICE_LABEL *choice_label;
    MENU_SLIDER_PANEL *slider_panel;
    MENU_CHOICE_ARROWS *choice_arrows;
    MENU_INFO_PANEL *info_panel;
    MENU_MOVIE *movie;
    MENU_RESOURCE_SPRITE *resource_sprite;
    MENU_SPRITE *highlight;
} MENU_ENTRY;

extern MENU_ENTRY menu_entries[508];
void menu_entries_reset(void);

typedef struct MENU_HEADER
{
    uint16 flags, phase, selected, kind, count, parent;
    uint8 enter_layer, exit_layer, first_player, player_count;
    MENU_ENTRY *entries;
} MENU_HEADER;

extern MENU_HEADER *const menu_headers[59];
void menu_headers_reset(void);

#endif
