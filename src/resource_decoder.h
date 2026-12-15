#ifndef RESOURCE_DECODER_H
#define RESOURCE_DECODER_H

#include "xport.h"
#include "common.h"

/* Native tables leave unused code slots unwritten */
typedef struct RESOURCE_VLC_LONG_TABLE
{
    uint8 lengths[8192];
    uint16 values[8192];
} RESOURCE_VLC_LONG_TABLE;

typedef struct RESOURCE_VLC_SHORT_TABLE
{
    uint8 lengths[512];
    uint16 values[512];
} RESOURCE_VLC_SHORT_TABLE;

typedef char resource_vlc_table_sizes[(sizeof(RESOURCE_VLC_LONG_TABLE) == 0x6000u && sizeof(RESOURCE_VLC_SHORT_TABLE) == 0x600u) ? 1 : -1];

/* Heap reservations are budget metadata; active pointers borrow live tables */
typedef struct RESOURCE_VLC_STATE
{
    HEAP_BLOCK *long_reservation, *short_reservation;
    uint32 enabled;
    RESOURCE_VLC_LONG_TABLE *long_table;
    RESOURCE_VLC_SHORT_TABLE *short_table;
    RESOURCE_VLC_LONG_TABLE *active_long;
    RESOURCE_VLC_SHORT_TABLE *active_short;
} RESOURCE_VLC_STATE;

extern RESOURCE_VLC_STATE resource_vlc_state;
uint32 resource_vlc_init(void);
uint32 resource_vlc_close(void);
void resource_vlc_configure(const uint8 *values);

/* Decode borrowed little-endian data into a word-aligned destination */
uint32 resource_vlc_decode(const uint8 *input, uint32 input_bytes, uint8 *output, uint32 output_bytes);

extern const uint8 ea_vlc_codes[896];
extern const uint8 ea_vlc_default_values[448];

typedef struct EA_VLC_TABLE
{
    uint8 long_lengths[8192], short_lengths[512];
    uint16 long_values[8192], short_values[512];
} EA_VLC_TABLE;

int ea_vlc_build(EA_VLC_TABLE *table, const uint8 *values, uint32 bytes);
int ea_vlc_decode(const EA_VLC_TABLE *table, const uint8 *input, uint32 bytes, uint32 *output, uint32 capacity);

#endif
