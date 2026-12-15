#ifndef RACE_UI_H
#define RACE_UI_H

#include "xport.h"

typedef struct PAUSE_MENU_SELECTION
{
    uint16 count, index;
} PAUSE_MENU_SELECTION;

typedef struct PAUSE_MENU_STATE
{
    uint8 initialized, page;
    PAUSE_MENU_SELECTION main, quit, restart;
    PAUSE_MENU_SELECTION *active;
} PAUSE_MENU_STATE;

extern PAUSE_MENU_STATE pause_menu_state;
void pause_menu_reset(void);
uint32 pause_menu_begin(void);

uint32 pause_menu_update(void);

typedef struct RESULT_SCREEN_STATE
{
    uint8 quit_requested, record_status, first_frame, message_ready;
    uint32 continue_requested, primary_color, secondary_color, message_idx;
} RESULT_SCREEN_STATE;

extern RESULT_SCREEN_STATE result_screen_state;
void result_screen_reset(void);

uint32 result_screen_update(void);

struct RIDER_ACTOR;

uint32 result_screen_begin(void);

#endif
