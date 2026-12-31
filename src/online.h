#ifndef RRJ_ONLINE_H
#define RRJ_ONLINE_H
#include "xport.h"

#if USE_NET
    #include "net.h"
struct MENU_HEADER;
struct RESOURCE_ROOT;
struct MENU_ENTRY;
struct MENU_ENTRY *online_ui_picker_entry(struct MENU_ENTRY *entry);
struct RESOURCE_ROOT *online_ui_resource(uint32 selector);
sint32 online_ui_picker(void);
void online_ui_pick_input(struct MENU_HEADER *menu);
const char *online_ui_caption(void);
void online_ui_begin(void);
sint32 online_ui_input(void);
uint32 online_ui_mode_row(void);
void online_ui_frame(void);
void online_ui_close(void);
sint32 online_ui_draw(struct MENU_HEADER *menu);
void online_match(NET_SESSION *session, uint32 mode, uint32 course, uint32 family, uint32 first, uint32 second);
void online_apply_options(void);
sint32 online_open(void);
sint32 online_start(uint32 guest);
sint32 online_connect(uint32 ip);
void online_close(void);
sint32 online_active(void);
const char *online_status(void);
void online_race_end(void);
void online_ui_return(NET_SESSION *session, uint32 bike);
sint32 online_ui_resuming(void);
uint32 online_field(void);
uint32 online_pad(uint32 port);
sint32 online_step(void);
void online_race_begin(void);
#else
    #define online_active() 0
    #define online_open() 1
    #define online_close() ((void)0)
    #define online_race_end() ((void)0)
    #define online_race_begin() ((void)0)
    #define online_step() 1
    #define online_pad(port) PadRead(port)
#endif
#endif
