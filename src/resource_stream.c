#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

#include "resource_io.h"
#include "track_map.h"
#include "runtime.h"
#include "environment.h"
#include "session.h"
#include "race_audio.h"
#include "audio_stream.h"
#include "resource_stream.h"
#include "hd.h"
#include "scene_resources.h"
#include "actors.h"
#include "common.h"
#include "psx.h"
#include "xport.h"
#include "render.h"
#include "race.h"
#include "audio.h"
#include "menu_assets.h"
#include "input.h"
#include "psx_spu.h"
#include "effects.h"
#include "psx_gpu.h"
#include "menu_render.h"
#include "font.h"
#include "camera.h"
#include "geometry.h"
#include "race_ui.h"
#include "road_route.h"
#include "rider_body.h"
#include "rider.h"
#include "collision.h"
#include "race_hud.h"
#include "passing_actors.h"
#include "ambient_actors.h"
#include "xport_trace.h"

static uint32 release_idx(uint32 index);
static uint32 select_raw(RESOURCE_CACHE_SLOT **selected_slots, uint32 requested_count);
static uint32 select_resources(RESOURCE_CACHE_SLOT **selected_slots, uint32 requested_count, uint32 bypass_reserved, uint32 cache_category);
static uint32 begin_read(RESOURCE_CACHE_SLOT *cache_slot, uint32 stream_kind);
static uint32 resource_cache_release(RESOURCE_CACHE_SLOT *object);
static uint32 reset_cursor(RESOURCE_CACHE_SLOT *object);
static void resource_cache_install(RESOURCE_CACHE_SLOT *object, uint32 group);
static uint32 resource_cache_uninstall(RESOURCE_CACHE_SLOT *cache_slot, uint32 player_index);
static uint32 pair_blocks(RESOURCE_CACHE_SLOT *object, uint32 group);
static uint32 move_header(RESOURCE_CACHE_SLOT *object);
static void swap_headers(RESOURCE_CACHE_HEADER *left, RESOURCE_CACHE_HEADER *right);
static uint32 find_peer(RESOURCE_CACHE_SLOT *source_slot, uint32 cache_category);

static uint32 cache_uninstall_hook(uint32 unused);

/* Serialized bytes outlive a session reservation and its late file borrows */
static uint8 *cache_payload;

static RESOURCE_CACHE_HEADER *header_at(const RESOURCE_CACHE_SLOT *slot, uint32 offset)
{
    int valid = slot != NULL && slot->buffer_base != NULL && offset <= RESOURCE_CACHE_BLOCK_BYTES - sizeof(RESOURCE_CACHE_HEADER) && !(offset & 3);
    XASSERT(valid);

    return (RESOURCE_CACHE_HEADER *)(slot->buffer_base + offset);
}

RESOURCE_CACHE_STATS resource_cache_stats;
RESOURCE_CACHE_STORAGE resource_cache_storage;
RESOURCE_CACHE_QUEUE resource_cache_queue;

void resource_cache_reset(void)
{
    free(cache_payload);
    cache_payload = NULL;
    resource_cache_stats = (RESOURCE_CACHE_STATS){0};
    resource_cache_queue = (RESOURCE_CACHE_QUEUE){0};
    resource_cache_storage = (RESOURCE_CACHE_STORAGE){0};
}

static uint32 move_phase(uint32 from, uint32 to)
{
    uint32 phase_count;
    FUNCTION_MARKER(0x80032190, "SLUS_010.53");
    if (from < 4)
        resource_cache_stats.phase_count[from] -= 1;
    if (to >= 4)
        return 3;
    phase_count = resource_cache_stats.phase_count[to] + 1;
    resource_cache_stats.phase_count[to] = phase_count;
    return phase_count;
}

static uint32 move_phase_locked(uint32 from, uint32 to)
{
    FUNCTION_MARKER(0x800322D0, "SLUS_010.53");
    uint32 release_active;
    if (!resource_cache_storage.release_active)
    {
        xport_bios_enter_critical();
    }
    move_phase(from, to);
    release_active = resource_cache_storage.release_active;
    if (!release_active)
    {
        host_exit_critical();
    }
    return release_active;
}

static uint32 resource_cache_count(uint32 mode)
{
    FUNCTION_MARKER(0x800320CC, "SLUS_010.53");
    switch (mode)
    {
        case 1:
            return resource_cache_stats.phase_count[CACHE_PHASE_FREE];
        case 2:
            return resource_cache_stats.ready_raw_count;
        case 3:
            return resource_cache_stats.phase_count[CACHE_PHASE_PENDING];
        case 4:
            return resource_cache_stats.ready_resource_count;
        case 7:
            return resource_cache_stats.pending_raw_count;
        case 8:
            return resource_cache_stats.pending_resource_count;
        default:
            return UINT32_MAX;
    }
}

static uint32 enqueue(RESOURCE_CACHE_SLOT *object)
{
    FUNCTION_MARKER(0x80031CD4, "SLUS_010.53");
    uint32 index;
    uint32 next;
    uint32 next_write_idx;
    if (resource_cache_queue.count == 64)
        return (uint32)DEBUG_PRINTF("New Block List Full\n");
    object->flags |= 0x80;
    index = resource_cache_queue.write_idx;
    resource_cache_queue.entries[index] = object;
    next = resource_cache_queue.write_idx + 1;
    next_write_idx = next - ((uint32)(((sint32)(((sint32)next) < 0 ? resource_cache_queue.write_idx + 64 : next)) >> 6) << 6);
    resource_cache_queue.write_idx = next_write_idx;
    resource_cache_queue.count += 1;
    return next_write_idx;
}

static RESOURCE_CACHE_SLOT *dequeue(void)
{
    FUNCTION_MARKER(0x80031D70, "SLUS_010.53");
    RESOURCE_CACHE_SLOT *object = 0;
    xport_bios_enter_critical();
    if (resource_cache_queue.count)
    {
        uint32 next, rounded;
        object = resource_cache_queue.entries[resource_cache_queue.read_idx];
        object->flags &= 0xFFFFFF7F;
        next = resource_cache_queue.read_idx + 1;
        rounded = ((sint32)next) < 0 ? resource_cache_queue.read_idx + 64 : next;
        rounded = ((!6) ? rounded : (rounded >> ((uint32)6) | ((rounded & 0x80000000) ? (0xFFFFFFFF << 26) : 0))) << 6;
        resource_cache_queue.read_idx = next - rounded;
        resource_cache_queue.count -= 1;
    }
    host_exit_critical();
    return object;
}

static uint32 find_range(uint32 tag, uint32 position)
{
    FUNCTION_MARKER(0x80030500, "SLUS_010.53");
    sint32 count = resource_cache_storage.entry_count;
    uint32 i;
    RESOURCE_CACHE_SLOT *entry = resource_cache_storage.slots;
    for (i = 0; ((sint32)i) < count; ++i, ++entry)
    {
        uint32 kind, j;
        const RESOURCE_STREAM_ROUTE_RANGE *ranges;
        if ((entry->flags & 0x12) != 0x12)
            continue;
        kind = entry->header->id_le >> 28;
        if (kind != 0 && kind != 8)
            continue;
        ranges = entry->ranges;
        XASSERT(ranges != NULL);
        XASSERT(ranges);

        for (j = 0; j < 4; ++j, ++ranges)
        {
            if (ranges->route_id_le == 0xFFFFFFFF)
                break;
            if (tag == ranges->route_id_le && ((sint32)position) >= ((sint32)ranges->first_le) && ((sint32)position) < ((sint32)ranges->last_le))
                return entry->header->id_le & 0x0FFFFFFF;
        }
    }
    return 0xFFFFFFFF;
}

uint32 resource_cache_process_queue(void)
{
    FUNCTION_MARKER(0x80030608, "SLUS_010.53");
    uint32 count = 0, i;
    RESOURCE_CACHE_SLOT *pending[64], *slot;
    while ((slot = dequeue()) != 0)
    {
        uint32 peer_idx = find_peer(slot, (uint8)(slot->token >> 16));
        if (((sint32)peer_idx) < 0)
        {
            /* Original has 64 stack slots; overflow corrupts its saved registers. */
            XASSERT(!(count >= 64));

            pending[count++] = slot;
        }
        else
        {
            uint32 header_token_payload = slot->header->token_le >> 1;
            uint32 stream_token = slot->token;
            RESOURCE_CACHE_HEADER *peer_header;
            resource_cache_release(slot);
            RESOURCE_CACHE_SLOT *peer_slot = resource_cache_storage.slots + peer_idx;
            peer_header = peer_slot->header;
            peer_header->token_le = peer_header->token_le & 1 | header_token_payload << 1;
            peer_slot->token = stream_token;
        }
    }
    for (i = 0; i < count; ++i)
    {
        uint32 kind;
        slot = pending[i];
        if (slot->flags & 0x20)
            continue;
        kind = slot->header->id_le >> 28;
        if (kind == 1 || kind == 2)
            (void)(kind == 1 ? pair_blocks(slot, (uint8)(slot->token >> 16)) : move_header(slot));
        else
            slot->flags |= 0x20;
    }
    RESOURCE_CACHE_SLOT *install_slot = resource_cache_storage.slots;
    for (i = 0; ((sint32)i) < ((sint32)resource_cache_storage.entry_count); ++i, ++install_slot)
    {
        if ((install_slot->flags & 0x22) == 0x20)
            resource_cache_install(install_slot, (uint8)(install_slot->token >> 16));
    }
    resource_cache_count(5);
    if (!resource_cache_storage.post_process_requested)
        return 0;
    resource_cache_storage.post_process_requested = 0;
    return resource_cache_count(6);
}

uint32 resource_cache_is_idle(uint32 index)
{
    FUNCTION_MARKER(0x80030868, "SLUS_010.53");
    return (resource_cache_storage.slots[index].flags ^ 1) & 1;
}

static void decode_block(RESOURCE_CACHE_SLOT *object)
{
    uint8 *base = object->buffer_base;
    uint32 kind;
    uint8 *current;
    sint32 offset;

    FUNCTION_MARKER(0x80031540, "SLUS_010.53");
    object->header = header_at(object, 0);
    object->cached_id = object->header->id_le;
    kind = object->header->id_le >> 28;
    if (kind == 1 || kind == 2)
    {
        object->ranges = 0;
        object->data = base;
        return;
    }
    current = base + 32;
    object->data = current;
    if (kind != 0 && kind != 8)
    {
        object->ranges = 0;
        return;
    }
    offset = *(const uint32 *)current * 4 - 48u;
    if (offset > 0)
    {
        int valid = (uint32)offset <= RESOURCE_CACHE_BLOCK_BYTES - 32u - 4 * sizeof(RESOURCE_STREAM_ROUTE_RANGE);
        XASSERT(valid);

        object->ranges = (const RESOURCE_STREAM_ROUTE_RANGE *)(current + offset);
    }
}

void resource_cache_read_complete(uint32 index, uint32 mode, uint32 token)
{
    FUNCTION_MARKER(0x80030894, "SLUS_010.53");
    RESOURCE_CACHE_SLOT *object = resource_cache_storage.slots + index;
    if ((object->flags & 9) == 9)
        (void)DEBUG_PRINTF("SAE: Warning! Audio Dbl Buf overflow in DM\n");
    object->flags = (object->flags | 1) & 0xFFFFFFFB;
    (void)move_phase(2, 1);
    if (object->flags & 0x10)
    {
        resource_cache_stats.ready_resource_count += 1;
        resource_cache_stats.pending_resource_count -= 1;
    }
    else if (object->flags & 8)
    {
        resource_cache_stats.ready_raw_count += 1;
        resource_cache_stats.pending_raw_count -= 1;
    }
    object->token = token;
    object->flags |= mode;
    if (mode == 8)
    {
        object->flags |= 0x20;
        (void)reset_cursor(object);
        resource_cache_install(object, 0);
        return;
    }
    if (mode == 16)
    {
        (void)decode_block(object);
        (void)enqueue(object);
        return;
    }
    return;
}

uint32 resource_cache_acquire_pair(uint32 **upper_pixels_out, uint32 **lower_pixels_out, uint32 *upper_cache_idx_out, uint32 *lower_cache_idx_out, uint32 kind)
{
    RESOURCE_CACHE_SLOT *slots[2] = {0}, *upper_slot, *lower_slot;
    uint32 selected;

    FUNCTION_MARKER(0x800309E4, "SLUS_010.53");
    selected = select_resources(slots, 2, 1, kind);
    upper_slot = slots[0];
    lower_slot = slots[1];
    if (selected == 2)
    {
        upper_slot->flags = 51;
        upper_slot->data = upper_slot->buffer_base;
        lower_slot->flags = 51;
        lower_slot->data = lower_slot->buffer_base;
        upper_slot->header = header_at(lower_slot, 0x3F60);
        lower_slot->header = header_at(lower_slot, 0x3FE0);
        *upper_pixels_out = (uint32 *)upper_slot->data;
        *lower_pixels_out = (uint32 *)lower_slot->data;
        *upper_cache_idx_out = upper_slot->idx;
        *lower_cache_idx_out = lower_slot->idx;
        move_phase_locked(3, 1);
        move_phase_locked(3, 1);
        resource_cache_stats.ready_resource_count += 2;
        return 1;
    }
    if (selected == 1)
    {
        upper_slot->flags = 0;
        move_phase_locked(3, 0);
    }
    *upper_pixels_out = 0;
    *lower_pixels_out = 0;
    *upper_cache_idx_out = 0xFFFFFFFF;
    *lower_cache_idx_out = 0xFFFFFFFF;
    return 0;
}

uint32 resource_cache_refresh_pair_ids(uint32 upper_cache_idx, uint32 lower_cache_idx)
{
    RESOURCE_CACHE_SLOT *entry = resource_cache_storage.slots + upper_cache_idx;
    uint32 cached_id;

    FUNCTION_MARKER(0x80030B7C, "SLUS_010.53");
    entry->cached_id = entry->header->id_le;
    entry = resource_cache_storage.slots + lower_cache_idx;
    cached_id = entry->header->id_le;
    entry->cached_id = cached_id;
    return cached_id;
}

uint32 resource_cache_acquire_single(uint32 **pixels_out, uint32 *cache_idx_out, uint32 kind)
{
    RESOURCE_CACHE_SLOT *slots[1] = {0}, *slot;
    uint32 selected;
    uint8 *buffer;

    FUNCTION_MARKER(0x80030BCC, "SLUS_010.53");
    selected = select_resources(slots, 1, 1, kind);
    slot = slots[0];
    if (selected != 0)
    {
        buffer = slot->buffer_base;
        slot->flags = 51;
        slot->data = buffer;
        slot->header = header_at(slot, 0x3FE0);
        *pixels_out = (uint32 *)buffer;
        *cache_idx_out = slot->idx;
        move_phase_locked(3, 1);
        resource_cache_stats.ready_resource_count += 1;
    }
    else
    {
        *pixels_out = 0;
        *cache_idx_out = 0xFFFFFFFF;
    }
    return selected;
}

uint32 resource_cache_refresh_id(uint32 index)
{
    RESOURCE_CACHE_SLOT *entry = resource_cache_storage.slots + index;
    uint32 cached_id;

    FUNCTION_MARKER(0x80030C8C, "SLUS_010.53");
    cached_id = entry->header->id_le;
    entry->cached_id = cached_id;
    return cached_id;
}

uint32 resource_cache_select(RESOURCE_CACHE_SLOT **selected_slots, uint32 requested_count, uint32 stream_kind, uint32 duplicate, uint32 options)
{
    uint32 cache_category = options >> 16 & 0xFF;
    uint32 selected_count;
    uint32 selection_idx;
    FUNCTION_MARKER(0x80030CD8, "SLUS_010.53");
    if (!requested_count)
        return 0;
    if (stream_kind == 8)
    {
        selected_count = select_raw(selected_slots, requested_count);
        if (!duplicate)
            selected_count += select_resources(selected_slots + selected_count, requested_count - selected_count, 0, cache_category);
    }
    else
    {
        selected_count = select_resources(selected_slots, requested_count, 0, cache_category);
        if (duplicate)
            selected_count += select_raw(selected_slots + selected_count, requested_count - selected_count);
    }
    for (selection_idx = 0; selection_idx < selected_count; ++selection_idx)
    {
        begin_read(selected_slots[selection_idx], stream_kind);
    }
    if (!duplicate || selected_count < 2 || selected_count >= requested_count)
        return selected_count;
    for (selection_idx = 0; selection_idx < requested_count - selected_count; ++selection_idx)
    {
        RESOURCE_CACHE_SLOT *cache_slot = selected_slots[selection_idx];
        selected_slots[selected_count + selection_idx] = cache_slot;
        cache_slot->flags += 0x1000;
        resource_cache_stats.pending_raw_count += 1;
    }
    return requested_count;
}

uint32 resource_cache_evict_behind(uint32 player_index)
{
    uint32 range_begin = resource_cache_storage.ranges[player_index].first;
    uint32 range_last = resource_cache_storage.ranges[player_index].last;
    uint32 slot_idx;

    FUNCTION_MARKER(0x80030E58, "SLUS_010.53");
    resource_cache_stats.range_result_count[CACHE_RANGE_BEHIND] = 0;
    resource_cache_stats.range_result_count[CACHE_RANGE_CURRENT] = 0;
    resource_cache_stats.range_result_count[CACHE_RANGE_AHEAD] = 0;
    for (slot_idx = range_begin; slot_idx <= range_last; ++slot_idx)
    {
        RESOURCE_CACHE_SLOT *cache_slot = resource_cache_storage.slots + slot_idx;

        if ((cache_slot->flags & 0x91) == 0x11)
        {
            RESOURCE_CACHE_HEADER *header = cache_slot->header;
            RESOURCE_ROUTE_RANGE ranges[4];
            uint32 resource_kind = header->id_le >> 28;
            sint32 range_relation;

            resource_route_decode(ranges, (const uint8 *)header->ranges);
            range_relation = resource_route_classify_player(resource_kind, ranges, player_index);

            if (range_relation < 0)
                resource_cache_uninstall(cache_slot, player_index);
            if (range_relation < 0)
                resource_cache_stats.range_result_count[CACHE_RANGE_BEHIND] += 1;
            else if (range_relation > 0)
                resource_cache_stats.range_result_count[CACHE_RANGE_AHEAD] += 1;
            else
                resource_cache_stats.range_result_count[CACHE_RANGE_CURRENT] += 1;
        }
    }
    return resource_pages_evict_behind(player_index);
}

uint32 resource_cache_release_idx_locked(uint32 index)
{
    FUNCTION_MARKER(0x80030FA0, "SLUS_010.53");
    uint32 release_reply;
    resource_cache_storage.release_active = 1;
    release_reply = release_idx(index);
    resource_cache_storage.release_active = 0;
    return release_reply;
}

static uint32 release_idx(uint32 index)
{
    FUNCTION_MARKER(0x80030FD0, "SLUS_010.53");
    return resource_cache_release((resource_cache_storage.slots + index));
}

uint32 resource_cache_release_buffer(const uint32 *buffer)
{
    FUNCTION_MARKER(0x80031008, "SLUS_010.53");
    sint32 slot_count = resource_cache_storage.entry_count;
    uint32 slot_idx;
    RESOURCE_CACHE_SLOT *cache_slot = resource_cache_storage.slots;
    for (slot_idx = 0; ((sint32)slot_idx) < slot_count; ++slot_idx, ++cache_slot)
    {
        if (cache_slot->data == (const void *)buffer)
            break;
    }
    /* The original cleans the following record when no match exists */
    return resource_cache_release(cache_slot);
}

static uint32 select_raw(RESOURCE_CACHE_SLOT **selected_slots, uint32 requested_count)
{
    uint32 slot_idx = resource_cache_storage.ranges[2].first;
    uint32 last_slot_idx = resource_cache_storage.ranges[2].last;
    uint32 selected_count = 0;
    RESOURCE_CACHE_SLOT *cache_slot;
    uint32 locked = !resource_cache_storage.release_active;
    FUNCTION_MARKER(0x80031064, "SLUS_010.53");
    if (locked)
        xport_bios_enter_critical();
    cache_slot = resource_cache_storage.slots + slot_idx;
    while (slot_idx <= last_slot_idx && ((sint32)selected_count) < ((sint32)requested_count))
    {
        if (!cache_slot->flags)
        {
            *selected_slots = cache_slot;
            ++selected_slots;
            ++selected_count;
            cache_slot->flags = 0x100;
            move_phase(0, 3);
        }
        ++slot_idx;
        ++cache_slot;
    }
    if (locked)
        host_exit_critical();
    return selected_count;
}

static uint32 select_resources(RESOURCE_CACHE_SLOT **selected_slots, uint32 requested_count, uint32 bypass_reserved, uint32 cache_category)
{
    uint32 range_begin = resource_cache_storage.ranges[cache_category].first;
    uint32 range_last = resource_cache_storage.ranges[cache_category].last;
    uint32 selected_count = 0;
    uint32 reserved_skipped = 0;
    uint32 slot_idx;
    uint32 locked = !resource_cache_storage.release_active;
    FUNCTION_MARKER(0x80031170, "SLUS_010.53");
    if (locked)
        xport_bios_enter_critical();
    for (slot_idx = range_begin; slot_idx <= range_last && ((sint32)selected_count) < ((sint32)requested_count); ++slot_idx)
    {
        RESOURCE_CACHE_SLOT *cache_slot = resource_cache_storage.slots + slot_idx;
        if (!cache_slot->flags)
        {
            if (bypass_reserved || ((sint32)reserved_skipped) >= ((sint32)resource_cache_storage.reserved_count))
            {
                selected_slots[selected_count] = cache_slot;
                ++selected_count;
                cache_slot->flags = 256;
                move_phase(0, 3);
            }
            else
                ++reserved_skipped;
        }
        if (slot_idx == 0xFFFFFFFF)
            break;
    }
    if (locked)
        host_exit_critical();
    return selected_count;
}

uint32 resource_cache_count_available(uint32 player_index)
{
    uint32 slot_idx = resource_cache_storage.ranges[player_index].first;
    uint32 range_last = resource_cache_storage.ranges[player_index].last;
    RESOURCE_CACHE_SLOT *cache_slot = resource_cache_storage.slots + slot_idx;
    uint32 reserved_skipped = 0;
    uint32 available_count = 0;

    FUNCTION_MARKER(0x800312D0, "SLUS_010.53");
    while (slot_idx <= range_last)
    {
        if (cache_slot->flags == 0)
        {
            if (cur_session->player_count == 1 && reserved_skipped < 2)
                ++reserved_skipped;
            else
                ++available_count;
        }
        ++slot_idx;
        ++cache_slot;
    }
    return available_count;
}

static uint32 begin_read(RESOURCE_CACHE_SLOT *cache_slot, uint32 stream_kind)
{
    FUNCTION_MARKER(0x80031368, "SLUS_010.53");
    cache_slot->flags = stream_kind | 4;
    move_phase_locked(3, 2);
    if (stream_kind == 8)
    {
        uint32 pending_raw_count = resource_cache_stats.pending_raw_count + 1;
        resource_cache_stats.pending_raw_count = pending_raw_count;
        return pending_raw_count;
    }
    else if (stream_kind == 16)
    {
        uint32 pending_resource_count = resource_cache_stats.pending_resource_count + 1;
        resource_cache_stats.pending_resource_count = pending_resource_count;
        return pending_resource_count;
    }
    return 16;
}

static uint32 resource_cache_release(RESOURCE_CACHE_SLOT *object)
{
    FUNCTION_MARKER(0x800313EC, "SLUS_010.53");
    uint32 flags = object->flags, retained = flags >> 12 & 15, original_active = flags & 1;
    uint32 remaining_count = 0;
    uint32 *counter;
    if (original_active)
    {
        object->flags = flags & 0xFFFFFFDC;
        move_phase_locked(1, 0);
    }
    else
        move_phase_locked(2, 0);
    flags = object->flags;
    if (flags & 16)
    {
        counter = original_active ? &resource_cache_stats.ready_resource_count : &resource_cache_stats.pending_resource_count;
        remaining_count = *counter - 1;
        *counter = remaining_count;
    }
    else if (flags & 8)
    {
        counter = original_active ? &resource_cache_stats.ready_raw_count : &resource_cache_stats.pending_raw_count;
        remaining_count = *counter - 1;
        *counter = remaining_count;
    }
    if (retained)
    {
        object->flags = object->flags - 4096 | 4;
        return move_phase_locked(0, 2);
    }
    object->cached_id = 0;
    object->flags = 0;
    object->data = 0;
    object->header = NULL;
    object->road = (ROAD_BLOCK){0};
    return remaining_count;
}

static uint32 reset_cursor(RESOURCE_CACHE_SLOT *object)
{
    FUNCTION_MARKER(0x800315E8, "SLUS_010.53");
    object->cached_id = 0xFFFFFFFF;
    object->header = NULL;
    object->ranges = 0;
    object->road = (ROAD_BLOCK){0};
    object->data = object->buffer_base;
    return 0xFFFFFFFF;
}

static void resource_cache_install(RESOURCE_CACHE_SLOT *slot, uint32 group)
{
    uint32 flags = slot->flags;
    uint8 *buffer = slot->data;
    uint32 resource_id = 0, kind = 0, status, header_token, installed_flags;
    RESOURCE_CACHE_HEADER *header;
    const RESOURCE_STREAM_ROUTE_RANGE *route_ranges;
    FUNCTION_MARKER(0x80031604, "SLUS_010.53");
    if (flags & 8)
    {
        music_queue_submit(slot->idx, buffer);
        status = 1;
    }
    else
    {
        header = slot->header;
        route_ranges = slot->ranges;
        header_token = (header->token_le >> 1) << 1;
        resource_id = header->id_le;
        kind = resource_id >> 28;
        resource_id &= 0x0FFFFFFF;
        header_token |= header->token_le & 1;
        header->token_le = header_token;
        switch (kind)
        {
            case 0:
            case 8:
                resource_cache_update_route(resource_route_state.active->route_id, slot, group);
                status = scene_resource_install(buffer, resource_id, kind, route_ranges, &slot->route_offset, group, slot);
                break;
            case 9:
                status = scene_resource_install(buffer, resource_id, kind, 0, 0, group, slot);
                break;
            case 1:
                status = (slot->flags & 0x20) ? resource_page_install_low((uint32 *)buffer, resource_id, header_token & 1, header_token, header->ranges, group) : 0;
                break;
            case 2:
                status = (slot->flags & 0x20) ? resource_page_install_high((uint32 *)buffer, resource_id, header_token, header->ranges, group) : 0;
                break;
            case 3:
                status = track_map_install_block(slot, resource_id & 0xFFFF, group);
                if (status == 3)
                    status = 1;
                break;
            case 4:
                status = cur_session->player_count == 1 ? panorama_cache_install(buffer, RESOURCE_CACHE_BLOCK_BYTES - 32u, (const PANORAMA_ROUTE_RANGE *)header->ranges, header->id_le) : 2;
                break;
            case 10:
                status = race_audio_slot_load(buffer, RESOURCE_CACHE_BLOCK_BYTES - 32u, resource_id, slot->idx);
                break;
            default:
                status = 2;
                break;
        }
    }
    if (status != 1)
    {
        if (!status)
            return;
        if (status == 2 || status == 3)
        {
            resource_cache_release(slot);
            return;
        }
        return;
    }
    flags = slot->flags;
    installed_flags = flags | 2;
    if (!flags)
        return;
    slot->flags = installed_flags;
    installed_flags &= 16;
    if (!installed_flags)
        return;
    resource_route_set_header_range(slot->header->ranges, group);
    if (kind != 0 && kind != 8)
        return;
    race_layout_select_checker(resource_id);
}

static uint32 resource_cache_uninstall(RESOURCE_CACHE_SLOT *cache_slot, uint32 player_index)
{
    RESOURCE_CACHE_HEADER *header = cache_slot->header;
    uint32 resource_kind = header->id_le >> 28;
    uint32 resource_id = header->id_le & 0x0FFFFFFF;
    uint8 *payload = cache_slot->data;
    uint32 uninstall_result = 1;

    FUNCTION_MARKER(0x800318E8, "SLUS_010.53");
    if (cache_slot->flags & 2)
    {
        if (resource_kind == 0 || resource_kind == 8 || resource_kind == 9)
            scene_resource_uninstall(resource_id, resource_kind, player_index);
        else if (resource_kind == 1)
            resource_page_uninstall_packed(resource_id, player_index);
        else if (resource_kind == 2)
            resource_page_uninstall_high(resource_id, player_index);
        else if (resource_kind == 3)
            uninstall_result = track_map_uninstall_block(resource_id & 0xFFFF, player_index);
        else if (resource_kind == 4)
            uninstall_result = panorama_cache_uninstall(payload);
    }
    if (uninstall_result == 1)
    {
        if (cache_slot->flags & 0x10)
            cache_uninstall_hook(header->token_le >> 1);
        return resource_cache_release(cache_slot);
    }
    return 1;
}

static uint32 pair_blocks(RESOURCE_CACHE_SLOT *slot, uint32 group)
{
    FUNCTION_MARKER(0x800319F8, "SLUS_010.53");
    uint32 cache_idx, last_cache_idx, resource_id, lower_half;
    uint8 *lower_data;
    RESOURCE_CACHE_HEADER *header;
    RESOURCE_CACHE_SLOT *candidate, *peer = 0, *upper_slot, *lower_slot;
    uint32 paired_flags = slot->flags & 0x20;
    if (paired_flags)
        return paired_flags;
    cache_idx = resource_cache_storage.ranges[group].first;
    candidate = resource_cache_storage.slots + cache_idx;
    header = slot->header;
    last_cache_idx = resource_cache_storage.ranges[group].last;
    lower_half = header->token_le & 1;
    resource_id = header->id_le;
    while (cache_idx <= last_cache_idx)
    {
        if (candidate != slot && (candidate->flags & 0x91) == 0x11 && candidate->header->id_le == resource_id)
        {
            peer = candidate;
            break;
        }
        ++cache_idx;
        ++candidate;
    }
    if (!peer)
        return 1;
    upper_slot = lower_half ? peer : slot;
    lower_slot = lower_half ? slot : peer;
    swap_headers(header_at(upper_slot, upper_slot->data - upper_slot->buffer_base), header_at(lower_slot, lower_slot->data - lower_slot->buffer_base + 16224u));
    lower_data = lower_slot->data;
    swap_headers(header_at(lower_slot, lower_data - lower_slot->buffer_base), header_at(lower_slot, lower_data - lower_slot->buffer_base + 16352u));
    upper_slot->header = header_at(lower_slot, lower_slot->data - lower_slot->buffer_base + 16224u);
    lower_slot->header = header_at(lower_slot, lower_slot->data - lower_slot->buffer_base + 16352u);
    upper_slot->flags |= 0x20;
    uint32 lower_flags = lower_slot->flags | 0x20;
    lower_slot->flags = lower_flags;
    return lower_flags;
}

static uint32 move_header(RESOURCE_CACHE_SLOT *slot)
{
    FUNCTION_MARKER(0x80031B4C, "SLUS_010.53");
    uint8 *payload = slot->data;
    uint32 slot_flags;
    RESOURCE_CACHE_HEADER *relocated_header = header_at(slot, payload - slot->buffer_base + 16352u);
    swap_headers(header_at(slot, payload - slot->buffer_base), relocated_header);
    slot_flags = slot->flags;
    slot->header = relocated_header;
    slot_flags |= 0x20;
    slot->flags = slot_flags;
    return slot_flags;
}

static void swap_headers(RESOURCE_CACHE_HEADER *left, RESOURCE_CACHE_HEADER *right)
{
    FUNCTION_MARKER(0x80031B98, "SLUS_010.53");
    uint32 i;
    for (i = 0; i < 32; ++i)
    {
        uint8 a = ((uint8 *)left)[i], b = ((uint8 *)right)[i];
        ((uint8 *)left)[i] = b;
        ((uint8 *)right)[i] = a;
    }
}

static uint32 find_peer(RESOURCE_CACHE_SLOT *source_slot, uint32 cache_category)
{
    FUNCTION_MARKER(0x80031BF8, "SLUS_010.53");
    RESOURCE_CACHE_HEADER *source_header = source_slot->header;
    uint32 resource_id = source_header->id_le, slot_idx = resource_cache_storage.ranges[cache_category].first;
    uint32 peer_key_bit = source_header->token_le & 1;
    RESOURCE_CACHE_SLOT *candidate_slot = resource_cache_storage.slots + slot_idx;
    uint32 last_slot_idx = resource_cache_storage.ranges[cache_category].last;
    while (slot_idx <= last_slot_idx)
    {
        if (candidate_slot != source_slot && (candidate_slot->flags & 0x91) == 0x11)
        {
            if (candidate_slot->header->id_le == resource_id && (resource_id >> 28 != 1 || (candidate_slot->header->token_le & 1) == peer_key_bit))
                return slot_idx;
        }
        ++slot_idx;
        ++candidate_slot;
    }
    return 0xFFFFFFFF;
}

uint32 resource_cache_update_route(uint32 track, RESOURCE_CACHE_SLOT *object, uint32 group)
{
    FUNCTION_MARKER(0x80031E1C, "SLUS_010.53");
    uint32 index = 0, end = 0;
    const RESOURCE_GRAPH_ROAD *requested_road;
    if (!object)
    {
        index = resource_cache_storage.ranges[group].first;
        end = resource_cache_storage.ranges[group].last;
        object = resource_cache_storage.slots + index;
    }
    requested_road = resource_graph_find_road(track);
    while (index <= end)
    {
        if ((object->flags & 17) == 17)
        {
            uint32 kind = object->header->id_le >> 28;
            if (!kind || kind == 8)
            {
                const RESOURCE_STREAM_ROUTE_RANGE *entries = object->ranges;
                const RESOURCE_STREAM_ROUTE_RANGE *entry = entries;
                uint32 i, route_offset;
                XASSERT(entries != NULL);
                XASSERT(entries);

                for (i = 0; i < 4; ++i, ++entry)
                {
                    if (entry->route_id_le == track)
                        break;
                }
                if (i < 4)
                    route_offset = fixed_asr(entry->first_le, 6);
                else
                {
                    uint32 cached_route_id = entries->route_id_le, side;
                    const RESOURCE_GRAPH_ROAD *cached_road = resource_graph_find_road(cached_route_id);
                    route_offset = 0xFFFF0000;
                    for (side = 0; side < 2; ++side)
                    {
                        const RESOURCE_GRAPH_JUNCTION *table = resource_graph_find_junction(requested_road->junctions[side]);
                        uint32 count = table->link_count, j;
                        for (j = 0; j < count; ++j)
                        {
                            if (table->links[j].road_id == cached_route_id)
                                break;
                        }
                        if (j < table->link_count)
                        {
                            route_offset = ((sint32)((uint32)table->links[j].direction)) > 0 ? entries->first_le : cached_road->length - entries->last_le;
                            route_offset = fixed_asr(route_offset, 6);
                            route_offset = side ? route_offset + 0x10000 : 0 - route_offset;
                            break;
                        }
                    }
                }
                object->route_offset = route_offset;
            }
        }
        ++index;
        ++object;
    }
    return 1;
}

static void resource_cache_allocate(void)
{
    uint32 count;
    HEAP_BLOCK *buffer;

    FUNCTION_MARKER(0x8005D338, "RASHCDI.BIN");
    if (resource_cache_storage.payload_allocated)
        return;
    count = resource_cache_storage.entry_count;
    XASSERT(count <= RESOURCE_CACHE_SLOT_COUNT);

    resource_cache_storage.payload_allocated = 1;
    buffer = heap_alloc(count << 14, 0);
    resource_cache_storage.payload_reservation = buffer;
    XASSERT(buffer || !count);

    if (buffer && !cache_payload)
    {
        cache_payload = malloc(RESOURCE_CACHE_SLOT_COUNT * RESOURCE_CACHE_BLOCK_BYTES);
        XASSERT(cache_payload);
    }
    resource_cache_storage.payload = buffer ? cache_payload : NULL;
}

static uint32 init_entries(void)
{
    uint8 *payload_cursor;
    uint32 slot_idx = 0;
    uint32 entry_count;
    uint32 more_entries = 0;

    FUNCTION_MARKER(0x8005D38C, "RASHCDI.BIN");
    entry_count = resource_cache_storage.entry_count;
    payload_cursor = resource_cache_storage.payload;
    XASSERT(entry_count <= RESOURCE_CACHE_SLOT_COUNT && (!entry_count || payload_cursor));

    if ((sint32)entry_count > 0)
    {
        do
        {
            XASSERT(slot_idx < RESOURCE_CACHE_SLOT_COUNT);

            RESOURCE_CACHE_SLOT *cache_slot = resource_cache_storage.slots + slot_idx;

            cache_slot->flags = 0;
            cache_slot->buffer_base = payload_cursor;
            payload_cursor += 16384;
            cache_slot->idx = slot_idx;
            ++slot_idx;
            cache_slot->data = 0;
            cache_slot->header = NULL;
            cache_slot->road = (ROAD_BLOCK){0};
            cache_slot->ranges = 0;
            cache_slot->token = 0;
            more_entries = (sint32)slot_idx < (sint32)resource_cache_storage.entry_count;
        } while (more_entries);
    }
    return (sint32)entry_count > 0 ? more_entries : entry_count;
}

static void reset_queue(void)
{
    FUNCTION_MARKER(0x8005D3F4, "RASHCDI.BIN");
    resource_cache_queue.read_idx = 0;
    resource_cache_queue.write_idx = 0;
    resource_cache_queue.count = 0;
}

static void init(void)
{
    uint32 count;

    FUNCTION_MARKER(0x8005D410, "RASHCDI.BIN");
    if (cur_session->player_count == 1)
    {
        resource_cache_storage.ranges[0].last = 29;
        resource_cache_storage.ranges[2].first = 30;
        resource_cache_storage.ranges[2].last = 31;
        resource_cache_storage.entry_count = 32;
        resource_cache_storage.ranges[0].first = 0;
        resource_cache_storage.ranges[1].last = 0;
        resource_cache_storage.ranges[1].first = 0;
        resource_cache_storage.reserved_count = 2;
    }
    else
    {
        resource_cache_storage.ranges[0].last = 15;
        resource_cache_storage.ranges[1].first = 16;
        resource_cache_storage.ranges[1].last = 31;
        resource_cache_storage.ranges[0].first = 0;
        resource_cache_storage.ranges[2].last = 0;
        resource_cache_storage.ranges[2].first = 0;
        resource_cache_storage.entry_count = 32;
        resource_cache_storage.reserved_count = 0;
    }
    count = resource_cache_storage.entry_count;
    resource_cache_stats.phase_count[CACHE_PHASE_READY] = 0;
    resource_cache_stats.ready_resource_count = 0;
    resource_cache_stats.ready_raw_count = 0;
    resource_cache_stats.phase_count[CACHE_PHASE_RESERVED] = 0;
    resource_cache_stats.phase_count[CACHE_PHASE_PENDING] = 0;
    resource_cache_stats.pending_resource_count = 0;
    resource_cache_stats.range_result_count[CACHE_RANGE_BEHIND] = 0;
    resource_cache_stats.range_result_count[CACHE_RANGE_CURRENT] = 0;
    resource_cache_stats.range_result_count[CACHE_RANGE_AHEAD] = 0;
    resource_cache_stats.pending_raw_count = 0;
    resource_cache_stats.phase_count[CACHE_PHASE_FREE] = count;
    resource_cache_allocate();
    init_entries();
    reset_queue();
}

void resource_cache_start(void)
{
    FUNCTION_MARKER(0x8005D500, "RASHCDI.BIN");
    init();
}

void resource_cache_shutdown(void)
{
    HEAP_BLOCK *payload_reservation;
    FUNCTION_MARKER(0x8005D520, "RASHCDI.BIN");
    payload_reservation = resource_cache_storage.payload_reservation;
    if (payload_reservation)
        heap_release(payload_reservation);
    resource_cache_storage.payload_allocated = 0;
    actor_spatial_invalidate_road_cache();
    for (uint32 index = 0; index < 64; ++index)
    {
        resource_cache_storage.slots[index].road = (ROAD_BLOCK){0};
    }
}

uint32 resource_cache_release_selected(RESOURCE_CACHE_SLOT *const *selected_slots, uint32 selected_count)
{
    uint32 selection_idx;
    FUNCTION_MARKER(0x80023358, "SLUS_010.53");
    for (selection_idx = 0; ((sint32)selection_idx) < ((sint32)selected_count); ++selection_idx)
    {
        RESOURCE_CACHE_SLOT *cache_slot = selected_slots[selection_idx];
        release_idx(cache_slot->idx);
    }
    return selection_idx < selected_count;
}

uint32 resource_cache_borrow_payload(uint8 **payload_out, uint32 *bytes_out)
{
    FUNCTION_MARKER(0x80030810, "SLUS_010.53");
    uint8 *payload;
    if (!resource_cache_storage.payload_allocated)
        return 0;
    payload = resource_cache_storage.payload;
    if (!payload)
        return 0;
    *payload_out = payload;
    *bytes_out = resource_cache_storage.entry_count << 14;
    return 1;
}

static uint32 cache_uninstall_hook(uint32 unused)
{
    FUNCTION_MARKER(0x80023868, "SLUS_010.53");
    return 0;
}

uint32 road_select_cache_block(const ROAD_POSITION *input, uint32 step)
{
    FUNCTION_MARKER(0x80030410, "SLUS_010.53");
    uint32 tag = input->route_key, position;
    uint32 reference = ((uint16)cameras[0].spatial.road_position.route_key);
    if (!(tag >> 16))
    {
        position = fixed_asr(input->progress, 10);
        step = (sint16)step;
        if (step && (tag & 0xFFFF) == reference)
        {
            uint32 target = fixed_asr(cameras[0].spatial.road_position.progress, 10), adjusted;
            if (((sint32)position) < ((sint32)target))
            {
                adjusted = position + step;
                if (((sint32)target) < ((sint32)adjusted))
                    adjusted = target;
            }
            else
            {
                adjusted = position - step;
                if (((sint32)adjusted) < ((sint32)target))
                    adjusted = target;
            }
            position = adjusted;
        }
        tag = (uint16)input->route_key;
    }
    else
    {
        const RESOURCE_GRAPH_JUNCTION *junction = resource_graph_find_junction(tag & 0xFFFF);
        const RESOURCE_GRAPH_ROAD *entry_road;
        tag = junction->links[0].road_id;
        entry_road = resource_graph_find_road(tag);
        position = ((sint32)((uint32)junction->links[0].direction)) > 0 ? 1 : entry_road->length - 1;
    }
    return find_range(tag, position);
}

static void swap_material_ids(uint32 material_ids[3], RESOURCE_PAGE *pages[3], uint32 material_idx0, uint32 material_idx1);

static void eviction_hook(sint32 page_token);

static const RESOURCE_TEXTURE_PLACEMENT texture_placements[2][22] = {
    {
     {0, 0, 6}, {0, 0, 6}, {0, 0, 9}, {0, 0, 9}, {0, 0, 11},            {0, 16, 13},                      {0, 64, 13},             {0, 0, 13},  {0, 0, 14},  {0, 0, 22}, {0, 0, 29},   {0, 0, 12}, {0, 192, 11}, {0, 128, 25}, {0, 0, 26}, {0, 0, 27},  {0, 0, 15},    {0, 224, 15}, {0, 180, 31}, {0, 160, 15}, {0, 0, 22}, {0, 64, 13},
     },
    {
     {0, 0, 6},         {0, 0, 11},                          {0, 0, 8},                       {0, 0, 13},              {0, 0, 24}, {0, 16, 25}, {0, 64, 25}, {0, 0, 25}, {0, 128, 25}, {0, 0, 22}, {0, 0, 30}, {0, 0, 255}, {0, 192, 24},   {0, 0, 26},    {0, 0, 27},  {0, 0, 28}, {0, 0, 15}, {0, 224, 15},  {0, 180, 31},    {0, 160, 15},    {0, 0, 22}, {0, 64, 25},
     },
};

static const RESOURCE_CLUT_PLACEMENT clut_placements[2][22] = {
    {
     {48, 224, 1, 16}, {48, 224, 1, 16}, {48, 96, 1, 16}, {48, 96, 1, 16}, {-1, -1, 255, 255},                  {16, 123, 3, 16},                                   {16, 123, 3, 16},                      {16, 123, 3, 16}, {0, 0, 4, 16},    {-1, -1, 255, 255}, {0, 255, 3, 128}, {0, 255, 3, 128}, {-1, -1, 255, 255}, {0, 250, 4, 16},    {0, 255, 3, 128},    {0, 255, 3, 128}, {-1, -1, 255, 255}, {-1, -1, 255, 255}, {-1, -1, 255, 255}, {-1, -1, 255, 255}, {-1, -1, 255, 255},   {-1, -1, 255, 255},
     },
    {
     {48, 224, 1, 16},                {48, 224, 1, 16},                                        {48, 96, 1, 16},                                    {48, 96, 1, 16},                    {-1, -1, 255, 255}, {16, 123, 3, 16}, {16, 123, 3, 16}, {16, 123, 3, 16}, {0, 128, 4, 16}, {-1, -1, 255, 255},   {0, 255, 3, 128},    {0, 255, 3, 128},  {-1, -1, 255, 255},  {0, 122, 4, 16}, {0, 255, 3, 128}, {0, 255, 3, 128}, {-1, -1, 255, 255},   {-1, -1, 255, 255},     {-1, -1, 255, 255},     {-1, -1, 255, 255},   {-1, -1, 255, 255}, {-1, -1, 255, 255},
     },
};

const RESOURCE_TEXTURE_PLACEMENT *resource_texture_layout(uint32 players)
{
    return texture_placements[players == 2];
}

const RESOURCE_CLUT_PLACEMENT *resource_clut_layout(uint32 players)
{
    return clut_placements[players == 2];
}

RESOURCE_PAGE_STATE resource_page_state;

void resource_pages_reset(void)
{
    resource_page_state = (RESOURCE_PAGE_STATE){0};
}

void resource_page_bindings_init(uint32 players)
{
    uint32 group, player;
    const RESOURCE_TEXTURE_PLACEMENT *table = resource_texture_layout(players);

    for (group = 0; group < 3; ++group)
    {
        for (player = 0; (sint32)player < (sint32)players; ++player)
        {
            RESOURCE_PAGE_BINDING *binding = &resource_page_state.low[player][group];
            binding->resource_id = 0xFFFFFFFF;
            binding->tpage = (((table[player].page_flags & 15) << 6) + ((group & 15) << 6) & 1023) >> 6;
        }
    }
    for (group = 0; group < 4; ++group)
    {
        for (player = 0; (sint32)player < (sint32)players; ++player)
        {
            RESOURCE_PAGE_BINDING *binding = &resource_page_state.high[player][group];
            binding->resource_id = 0xFFFFFFFF;
            binding->tpage = (((table[2 + player].page_flags & 15) << 6) + (32 * group & 960) & 1023) >> 6;
        }
    }
}

static uint32 store_vram(uint32 *output, uint32 x, uint32 y)
{
    PSX_RECT rectangle = {(sint16)x, (sint16)y, 64, 128};
    return StoreImage(&rectangle, output);
}

static uint32 move_vram(uint32 source_x, uint32 source_y, uint32 height, uint32 destination_x)
{
    uint32 row;
    uint8 *vram = (uint8 *)VRAM;
    for (row = 0; row < height; ++row)
    {
        memmove(vram + (row * 1024 + destination_x) * 2, vram + ((source_y + row) * 1024 + source_x) * 2, 128);
    }
    return 0;
}

uint32 resource_page_find_binding(uint32 mode, uint32 id, uint32 group)
{
    FUNCTION_MARKER(0x800335B4, "SLUS_010.53");
    sint32 count = (mode ? resource_page_state.page_count[RESOURCE_PAGE_HIGH_IDS] : resource_page_state.page_count[RESOURCE_PAGE_LOW_IDS]);
    uint32 index;
    RESOURCE_PAGE_BINDING *record = mode ? resource_page_state.high[group] : resource_page_state.low[group];
    for (index = 0; ((sint32)index) < count; ++index, ++record)
    {
        if (record->resource_id == id)
            return index;
    }
    return 0xFFFFFFFF;
}

static void resource_page_upload(uint32 channel, RESOURCE_PAGE *page, uint32 *pixels0, uint32 *pixels1, uint32 group)
{
    FUNCTION_MARKER(0x8002227C, "SLUS_010.53");
    uint32 count = cur_session->player_count, kind = page->resource_id >> 15;
    const RESOURCE_TEXTURE_PLACEMENT *config;
    uint32 bits, parity;
    RESOURCE_PAGE_BINDING *binding;
    PSX_RECT rect;
    if (kind > 1)
        return;
    config = &resource_texture_layout(count)[group + (kind ? 2 : 0)];
    bits = config->page_flags;
    rect.w = 64;
    rect.h = 128;
    if (!kind)
    {
        rect.x = (sint16)(((channel & 15) + (bits & 15)) << 6);
        rect.y = 0;
        gpu_upload_native(&rect, pixels0);
        rect.y = (sint16)(rect.y + 128);
        gpu_upload_native(&rect, pixels1);
    }
    else
    {
        parity = (channel & 1) << 7;
        rect.x = (sint16)(((bits & 15) << 6) + (channel << 5 & 0x3C0));
        rect.y = (sint16)(config->v + ((bits & 16) << 4) + parity);
        gpu_upload_native(&rect, pixels0);
        binding = &resource_page_state.high[group][channel];
        binding->offset_low = 0;
        binding->v_offset = (uint8)parity;
    }
    page->channel = channel;
    return;
}

static uint32 resource_page_readback(uint32 page, uint32 mode, uint32 *pixels, uint32 *lower_half_pixels, uint32 table_index)
{
    uint32 table_page = cur_session->player_count;
    uint32 kind = mode >> 15;
    const RESOURCE_TEXTURE_PLACEMENT *entry;
    uint32 x;

    FUNCTION_MARKER(0x80022484, "SLUS_010.53");
    if (kind == 0)
    {
        entry = &resource_texture_layout(table_page)[table_index];
        x = ((page & 15) + (entry->page_flags & 15)) << 6;
        store_vram(pixels, x, 0);
        return store_vram(lower_half_pixels, x, 128);
    }
    if (kind == 1)
    {
        entry = &resource_texture_layout(table_page)[2 + table_index];
        return store_vram(pixels, ((entry->page_flags & 15) << 6) + (page << 5 & 0x3C0), entry->v + ((entry->page_flags & 0x10) << 4) + ((page & 1) << 7));
    }
    return 1;
}

static uint32 park(uint32 page, uint32 mode, uint32 table_index)
{
    uint32 table_page = cur_session->player_count;
    const RESOURCE_TEXTURE_PLACEMENT *placements = resource_texture_layout(table_page);
    uint32 destination_x = ((placements[0].page_flags & 15) << 6) + 256;
    uint32 kind = mode >> 15;
    const RESOURCE_TEXTURE_PLACEMENT *entry;

    FUNCTION_MARKER(0x800225E0, "SLUS_010.53");
    if (kind == 0)
    {
        resource_page_state.low[table_index][page].resource_id = 0xFFFFFFFF;
        entry = &placements[table_index];
        return move_vram(((page & 15) + (entry->page_flags & 15)) << 6, 0, 256, destination_x);
    }
    if (kind == 1)
    {
        resource_page_state.high[table_index][page].resource_id = 0xFFFFFFFF;
        entry = &placements[2 + table_index];
        return move_vram(((entry->page_flags & 15) << 6) + (page << 5 & 0x3C0), entry->v + ((entry->page_flags & 0x10) << 4) + ((page & 1) << 7), 128, destination_x);
    }
    return 1;
}

static void release_binding(sint32 index, uint32 mode, uint32 group)
{
    FUNCTION_MARKER(0x80033634, "SLUS_010.53");
    if (index >= 0)
    {
        RESOURCE_PAGE_BINDING *entry = (mode != 0 ? resource_page_state.high[group] : resource_page_state.low[group]) + index;
        entry->resource_id = 0xFFFFFFFF;
    }
    return;
}

void resource_page_clear(RESOURCE_PAGE *cached_page)
{
    uint32 range_idx;

    cached_page->resource_id = UINT32_MAX;
    cached_page->buffers[0] = 0;
    cached_page->buffers[1] = 0;
    cached_page->channel = UINT32_MAX;
    cached_page->token = UINT32_MAX;
    for (range_idx = 0; range_idx < 4; ++range_idx)
    {
        cached_page->ranges[range_idx].route = -1;
        cached_page->ranges[range_idx].first = -1;
        cached_page->ranges[range_idx].last = -1;
    }
}

void resource_page_sort_material_ids(uint32 page_ids[3], RESOURCE_PAGE *pages[3])
{
    FUNCTION_MARKER(0x80033DAC, "SLUS_010.53");
    if (((sint32)page_ids[1]) < 0)
        return;
    if (((sint32)page_ids[0]) < ((sint32)page_ids[1]))
        swap_material_ids(page_ids, pages, 0, 1);
    if (((sint32)page_ids[2]) < 0)
        return;
    if (((sint32)page_ids[1]) < ((sint32)page_ids[2]))
    {
        swap_material_ids(page_ids, pages, 1, 2);
        if (((sint32)page_ids[0]) < ((sint32)page_ids[1]))
            swap_material_ids(page_ids, pages, 0, 1);
    }
}

uint32 resource_page_bind_high_material(RESOURCE_MATERIAL *material, const uint32 page_ids[3], RESOURCE_PAGE *const pages[3], uint32 player)
{
    FUNCTION_MARKER(0x8002289C, "SLUS_010.53");
    uint32 source_page = material->source_page, candidate_page_id = page_ids[0], page_idx = 0;
    const uint32 *page_id = page_ids;
    RESOURCE_PAGE *page;
    uint32 channel;
    uint32 player_count;
    uint32 page_flags;
    uint32 clut;
    while (((sint32)source_page) < ((sint32)candidate_page_id))
    {
        ++page_id;
        candidate_page_id = *page_id;
        ++page_idx;
    }
    source_page = material->source_page;
    candidate_page_id = page_ids[page_idx];
    if (source_page != candidate_page_id)
        page_idx = 0;
    page = pages[page_idx];
    channel = page->channel;
    RESOURCE_PAGE_BINDING *binding = &resource_page_state.high[player][channel];
    material->v_offset = binding->v_offset;
    material->page = binding->tpage;
    player_count = cur_session->player_count;
    uint32 layout_flags = resource_texture_layout(player_count)[player + 2].page_flags;
    page_flags = (((sint32)channel) >> 1) + layout_flags;
    clut = (((page_flags & 16) << 4) + ((channel & 1) << 7) + material->texture_index + 96) << 6 | (page_flags & 15) << 2 | 3;
    material->clut = (uint16)clut;
    return clut;
}

uint32 resource_page_bind_low_material(RESOURCE_MATERIAL *material, const uint32 page_ids[3], RESOURCE_PAGE *const pages[3], uint32 player)
{
    FUNCTION_MARKER(0x80022758, "SLUS_010.53");
    sint32 source_page = material->source_page;
    sint32 candidate_page_id = page_ids[0];
    uint32 player_count;
    const uint32 *page_id = page_ids;
    RESOURCE_PAGE *page;
    uint32 page_idx = 0, channel;
    const RESOURCE_CLUT_PLACEMENT *clut_placement;
    uint32 tex_idx, columns, clut_row, column_offset, clut_x, clut_y, clut_x_bits;
    player_count = cur_session->player_count;
    while (source_page < candidate_page_id)
    {
        ++page_id;
        candidate_page_id = *page_id;
        ++page_idx;
    }
    if ((uint32)material->source_page != page_ids[page_idx])
        page_idx = 0;
    page = pages[page_idx];
    channel = page->channel;
    RESOURCE_PAGE_BINDING *binding = &resource_page_state.low[player][channel];
    material->page = binding->tpage;
    clut_placement = &resource_clut_layout(player_count)[player];
    tex_idx = material->texture_index;
    columns = clut_placement->columns;
    clut_row = columns ? tex_idx / columns : UINT32_MAX;
    column_offset = (columns ? tex_idx % columns : tex_idx) * clut_placement->column_stride;
    uint32 page_flags = resource_texture_layout(player_count)[player].page_flags;
    clut_y = clut_placement->y;
    clut_x = ((channel & 15) + (page_flags & 15)) << 6;
    clut_y = (clut_y + clut_row) << 6;
    clut_x += clut_placement->x + column_offset;
    clut_x_bits = ((sint32)clut_x) >> 4 & 63;
    material->clut = (uint16)(clut_y | clut_x_bits);
    return clut_x_bits;
}

static void swap_material_ids(uint32 material_ids[3], RESOURCE_PAGE *pages[3], uint32 material_idx0, uint32 material_idx1)
{
    uint32 material_id1, material_id0;
    RESOURCE_PAGE *page1, *page0;

    FUNCTION_MARKER(0x80033D70, "SLUS_010.53");
    material_id1 = material_ids[material_idx1];
    material_id0 = material_ids[material_idx0];
    material_ids[material_idx0] = material_id1;
    material_ids[material_idx1] = material_id0;
    page1 = pages[material_idx1];
    page0 = pages[material_idx0];
    pages[material_idx0] = page1;
    pages[material_idx1] = page0;
}

uint32 resource_page_find_idx(uint32 resource_id, uint32 player_idx)
{
    FUNCTION_MARKER(0x80022218, "SLUS_010.53");
    uint32 page_idx = 24 * player_idx;
    sint32 page_end_idx = page_idx + 24;
    RESOURCE_PAGE *cached_page = resource_page_state.records + page_idx;
    while (((sint32)page_idx) < page_end_idx)
    {
        if (cached_page->resource_id == resource_id)
            return page_idx;
        ++page_idx;
        ++cached_page;
    }
    return 0xFFFFFFFF;
}

static uint32 resource_page_install(uint32 resource_id, uint32 *pixels, uint32 page_kind, uint32 lower_half, uint32 header_token, const RESOURCE_ROUTE_RANGE route_ranges[4], uint32 group)
{
    FUNCTION_MARKER(0x80034DEC, "SLUS_010.53");
    hd_source_page_capture(resource_id, pixels, page_kind, lower_half);
    uint32 page_idx = resource_page_find_idx(resource_id, group), binding_idx;
    RESOURCE_PAGE *page;
    if (page_idx == 0xFFFFFFFF)
    {
        page_idx = resource_page_find_idx(0xFFFFFFFF, group);
        if (page_idx == 0xFFFFFFFF)
            return 0;
    }
    else
    {
        page = resource_page_state.records + page_idx;
        if (!page_kind && (!lower_half && page->buffers[0] || lower_half == 1 && page->buffers[1]) || page_kind == 1 && page->buffers[0] || page->channel != 0xFFFFFFFF)
            return 3;
    }
    page = resource_page_state.records + page_idx;
    page->resource_id = resource_id;
    if (!page_kind)
    {
        page->kind = 0;
        page->buffers[lower_half ? 1 : 0] = pixels;
    }
    else
    {
        page->buffers[0] = pixels;
        page->kind = page_kind;
    }
    page->token = header_token;
    resource_route_decode(page->ranges, (const uint8 *)route_ranges);
    scene_resources_link_page(page, page_kind, group);
    if (page_kind != 1 && (page_kind || !page->buffers[0] || !page->buffers[1]))
        return 1;
    binding_idx = resource_page_find_binding(page_kind, resource_id, group);
    if (((sint32)binding_idx) < 0)
    {
        binding_idx = resource_page_find_binding(page_kind, 0xFFFFFFFF, group);
        if (binding_idx != 0xFFFFFFFF)
            resource_page_bind(binding_idx, page_idx, page_kind, group);
    }
    return 1;
}

uint32 resource_page_install_high(uint32 *pixels, uint32 resource_id, uint32 header_token, const RESOURCE_ROUTE_RANGE route_ranges[4], uint32 group)
{
    FUNCTION_MARKER(0x80032C6C, "SLUS_010.53");
    return resource_page_install(resource_id >> 16 & 0x8000 | resource_id >> 13 & 0x7C00 | resource_id & 0x3FF | 0x8000, pixels, 1, 0, header_token, route_ranges, group);
}

uint32 resource_page_install_low(uint32 *pixels, uint32 resource_id, uint32 lower_half, uint32 header_token, const RESOURCE_ROUTE_RANGE route_ranges[4], uint32 group)
{
    FUNCTION_MARKER(0x80032CC8, "SLUS_010.53");
    return resource_page_install(resource_id >> 16 & 0x8000 | resource_id >> 13 & 0x7C00 | resource_id & 0x3FF, pixels, 0, lower_half != 0, header_token, route_ranges, group);
}

uint32 resource_page_bind(uint32 channel, uint32 page_idx, uint32 page_kind, uint32 group)
{
    FUNCTION_MARKER(0x80033B50, "SLUS_010.53");
    RESOURCE_PAGE *page = resource_page_state.records + page_idx;
    uint32 resource_id, mapped_id_pair;
    RESOURCE_PAGE_BINDING *binding;
    uint32 *mapped_id;
    if (!page->buffers[0])
        return 1;
    if (page->buffers[1] && !page_kind)
    {
        resource_page_upload(channel, page, page->buffers[0], page->buffers[1], group);
        resource_cache_release_buffer(page->buffers[0]);
        resource_cache_release_buffer(page->buffers[1]);
        binding = &resource_page_state.low[group][channel];
        page->buffers[0] = 0;
        page->buffers[1] = 0;
        page->channel = channel;
        mapped_id = resource_page_state.mapped_ids + (binding->tpage & 31);
        *mapped_id = page->resource_id;
        binding->resource_id = page->resource_id;
        scene_resources_bind_materials(0, group);
    }
    else if (page->buffers[0] && page_kind == 1)
    {
        resource_page_upload(channel, page, page->buffers[0], page->buffers[1], group);
        resource_cache_release_buffer(page->buffers[0]);
        page->buffers[0] = 0;
        page->buffers[1] = 0;
        page->channel = channel;
        binding = &resource_page_state.high[group][channel];
        mapped_id = resource_page_state.mapped_ids + (binding->tpage & 31);
        resource_id = page->resource_id;
        if (channel & 1)
            *mapped_id = *mapped_id & 0xFFFF0000 | resource_id;
        else
        {
            mapped_id_pair = (uint16)*mapped_id | resource_id << 16;
            *mapped_id = mapped_id_pair;
            binding->tpage |= 0x800;
        }
        binding->resource_id = page->resource_id;
        scene_resources_bind_materials(1, group);
    }
    return 1;
}

uint32 resource_pages_evict_behind(uint32 player_index)
{
    RESOURCE_PAGE *page = resource_page_state.records + 24 * player_index;
    uint32 page_idx;

    FUNCTION_MARKER(0x80033198, "SLUS_010.53");
    for (page_idx = 0; page_idx != 24; ++page_idx, ++page)
    {
        uint32 page_id = page->resource_id;

        if ((sint32)page_id < 0)
            continue;
        if ((sint32)resource_route_classify_player(page_id, page->ranges, player_index) < 0)
        {
            uint32 resource_id = (page_id & 0x8000) << 16 | (page_id & 0x7C00) << 13 | page_id & 0x3FF;

            if (page->kind == 0)
                resource_page_uninstall_packed(resource_id, player_index);
            else
                resource_page_uninstall_high(resource_id, player_index);
        }
    }
    return 0;
}

static sint32 resource_page_uninstall(sint32 resource_id, uint32 player_idx)
{
    uint32 page_idx;
    RESOURCE_PAGE *cached_page;

    FUNCTION_MARKER(0x80034D38, "SLUS_010.53");
    page_idx = resource_page_find_idx(resource_id, player_idx);
    if (page_idx == 0xFFFFFFFF)
        return -1;
    scene_resources_unlink_page(resource_id, player_idx);
    cached_page = resource_page_state.records + page_idx;
    release_binding(cached_page->channel, cached_page->kind, player_idx);
    resource_page_clear(cached_page);
    return 1;
}

sint32 resource_page_evict_binding(uint32 binding_idx, uint32 high_page, uint32 page_idx, uint32 player_idx)
{
    RESOURCE_PAGE_BINDING *binding;
    uint32 resource_id;
    RESOURCE_PAGE *cached_page = resource_page_state.records + page_idx;
    uint32 acquire_success;
    uint32 *pixel_buffers[2] = {NULL, NULL};
    uint32 cache_indices[2] = {0};
    uint32 found_page_idx;

    FUNCTION_MARKER(0x80033770, "SLUS_010.53");
    binding = (high_page != 0 ? resource_page_state.high[player_idx] : resource_page_state.low[player_idx]) + binding_idx;
    resource_id = binding->resource_id;
    if (resource_id == 0xFFFFFFFF)
        return 1;
    scene_resources_unbind_page(resource_id, high_page != 0, player_idx);
    if (high_page != 0)
        acquire_success = resource_cache_acquire_single(pixel_buffers, cache_indices, player_idx);
    else
        acquire_success = resource_cache_acquire_pair(pixel_buffers, pixel_buffers + 1, cache_indices, cache_indices + 1, player_idx);
    cached_page->channel = 0xFFFFFFFF;
    if (acquire_success != 0)
    {
        if (high_page != 0)
        {
            resource_page_readback(binding_idx, resource_id, pixel_buffers[0], 0, player_idx);
            binding->resource_id = 0xFFFFFFFF;
            cached_page->buffers[0] = pixel_buffers[0];
            resource_cache_refresh_id(cache_indices[0]);
        }
        else
        {
            resource_page_readback(binding_idx, resource_id, pixel_buffers[0], pixel_buffers[1], player_idx);
            binding->resource_id = 0xFFFFFFFF;
            cached_page->buffers[1] = pixel_buffers[1];
            cached_page->buffers[0] = pixel_buffers[0];
            resource_cache_refresh_pair_ids(cache_indices[0], cache_indices[1]);
        }
        return 1;
    }
    if (cur_session->player_count == 2)
    {
        resource_page_state.low[0][2].resource_id = resource_id;
        park(binding_idx, resource_id, player_idx);
        return -1;
    }
    found_page_idx = resource_page_find_idx(resource_id, player_idx);
    eviction_hook(resource_page_state.records[found_page_idx].token);
    resource_page_uninstall(resource_id, player_idx);
    return -1;
}

sint32 resource_page_restore_parked(uint32 high_page, uint32 player_idx)
{
    uint32 *pixel_buffers[2] = {NULL, NULL};
    uint32 cache_indices[2] = {0};
    uint32 parked_resource_id = resource_page_state.low[0][2].resource_id;
    uint32 page_idx = resource_page_find_idx(parked_resource_id, player_idx);
    uint32 acquire_success;
    RESOURCE_PAGE *cached_page;

    FUNCTION_MARKER(0x800339F8, "SLUS_010.53");
    if ((sint32)page_idx < 0)
        return -1;
    if (parked_resource_id == 0xFFFFFFFF)
        return 1;
    if (high_page != 0)
        acquire_success = resource_cache_acquire_single(pixel_buffers, cache_indices, player_idx);
    else
        acquire_success = resource_cache_acquire_pair(pixel_buffers, pixel_buffers + 1, cache_indices, cache_indices + 1, player_idx);
    if (acquire_success == 0)
        return -1;
    cached_page = resource_page_state.records + page_idx;
    if (high_page != 0)
    {
        resource_page_readback(4, parked_resource_id, pixel_buffers[0], 0, 0);
        resource_page_state.low[0][2].resource_id = 0xFFFFFFFF;
        cached_page->channel = 0xFFFFFFFF;
        cached_page->buffers[0] = pixel_buffers[0];
        resource_cache_refresh_id(cache_indices[0]);
    }
    else
    {
        resource_page_readback(4, parked_resource_id, pixel_buffers[0], pixel_buffers[1], 0);
        resource_page_state.low[0][2].resource_id = 0xFFFFFFFF;
        cached_page->channel = 0xFFFFFFFF;
        cached_page->buffers[1] = pixel_buffers[1];
        cached_page->buffers[0] = pixel_buffers[0];
        resource_cache_refresh_pair_ids(cache_indices[0], cache_indices[1]);
    }
    return 1;
}

sint32 resource_page_find_unbound_idx(uint32 owner, sint32 group)
{
    sint32 index = 24 * group;
    sint32 end = index + 24;
    RESOURCE_PAGE *entry = resource_page_state.records + 24 * group;

    FUNCTION_MARKER(0x8003328C, "SLUS_010.53");
    while (index < end)
    {
        if (entry->kind == owner && entry->channel == 0xFFFFFFFF)
            return index;
        ++index;
        ++entry;
    }
    return -1;
}

sint32 resource_page_choose_binding(uint32 mode, uint32 group)
{
    sint32 slot_count = (mode != 0 ? resource_page_state.page_count[RESOURCE_PAGE_HIGH_IDS] : resource_page_state.page_count[RESOURCE_PAGE_LOW_IDS]);
    RESOURCE_PAGE_BINDING *slots = mode != 0 ? resource_page_state.high[group] : resource_page_state.low[group];
    sint32 slot;

    FUNCTION_MARKER(0x8003348C, "SLUS_010.53");
    for (slot = 0; slot < slot_count; ++slot)
    {
        if (slots[slot].resource_id == 0xFFFFFFFF)
            return slot;
    }
    for (slot = 0; slot < slot_count; ++slot)
    {
        uint32 owner = slots[slot].resource_id;
        if (owner != 0xFFFFFFFF && scene_resources_use_page(owner, scene_state.selection.indices[group], scene_state.selection.selected_count[group], mode) == 0)
            return slot;
    }
    return -1;
}

static void eviction_hook(sint32 page_token)
{
    FUNCTION_MARKER(0x80030CB8, "SLUS_010.53");
    (void)(page_token >> 1);
}

uint32 resource_page_uninstall_high(uint32 resource_id, uint32 player_idx)
{
    FUNCTION_MARKER(0x80032938, "SLUS_010.53");
    resource_page_uninstall((resource_id | 0x80000000) >> 13 & 0x7C00 | 0x8000 | resource_id & 0x3FF, player_idx);
    return 1;
}

uint32 resource_page_uninstall_packed(uint32 packed, uint32 player_idx)
{
    sint32 resource_id = packed >> 16 & 0x8000 | packed >> 13 & 0x7C00 | packed & 0x3FF;

    FUNCTION_MARKER(0x8003297C, "SLUS_010.53");
    resource_page_uninstall(resource_id, player_idx);
    return 1;
}

static void reset_current(void);
static uint32 reset_position(RESOURCE_ROUTE_POSITION *address);
static uint32 resource_route_preload(const char *name);
static uint32 open_stream(void);
static uint32 seek_stream(uint32 offset);
static void select_player(uint32 index);
static uint32 update_position(void);
static uint32 save_position(RESOURCE_ROUTE_POSITION *output);
static void update_stream(void);
static uint32 resource_routes_dispatch(void);
static uint32 resource_scene_routes_load(const char *name);
static uint32 resource_stream_index_load(RESOURCE_STREAM_INDEX *output, const char *name);

typedef struct GRAPH_FILE_HEADER
{
    uint32 tag, bytes, stamp;
    uint32 junction_count, road_count;
    uint32 junction_offset, road_offset;
} GRAPH_FILE_HEADER;

static void bind_graph_file(RESOURCE_GRAPH *graph)
{
    const GRAPH_FILE_HEADER *header;
    uint32 i;
    FUNCTION_MARKER(0x80024610, "SLUS_010.53");
    XASSERT(graph->file && graph->file_bytes >= sizeof(GRAPH_FILE_HEADER) && !((uintptr)graph->file & 3u));

    header = (const GRAPH_FILE_HEADER *)graph->file;
    XASSERT(!(header->junction_offset & 3u) && header->junction_offset <= graph->file_bytes && header->junction_count <= (graph->file_bytes - header->junction_offset) / sizeof(RESOURCE_GRAPH_JUNCTION));

    XASSERT(!(header->road_offset & 3u) && header->road_offset <= graph->file_bytes && header->road_count <= (graph->file_bytes - header->road_offset) / sizeof(RESOURCE_GRAPH_ROAD));

    graph->junctions = (const RESOURCE_GRAPH_JUNCTION *)(graph->file + header->junction_offset);
    graph->roads = (const RESOURCE_GRAPH_ROAD *)(graph->file + header->road_offset);
    graph->junction_count = header->junction_count;
    graph->road_count = header->road_count;
    for (i = 0; i < graph->junction_count; ++i)
    {
        uint32 count = graph->junctions[i].link_count;
        XASSERT(count <= 4u);
    }
}

uint32 resource_graph_load(void)
{
    RESOURCE_GRAPH *graph = &resource_route_state.graph;
    const char *name = course_asset_players(cur_session) == 2 ? "STREAM2.GRF" : "STREAM1.GRF";
    uint32 handle, size, read_bytes;
    FUNCTION_MARKER(0x800244E0, "SLUS_010.53");
    handle = data_file_open_asset(name);
    size = data_file_get_size(handle);
    XASSERT((sint32)size >= (sint32)sizeof(GRAPH_FILE_HEADER));

    if (!graph->reservation_ref)
    {
        graph->reservation_ref = heap_alloc(size, 0);
        graph->capacity = size;
        if (graph->reservation_ref)
        {
            graph->file = malloc(graph->capacity);
            XASSERT(graph->file);
        }
    }
    XASSERT(graph->reservation_ref && size <= graph->capacity);

    read_bytes = data_file_read_bytes(handle, graph->file, size);
    data_file_close_handle(handle);
    XASSERT(read_bytes == size);

    graph->file_bytes = size;
    bind_graph_file(graph);
    return ((const GRAPH_FILE_HEADER *)graph->file)->stamp;
}

void resource_graph_release(void)
{
    HEAP_BLOCK *handle = resource_route_state.graph.reservation_ref;
    FUNCTION_MARKER(0x800245B4, "SLUS_010.53");
    if (handle)
        heap_release(handle);
    free(resource_route_state.graph.file);
    resource_route_state.graph = (RESOURCE_GRAPH){0};
    resource_route_state.contexts[0].road = NULL;
    resource_route_state.contexts[1].road = NULL;
}

static const void *graph_record(const void *table, uint32 displacement, uint32 bytes)
{
    const RESOURCE_GRAPH *graph = &resource_route_state.graph;
    uintptr table_address = (uintptr)table, file_address = (uintptr)graph->file;
    sint64 offset;
    XASSERT(graph->file && table && table_address >= file_address && table_address - file_address <= graph->file_bytes);

    offset = (sint64)(table_address - file_address) + (sint32)displacement;
    XASSERT(offset >= 0 && (uint64)offset <= graph->file_bytes && bytes <= graph->file_bytes - (uint32)offset);

    XASSERT(!((uint32)offset & 3u) && ((uint32)offset >= 28u || (uint32)offset + bytes <= 20u));

    return graph->file + (uint32)offset;
}

const RESOURCE_GRAPH_ROAD *resource_graph_find_road(uint32 index)
{
    FUNCTION_MARKER(0x800245DC, "SLUS_010.53");
    return graph_record(resource_route_state.graph.roads, index << 4, sizeof(RESOURCE_GRAPH_ROAD));
}

const RESOURCE_GRAPH_JUNCTION *resource_graph_find_junction(uint32 index)
{
    const RESOURCE_GRAPH_JUNCTION *junction;
    uint32 count;
    FUNCTION_MARKER(0x800245F4, "SLUS_010.53");
    junction = graph_record(resource_route_state.graph.junctions, (index + (index << 2)) << 3, sizeof(*junction));
    count = junction->link_count;
    XASSERT(count <= 4u);

    return junction;
}

void resource_route_decode(RESOURCE_ROUTE_RANGE ranges[4], const uint8 encoded[24])
{
    _Static_assert(sizeof(RESOURCE_ROUTE_RANGE) == 6, "Encoded route range size");
    memcpy(ranges, encoded, 4 * sizeof(*ranges));
}

static uint32 classify(uint32 resource_kind, const RESOURCE_ROUTE_RANGE ranges[4])
{
    RESOURCE_ROUTE_CONTEXT *route_context = resource_route_state.active;
    uint32 range_idx;
    sint32 route_id = route_context->route_id;
    sint32 position = route_context->position;

    FUNCTION_MARKER(0x800243EC, "SLUS_010.53");
    for (range_idx = 0; range_idx != 4; ++range_idx)
    {
        sint32 candidate_route_id = ranges[range_idx].route;

        if (candidate_route_id == -1)
            break;
        if (candidate_route_id == route_id)
        {
            sint32 range_min = ranges[range_idx].first;
            sint32 range_max = ranges[range_idx].last;

            if (position >= range_min && position <= range_max)
                return 0;
            if (((sint32)route_context->direction) > 0)
                return position < range_min ? 1 : UINT32_MAX;
            return range_max < position ? 1 : UINT32_MAX;
        }
    }
    return UINT32_MAX;
}

uint32 resource_route_classify_player(uint32 type, const RESOURCE_ROUTE_RANGE ranges[4], uint32 player_index)
{
    uint32 prev_player_idx = resource_route_state.active->player_idx;
    uint32 range_relation;

    FUNCTION_MARKER(0x80023900, "SLUS_010.53");
    select_player(player_index);
    range_relation = classify(type, ranges);
    select_player(prev_player_idx);
    return range_relation;
}

uint32 scene_route_ranges_exclude_player(const RESOURCE_STREAM_ROUTE_RANGE *candidates, uint32 player)
{
    const ROAD_POSITION *position;
    sint32 index;

    FUNCTION_MARKER(0x8009F054, "RASHCDG.BIN");
    if (!candidates)
        return 1;
    XASSERT(player < SESSION_PLAYER_COUNT);

    const RIDER_ACTOR *rider = rider_actor_roots.players[player];
    XASSERT(rider);

    position = &rider->motion.spatial.road_position;
    if (position->route_key >> 16 == 1)
        return 0;
    for (index = 0; index < 4; ++index, ++candidates)
    {
        sint32 center;
        sint32 start_distance;
        sint32 end_distance;
        sint32 sign;

        if ((sint32)candidates->route_id_le < 0)
            break;
        if ((uint32)(sint32)candidates->route_id_le != (uint16)position->route_key)
            continue;
        center = (sint32)position->progress >> 10;
        start_distance = candidates->first_le - center;
        sign = start_distance >> 31;
        start_distance = start_distance + (uint32)sign ^ sign;
        if (start_distance < 19201)
            continue;
        end_distance = candidates->last_le - center;
        sign = end_distance >> 31;
        end_distance = end_distance + (uint32)sign ^ sign;
        if (end_distance >= 19201)
            return 1;
    }
    return 0;
}

RESOURCE_ROUTE_STATE resource_route_state;

static void resource_stream_index_close(RESOURCE_STREAM_INDEX *index)
{
    if (index->reservation_ref)
        heap_release(index->reservation_ref);
    free(index->data);
    *index = (RESOURCE_STREAM_INDEX){0};
}

static void scene_route_table_close(SCENE_ROUTE_TABLE *table)
{
    if (table->reservation_ref)
        heap_release(table->reservation_ref);
    free(table->entries);
    *table = (SCENE_ROUTE_TABLE){0};
}

void resource_routes_reset(void)
{
    free(resource_route_state.stream_index.data);
    free(resource_route_state.scene_table.entries);
    free(resource_route_state.graph.file);
    resource_route_state = (RESOURCE_ROUTE_STATE){0};
    resource_route_state.contexts[1].player_idx = 1;
    resource_route_state.active = resource_route_state.contexts;
}

void resource_routes_open(void)
{
    char name[16];
    SESSION_STATE *context;
    uint32 handle;
    uint32 stream_bytes;
    FUNCTION_MARKER(0x80023498, "SLUS_010.53");
    context = cur_session;
    sprintf(name, "STREAM%d.TOC", (sint32)course_asset_players(context));
    uint32 loaded = resource_stream_index_load(&resource_route_state.stream_index, name);
    XASSERT(loaded);
    context = cur_session;
    sprintf(name, "STREAM%d.RLS", (sint32)course_asset_players(context));
    if (!resource_scene_routes_load(name))
        scene_route_table_close(&resource_route_state.scene_table);
    context = cur_session;
    resource_route_state.scene_table.selected[1] = 0;
    resource_route_state.scene_table.selected[0] = 0;
    sprintf(name, "STREAM%d.STR", (sint32)course_asset_players(context));
    handle = data_file_open_asset(name);
    resource_route_state.stream_handle = handle;
    resource_route_state.stream_pos = 0;
    stream_bytes = data_file_get_size(handle);
    resource_route_state.stream_size = stream_bytes;
    select_player(0);
    reset_current();
    select_player(1);
    reset_current();
    resource_route_state.dispatch_idx = 0;
}

static void reset_current(void)
{
    FUNCTION_MARKER(0x80024354, "SLUS_010.53");
    RESOURCE_ROUTE_CONTEXT *address = resource_route_state.active;
    address->position_source = NULL;
    address->route_changed = 0;
    address->near_boundary = 0;
    address->preloading = 0;
    address->route_id = UINT32_MAX;
    address->next_route_id = UINT32_MAX;
    address->road = NULL;
    address->length = 0;
    address->reserved = 0;
    address->entered_boundary = 0;
    address->entered_interior = 0;
    reset_position(&address->previous);
    address = resource_route_state.active;
    address->distance = 0;
    address->range_end = 0;
    address->has_capacity = 0;
}

static uint32 reset_position(RESOURCE_ROUTE_POSITION *address)
{
    FUNCTION_MARKER(0x80023DA4, "SLUS_010.53");
    address->direction = 0;
    address->route_id = 0xffffffff;
    address->position = 0xffffffff;
    return 0xffffffff;
}

static uint32 set_position(uint32 route_id, uint32 route_position, uint32 direction)
{
    FUNCTION_MARKER(0x800235C8, "SLUS_010.53");
    uint32 player_count;
    uint32 player_idx = 0;
    RESOURCE_ROUTE_CONTEXT *route_context, *history_context;
    const RESOURCE_GRAPH_ROAD *road;
    uint32 more_players;
    if (!cur_session->player_count)
        return 0;
    do
    {
        select_player(player_idx);
        route_context = resource_route_state.active;
        route_context->route_id = route_id;
        route_context->position = route_position;
        route_context->direction = direction;
        road = resource_graph_find_road(route_id);
        route_context = resource_route_state.active;
        route_context->road = road;
        route_context->length = road->length >> 6;
        road = route_context->road;
        history_context = resource_route_state.active;
        route_context->next_route_id = road->junctions[((sint32)route_context->direction) > 0 ? 1 : 0];
        save_position(&history_context->previous);
        player_count = cur_session->player_count;
        ++player_idx;
        more_players = player_idx < player_count;
    } while (more_players);
    return more_players;
}

static uint32 preload(void)
{
    char name[16];
    SESSION_STATE *context;
    sint32 file_player_count;
    sint32 course_id;
    uint32 player_count;
    uint32 player_idx = 0;
    uint32 more_players;
    FUNCTION_MARKER(0x80023714, "SLUS_010.53");
    context = cur_session;
    file_player_count = course_asset_players(context);
    course_id = context->course_id;
    sprintf(name, "race%d_%ld.stp", file_player_count, (long)course_id);
    player_count = cur_session->player_count;
    if (!player_count)
        return player_count;
    do
    {
        select_player(player_idx);
        resource_route_preload(name);
        player_count = cur_session->player_count;
        ++player_idx;
        more_players = player_idx < player_count;
    } while (more_players);
    return more_players;
}

static uint32 resource_route_preload(const char *name)
{
    struct
    {
        uint8 prefix[20];
        uint32 stream_start, stream_size;
        uint8 metadata[8];
        uint32 resume_position;
    } header = {0};

    _Static_assert(sizeof(header) == 40, "Route preload header size");
    FUNCTION_MARKER(0x80024168, "SLUS_010.53");
    RESOURCE_ROUTE_CONTEXT *address;
    uint32 handle, flags, index = 0;
    handle = data_file_open_asset(name);
    if (((sint32)handle) < 0 || ((sint32)data_file_read_bytes(handle, &header, sizeof(header))) < 0)
        return 0;
    resource_stream_open_range(&resource_route_state.active->stream, handle, header.stream_start, header.stream_size);
    address = resource_route_state.active;
    flags = address->player_idx;
    address->source_mode = 0;
    address->preloading = 1;
    flags <<= 16;
    do
    {
        if (resource_stream_is_end(&resource_route_state.active->stream))
            break;
        resource_stream_dispatch(&resource_route_state.active->stream, 64, 0, flags);
        read_jobs_wait(2);
        if (read_jobs_wait(2))
        {
            read_jobs_shutdown(2);
            read_jobs_init();
        }
        ++index;
        resource_cache_process_queue();
    } while (((sint32)index) < 3);
    address = resource_route_state.active;
    address->preloading = 0;
    resource_stream_is_end(&address->stream);
    data_file_close_handle(handle);
    open_stream();
    seek_stream(header.resume_position);
    return 1;
}

static uint32 open_stream(void)
{
    FUNCTION_MARKER(0x80023DE4, "SLUS_010.53");
    RESOURCE_ROUTE_CONTEXT *route_context = resource_route_state.active;
    uint32 route_count, route_id;
    RESOURCE_STREAM_INDEX *stream_index;
    const RESOURCE_STREAM_INDEX_ROUTE *route_entry;
    uint32 route_idx = 0;
    uint32 stream_handle;
    uint32 stream_offset;
    uint32 stream_bytes;
    uint32 initial_range_end;
    if (route_context->source_mode == 1)
    {
        resource_stream_open_range(&route_context->stream, resource_route_state.stream_handle, 0, 0);
    }
    else if (!route_context->source_mode)
    {
        stream_index = &resource_route_state.stream_index;
        route_count = stream_index->route_count;
        route_id = route_context->route_id;
        route_entry = stream_index->routes;
        for (route_idx = 0; route_idx < route_count; ++route_idx)
        {
            if (route_entry[route_idx].route_id_le == route_id)
                break;
        }
        XASSERT(route_idx != route_count);
        route_context = resource_route_state.active;
        stream_handle = resource_route_state.stream_handle;
        route_entry += route_idx;
        if (((sint32)route_context->direction) > 0)
        {
            stream_offset = route_entry->ranges_le[0][0];
            stream_bytes = route_entry->ranges_le[0][1];
        }
        else
        {
            stream_offset = route_entry->ranges_le[1][0];
            stream_bytes = route_entry->ranges_le[1][1];
        }
        resource_stream_open_range(&route_context->stream, stream_handle, stream_offset, stream_bytes);
    }
    route_context = resource_route_state.active;
    route_context->distance = 0;
    initial_range_end = (uint32)((sint32)route_context->direction < 1) << 16;
    route_context->range_end = initial_range_end;
    return initial_range_end;
}

static uint32 seek_stream(uint32 stream_offset)
{
    FUNCTION_MARKER(0x800243BC, "SLUS_010.53");
    RESOURCE_ROUTE_CONTEXT *route_context = resource_route_state.active;
    uint32 stream_position = route_context->stream.origin, stream_limit = route_context->stream.limit, past_limit;
    stream_position += stream_offset;
    route_context->stream.position = stream_position;
    past_limit = stream_limit < stream_position;
    if (past_limit)
        route_context->stream.position = stream_limit;
    return past_limit;
}

static void select_player(uint32 index)
{
    FUNCTION_MARKER(0x8002379C, "SLUS_010.53");
    resource_route_state.active = resource_route_state.contexts + index;
}

static uint32 evict_behind(void)
{
    FUNCTION_MARKER(0x80023D7C, "SLUS_010.53");
    return resource_cache_evict_behind(resource_route_state.active->player_idx);
}

static void update_capacity(void)
{
    FUNCTION_MARKER(0x80023C4C, "SLUS_010.53");
    uint32 available_slots;
    RESOURCE_ROUTE_CONTEXT *route_context;
    available_slots = resource_cache_count_available(resource_route_state.active->player_idx);
    route_context = resource_route_state.active;
    if (available_slots && !(route_context->stream.flags & 2))
    {
        route_context->has_capacity = 1;
        return;
    }
    route_context->has_capacity = 0;
    return;
}

uint32 resource_routes_update(void)
{
    FUNCTION_MARKER(0x800237B8, "SLUS_010.53");
    uint32 player_idx = 0;
    while (player_idx < cur_session->player_count)
    {
        RESOURCE_ROUTE_CONTEXT *route_context;
        select_player(player_idx);
        update_position();
        route_context = resource_route_state.active;
        if (route_context->route_changed)
            resource_cache_update_route(route_context->route_id, 0, player_idx);
        ++player_idx;
        update_stream();
        evict_behind();
        update_capacity();
    }
    return resource_routes_dispatch();
}

uint32 resource_route_set_header_range(const RESOURCE_ROUTE_RANGE input[4], uint32 group)
{
    FUNCTION_MARKER(0x80023960, "SLUS_010.53");
    RESOURCE_ROUTE_CONTEXT *state = resource_route_state.contexts + group;
    uint32 id = state->route_id, i, range_distance;
    for (i = 0; i < 4; ++i)
    {
        if ((uint32)input[i].route == id)
            break;
    }
    if (i == 4)
        return 0;
    state->range_end = ((sint16)(((sint32)state->direction) > 0 ? input[i].first : input[i].last));
    range_distance = (((sint32)state->direction) > 0) ? state->range_end - state->position : state->position - state->range_end;
    state->distance = range_distance;
    return range_distance;
}

void resource_route_bind_position(uint32 index, const ROAD_POSITION *position)
{
    FUNCTION_MARKER(0x800235B0, "SLUS_010.53");
    XASSERT(index < 2);

    resource_route_state.contexts[index].position_source = position;
}

static uint32 update_position(void)
{
    RESOURCE_ROUTE_CONTEXT *route_context = resource_route_state.active;
    const ROAD_POSITION *road_position = route_context->position_source;
    XASSERT(road_position);

    uint32 route_flags = road_position->route_key >> 16;
    sint32 direction;
    sint32 position;

    FUNCTION_MARKER(0x80023A14, "SLUS_010.53");
    if (route_flags)
        return route_flags;
    position = (sint16)(road_position->progress >> 16);
    route_context->position = position;
    route_context->route_id = (uint16)road_position->route_key;
    direction = road_position->direction;
    direction = direction > 0 ? 1 : direction < 0 ? -1 : 0;
    route_context->direction = direction;
    route_context->distance = direction <= 0 ? route_context->position - route_context->range_end : route_context->range_end - route_context->position;
    route_context->route_changed = route_context->route_id != route_context->previous.route_id;
    route_context->direction_changed = route_context->previous.direction != (uint32)direction;
    if (route_context->route_changed || route_context->direction_changed)
    {
        const RESOURCE_GRAPH_ROAD *route = resource_graph_find_road(route_context->route_id);

        route_context->road = route;
        route_context->length = route->length >> 6;
        route_context->next_route_id = route->junctions[direction <= 0 ? 0 : 1];
    }
    if (route_context->near_boundary)
    {
        if (position >= 41 && position < ((sint32)route_context->length) - 40)
        {
            route_context->near_boundary = 0;
            route_context->entered_interior = 1;
        }
    }
    else if ((position < 41 || position >= ((sint32)route_context->length) - 40) && (route_context->route_changed || route_context->direction_changed || (position - ((sint32)route_context->previous.position)) * direction >= 0))
    {
        route_context->near_boundary = 1;
        route_context->entered_boundary = 1;
    }
    return save_position(&route_context->previous);
}

static uint32 save_position(RESOURCE_ROUTE_POSITION *snapshot)
{
    RESOURCE_ROUTE_CONTEXT *route_context = resource_route_state.active;
    uint32 route_position;

    FUNCTION_MARKER(0x80023DB8, "SLUS_010.53");
    snapshot->direction = route_context->direction;
    snapshot->route_id = route_context->route_id;
    route_position = route_context->position;
    snapshot->position = route_position;
    return route_position;
}

static void update_stream(void)
{
    RESOURCE_ROUTE_CONTEXT *route_context = resource_route_state.active;

    FUNCTION_MARKER(0x80023FBC, "SLUS_010.53");
    if (!route_context->route_changed && !route_context->direction_changed && !route_context->entered_boundary && !route_context->entered_interior)
        return;
    route_context = resource_route_state.active;
    if (route_context->source_mode == 0)
    {
        if (route_context->direction_changed)
        {
            const SCENE_ROUTE_ENTRY *route_entry;

            open_stream();
            route_context = resource_route_state.active;
            uint32 direction_idx = ((sint32)route_context->direction) <= 0 ? 1 : 0;
            route_entry = resource_route_state.scene_table.selected[route_context->player_idx];
            if (route_entry)
                seek_stream(route_entry->stream_offsets[direction_idx]);
        }
        else if (route_context->entered_boundary)
            route_context->source_mode = 1;
        else if (route_context->route_changed)
        {
            route_context->source_mode = 1;
            route_context->near_boundary = 1;
        }
    }
    else if (route_context->source_mode == 1)
    {
        if (route_context->entered_boundary)
        {
            route_context->source_mode = 0;
            open_stream();
            return;
        }
        if (route_context->entered_interior)
        {
            if (!(route_context->stream.flags & 2))
            {
                route_context->near_boundary = route_context->source_mode;
                return;
            }
            route_context->source_mode = 0;
            open_stream();
        }
    }
    route_context = resource_route_state.active;
    route_context->entered_interior = 0;
    route_context->entered_boundary = 0;
    route_context->direction_changed = 0;
    route_context->route_changed = 0;
    return;
}

static uint32 resource_routes_dispatch(void)
{
    uint32 current = resource_route_state.dispatch_idx;
    RESOURCE_ROUTE_CONTEXT *state = resource_route_state.contexts + current;
    uint32 delta;
    uint32 restored;
    uint32 count;
    uint32 stream_position;

    FUNCTION_MARKER(0x80023CAC, "SLUS_010.53");
    if (state->has_capacity == 0 && resource_route_state.contexts[current ^ 1].has_capacity != 0)
    {
        current ^= 1;
        resource_route_state.dispatch_idx = current;
    }
    delta = 5 - resource_cache_stats.pending_resource_count;
    restored = 5 - delta;
    count = (delta & (0 - (delta >> 31 ^ 1))) + (restored & (0 - (restored >> 31)));
    resource_stream_dispatch(&resource_route_state.contexts[current].stream, count, 0, current << 16);
    stream_position = resource_route_state.contexts[resource_route_state.dispatch_idx].stream.position;
    if (stream_position)
        resource_route_state.stream_pos = stream_position;
    return stream_position;
}

static uint32 resource_scene_routes_load(const char *name)
{
    _Static_assert(sizeof(SCENE_ROUTE_ENTRY) == 32, "RLS route entry file_bytes");
    SCENE_ROUTE_TABLE table = {0};
    uint32 file_handle, file_bytes, bytes_read, directory_end, entries_offset;
    uint32 offsets[sizeof(table.directory) / sizeof(table.directory[0])];
    uint8 *encoded = NULL;

    FUNCTION_MARKER(0x8002428C, "SLUS_010.53");
    file_handle = data_file_open_asset(name);
    if ((sint32)file_handle < 0)
        return 0;
    file_bytes = data_file_get_size(file_handle);
    if ((sint32)file_bytes >= 8)
    {
        table.reservation_ref = heap_alloc(file_bytes, 0);
        if (table.reservation_ref)
            encoded = malloc(file_bytes);
    }
    bytes_read = encoded ? data_file_read_bytes(file_handle, encoded, file_bytes) : 0;
    data_file_close_handle(file_handle);
    if (!encoded || bytes_read != file_bytes)
        goto failed;

    directory_end = encoded[4];
    if (directory_end < 8 || directory_end > file_bytes || (directory_end - 8) % sizeof(offsets[0]))
        goto failed;
    table.route_count = (directory_end - 8) / sizeof(offsets[0]);
    memcpy(offsets, encoded + 8, table.route_count * sizeof(offsets[0]));
    entries_offset = file_bytes;
    for (uint32 i = 0; i < table.route_count; ++i)
    {
        if (offsets[i] < directory_end || offsets[i] > file_bytes || file_bytes - offsets[i] < sizeof(*table.entries))
            goto failed;
        if (offsets[i] < entries_offset)
            entries_offset = offsets[i];
    }

    table.entry_count = (file_bytes - entries_offset) / sizeof(*table.entries);
    if (table.entry_count)
    {
        table.entries = malloc(table.entry_count * sizeof(*table.entries));
        if (!table.entries)
            goto failed;
        memcpy(table.entries, encoded + entries_offset, table.entry_count * sizeof(*table.entries));
    }
    for (uint32 i = 0; i < table.route_count; ++i)
    {
        uint32 offset = offsets[i] - entries_offset;
        if (offset % sizeof(*table.entries) || offset / sizeof(*table.entries) >= table.entry_count)
            goto failed;
        table.directory[i] = &table.entries[offset / sizeof(*table.entries)];
    }
    free(encoded);
    scene_route_table_close(&resource_route_state.scene_table);
    resource_route_state.scene_table = table;
    return 1;

failed:
    free(encoded);
    scene_route_table_close(&table);
    return 0;
}

uint32 resource_routes_close(void)
{
    FUNCTION_MARKER(0x800236C0, "SLUS_010.53");
    resource_stream_index_close(&resource_route_state.stream_index);
    scene_route_table_close(&resource_route_state.scene_table);
    return data_file_close_handle(resource_route_state.stream_handle);
}

static uint32 resource_stream_index_load(RESOURCE_STREAM_INDEX *output, const char *name)
{
    _Static_assert(sizeof(RESOURCE_STREAM_INDEX_HEADER) == 28, "Stream index header file_bytes");
    _Static_assert(sizeof(RESOURCE_STREAM_INDEX_ROUTE) == 20, "Stream index route file_bytes");
    RESOURCE_STREAM_INDEX index = {0};
    const RESOURCE_STREAM_INDEX_HEADER *header;
    uint32 file_handle, file_bytes, bytes_read, routes_offset;

    FUNCTION_MARKER(0x80023F08, "SLUS_010.53");
    file_handle = data_file_open_asset(name);
    if ((sint32)file_handle < 0)
        return 0;
    file_bytes = data_file_get_size(file_handle);
    if ((sint32)file_bytes >= (sint32)sizeof(*header))
    {
        index.reservation_ref = heap_alloc(file_bytes, 0);
        if (index.reservation_ref)
            index.data = malloc(file_bytes);
    }
    bytes_read = index.data ? data_file_read_bytes(file_handle, index.data, file_bytes) : 0;
    data_file_close_handle(file_handle);
    if (!index.data || bytes_read != file_bytes)
        goto failed;

    header = (const RESOURCE_STREAM_INDEX_HEADER *)index.data;
    routes_offset = header->routes_offset_le;
    index.route_count = header->route_count_le;
    if (routes_offset < sizeof(*header) || routes_offset > file_bytes || !index.route_count || index.route_count > (file_bytes - routes_offset) / sizeof(*index.routes))
        goto failed;

    index.routes = (const RESOURCE_STREAM_INDEX_ROUTE *)(index.data + routes_offset);
    resource_stream_index_close(output);
    *output = index;
    return 1;

failed:
    resource_stream_index_close(&index);
    return 0;
}

uint32 resource_routes_preload_start(void)
{
    const RACE_CHECKPOINT_POSITION *start = &race_layout.start;
    uint32 progress = start->progress >> 16;

    FUNCTION_MARKER(0x80023020, "SLUS_010.53");
    set_position(start->route, progress - ((progress >> 15) << 16), start->direction);
    return preload();
}
