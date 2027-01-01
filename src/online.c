#include "online.h"

#if USE_NET
    #include <stdlib.h>
    #include <string.h>
    #include "net.h"
    #include "psx.h"
    #include "session.h"
    #include "rider.h"
    #include "render.h"
    #include "menu.h"
    #include "save.h"

enum
{
    LAN_PORT = 37853,
    GAME_TAG = 0x52524a01,
    LAN_DELAY = 3,
    PERIOD = FIELD_RATE / 10,
    DELAY = PERIOD - 1,
    /* Retain both players' windows and the prefix of the oldest retry */
    QUEUE_SIZE = 3 * PERIOD,
    EDGE_LIMIT = 64
};

typedef struct COMMAND
{
    uint32 tag, tick, buttons, mode, race_ticks;
    sint32 rider[2][4];
} COMMAND;

static struct
{
    NET_SESSION *session;
    uint32 match, epoch, remote_token, course, family, mode, bikes[2], invalid;
    uint32 checks[QUEUE_SIZE], spans[QUEUE_SIZE], packets[QUEUE_SIZE];
    uint32 edges[EDGE_LIMIT], head, pending, sampled, published, previous, remote_buttons;
    NET_LAN *lan;
    NET_PEER *peer;
    uint32 guest, connection, tick, sent, received, pads[2];
    COMMAND local[QUEUE_SIZE], remote[QUEUE_SIZE];
    uint64 activity, query, retry;
    uint32 solo, paused, leaving, held, input;
    FILE *log;
} online;

static uint8 payload[NET_LAN_MESSAGE_LIMIT];

sint32 online_active(void)
{
    return online.session || online.solo || (online.peer && !online.lan);
}

void online_close(void)
{
    online_ui_close();
    if (online.session)
        net_session_close(online.session);
    if (online.lan)
        net_lan_close(online.lan);
    if (online.peer)
        net_destroy(online.peer);
    if (online.log)
        fclose(online.log);
    memset(&online, 0, sizeof(online));
}

static sint32 report_error(const char *reason)
{
    if (online.log)
    {
        fprintf(online.log, "%u %s\n", online.tick, reason);
        fflush(online.log);
    }
    xport_set_exit_code(3);
    if (!online.log && !xport_isquit())
        xport_message_error("Road Rash: Jailbreak LAN", reason);
    return -1;
}

static const char room[] = "RRJ-2P-1";

sint32 online_start(uint32 guest)
{
    online.guest = guest;
    if (getenv("RRJ_LAN_LOG"))
        online.log = xport_fopen(guest ? "rrj-guest.log" : "rrj-host.log", "w");
    online.lan = net_lan_open(GAME_TAG, LAN_PORT, !guest);
    online.peer = net_create(NULL);
    online.activity = xport_frame();
    return online.lan && online.peer && (guest || net_lan_publish(online.lan, room, sizeof(room)) == NET_OK);
}

sint32 online_connect(uint32 ip)
{
    if (xport_frame() - online.activity > (online.connection ? 20u : 120u) * FIELD_RATE)
        return -1;
    NET_LAN_EVENT lan;
    NET_EVENT event;
    sint32 result;
    if (online.guest && !online.connection && xport_frame() >= online.query)
    {
        net_lan_query(online.lan, ip);
        online.query = xport_frame() + FIELD_RATE;
    }
    while ((result = net_lan_poll(online.lan, &lan, payload, sizeof(payload))) == NET_OK)
    {
        if (lan.kind == NET_LAN_ROOM && online.guest && !online.connection && (!ip || lan.address.ip == ip) && lan.size == sizeof(room) && !memcmp(payload, room, sizeof(room)))
        {
            sint32 id = net_lan_connect(online.lan, lan.address);
            if (id > 0)
            {
                online.connection = (uint32)id;
                online.activity = xport_frame();
            }
        }
        else if (lan.kind == NET_LAN_CONNECTED)
        {
            if (!online.guest && !online.connection)
            {
                online.connection = lan.connection;
                online.activity = xport_frame();
                net_lan_publish(online.lan, NULL, 0);
                if (net_connect(online.peer) != NET_OK)
                    return -1;
            }
            else if (lan.connection != online.connection)
                net_lan_disconnect(online.lan, lan.connection);
        }
        else if (lan.kind == NET_LAN_MESSAGE && lan.connection == online.connection)
        {
            if (net_signal(online.peer, online.guest ? NET_OFFER : NET_ANSWER, payload, lan.size) != NET_OK)
                return -1;
        }
    }
    if (result < 0)
        return -1;
    while ((result = net_poll(online.peer, &event, payload, sizeof(payload))) == NET_OK)
    {
        if (event.kind == NET_EVENT_STATE && event.state == NET_CONNECTED)
        {
            net_lan_close(online.lan);
            online.lan = NULL;
            if (online.log)
            {
                fprintf(online.log, "WebRTC connected\n");
                fflush(online.log);
            }
            return 1;
        }
        if (event.kind == NET_EVENT_ERROR || (event.kind == NET_EVENT_STATE && event.state >= NET_DISCONNECTED))
            return -1;
        if (event.kind == NET_EVENT_SIGNAL && net_lan_send(online.lan, online.connection, payload, event.size) != NET_OK)
            return -1;
    }
    if (result < 0)
        return -1;
    return 0;
}

sint32 online_open(void)
{
    const char *role = getenv("RRJ_LAN");
    uint32 ip = 0;
    if (!role || !*role)
        return 1;
    online.guest = strcmp(role, "host") != 0;
    if (online.guest && strcmp(role, "join"))
    {
        for (uint32 part = 0; part < 4; ++part)
        {
            char *end;
            unsigned long value = strtoul(role, &end, 10);
            if (end == role || value > 255 || *end != (part == 3 ? 0 : '.'))
                return report_error("Set RRJ_LAN to host, join or the host IPv4 address.");
            ip = (ip << 8) | (uint32)value;
            role = end + 1;
        }
    }
    if (!xport_window_init() || !online_start(online.guest))
        return report_error("Cannot open LAN. Check UDP port 37853.");
    while (!online_active())
    {
        uint32 screen[64 * 32] = {0};
        if (online_connect(ip) < 0)
            return report_error("Could not establish the LAN session. Check the host and UDP port 37853.");
        for (uint32 x = 0; x < 64; ++x)
        {
            screen[16 * 64 + x] = ((xport_frame() / 2 - x) & 63) < 12 ? 0xffe682 : 0x213451;
        }
        if (!xport_present(screen, 64, 32, 0, 0, 64, 32, online.guest ? "RRJ LAN - Searching for host (P2)" : "RRJ LAN - Waiting for player (P1)"))
            return 0;
    }
    return 1;
}

uint32 online_pad(uint32 port)
{
    if (!online_active())
        return PadRead(port);
    return port < 2 ? online.pads[port] : 0;
}

const char *online_status(void)
{
    if (online.paused)
        return online.solo ? "X RESUME   O LOBBY" : "X RESUME   O LEAVE";
    return online.solo ? "SOLO" : NULL;
}

uint32 online_field(void)
{
    return online.tick;
}

uint32 online_course_players(void)
{
    return online.family;
}

static uint32 checksum(const COMMAND *packet)
{
    uint32 value = packet->mode ^ (packet->race_ticks * 31);
    for (uint32 i = 0; i < 2; ++i)
        for (uint32 j = 0; j < 4; ++j)
            value = value * 16777619u ^ (uint32)packet->rider[i][j];
    return value;
}

/* Cover every state in the run before either player consumes its first input */
static uint32 run_checksum(uint32 first, uint32 count)
{
    uint32 value = 0;
    for (uint32 i = 0; i < count; ++i)
    {
        value = value * 16777619u ^ checksum(&online.local[(first + i) % QUEUE_SIZE]);
    }
    return value;
}

static void receive(uint32 token, uint32 tick, uint32 input, uint32 check)
{
    if (token != online.remote_token || tick <= online.received)
        return;
    uint32 span = input >> 16;
    uint32 change = input & 0xffff;
    if (!span || span > PERIOD || span > tick || span > (tick - 1) % PERIOD + 1 || (!change && tick % PERIOD))
    {
        online.invalid = 1;
        return;
    }
    /* Leave gaps for ordered retransmission */
    if (tick - span != online.received)
        return;
    if (tick > online.tick + DELAY + 2)
    {
        online.invalid = 1;
        return;
    }
    uint32 first = online.received % QUEUE_SIZE;
    online.checks[first] = check;
    while (online.received < tick)
    {
        uint32 slot = online.received++ % QUEUE_SIZE;
        if (online.received == tick)
            online.remote_buttons ^= change;
        online.remote[slot].buttons = online.remote_buttons;
        online.spans[slot] = slot == first ? span : 0;
    }
    online.activity = xport_frame();
}

void online_match(NET_SESSION *session, uint32 mode, uint32 course, uint32 family, uint32 first, uint32 second)
{
    const NET_SESSION_VIEW *view = net_session_view(session);
    online.session = session;
    online.guest = view->token != view->room.directory.host;
    online.match = view->match;
    online.epoch = view->room.directory.epoch;
    online.remote_token = view->players[view->players[0].token == view->token].token;
    online.connection = net_session_connection(session, online.remote_token);
    online.course = course;
    online.family = family;
    online.mode = mode;
    online.bikes[0] = first;
    online.bikes[1] = second;
    net_session_command_receiver(session, receive);
    if (getenv("RRJ_LAN_LOG"))
    {
        online.log = xport_fopen(online.guest ? "rrj-guest.log" : "rrj-host.log", "w");
        if (online.log)
        {
            fprintf(online.log, "Match %u mode %u course %u/%u bikes %u %u\n", online.match, mode, family, course, first, second);
            fflush(online.log);
        }
    }
}

void online_apply_options(void)
{
    game_options.mode = online.session ? online.mode : 16;
    game_options.local_players = game_options.mode == 8 ? 1 : 2;
    game_options.course_id = online.session ? online.course : 1;
    game_options.flags = game_options.result_page = 0;
    game_options.viewport_mode = 0;
    game_options.event_round = game_options.active_player = 0;
    game_options.difficulty = 0;
    game_options.session_setting = 1;
    game_options.police = game_options.traffic = game_options.opponents = 0;
    for (uint32 i = 0; i < 2; ++i)
    {
        player_profiles[i] = (PLAYER_PROFILE){.rider = online.session ? online.bikes[i] : i * 9, .player_option = 1};
        player_profiles[i].team_setting = online.mode == 8 ? 1 : online.mode == 24 ? 2 : 0;
    }
}

void online_race_begin(void)
{
    if (!online_active())
        return;
    if (online.session && net_session_loaded(online.session, online.match) != NET_OK)
        online.invalid = 1;
    session_reset_timing();
    cur_session->vblank_count = 0;
    online.pads[0] = online.pads[1] = 0;
    online.activity = xport_frame();
}

static void sample(COMMAND *command)
{
    const RIDER_ACTOR *players[] = {rider_actor_roots.primary, rider_actor_roots.secondary};
    if (!players[1])
        players[1] = players[0]->motion.paired_rider;
    command->tag = GAME_TAG;
    command->tick = online.tick;
    command->buttons = online.session ? (online.pending ? online.edges[online.head] : online.previous) : PadRead(0) & 0xffff;
    command->mode = cur_session->mode;
    command->race_ticks = cur_session->race_ticks;
    for (uint32 i = 0; i < 2; ++i)
    {
        const ACTOR_SPATIAL *state = &players[i]->motion.spatial;
        command->rider[i][0] = state->position.x;
        command->rider[i][1] = state->position.y;
        command->rider[i][2] = state->position.z;
        command->rider[i][3] = state->speed;
    }
}

static sint32 continue_alone(void)
{
    if (online.log)
    {
        fprintf(online.log, "%u disconnected, continuing solo\n", online.tick);
        fflush(online.log);
    }
    if (online.session)
        net_session_command_receiver(online.session, NULL);
    if (online.peer)
        net_destroy(online.peer);
    online.peer = NULL;
    online.solo = 1;
    online.pads[1 - online.guest] = 0;
    online.pads[online.guest] = online.session ? online.input : PadRead(0);
    ++online.tick;
    return 1;
}

void online_race_end(void)
{
    if (online.session && !online.leaving && net_session_view(online.session)->admitted)
    {
        net_session_command_receiver(online.session, NULL);
        online_ui_return(online.session, online.bikes[online.guest]);
        if (online.log)
            fclose(online.log);
        memset(&online, 0, sizeof(online));
        return;
    }
    if (online.session)
        net_session_leave(online.session);
    online_close();
}

static sint32 send_command(const COMMAND *command)
{
    uint32 packet = online.packets[command->tick % QUEUE_SIZE];
    uint32 span = packet >> 16;
    uint32 end = command->tick + 1;
    return net_session_command_send(online.session, online.remote_token, online.match, end, packet, run_checksum(end - span, span));
}

static sint32 submit_command(COMMAND *command)
{
    uint32 end = command->tick + 1;
    uint32 change = command->buttons ^ online.previous;
    uint32 *packet = &online.packets[command->tick % QUEUE_SIZE];
    *packet = 0;
    if (change || !(end % PERIOD))
    {
        *packet = ((end - online.published) << 16) | change;
        sint32 result = send_command(command);
        if (result != NET_OK)
            return result;
        online.retry = xport_frame() + FIELD_RATE / 3;
        online.published = end;
        online.previous = command->buttons;
    }
    if (online.pending)
    {
        online.head = (online.head + 1) % EDGE_LIMIT;
        --online.pending;
    }
    return NET_OK;
}

static void retry_commands(uint64 now)
{
    /* Both simulations can be waiting on commands sent during a readiness transition */
    if (now < online.retry || now - online.activity < FIELD_RATE / 3)
        return;
    online.retry = now + FIELD_RATE / 3;
    if (online.log)
    {
        fprintf(online.log, "%u retry after %u received\n", online.tick, online.received);
        fflush(online.log);
    }
    /* Sending command N requires applying our first N - 1 - DELAY commands */
    uint32 first = online.received > DELAY + 1 ? online.received - DELAY - 1 : 0;
    for (uint32 tick = first; tick < online.sent; ++tick)
    {
        const COMMAND *command = online.local + tick % QUEUE_SIZE;
        if (command->tick == tick && online.packets[tick % QUEUE_SIZE] && send_command(command) != NET_OK)
            break;
    }
}

/* Return zero while waiting, negative on failure */
sint32 online_step(void)
{
    NET_EVENT event;
    sint32 result;
    uint32 slot = online.tick % QUEUE_SIZE;
    if (!online_active())
        return 1;
    if (online.session)
    {
        net_session_poll(online.session);
        uint32 buttons = PadRead(0) & 0xffff;
        uint32 pressed = buttons & ~online.held;
        online.held = buttons;
        if (pressed & 0x800)
            online.paused = !online.paused;
        else if (online.paused && (pressed & 0x40))
            online.paused = 0;
        else if (online.paused && (pressed & 0x20))
        {
            online.leaving = !online.solo;
            cur_session->mode = 2;
            return 0;
        }
        online.input = online.paused ? 0 : buttons & ~0x800u;
    }
    if (online.solo)
    {
        if (online.session && online.log && online.epoch != net_session_view(online.session)->room.directory.epoch)
        {
            const NET_SESSION_VIEW *v = net_session_view(online.session);
            online.epoch = v->room.directory.epoch;
            fprintf(online.log, "%u epoch %u owner %d\n", online.tick, online.epoch, v->token == v->room.directory.host);
            fflush(online.log);
        }
        online.pads[online.guest] = online.session ? online.input : PadRead(0);
        ++online.tick;
        return 1;
    }
    if (!rider_actor_roots.primary || (!rider_actor_roots.secondary && !rider_actor_roots.primary->motion.paired_rider) || cur_session->pad_count != 2)
        return report_error("The two-player race could not be loaded.");
    if (online.session)
    {
        const NET_SESSION_VIEW *view = net_session_view(online.session);
        uint64 now = xport_frame();
        uint32 timeout = online.received ? 6 : 30;
        if (online.invalid || !view->admitted || view->match != online.match || view->room.directory.epoch != online.epoch || net_session_connection(online.session, online.remote_token) != online.connection || now - online.activity > timeout * FIELD_RATE)
            return continue_alone();
        if (!view->prepared)
            return 0;
        /* Preserve short taps while the current lockstep boundary is blocked */
        if (online.input != online.sampled)
        {
            if (online.pending == EDGE_LIMIT)
                return continue_alone();
            online.edges[(online.head + online.pending++) % EDGE_LIMIT] = online.input;
            online.sampled = online.input;
        }
        if (online.sent > online.tick)
            retry_commands(now);
    }
    if (online.sent == online.tick)
    {
        sample(&online.local[slot]);
        result = online.session ? submit_command(&online.local[slot]) : net_send(online.peer, NET_RELIABLE, &online.local[slot], sizeof(COMMAND));
        if (result == NET_OK)
            ++online.sent;
        else if (result != NET_ERROR_BACKPRESSURE)
            return continue_alone();
    }
    result = NET_OK;
    while (!online.session && (result = net_poll(online.peer, &event, payload, sizeof(payload))) == NET_OK)
    {
        if (event.kind == NET_EVENT_ERROR || (event.kind == NET_EVENT_STATE && event.state >= NET_DISCONNECTED))
            return continue_alone();
        if (event.kind == NET_EVENT_MESSAGE)
        {
            COMMAND packet;
            if (event.channel != NET_RELIABLE || event.size != sizeof(packet) || online.received > online.tick + LAN_DELAY + 1)
                return report_error("Unexpected LAN message.");
            memcpy(&packet, payload, sizeof(packet));
            if (packet.tag != GAME_TAG || packet.tick != online.received || packet.buttons > 0xffff)
                return report_error("Incompatible race protocol.");
            online.remote[online.received++ % QUEUE_SIZE] = packet;
            online.activity = xport_frame();
        }
    }
    if (result < 0 || xport_frame() - online.activity > 30 * FIELD_RATE)
        return continue_alone();
    if (online.sent == online.tick)
        return 0;
    uint32 delay = online.session ? DELAY : LAN_DELAY;
    if (online.tick >= delay)
    {
        uint32 tick = online.tick - delay;
        COMMAND *local = &online.local[tick % QUEUE_SIZE], *remote = &online.remote[tick % QUEUE_SIZE];
        if (online.received <= tick)
            return 0;
        uint32 span = online.spans[tick % QUEUE_SIZE];
        if (online.session ? (span && run_checksum(tick, span) != online.checks[tick % QUEUE_SIZE]) : local->mode != remote->mode || local->race_ticks != remote->race_ticks || memcmp(local->rider, remote->rider, sizeof(local->rider)))
        {
            if (online.session)
            {
                if (online.log)
                    fprintf(online.log, "%u simulation mismatch at %u\n", online.tick, tick);
                return continue_alone();
            }
            return report_error("The two race simulations diverged. Restart both games.");
        }
        /* Confirm the completed tick represented by the two matching samples */
        if (online.session && online.guest && tick)
        {
            sint32 confirmed = net_session_command_confirmed(online.session, online.match, tick);
            if (online.log && (tick == 1 || !(tick % 60)))
                fprintf(online.log, "%u replica %s\n", tick, confirmed == NET_OK ? "confirmed" : "unconfirmed");
        }
        online.pads[online.guest] = local->buttons;
        online.pads[1 - online.guest] = remote->buttons;
        if (online.log && !(tick % 60))
        {
            NET_STATS stats;
            if (online.session && net_session_peer_stats(online.session, online.remote_token, &stats) == NET_OK)
                fprintf(online.log, "ICE %s\n", stats.relay < 0 ? "unknown" : stats.relay ? "relay" : "direct");
            fprintf(online.log, "%u mode %u race %u pads %x %x position %d %d speed %d %d\n", tick, local->mode, local->race_ticks, online.pads[0], online.pads[1], local->rider[0][2], local->rider[1][2], local->rider[0][3], local->rider[1][3]);
            fflush(online.log);
        }
    }
    ++online.tick;
    return 1;
}
#endif
