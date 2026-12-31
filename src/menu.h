#ifndef MENU_H
#define MENU_H

#include "xport.h"
#include "menu_entries.h"
#include "runtime.h"
#include "menu_render.h"

typedef struct MENU_FRAME_STATE
{
    uint32 callback_ticks;
    uint32 present_ticks;
    uint32 countdown;
    uint32 elapsed_ticks;
    uint32 transition_ticks;
    uint32 idle_ticks;
} MENU_FRAME_STATE;

extern MENU_FRAME_STATE menu_frame_state;

#if USE_NET
const char *menu_multiplayer_label(const MENU_HEADER *menu, const MENU_ENTRY *entry);
const char *menu_multiplayer_help(const MENU_HEADER *menu);
#endif

uint32 menu_run_startup(void);
uint32 menu_run_session(void);

typedef struct MENU_NAVIGATION_STATE
{
    uint8 actions, entry_mask, player, return_id, confirm_choice;
} MENU_NAVIGATION_STATE;

extern MENU_NAVIGATION_STATE menu_navigation_state;

uint32 menu_select_next_entry(MENU_HEADER *menu);
uint32 menu_select_prev_entry(MENU_HEADER *menu);

uint32 menu_find_first_entry(MENU_HEADER *menu);

uint32 menu_find_default_entry(MENU_HEADER *menu);
uint32 menu_find_choice_entry(MENU_HEADER *menu, uint32 subtype);

typedef struct MENU_SELECTION_STATE
{
    uint16 cur_id;
    uint16 next_id;
    uint16 return_id;
    uint16 walk_id;
    MENU_HEADER *current_menu;
    MENU_ENTRY *current_entry;
    MENU_ENTRY *previous_entry;
    uint8 time_trial_complete, next_player;
} MENU_SELECTION_STATE;

extern MENU_SELECTION_STATE menu_selection_state;

uint32 menu_finish_transition(void);

uint32 menu_open(uint32 id);
uint32 menu_reset_hierarchy(sint16 id);
uint32 menu_reset_choices(void);

typedef uint32 (*MENU_UPDATE_FN)(MENU_HEADER *menu);
uint32 menu_update(void);

uint32 menu_vehicle_type_label(sint32 player);
uint32 menu_vehicle_variant_label(sint32 player, sint32 option);
uint32 menu_rider_label(sint32 rider);
uint32 menu_course_label(sint32 track);
uint32 menu_choice_label_kind(MENU_ENTRY *entry);
uint32 menu_difficulty_label(uint32 difficulty, uint32 game_mode);
MENU_INFO_TEXT *menu_info_text_for_selector(uint32 selector);

uint32 menu_reset_race_setup(uint32);

uint32 menu_reset_time_trial_setup(uint32 id);

typedef struct MENU_CALLBACKS
{
    MENU_UPDATE_FN input[59];
    MENU_UPDATE_FN resource_input[37];
    MENU_UPDATE_FN prepare[59];
    MENU_UPDATE_FN draw[59];
    MENU_ENTRY_FN entry_prepare[20];
    MENU_ENTRY_FN entry_draw[20];
} MENU_CALLBACKS;

extern MENU_CALLBACKS menu_callbacks;

uint32 menu_callbacks_init_input(void);
uint32 menu_callbacks_init_draw(void);

typedef struct MENU_ROUTES
{
    uint32 forward[59];
    uint32 back[59];
    uint32 object_focus[6];
    uint32 entry_focus[81];
    uint32 entry_forward[81];
} MENU_ROUTES;

extern MENU_ROUTES menu_routes;

typedef struct MENU_RESULT_MESSAGE
{
    uint16 text_id;
    uint32 detail_image, outcome_image;
} MENU_RESULT_MESSAGE;

extern MENU_RESULT_MESSAGE menu_result_message;

#endif
