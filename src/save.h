#ifndef SAVE_H
#define SAVE_H

#include "xport.h"
#include "audio.h"
#include "session.h"

typedef struct LEADERBOARD_ENTRY
{
    char name[9];
    uint32 ticks;
    uint8 rider, options[3];
} LEADERBOARD_ENTRY;

typedef struct LEADERBOARD
{
    uint32 split_ticks[4];
    LEADERBOARD_ENTRY entries[8];
} LEADERBOARD;

extern LEADERBOARD leaderboards[9];
extern const LEADERBOARD leaderboard_defaults[9];
uint32 leaderboard_qualifies(sint32 track, sint32 ticks);

enum
{
    SAVE_PROFILE_BYTES = 484,
    SAVE_LEADERBOARD_BYTES = 1584
};

typedef struct SAVE_PROFILE
{
    PLAYER_PROFILE players[6];
    GAME_OPTIONS options;
    AUDIO_PREFERENCES audio;
    ITEM_INVENTORY opponents[16];
    GAME_PROGRESS progress;
} SAVE_PROFILE;

void save_profile_capture(SAVE_PROFILE *profile);
void save_profile_encode(uint8 profile_bytes[SAVE_PROFILE_BYTES], const SAVE_PROFILE *profile, uint32 slot_idx);
void save_profile_encode_empty(uint8 profile_bytes[SAVE_PROFILE_BYTES], uint32 slot_idx);
/* Returns original state 0 or 1, or -1 for invalid data */
int save_profile_state(const uint8 *profile_bytes, uint32 byte_count, uint32 slot_idx);
/* Decode stages raw fields; validate gameplay domains before applying them */
int save_profile_decode(SAVE_PROFILE *profile, const uint8 *profile_bytes, uint32 byte_count, uint32 slot_idx);
void save_leaderboards_encode(uint8 leaderboard_bytes[SAVE_LEADERBOARD_BYTES], const LEADERBOARD boards[9]);
int save_leaderboards_decode(LEADERBOARD boards[9], const uint8 *leaderboard_bytes, uint32 byte_count);

enum
{
    SAVE_FILE_BYTES = 1 + SAVE_PROFILE_BYTES + SAVE_LEADERBOARD_BYTES
};

typedef struct SAVE_FILE
{
    uint8 has_records;
    uint8 profile[SAVE_PROFILE_BYTES];
    uint8 records[SAVE_LEADERBOARD_BYTES];
} SAVE_FILE;

/* Raw components stay staged until the requested component passes validation */
void save_file_init(SAVE_FILE *file);
sint32 save_file_read(SAVE_FILE *file);
sint32 save_file_write(const SAVE_FILE *file);

/* Load returns original result 1, absent/empty 0, or invalid/storage failure -1 */
sint32 save_profile_load(void);
/* Returns 1 only after completed storage, or -1 on failure */
sint32 save_profile_store(void);

/* Load returns original result 2, absent 0, or invalid/storage failure -1 */
sint32 save_records_load(void);
/* Store returns 1 only after completed storage, or -1 on failure */
sint32 save_records_store(void);

/* Publish only after the caller validates decoded gameplay domains */
uint32 save_profile_apply(const SAVE_PROFILE *profile);
uint32 save_leaderboards_apply(const LEADERBOARD boards[9]);

/* Returns 1 for a handled direct save action, or 0 for another destination */
int menu_save_action(uint32 destination);

#endif
