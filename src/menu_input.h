#ifndef MENU_INPUT_H
#define MENU_INPUT_H

#include "xport.h"
#include "menu_assets.h"
#include "menu_entries.h"
#include "runtime.h"

typedef struct RESOURCE_OPTION
{
    uint8 kind, value, flags, mask;
    uint16 reserved, record_count;
    const RESOURCE_RECORD *records;
} RESOURCE_OPTION;

typedef struct RESOURCE_ROOT
{
    uint8 count, value_group, kind, selected;
    const RESOURCE_OPTION *options;
} RESOURCE_ROOT;

typedef struct RESOURCE_SELECTION_STATE
{
    RESOURCE_ROOT *current_root;
    RESOURCE_ROOT *groups[3];
    const RESOURCE_OPTION *previous_option, *current_option;
    uint8 available_count;
} RESOURCE_SELECTION_STATE;

extern RESOURCE_ROOT resource_roots[37];
extern RESOURCE_ROOT *resource_directory[37];
extern RESOURCE_SELECTION_STATE resource_selection_state;
void resource_choices_reset(void);

void resource_choice_apply(RESOURCE_ROOT *resource);
uint32 resource_choices_set_mode_mask(uint32 mode);

void resource_select_entry(MENU_ENTRY *entry);
uint32 resource_choice_select_value(RESOURCE_ROOT *resource, uint32 option_value);
void resource_refresh_menu(void);

uint32 resource_choice_prev_index(const RESOURCE_ROOT *root);
uint32 resource_choice_next_index(const RESOURCE_ROOT *root);

void resource_choice_set_game_mode(MENU_ENTRY *entry);

uint32 resource_choices_bind_roots(void);

uint32 resource_choice_select_prev(RESOURCE_ROOT *choices);
uint32 resource_choice_select_next(RESOURCE_ROOT *choices);

uint32 resource_choices_apply_available(void);
uint32 resource_choices_sync_from_settings(void);

typedef struct MENU_SLIDER
{
    uint32 min, max;
    sint16 step;
    sint8 preview_category;
    uint32 level;
} MENU_SLIDER;

typedef struct MENU_VOLUME_STATE
{
    MENU_SLIDER saved[7], sliders[7];
    MENU_SLIDER *active;
    uint32 *level;
    uint32 preview_pending;
    uint8 saved_mode;
} MENU_VOLUME_STATE;

extern MENU_VOLUME_STATE menu_volume_state;
extern const MENU_SLIDER menu_volume_defaults[7];
void menu_slider_bind(MENU_ENTRY *entry);
MENU_SLIDER *menu_slider_find(const MENU_SLIDER_PANEL *panel);
uint32 menu_volume_options(MENU_HEADER *menu);

typedef struct MENU_KEYBOARD_STATE
{
    uint32 column, row, cursor, unlock_flags;
    char text[9], accepted[9];
} MENU_KEYBOARD_STATE;

extern MENU_KEYBOARD_STATE menu_keyboard_state;
extern const char menu_keyboard_keys[];
uint32 menu_code_input(MENU_HEADER *menu);
uint32 menu_record_name(MENU_HEADER *menu);

typedef struct MENU_OPTIONS_STATE
{
    uint8 player_values[6][2];
    uint8 mode_values[2];
    uint8 track_enabled[18];
    uint8 track_scroll;
    uint8 choice_only, leaderboard_course;
    uint8 saved_opponents, saved_traffic, saved_police;
} MENU_OPTIONS_STATE;

extern MENU_OPTIONS_STATE menu_options_state;
uint32 menu_audio_selector(MENU_HEADER *menu);
uint32 menu_player_options(MENU_HEADER *menu);
uint32 menu_mode_options(MENU_HEADER *menu);
uint32 menu_race_options(MENU_HEADER *menu);
uint32 menu_music_options(MENU_HEADER *menu);

uint32 menu_input_default(MENU_HEADER *menu);
uint32 menu_input_submenu(MENU_HEADER *menu);

uint32 menu_input_resource(MENU_HEADER *menu);
uint32 menu_leaderboard_options(MENU_HEADER *menu);
uint32 menu_advance_after_movie(MENU_HEADER *menu);
uint32 menu_advance_after_delay(MENU_HEADER *menu);
uint32 menu_input_scrolling_panel(MENU_HEADER *menu);
uint32 menu_input_confirmation(MENU_HEADER *menu);
uint32 menu_input_dismiss(MENU_HEADER *menu);
uint32 menu_input_attract(MENU_HEADER *menu);

#endif
