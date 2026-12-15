#ifndef RESOURCE_IO_H
#define RESOURCE_IO_H

#include <stdio.h>
#include <stddef.h>

#include "xport.h"
#include "common.h"

enum
{
    DATA_DEVICE_COUNT = 4
};

enum
{
    DATA_FILE_COUNT = 16
};

/* Resident file routing controls; device dispatch uses only the original count */
typedef struct DATA_FILE_SERVICE
{
    uint32 default_device, trace_enabled, device_count;
} DATA_FILE_SERVICE;

extern DATA_FILE_SERVICE data_file_service;
uint32 data_file_service_init(uint32 device_count);
uint32 data_file_reset_service(void);
uint32 data_file_open_device(const char *path, uint32 device);

typedef uint32 (*DATA_FILE_COMPLETION)(void);

typedef struct DATA_FILE
{
    uint32 flags;
    uint32 pos;
    uint32 size;
    FILE *file;
} DATA_FILE;

extern DATA_FILE data_files[DATA_FILE_COUNT];
void data_file_clear_stream_status(uint32 index);

int data_files_init(void);

uint32 data_file_open(const char *path);
uint32 data_file_load_heap(const char *path, uint8 **buffer_out, HEAP_BLOCK **reservation_out);
uint32 data_file_read_path(const char *path, uint32 device, void *buffer);
uint32 data_file_close(uint32 index);
uint32 data_file_read(uint32 file_idx, void *destination, uint32 byte_count);
uint32 data_file_read_bytes(uint32 index, void *buffer, uint32 count);

uint32 data_file_size(uint32 file_idx);

uint32 data_file_read_request(uint32 index, void *buffer, uint32 count, DATA_FILE_COMPLETION callback);

uint32 data_file_close_handle(uint32 index);
uint32 data_file_finish_init(void);
uint32 data_file_seek_handle(uint32 index, uint32 offset, uint32 mode);

uint32 data_file_get_size(uint32 index);
uint32 data_file_open_default(const char *path);

uint32 data_file_close_result(uint32 index);

uint32 data_file_read_count(uint32 index, uint32 count, void *buffer);

uint32 data_file_open_asset(const char *name);

typedef void (*READ_JOB_CALLBACK)(uint32 cache_idx, uint32 kind, uint32 token);

typedef struct READ_JOB
{
    uint32 kind;
    uint32 handle;
    uint32 offset;
    uint32 cache_idx;
    /* Borrow the destination until completion or cancellation */
    void *buffer;
    uint32 token;
    READ_JOB_CALLBACK callback;
    uint32 size;
} READ_JOB;

typedef struct READ_JOB_STATE
{
    READ_JOB jobs[50];
    READ_JOB *active;
    uint32 busy;
    uint32 write_idx;
    uint32 read_idx;
    uint32 count;
    uint32 raw_count;
    uint32 initialized;
    uint32 start_tick;
    uint32 read_pending;
    uint32 completed_count;
    uint32 started_count;
} READ_JOB_STATE;

extern READ_JOB_STATE read_job_state;
void read_jobs_reset(void);

void read_job_complete_resource(uint32 unused_cache_idx, uint32 unused_kind, uint32 asset_idx);

void read_job_complete_music(uint32 unused_cache_idx, uint32 unused_kind, uint32 unused_token);

uint32 read_jobs_init(void);

uint32 read_jobs_shutdown(uint32 mode);

uint32 read_jobs_abort(uint32 mode);

uint32 read_jobs_wait(uint32 mode);

uint32 read_jobs_raw_count(void);

uint32 read_jobs_enqueue(const READ_JOB *record);

uint32 read_jobs_watchdog(void);

/* Four serialized route ranges precede each streamed scene model */
#pragma pack(push, 1)

typedef struct RESOURCE_STREAM_ROUTE_RANGE
{
    uint32 route_id_le, first_le, last_le;
} RESOURCE_STREAM_ROUTE_RANGE;

#pragma pack(pop)

typedef char resource_stream_route_range_size[(sizeof(RESOURCE_STREAM_ROUTE_RANGE) == 12) ? 1 : -1];
typedef char resource_stream_route_range_offsets[(offsetof(RESOURCE_STREAM_ROUTE_RANGE, first_le) == 4 && offsetof(RESOURCE_STREAM_ROUTE_RANGE, last_le) == 8) ? 1 : -1];
#if defined(_MSC_VER)
typedef char resource_stream_route_range_alignment[__alignof(RESOURCE_STREAM_ROUTE_RANGE) == 1 ? 1 : -1];
#else
typedef char resource_stream_route_range_alignment[__alignof__(RESOURCE_STREAM_ROUTE_RANGE) == 1 ? 1 : -1];
#endif

typedef struct RESOURCE_STREAM
{
    uint32 handle;
    uint32 position;
    uint32 kind;
    uint32 origin;
    uint32 limit;
    uint32 flags;
} RESOURCE_STREAM;

enum
{
    MUSIC_TRACK_COUNT = 18
};

typedef struct MUSIC_QUEUE_ENTRY
{
    uint32 cache_idx;
    /* Borrow the cache block until its stream completion releases the slot */
    uint8 *payload;
} MUSIC_QUEUE_ENTRY;

typedef struct MUSIC_QUEUE
{
    MUSIC_QUEUE_ENTRY entries[30];
    volatile uint32 write_idx;
    volatile uint32 read_idx;
    volatile uint32 count;
} MUSIC_QUEUE;

typedef struct MUSIC_PLAYBACK
{
    uint32 handles[2];
    uint32 slot_empty;
    volatile uint32 mode;
    uint32 track_end;
    uint32 active_slot;
    uint32 refill_requested;
    uint32 track_idx;
    uint32 preload_left;
    uint32 file_switch_distance;
    volatile uint32 queue_guarded;
    uint32 track_flags[MUSIC_TRACK_COUNT];
    MUSIC_QUEUE queue;
} MUSIC_PLAYBACK;

typedef struct RESOURCE_STREAM_STATE
{
    RESOURCE_STREAM effects;
    RESOURCE_STREAM music;
    RESOURCE_STREAM alternate_music;
    MUSIC_PLAYBACK playback;
} RESOURCE_STREAM_STATE;

extern RESOURCE_STREAM_STATE resource_stream_state;
void resource_streams_reset(void);

uint32 resource_stream_open_range(RESOURCE_STREAM *address, uint32 handle, uint32 offset, uint32 size);

uint32 resource_stream_dispatch(RESOURCE_STREAM *stream, uint32 requested_count, uint32 duplicate, uint32 options);

uint32 resource_stream_position(const RESOURCE_STREAM *record);

uint32 resource_stream_seek(RESOURCE_STREAM *record, uint32 offset);

uint32 resource_stream_is_end(RESOURCE_STREAM *record);

uint32 resource_streams_close_race(void);

#endif
