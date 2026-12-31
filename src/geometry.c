#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stddef.h>

#include "geometry.h"
#include "hd.h"
#include "xport.h"
#include "resource_io.h"
#include "common.h"
#include "session.h"
#include "model.h"
#include "actors.h"
#include "render.h"
#include "scene_resources.h"
#include "race.h"
#include "race_ui.h"
#include "audio_stream.h"

typedef struct GEOMETRY_RETIRED_WORDS
{
    uint32 offset, bytes;
} GEOMETRY_RETIRED_WORDS;

struct GEOMETRY_FILE
{
    uint8 *data;
    uint32 bytes, references;
    HEAP_BLOCK *reservation;
    uint8 active;
    GEOMETRY_MODEL *models;
    GEOMETRY_PIECE *pieces;
    GEOMETRY_BOUNDS *bounds;
    GEOMETRY_RETIRED_WORDS *retired;
    uint32 retired_count, retired_capacity;
};

static GEOMETRY_FILE *create(uint8 *file_data, uint32 file_bytes, HEAP_BLOCK *reservation)
{
    GEOMETRY_FILE *file = malloc(sizeof(*file));
    XASSERT(file);

    *file = (GEOMETRY_FILE){0};
    file->data = file_data;
    file->bytes = file_bytes;
    file->reservation = reservation;
    file->references = 1;
    file->active = 1;
    return file;
}

GEOMETRY_FILE *geometry_file_load(const char *path, uint32 reserve, uint32 *bytes_out)
{
    uint32 file_idx;
    uint32 file_bytes, bytes_read;
    HEAP_BLOCK *reservation = NULL;
    uint8 *file_data;
    *bytes_out = UINT32_MAX;
    if (!reserve && data_file_service.trace_enabled)
        (void)DEBUG_PRINTF("File_ReadFileDeviceToBuf(): bytes_read file %s on device %ld into native geometry storage\n", path, (long)(sint32)data_file_service.default_device);
    file_idx = data_file_open(path);
    if ((sint32)file_idx < 0)
    {
        if (!reserve && data_file_service.trace_enabled)
            (void)DEBUG_PRINTF("File_ReadFileDeviceToBuf(): bad handle\n");
        if (reserve)
            (void)data_file_close(file_idx);
        return NULL;
    }
    file_bytes = reserve ? data_files[file_idx].size : data_file_size(file_idx);
    if ((sint32)file_bytes < 0)
    {
        *bytes_out = file_bytes;
        if (!reserve && data_file_service.trace_enabled)
            (void)DEBUG_PRINTF("File_ReadFileDeviceToBuf(): bad size (%ld)\n", (long)(sint32)file_bytes);
        (void)data_file_close(file_idx);
        return NULL;
    }
    if (reserve)
    {
        reservation = heap_alloc(file_bytes, 0);
        if (!reservation)
        {
            (void)data_file_close(file_idx);
            return NULL;
        }
    }
    file_data = malloc(file_bytes ? file_bytes : 1);
    XASSERT(file_data);

    bytes_read = data_file_read(file_idx, file_data, file_bytes);
    (void)data_file_close(file_idx);
    *bytes_out = bytes_read;
    if ((sint32)bytes_read < 0)
    {
        free(file_data);
        if (reservation)
            (void)heap_release(reservation);
        return NULL;
    }
    XASSERT(bytes_read <= file_bytes);

    return create(file_data, bytes_read, reservation);
}

uint32 geometry_file_size(const GEOMETRY_FILE *file)
{
    XASSERT(file && file->active);
    XASSERT(!(!file || !file->active));

    return file->bytes;
}

const uint8 *geometry_file_bytes(const GEOMETRY_FILE *file, uint32 offset, uint32 bytes)
{
    uint32 search_begin = 0, search_end;
    XASSERT(file && file->active && offset <= file->bytes && bytes <= file->bytes - offset);
    XASSERT(!(!file || !file->active || offset > file->bytes || bytes > file->bytes - offset));

    search_end = file->retired_count;
    while (search_begin < search_end)
    {
        uint32 retired_idx = search_begin + (search_end - search_begin) / 2;
        const GEOMETRY_RETIRED_WORDS *retired_span = &file->retired[retired_idx];
        if (retired_span->offset + retired_span->bytes <= offset)
            search_begin = retired_idx + 1;
        else
            search_end = retired_idx;
    }
    if (bytes && search_begin < file->retired_count)
    {
        XASSERT(file->retired[search_begin].offset >= offset + bytes);
    }
    return file->data + offset;
}

static void retire_words(GEOMETRY_FILE *file, uint32 offset, uint32 bytes)
{
    geometry_file_bytes(file, offset, bytes);
    XASSERT(!file->retired_count || offset >= file->retired[file->retired_count - 1u].offset + file->retired[file->retired_count - 1u].bytes);

    if (file->retired_count == file->retired_capacity)
    {
        uint32 capacity = file->retired_capacity ? file->retired_capacity * 2 : 16;
        GEOMETRY_RETIRED_WORDS *retired;
        XASSERT(capacity > file->retired_capacity && (uintptr)capacity <= SIZE_MAX / sizeof(*retired));

        retired = realloc(file->retired, (uintptr)capacity * sizeof(*retired));
        XASSERT(retired);

        file->retired = retired;
        file->retired_capacity = capacity;
    }
    file->retired[file->retired_count++] = (GEOMETRY_RETIRED_WORDS){offset, bytes};
}

GEOMETRY_FILE *geometry_file_copy_tail(GEOMETRY_FILE *file, uint32 offset, HEAP_BLOCK *reservation)
{
    uint32 file_bytes = geometry_file_size(file);
    uint32 tail_bytes;
    uint8 *tail_data;
    XASSERT(offset <= file_bytes && reservation);

    tail_bytes = file_bytes - offset;
    tail_data = malloc(tail_bytes ? tail_bytes : 1);
    XASSERT(tail_data);

    memcpy(tail_data, geometry_file_bytes(file, offset, tail_bytes), tail_bytes);
    return create(tail_data, tail_bytes, reservation);
}

void geometry_file_retain(GEOMETRY_FILE *file)
{
    XASSERT(file && file->references && file->references < UINT32_MAX);

    ++file->references;
}

void geometry_file_end(GEOMETRY_FILE *file)
{
    if (!file || !file->active)
        return;
    if (file->reservation)
        heap_release(file->reservation);
    file->reservation = 0;
    file->active = 0;
    hd_models_retire_file(file);
    model_geometry_file_retire(file);
    geometry_catalogue_retire_file(file);
}

void geometry_file_release(GEOMETRY_FILE *file)
{
    GEOMETRY_MODEL *model;
    GEOMETRY_PIECE *piece;
    GEOMETRY_BOUNDS *bounds;
    if (!file)
        return;
    XASSERT(file->references);

    if (--file->references)
        return;
    geometry_file_end(file);
    while ((model = file->models) != NULL)
    {
        file->models = model->next;
        free(model);
    }
    while ((piece = file->pieces) != NULL)
    {
        file->pieces = piece->next;
        free(piece);
    }
    while ((bounds = file->bounds) != NULL)
    {
        file->bounds = bounds->next;
        free(bounds);
    }
    free(file->retired);
    free(file->data);
    free(file);
}

GEOMETRY_MODEL *geometry_file_add_model(GEOMETRY_FILE *file, uint32 offset)
{
    const uint8 *model_bytes = geometry_file_bytes(file, offset, 52);
    GEOMETRY_MODEL *model = malloc(sizeof(*model));
    uint32 section_idx;
    XASSERT(model);

    model->file = file;
    model->next = file->models;
    model->offset = offset;
    for (section_idx = 0; section_idx < 5; ++section_idx)
    {
        uint32 section_offset;
        memcpy(&section_offset, model_bytes + 32 + 4 * section_idx, sizeof(section_offset));
        model->sections[section_idx] = section_idx >= 2 && !section_offset ? NULL : geometry_file_bytes(file, offset + section_offset, 0);
    }
    retire_words(file, offset + 32, 20);
    file->models = model;
    return model;
}

GEOMETRY_PIECE *geometry_file_add_piece(GEOMETRY_FILE *file, uint32 offset)
{
    FUNCTION_MARKER(0x8005CE5C, "RASHCDI.BIN");
    const uint8 *piece_bytes = geometry_file_bytes(file, offset, 24);
    GEOMETRY_PIECE *piece = malloc(sizeof(*piece));
    uint32 faces_offset;
    XASSERT(piece);

    piece->file = file;
    piece->next = file->pieces;
    piece->offset = offset;
    memcpy(&faces_offset, piece_bytes + 20, sizeof(faces_offset));
    piece->faces = faces_offset ? geometry_file_bytes(file, offset + faces_offset, 0) : NULL;
    retire_words(file, offset + 20, 4);
    file->pieces = piece;
    return piece;
}

GEOMETRY_BOUNDS *geometry_file_add_bounds(GEOMETRY_FILE *file, uint32 offset)
{
    GEOMETRY_BOUNDS *bounds;
    geometry_file_bytes(file, offset, 30);
    bounds = malloc(sizeof(*bounds));
    XASSERT(bounds);

    bounds->file = file;
    bounds->next = file->bounds;
    bounds->offset = offset;
    file->bounds = bounds;
    return bounds;
}

const GEOMETRY_MODEL *geometry_model_require(const GEOMETRY_MODEL *model)
{
    XASSERT(model && model->file && model->file->active);
    XASSERT(!(!model || !model->file || !model->file->active));

    return model;
}

const GEOMETRY_PIECE *geometry_piece_require(const GEOMETRY_PIECE *piece)
{
    XASSERT(piece && piece->file && piece->file->active);
    XASSERT(!(!piece || !piece->file || !piece->file->active));

    return piece;
}

GEOMETRY_MODEL_HEADER geometry_model_header(const GEOMETRY_MODEL *model)
{
    const uint8 *header_bytes;
    GEOMETRY_MODEL_HEADER header;
    geometry_model_require(model);
    header_bytes = geometry_file_bytes(model->file, model->offset, 32);
    memcpy(&header, header_bytes, sizeof(header));
    return header;
}

GEOMETRY_PIECE_HEADER geometry_piece_header(const GEOMETRY_PIECE *piece)
{
    const uint8 *header_bytes;
    GEOMETRY_PIECE_HEADER header;
    geometry_piece_require(piece);
    header_bytes = geometry_file_bytes(piece->file, piece->offset + 12, 8);
    memcpy(&header, header_bytes, sizeof(header));
    return header;
}

sint16 geometry_bounds_extent(const GEOMETRY_BOUNDS *bounds, uint32 axis)
{
    uint16 extent;
    XASSERT(bounds && axis < 3u);

    memcpy(&extent, geometry_file_bytes(bounds->file, bounds->offset + 24 + 2 * axis, 2), sizeof(extent));
    return extent;
}

const uint8 *geometry_model_section(const GEOMETRY_MODEL *model, uint32 section, uint32 offset, uint32 bytes)
{
    geometry_model_require(model);
    XASSERT(section < 5u && model->sections[section]);

    return geometry_file_bytes(model->file, (uint32)(model->sections[section] - model->file->data) + offset, bytes);
}

const uint8 *geometry_piece_faces(const GEOMETRY_PIECE *piece, uint32 offset, uint32 bytes)
{
    geometry_piece_require(piece);
    XASSERT(piece->faces);

    return geometry_file_bytes(piece->file, (uint32)(piece->faces - piece->file->data) + offset, bytes);
}

const void *geometry_model_vertices(const GEOMETRY_MODEL *model, uint32 first_vertex, uint32 vertex_count)
{
    const uint8 *vertex_bytes;
    XASSERT(vertex_count <= UINT32_MAX / 8u);

    vertex_bytes = geometry_model_section(model, 1, 4 + 8 * first_vertex, 8 * vertex_count);
    XASSERT(((uintptr)vertex_bytes & 1u) == 0);
    XASSERT(!((uintptr)vertex_bytes & 1u));

    return vertex_bytes;
}

uint8 *geometry_model_vertex(const GEOMETRY_MODEL *model, uint32 index)
{
    return (uint8 *)geometry_model_section(model, 1, 4 + 8 * index, 6);
}

uint32 geometry_piece_face_count(const GEOMETRY_PIECE *piece)
{
    uint32 face_count;
    const uint8 *face_header = geometry_piece_faces(piece, 0, 4);
    memcpy(&face_count, face_header, sizeof(face_count));
    XASSERT(face_count <= (UINT32_MAX - 4u) / 20u);

    geometry_piece_faces(piece, 0, 4 + 20 * face_count);
    return face_count;
}

GEOMETRY_CATALOGUE_ENTRY geometry_catalogue[GEOMETRY_CATALOGUE_COUNT];

GEOMETRY_CATALOGUE_ENTRY *geometry_catalogue_at(uint32 index)
{
    XASSERT(index < GEOMETRY_CATALOGUE_COUNT);

    return &geometry_catalogue[index];
}

GEOMETRY_PART *geometry_part_at(GEOMETRY_CATALOGUE_ENTRY *catalogue, uint32 index)
{
    XASSERT(catalogue && catalogue->parts && index < catalogue->part_count);

    return &catalogue->parts[index];
}

const GEOMETRY_MODEL *geometry_part_model(const GEOMETRY_PART *part)
{
    XASSERT(part && part->geometry_provided);
    XASSERT(!(!part || !part->geometry_provided));

    return geometry_model_require(part->geometry);
}

const GEOMETRY_BOUNDS *geometry_part_bounds(const GEOMETRY_PART *part)
{
    XASSERT(part && part->bounds_provided);
    XASSERT(!(!part || !part->bounds_provided));

    if (part->bounds)
        geometry_file_size(part->bounds->file);
    return part->bounds;
}

const GEOMETRY_PIECE *geometry_piece_at(const GEOMETRY_PART *part, uint32 index)
{
    XASSERT(part && part->pieces && index < part->piece_count && part->pieces_provided && part->pieces_provided[index]);
    XASSERT(!(!part || !part->pieces || index >= part->piece_count || !part->pieces_provided || !part->pieces_provided[index]));

    return geometry_piece_require(part->pieces[index]);
}

void geometry_part_set_piece(GEOMETRY_PART *part, uint32 index, const GEOMETRY_PIECE *piece)
{
    XASSERT(part && part->pieces && part->pieces_provided && index < part->piece_count);

    part->pieces[index] = geometry_piece_require(piece);
    part->pieces_provided[index] = 1;
}

void geometry_catalogue_retire_file(GEOMETRY_FILE *file)
{
    uint32 index, row, piece;
    for (index = 0; index < GEOMETRY_CATALOGUE_COUNT; ++index)
    {
        GEOMETRY_CATALOGUE_ENTRY *entry = &geometry_catalogue[index];
        if (!entry->parts)
            continue;
        for (row = 0; row < entry->part_count; ++row)
        {
            GEOMETRY_PART *part = &entry->parts[row];
            if (part->geometry_provided && part->geometry && part->geometry->file == file)
            {
                part->geometry = NULL;
                part->geometry_provided = 0;
            }
            if (part->bounds_provided && part->bounds && part->bounds->file == file)
            {
                part->bounds = NULL;
                part->bounds_provided = 0;
            }
            if (!part->pieces || !part->pieces_provided)
                continue;
            for (piece = 0; piece < part->piece_count; ++piece)
            {
                if (part->pieces_provided[piece] && part->pieces[piece] && part->pieces[piece]->file == file)
                {
                    part->pieces[piece] = NULL;
                    part->pieces_provided[piece] = 0;
                }
            }
        }
    }
}

sint32 geometry_catalogue_find(uint32 identity)
{
    uint32 index;
    FUNCTION_MARKER(0x8005C010, "RASHCDI.BIN");
    for (index = 0; index < 50; ++index)
    {
        if (geometry_catalogue[index].identity == identity)
            return index;
    }
    return -1;
}

static sint32 geometry_catalogue_create(uint32 identity, GEOMETRY_FILE *file, uint32 offset)
{
    uint32 index;
    FUNCTION_MARKER(0x8005CB9C, "RASHCDI.BIN");
    XASSERT(identity);

    for (index = 0; index < GEOMETRY_CATALOGUE_COUNT; ++index)
    {
        GEOMETRY_CATALOGUE_ENTRY *entry = &geometry_catalogue[index];
        uint32 count, part;
        HEAP_BLOCK *reservation;
        if (entry->identity)
            continue;
        entry->identity = identity;
        count = geometry_file_bytes(file, offset + 12, 1)[0];
        entry->part_count = (uint8)count;
        XASSERT(count);

        entry->file = file;
        entry->release_file = 0;
        geometry_file_retain(file);
        reservation = heap_alloc(12 * count, 0);
        XASSERT(reservation);

        entry->parts_reservation = reservation;
        entry->parts = malloc(count * sizeof(*entry->parts));
        XASSERT(entry->parts);

        for (part = 0; part < count; ++part)
        {
            entry->parts[part].pieces = NULL;
            entry->parts[part].pieces_provided = NULL;
            entry->parts[part].piece_count = 0;
            entry->parts[part].pieces_reservation = 0;
            entry->parts[part].geometry_provided = part == 0;
            entry->parts[part].bounds_provided = 0;
        }
        entry->parts[0].geometry = NULL;
        return index;
    }
    return -1;
}

static sint32 geometry_load_model(uint32 identity, GEOMETRY_FILE *file, uint32 offset, uint32 part)
{
    uint32 index;
    FUNCTION_MARKER(0x8005CC4C, "RASHCDI.BIN");
    for (index = 0; index < GEOMETRY_CATALOGUE_COUNT; ++index)
    {
        GEOMETRY_PART *loaded_part;
        GEOMETRY_MODEL *model;
        const GEOMETRY_PIECE **pieces;
        uint8 *provided;
        uint32 count;
        HEAP_BLOCK *reservation;
        if (geometry_catalogue[index].identity != identity)
            continue;
        model = geometry_file_add_model(file, offset);
        count = geometry_model_header(model).piece_count;
        reservation = heap_alloc(4 * count, 0);
        if (count && !reservation)
            return -1;
        loaded_part = geometry_part_at(geometry_catalogue_at(index), part);
        pieces = count ? malloc(count * sizeof(*pieces)) : NULL;
        provided = count ? calloc(count, sizeof(*provided)) : NULL;
        XASSERT(!(count && (!pieces || !provided)));

        /* Captured pieces remain owned by their files when a part table is replaced */
        if (loaded_part->pieces_reservation)
            heap_release(loaded_part->pieces_reservation);
        free(loaded_part->pieces);
        free(loaded_part->pieces_provided);
        loaded_part->pieces_reservation = reservation;
        loaded_part->geometry = model;
        loaded_part->geometry_provided = 1;
        loaded_part->piece_count = (uint16)count;
        loaded_part->pieces = pieces;
        loaded_part->pieces_provided = provided;
        return index;
    }
    return -1;
}

static sint32 geometry_load_piece(uint32 identity, GEOMETRY_FILE *file, uint32 offset, uint32 part, uint32 piece_index)
{
    uint32 index;
    FUNCTION_MARKER(0x8005CD60, "RASHCDI.BIN");
    for (index = 0; index < GEOMETRY_CATALOGUE_COUNT; ++index)
    {
        GEOMETRY_PART *loaded_part;
        GEOMETRY_PIECE *piece;
        if (geometry_catalogue[index].identity != identity)
            continue;
        piece = geometry_file_add_piece(file, offset);
        loaded_part = geometry_part_at(geometry_catalogue_at(index), part);
        geometry_part_set_piece(loaded_part, geometry_piece_header(piece).index, piece);
        if (part + 1 == geometry_catalogue[index].part_count && piece_index + 1 == geometry_model_header(geometry_part_model(loaded_part)).piece_count)
            geometry_catalogue[index].complete = 1;
        return 0;
    }
    return -1;
}

static sint32 geometry_load_bounds(uint32 identity, GEOMETRY_FILE *file, uint32 offset, uint32 part)
{
    sint32 index;
    GEOMETRY_PART *loaded_part;
    FUNCTION_MARKER(0x8005CE78, "RASHCDI.BIN");
    index = geometry_catalogue_find(identity);
    if (index == -1)
        return -1;
    loaded_part = geometry_part_at(geometry_catalogue_at(index), part);
    loaded_part->bounds = geometry_file_add_bounds(file, offset);
    loaded_part->bounds_provided = 1;
    return 0;
}

#pragma pack(push, 1)

typedef struct GEOMETRY_CHUNK_PREFIX
{
    uint32 tag, length;
} GEOMETRY_CHUNK_PREFIX;

typedef struct GEOMETRY_CHUNK_HEADER
{
    GEOMETRY_CHUNK_PREFIX prefix;
    uint32 key;
} GEOMETRY_CHUNK_HEADER;

#pragma pack(pop)

typedef char geometry_chunk_prefix_layout[(sizeof(GEOMETRY_CHUNK_PREFIX) == 8 && offsetof(GEOMETRY_CHUNK_PREFIX, length) == 4 && sizeof(GEOMETRY_CHUNK_HEADER) == 12 && offsetof(GEOMETRY_CHUNK_HEADER, key) == 8) ? 1 : -1];

static sint32 geometry_load_group(uint32 *identity_out, GEOMETRY_FILE *file, uint32 offset, sint32 bytes, uint32 retain)
{
    uint32 cursor = offset, identity = 0, seen = 0;
    uint32 part = UINT32_MAX, piece = 0;
    sint32 index = 0;
    FUNCTION_MARKER(0x8005C0C4, "RASHCDI.BIN");
    XASSERT(bytes >= 0);

    geometry_file_bytes(file, offset, bytes);
    while ((sint32)(cursor - offset) < bytes)
    {
        const GEOMETRY_CHUNK_HEADER *header = (const GEOMETRY_CHUNK_HEADER *)geometry_file_bytes(file, cursor, 12);
        uint32 tag = header->prefix.tag;
        uint32 length = header->prefix.length;
        uint32 key = header->key;
        uint32 remaining = bytes - (cursor - offset);
        XASSERT(remaining >= 12u);

        if (tag == 0x33444D52)
        {
            XASSERT(remaining >= 16u);

            index = geometry_catalogue_create(key, file, cursor);
            seen = 1;
            if (index == -1)
                return -1;
            identity = key;
            cursor += 16;
            continue;
        }
        XASSERT(length >= 12u && length <= remaining);

        if (tag == 0x33444F44 || tag == 0x33445044 || tag == 0x33444242)
        {
            XASSERT(seen);
        }
        if (tag == 0x33444F44)
        {
            ++part;
            piece = 0;
            if (seen && geometry_load_model(key, file, cursor, part) == -1)
                return -1;
        }
        else if (tag == 0x33445044)
        {
            if (geometry_load_piece(key, file, cursor, part, piece++) == -1)
                return -1;
        }
        else if (tag == 0x33444242 && geometry_load_bounds(key, file, cursor, part) == -1)
            return -1;
        cursor += length;
    }
    XASSERT(seen);

    geometry_catalogue[(uint32)index].release_file = retain != 0;
    *identity_out = identity;
    return index;
}

static void geometry_bind_material(uint32 index)
{
    uint32 identity;
    sint32 slot;
    FUNCTION_MARKER(0x8005C054, "RASHCDI.BIN");
    identity = geometry_model_header(geometry_part_model(geometry_part_at(geometry_catalogue_at(index), 0))).material_id;
    slot = model_material_index(identity);
    geometry_catalogue[index].material_idx = (uint8)slot;
}

static void geometry_publish_group(uint32 index, uint32 identity)
{
    uint32 kind;
    geometry_bind_material(index);
    kind = (geometry_model_header(geometry_part_model(geometry_part_at(geometry_catalogue_at(index), 0))).flags & 0x78u) >> 3;
    geometry_group_register_first(kind, index);
    kind = (geometry_model_header(geometry_part_model(geometry_part_at(geometry_catalogue_at(index), 0))).flags & 0x78u) >> 3;
    geometry_selection_claim_slot(kind, identity, index);
}

static sint32 geometry_load(const char *geometry_path, const char *texture_path)
{
    GEOMETRY_FILE *file;
    HEAP_BLOCK *buffer;
    uint32 bytes, cursor = 0, retain = 1, identity;
    FUNCTION_MARKER(0x8005CA10, "RASHCDI.BIN");
    if (texture_path)
    {
        uint8 *texture_data = NULL;
        {
            uint32 file_handle = data_file_open(texture_path);
            buffer = 0;
            bytes = UINT32_MAX;
            if (file_handle != UINT32_MAX)
            {
                DATA_FILE *file_record = &data_files[file_handle];
                buffer = heap_alloc(file_record->size, 0);
                if (buffer)
                {
                    texture_data = malloc(file_record->size ? file_record->size : 1);
                    XASSERT(texture_data);

                    bytes = data_file_read(file_handle, texture_data, file_record->size);
                }
            }
            data_file_close(file_handle);
        }
        if ((sint32)bytes < 0)
        {
            free(texture_data);
            return -1;
        }
        model_material_load_chunks(bytes ? texture_data : NULL, bytes);
        heap_release(buffer);
        free(texture_data);
    }
    if (!geometry_path)
        return 0;
    file = geometry_file_load(geometry_path, 1, &bytes);
    if (!file)
        return -1;
    while ((sint32)cursor < (sint32)bytes)
    {
        const GEOMETRY_CHUNK_PREFIX *header = (const GEOMETRY_CHUNK_PREFIX *)geometry_file_bytes(file, cursor, 8);
        uint32 length = header->length;
        XASSERT(length >= 8u && length <= bytes - cursor);

        if (header->tag == 0x33444D52)
        {
            sint32 index = geometry_load_group(&identity, file, cursor, length, retain);
            if (index < 0)
            {
                geometry_file_end(file);
                geometry_file_release(file);
                return -1;
            }
            geometry_publish_group(index, identity);
            retain = 0;
        }
        cursor += length;
    }
    geometry_file_release(file);
    return 0;
}

static sint32 geometry_load_special(const char *path, uint32 *bytes_out)
{
    GEOMETRY_FILE *file = geometry_file_load(path, 0, bytes_out);
    uint32 identity;
    uint32 tag;
    sint32 index;
    FUNCTION_MARKER(0x8005C30C, "RASHCDI.BIN");
    if (!file)
        return -1;
    memcpy(&tag, geometry_file_bytes(file, 0, 4), sizeof(tag));
    if (tag == 0x5443454C)
    {
        uint32 offset;
        memcpy(&offset, geometry_file_bytes(file, 4, 4), sizeof(offset));
        uint32 bytes = geometry_file_size(file);
        HEAP_BLOCK *reservation;
        GEOMETRY_FILE *tail;
        XASSERT(offset <= bytes);

        bytes -= offset;
        model_material_load_texture((uint8 *)geometry_file_bytes(file, 0, *bytes_out), *bytes_out);
        reservation = heap_alloc(bytes, 0);
        if (!reservation)
        {
            geometry_file_release(file);
            return -1;
        }
        tail = geometry_file_copy_tail(file, offset, reservation);
        geometry_file_release(file);
        file = tail;
    }
    index = geometry_load_group(&identity, file, 0, geometry_file_size(file), 1);
    if (index == -1)
    {
        geometry_file_end(file);
        geometry_file_release(file);
        return -1;
    }
    geometry_publish_group(index, identity);
    geometry_file_release(file);
    return index;
}

static void geometry_catalogue_release(uint32 slot)
{
    GEOMETRY_CATALOGUE_ENTRY *entry = geometry_catalogue_at(slot);
    uint32 index;
    FUNCTION_MARKER(0x8005BF2C, "RASHCDI.BIN");
    for (index = 0; index < entry->part_count; ++index)
    {
        GEOMETRY_PART *part = geometry_part_at(entry, index);
        heap_release(part->pieces_reservation);
        free(part->pieces);
        free(part->pieces_provided);
    }
    heap_release(entry->parts_reservation);
    free(entry->parts);
    entry->parts = NULL;
    if (entry->release_file)
        geometry_file_end(entry->file);
    geometry_file_release(entry->file);
    *entry = (GEOMETRY_CATALOGUE_ENTRY){0};
}

const char *rider_resource_name(uint32 kind, uint32 rider)
{
    enum
    {
        RESOURCE_NAME_COUNT = 21
    };

    static const char *const names[2][RESOURCE_NAME_COUNT] = {
        {"CRUISEA1", "CRUISEA2", "CRUISEA3", "CRUISEB1", "CRUISEB2", "CRUISEB3", "CRUISES1", "CRUISES2", "CRUISES3", "SPORTA1", "SPORTA2", "SPORTA3", "SPORTB1", "SPORTB2", "SPORTB3", "SPORTS1", "SPORTS2", "SPORTS3", "COP1",  "COP2",  "COP3" },
        {"DESADG1",  "DESADG2",  "DESADG3",  "DESADL1",  "DESADL2",  "DESADL3",  "DESADC1",  "DESADC2",  "DESADC3",  "KAFFEG1", "KAFFEG2", "KAFFEG3", "KAFFEL1", "KAFFEL2", "KAFFEL3", "KAFFEC1", "KAFFEC2", "KAFFEC3", "FUZZ1", "FUZZ2", "FUZZ3"},
    };
    FUNCTION_MARKER(0x80064034, "RASHCDI.BIN");
    if (kind > 1)
        return NULL;
    XASSERT(rider < RESOURCE_NAME_COUNT);

    return names[kind][rider];
}

#if USE_NET
/* The stock level pack only contains bikes for one difficulty */
static void load_online_bike(uint32 rider)
{
    char path[40];
    uint32 tier = rider % 3 + 1;
    uint32 material = model_rider_material(rider);
    uint32 id = 100 + (rider % 9 >= 3 && rider % 9 < 6 ? rider - 3 : rider);
    for (uint32 texture = 1;; --texture)
    {
        if (texture ? model_material_index(material) < 0 : rider % 9 < 6 && geometry_catalogue_find(id) < 0)
        {
            uint32 bytes;
            snprintf(path, sizeof(path), "DATA\\BBLEVEL%u.%s", tier, texture ? "TEX" : "GEO");
            GEOMETRY_FILE *file = geometry_file_load(path, 0, &bytes);
            if (!file)
                return;
            for (uint32 pos = 0; bytes - pos >= 12;)
            {
                const GEOMETRY_CHUNK_HEADER *chunk = (const GEOMETRY_CHUNK_HEADER *)geometry_file_bytes(file, pos, 12);
                uint32 length = chunk->prefix.length;
                if (length < 12 || length > bytes - pos)
                    break;
                if (texture && chunk->prefix.tag == 0x5443454C && length >= 24 && geometry_file_bytes(file, pos, 24)[16] == material)
                {
                    model_material_load_texture((uint8 *)geometry_file_bytes(file, pos, length), length);
                    break;
                }
                if (!texture && chunk->prefix.tag == 0x33444D52 && chunk->key == id)
                {
                    uint32 identity;
                    sint32 index = geometry_load_group(&identity, file, pos, length, 1);
                    if (index >= 0)
                        geometry_publish_group(index, identity);
                    break;
                }
                pos += length;
            }
            geometry_file_release(file);
        }
        if (!texture)
            break;
    }
}
#endif

sint32 geometry_load_background(sint32 level)
{
    static const char *const background_names[] = {"bblevel1", "bblevel2", "bblevel3", "bblevJBD", "bblevJBK"};
    SESSION_STATE *state;
    sint32 players;
    const char *background_name;
    uint32 rider;
    uint32 bytes;
    sint32 player;
    sint32 load_status;
    int length;
    char geometry[104];
    char texture[104];
    FUNCTION_MARKER(0x8005C45C, "RASHCDI.BIN");
    state = cur_session;
    players = state->player_count;
    if (level >= 3)
        level = 2;
    if (state->race_mode == 44)
        level = ((sint32)state->rider[0]) < 9 ? 3 : 4;
    background_name = background_names[level];
    length = snprintf(geometry, sizeof(geometry), "DATA\\%s.GEO", background_name);
    XASSERT(!(length < 0 || length >= (int)sizeof(geometry)));

    length = snprintf(texture, sizeof(texture), "DATA\\%s.TEX", background_name);
    XASSERT(!(length < 0 || length >= (int)sizeof(texture)));

    load_status = geometry_load(geometry, texture);
    if (load_status)
        return load_status;
    for (player = 0; player < players; ++player)
    {
        rider = cur_session->rider[(uint32)player];
#if USE_NET
        if (online_course_players())
            load_online_bike(rider);
#endif
        if ((rider - 6 < 3 || rider - 15 < 3) && geometry_catalogue_find(rider + 100) == -1)
        {
            const char *name = rider_resource_name(0, cur_session->rider[(uint32)player]);
            length = snprintf(geometry, sizeof(geometry), "DATA\\%s.MRO", name);
            XASSERT(!(length < 0 || length >= (int)sizeof(geometry)));

            geometry_load_special(geometry, &bytes);
        }
    }
    return 0;
}

uint32 geometry_load_traffic(sint32 level)
{
    static const char *const car_variant_by_player_count[] = {
        "a",
        "b",
    };
    sint32 players;
    SESSION_STATE *state;
    uint32 load_count = 0;
    int length;
    char number[3];
    char geometry[104];
    char texture[104];
    FUNCTION_MARKER(0x8005C630, "RASHCDI.BIN");
    state = cur_session;
    players = course_asset_players(state);
    number[0] = (char)((uint32)(level / 10) + 48);
    number[1] = (char)((uint32)(level % 10) + 48);
    number[2] = 0;
    if (!(state->race_mode & 0x18))
    {
        length = snprintf(geometry, sizeof(geometry), "DATA\\ped01a.geo");
        XASSERT(!(length < 0 || length >= (int)sizeof(geometry)));

        load_count = geometry_load(geometry, 0) == 0;
    }
    if ((((uint32)cur_session->race_mode) & 0x18) == 8 && cur_session->race_mode != 44)
    {
        length = snprintf(geometry, sizeof(geometry), "DATA\\carSC.geo");
        XASSERT(!(length < 0 || length >= (int)sizeof(geometry)));

        length = snprintf(texture, sizeof(texture), "DATA\\carSC.tex");
        XASSERT(!(length < 0 || length >= (int)sizeof(texture)));

        geometry_load(geometry, texture);
        return load_count;
    }
    XASSERT(players >= 1 && players <= 2);
    if (players < 1 || players > 2)
        return load_count + 1;
    length = snprintf(geometry, sizeof(geometry), "DATA\\car%s%s.GEO", number, car_variant_by_player_count[players - 1]);
    XASSERT(!(length < 0 || length >= (int)sizeof(geometry)));

    if (geometry_load(geometry, 0) == 0)
        ++load_count;
    return load_count;
}

uint32 geometry_load_hazards(sint32 selection)
{
    char digit[2];
    char geometry[104];
    char texture[104];
    int length;
    FUNCTION_MARKER(0x8005C7F0, "RASHCDI.BIN");
    if ((((uint32)cur_session->race_mode) & 0x18) == 8)
        selection = 0;
    digit[0] = (char)((uint32)(selection % 10) + 48);
    digit[1] = 0;
    length = snprintf(geometry, sizeof(geometry), "DATA\\hazard%s.GEO", digit);
    XASSERT(!(length < 0 || length >= (int)sizeof(geometry)));

    length = snprintf(texture, sizeof(texture), "DATA\\hazard%s.TEX", digit);
    XASSERT(!(length < 0 || length >= (int)sizeof(texture)));

    return geometry_load(geometry, texture) == 0;
}

uint32 geometry_catalogue_release_all(void)
{
    uint32 i;
    FUNCTION_MARKER(0x8005BEC0, "RASHCDI.BIN");
    for (i = 0; i < 50; ++i)
    {
        if (geometry_catalogue[i].identity)
            geometry_catalogue_release(i);
    }
    memset(geometry_catalogue, 0, sizeof(geometry_catalogue));
    return 0x800CE1B0;
}

GEOMETRY_SELECTION geometry_selection;

static uint32 reset_maps(void)
{
    sint32 index;

    FUNCTION_MARKER(0x8005D018, "RASHCDI.BIN");
    for (index = 108; index >= 0; --index)
    {
        geometry_selection.slots[(uint32)index] = 65535;
    }
    geometry_selection.maps[0].capacity = 0;
    geometry_selection.maps[1].first_id = 150;
    geometry_selection.maps[2].first_id = 100;
    geometry_selection.maps[3].capacity = 20;
    geometry_selection.maps[3].first_id = 300;
    geometry_selection.maps[4].capacity = 45;
    geometry_selection.maps[1].slot_base = 0;
    geometry_selection.maps[4].first_id = 400;
    geometry_selection.maps[5].first_id = 800;
    geometry_selection.maps[6].first_id = 200;
    geometry_selection.maps[0].loaded_count = 0;
    geometry_selection.maps[0].first_id = 0;
    geometry_selection.unused_map0_slot_word = 0;
    geometry_selection.maps[1].capacity = 21;
    geometry_selection.maps[1].loaded_count = 0;
    geometry_selection.maps[2].capacity = 21;
    geometry_selection.maps[2].loaded_count = 0;
    geometry_selection.maps[2].slot_base = 21;
    geometry_selection.maps[3].loaded_count = 0;
    geometry_selection.maps[3].slot_base = 42;
    geometry_selection.maps[4].loaded_count = 0;
    geometry_selection.maps[4].slot_base = 62;
    geometry_selection.maps[5].capacity = 1;
    geometry_selection.maps[5].loaded_count = 0;
    geometry_selection.maps[5].slot_base = 107;
    geometry_selection.maps[6].capacity = 1;
    geometry_selection.maps[6].loaded_count = 0;
    geometry_selection.maps[6].slot_base = 108;
    return 0x800CD7B0;
}

uint32 geometry_selection_init(void)
{
    uint32 index;
    uint32 records = 0;
    static const uint8 capacities[7] = {0, 8, 8, 10, 10, 1, 1};

    FUNCTION_MARKER(0x8005BE40, "RASHCDI.BIN");
    reset_maps();
    for (index = 0; index < 7; ++index)
    {
        uint32 slot = index;

        geometry_selection.groups[slot].first_catalogue = (uint16)65535;
        geometry_selection.groups[slot].count = (uint16)0;
        geometry_selection.groups[slot].pair_base = records;
        records += 2 * capacities[index];
    }
    for (uint32 catalogue_idx = 0; catalogue_idx < GEOMETRY_CATALOGUE_COUNT; ++catalogue_idx)
    {
        if (geometry_catalogue[catalogue_idx].parts)
            for (uint32 part_idx = 0; part_idx < geometry_catalogue[catalogue_idx].part_count; ++part_idx)
            {
                free(geometry_catalogue[catalogue_idx].parts[part_idx].pieces);
            }
        free(geometry_catalogue[catalogue_idx].parts);
        geometry_catalogue[catalogue_idx].parts = NULL;
    }
    memset(geometry_catalogue, 0, sizeof(geometry_catalogue));
    return 0x800CE1B0;
}

sint32 geometry_group_register_first(uint32 kind, uint32 index)
{
    uint32 entry = kind;
    FUNCTION_MARKER(0x8005BD80, "RASHCDI.BIN");
    if (((sint16)geometry_selection.groups[entry].first_catalogue) == -1)
        geometry_selection.groups[entry].first_catalogue = (uint16)index;
    return -1;
}

uint32 geometry_selection_claim_slot(uint32 group_kind, uint32 geometry_id, uint32 catalogue_idx)
{
    FUNCTION_MARKER(0x800303BC, "SLUS_010.53");
    uint32 map_idx = group_kind, slot_idx, existing_catalogue_idx;
    geometry_id -= geometry_selection.maps[map_idx].first_id;
    slot_idx = geometry_selection.maps[map_idx].slot_base;
    slot_idx += geometry_id;
    existing_catalogue_idx = ((sint16)geometry_selection.slots[slot_idx]);
    if (((sint32)existing_catalogue_idx) < 0)
    {
        geometry_selection.slots[slot_idx] = (uint16)catalogue_idx;
        uint32 loaded_count = geometry_selection.maps[map_idx].loaded_count + 1;
        geometry_selection.maps[map_idx].loaded_count = loaded_count;
        return loaded_count;
    }
    return existing_catalogue_idx;
}

uint32 geometry_selection_compact_kind(sint32 index)
{
    sint32 group = (sint16)geometry_selection.groups[6].first_catalogue;
    uint32 descriptor;
    const GEOMETRY_MODEL *item;

    FUNCTION_MARKER(0x8009C5E4, "RASHCDG.BIN");
    if (group == -1)
        return 0xFFFFFFFF;
    descriptor = group;
    if (index >= geometry_catalogue[descriptor].part_count)
        return 0xFFFFFFFF;
    item = geometry_part_model(geometry_part_at(geometry_catalogue_at(descriptor), index));
    return (geometry_model_header(item).flags & 0xF80u) >> 7;
}
