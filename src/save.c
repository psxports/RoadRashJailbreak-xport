#include <string.h>

#include "save.h"
#include "audio.h"
#include "session.h"
#include "xport.h"
#include "menu_input.h"
#include "menu_entries.h"
#include "psx.h"
#include "menu.h"
#include "audio_stream.h"

typedef struct SAVE_STATISTICS_RECORD
{
    uint8 item_transfers, knockdowns;
    uint16 hit_count;
} SAVE_STATISTICS_RECORD;

typedef struct SAVE_PLAYER_RECORD
{
    uint32 result_ticks;
    uint16 reserved;
    uint8 prev_rider, rider, pad_mode, vehicle_type, vehicle_variant, reserved_tag;
    uint16 inventory_mask;
    uint8 selected_item, selected_amount;
    uint32 packed_amounts;
    uint8 capacity_bonus, team_setting, result_counter, player_option;
    SAVE_STATISTICS_RECORD statistics[2];
    uint32 result_status;
} SAVE_PLAYER_RECORD;

typedef struct SAVE_OPTIONS_RECORD
{
    uint32 mode;
    uint8 difficulty, flags, local_players, track_index, course_id;
    uint8 opponents, traffic, police, return_menu, return_entry, round, demo_menu;
    uint8 saved_menu, event_round, player_count, active_player, sound_mode;
    uint8 progress_state, turn_complete, viewport_mode, changed;
    uint8 session_setting, saved_session_setting, option_latch, records_loaded, result_page;
    uint8 reserved[2];
} SAVE_OPTIONS_RECORD;

typedef struct SAVE_TOTALS_RECORD
{
    uint16 outcomes[6], interactions[2];
} SAVE_TOTALS_RECORD;

typedef struct SAVE_ITEM_RECORD
{
    uint16 inventory_mask;
    uint8 selected_item, selected_amount;
    uint32 packed_amounts;
} SAVE_ITEM_RECORD;

typedef struct SAVE_PREFERENCES_RECORD
{
    SAVE_OPTIONS_RECORD options;
    SAVE_TOTALS_RECORD players[2];
    SAVE_ITEM_RECORD opponents[16];
    uint8 music_enabled[18], reserved[2];
    uint32 levels[7];
    uint8 course_flags[12], tour_flags[4];
} SAVE_PREFERENCES_RECORD;

typedef struct SAVE_LEADERBOARD_ENTRY_RECORD
{
    char name[9];
    /* The serialized gap is zero on write, independent of runtime padding */
    uint8 reserved[3];
    uint32 ticks;
    uint8 rider, options[3];
} SAVE_LEADERBOARD_ENTRY_RECORD;

typedef struct SAVE_LEADERBOARD_RECORD
{
    uint32 split_ticks[4];
    SAVE_LEADERBOARD_ENTRY_RECORD entries[8];
} SAVE_LEADERBOARD_RECORD;

typedef char SAVE_PLAYER_RECORD_SIZE[sizeof(SAVE_PLAYER_RECORD) == 36 ? 1 : -1];
typedef char SAVE_PREFERENCES_RECORD_SIZE[sizeof(SAVE_PREFERENCES_RECORD) == 256 ? 1 : -1];
typedef char SAVE_LEADERBOARD_RECORD_SIZE[sizeof(SAVE_LEADERBOARD_RECORD) == 176 ? 1 : -1];

static void player_encode(uint8 *player_bytes, const PLAYER_PROFILE *player)
{
    SAVE_PLAYER_RECORD player_record;
    player_record.result_ticks = player->result_ticks;
    player_record.reserved = player->reserved;
    player_record.prev_rider = player->prev_rider;
    player_record.rider = player->rider;
    player_record.pad_mode = player->pad_mode;
    player_record.vehicle_type = player->vehicle_type;
    player_record.vehicle_variant = player->vehicle_variant;
    player_record.reserved_tag = player->reserved_tag;
    player_record.inventory_mask = player->inventory_mask;
    player_record.selected_item = player->selected_item;
    player_record.selected_amount = player->selected_amount;
    player_record.packed_amounts = player->packed_amounts;
    player_record.capacity_bonus = player->capacity_bonus;
    player_record.team_setting = player->team_setting;
    player_record.result_counter = player->result_counter;
    player_record.player_option = player->player_option;
    player_record.statistics[0].item_transfers = player->statistics[0].item_transfers;
    player_record.statistics[0].knockdowns = player->statistics[0].knockdowns;
    player_record.statistics[0].hit_count = player->statistics[0].hit_count;
    player_record.statistics[1].item_transfers = player->statistics[1].item_transfers;
    player_record.statistics[1].knockdowns = player->statistics[1].knockdowns;
    player_record.statistics[1].hit_count = player->statistics[1].hit_count;
    player_record.result_status = player->result_status;
    memcpy(player_bytes, &player_record, sizeof(player_record));
}

static void player_decode(PLAYER_PROFILE *player, const uint8 *player_bytes)
{
    SAVE_PLAYER_RECORD player_record;
    memcpy(&player_record, player_bytes, sizeof(player_record));
    player->result_ticks = player_record.result_ticks;
    player->reserved = player_record.reserved;
    player->prev_rider = player_record.prev_rider;
    player->rider = player_record.rider;
    player->pad_mode = player_record.pad_mode;
    player->vehicle_type = player_record.vehicle_type;
    player->vehicle_variant = player_record.vehicle_variant;
    player->reserved_tag = player_record.reserved_tag;
    player->inventory_mask = player_record.inventory_mask;
    player->selected_item = player_record.selected_item;
    player->selected_amount = player_record.selected_amount;
    player->packed_amounts = player_record.packed_amounts;
    player->capacity_bonus = player_record.capacity_bonus;
    player->team_setting = player_record.team_setting;
    player->result_counter = player_record.result_counter;
    player->player_option = player_record.player_option;
    player->statistics[0].item_transfers = player_record.statistics[0].item_transfers;
    player->statistics[0].knockdowns = player_record.statistics[0].knockdowns;
    player->statistics[0].hit_count = player_record.statistics[0].hit_count;
    player->statistics[1].item_transfers = player_record.statistics[1].item_transfers;
    player->statistics[1].knockdowns = player_record.statistics[1].knockdowns;
    player->statistics[1].hit_count = player_record.statistics[1].hit_count;
    player->result_status = player_record.result_status;
}

static void preferences_encode(uint8 *preferences_bytes, const SAVE_PROFILE *profile)
{
    SAVE_PREFERENCES_RECORD preferences_record;
    preferences_record.options.mode = profile->options.mode;
    preferences_record.options.difficulty = profile->options.difficulty;
    preferences_record.options.flags = profile->options.flags;
    preferences_record.options.local_players = profile->options.local_players;
    preferences_record.options.track_index = profile->options.track_index;
    preferences_record.options.course_id = profile->options.course_id;
    preferences_record.options.opponents = profile->options.opponents;
    preferences_record.options.traffic = profile->options.traffic;
    preferences_record.options.police = profile->options.police;
    preferences_record.options.return_menu = profile->options.return_menu;
    preferences_record.options.return_entry = profile->options.return_entry;
    preferences_record.options.round = profile->options.round;
    preferences_record.options.demo_menu = profile->options.demo_menu;
    preferences_record.options.saved_menu = profile->options.saved_menu;
    preferences_record.options.event_round = profile->options.event_round;
    preferences_record.options.player_count = profile->options.player_count;
    preferences_record.options.active_player = profile->options.active_player;
    preferences_record.options.sound_mode = profile->audio.sound_mode;
    preferences_record.options.progress_state = profile->options.progress_state;
    preferences_record.options.turn_complete = profile->options.turn_complete;
    preferences_record.options.viewport_mode = profile->options.viewport_mode;
    preferences_record.options.changed = profile->options.changed;
    preferences_record.options.session_setting = profile->options.session_setting;
    preferences_record.options.saved_session_setting = profile->options.saved_session_setting;
    preferences_record.options.option_latch = profile->options.option_latch;
    preferences_record.options.records_loaded = profile->options.records_loaded;
    preferences_record.options.result_page = profile->options.result_page;
    preferences_record.options.reserved[0] = profile->options.reserved[0];
    preferences_record.options.reserved[1] = profile->options.reserved[1];
    preferences_record.players[0].outcomes[0] = profile->progress.players[0].outcomes[0];
    preferences_record.players[0].outcomes[1] = profile->progress.players[0].outcomes[1];
    preferences_record.players[0].outcomes[2] = profile->progress.players[0].outcomes[2];
    preferences_record.players[0].outcomes[3] = profile->progress.players[0].outcomes[3];
    preferences_record.players[0].outcomes[4] = profile->progress.players[0].outcomes[4];
    preferences_record.players[0].outcomes[5] = profile->progress.players[0].outcomes[5];
    preferences_record.players[0].interactions[0] = profile->progress.players[0].interactions[0];
    preferences_record.players[0].interactions[1] = profile->progress.players[0].interactions[1];
    preferences_record.players[1].outcomes[0] = profile->progress.players[1].outcomes[0];
    preferences_record.players[1].outcomes[1] = profile->progress.players[1].outcomes[1];
    preferences_record.players[1].outcomes[2] = profile->progress.players[1].outcomes[2];
    preferences_record.players[1].outcomes[3] = profile->progress.players[1].outcomes[3];
    preferences_record.players[1].outcomes[4] = profile->progress.players[1].outcomes[4];
    preferences_record.players[1].outcomes[5] = profile->progress.players[1].outcomes[5];
    preferences_record.players[1].interactions[0] = profile->progress.players[1].interactions[0];
    preferences_record.players[1].interactions[1] = profile->progress.players[1].interactions[1];
    preferences_record.opponents[0].inventory_mask = profile->opponents[0].inventory_mask;
    preferences_record.opponents[0].selected_item = profile->opponents[0].selected_item;
    preferences_record.opponents[0].selected_amount = profile->opponents[0].selected_amount;
    preferences_record.opponents[0].packed_amounts = profile->opponents[0].packed_amounts;
    preferences_record.opponents[1].inventory_mask = profile->opponents[1].inventory_mask;
    preferences_record.opponents[1].selected_item = profile->opponents[1].selected_item;
    preferences_record.opponents[1].selected_amount = profile->opponents[1].selected_amount;
    preferences_record.opponents[1].packed_amounts = profile->opponents[1].packed_amounts;
    preferences_record.opponents[2].inventory_mask = profile->opponents[2].inventory_mask;
    preferences_record.opponents[2].selected_item = profile->opponents[2].selected_item;
    preferences_record.opponents[2].selected_amount = profile->opponents[2].selected_amount;
    preferences_record.opponents[2].packed_amounts = profile->opponents[2].packed_amounts;
    preferences_record.opponents[3].inventory_mask = profile->opponents[3].inventory_mask;
    preferences_record.opponents[3].selected_item = profile->opponents[3].selected_item;
    preferences_record.opponents[3].selected_amount = profile->opponents[3].selected_amount;
    preferences_record.opponents[3].packed_amounts = profile->opponents[3].packed_amounts;
    preferences_record.opponents[4].inventory_mask = profile->opponents[4].inventory_mask;
    preferences_record.opponents[4].selected_item = profile->opponents[4].selected_item;
    preferences_record.opponents[4].selected_amount = profile->opponents[4].selected_amount;
    preferences_record.opponents[4].packed_amounts = profile->opponents[4].packed_amounts;
    preferences_record.opponents[5].inventory_mask = profile->opponents[5].inventory_mask;
    preferences_record.opponents[5].selected_item = profile->opponents[5].selected_item;
    preferences_record.opponents[5].selected_amount = profile->opponents[5].selected_amount;
    preferences_record.opponents[5].packed_amounts = profile->opponents[5].packed_amounts;
    preferences_record.opponents[6].inventory_mask = profile->opponents[6].inventory_mask;
    preferences_record.opponents[6].selected_item = profile->opponents[6].selected_item;
    preferences_record.opponents[6].selected_amount = profile->opponents[6].selected_amount;
    preferences_record.opponents[6].packed_amounts = profile->opponents[6].packed_amounts;
    preferences_record.opponents[7].inventory_mask = profile->opponents[7].inventory_mask;
    preferences_record.opponents[7].selected_item = profile->opponents[7].selected_item;
    preferences_record.opponents[7].selected_amount = profile->opponents[7].selected_amount;
    preferences_record.opponents[7].packed_amounts = profile->opponents[7].packed_amounts;
    preferences_record.opponents[8].inventory_mask = profile->opponents[8].inventory_mask;
    preferences_record.opponents[8].selected_item = profile->opponents[8].selected_item;
    preferences_record.opponents[8].selected_amount = profile->opponents[8].selected_amount;
    preferences_record.opponents[8].packed_amounts = profile->opponents[8].packed_amounts;
    preferences_record.opponents[9].inventory_mask = profile->opponents[9].inventory_mask;
    preferences_record.opponents[9].selected_item = profile->opponents[9].selected_item;
    preferences_record.opponents[9].selected_amount = profile->opponents[9].selected_amount;
    preferences_record.opponents[9].packed_amounts = profile->opponents[9].packed_amounts;
    preferences_record.opponents[10].inventory_mask = profile->opponents[10].inventory_mask;
    preferences_record.opponents[10].selected_item = profile->opponents[10].selected_item;
    preferences_record.opponents[10].selected_amount = profile->opponents[10].selected_amount;
    preferences_record.opponents[10].packed_amounts = profile->opponents[10].packed_amounts;
    preferences_record.opponents[11].inventory_mask = profile->opponents[11].inventory_mask;
    preferences_record.opponents[11].selected_item = profile->opponents[11].selected_item;
    preferences_record.opponents[11].selected_amount = profile->opponents[11].selected_amount;
    preferences_record.opponents[11].packed_amounts = profile->opponents[11].packed_amounts;
    preferences_record.opponents[12].inventory_mask = profile->opponents[12].inventory_mask;
    preferences_record.opponents[12].selected_item = profile->opponents[12].selected_item;
    preferences_record.opponents[12].selected_amount = profile->opponents[12].selected_amount;
    preferences_record.opponents[12].packed_amounts = profile->opponents[12].packed_amounts;
    preferences_record.opponents[13].inventory_mask = profile->opponents[13].inventory_mask;
    preferences_record.opponents[13].selected_item = profile->opponents[13].selected_item;
    preferences_record.opponents[13].selected_amount = profile->opponents[13].selected_amount;
    preferences_record.opponents[13].packed_amounts = profile->opponents[13].packed_amounts;
    preferences_record.opponents[14].inventory_mask = profile->opponents[14].inventory_mask;
    preferences_record.opponents[14].selected_item = profile->opponents[14].selected_item;
    preferences_record.opponents[14].selected_amount = profile->opponents[14].selected_amount;
    preferences_record.opponents[14].packed_amounts = profile->opponents[14].packed_amounts;
    preferences_record.opponents[15].inventory_mask = profile->opponents[15].inventory_mask;
    preferences_record.opponents[15].selected_item = profile->opponents[15].selected_item;
    preferences_record.opponents[15].selected_amount = profile->opponents[15].selected_amount;
    preferences_record.opponents[15].packed_amounts = profile->opponents[15].packed_amounts;
    preferences_record.music_enabled[0] = profile->audio.music_enabled[0];
    preferences_record.music_enabled[1] = profile->audio.music_enabled[1];
    preferences_record.music_enabled[2] = profile->audio.music_enabled[2];
    preferences_record.music_enabled[3] = profile->audio.music_enabled[3];
    preferences_record.music_enabled[4] = profile->audio.music_enabled[4];
    preferences_record.music_enabled[5] = profile->audio.music_enabled[5];
    preferences_record.music_enabled[6] = profile->audio.music_enabled[6];
    preferences_record.music_enabled[7] = profile->audio.music_enabled[7];
    preferences_record.music_enabled[8] = profile->audio.music_enabled[8];
    preferences_record.music_enabled[9] = profile->audio.music_enabled[9];
    preferences_record.music_enabled[10] = profile->audio.music_enabled[10];
    preferences_record.music_enabled[11] = profile->audio.music_enabled[11];
    preferences_record.music_enabled[12] = profile->audio.music_enabled[12];
    preferences_record.music_enabled[13] = profile->audio.music_enabled[13];
    preferences_record.music_enabled[14] = profile->audio.music_enabled[14];
    preferences_record.music_enabled[15] = profile->audio.music_enabled[15];
    preferences_record.music_enabled[16] = profile->audio.music_enabled[16];
    preferences_record.music_enabled[17] = profile->audio.music_enabled[17];
    preferences_record.reserved[0] = profile->progress.reserved[0];
    preferences_record.reserved[1] = profile->progress.reserved[1];
    preferences_record.levels[0] = profile->audio.levels[0];
    preferences_record.levels[1] = profile->audio.levels[1];
    preferences_record.levels[2] = profile->audio.levels[2];
    preferences_record.levels[3] = profile->audio.levels[3];
    preferences_record.levels[4] = profile->audio.levels[4];
    preferences_record.levels[5] = profile->audio.levels[5];
    preferences_record.levels[6] = profile->audio.levels[6];
    preferences_record.course_flags[0] = profile->progress.course_flags[0];
    preferences_record.course_flags[1] = profile->progress.course_flags[1];
    preferences_record.course_flags[2] = profile->progress.course_flags[2];
    preferences_record.course_flags[3] = profile->progress.course_flags[3];
    preferences_record.course_flags[4] = profile->progress.course_flags[4];
    preferences_record.course_flags[5] = profile->progress.course_flags[5];
    preferences_record.course_flags[6] = profile->progress.course_flags[6];
    preferences_record.course_flags[7] = profile->progress.course_flags[7];
    preferences_record.course_flags[8] = profile->progress.course_flags[8];
    preferences_record.course_flags[9] = profile->progress.course_flags[9];
    preferences_record.course_flags[10] = profile->progress.course_flags[10];
    preferences_record.course_flags[11] = profile->progress.course_flags[11];
    preferences_record.tour_flags[0] = profile->progress.tour_flags[0];
    preferences_record.tour_flags[1] = profile->progress.tour_flags[1];
    preferences_record.tour_flags[2] = profile->progress.tour_flags[2];
    preferences_record.tour_flags[3] = profile->progress.tour_flags[3];
    memcpy(preferences_bytes, &preferences_record, sizeof(preferences_record));
}

static void preferences_decode(SAVE_PROFILE *profile, const uint8 *preferences_bytes)
{
    SAVE_PREFERENCES_RECORD preferences_record;
    memcpy(&preferences_record, preferences_bytes, sizeof(preferences_record));
    profile->options.mode = preferences_record.options.mode;
    profile->options.difficulty = preferences_record.options.difficulty;
    profile->options.flags = preferences_record.options.flags;
    profile->options.local_players = preferences_record.options.local_players;
    profile->options.track_index = preferences_record.options.track_index;
    profile->options.course_id = preferences_record.options.course_id;
    profile->options.opponents = preferences_record.options.opponents;
    profile->options.traffic = preferences_record.options.traffic;
    profile->options.police = preferences_record.options.police;
    profile->options.return_menu = preferences_record.options.return_menu;
    profile->options.return_entry = preferences_record.options.return_entry;
    profile->options.round = preferences_record.options.round;
    profile->options.demo_menu = preferences_record.options.demo_menu;
    profile->options.saved_menu = preferences_record.options.saved_menu;
    profile->options.event_round = preferences_record.options.event_round;
    profile->options.player_count = preferences_record.options.player_count;
    profile->options.active_player = preferences_record.options.active_player;
    profile->audio.sound_mode = preferences_record.options.sound_mode;
    profile->options.progress_state = preferences_record.options.progress_state;
    profile->options.turn_complete = preferences_record.options.turn_complete;
    profile->options.viewport_mode = preferences_record.options.viewport_mode;
    profile->options.changed = preferences_record.options.changed;
    profile->options.session_setting = preferences_record.options.session_setting;
    profile->options.saved_session_setting = preferences_record.options.saved_session_setting;
    profile->options.option_latch = preferences_record.options.option_latch;
    profile->options.records_loaded = preferences_record.options.records_loaded;
    profile->options.result_page = preferences_record.options.result_page;
    profile->options.reserved[0] = preferences_record.options.reserved[0];
    profile->options.reserved[1] = preferences_record.options.reserved[1];
    profile->progress.players[0].outcomes[0] = preferences_record.players[0].outcomes[0];
    profile->progress.players[0].outcomes[1] = preferences_record.players[0].outcomes[1];
    profile->progress.players[0].outcomes[2] = preferences_record.players[0].outcomes[2];
    profile->progress.players[0].outcomes[3] = preferences_record.players[0].outcomes[3];
    profile->progress.players[0].outcomes[4] = preferences_record.players[0].outcomes[4];
    profile->progress.players[0].outcomes[5] = preferences_record.players[0].outcomes[5];
    profile->progress.players[0].interactions[0] = preferences_record.players[0].interactions[0];
    profile->progress.players[0].interactions[1] = preferences_record.players[0].interactions[1];
    profile->progress.players[1].outcomes[0] = preferences_record.players[1].outcomes[0];
    profile->progress.players[1].outcomes[1] = preferences_record.players[1].outcomes[1];
    profile->progress.players[1].outcomes[2] = preferences_record.players[1].outcomes[2];
    profile->progress.players[1].outcomes[3] = preferences_record.players[1].outcomes[3];
    profile->progress.players[1].outcomes[4] = preferences_record.players[1].outcomes[4];
    profile->progress.players[1].outcomes[5] = preferences_record.players[1].outcomes[5];
    profile->progress.players[1].interactions[0] = preferences_record.players[1].interactions[0];
    profile->progress.players[1].interactions[1] = preferences_record.players[1].interactions[1];
    profile->opponents[0].inventory_mask = preferences_record.opponents[0].inventory_mask;
    profile->opponents[0].selected_item = preferences_record.opponents[0].selected_item;
    profile->opponents[0].selected_amount = preferences_record.opponents[0].selected_amount;
    profile->opponents[0].packed_amounts = preferences_record.opponents[0].packed_amounts;
    profile->opponents[1].inventory_mask = preferences_record.opponents[1].inventory_mask;
    profile->opponents[1].selected_item = preferences_record.opponents[1].selected_item;
    profile->opponents[1].selected_amount = preferences_record.opponents[1].selected_amount;
    profile->opponents[1].packed_amounts = preferences_record.opponents[1].packed_amounts;
    profile->opponents[2].inventory_mask = preferences_record.opponents[2].inventory_mask;
    profile->opponents[2].selected_item = preferences_record.opponents[2].selected_item;
    profile->opponents[2].selected_amount = preferences_record.opponents[2].selected_amount;
    profile->opponents[2].packed_amounts = preferences_record.opponents[2].packed_amounts;
    profile->opponents[3].inventory_mask = preferences_record.opponents[3].inventory_mask;
    profile->opponents[3].selected_item = preferences_record.opponents[3].selected_item;
    profile->opponents[3].selected_amount = preferences_record.opponents[3].selected_amount;
    profile->opponents[3].packed_amounts = preferences_record.opponents[3].packed_amounts;
    profile->opponents[4].inventory_mask = preferences_record.opponents[4].inventory_mask;
    profile->opponents[4].selected_item = preferences_record.opponents[4].selected_item;
    profile->opponents[4].selected_amount = preferences_record.opponents[4].selected_amount;
    profile->opponents[4].packed_amounts = preferences_record.opponents[4].packed_amounts;
    profile->opponents[5].inventory_mask = preferences_record.opponents[5].inventory_mask;
    profile->opponents[5].selected_item = preferences_record.opponents[5].selected_item;
    profile->opponents[5].selected_amount = preferences_record.opponents[5].selected_amount;
    profile->opponents[5].packed_amounts = preferences_record.opponents[5].packed_amounts;
    profile->opponents[6].inventory_mask = preferences_record.opponents[6].inventory_mask;
    profile->opponents[6].selected_item = preferences_record.opponents[6].selected_item;
    profile->opponents[6].selected_amount = preferences_record.opponents[6].selected_amount;
    profile->opponents[6].packed_amounts = preferences_record.opponents[6].packed_amounts;
    profile->opponents[7].inventory_mask = preferences_record.opponents[7].inventory_mask;
    profile->opponents[7].selected_item = preferences_record.opponents[7].selected_item;
    profile->opponents[7].selected_amount = preferences_record.opponents[7].selected_amount;
    profile->opponents[7].packed_amounts = preferences_record.opponents[7].packed_amounts;
    profile->opponents[8].inventory_mask = preferences_record.opponents[8].inventory_mask;
    profile->opponents[8].selected_item = preferences_record.opponents[8].selected_item;
    profile->opponents[8].selected_amount = preferences_record.opponents[8].selected_amount;
    profile->opponents[8].packed_amounts = preferences_record.opponents[8].packed_amounts;
    profile->opponents[9].inventory_mask = preferences_record.opponents[9].inventory_mask;
    profile->opponents[9].selected_item = preferences_record.opponents[9].selected_item;
    profile->opponents[9].selected_amount = preferences_record.opponents[9].selected_amount;
    profile->opponents[9].packed_amounts = preferences_record.opponents[9].packed_amounts;
    profile->opponents[10].inventory_mask = preferences_record.opponents[10].inventory_mask;
    profile->opponents[10].selected_item = preferences_record.opponents[10].selected_item;
    profile->opponents[10].selected_amount = preferences_record.opponents[10].selected_amount;
    profile->opponents[10].packed_amounts = preferences_record.opponents[10].packed_amounts;
    profile->opponents[11].inventory_mask = preferences_record.opponents[11].inventory_mask;
    profile->opponents[11].selected_item = preferences_record.opponents[11].selected_item;
    profile->opponents[11].selected_amount = preferences_record.opponents[11].selected_amount;
    profile->opponents[11].packed_amounts = preferences_record.opponents[11].packed_amounts;
    profile->opponents[12].inventory_mask = preferences_record.opponents[12].inventory_mask;
    profile->opponents[12].selected_item = preferences_record.opponents[12].selected_item;
    profile->opponents[12].selected_amount = preferences_record.opponents[12].selected_amount;
    profile->opponents[12].packed_amounts = preferences_record.opponents[12].packed_amounts;
    profile->opponents[13].inventory_mask = preferences_record.opponents[13].inventory_mask;
    profile->opponents[13].selected_item = preferences_record.opponents[13].selected_item;
    profile->opponents[13].selected_amount = preferences_record.opponents[13].selected_amount;
    profile->opponents[13].packed_amounts = preferences_record.opponents[13].packed_amounts;
    profile->opponents[14].inventory_mask = preferences_record.opponents[14].inventory_mask;
    profile->opponents[14].selected_item = preferences_record.opponents[14].selected_item;
    profile->opponents[14].selected_amount = preferences_record.opponents[14].selected_amount;
    profile->opponents[14].packed_amounts = preferences_record.opponents[14].packed_amounts;
    profile->opponents[15].inventory_mask = preferences_record.opponents[15].inventory_mask;
    profile->opponents[15].selected_item = preferences_record.opponents[15].selected_item;
    profile->opponents[15].selected_amount = preferences_record.opponents[15].selected_amount;
    profile->opponents[15].packed_amounts = preferences_record.opponents[15].packed_amounts;
    profile->audio.music_enabled[0] = preferences_record.music_enabled[0];
    profile->audio.music_enabled[1] = preferences_record.music_enabled[1];
    profile->audio.music_enabled[2] = preferences_record.music_enabled[2];
    profile->audio.music_enabled[3] = preferences_record.music_enabled[3];
    profile->audio.music_enabled[4] = preferences_record.music_enabled[4];
    profile->audio.music_enabled[5] = preferences_record.music_enabled[5];
    profile->audio.music_enabled[6] = preferences_record.music_enabled[6];
    profile->audio.music_enabled[7] = preferences_record.music_enabled[7];
    profile->audio.music_enabled[8] = preferences_record.music_enabled[8];
    profile->audio.music_enabled[9] = preferences_record.music_enabled[9];
    profile->audio.music_enabled[10] = preferences_record.music_enabled[10];
    profile->audio.music_enabled[11] = preferences_record.music_enabled[11];
    profile->audio.music_enabled[12] = preferences_record.music_enabled[12];
    profile->audio.music_enabled[13] = preferences_record.music_enabled[13];
    profile->audio.music_enabled[14] = preferences_record.music_enabled[14];
    profile->audio.music_enabled[15] = preferences_record.music_enabled[15];
    profile->audio.music_enabled[16] = preferences_record.music_enabled[16];
    profile->audio.music_enabled[17] = preferences_record.music_enabled[17];
    profile->progress.reserved[0] = preferences_record.reserved[0];
    profile->progress.reserved[1] = preferences_record.reserved[1];
    profile->audio.levels[0] = preferences_record.levels[0];
    profile->audio.levels[1] = preferences_record.levels[1];
    profile->audio.levels[2] = preferences_record.levels[2];
    profile->audio.levels[3] = preferences_record.levels[3];
    profile->audio.levels[4] = preferences_record.levels[4];
    profile->audio.levels[5] = preferences_record.levels[5];
    profile->audio.levels[6] = preferences_record.levels[6];
    profile->progress.course_flags[0] = preferences_record.course_flags[0];
    profile->progress.course_flags[1] = preferences_record.course_flags[1];
    profile->progress.course_flags[2] = preferences_record.course_flags[2];
    profile->progress.course_flags[3] = preferences_record.course_flags[3];
    profile->progress.course_flags[4] = preferences_record.course_flags[4];
    profile->progress.course_flags[5] = preferences_record.course_flags[5];
    profile->progress.course_flags[6] = preferences_record.course_flags[6];
    profile->progress.course_flags[7] = preferences_record.course_flags[7];
    profile->progress.course_flags[8] = preferences_record.course_flags[8];
    profile->progress.course_flags[9] = preferences_record.course_flags[9];
    profile->progress.course_flags[10] = preferences_record.course_flags[10];
    profile->progress.course_flags[11] = preferences_record.course_flags[11];
    profile->progress.tour_flags[0] = preferences_record.tour_flags[0];
    profile->progress.tour_flags[1] = preferences_record.tour_flags[1];
    profile->progress.tour_flags[2] = preferences_record.tour_flags[2];
    profile->progress.tour_flags[3] = preferences_record.tour_flags[3];
}

static void profile_checksum(const uint8 *profile_bytes, uint32 slot_idx, uint32 *checksum_sum, uint32 *rolling_checksum)
{
    uint32 byte_idx, slot_weight;
    *checksum_sum = 0;
    *rolling_checksum = 0;
    for (byte_idx = 0; byte_idx < 476; ++byte_idx)
    {
        slot_weight = byte_idx * (slot_idx + 1);
        *checksum_sum += profile_bytes[byte_idx] + byte_idx + slot_weight;
        *rolling_checksum = 2u * (profile_bytes[byte_idx] ^ *rolling_checksum) + slot_weight;
    }
}

void save_profile_capture(SAVE_PROFILE *profile)
{
    memcpy(profile->players, player_profiles, sizeof(player_profiles));
    profile->options = game_options;
    profile->audio = audio_preferences;
    memcpy(profile->opponents, opponent_inventory, sizeof(opponent_inventory));
    profile->progress = game_progress;
}

void save_profile_encode(uint8 profile_bytes[SAVE_PROFILE_BYTES], const SAVE_PROFILE *profile, uint32 slot_idx)
{
    uint32 player_idx, checksum_sum, rolling_checksum;
    memset(profile_bytes, 0, SAVE_PROFILE_BYTES);
    for (player_idx = 0; player_idx < 6; ++player_idx)
    {
        player_encode(profile_bytes + 4 + 36 * player_idx, &profile->players[player_idx]);
    }
    preferences_encode(profile_bytes + 220, profile);
    profile_checksum(profile_bytes, slot_idx, &checksum_sum, &rolling_checksum);
    memcpy(profile_bytes + 476, &checksum_sum, sizeof(checksum_sum));
    memcpy(profile_bytes + 480, &rolling_checksum, sizeof(rolling_checksum));
}

void save_profile_encode_empty(uint8 profile_bytes[SAVE_PROFILE_BYTES], uint32 slot_idx)
{
    uint32 checksum_sum, rolling_checksum, empty_slot_state = 1;
    memset(profile_bytes, 0, SAVE_PROFILE_BYTES);
    memcpy(profile_bytes, &empty_slot_state, sizeof(empty_slot_state));
    profile_checksum(profile_bytes, slot_idx, &checksum_sum, &rolling_checksum);
    memcpy(profile_bytes + 476, &checksum_sum, sizeof(checksum_sum));
    memcpy(profile_bytes + 480, &rolling_checksum, sizeof(rolling_checksum));
}

int save_profile_state(const uint8 *profile_bytes, uint32 byte_count, uint32 slot_idx)
{
    uint32 slot_state, checksum_sum, rolling_checksum, stored_checksum_sum, stored_rolling_checksum;
    if (byte_count != SAVE_PROFILE_BYTES)
        return -1;
    memcpy(&slot_state, profile_bytes, sizeof(slot_state));
    if (slot_state > 1)
        return -1;
    profile_checksum(profile_bytes, slot_idx, &checksum_sum, &rolling_checksum);
    memcpy(&stored_checksum_sum, profile_bytes + 476, sizeof(stored_checksum_sum));
    memcpy(&stored_rolling_checksum, profile_bytes + 480, sizeof(stored_rolling_checksum));
    if (checksum_sum != stored_checksum_sum || rolling_checksum != stored_rolling_checksum)
        return -1;
    return slot_state;
}

int save_profile_decode(SAVE_PROFILE *profile, const uint8 *profile_bytes, uint32 byte_count, uint32 slot_idx)
{
    SAVE_PROFILE decoded_profile = {0};
    uint32 player_idx;
    if (save_profile_state(profile_bytes, byte_count, slot_idx) != 0)
        return 0;
    for (player_idx = 0; player_idx < 6; ++player_idx)
    {
        player_decode(&decoded_profile.players[player_idx], profile_bytes + 4 + 36 * player_idx);
    }
    preferences_decode(&decoded_profile, profile_bytes + 220);
    *profile = decoded_profile;
    return 1;
}

void save_leaderboards_encode(uint8 leaderboard_bytes[SAVE_LEADERBOARD_BYTES], const LEADERBOARD boards[9])
{
    uint32 board_idx, entry_idx, split_idx;
    memset(leaderboard_bytes, 0, SAVE_LEADERBOARD_BYTES);
    for (board_idx = 0; board_idx < 9; ++board_idx)
    {
        SAVE_LEADERBOARD_RECORD board_record = {0};
        for (split_idx = 0; split_idx < 4; ++split_idx)
        {
            board_record.split_ticks[split_idx] = boards[board_idx].split_ticks[split_idx];
        }
        for (entry_idx = 0; entry_idx < 8; ++entry_idx)
        {
            memcpy(board_record.entries[entry_idx].name, boards[board_idx].entries[entry_idx].name, 9);
            board_record.entries[entry_idx].ticks = boards[board_idx].entries[entry_idx].ticks;
            board_record.entries[entry_idx].rider = boards[board_idx].entries[entry_idx].rider;
            memcpy(board_record.entries[entry_idx].options, boards[board_idx].entries[entry_idx].options, 3);
        }
        memcpy(leaderboard_bytes + 176 * board_idx, &board_record, sizeof(board_record));
    }
}

int save_leaderboards_decode(LEADERBOARD boards[9], const uint8 *leaderboard_bytes, uint32 byte_count)
{
    uint32 board_idx, entry_idx, split_idx;
    if (byte_count != SAVE_LEADERBOARD_BYTES)
        return 0;
    for (board_idx = 0; board_idx < 9; ++board_idx)
    {
        SAVE_LEADERBOARD_RECORD board_record;
        memcpy(&board_record, leaderboard_bytes + 176 * board_idx, sizeof(board_record));
        for (split_idx = 0; split_idx < 4; ++split_idx)
        {
            boards[board_idx].split_ticks[split_idx] = board_record.split_ticks[split_idx];
        }
        for (entry_idx = 0; entry_idx < 8; ++entry_idx)
        {
            memcpy(boards[board_idx].entries[entry_idx].name, board_record.entries[entry_idx].name, 9);
            boards[board_idx].entries[entry_idx].ticks = board_record.entries[entry_idx].ticks;
            boards[board_idx].entries[entry_idx].rider = board_record.entries[entry_idx].rider;
            memcpy(boards[board_idx].entries[entry_idx].options, board_record.entries[entry_idx].options, 3);
        }
    }
    return 1;
}

void save_file_init(SAVE_FILE *file)
{
    file->has_records = 0;
    save_profile_encode_empty(file->profile, 0);
    memset(file->records, 0, SAVE_LEADERBOARD_BYTES);
}

sint32 save_file_read(SAVE_FILE *file)
{
    uint8 file_bytes[SAVE_FILE_BYTES];
    sint32 bytes_read = xport_load(file_bytes, SAVE_FILE_BYTES);
    if (bytes_read < 0)
        return -1;
    if (bytes_read == 0)
        return 0;
    if (bytes_read != SAVE_FILE_BYTES || file_bytes[0] > 1)
        return -1;
    file->has_records = file_bytes[0];
    memcpy(file->profile, file_bytes + 1, SAVE_PROFILE_BYTES);
    memcpy(file->records, file_bytes + 1 + SAVE_PROFILE_BYTES, SAVE_LEADERBOARD_BYTES);
    return 1;
}

sint32 save_file_write(const SAVE_FILE *file)
{
    uint8 file_bytes[SAVE_FILE_BYTES];
    if (file->has_records > 1)
        return -1;
    file_bytes[0] = file->has_records;
    memcpy(file_bytes + 1, file->profile, SAVE_PROFILE_BYTES);
    memcpy(file_bytes + 1 + SAVE_PROFILE_BYTES, file->records, SAVE_LEADERBOARD_BYTES);
    return xport_save(file_bytes, SAVE_FILE_BYTES) == 1 ? 1 : -1;
}

static int profile_indices_valid(const SAVE_PROFILE *profile)
{
    MENU_HEADER *menu;
    uint32 mode = (uint8)profile->options.mode;
    sint32 count;
    RESOURCE_ROOT **resource_slot = 0;
    RESOURCE_ROOT *resource;
    const RESOURCE_OPTION *options;
    uint32 mask;
    uint32 difficulty;
    uint32 index;
    if (profile->options.difficulty >= 6)
        return 0;
    for (index = 0; index < 6; ++index)
    {
        if (profile->players[index].rider >= PLAYER_RIDER_COUNT || profile->players[index].vehicle_type >= PLAYER_VEHICLE_TYPE_COUNT)
            return 0;
    }
    if (profile->options.active_player >= 6 || profile->options.player_count > 6 || profile->options.local_players > 2 || profile->options.course_id >= 96 || profile->options.track_index >= 32 || mode & 4 && mode != 36 && (profile->options.course_id < 56 || profile->options.course_id > 64) || profile->options.saved_menu >= 59)
        return 0;
    menu = menu_headers[profile->options.saved_menu];
    count = (sint16)menu->count;
    if (!menu->entries || count <= 0 || profile->options.return_entry >= 128 || profile->options.return_entry >= ((uint32)count))
        return 0;
    switch (profile->options.mode)
    {
        case 1:
            resource_slot = &resource_directory[14];
            break;

        case 4:
            resource_slot = &resource_directory[8];
            break;

        case 8:
            resource_slot = &resource_directory[22];
            break;

        case 16:

        case 24:
            resource_slot = &resource_directory[15];
            break;

        case 17:
            resource_slot = &resource_directory[18];
            break;

        case 32:
            resource_slot = &resource_directory[3];
            break;
    }

    if (resource_slot)
    {
        difficulty = profile->options.difficulty;
        if (!(profile->options.mode & 32) && difficulty != 0 && difficulty != 2 && difficulty != 4)
            difficulty = 0;
        mask = (difficulty < 6) ? (1u << difficulty) : 1;
        resource = *resource_slot;
        if (!resource)
            return 0;
        options = resource->options;
        count = (sint8)resource->count;
        if (!options || count <= 0)
            return 0;
        for (index = 0; index < ((uint32)count); ++index)
        {
            const RESOURCE_OPTION *option = options + ((sint32)index);
            if (option->mask & mask)
            {
                uint32 bit = option->value;
                const uint8 *completed = (option->kind == 8) ? profile->progress.tour_flags : profile->progress.course_flags;
                if (!(completed[bit >> 3] & 1u << (bit & 7)))
                    break;
            }
        }

        if (index == ((uint32)count))
            return 0;
    }
    return 1;
}

sint32 save_profile_load(void)
{
    SAVE_FILE file;
    SAVE_PROFILE profile;
    sint32 read_status = save_file_read(&file);
    if (read_status <= 0)
        return read_status;
    sint32 slot_state = save_profile_state(file.profile, SAVE_PROFILE_BYTES, 0);
    if (slot_state < 0)
        return -1;
    if (slot_state == 1)
        return 0;
    if (!save_profile_decode(&profile, file.profile, SAVE_PROFILE_BYTES, 0) || !profile_indices_valid(&profile))
        return -1;
    return save_profile_apply(&profile);
}

sint32 save_profile_store(void)
{
    SAVE_FILE file;
    SAVE_PROFILE profile;
    sint32 read_status = save_file_read(&file);
    if (read_status < 0)
        return -1;
    if (!read_status)
        save_file_init(&file);
    save_profile_capture(&profile);
    save_profile_encode(file.profile, &profile, 0);
    return save_file_write(&file);
}

static int record_names_valid(const LEADERBOARD boards[9])
{
    uint32 board, entry, character;
    for (board = 0; board < 9; ++board)
    {
        for (entry = 0; entry < 8; ++entry)
        {
            character = 0;
            while (character < 9 && boards[board].entries[entry].name[character])
            {
                ++character;
            }
            if (character == 9)
                return 0;
        }
    }
    return 1;
}

sint32 save_records_load(void)
{
    SAVE_FILE file;
    LEADERBOARD boards[9];
    sint32 read_status = save_file_read(&file);
    if (read_status <= 0)
        return read_status;
    if (!file.has_records)
        return 0;
    if (!save_leaderboards_decode(boards, file.records, SAVE_LEADERBOARD_BYTES) || !record_names_valid(boards))
        return -1;
    return save_leaderboards_apply(boards);
}

sint32 save_records_store(void)
{
    SAVE_FILE file;
    sint32 read_status;
    if (!record_names_valid(leaderboards))
        return -1;
    read_status = save_file_read(&file);
    if (read_status < 0)
        return -1;
    if (!read_status)
        save_file_init(&file);
    save_leaderboards_encode(file.records, leaderboards);
    file.has_records = 1;
    return save_file_write(&file);
}

/* RASHCDF 8006CE60 gameplay effects after validated profile decoding */
uint32 save_profile_apply(const SAVE_PROFILE *profile)
{
    RESOURCE_ROOT *resource;
    uint32 argument;
    uint32 index;
    SESSION_STATE *state;
    MENU_HEADER *menu;
    memcpy(player_profiles, profile->players, sizeof(player_profiles));
    game_options = profile->options;
    audio_preferences = profile->audio;
    memcpy(opponent_inventory, profile->opponents, sizeof(opponent_inventory));
    game_progress = profile->progress;
    switch (game_options.mode)
    {
        case 1:
            resource = resource_directory[14];
            argument = ((sint8)game_options.track_index);
            break;

        case 8:
            resource_choice_select_value(resource_directory[22], ((sint8)game_options.course_id));
            resource = resource_directory[23];
            argument = ((sint8)player_profiles[0].rider);
            break;

        default:
            resource_choice_select_value(resource_directory[3], ((sint8)game_options.course_id));
            resource = *(player_profiles[0].vehicle_type ? (&resource_directory[5]) : (&resource_directory[4]));
            argument = ((sint8)player_profiles[0].rider);
            break;
    }

    resource_choice_select_value(resource, argument);
    audio_voices_set_mono(audio_preferences.sound_mode == 0);
    for (index = 0; index < 18; ++index)
    {
        music_track_enable(index, ((sint8)audio_preferences.music_enabled[index]));
    }

    if (!audio_preferences.music_enabled[menu_music_state.selected_track])
    {
        index = 0;
        while (index < 18 && audio_preferences.music_enabled[index])
        {
            ++index;
        }

        if (index < 18)
        {
            menu_music_state.selected_track = (uint8)index;
            if (menu_music_state.resource_active)
                frontend_audio_play(index);
        }
    }
    for (index = 0; index < 7; ++index)
    {
        audio_levels_set(index, audio_preferences.levels[index]);
    }

    state = cur_session;
    state->race_mode = ((uint8)game_options.mode);
    state = cur_session;
    state->player_count = ((sint8)game_options.local_players);
    state->course_id = ((sint8)game_options.course_id);
    state->difficulty = ((sint8)game_options.difficulty);
    state->difficulty_setting = ((uint16)state->difficulty);
    state->rider[0] = ((sint8)player_profiles[0].rider);
    menu = menu_headers[(uint32)(sint32)((sint8)game_options.saved_menu)];
    menu->selected = ((sint8)game_options.return_entry);
    menu_selection_state.next_id = ((sint8)game_options.saved_menu);
    return 1;
}

/* RASHCDF 8006D10C record-load effects preserve descending player order */
uint32 save_leaderboards_apply(const LEADERBOARD boards[9])
{
    uint32 index;
    memcpy(leaderboards, boards, sizeof(leaderboards));
    for (index = 6; index != 0; --index)
    {
        player_profiles[index - 1].result_ticks = 0x7FFFFFFF;
    }
    game_options.records_loaded = 1;
    return 2;
}

int menu_save_action(uint32 destination)
{
    sint32 write_status;
    uint32 action_succeeded;
    switch (destination)
    {
        case 43:
            action_succeeded = save_profile_load() == 1;
            break;
        case 44:
            action_succeeded = save_records_load() == 2;
            break;
        case 45:
        case 46:
            write_status = destination == 45 ? save_profile_store() : save_records_store();
            action_succeeded = write_status == 1;
            if (action_succeeded)
                game_options.option_latch = 0;
            break;
        default:
            return 0;
    }
    frontend_audio_play_effect(action_succeeded ? 2 : 4);
    return 1;
}

LEADERBOARD leaderboards[9];
const LEADERBOARD leaderboard_defaults[9] = {
    {{10100, 19265, 28430, 37408},
     {
         {"Draco", 37408, 0, {1, 1, 1}},
         {"Draco", 37857, 0, {1, 1, 1}},
         {"Helmut", 38771, 9, {1, 1, 1}},
         {"Zed", 40183, 3, {1, 1, 1}},
         {"Vespachi", 42147, 12, {1, 1, 1}},
         {"Love Ewe", 44737, 3, {1, 1, 1}},
         {"Natasha", 48056, 9, {1, 1, 1}},
         {"Natasha", 52241, 9, {1, 1, 1}},
     }},
    {{10876, 20746, 30615, 40283},
     {
         {"Helmut", 40283, 9, {1, 1, 1}},
         {"Natasha", 40766, 9, {1, 1, 1}},
         {"Flyboy", 41751, 3, {1, 1, 1}},
         {"Natasha", 43272, 9, {1, 1, 1}},
         {"Aldente", 45387, 12, {1, 1, 1}},
         {"Cletus", 48176, 0, {1, 1, 1}},
         {"Ivan", 51750, 9, {1, 1, 1}},
         {"Crip", 56257, 3, {1, 1, 1}},
     }},
    {{10021, 19115, 28208, 37116},
     {
         {"Draco", 37116, 0, {1, 1, 1}},
         {"Kransel", 37561, 12, {1, 1, 1}},
         {"Ezekiel", 38468, 3, {1, 1, 1}},
         {"A to Z", 39870, 9, {1, 1, 1}},
         {"N3M3515", 41818, 0, {1, 1, 1}},
         {"Crip", 44388, 3, {1, 1, 1}},
         {"Kemist", 47682, 0, {1, 1, 1}},
         {"Kemist", 51834, 0, {1, 1, 1}},
     }},
    {{15893, 30314, 44735, 58862},
     {
         {"Draco", 58862, 4, {1, 1, 1}},
         {"Draco", 59568, 1, {1, 1, 1}},
         {"Helmut", 61007, 10, {1, 1, 1}},
         {"Trix", 63229, 13, {1, 1, 1}},
         {"Gorilla", 66319, 1, {1, 1, 1}},
         {"Hannibal", 70395, 1, {1, 1, 1}},
         {"Natasha", 75618, 13, {1, 1, 1}},
         {"DaNiel", 82203, 4, {1, 1, 1}},
     }},
    {{16410, 31300, 46190, 60776},
     {
         {"Helmut", 60776, 10, {1, 1, 1}},
         {"Draco", 61505, 1, {1, 1, 1}},
         {"Reddy", 62990, 13, {1, 1, 1}},
         {"Hannibal", 65285, 10, {1, 1, 1}},
         {"Mongo", 68476, 4, {1, 1, 1}},
         {"Ivan", 72684, 10, {1, 1, 1}},
         {"Crumb", 78077, 13, {1, 1, 1}},
         {"Mongo", 84876, 4, {1, 1, 1}},
     }},
    {{15739, 30020, 44301, 58291},
     {
         {"Helmut", 58291, 10, {1, 1, 1}},
         {"Draco", 58991, 1, {1, 1, 1}},
         {"Hannibal", 60415, 10, {1, 1, 1}},
         {"Knucklz", 62616, 4, {1, 1, 1}},
         {"Helmut", 65676, 10, {1, 1, 1}},
         {"Chianti", 69712, 4, {1, 1, 1}},
         {"Natasha", 74885, 13, {1, 1, 1}},
         {"Aldente", 81406, 13, {1, 1, 1}},
     }},
    {{17516, 33410, 49304, 64873},
     {
         {"Draco", 64873, 2, {1, 1, 1}},
         {"Helmut", 65652, 11, {1, 1, 1}},
         {"Sensei", 67237, 5, {1, 1, 1}},
         {"Huang", 69686, 14, {1, 1, 1}},
         {"Natasha", 73092, 11, {1, 1, 1}},
         {"Scooter", 77584, 14, {1, 1, 1}},
         {"Aldente", 83340, 11, {1, 1, 1}},
         {"Ivan", 90598, 11, {1, 1, 1}},
     }},
    {{19188, 36599, 54009, 71065},
     {
         {"Helmut", 71065, 11, {1, 1, 1}},
         {"ZK625", 71918, 14, {1, 1, 1}},
         {"Draco", 73654, 2, {1, 1, 1}},
         {"Sergio", 76338, 11, {1, 1, 1}},
         {"Sergio", 80068, 11, {1, 1, 1}},
         {"Hannibal", 84989, 5, {1, 1, 1}},
         {"Mr. Po", 91295, 20, {1, 1, 1}},
         {"Ivan", 99245, 11, {1, 1, 1}},
     }},
    {{19436, 37072, 54708, 71984},
     {
         {"Draco", 71984, 2, {1, 1, 1}},
         {"Helmut", 72848, 11, {1, 1, 1}},
         {"Helmut", 74607, 11, {1, 1, 1}},
         {"Hannibal", 77325, 5, {1, 1, 1}},
         {"Tiny", 81104, 11, {1, 1, 1}},
         {"Natasha", 86088, 14, {1, 1, 1}},
         {"Zed", 92476, 5, {1, 1, 1}},
         {"Gator", 100529, 2, {1, 1, 1}},
     }},
};

uint32 leaderboard_qualifies(sint32 track, sint32 ticks)
{
    FUNCTION_MARKER(0x8007E7BC, "RASHCDF.BIN");
    return ticks < (sint32)leaderboards[(uint32)track - 56].entries[7].ticks;
}
