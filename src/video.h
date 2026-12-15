#ifndef VIDEO_H
#define VIDEO_H

#include "xport.h"
#include "menu_entries.h"
#include "resource_decoder.h"
#include "psx_press.h"
#include "runtime.h"

int fmv_install(void);
int menu_fmv_open(const MENU_MOVIE *descriptor);
int menu_fmv_active(void);
uint32 menu_fmv_next(sint32 x, sint32 y, uint32 mode);
void menu_fmv_present(void);
void menu_fmv_close(void);
int fmv_path(const MENU_MOVIE *descriptor, char *path, uint32 capacity);

typedef struct EA_FRAME_DECODER
{
    EA_VLC_TABLE vlc;
    uint32 coefficients[65536];
    uint8 encoded[65544];
    DECDCTENV environment;
} EA_FRAME_DECODER;

int ea_frame_init(EA_FRAME_DECODER *decoder);
int ea_frame_decode(EA_FRAME_DECODER *decoder, const uint8 *body, uint32 bytes, uint8 *rgb, uint32 capacity, uint32 *width, uint32 *height);

typedef struct MENU_VIDEO_STATE
{
    uint16 flags;
    uint8 transition_delay;
} MENU_VIDEO_STATE;

extern MENU_VIDEO_STATE menu_video_state;

uint32 menu_video_draw_entry(MENU_HEADER *menu, MENU_ENTRY *entry);

void menu_video_set_fullscreen(uint32 video);
uint32 menu_fullscreen_play(MENU_HEADER *menu);

uint32 menu_preview_start(MENU_MOVIE *desc);
uint32 menu_preview_tick(MENU_MOVIE *desc);

/* Shutdown decoder and close CD file are explicit host boundaries. */
uint32 menu_video_stop(void);
uint32 menu_video_apply_stop_request(void);

uint32 menu_fullscreen_tick(MENU_HEADER *menu);

#endif
