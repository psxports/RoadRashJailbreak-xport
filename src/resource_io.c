#include <stdlib.h>
#include <string.h>
#include <limits.h>

#include "resource_io.h"
#include "common.h"
#include "xport.h"
#include "psx_spu.h"
#include "psx.h"
#include "xport_trace.h"
#include "camera.h"
#include "effects.h"
#include "audio_stream.h"
#include "resource_stream.h"
#include "scene_resources.h"
#include "runtime.h"
#include "menu_assets.h"
#include "session.h"
#include "actors.h"
#include "audio.h"

static uint32 read_with_completion(uint32 index, uint32 count, void *buffer, DATA_FILE_COMPLETION callback);
static uint32 open_alternate(const char *path);
static uint32 allocate_and_read(const char *path, uint8 **data_out, HEAP_BLOCK **reservation_out);

typedef struct DATA_INDEX_ENTRY
{
    char path[256];
} DATA_INDEX_ENTRY;

DATA_FILE_SERVICE data_file_service;
DATA_FILE data_files[DATA_FILE_COUNT];
static DATA_INDEX_ENTRY *entries;
static uintptr entry_count;

uint32 data_file_reset_service(void)
{
    uint32 result;
    FUNCTION_MARKER(0x80023438, "SLUS_010.53");
    CdReadyCallback(NULL);
    result = data_file_service_init(DATA_DEVICE_COUNT);
    if (((sint32)result) < 0)
        result = (uint32)DEBUG_PRINTF("Error; on File_Init.\n");
    data_file_service.default_device = 0;
    return result;
}

static int load_index(void)
{
    FILE *file;
    DATA_INDEX_ENTRY *loaded;
    uintptr size, count, i;
    uint8 record[264];
    if (entries)
        return 1;
    if (!xport_file_size("DATA/rrj-files.idx", &size) || !size || size % sizeof(record))
        return 0;
    file = xport_fopen("DATA/rrj-files.idx", "rb");
    if (!file)
        return 0;
    count = size / sizeof(record);
    loaded = malloc(count * sizeof(*loaded));
    if (!loaded)
    {
        fclose(file);
        return 0;
    }
    for (i = 0; i < count; ++i)
    {
        if (xport_fread(record, 1, sizeof(record), file) != sizeof(record))
        {
            free(loaded);
            fclose(file);
            return 0;
        }
        memcpy(loaded[i].path, record + 8, sizeof(loaded[i].path));
    }
    fclose(file);
    entries = loaded;
    entry_count = count;
    return 1;
}

static int path_equal(const char *left, const char *right)
{
    while (*left && *right)
    {
        unsigned a = (unsigned char)*left++, b = (unsigned char)*right++;
        if (a >= 'a' && a <= 'z')
            a -= 'a' - 'A';
        if (b >= 'a' && b <= 'z')
            b -= 'a' - 'A';
        if (a != b)
            return 0;
    }
    return *left == *right;
}

static const char *data_path(const char *path)
{
    char normalized[256];
    const char *colon;
    uintptr length = 0, i;
    if (!path || !load_index())
        return NULL;
    colon = strchr(path, ':');
    if (colon)
        path = colon + 1;
    while (*path == '/' || *path == '\\')
    {
        ++path;
    }
    while (*path && *path != ';')
    {
        if (length + 1 >= sizeof(normalized))
            return NULL;
        normalized[length++] = *path == '\\' ? '/' : *path;
        ++path;
    }
    normalized[length] = 0;
    for (i = 0; i < entry_count; ++i)
    {
        if (path_equal(entries[i].path, normalized) || path_equal(entries[i].path + 5, normalized))
            return entries[i].path;
    }
    return NULL;
}

static void data_files_reset(void)
{
    unsigned i;
    for (i = 0; i < DATA_FILE_COUNT; ++i)
    {
        data_files[i].flags = 0;
    }
    for (i = 0; i < DATA_FILE_COUNT; ++i)
    {
        if (data_files[i].file)
            fclose(data_files[i].file);
        data_files[i].file = NULL;
    }
}

int data_files_init(void)
{
    data_files_reset();
    memset(data_files, 0, sizeof(data_files));
    return load_index();
}

uint32 data_file_open(const char *path)
{
    const char *resolved_path = data_path(path);
    FILE *host_file;
    uintptr file_size;
    uint32 file_idx;
    DATA_FILE *slot;
    if (!resolved_path || !xport_file_size(resolved_path, &file_size) || file_size > INT32_MAX)
        return UINT32_MAX;
    for (file_idx = 0; file_idx < DATA_FILE_COUNT; ++file_idx)
    {
        if (!data_files[file_idx].flags)
            break;
    }
    if (file_idx == DATA_FILE_COUNT || !(host_file = xport_fopen(resolved_path, "rb")))
        return UINT32_MAX;
    if (data_files[file_idx].file)
        fclose(data_files[file_idx].file);
    data_files[file_idx].file = host_file;
    slot = &data_files[file_idx];
    slot->pos = 0;
    slot->size = (uint32)file_size;
    slot->flags = 1;
    return file_idx;
}

uint32 data_file_close(uint32 index)
{
    int close_status = 0;
    if (index >= DATA_FILE_COUNT || !(data_files[index].flags & 1))
        return 0;
    if (data_files[index].file)
        close_status = fclose(data_files[index].file);
    data_files[index].file = NULL;
    data_files[index].flags = 0;
    return close_status ? UINT32_MAX : 0;
}

uint32 data_file_read(uint32 file_idx, void *destination, uint32 byte_count)
{
    DATA_FILE *file;
    uint32 file_pos, file_size, bytes_read;
    if (file_idx >= DATA_FILE_COUNT || byte_count && !destination)
        return UINT32_MAX;
    file = &data_files[file_idx];
    if (!(file->flags & 1))
        return UINT32_MAX;
    file_pos = file->pos;
    file_size = file->size;
    if (file_pos > file_size || file_pos > INT32_MAX)
        return UINT32_MAX;
    if (byte_count > file_size - file_pos)
        byte_count = file_size - file_pos;
    if (!byte_count)
    {
        if (file_pos == file_size)
            file->flags |= 2;
        return 0;
    }
    if (!data_files[file_idx].file || fseek(data_files[file_idx].file, (long)file_pos, SEEK_SET))
        return UINT32_MAX;
    bytes_read = (uint32)xport_fread(destination, 1, byte_count, data_files[file_idx].file);
    file->pos = file_pos + bytes_read;
    file->flags = file->flags & ~2 | (file_pos + bytes_read == file_size ? 2 : 0);
    return bytes_read;
}

void data_file_clear_stream_status(uint32 index)
{
    XASSERT(index < DATA_FILE_COUNT || index == UINT32_MAX);
    if (index >= DATA_FILE_COUNT)
        return;
    /* Preserve the five live file-metadata aliases; reserved cells have no readers */
    switch (index)
    {
        case 8:
            data_files[0].flags &= ~0x100;
            break;
        case 10:
            data_files[2].pos &= ~0x100;
            break;
        case 11:
            data_files[3].size &= ~0x100;
            break;
        case 13:
            data_files[6].flags &= ~0x100;
            break;
        case 15:
            data_files[8].pos &= ~0x100;
            break;
    }
}

uint32 data_file_size(uint32 file_idx)
{
    XASSERT(file_idx < DATA_FILE_COUNT || file_idx == UINT32_MAX);
    if (file_idx >= DATA_FILE_COUNT)
        return UINT32_MAX;
    DATA_FILE *file = &data_files[file_idx];
    FUNCTION_MARKER(0x80014DE0, "SLUS_010.53");
    if (file->flags & 1)
        return file->size;
    if ((data_file_service.trace_enabled))
        DEBUG_PRINTF("PSXFILE_Filesize(): handle %ld not open\n", (long)((sint32)(uint32)(file_idx)));
    return 0xFFFFFFFF;
}

static void update_eof(uint32 file_idx)
{
    XASSERT(file_idx < DATA_FILE_COUNT);
    if (file_idx >= DATA_FILE_COUNT)
        return;
    DATA_FILE *file = &data_files[file_idx];
    uint32 flags = file->flags;
    uint32 is_open = flags & 1;
    FUNCTION_MARKER(0x8001508C, "SLUS_010.53");
    if (is_open)
    {
        file->flags = (((sint32)file->pos) < ((sint32)file->size) ? flags & ~2u : flags | 2);
    }
    return;
}

static uint32 seek(uint32 file_idx, uint32 offset, uint32 seek_mode)
{
    XASSERT(file_idx < DATA_FILE_COUNT || file_idx == UINT32_MAX);
    if (file_idx >= DATA_FILE_COUNT)
        return UINT32_MAX;
    DATA_FILE *file = &data_files[file_idx];
    uint32 seek_position;
    uint32 file_end_delta;
    FUNCTION_MARKER(0x80014E5C, "SLUS_010.53");
    if (!(file->flags & 1))
        return 0xFFFFFFFF;
    if (seek_mode == 1)
        seek_position = file->pos + offset;
    else if (((sint32)seek_mode) >= 2 && seek_mode == 2)
        seek_position = file->size + offset;
    else
        seek_position = offset;
    seek_position &= ~(((sint32)seek_position) >> 31);
    file_end_delta = file->size - seek_position;
    seek_position += ((sint32)file_end_delta) >> 31 & file_end_delta;
    file->pos = seek_position;
    update_eof(file_idx);
    return seek_position;
}

static uint32 tell(uint32 file_idx)
{
    XASSERT(file_idx < DATA_FILE_COUNT || file_idx == UINT32_MAX);
    if (file_idx >= DATA_FILE_COUNT)
        return UINT32_MAX;
    DATA_FILE *file = &data_files[file_idx];
    FUNCTION_MARKER(0x80014F98, "SLUS_010.53");
    return (file->flags & 1) ? file->pos : 0xFFFFFFFF;
}

uint32 data_file_read_request(uint32 index, void *buffer, uint32 count, DATA_FILE_COMPLETION callback)
{
    FUNCTION_MARKER(0x80014894, "SLUS_010.53");
    return read_with_completion(index, count, buffer, callback);
}

static uint32 read_with_completion(uint32 index, uint32 count, void *buffer, DATA_FILE_COMPLETION callback)
{
    FUNCTION_MARKER(0x80014D18, "SLUS_010.53");
    uint32 read = data_file_read(index, buffer, count);
    if (read != UINT32_MAX)
    {
        if (callback)
            callback();
    }
    return read;
}

uint32 data_file_read_bytes(uint32 index, void *buffer, uint32 count)
{
    uint32 copied = 0;
    uint32 position;
    uint32 prefix;
    FUNCTION_MARKER(0x80014780, "SLUS_010.53");
    position = tell(index);
    prefix = position & 0x7FF;
    if (prefix)
    {
        HEAP_BLOCK *reservation;
        uint32 fetched, available;
        uint8 *sector_buffer;
        copied = 2048 - prefix;
        if (((sint32)count) < ((sint32)copied))
            copied = count;
        reservation = heap_alloc(2048, 0);
        XASSERT(reservation != 0);
        if (!reservation)
            return UINT32_MAX;
        sector_buffer = malloc(2048);
        XASSERT(sector_buffer);

        seek(index, position & 0xFFFFF800, 0);
        fetched = ((sint32)(prefix + count)) < 2049 ? prefix + count : 2048;
        XASSERT(copied <= 2048u - prefix && fetched <= 2048u);
        if (copied > 2048 - prefix || fetched > 2048)
        {
            heap_release(reservation);
            free(sector_buffer);
            return UINT32_MAX;
        }
        fetched = data_file_read_count(index, fetched, sector_buffer);
        if (((sint32)fetched) >= 0)
        {
            available = fetched > prefix ? fetched - prefix : 0;
            if (copied > available)
                copied = available;
            memory_copy_bytes(buffer, sector_buffer + prefix, copied);
        }
        heap_release(reservation);
        free(sector_buffer);
        if ((sint32)fetched < 0)
            return fetched;
        if (((sint32)copied) >= ((sint32)count) || fetched < 2048)
            return copied;
    }
    return copied + data_file_read_count(index, count - copied, (uint8 *)buffer + copied);
}

uint32 data_file_open_device(const char *path, uint32 device)
{
    FUNCTION_MARKER(0x8001458C, "SLUS_010.53");
    if (((sint32)device) < 0 || ((sint32)device) >= ((sint32)data_file_service.device_count))
        return 0xFFFFFFF8;
    if (device == data_file_service.default_device)
        return data_file_open_default(path);
    return open_alternate(path);
}

uint32 data_file_close_handle(uint32 index)
{
    FUNCTION_MARKER(0x8001460C, "SLUS_010.53");
    data_file_close_result(index);
    return 0;
}

uint32 data_file_finish_init(void)
{
    FUNCTION_MARKER(0x8001462C, "SLUS_010.53");
    return 0;
}

uint32 data_file_seek_handle(uint32 index, uint32 offset, uint32 mode)
{
    FUNCTION_MARKER(0x80014634, "SLUS_010.53");
    return seek(index, offset, mode);
}

uint32 data_file_load_heap(const char *path, uint8 **buffer_out, HEAP_BLOCK **reservation_out)
{
    FUNCTION_MARKER(0x80014654, "SLUS_010.53");
    return allocate_and_read(path, buffer_out, reservation_out);
}

uint32 data_file_read_path(const char *path, uint32 device, void *buffer)
{
    uint32 index;
    uint32 bytes_read = 0xFFFFFFFF;
    FUNCTION_MARKER(0x80014680, "SLUS_010.53");
    if (data_file_service.trace_enabled)
        (void)DEBUG_PRINTF("File_ReadFileDeviceToBuf(): read file %s on device %ld at address %x\n", path, (long)(sint32)device, (unsigned int)(uintptr)buffer);
    index = data_file_open_default(path);
    if (((sint32)index) < 0)
    {
        if (data_file_service.trace_enabled)
            DEBUG_PRINTF("File_ReadFileDeviceToBuf(): bad handle\n");
    }
    else
    {
        uint32 file_size = data_file_size(index);
        bytes_read = file_size;
        if (((sint32)file_size) < 0)
        {
            if (data_file_service.trace_enabled)
                DEBUG_PRINTF("File_ReadFileDeviceToBuf(): bad size (%ld)\n", (long)(sint32)file_size);
        }
        else
            bytes_read = data_file_read_count(index, file_size, buffer);
        data_file_close_result(index);
    }
    return bytes_read;
}

static uint32 reset_handles(void)
{
    FUNCTION_MARKER(0x80014938, "SLUS_010.53");
    data_files_reset();
    return 0;
}

uint32 data_file_service_init(uint32 device_count)
{
    FUNCTION_MARKER(0x80014528, "SLUS_010.53");
    data_file_service.device_count = device_count;
    reset_handles();
    return 0;
}

uint32 data_file_get_size(uint32 index)
{
    FUNCTION_MARKER(0x800148BC, "SLUS_010.53");
    return data_file_size(index);
}

static uint32 open_path(const char *path)
{
    return data_file_open(path);
}

uint32 data_file_open_default(const char *path)
{
    FUNCTION_MARKER(0x80014978, "SLUS_010.53");
    return open_path(path);
}

static uint32 open_alternate(const char *path)
{
    FUNCTION_MARKER(0x80014A30, "SLUS_010.53");
    return open_path(path);
}

uint32 data_file_close_result(uint32 index)
{
    FUNCTION_MARKER(0x80014AE8, "SLUS_010.53");
    return data_file_close(index);
}

static uint32 allocate_and_read(const char *path, uint8 **data_out, HEAP_BLOCK **reservation_out)
{
    uint32 file_handle;
    uint32 bytes_read;

    FUNCTION_MARKER(0x80014B40, "SLUS_010.53");
    file_handle = data_file_open_default(path);
    if (file_handle == 0xFFFFFFFF)
    {
        *data_out = NULL;
        *reservation_out = 0;
        bytes_read = 0xFFFFFFFF;
    }
    else
    {
        DATA_FILE *file = &data_files[file_handle];
        HEAP_BLOCK *reservation = heap_alloc(file->size, 0);

        *data_out = reservation ? malloc(file->size ? file->size : 1) : NULL;
        XASSERT(!(reservation && !*data_out));

        *reservation_out = reservation;
        bytes_read = reservation ? data_file_read_count(file_handle, file->size, *data_out) : 0xFFFFFFFF;
    }
    data_file_close_result(file_handle);
    return bytes_read;
}

uint32 data_file_read_count(uint32 index, uint32 count, void *buffer)
{
    FUNCTION_MARKER(0x80014BDC, "SLUS_010.53");
    return data_file_read(index, buffer, count);
}

uint32 data_file_open_asset(const char *name)
{
    char path[128];
    FUNCTION_MARKER(0x80023100, "SLUS_010.53");
    path[0] = 0;
    strcat(path, "DATA\\");
    strcat(path, name);
    return data_file_open_device(path, 0);
}

static uint32 execute(const READ_JOB *record);
static void clear_queue(void);
static uint32 dequeue(READ_JOB **output);
static uint32 read_jobs_complete(void);

READ_JOB_STATE read_job_state;

void read_jobs_reset(void)
{
    read_job_state = (READ_JOB_STATE){0};
}

void read_job_complete_resource(uint32 unused_cache_idx, uint32 unused_kind, uint32 asset_idx)
{
    menu_asset_complete(menu_assets + asset_idx);
}

void read_job_complete_music(uint32 unused_cache_idx, uint32 unused_kind, uint32 unused_token)
{
    frontend_audio_bank_read_done();
}

uint32 read_jobs_init(void)
{
    uint32 initialized;
    FUNCTION_MARKER(0x800229B0, "SLUS_010.53");
    initialized = read_job_state.initialized;
    if (!initialized)
    {
        read_job_state.busy = 0;
        clear_queue();
        initialized = 1;
        read_job_state.initialized = initialized;
    }
    read_job_state.start_tick = 0;
    read_job_state.read_pending = 0;
    read_job_state.completed_count = 0;
    read_job_state.started_count = 0;
    return initialized;
}

uint32 read_jobs_shutdown(uint32 mode)
{
    FUNCTION_MARKER(0x800229F4, "SLUS_010.53");
    read_jobs_abort(mode);
    read_job_state.initialized = 0;
    return read_job_state.busy;
}

uint32 read_jobs_abort(uint32 mode)
{
    FUNCTION_MARKER(0x80022A1C, "SLUS_010.53");
    xport_bios_enter_critical();
    if (read_job_state.busy)
        read_job_state.active->callback = 0;
    clear_queue();
    host_exit_critical();
    return read_jobs_wait(mode);
}

uint32 read_jobs_wait(uint32 mode)
{
    uint32 attempts;
    FUNCTION_MARKER(0x80022A78, "SLUS_010.53");
    if (mode == 1)
    {
        while (read_job_state.busy)
        {
            game_wait_events();
        }
    }
    else if (mode == 2)
    {
        for (attempts = 0; attempts < 200 && read_job_state.busy; ++attempts)
        {
            (uint32) VSync(0);
        }
    }
    return read_job_state.busy;
}

static void read_jobs_pump(uint32 busy)
{
    FUNCTION_MARKER(0x80022B0C, "SLUS_010.53");
    uint32 valid = 1, status;
    READ_JOB *record;
    if (busy)
        return;
    for (;;)
    {
        status = dequeue(&read_job_state.active);
        if (!status)
        {
            record = read_job_state.active;
            if (record->kind != 512)
            {
                valid = resource_cache_is_idle(record->cache_idx);
                if (!valid)
                    (void)DEBUG_PRINTF("CdAccess: Dbl Buf Overflow\n");
            }
        }
        if (status == 0xFFFFFF9D)
        {
            read_job_state.busy = 0;
            return;
        }
        if (!status && valid)
        {
            record = read_job_state.active;
            read_job_state.busy = 1;
            (void)execute(record);
            return;
        }
    }
}

static uint32 execute(const READ_JOB *record)
{
    FUNCTION_MARKER(0x80022BEC, "SLUS_010.53");
    uint32 handle = record->handle, offset = record->offset;
    void *buffer;
    uint32 size;
    uint32 tick;
    uint32 bytes_read;
    data_file_seek_handle(handle, offset, 0);
    handle = record->handle;
    buffer = record->buffer;
    size = record->size;
    tick = cur_session->ticks;
    read_job_state.started_count += 1;
    read_job_state.start_tick = tick;
    read_job_state.read_pending = 1;
    bytes_read = data_file_read_request(handle, buffer, size, read_jobs_complete);
    if (((sint32)bytes_read) < 0)
        read_job_state.read_pending = 0;
    return bytes_read;
}

static void clear_queue(void)
{
    FUNCTION_MARKER(0x80022CC4, "SLUS_010.53");
    read_job_state.raw_count = 0;
    read_job_state.count = 0;
    read_job_state.read_idx = 0;
    read_job_state.write_idx = 0;
}

uint32 read_jobs_raw_count(void)
{
    uint32 raw_count;
    FUNCTION_MARKER(0x80022CEC, "SLUS_010.53");
    xport_bios_enter_critical();
    raw_count = read_job_state.raw_count;
    host_exit_critical();
    return raw_count;
}

uint32 read_jobs_enqueue(const READ_JOB *record)
{
    FUNCTION_MARKER(0x80022D20, "SLUS_010.53");
    uint32 index, kind;
    if (read_job_state.count == 49)
        return 0xFFFFFF9C;
    index = read_job_state.write_idx;
    read_job_state.jobs[index] = *record;
    read_job_state.write_idx += 1;
    read_job_state.write_idx = read_job_state.write_idx < 50 ? read_job_state.write_idx : 0;
    xport_bios_enter_critical();
    kind = record->kind;
    read_job_state.count += 1;
    if (kind == 8)
        read_job_state.raw_count += 1;
    host_exit_critical();
    if (read_job_state.count == 1 && !read_job_state.busy)
        read_jobs_pump(0);
    return 0;
}

static uint32 dequeue(READ_JOB **output)
{
    uint32 read_index;
    READ_JOB *record;
    FUNCTION_MARKER(0x80022E38, "SLUS_010.53");
    if (!read_job_state.count)
        return 0xFFFFFF9D;
    read_index = read_job_state.read_idx;
    record = read_job_state.jobs + read_index;
    *output = record;
    ++read_index;
    read_job_state.read_idx = read_index < 50 ? read_index : 0;
    read_job_state.count -= 1;
    if (record->kind == 8)
        read_job_state.raw_count -= 1;
    return 0;
}

static uint32 read_jobs_complete(void)
{
    FUNCTION_MARKER(0x80022EEC, "SLUS_010.53");
    READ_JOB *record = read_job_state.active;
    READ_JOB_CALLBACK callback;
    uint32 cache_idx, mode, token;
    read_job_state.read_pending = 0;
    callback = record->callback;
    read_job_state.completed_count += 1;
    if (callback)
    {
        cache_idx = record->cache_idx;
        mode = record->kind;
        token = record->token;
        (void)callback(cache_idx, mode, token);
    }
    read_jobs_pump(0);
    return 0;
}

uint32 read_jobs_watchdog(void)
{
    FUNCTION_MARKER(0x80022C64, "SLUS_010.53");
    uint32 elapsed;
    if (!read_job_state.read_pending)
        return 0;
    elapsed = cur_session->ticks - read_job_state.start_tick;
    if (((sint32)elapsed) < 0)
        elapsed = 0 - elapsed;
    if (((sint32)elapsed) < 241)
        return 0;
    return ((sint32)elapsed) < 3001 ? 1 : 2;
}

static void mark_end(RESOURCE_STREAM *record);
static void clear_end(RESOURCE_STREAM *record);

RESOURCE_STREAM_STATE resource_stream_state;

static uint32 close_playback(void);

void resource_streams_reset(void)
{
    uint32 index;
    resource_stream_state = (RESOURCE_STREAM_STATE){0};
    for (index = 0; index != MUSIC_TRACK_COUNT; ++index)
    {
        resource_stream_state.playback.track_flags[index] = 1;
    }
}

static void set_stream_exhausted(RESOURCE_STREAM *record, uint32 active)
{
    record->flags = active ? record->flags | 2 : record->flags & ~2u;
    data_file_clear_stream_status(record->handle);
}

uint32 resource_stream_open_range(RESOURCE_STREAM *address, uint32 handle, uint32 offset, uint32 size)
{
    FUNCTION_MARKER(0x80023C24, "SLUS_010.53");
    address->position = offset;
    address->origin = offset;
    address->kind = 16;
    address->handle = handle;
    address->limit = offset + size;
    address->flags = 1;
    return 1;
}

uint32 resource_stream_dispatch(RESOURCE_STREAM *stream, uint32 requested_count, uint32 duplicate, uint32 options)
{
    RESOURCE_CACHE_SLOT **selected_slots = resource_cache_storage.selection;
    READ_JOB job;
    uint32 selected_count;
    uint32 selection_idx;
    FUNCTION_MARKER(0x80023148, "SLUS_010.53");
    if (stream->flags & 2)
        return 0xFFFFFFFF;
    selected_count = resource_cache_select(selected_slots, requested_count, stream->kind, duplicate, options);
    if (((sint32)selected_count) <= 0)
        return 1;
    for (selection_idx = 0; selection_idx < selected_count; ++selection_idx)
    {
        RESOURCE_CACHE_SLOT *cache_slot;
        if (resource_stream_is_end(stream))
            break;
        cache_slot = selected_slots[selection_idx];
        job.kind = stream->kind;
        job.handle = stream->handle;
        job.offset = stream->position;
        job.cache_idx = cache_slot->idx;
        job.buffer = cache_slot->buffer_base;
        job.token = options;
        job.callback = resource_cache_read_complete;
        job.size = 0x4000;
        if (read_jobs_enqueue(&job) == 0xFFFFFF9C)
            break;
        stream->position += 0x4000;
    }
    if (selection_idx < selected_count)
    {
        resource_cache_release_selected(selected_slots + selection_idx, selected_count - selection_idx);
        return 0xFFFFFFFF;
    }
    return 1;
}

uint32 resource_stream_position(const RESOURCE_STREAM *record)
{
    FUNCTION_MARKER(0x80023294, "SLUS_010.53");
    return record->position;
}

uint32 resource_stream_seek(RESOURCE_STREAM *record, uint32 offset)
{
    uint32 position;
    FUNCTION_MARKER(0x800232A0, "SLUS_010.53");
    position = offset + record->origin;
    if (position >= record->limit)
    {
        record->position = record->limit;
        mark_end(record);
    }
    else
    {
        record->position = position;
        record->flags &= ~2;
    }
    return record->position;
}

uint32 resource_stream_is_end(RESOURCE_STREAM *record)
{
    FUNCTION_MARKER(0x80023300, "SLUS_010.53");
    if (record->position < record->limit)
        clear_end(record);
    else
        mark_end(record);
    return record->flags & 2;
}

static void mark_end(RESOURCE_STREAM *record)
{
    FUNCTION_MARKER(0x800233B4, "SLUS_010.53");
    set_stream_exhausted(record, 1);
}

static void clear_end(RESOURCE_STREAM *record)
{
    FUNCTION_MARKER(0x800233F4, "SLUS_010.53");
    set_stream_exhausted(record, 0);
}

uint32 resource_streams_close_race(void)
{
    uint32 jobs_aborted;
    uint32 close_status;
    FUNCTION_MARKER(0x80022FC0, "SLUS_010.53");
    jobs_aborted = read_jobs_abort(2);
    if (cur_session->player_count == 1)
        close_playback();
    close_status = resource_routes_close();
    if (jobs_aborted)
        return data_file_reset_service();
    return close_status;
}

static uint32 close_playback(void)
{
    FUNCTION_MARKER(0x80024760, "SLUS_010.53");
    audio_stream_close();
    data_file_close_handle(resource_stream_state.playback.handles[0]);
    return data_file_close_handle(resource_stream_state.playback.handles[1]);
}
