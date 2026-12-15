#ifndef RACE_HUD_H
#define RACE_HUD_H

#include "xport.h"
#include "psx.h"
#include "session.h"

struct RIDER_ACTOR;

enum
{
    RACE_HUD_TIME_LIMIT_Q8 = 5999 * 256
};

enum
{
    RACE_HUD_PLAYER_COUNT = 2,
    RACE_HUD_PACKET_COUNT = 110
};

enum
{
    RACE_HUD_RANK_SLASH_PACKET = 47,
    RACE_HUD_SMALL_SLASH_TEMPLATE = 52
};

enum
{
    RACE_HUD_PURSUIT_DISTANCE,
    RACE_HUD_PURSUIT_NITRO,
    RACE_HUD_PURSUIT_TIMER,
    RACE_HUD_PURSUIT_RADAR,
    RACE_HUD_PURSUIT_ANCHOR_COUNT
};

typedef union RACE_HUD_MAP_AREA
{
    uint16 words[6];

    struct
    {
        sint16 x, y, width, height, center_x, center_y;
    };
} RACE_HUD_MAP_AREA;

typedef union RACE_HUD_PACKET_BOUNDS
{
    uint16 words[4];

    struct
    {
        sint16 x, y;
        uint16 width, height;
    };

    struct
    {
        uint32 xy, wh;
    };
} RACE_HUD_PACKET_BOUNDS;

enum
{
    RACE_HUD_PACKET_KIND_COUNT = 3,
    RACE_HUD_TEMPLATE_COUNT = 62,
    RACE_HUD_PALETTE_COUNT = 22
};

typedef struct RACE_HUD_TEMPLATE
{
    uint16 pal_idx;
    uint8 width, height;
    uint8 uv[4][2];
    uint16 clut, tpage;
} RACE_HUD_TEMPLATE;

typedef struct RACE_HUD_PALETTE
{
    uint16 tpage, clut;
    uint8 u, v;
    uint16 csv_value;
} RACE_HUD_PALETTE;

typedef union RACE_HUD_PACKET
{
    uint32 tag;
    SPRT sprt;
    TILE tile;
    DR_MODE mode;
} RACE_HUD_PACKET;

_Static_assert(sizeof(RACE_HUD_PACKET) == 20, "Unexpected HUD wire packet size");

typedef struct RACE_HUD_PACKET_LAYOUT
{
    RACE_HUD_PACKET_BOUNDS bounds;
    sint8 kind, template_index;
    sint16 semitrans;
} RACE_HUD_PACKET_LAYOUT;

typedef struct RACE_HUD_PANEL
{
    uint32 mode, progress;

    union
    {
        uint32 config[5];

        struct
        {
            uint32 delay_ticks, retract_step, extend_step, travel, delta_y;
        };
    };

    uint32 first_packet, last_packet;
} RACE_HUD_PANEL;

typedef struct RACE_HUD_BLINK
{
    uint32 tick, on_ticks, off_ticks, toggle_count;
    uint32 visible, anchor_tick, delay_ticks, duration_ticks;
} RACE_HUD_BLINK;

typedef struct RACE_HUD_DISPLAY
{
    uint32 rank, boost_count, speed, distance, target_distance;
    uint32 item, strength, durability, linked_item, linked_strength;
    uint32 opponent_strength, opponent_durability, opponent_item;
    uint32 opponent_linked_item, opponent_linked_strength, input_status;
    struct RIDER_ACTOR *selected_rider;
    uint32 time_q8, reserved[3], transition_variant;
} RACE_HUD_DISPLAY;

typedef struct RACE_HUD_STATE
{
    uint32 map_scale;
    uint32 split_idx, enabled, frame_no, assets_loaded;
    uint32 display_mode, packets_enabled;
    uint32 palette_count;
    RACE_HUD_TEMPLATE templates[RACE_HUD_TEMPLATE_COUNT];
    RACE_HUD_PALETTE pals[RACE_HUD_PALETTE_COUNT];
    RACE_HUD_DISPLAY display[RACE_HUD_PLAYER_COUNT];
    RACE_HUD_BLINK blink[RACE_HUD_PLAYER_COUNT][7];
    RACE_HUD_PANEL panels[RACE_HUD_PLAYER_COUNT][2];
    RACE_HUD_PACKET_LAYOUT packet_layout[RACE_HUD_PLAYER_COUNT * RACE_HUD_PACKET_COUNT];
    RACE_HUD_MAP_AREA map_area[RACE_HUD_PLAYER_COUNT];
    uint32 message_widths[15];
    uint32 player_suppressed[RACE_HUD_PLAYER_COUNT];
    uint16 palette_origin[2];
    uint16 pursuit_anchor[RACE_HUD_PLAYER_COUNT][RACE_HUD_PURSUIT_ANCHOR_COUNT][2];
    uint32 player_latch[RACE_HUD_PLAYER_COUNT];
    uint32 refresh_requested[RACE_HUD_PLAYER_COUNT];
    /* Registered GPU wire storage and native player slices */
    RACE_HUD_PACKET *packet_storage, *packets[RACE_HUD_PLAYER_COUNT];
    uint32 packet_players;
    struct RIDER_ACTOR *opponent[RACE_HUD_PLAYER_COUNT];
    /* Stable native rows remain live across layout reloads */
    const RACE_HUD_TEMPLATE *template_refs[RACE_HUD_PLAYER_COUNT * RACE_HUD_PACKET_COUNT];
} RACE_HUD_STATE;

extern RACE_HUD_STATE race_hud;

void race_hud_close(void);

uint32 race_hud_init_packets(void);
uint32 race_hud_load_assets(void);

uint32 race_hud_draw(void);

uint32 race_hud_reset_display(void);

#endif
