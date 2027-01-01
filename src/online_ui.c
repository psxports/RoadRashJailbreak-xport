#include "online.h"
#if USE_NET
    #include <stdlib.h>
    #include <time.h>
    #include <stdarg.h>
    #include <stdio.h>
    #include <string.h>
    #include "menu.h"
    #include "menu_input.h"
    #include "menu_render.h"
    #include "session.h"
    #include "audio.h"
    #include "font.h"
    #include "render.h"
    #include "psx.h"
    #include "input.h"

enum
{
    HOME = 1,
    FORM,
    MODE,
    TRACK,
    BIKE,
    LIST,
    WAIT,
    LOBBY,
    LEAVING
};

enum
{
    TRACKS = 93,
    MODES = 5,
    BIKES = 21,
    GOLD = 0x40acff,
    WHITE = 0xb9a096
};

static const uint8 modes[] = {16, 17, 8, 24, 4};
static const NET_SESSION_CONFIG config = {"rrj", "RJRM", "RJPK", "RJLN", 4, MODES *TRACKS, BIKES, 0x52524a02, 37854, xport_frame, 0, 1, NET_SESSION_SPARSE};
static const char keys[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 ";

static struct
{
    NET_SESSION *session, *alternate;
    const NET_SESSION_ROOM *rooms[2 * NET_SESSION_ROOMS];
    NET_SESSION *sources[2 * NET_SESSION_ROOMS];
    uint32 count;
    sint32 draining, waiting, ending;
    uint32 remembered, epoch, previous_match, history;
    uint32 page, row, mode, track, bike, key, action;
    sint32 host, ready, editing_bike;
    char name[33], password[33], chat[33], draft[33], id[37], error[64];
    char *field;
    const char *caption;
} ui;

static void trace_room(void)
{
    if (!getenv("RRJ_LAN_LOG"))
        return;
    char path[48];
    const char *id = getenv("RRJ_NET_PROFILE");
    snprintf(path, sizeof(path), "rrj-room-%u.log", id ? (uint32)strtoul(id, NULL, 10) : 0);
    FILE *file = xport_fopen(path, "a");
    if (file)
    {
        const NET_SESSION_VIEW *v = ui.session ? net_session_view(ui.session) : NULL;
        fprintf(file, "%u page %u epoch %u owner %d founder %d waiting %d ready %d\n", (uint32)xport_frame(), ui.page, ui.epoch, v && v->admitted && v->token == v->room.directory.host, v && v->admitted && v->token == v->room.directory.founder, ui.waiting, ui.ready);
        fclose(file);
    }
}

static const char *label(uint32 id)
{
    return font_system.strings && id < font_system.strings->count ? (const char *)font_system.strings->strings[id] : "";
}

static uint32 course(uint32 track)
{
    if (track < 36)
        return track < 18 ? track + 1 : track + 20;
    return track < 66 ? track - 35 : track - 28;
}

static uint32 track_label(uint32 track)
{
    return track < 36 ? 789 + 6 * track : 405 + 6 * (course(track) - 1);
}

static const char *track_name(uint32 track)
{
    return label(track_label(track));
}

static const char *bike_name(uint32 bike)
{
    return label(menu_rider_label(bike));
}

static const NET_SESSION_PLAYER *rider(const NET_SESSION_VIEW *view, sint32 host)
{
    for (uint32 i = 0; i < view->player_count; ++i)
        if ((view->players[i].token == view->room.directory.host) == host)
            return view->players + i;
    return NULL;
}

static sint32 allowed(uint32 bike, sint32 host, uint32 first)
{
    sint32 sidecar = (bike >= 6 && bike <= 8) || (bike >= 15 && bike <= 17);
    if (ui.mode == 2 || ui.mode == 3)
        return sidecar;
    if (sidecar)
        return 0;
    if (ui.mode == 1)
        return host || ((bike >= 18) != (first >= 18));
    return bike < 18;
}

static uint32 next_bike(uint32 bike, sint32 dir)
{
    const NET_SESSION_PLAYER *first = ui.session ? rider(net_session_view(ui.session), 1) : NULL;
    do
        bike = (bike + BIKES + dir) % BIKES;
    while (!allowed(bike, ui.host, first ? first->choice : 0));
    return bike;
}

static void page(uint32 id, uint32 row)
{
    if (id == TRACK || id == BIKE)
        menu_selection_state.next_id = 30;
    else if (menu_selection_state.cur_id == 30)
        menu_selection_state.next_id = 29;
    ui.page = id;
    ui.row = row;
    trace_room();
    ui.error[0] = 0;
}

static void fail(const char *error)
{
    snprintf(ui.error, sizeof(ui.error), "%s", error);
    frontend_audio_play_effect(4);
}

void online_ui_close(void)
{
    if (ui.field)
    {
        xport_text_receiver(NULL);
        xport_text_capture(0);
    }
    if (menu_selection_state.cur_id == 30 && online_ui_picker())
        menu_selection_state.next_id = 29;
    if (ui.session)
        net_session_close(ui.session);
    if (ui.alternate)
        net_session_close(ui.alternate);
    memset(&ui, 0, sizeof(ui));
}

void online_ui_begin(void)
{
    online_ui_close();
    strcpy(ui.name, "Road Rash");
    page(HOME, 0);
}

static FILE *profile(const char *mode)
{
    char path[48];
    const char *id = getenv("RRJ_NET_PROFILE");
    snprintf(path, sizeof(path), "rrj-room-%u.dat", id ? (uint32)strtoul(id, NULL, 10) : 0);
    return xport_fopen(path, mode);
}

typedef struct MEMBERSHIP
{
    char id[37];
    uint32 token, bike;
} MEMBERSHIP;

static uint32 resume(const char *id)
{
    MEMBERSHIP record;
    FILE *file = profile("rb");
    if (!file)
        return 0;
    sint32 found = xport_fread(&record, sizeof(record), 1, file) == 1 && !memcmp(record.id, id, sizeof(record.id)) && record.bike < BIKES;
    fclose(file);
    if (!found)
        return 0;
    ui.bike = record.bike;
    return record.token;
}

static void remember(const NET_SESSION_VIEW *view)
{
    if (!view->admitted || ui.remembered == view->token)
        return;
    MEMBERSHIP record = {0};
    memcpy(record.id, view->room.directory.id, sizeof(record.id));
    record.token = view->token;
    record.bike = ui.bike;
    ui.remembered = view->token;
    FILE *file = profile("wb");
    if (file)
    {
        fwrite(&record, sizeof(record), 1, file);
        fclose(file);
    }
}

sint32 online_ui_resuming(void)
{
    return ui.session && ui.page == LOBBY;
}

void online_ui_return(NET_SESSION *session, uint32 bike)
{
    const NET_SESSION_VIEW *v = net_session_view(session);
    ui.session = session;
    ui.host = v->token == v->room.directory.host;
    ui.mode = v->room.settings.stage / TRACKS;
    ui.track = v->room.settings.stage % TRACKS;
    ui.bike = bike;
    ui.previous_match = v->match;
    ui.ending = ui.waiting = 1;
    page(LOBBY, 0);
}

static void swap_sessions(void)
{
    NET_SESSION *previous = ui.session;
    ui.session = ui.alternate;
    ui.alternate = previous;
}

static void retire_alternate(void)
{
    if (!ui.alternate || ui.draining)
        return;
    if (net_session_leave(ui.alternate) == NET_OK)
        ui.draining = 1;
    else
    {
        net_session_close(ui.alternate);
        ui.alternate = NULL;
    }
}

static void open_session(void)
{
    const char *endpoint = getenv("RRJ_NET_DIRECTORY");
    #if defined(AP_WIN)
    ui.session = net_session_open(&config, "lan");
    #endif
    ui.alternate = net_session_open(&config, endpoint && *endpoint ? endpoint : "https://xport-net.xproger.workers.dev");
    net_session_waiting_room(ui.session);
    net_session_waiting_room(ui.alternate);
    if (!ui.session)
        swap_sessions();
    if (!ui.session)
        fail("Network unavailable");
}

static void collect_rooms(void)
{
    NET_SESSION *sources[] = {ui.session, ui.alternate};
    ui.count = 0;
    for (uint32 source = 0; source < 2; ++source)
    {
        if (!sources[source])
            continue;
        const NET_SESSION_VIEW *view = net_session_view(sources[source]);
        for (uint32 i = 0; i < view->room_count; ++i)
        {
            const NET_SESSION_ROOM *room = view->rooms + i;
            uint32 j;
            for (j = 0; j < ui.count; ++j)
            {
                const NET_SESSION_ROOM *other = ui.rooms[j];
                if (ui.sources[j] != sources[source] && room->compatible && other->compatible && room->settings.stage == other->settings.stage && room->settings.minutes == other->settings.minutes && room->settings.score_limit == other->settings.score_limit && !strcmp(room->directory.name, other->directory.name))
                    break;
            }
            if (j == ui.count)
            {
                ui.rooms[j] = room;
                ui.sources[j] = sources[source];
                ++ui.count;
            }
        }
    }
}

static void select_bike(void)
{
    if (ui.host)
        ui.ready = !ui.editing_bike && allowed(ui.bike, 1, 0);
    trace_room();
    if (ui.host && ui.alternate && !ui.draining)
        net_session_select(ui.alternate, ui.bike, "Host", ui.ready);
    if (net_session_select(ui.session, ui.bike, ui.host ? "Host" : "Guest", ui.ready) != NET_OK)
        fail("Selection unavailable");
}

static void join(void)
{
    if (net_session_join(ui.session, ui.id, ui.password, resume(ui.id)) == NET_OK)
        page(WAIT, 0);
    else
        fail("Cannot join this room");
    memset(ui.password, 0, sizeof(ui.password));
}

static void create(void)
{
    NET_SESSION_SETTINGS settings;
    net_session_defaults(&settings);
    settings.stage = ui.mode * TRACKS + ui.track;
    settings.maximum = 2;
    settings.join_in_progress = settings.fill_bots = 0;
    open_session();
    if (!ui.session)
        return;
    /* Pair both advertisements using the two unused 16-bit rule fields */
    uint32 listing = (uint32)time(NULL) ^ (uint32)xport_frame() * 2654435761u ^ (uint32)(uintptr)ui.session;
    settings.score_limit = listing & 65535;
    settings.minutes = listing >> 16;
    select_bike();
    sint32 first = net_session_create(ui.session, ui.name, ui.password, &settings);
    sint32 second = ui.alternate ? net_session_create(ui.alternate, ui.name, ui.password, &settings) : NET_ERROR_STATE;
    if (first != NET_OK)
        swap_sessions();
    if (first == NET_OK || second == NET_OK)
        page(WAIT, 0);
    else
    {
        online_ui_begin();
        fail("Check name and password");
    }
}

static void receive_text(const XPORT_TEXT_FRAME *frame);

static void edit(char *field)
{
    ui.field = field;
    ui.draft[0] = 0;
    ui.key = ui.action = 0;
    xport_text_capture(1);
    xport_text_receiver(receive_text);
}

static void append(char c)
{
    size_t n = strlen(ui.draft);
    if (n < 32 && c && strchr(keys, c))
    {
        ui.draft[n] = c;
        ui.draft[n + 1] = 0;
    }
}

void online_ui_frame(void)
{
    if (!ui.session)
        return;
    net_session_poll(ui.session);
    if (ui.alternate)
    {
        net_session_poll(ui.alternate);
        const NET_SESSION_VIEW *a = net_session_view(ui.session), *b = net_session_view(ui.alternate);
        if (ui.draining)
        {
            if (!b->busy && !b->admitted)
            {
                net_session_close(ui.alternate);
                ui.alternate = NULL;
                ui.draining = 0;
            }
        }
        else if (ui.host)
        {
            if (b->admitted && (!a->admitted || (a->room.directory.players < 2 && b->room.directory.players == 2)))
                swap_sessions();
            if (net_session_view(ui.session)->room.directory.players == 2)
                retire_alternate();
        }
    }
    if (ui.page == LIST)
        collect_rooms();
    if (ui.page == LOBBY)
    {
        const NET_SESSION_VIEW *v = net_session_view(ui.session);
        remember(v);
        if (v->admitted && ui.epoch != v->room.directory.epoch)
        {
            ui.epoch = v->room.directory.epoch;
            trace_room();
        }
    }
}

static void receive_text(const XPORT_TEXT_FRAME *frame)
{
    if (!ui.field || ui.action)
        return;
    for (uint32 i = 0; i <= XPORT_TEXT_LIMIT; ++i)
    {
        size_t n = strlen(ui.draft);
        ui.draft[n > frame->erase[i] ? n - frame->erase[i] : 0] = 0;
        if (!frame->text[i])
            break;
        append(frame->text[i]);
    }
    ui.action = frame->action;
}

static void edit_input(sint32 dx, sint32 dy, sint32 accept, sint32 back, sint32 erase, sint32 start)
{
    uint32 column = ui.key % 9, row = ui.key / 9;
    if (dx)
        column = (column + 9 + dx * (row == 7 ? 3 : 1)) % 9;
    row = (row + 8 + dy) % 8;
    ui.key = row * 9 + column;
    if (dx || dy || accept || back || start || erase)
        frontend_audio_play_effect(back ? 3 : accept || start ? 2 : 0);
    if (accept && row == 7)
    {
        if (column < 3)
            append(' ');
        else if (column < 6)
            erase = 1;
        else
            start = 1;
        accept = 0;
    }
    if (back || ui.action == XPORT_TEXT_CANCEL)
    {
        ui.field = NULL;
        xport_text_receiver(NULL);
        xport_text_capture(0);
        return;
    }
    if (start || ui.action == XPORT_TEXT_ACCEPT)
    {
        char *field = ui.field;
        ui.field = NULL;
        xport_text_receiver(NULL);
        xport_text_capture(0);
        strcpy(field, ui.draft);
        if (field == ui.chat)
            ui.history = 0;
        memset(ui.draft, 0, sizeof(ui.draft));
        if (field == ui.chat && ui.chat[0] && net_session_chat(ui.session, ui.chat) != NET_OK)
            fail("Message not sent");
        if (field == ui.password && ui.page == LIST)
            join();
        return;
    }
    if (erase && ui.draft[0])
        ui.draft[strlen(ui.draft) - 1] = 0;
    if (accept)
        append(keys[ui.key]);
}

static sint32 sync_room(const NET_SESSION_VIEW *view)
{
    if (ui.page == LEAVING)
    {
        if (!view->busy && !view->admitted && !ui.draining)
            online_ui_begin();
        return 1;
    }
    if (ui.page == WAIT)
    {
        if (!view->admitted)
        {
            if (!view->busy && view->error[0])
            {
                if (ui.host)
                {
                    if (ui.alternate && net_session_view(ui.alternate)->busy)
                        return 0;
                    online_ui_begin();
                    fail("Cannot create server");
                    return 1;
                }
                else
                {
                    page(LIST, 0);
                    collect_rooms();
                    fail(view->error);
                }
            }
            return 0;
        }
        uint32 stage = view->room.settings.stage;
        if (!view->room.compatible || stage >= MODES * TRACKS || view->room.directory.maximum != 2)
        {
            online_ui_begin();
            fail("Incompatible room");
            return 1;
        }
        ui.mode = stage / TRACKS;
        ui.track = stage % TRACKS;
        ui.host = view->token == view->room.directory.host;
        if (!ui.host)
        {
            retire_alternate();
            if (resume(view->room.directory.id) != view->token)
                ui.bike = next_bike(8, 1);
        }
        ui.ready = 0;
        ui.waiting = view->room.directory.playing;
        if (!ui.waiting)
            select_bike();
        page(LOBBY, 0);
        return 1;
    }
    if (ui.page != LOBBY && !(ui.page == BIKE && ui.editing_bike))
        return 0;
    if (!view->admitted)
    {
        online_ui_begin();
        fail("Disconnected");
        return 1;
    }
    const NET_SESSION_PLAYER *first = rider(view, 1), *second = rider(view, 0);
    sint32 previous_host = ui.host;
    ui.host = view->token == view->room.directory.host;
    if (ui.waiting)
    {
        if (view->room.directory.playing)
        {
            if (ui.ending && ui.host && !view->busy)
                net_session_end_commands(ui.session, view->match);
            return 0;
        }
        ui.previous_match = view->match;
        ui.waiting = ui.ending = ui.ready = 0;
        select_bike();
        return 1;
    }
    if (ui.host != previous_host && !view->room.directory.playing)
    {
        ui.ready = 0;
        if (!ui.editing_bike)
            select_bike();
    }
    if (!ui.host && first && !allowed(ui.bike, 0, first->choice))
    {
        ui.bike = next_bike(ui.bike, 1);
        ui.ready = 0;
        select_bike();
    }
    /* The directory start can arrive before the roster for the new match */
    if (!view->room.directory.playing)
        ui.previous_match = view->match;
    if (view->room.directory.playing && view->match && view->match != ui.previous_match && view->seed && first && second && first->ready && second->ready && allowed(first->choice, 1, 0) && allowed(second->choice, 0, first->choice))
    {
        online_match(ui.session, modes[ui.mode], course(ui.track), ui.track < 36 ? 2 : 1, first->choice, ui.mode == 2 ? first->choice : second->choice);
        ui.session = NULL;
        online_ui_close();
        cur_session->mode = 1;
        return 1;
    }
    return 0;
}

sint32 online_ui_picker(void)
{
    return ui.page == TRACK || ui.page == BIKE;
}

/* Reuse the stock track previews, bike animations and stats */
RESOURCE_ROOT *online_ui_resource(uint32 selector)
{
    static RESOURCE_ROOT roots[2];
    static RESOURCE_OPTION tracks[TRACKS], bikes[BIKES];
    if (selector == 34)
    {
        if (!roots[0].options)
        {
            for (uint32 i = 0; i < TRACKS; ++i)
            {
                uint32 group = i < 18 ? 15 : i < 36 ? 18 : i < 66 ? 3 : i < 84 ? 14 : 8;
                uint32 offset = i < 18 ? i : i < 36 ? i - 18 : i < 66 ? i - 36 : i < 84 ? i - 66 : i - 84;
                tracks[i] = resource_directory[group]->options[offset];
                tracks[i].value = course(i);
                tracks[i].mask = 63;
                tracks[i].kind = 4;
            }
        }
        roots[0] = (RESOURCE_ROOT){TRACKS, 4, 15, ui.track, tracks};
        return roots;
    }
    uint32 count = 0, selected = 0;
    const NET_SESSION_PLAYER *first = ui.session ? rider(net_session_view(ui.session), 1) : NULL;
    for (uint32 i = 0; i < BIKES; ++i)
    {
        if (!allowed(i, ui.host, first ? first->choice : 0))
            continue;
        if (i == ui.bike)
            selected = count;
        uint32 group = i % 9 >= 6 ? 24 : 19;
        uint32 offset = group == 24 ? (i < 9 ? i - 6 : i - 12) : i - 3 * (i / 9);
        bikes[count] = resource_directory[group]->options[offset];
        bikes[count++].mask = 63;
    }
    roots[1] = (RESOURCE_ROOT){count, 3, 16, selected, bikes};
    return roots + 1;
}

void online_ui_pick_input(MENU_HEADER *menu)
{
    online_ui_input();
    if (!online_ui_picker())
        return;
    uint32 pack = ui.track < 36 ? 15 : 16;
    if (menu_asset_loader.shared_subtype[0] != menu_assets[pack].subtype && menu_asset_load(pack, 1))
        menu->flags |= 4;
    menu->selected = ui.page == TRACK ? 5 : 6;
    menu_selection_state.current_entry = menu->entries + menu->selected;
    game_options.mode = modes[ui.mode];
    game_options.local_players = ui.track < 36 ? 2 : 1;
    game_options.course_id = course(ui.track);
    player_profiles[0].rider = ui.bike;
    menu_navigation_state.entry_mask = 63;
    resource_select_entry(menu_selection_state.current_entry);
}

MENU_ENTRY *online_ui_picker_entry(MENU_ENTRY *entry)
{
    static const uint32 titles[] = {30, 32, 36, 34, 38};
    if (entry == menu_headers[30]->entries + 1)
        return menu_headers[titles[ui.mode]]->entries + 1;
    if (entry == menu_headers[30]->entries + 2 && !ui.host)
        return menu_headers[31]->entries + 2;
    return entry;
}

uint32 online_ui_mode_row(void)
{
    return ui.page == MODE ? ui.row : 0;
}

sint32 online_ui_input(void)
{
    const PAD_BUTTON *b = pad_latched[0].buttons;
    sint32 dx = !!b[1].event - !!b[0].event, dy = !!b[3].event - !!b[2].event;
    sint32 accept = (sint8)b[7].event > 0, back = (sint8)b[5].event > 0 || (sint8)b[6].event > 0;
    sint32 start = (sint8)b[12].event > 0, square = (sint8)b[4].event > 0;
    const NET_SESSION_VIEW *view = ui.session ? net_session_view(ui.session) : NULL;
    if (view && sync_room(view))
        return 1;
    if (ui.field)
    {
        edit_input(dx, dy, accept, back, square, start);
        return 1;
    }
    if (back)
    {
        frontend_audio_play_effect(3);
        switch (ui.page)
        {
            case HOME:
                online_ui_close();
                return 0;
            case MODE:
                page(FORM, 2);
                break;
            case TRACK:
                page(MODE, ui.mode);
                break;
            case BIKE:
                if (ui.editing_bike)
                {
                    ui.bike = rider(view, ui.host) ? rider(view, ui.host)->choice : ui.bike;
                    ui.editing_bike = 0;
                    select_bike();
                    page(LOBBY, 1);
                }
                else
                    page(TRACK, 0);
                break;
            case WAIT:
            case LOBBY:
                retire_alternate();
                if (net_session_leave(ui.session) == NET_OK)
                    page(LEAVING, 0);
                else
                    online_ui_begin();
                break;
            default:
                online_ui_begin();
                break;
        }
        return 1;
    }
    uint32 rows = ui.page == MODE ? MODES : ui.page == LIST ? ui.count + 1 : 3;
    if (ui.page == HOME)
        rows = 2;
    if (ui.page == LOBBY && ui.waiting)
        rows = 1;
    if (ui.row >= rows)
        ui.row = 0;
    if (dy || dx || accept || square || start)
    {
        ui.error[0] = 0;
        frontend_audio_play_effect(accept ? 2 : 0);
    }
    if (dy && online_ui_picker() && !ui.editing_bike)
    {
        page(ui.page == TRACK ? BIKE : TRACK, 0);
        return 1;
    }
    if (ui.page == TRACK)
    {
        menu_navigation_state.actions = dx < 0 ? 64 : dx > 0 ? 128 : 0;
        sint32 jump = !!b[11].event - !!b[10].event;
        ui.track = (ui.track + TRACKS + dx + jump * 10) % TRACKS;
        if (accept)
            page(BIKE, 0);
        return 1;
    }
    if (ui.page == BIKE)
    {
        menu_navigation_state.actions = dx < 0 ? 64 : dx > 0 ? 128 : 0;
        if (dx || dy)
            ui.bike = next_bike(ui.bike, dx ? dx : dy);
        if (accept)
        {
            if (ui.editing_bike)
            {
                ui.editing_bike = 0;
                ui.remembered = 0;
                select_bike();
                page(LOBBY, 0);
            }
            else
                create();
        }
        return 1;
    }
    ui.row = (ui.row + rows + dy) % rows;
    if (ui.page == LOBBY && dx)
    {
        if (dx < 0 && ui.history + 1 < view->chat_count)
            ++ui.history;
        if (dx > 0 && ui.history)
            --ui.history;
    }
    if (ui.page == LOBBY && (square || (ui.waiting && accept)))
    {
        edit(ui.chat);
        return 1;
    }
    if (!accept && !(start && ui.page == LOBBY && ui.host))
        return 1;
    switch (ui.page)
    {
        case HOME:
            ui.host = ui.row == 0;
            if (ui.host)
                page(FORM, 0);
            else
            {
                open_session();
                if (ui.session)
                    page(LIST, 0);
            }
            break;
        case FORM:
            if (ui.row < 2)
                edit(ui.row ? ui.password : ui.name);
            else if (!ui.name[strspn(ui.name, " ")])
                fail("Enter a server name");
            else
                page(MODE, ui.mode);
            break;
        case MODE:
            ui.mode = ui.row;
            ui.track = ui.mode == 1 ? 18 : ui.mode == 2 ? 36 : ui.mode == 4 ? 84 : 0;
            ui.bike = next_bike(BIKES - 1, 1);
            page(TRACK, 0);
            break;
        case LIST:
            if (ui.row == ui.count)
            {
                net_session_refresh(ui.session);
                if (ui.alternate)
                    net_session_refresh(ui.alternate);
                ui.row = 0;
            }
            else
            {
                const NET_SESSION_ROOM *room = ui.rooms[ui.row];
                const NET_ROOM_INFO *info = &room->directory;
                if (!room->compatible || info->maximum != 2)
                    fail("Incompatible room");
                else if (info->players >= 2 || (info->playing && !resume(info->id)))
                    fail(info->playing ? "Race in progress" : "Server full");
                else
                {
                    if (ui.session != ui.sources[ui.row])
                        swap_sessions();
                    strcpy(ui.id, info->id);
                    if (info->protected_room)
                        edit(ui.password);
                    else
                        join();
                }
            }
            break;
        case LOBBY:
            if ((view->busy && view->starting) || view->room.directory.playing)
                break;
            if (ui.host && (start || ui.row == 0))
            {
                const NET_SESSION_PLAYER *a = rider(view, 1), *guest = rider(view, 0);
                if (!a || !guest || !ui.ready || a->choice != ui.bike || !allowed(a->choice, 1, 0) || !allowed(guest->choice, 0, a->choice) || !net_session_can_start(ui.session) || net_session_start(ui.session) != NET_OK)
                    fail("Waiting for guest");
            }
            else if (ui.row == 2)
                edit(ui.chat);
            else if (ui.row == 1 && !ui.host && ui.mode == 2)
                fail("Host selects the sidecar");
            else
            {
                ui.editing_bike = ui.row == 1;
                ui.ready = !ui.editing_bike && !ui.ready;
                select_bike();
                if (ui.editing_bike)
                    page(BIKE, 0);
            }
            break;
    }
    return 1;
}

static void line(uint32 x, uint32 y, uint32 color, const char *format, ...)
{
    char text[128];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    uint32 font = menu_font_ids[0];
    size_t n = strlen(text);
    uint32 right = ui.page == LOBBY && !ui.field && x == 32 && y >= 110 ? 222 : 492;
    while (n && font_measure_text(font, (const uint8 *)text) > right - x)
        text[--n] = 0;
    font_draw_text(font, (const uint8 *)text, x, y, menu_draw_state.primary_ot + menu_draw_state.layer + 2, color);
}

const char *online_ui_caption(void)
{
    return ui.caption;
}

/* Reuse the five mode buttons and their selected and inactive palettes */
static void button(MENU_HEADER *menu, uint32 row, const char *caption)
{
    MENU_HEADER panel = *menu;
    MENU_ENTRY *entry = menu->entries + 2 + row % 5;
    char text[64];
    snprintf(text, sizeof(text), "%s", caption);
    size_t n = strlen(text);
    while (n && font_measure_text(menu_font_ids[0], (const uint8 *)text) > 156)
        text[--n] = 0;
    panel.selected = 2 + ui.row % 5;
    ui.caption = text;
    menu_draw_choice_label(&panel, entry);
    ui.caption = NULL;
}

static void controls(MENU_HEADER *menu)
{
    if (ui.page == LEAVING)
        return;
    if (ui.page != WAIT)
        menu_draw_sprite_label(menu, menu->entries + 11);
    ui.caption = ui.field || ui.page == WAIT ? ": Cancel" : ui.page == LOBBY ? ": Leave" : ": Back";
    menu_draw_sprite_label(menu, menu->entries + 10);
    if (ui.field || ui.page == LOBBY)
    {
        MENU_ENTRY shortcut = menu->entries[10];
        MENU_RECT_LABEL rect = *shortcut.rect_label;
        rect.rectangle[0] = 396;
        shortcut.rect_label = &rect;
        shortcut.sprite = menu_sprites + 121;
        ui.caption = ui.field ? ": Delete" : ": Chat";
        menu_draw_sprite_label(menu, &shortcut);
    }
    ui.caption = NULL;
}

static void keyboard_label(const uint8 *text, uint16 x, uint16 y, uint16 width, uint32 color)
{
    uint16 rect[4] = {x, y + 4, width, 18};
    uint32 *link = menu_draw_state.primary_ot + menu_draw_state.layer + 1;
    uint32 bytes = font_draw_aligned(menu_font_ids[0], text, rect, link, color, width ? 2 : 0);
    /* Scale around the label anchor to keep the heading and keys aligned */
    for (uint32 offset = sizeof(POLY_FT4); offset <= bytes; offset += sizeof(POLY_FT4))
    {
        POLY_FT4 *quad = (POLY_FT4 *)(cur_render_context->packet_cursor - offset);
        for (uint32 j = 0; j < 4; ++j)
        {
            quad->p[j].xy.x += (quad->p[j].xy.x - x - width / 2) / 2;
            quad->p[j].xy.y += (quad->p[j].xy.y - y - rect[3] / 2) / 2;
        }
    }
}

static void keyboard(MENU_HEADER *menu)
{
    enum
    {
        LEFT = 40,
        TOP = 57,
        WIDTH = 48,
        HEIGHT = 18
    };

    if (ui.field == ui.chat)
        keyboard_label((const uint8 *)"Chat", 260, 19, 0, GOLD);
    else
        line(260, 20, GOLD, "%s", ui.field == ui.name ? "Server Name" : "Password");
    const char *draft = ui.field == ui.password ? &"********************************"[32 - strlen(ui.draft)] : ui.draft;
    while (*draft && font_measure_text(menu_font_ids[0], (const uint8 *)draft) > WIDTH * 9 - 18)
        ++draft;
    line(LEFT, 40, WHITE, "%s_", draft);
    const char *actions[] = {"Space", "Delete", ui.field == ui.chat ? "Send" : "OK"};
    for (uint32 i = 0; i < 66; ++i)
    {
        uint16 x = i < 63 ? LEFT + i % 9 * WIDTH : 11 + (i - 63) * 164;
        uint16 y = TOP + i / 9 * HEIGHT + (i < 63 ? 0 : 4);
        uint16 width = i < 63 ? WIDTH : 162;
        uint8 key[2] = {i < 62 ? keys[i] : '_', 0};
        sint32 selected = i < 63 ? ui.key == i : ui.key >= 63 && (ui.key - 63) / 3 == i - 63;
        uint32 color = selected ? GOLD : WHITE;
        if (i >= 63)
        {
            MENU_SPRITE action = *menu->entries[2].highlight;
            action.image_id = selected ? 0x484E5442 : 0x4E4E5442;
            action.x = x;
            action.y = y;
            color = selected ? menu->entries[2].choice_label->selected_color : menu->entries[2].choice_label->normal_color;
            menu_draw_sprite(menu, &action, menu_draw_state.primary_ot + menu_draw_state.layer + 4);
        }
        else if (selected)
        {
            MENU_FRAME cursor = menu_frames[0];
            cursor.outer = cursor.inner = (MENU_RECTANGLE){0, 0, 0x804020, x, y, x + width, y + HEIGHT};
            menu_draw_frame(menu, &cursor, menu_draw_state.primary_ot + menu_draw_state.layer + 4);
        }
        keyboard_label(i < 63 ? key : (const uint8 *)actions[i - 63], x, y, width, color);
    }
}

static void mode_art(MENU_HEADER *menu, uint32 mode)
{
    static const uint32 images[MODES] = {0x474C4848, 0x474C4F35, 0x474C4353, 0x474C4353, 0x474C5454};
    const MENU_RESOURCE_SPRITE *panel = menu->entries[8].resource_sprite;
    MENU_SPRITE sprite = {images[mode], 0x808080, panel->x, panel->y};
    menu_draw_sprite(menu, &sprite, menu_draw_state.primary_ot + menu_draw_state.layer + 6);
}

static void chat_history(const NET_SESSION_VIEW *view)
{
    uint32 bottom = 205;
    for (uint32 offset = ui.history; offset < view->chat_count; ++offset)
    {
        const NET_SESSION_CHAT *msg = view->chat + view->chat_count - 1 - offset;
        char rows[5][NET_SESSION_TEXT_LIMIT + 1];
        const char *text = msg->text;
        uint32 count = 0;
        while (*text && count < 5)
        {
            char *row = rows[count++];
            strcpy(row, text);
            size_t n = strlen(row);
            while (n > 1 && font_measure_text(menu_font_ids[0], (const uint8 *)row) > 242)
                row[--n] = 0;
            char *space = strrchr(row, ' ');
            if (text[n] && text[n] != ' ' && space && space != row && space - row > (sint32)n / 2)
            {
                *space = 0;
                n = space - row;
            }
            text += n;
            while (*text == ' ')
                ++text;
        }
        uint32 height = (1 + count) * 14;
        if (bottom < 114 + height)
            break;
        bottom -= height;
        line(238, bottom, GOLD, "%.12s", msg->name);
        for (uint32 i = 0; i < count; ++i)
            line(238, bottom + (i + 1) * 14, WHITE, "%s", rows[i]);
        bottom -= 2;
    }
}

sint32 online_ui_draw(MENU_HEADER *menu)
{
    if (!ui.page || ui.page == MODE || online_ui_picker())
        return 0;
    /* Use the stock full background without the preview window */
    if (ui.field)
        menu_draw_sprite(menu, menu_sprites + 10, menu_draw_state.primary_ot + menu_draw_state.layer + 7);
    else
        menu_draw_sprite_entry(menu, menu->entries);
    menu_draw_sprite_entry(menu, menu->entries + 1);
    if (menu_font_ids[0] == UINT32_MAX || !font_slots[menu_font_ids[0]].loaded)
        return 1;
    font_slots[menu_font_ids[0]].palette_index = 0;
    const NET_SESSION_VIEW *v = ui.session ? net_session_view(ui.session) : NULL;

    controls(menu);
    if (ui.field)
    {
        keyboard(menu);
        return 1;
    }
    switch (ui.page)
    {
        case HOME:
            button(menu, 0, "Create Game");
            button(menu, 1, "Join Game");
            line(230, 50, GOLD, "Online");
            mode_art(menu, 0);
            break;
        case FORM:
            button(menu, 0, "Server Name");
            button(menu, 1, "Password");
            button(menu, 2, "Continue");
            line(230, 50, WHITE, "%s", ui.name);
            line(230, 70, WHITE, "%s", ui.password[0] ? "********" : "None");
            mode_art(menu, ui.mode);
            break;
        case LIST:
            if (!ui.count)
            {
                button(menu, 0, "Refresh");
                line(230, 50, GOLD, "%s", v->busy ? "Searching..." : "No races found");
                mode_art(menu, 0);
                break;
            }
            line(240, 31, WHITE, "Riders");
            line(316, 31, WHITE, "Access");
            line(406, 31, WHITE, "Status");
            for (uint32 i = ui.row / 5 * 5; i <= ui.count && i < ui.row / 5 * 5 + 5; ++i)
            {
                uint32 y = 50 + i % 5 * 20, color = ui.row == i ? GOLD : WHITE;
                if (i == ui.count)
                    button(menu, i, "Refresh");
                else
                {
                    const NET_ROOM_INFO *room = &ui.rooms[i]->directory;
                    button(menu, i, room->name);
                    line(240, y, color, "%u/%u", room->players, room->maximum);
                    line(316, y, color, "%s", room->protected_room ? "Private" : "Open");
                    line(406, y, color, "%s", room->playing ? "Racing" : "Lobby");
                }
            }
            if (ui.row < ui.count && ui.rooms[ui.row]->compatible)
            {
                uint32 stage = ui.rooms[ui.row]->settings.stage;
                line(32, 154, GOLD, "%s", ui.rooms[ui.row]->directory.name);
                line(32, 171, WHITE, "%s   /   %s", label(75 + 2 * (stage / TRACKS)), track_name(stage % TRACKS));
            }
            break;
        case LOBBY:
            if (ui.waiting)
            {
                button(menu, 0, "Chat");
                line(32, 74, GOLD, "Race in progress");
            }
            else
            {
                button(menu, 0, ui.host ? "Start Game" : ui.ready ? "Not Ready" : "Ready");
                button(menu, 1, !ui.host && ui.mode == 2 ? "Passenger" : "Change Bike");
                button(menu, 2, "Chat");
            }
            line(230, 50, GOLD, "%s", v->room.directory.name);
            line(230, 70, WHITE, "%s", label(75 + 2 * ui.mode));
            line(230, 90, WHITE, "%s", track_name(ui.track));
            if (!v->chat_count)
                mode_art(menu, ui.mode);
            else if (ui.history)
                line(412, 30, GOLD, "%u/%u", v->chat_count - ui.history, v->chat_count);
            for (uint32 i = 0; i < 2; ++i)
            {
                const NET_SESSION_PLAYER *p = rider(v, !i);
                uint32 y = 110 + 37 * i;
                if (p)
                {
                    line(32, y, GOLD, "%s", i ? (p->ready ? "Guest   Ready" : "Guest") : "Host");
                    line(32, y + 16, WHITE, "%s", i && ui.mode == 2 ? "Passenger" : bike_name(p->choice));
                }
                else
                    line(32, y, WHITE, "Waiting for rider...");
            }
            chat_history(v);
            break;
        default:
            line(36, 78, GOLD, "%s", ui.page == LEAVING ? "Leaving..." : ui.host ? "Creating server..." : "Joining server...");
            break;
    }
    if (ui.error[0] || (v && v->error[0]))
    {
        const char *message = ui.error[0] ? ui.error : v->error;
        if (!strcmp(message, "wrong_password"))
            message = "Incorrect password";
        else if (!strcmp(message, "not_found"))
            message = "Internet directory unavailable";
        line(32, 187, GOLD, "%s", message);
    }
    return 1;
}
#endif
