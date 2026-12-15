#ifndef MENU_RENDER_H
#define MENU_RENDER_H

#include "xport.h"
#include "menu_entries.h"
#include "runtime.h"

uint32 info_panel_draw(MENU_HEADER *menu, MENU_ENTRY *entry);

typedef uint32 (*MENU_ENTRY_FN)(MENU_HEADER *menu, MENU_ENTRY *entry);
uint32 menu_draw_sprite(MENU_HEADER *menu, const MENU_SPRITE *image, uint32 *link);
uint32 menu_draw_sprite_entry(MENU_HEADER *menu, MENU_ENTRY *entry);
uint32 menu_draw_sprite_label(MENU_HEADER *menu, MENU_ENTRY *entry);
uint32 menu_draw_resource_sprite(MENU_HEADER *menu, MENU_ENTRY *entry);
uint32 menu_draw_choice_label(MENU_HEADER *menu, MENU_ENTRY *entry);
uint32 menu_draw_choice_arrows(MENU_HEADER *menu, MENU_ENTRY *entry);
uint32 menu_draw_rider_stats(MENU_HEADER *menu, MENU_ENTRY *entry);
uint32 menu_draw_text_label(MENU_HEADER *menu, MENU_ENTRY *entry);
uint32 menu_draw_rect_label(MENU_HEADER *menu, MENU_ENTRY *entry);
uint32 menu_prepare_movie(MENU_HEADER *menu, MENU_ENTRY *entry);
uint32 menu_draw_movie(MENU_HEADER *menu, MENU_ENTRY *entry);
uint32 menu_draw_frame_entry(MENU_HEADER *menu, MENU_ENTRY *entry);
uint32 menu_draw_slider_panel(MENU_HEADER *menu, MENU_ENTRY *entry);
uint32 menu_draw_frame(MENU_HEADER *menu, const MENU_FRAME *frame, uint32 *link);
uint32 menu_draw_keyboard(MENU_HEADER *menu, MENU_ENTRY *entry);

typedef struct MENU_DRAW_STATE
{
    uint16 offset_x, offset_y;
    uint16 info_scroll_y;
    uint8 layer;
    /* Menu overlay reload resets the borrowed roots, not their storage */
    uint32 *primary_ot, *secondary_ot;
    uint32 present_no, buffer_idx;
} MENU_DRAW_STATE;

extern MENU_DRAW_STATE menu_draw_state;

uint32 menu_draw_layer(MENU_HEADER *menu);

uint32 menu_draw_phase(MENU_HEADER *menu);
uint32 menu_draw_offset(MENU_HEADER *menu);
uint32 menu_slide_phase(MENU_HEADER *menu);

enum
{
    MENU_STATISTIC_ROWS = 3,
    MENU_STATISTIC_PLAYERS = 2,
    MENU_WINNING_LINES = 3,
    MENU_PLACEMENT_COUNT = 2,
    MENU_REWARD_LINES = 2
};

typedef struct MENU_STATISTICS
{
    uint16 interactions[MENU_STATISTIC_ROWS][MENU_STATISTIC_PLAYERS], interaction_ticks;
    uint16 winnings_display[MENU_WINNING_LINES], winnings_target[MENU_WINNING_LINES], winnings_ticks;
    uint16 event_round, placements[MENU_PLACEMENT_COUNT], reward_text[MENU_REWARD_LINES];
    uint8 career_ticks;
} MENU_STATISTICS;

extern MENU_STATISTICS menu_statistics;

#endif
