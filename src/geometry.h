#ifndef GEOMETRY_H
#define GEOMETRY_H

#include <stddef.h>

#include "xport.h"
#include "common.h"

/* Decoded DO3D scalar snapshot; section links belong to the file model */
typedef struct GEOMETRY_MODEL_HEADER
{
    uint32 tag, bytes, identity;
    uint16 format_word, flags;
    uint32 radius, format_value;
    uint16 piece_count, format_aux;
    uint32 material_id;
} GEOMETRY_MODEL_HEADER;

typedef char geometry_model_header_wire_layout[(sizeof(GEOMETRY_MODEL_HEADER) == 32 && offsetof(GEOMETRY_MODEL_HEADER, bytes) == 4 && offsetof(GEOMETRY_MODEL_HEADER, identity) == 8 && offsetof(GEOMETRY_MODEL_HEADER, format_word) == 12 && offsetof(GEOMETRY_MODEL_HEADER, flags) == 14 && offsetof(GEOMETRY_MODEL_HEADER, radius) == 16 && offsetof(GEOMETRY_MODEL_HEADER, format_value) == 20 && offsetof(GEOMETRY_MODEL_HEADER, piece_count) == 24 && offsetof(GEOMETRY_MODEL_HEADER, format_aux) == 26 && offsetof(GEOMETRY_MODEL_HEADER, material_id) == 28) ? 1 : -1];

typedef struct GEOMETRY_FILE GEOMETRY_FILE;

typedef struct GEOMETRY_MODEL
{
    GEOMETRY_FILE *file;
    struct GEOMETRY_MODEL *next;
    uint32 offset;
    const uint8 *sections[5];
} GEOMETRY_MODEL;

typedef struct GEOMETRY_PIECE
{
    GEOMETRY_FILE *file;
    struct GEOMETRY_PIECE *next;
    uint32 offset;
    const uint8 *faces;
} GEOMETRY_PIECE;

typedef struct GEOMETRY_PIECE_HEADER
{
    uint8 format_byte, index;
    uint16 vertex_count;
    uint32 vertex_base;
} GEOMETRY_PIECE_HEADER;

typedef char geometry_piece_header_wire_layout[(sizeof(GEOMETRY_PIECE_HEADER) == 8 && offsetof(GEOMETRY_PIECE_HEADER, index) == 1 && offsetof(GEOMETRY_PIECE_HEADER, vertex_count) == 2 && offsetof(GEOMETRY_PIECE_HEADER, vertex_base) == 4) ? 1 : -1];

/* Geometry file faces retain packed UV words independently of GPU packets */
#pragma pack(push, 1)

typedef struct GEOMETRY_FACE
{
    uint32 flags_uv1;
    uint16 uv0, tex_idx;
    uint32 uv23;
    uint16 indices[4];
} GEOMETRY_FACE;

#pragma pack(pop)

typedef struct GEOMETRY_FACE_ALIGNMENT
{
    uint8 prefix;
    GEOMETRY_FACE face;
} GEOMETRY_FACE_ALIGNMENT;

typedef char geometry_face_wire_layout[(sizeof(GEOMETRY_FACE) == 20 && offsetof(GEOMETRY_FACE, flags_uv1) == 0 && offsetof(GEOMETRY_FACE, uv0) == 4 && offsetof(GEOMETRY_FACE, tex_idx) == 6 && offsetof(GEOMETRY_FACE, uv23) == 8 && offsetof(GEOMETRY_FACE, indices) == 12 && offsetof(GEOMETRY_FACE_ALIGNMENT, face) == 1) ? 1 : -1];

typedef struct GEOMETRY_BOUNDS
{
    GEOMETRY_FILE *file;
    struct GEOMETRY_BOUNDS *next;
    uint32 offset;
} GEOMETRY_BOUNDS;

GEOMETRY_FILE *geometry_file_load(const char *path, uint32 reserve, uint32 *bytes_out);
GEOMETRY_FILE *geometry_file_copy_tail(GEOMETRY_FILE *file, uint32 offset, HEAP_BLOCK *reservation);
uint32 geometry_file_size(const GEOMETRY_FILE *file);
const uint8 *geometry_file_bytes(const GEOMETRY_FILE *file, uint32 offset, uint32 bytes);
void geometry_file_retain(GEOMETRY_FILE *file);
void geometry_file_release(GEOMETRY_FILE *file);
void geometry_file_end(GEOMETRY_FILE *file);
GEOMETRY_MODEL *geometry_file_add_model(GEOMETRY_FILE *file, uint32 offset);
GEOMETRY_PIECE *geometry_file_add_piece(GEOMETRY_FILE *file, uint32 offset);
GEOMETRY_BOUNDS *geometry_file_add_bounds(GEOMETRY_FILE *file, uint32 offset);
const GEOMETRY_MODEL *geometry_model_require(const GEOMETRY_MODEL *model);
const GEOMETRY_PIECE *geometry_piece_require(const GEOMETRY_PIECE *piece);
GEOMETRY_MODEL_HEADER geometry_model_header(const GEOMETRY_MODEL *model);
GEOMETRY_PIECE_HEADER geometry_piece_header(const GEOMETRY_PIECE *piece);
sint16 geometry_bounds_extent(const GEOMETRY_BOUNDS *bounds, uint32 axis);
const uint8 *geometry_model_section(const GEOMETRY_MODEL *model, uint32 section, uint32 offset, uint32 bytes);
const uint8 *geometry_piece_faces(const GEOMETRY_PIECE *piece, uint32 offset, uint32 bytes);
const void *geometry_model_vertices(const GEOMETRY_MODEL *model, uint32 first_vertex, uint32 vertex_count);
uint8 *geometry_model_vertex(const GEOMETRY_MODEL *model, uint32 index);
uint32 geometry_piece_face_count(const GEOMETRY_PIECE *piece);

/* Model borrows end after the file reservation is released */
void model_geometry_file_retire(GEOMETRY_FILE *file);

enum
{
    GEOMETRY_CATALOGUE_COUNT = 50
};

typedef struct GEOMETRY_PART
{
    const GEOMETRY_MODEL *geometry;
    const GEOMETRY_BOUNDS *bounds;
    uint8 geometry_provided, bounds_provided;
    /* Backend reservation and provided bits do not initialize semantic payloads */
    HEAP_BLOCK *pieces_reservation;
    const GEOMETRY_PIECE **pieces;
    uint8 *pieces_provided;
    uint16 piece_count;
} GEOMETRY_PART;

typedef struct GEOMETRY_CATALOGUE_ENTRY
{
    uint32 identity;
    uint8 part_count, reserved, complete, material_idx;
    /* The first retained group releases the shared file reservation */
    HEAP_BLOCK *parts_reservation;
    GEOMETRY_FILE *file;
    uint8 release_file;
    GEOMETRY_PART *parts;
} GEOMETRY_CATALOGUE_ENTRY;

extern GEOMETRY_CATALOGUE_ENTRY geometry_catalogue[GEOMETRY_CATALOGUE_COUNT];

void geometry_catalogue_retire_file(GEOMETRY_FILE *file);

/* Runtime indexing uses the actual native array extents */
GEOMETRY_CATALOGUE_ENTRY *geometry_catalogue_at(uint32 index);
GEOMETRY_PART *geometry_part_at(GEOMETRY_CATALOGUE_ENTRY *catalogue, uint32 index);
const GEOMETRY_MODEL *geometry_part_model(const GEOMETRY_PART *part);
const GEOMETRY_BOUNDS *geometry_part_bounds(const GEOMETRY_PART *part);
const GEOMETRY_PIECE *geometry_piece_at(const GEOMETRY_PART *part, uint32 index);
void geometry_part_set_piece(GEOMETRY_PART *part, uint32 index, const GEOMETRY_PIECE *piece);
sint32 geometry_catalogue_find(uint32 identity);
const char *rider_resource_name(uint32 kind, uint32 rider);
sint32 geometry_load_background(sint32 level);
uint32 geometry_load_traffic(sint32 level);
uint32 geometry_load_hazards(sint32 selection);
uint32 geometry_catalogue_release_all(void);

enum
{
    GEOMETRY_KIND_COUNT = 7,
    GEOMETRY_SELECTION_SLOTS = 109,
    GEOMETRY_PAIR_WORDS = 76
};

typedef struct GEOMETRY_MAPPING
{
    uint32 capacity, loaded_count, first_id, slot_base;
} GEOMETRY_MAPPING;

typedef struct GEOMETRY_GROUP
{
    uint16 count, first_catalogue;
    uint32 pair_base;
} GEOMETRY_GROUP;

typedef struct GEOMETRY_SELECTION
{
    GEOMETRY_MAPPING maps[GEOMETRY_KIND_COUNT];
    GEOMETRY_GROUP groups[GEOMETRY_KIND_COUNT];
    uint16 slots[GEOMETRY_SELECTION_SLOTS];
    /* Flat storage preserves the original overlaps between kind groups */
    uint16 pairs[GEOMETRY_PAIR_WORDS];
    /* BBLEVJB textures also write the unused kind0 slot-pointer word */
    uint32 unused_map0_slot_word;
} GEOMETRY_SELECTION;

extern GEOMETRY_SELECTION geometry_selection;

uint32 geometry_selection_init(void);
sint32 geometry_group_register_first(uint32 kind, uint32 index);

uint32 geometry_selection_claim_slot(uint32 group_kind, uint32 geometry_id, uint32 catalogue_idx);

uint32 geometry_selection_compact_kind(sint32 index);

#endif
