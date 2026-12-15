#include <stdlib.h>
#include <string.h>

#include "road_route.h"
#include "common.h"
#include "rider.h"
#include "actors.h"
#include "xport.h"
#include "rider_body.h"
#include "passing_actors.h"
#include "ambient_actors.h"
#include "resource_stream.h"
#include "track_map.h"
#include "session.h"
#include "camera.h"
#include "model.h"
#include "race.h"
#include "environment.h"
#include "audio_stream.h"
#include "effects.h"
#include "scene_resources.h"

static const ROAD_PIECE *road_select_route(const union ACTOR_DESCRIPTOR *descriptor, ROAD_ROUTE *candidates, uint32 directions[3], uint32 count, ROAD_ROUTE *output, uint32 *direction_out);
static uint32 road_collect_next_routes(ROAD_ROUTE *route, ROAD_ROUTE next_routes[3], uint32 directions[3], uint32 route_capacity);
static uint32 road_collect_prev_routes(ROAD_ROUTE *route, ROAD_ROUTE previous_routes[3], uint32 directions[3], uint32 route_capacity);
static const struct ROAD_SUBRECORD *find_junction_segment(const ROAD_ROUTE *record, uint32 position, uint32 selector, uint32 *output);
static uint32 road_junction_select(const sint32 point[3], const TRACK_MAP_JUNCTION *header, const TRACK_MAP_JUNCTION_LINK **sector_begin, const TRACK_MAP_JUNCTION_LINK **sector_end, uint32 hint);
static const struct ROAD_SUBRECORD *find_connection_piece(const ROAD_ROUTE *record, uint32 begin_road, uint32 end_road, uint32 *connection_direction_out, const struct TRACK_MAP_CONNECTION **connection_out);
static uint32 road_piece_distance(uint32 previous, uint32 direction, const ROAD_PIECE *piece, const sint32 point[3]);
static uint32 try_adjacent(struct ACTOR_SPATIAL *spatial, const union ACTOR_DESCRIPTOR *descriptor);

typedef struct ROAD_CURVE_ROUTES
{
    ROAD_ROUTE boundary;
    ROAD_ROUTE candidates[3];
    uint32 directions[4];
} ROAD_CURVE_ROUTES;

typedef uint32 (*ROAD_CURVE_NEIGHBORS)(ROAD_ROUTE *, ROAD_ROUTE[3], uint32[3], uint32);

static void road_select_junction_zones(ACTOR_SPATIAL *spatial, uint32 hint);
static void road_select_piece_zones(ACTOR_SPATIAL *spatial);
static void curve_copy_record(ROAD_ROUTE *destination, const ROAD_ROUTE *source);
static int curve_endpoint(const ROAD_ROUTE *record, const ROAD_PIECE *piece);
static void curve_neighbor(ROAD_ROUTE *route, ROAD_CURVE_ROUTES *neighbor_routes, const ACTOR_DESCRIPTOR *descriptor, uint32 *direction, int resolve);
static ROAD_ROUTE *curve_boundary(ROAD_ROUTE *source, ROAD_CURVE_ROUTES *routes, const ACTOR_DESCRIPTOR *descriptor, uint32 *direction);
static uint32 curve_project(const ROAD_PIECE *piece, int use_tangent, uint32 coefficient, sint32 output[3]);
static uint32 curve_ratio(uint32 numerator, uint32 denominator);
static uint32 curve_extrapolation_weight(uint32 distance, uint32 length, sint32 endpoint[3], int right, sint32 middle[3]);
static const ROAD_BLOCK *adjacent_block(const ROAD_BLOCK *block, uint32 link_id, uint32 backward);
static uint32 collect_adjacent_routes(ROAD_ROUTE *input_route, ROAD_ROUTE *candidate_routes, uint32 *route_directions, uint32 route_limit, unsigned backward);

uint32 road_blend_next_normal(uint32 distance, uint32 direction, const ROAD_ROUTE *track_record, sint16 output[3])
{
    ROAD_ROUTE record, candidates[3];
    uint32 directions[4];
    const ROAD_PIECE *track, *next_piece;
    uint32 denominator, quotient, gap, clamped;
    sint32 marker;
    int at_end;
    int numerator_positive, denominator_positive;
    FUNCTION_MARKER(0x80038550, "SLUS_010.53");
    candidates[0].state.connection_ref = 0;
    track = track_record->state.piece_ref;
    XASSERT(track != NULL);
    XASSERT(track);

    marker = track->index;
    at_end = !marker;
    if (marker)
    {
        XASSERT(track_record->state.segment_ref != NULL);
        XASSERT(track_record->state.segment_ref);

        at_end = marker == track_record->state.segment_ref->piece_count - 1;
    }
    if (at_end && road_route_exit_unavailable(track_record, 1))
        return 0;
    record = *track_record;
    if (!road_collect_next_routes(&record, candidates, directions, 3))
        return 0;
    uint32 tangent_weight = angle_tangent(track->tangent_angle);
    uint32 length_adjustment = (uint32)fixed_mul(direction, tangent_weight);
    denominator = track->length - length_adjustment;
    numerator_positive = (sint32)distance > 0;
    denominator_positive = (sint32)denominator > 0;
    quotient = fixed_unsigned_ratio((numerator_positive ? distance : 0 - distance), (denominator_positive ? denominator : 0 - denominator));
    if (numerator_positive != denominator_positive)
        quotient = 0 - quotient;
    gap = 65536 - quotient;
    clamped = (~((sint32)quotient >> 31) & quotient) + ((sint32)gap >> 31 & gap);
    next_piece = candidates[0].state.piece_ref;
    XASSERT(next_piece != NULL);
    XASSERT(next_piece);

    vector3_combine_short(track->side_axis, next_piece->side_axis, output, 65536 - clamped, clamped);
    vector3_normalize(output);
    return 1;
}

const ROAD_JUNCTION_BARRIER *road_find_junction_barrier(const ACTOR_SPATIAL *spatial)
{
    const ROAD_BLOCK *block;
    const ROAD_BARRIER_HEADER *barriers;
    const ROAD_JUNCTION_BARRIER *candidate;
    const TRACK_MAP_JUNCTION_LINK *sector_end, *sector_begin;
    const TRACK_MAP_JUNCTION *junction;
    sint32 barrier_count, begin_road, candidate_road;
    uint32 barrier_idx;
    FUNCTION_MARKER(0x8003E338, "SLUS_010.53");
    if (!spatial || !(sint16)spatial->participation_flags.word)
        return NULL;
    block = spatial->route.state.block_ref;
    if (!block || !block->barriers)
        return NULL;
    XASSERT(block->file != NULL);
    XASSERT(block->file);

    junction = track_map_find_bit(block->file->road_id);
    if (!junction || (sint32)road_junction_select(spatial->position.values, junction, &sector_begin, &sector_end, UINT32_MAX) < 0)
        return NULL;
    block = spatial->route.state.block_ref;
    XASSERT(block && block->barriers && block->section_bytes[ROAD_SECTION_NMBD] >= sizeof(*barriers));

    barriers = block->barriers;
    barrier_count = barriers->count;
    if (barrier_count <= 0)
        return NULL;
    XASSERT(sector_begin != NULL);
    XASSERT(sector_begin);

    begin_road = sector_begin->road_id;
    for (barrier_idx = 0; (sint32)barrier_idx < barrier_count; ++barrier_idx)
    {
        XASSERT(barrier_idx < (block->section_bytes[ROAD_SECTION_NMBD] - sizeof(*barriers)) / sizeof(*candidate));

        candidate = (const ROAD_JUNCTION_BARRIER *)((const uint8 *)barriers + sizeof(*barriers)) + barrier_idx;
        candidate_road = candidate->road_ids[0];
        if (candidate_road == begin_road)
        {
            XASSERT(sector_end != NULL);
            XASSERT(sector_end);

            if (candidate->road_ids[1] == sector_end->road_id)
                return candidate;
        }
        if (candidate->road_ids[1] == begin_road)
        {
            XASSERT(sector_end != NULL);
            XASSERT(sector_end);

            if (candidate_road == sector_end->road_id)
                return candidate;
        }
    }
    return NULL;
}

static void curve_copy_record(ROAD_ROUTE *destination, const ROAD_ROUTE *source)
{
    *destination = *source;
}

static int curve_endpoint(const ROAD_ROUTE *record, const ROAD_PIECE *piece)
{
    XASSERT(piece != NULL);
    XASSERT(piece);

    uint32 index = piece->index;
    XASSERT(!index || record->state.segment_ref != NULL);
    XASSERT(!(index && !record->state.segment_ref));

    return !index || index == record->state.segment_ref->piece_count - 1u;
}

static void curve_neighbor(ROAD_ROUTE *route, ROAD_CURVE_ROUTES *neighbor_routes, const ACTOR_DESCRIPTOR *descriptor, uint32 *direction, int resolve)
{
    ROAD_CURVE_NEIGHBORS collect_neighbors = ((sint32)(*direction)) > 0 ? road_collect_next_routes : road_collect_prev_routes;
    uint32 route_count = collect_neighbors(route, neighbor_routes->candidates, neighbor_routes->directions, 3);
    if (resolve)
        road_select_route(descriptor, neighbor_routes->candidates, neighbor_routes->directions, route_count, route, direction);
}

static ROAD_ROUTE *curve_boundary(ROAD_ROUTE *source, ROAD_CURVE_ROUTES *routes, const ACTOR_DESCRIPTOR *descriptor, uint32 *direction)
{
    routes->directions[0] = *direction;
    curve_copy_record(&routes->boundary, source);
    curve_neighbor(&routes->boundary, routes, descriptor, direction, 1);
    return &routes->boundary;
}

static uint32 curve_project(const ROAD_PIECE *piece, int use_tangent, uint32 coefficient, sint32 output[3])
{
    XASSERT(piece != NULL);
    XASSERT(piece);

    return vector3_add_scaled(piece->origin.values, use_tangent ? piece->tangent : piece->normal, coefficient, output);
}

static uint32 curve_ratio(uint32 numerator, uint32 denominator)
{
    int numerator_positive = ((sint32)numerator) > 0;
    int denominator_positive = ((sint32)denominator) > 0;
    uint32 ratio = fixed_unsigned_ratio(numerator_positive ? numerator : 0 - numerator, denominator_positive ? denominator : 0 - denominator);
    return numerator_positive != denominator_positive ? 0 - ratio : ratio;
}

static uint32 curve_extrapolation_weight(uint32 distance, uint32 length, sint32 endpoint[3], int right, sint32 middle[3])
{
    uint32 distance_ratio;
    if (((sint32)length) > 0)
    {
        uint32 blend_weight = 0 - fixed_unsigned_ratio(0, length);
        vector3_combine_wide(middle, endpoint, endpoint, 0x10000 - blend_weight, blend_weight);
        length = 0;
    }
    distance_ratio = fixed_unsigned_ratio(0 - distance, 0 - length);
    return right ? 0x8000 - distance_ratio : 0x8000 + distance_ratio;
}

void road_project_curve(const ACTOR_DESCRIPTOR *descriptor, uint32 target_distance, uint32 initial_distance, uint32 input_direction, ROAD_ROUTE *input_route, sint32 position_output[3], ROAD_ROUTE *route_output)
{
    ROAD_ROUTE *route = input_route;
    ROAD_ROUTE *saved_route;
    ROAD_ROUTE route_copy;
    ROAD_CURVE_ROUTES neighbor_routes;
    VEC3 control_points[3];
    sint32 *endpoint;
    const ROAD_PIECE *saved_piece = input_route->state.piece_ref;
    const ROAD_PIECE *original_piece = saved_piece;
    uint32 direction = ((sint32)input_direction) > 0 ? 1 : UINT32_MAX;
    const ROAD_PIECE *piece, *next_piece;
    uint32 old_direction, length, distance;
    uint32 old_coefficient, next_coefficient, coefficient, weight, component;
    uint32 square;
    sint32 half;
    uint32 start_term;
    uint32 middle_term;
    int smooth;

    FUNCTION_MARKER(0x800386DC, "SLUS_010.53");
    XASSERT((sint32)input_direction <= 0 || original_piece != NULL);
    XASSERT(!((sint32)input_direction > 0 && !original_piece));

    distance = ((sint32)input_direction) > 0 ? original_piece->length - initial_distance : initial_distance;
    if (((sint32)distance) < ((sint32)target_distance))
    {
        const ACTOR_DESCRIPTOR *route_descriptor = descriptor;
        do
        {
            piece = route->state.piece_ref;
            if (!curve_endpoint(route, piece))
                route->state.piece_ref = road_block_piece(route->state.block_ref, road_block_piece_index(route->state.block_ref, piece) + direction);
            else
            {
                neighbor_routes.directions[0] = direction;
                if (route == input_route)
                {
                    route = &route_copy;
                    curve_copy_record(route, input_route);
                }
                if (road_route_exit_unavailable(route, direction))
                {
                    piece = route->state.piece_ref;
                    curve_project(piece, 1, ((sint32)direction) > 0 ? target_distance - distance : distance - target_distance, position_output);
                    if (route_output)
                    {
                        curve_copy_record(route_output, route);
                    }
                    return;
                }
                curve_neighbor(route, &neighbor_routes, route_descriptor, &direction, 1);
            }
            piece = route->state.piece_ref;
            XASSERT(piece != NULL);
            XASSERT(piece);

            distance += piece->length;
        } while (((sint32)distance) < ((sint32)target_distance));
    }
    saved_route = route;
    if (route_output)
        curve_copy_record(route_output, route);
    original_piece = route->state.piece_ref;
    old_direction = direction;
    XASSERT(original_piece != NULL);
    XASSERT(original_piece);

    length = original_piece->length;
    distance -= target_distance;
    if (((sint32)direction) > 0)
    {
        old_coefficient = (uint32)original_piece->curve_coefficients[0] << 13;
        distance = length - distance;
    }
    else
        old_coefficient = (uint32)original_piece->curve_coefficients[1] << 13;
    piece = route->state.piece_ref;
    direction = 1;
    if (curve_endpoint(route, piece))
        route = curve_boundary(saved_route, &neighbor_routes, descriptor, &direction);
    else
        route->state.piece_ref = road_block_piece(route->state.block_ref, road_block_piece_index(route->state.block_ref, piece) + 1);
    next_piece = route->state.piece_ref;
    XASSERT(next_piece != NULL);
    XASSERT(next_piece);

    if (((sint32)direction) > 0)
        next_coefficient = (uint32)next_piece->curve_coefficients[((sint32)old_direction) > 0 ? 0 : 1] << 13;
    else
    {
        next_coefficient = (uint32)next_piece->curve_coefficients[((sint32)old_direction) > 0 ? 1 : 0] << 13;
        length += next_piece->length;
    }
    if (((sint32)distance) < ((sint32)length) >> 1)
    {
        curve_project(next_piece, 0, next_coefficient, control_points[2].values);
        curve_project(original_piece, 0, old_coefficient, control_points[1].values);
        endpoint = control_points[2].values;
        smooth = ((sint32)distance) < 0;
        if (smooth)
        {
            weight = curve_extrapolation_weight(distance, length, endpoint, 0, control_points[1].values);
            route = saved_route;
            route->state.piece_ref = original_piece;
            direction = UINT32_MAX;
            if (curve_endpoint(route, original_piece))
                route = curve_boundary(saved_route, &neighbor_routes, descriptor, &direction);
            else
                route->state.piece_ref = road_block_piece(route->state.block_ref, road_block_piece_index(route->state.block_ref, original_piece) - 1);
            if (((sint32)direction) < 0)
            {
                piece = route->state.piece_ref;
                XASSERT(piece != NULL);
                XASSERT(piece);

                coefficient = (uint32)piece->curve_coefficients[((sint32)old_direction) > 0 ? 0 : 1] << 13;
            }
            else
            {
                XASSERT(route->state.segment_ref != NULL);
                XASSERT(route->state.segment_ref);

                if (route->state.segment_ref->piece_count >= 2)
                    route->state.piece_ref = road_block_piece(route->state.block_ref, road_block_piece_index(route->state.block_ref, route->state.piece_ref) + 1);
                else
                    curve_neighbor(route, &neighbor_routes, descriptor, &direction, 0);
                piece = route->state.piece_ref;
                XASSERT(piece != NULL);
                XASSERT(piece);

                uint32 coefficient_byte = (uint8)piece->curve_coefficients[0];
                if (((sint32)(direction ^ old_direction)) < 0)
                    coefficient = ((sint32)(coefficient_byte << 24)) >> 11;
                else
                    coefficient = (uint32)piece->curve_coefficients[1] << 13;
            }
            curve_project(piece, 0, coefficient, control_points[0].values);
        }
        else
            weight = curve_ratio(distance, length);
    }
    else
    {
        curve_project(original_piece, 0, old_coefficient, control_points[0].values);
        curve_project(next_piece, 0, next_coefficient, control_points[1].values);
        distance = length - distance;
        endpoint = control_points[0].values;
        smooth = ((sint32)distance) < 0;
        if (smooth)
        {
            uint32 preceding_direction;
            weight = curve_extrapolation_weight(distance, length, endpoint, 1, control_points[1].values);
            piece = route->state.piece_ref;
            saved_route = route;
            preceding_direction = direction;
            if (curve_endpoint(route, piece))
                route = curve_boundary(saved_route, &neighbor_routes, descriptor, &direction);
            else
                route->state.piece_ref = road_block_piece(route->state.block_ref, road_block_piece_index(route->state.block_ref, piece) + preceding_direction);
            uint32 piece_offset = ((sint32)preceding_direction) < 0 && ((sint32)direction) > 0;
            piece = road_block_piece(route->state.block_ref, road_block_piece_index(route->state.block_ref, route->state.piece_ref) + piece_offset);
            curve_project(piece, 0, (uint32)piece->curve_coefficients[0] << 13, control_points[2].values);
        }
        else
            weight = curve_ratio(distance, length);
    }
    if (!smooth)
        vector3_combine_wide(control_points[1].values, endpoint, position_output, 0x10000 - weight, weight);
    else
    {
        square = (uint32)fixed_mul(weight, weight);
        half = ((sint32)square) >> 1;
        for (component = 0; component < 3; ++component)
        {
            start_term = (uint32)fixed_mul((uint32)half + 0x8000 - weight, control_points[0].values[component]);
            middle_term = (uint32)fixed_mul(weight - (square - 0x8000), control_points[1].values[component]);
            uint32 end_term = (uint32)fixed_mul(half, control_points[2].values[component]);
            position_output[component] = start_term + middle_term + end_term;
        }
    }
    input_route->state.piece_ref = saved_piece;
    return;
}

const ROAD_PIECE *road_advance_route(const ACTOR_DESCRIPTOR *descriptor, const ACTOR_SPATIAL *spatial, ROAD_ROUTE *route, uint32 delta)
{
    ROAD_ROUTE candidates[3] = {0};
    uint32 directions[3] = {0};
    const ROAD_PIECE *current;
    uint32 direction;
    uint32 magnitude;
    uint32 covered;
    uint32 progress = 0;
    uint32 piece_idx;
    uint32 route_count;
    uint32 (*collect_neighbors)(ROAD_ROUTE *, ROAD_ROUTE[3], uint32[3], uint32);
    FUNCTION_MARKER(0x8003775C, "SLUS_010.53");
    if (!route)
        return 0;
    current = route->state.piece_ref;
    if (!delta)
        return current;
    if (descriptor)
    {
        XASSERT(spatial);

        direction = spatial->road_position.direction;
    }
    else
        direction = (((sint32)delta) > 0) ? 1 : (UINT32_MAX);
    if (((sint32)direction) > 0)
    {
        XASSERT(current != NULL);
        XASSERT(current);

        covered = current->length - route->state.progress;
    }
    else
        covered = route->state.progress;
    magnitude = delta + (((sint32)delta) >> 31) ^ ((sint32)delta) >> 31;
    directions[0] = direction;
    if (((sint32)covered) >= ((sint32)magnitude))
    {
        progress = route->state.progress;
        progress = (((sint32)direction) > 0) ? (progress + magnitude) : (progress - magnitude);
    }
    else
    {
        XASSERT(route->state.piece_ref != NULL);
        XASSERT(route->state.piece_ref);

        piece_idx = route->state.piece_ref->index;
        XASSERT(!piece_idx || route->state.segment_ref != NULL);
        XASSERT(!(piece_idx && !route->state.segment_ref));

        if (!piece_idx || piece_idx == ((uint32)route->state.segment_ref->piece_count) - 1)
        {
            collect_neighbors = (((sint32)direction) > 0) ? road_collect_next_routes : road_collect_prev_routes;
            route_count = collect_neighbors(route, candidates, directions, 3);
            current = road_select_route(descriptor, candidates, directions, route_count, route, &direction);
        }
        else
        {
            current = road_block_piece(route->state.block_ref, road_block_piece_index(route->state.block_ref, current) + (((sint32)direction > 0) ? 1 : UINT32_MAX));
            route->state.piece_ref = current;
        }
        while (((sint32)covered) < ((sint32)magnitude))
        {
            XASSERT(current != NULL);
            XASSERT(current);

            uint32 length = current->length;
            uint32 remaining = magnitude - covered;
            if (((sint32)length) >= ((sint32)remaining))
            {
                progress = (((sint32)direction) > 0) ? remaining : (length - remaining);
                covered = magnitude;
            }
            else
            {
                XASSERT(route->state.piece_ref != NULL);
                XASSERT(route->state.piece_ref);

                piece_idx = route->state.piece_ref->index;
                XASSERT(!piece_idx || route->state.segment_ref != NULL);
                XASSERT(!(piece_idx && !route->state.segment_ref));

                covered += length;
                if (!piece_idx || piece_idx == ((uint32)route->state.segment_ref->piece_count) - 1)
                {
                    if (road_route_exit_unavailable(route, direction))
                        break;
                    collect_neighbors = (((sint32)direction) > 0) ? road_collect_next_routes : road_collect_prev_routes;
                    route_count = collect_neighbors(route, candidates, directions, 3);
                    current = road_select_route(descriptor, candidates, directions, route_count, route, &direction);
                }
                else
                {
                    current = road_block_piece(route->state.block_ref, road_block_piece_index(route->state.block_ref, current) + (((sint32)direction > 0) ? 1 : UINT32_MAX));
                    route->state.piece_ref = current;
                }
            }
        }
    }
    route->state.progress = progress;
    return current;
}

uint32 road_route_exit_unavailable(const ROAD_ROUTE *track, uint32 direction)
{
    const ROAD_BLOCK *root;
    uint32 target;
    const TRACK_MAP_JUNCTION_LINK *point;
    const TRACK_MAP_JUNCTION *lookup;
    const TRACK_MAP_BLOCK *target_block;
    const TRACK_MAP_ENDPOINTS *endpoints;
    sint32 segment;
    FUNCTION_MARKER(0x800394F0, "SLUS_010.53");
    if (!track->state.block_ref)
        return 1;
    XASSERT(track->state.route_ref != NULL);
    XASSERT(track->state.route_ref);

    if (track->state.route_ref->flags == 1)
        return 0;
    XASSERT(track->state.piece_ref != NULL);
    XASSERT(track->state.piece_ref);

    segment = track->state.piece_ref->index;
    if (segment || (sint32)direction >= 0)
    {
        XASSERT(track->state.segment_ref != NULL);
        XASSERT(track->state.segment_ref);

        if (segment < track->state.segment_ref->piece_count - 1 || (sint32)direction <= 0)
            return 0;
    }
    root = track->state.block_ref;
    XASSERT(root->file != NULL);
    XASSERT(root->file);

    if (!root->file->kind)
    {
        endpoints = track_map_find_bst(root->file->road_id);
        if (!endpoints)
            return 1;
        target = endpoints->backward;
        if ((sint32)direction > 0)
            target = endpoints->forward;
    }
    else
    {
        lookup = track_map_find_bit(root->file->road_id);
        if (!lookup)
            return 1;
        XASSERT(track->state.route_ref != NULL);
        XASSERT(track->state.route_ref);

        point = track_map_find_junction_link(lookup, track->state.route_ref->road_id);
        if (!point)
            return 1;
        if (root->file->junction_flags == 1)
        {
            if ((sint32)direction > 0)
                target = (((sint16)point->direction) > 0 ? ((sint16)point->next_block) : ((sint16)lookup->default_block));
            else
                target = (((sint16)point->direction) <= 0 ? ((sint16)point->next_block) : ((sint16)lookup->default_block));
        }
        else
        {
            if ((sint32)(direction ^ point->direction) < 0)
                return 0;
            target = lookup->default_block;
        }
    }
    if (target == UINT32_MAX)
        return 1;
    target_block = track_map_find_btt(target);
    if (!target_block)
        return 1;
    return (target_block->slot ? target_block->slot->buffer_base : NULL) == NULL;
}

void road_refresh_selection(ACTOR_SPATIAL *spatial, uint32 reset, uint32 hint)
{
    FUNCTION_MARKER(0x8003DF54, "SLUS_010.53");
    XASSERT(spatial);

    if (reset == 1)
        spatial->road_selection = (ROAD_SELECTION){0};
    if (spatial->road_position.route_key >> 16 == 1)
    {
        spatial->road_selection.state.side_ref = NULL;
        road_select_junction_zones(spatial, hint);
    }
    else
    {
        spatial->road_selection.state.record_ref = NULL;
        road_select_piece_zones(spatial);
    }
}

static const ROAD_BLOCK *adjacent_block(const ROAD_BLOCK *block, uint32 link_id, uint32 backward)
{
    XASSERT(block && block->file);

    const TRACK_MAP_BLOCK *map_block = track_map_find_btt(block->file->road_id);
    uint32 adjacent_block_id = 0xffffffff;
    const TRACK_MAP_JUNCTION_LINK *junction_link;
    const TRACK_MAP_JUNCTION *junction;
    const TRACK_MAP_ENDPOINTS *endpoints;
    if (!map_block)
        return NULL;
    if (!(uint32)map_block->data->kind)
    {
        endpoints = track_map_find_bst(block->file->road_id);
        if (endpoints)
            adjacent_block_id = (backward ? endpoints->backward : endpoints->forward);
    }
    else
    {
        junction = track_map_find_bit(block->file->road_id);
        if (junction)
        {
            if (!map_block->data->boundary_kind)
                adjacent_block_id = junction->default_block;
            else
            {
                junction_link = track_map_find_junction_link(junction, link_id);
                if (junction_link)
                {
                    adjacent_block_id = ((uint32)(((sint32)((uint32)junction_link->direction)) > 0) != backward ? junction_link->next_block : junction->default_block);
                }
            }
        }
    }
    map_block = track_map_find_btt(adjacent_block_id);
    return map_block ? (map_block->slot ? &map_block->slot->road : NULL) : NULL;
}

static const ROAD_BLOCK *road_load_next_block(const ROAD_BLOCK *segment, uint32 link_id)
{
    FUNCTION_MARKER(0x8003C840, "SLUS_010.53");
    return adjacent_block(segment, link_id, 0);
}

static const ROAD_BLOCK *road_load_prev_block(const ROAD_BLOCK *segment, uint32 link_id)
{
    FUNCTION_MARKER(0x8003C948, "SLUS_010.53");
    return adjacent_block(segment, link_id, 1);
}

static uint32 rider_select_road_route(RIDER_ACTOR *rider, const ROAD_ROUTE *candidates, uint32 count)
{
    XASSERT(rider);

    uint32 desired = 0xFFFFFFFF;
    uint32 fallback_idx = count - 2;
    uint32 identity;
    uint32 road;
    uint32 random_index = 0;
    uint32 index;
    ROAD_INTERSECTION_REFERENCE selected_route;
    int player;
    FUNCTION_MARKER(0x8003CCA0, "SLUS_010.53");
    if (rider->motion.descriptor.state.tag >= cur_session->player_count && (rider->descriptor->kind_flags & 15) == 2 && rider->motion.spatial.speed < 131)
    {
        index = rider_event_count(&rider->events);
        XASSERT(index <= RIDER_EVENT_CAPACITY);

        const RIDER_EVENT *last = index ? rider_event_at(&rider->events, index - 1) : NULL;
        if (last)
            identity = last->arg;
        if (last && identity != 224 && !(identity >> 5))
        {
            HEAP_BLOCK *pool_base = actor_pool_state[0].allocation.reservation;
            if (pool_base || identity)
            {
                XASSERT((pool_base && (identity < actor_pool_state[0].capacity)) && (identity < RIDER_ACTOR_LIMIT));

                const RIDER_ACTOR *target = &rider_actors[identity];
                desired = (uint16)target->motion.spatial.road_position.route_key;
            }
        }
    }
    if (((sint16)race_layout.intersection_count) == -1)
        return (count == 2) ? (random_next() % count) : fallback_idx;
    XASSERT(candidates && candidates[0].state.block_ref && candidates[0].state.block_ref->file);

    selected_route = road_intersection_find_connected(rider->motion.spatial.intersection, candidates[0].state.block_ref->file->junction_id);
    if (!road_intersection_present(selected_route))
        return fallback_idx;
    if (((sint32)road_intersection_road_count(selected_route)) >= 2)
    {
        uint32 random = random_next();
        random_index = count ? (random % count) : random;
    }
    if (((sint32)count) <= 0)
        return fallback_idx;
    player = rider->motion.descriptor.state.tag < cur_session->player_count;
    for (index = 0; ((sint32)index) < ((sint32)count); ++index)
    {
        if (!player && (rider->descriptor->kind_flags & 15) == 2 && desired != 0xFFFFFFFF)
        {
            if (((uint32)candidates[index].state.connection_ref->road_ids[1]) == desired)
                return index;
        }
        else
        {
            road = candidates[index].state.connection_ref->road_ids[1];
            if (road == road_intersection_road(selected_route, random_index))
                return index;
        }
    }

    return fallback_idx;
}

static const ROAD_PIECE *road_select_route(const ACTOR_DESCRIPTOR *descriptor, ROAD_ROUTE *candidates, uint32 directions[3], uint32 count, ROAD_ROUTE *output, uint32 *direction_out)
{
    RIDER_ACTOR *rider = NULL;
    uint32 kind = 6;
    uint32 index = 0xFFFFFFFF;
    uint32 desired = 0xFFFFFFFF;
    uint32 identity;
    uint32 player;
    uint32 road;
    const TRACK_MAP_INTERSECTION *old;
    uint32 current;
    FUNCTION_MARKER(0x80039048, "SLUS_010.53");
    if (descriptor)
    {
        identity = descriptor->state.tag;
        kind = identity >> 5;
        if (!kind)
        {
            HEAP_BLOCK *pool_base = actor_pool_state[0].allocation.reservation;
            if (pool_base || identity)
            {
                XASSERT((pool_base && (identity < actor_pool_state[0].capacity)) && (identity < RIDER_ACTOR_LIMIT));

                rider = &rider_actors[identity];
            }
        }
    }
    if (!candidates[0].state.connection_ref)
    {
        if (rider && rider->motion.spatial.route.state.connection_ref)
        {
            rider->events.route_choice = 255;
            rider->events.route_intersection = NULL;
        }
        if (output->state.segment_ref == candidates[0].state.segment_ref)
            output->state.piece_ref = candidates[0].state.piece_ref;
        else
            *output = candidates[0];
        uint32 candidate_direction = directions[0];
        if (candidate_direction == 1 || candidate_direction == 0xFFFFFFFF)
            *direction_out = candidate_direction;
        return output->state.piece_ref;
    }
    if (((sint32)count) < 2)
    {
        if (output->state.segment_ref == candidates[0].state.segment_ref)
            output->state.piece_ref = candidates[0].state.piece_ref;
        else
        {
            *output = candidates[0];
            *direction_out = directions[0];
        }
        return output->state.piece_ref;
    }
    if (kind == 3)
    {
        uint32 traffic_index = descriptor->state.tag & 31;
        XASSERT(candidates[0].state.route_ref);

        if (road_intersection_present(road_intersection_find(candidates[0].state.route_ref->road_id)))
        {
            if (cur_session->race_mode & 1)
            {
                XASSERT(traffic_index < PASSING_ACTOR_LIMIT);

                const PASSING_ACTOR_STATE *traffic = &passing_actor_states[traffic_index];
                if (!traffic->descriptor.state.geometry_kind)
                {
                    player = traffic->control.state.rider_index;
                    if (((sint32)player) < ((sint32)actor_pool_state[0].active_count))
                    {
                        HEAP_BLOCK *pool_base = actor_pool_state[0].allocation.reservation;
                        if (pool_base || player)
                        {
                            XASSERT((pool_base && (player < actor_pool_state[0].capacity)) && (player < RIDER_ACTOR_LIMIT));

                            const RIDER_ACTOR *current_rider = &rider_actors[player];
                            if (!(current_rider->motion.spatial.road_position.route_key >> 16))
                                desired = current_rider->motion.spatial.road_position.route_key;
                        }
                    }
                }
            }
            for (current = 0; ((sint32)current) < ((sint32)count); ++current)
            {
                road = candidates[current].state.connection_ref->road_ids[1];
                if (cur_session->race_mode & 16)
                {
                    if (road_intersection_present(road_intersection_find_road(road)) && road - 11 >= 2 && road != 20 && road != 26)
                    {
                        index = current;
                        break;
                    }
                }
                else if (desired != 0xFFFFFFFF && road == desired || road_intersection_present(road_intersection_find_road(road)))
                {
                    index = current;
                    break;
                }
            }
        }
        if (index == 0xFFFFFFFF)
        {
            if (cur_session->race_mode & 16)
            {
                for (current = 0; ((sint32)current) < ((sint32)count); ++current)
                {
                    uint32 candidate_road_id = (uint16)candidates[current].state.connection_ref->road_ids[1];
                    road = ((sint16)candidate_road_id);
                    if (candidate_road_id - 11 >= 2 && road != 20 && road != 26)
                    {
                        index = current;
                        break;
                    }
                }
            }
            else
                index = random_next() % count;
        }
    }
    else if (kind)
        index = random_next() % count;
    else if (rider)
    {
        if (rider->motion.descriptor.state.tag < cur_session->player_count || (rider->descriptor->kind_flags & 15) != 2)
        {
            old = rider->events.route_intersection;
            if (old)
            {
                if (old->route_id == candidates[0].state.intersection_ref->route_id)
                    index = ((sint8)rider->events.route_choice);
                else
                {
                    rider->events.route_choice = 255;
                    rider->events.route_intersection = NULL;
                }
            }
        }
        if (index == 0xFFFFFFFF)
            index = rider_select_road_route(rider, candidates, count);
    }
    if (index >= count)
        index = 0;
    *output = candidates[index];
    *direction_out = directions[index];
    if (rider && !rider->events.route_intersection)
    {
        rider->events.route_choice = (uint8)index;
        rider->events.route_intersection = output->state.intersection_ref;
    }
    return output->state.piece_ref;
}

static uint32 collect_adjacent_routes(ROAD_ROUTE *input_route, ROAD_ROUTE *candidate_routes, uint32 *route_directions, uint32 route_limit, unsigned backward)
{
    XASSERT(input_route);

    const ROAD_BLOCK *block = input_route->state.block_ref;
    const ROAD_GROUP *route_group = input_route->state.route_ref;
    const ROAD_SUBRECORD *route_segment = input_route->state.segment_ref;
    const TRACK_MAP_CONNECTION *route_connection = input_route->state.connection_ref;
    const ROAD_PIECE *input_piece = input_route->state.piece_ref;
    const ROAD_PIECE *selected_piece = NULL;
    uint32 selection_case = 0;
    uint32 route_count = 0;
    const ROAD_BLOCK *source_block;
    uint32 connection_count;
    uint32 connection_idx;
    uint32 piece_idx;
    uint32 road_id;
    uint32 positive_connection_dir;
    const TRACK_MAP_JUNCTION_LINK *junction_link;
    const TRACK_MAP_JUNCTION *junction;
    const TRACK_MAP_PROJECTION *projection;
    const TRACK_MAP_CONNECTION *connection;
    const TRACK_MAP_INTERSECTION *intersection;
    ROAD_ROUTE *candidate_route;
    const TRACK_MAP_CONNECTION **connections;
    sint32 connection_capacity;
    uint32 input_piece_idx;
    XASSERT(block && block->file && block->pieces && input_piece && (backward || route_segment));

    input_piece_idx = road_block_piece_index(block, input_piece);
    if (backward ? (((uint32)input_piece->index) != 0) : (((sint32)((uint32)input_piece->index)) < ((sint32)(((uint32)route_segment->piece_count) - 1))))
    {
        selected_piece = road_block_piece(block, backward ? input_piece_idx - 1 : input_piece_idx + 1);
        route_group = NULL;
        selection_case = 1;
        goto tail;
    }
    source_block = block;
    if (!((uint32)block->file->kind))
    {
        block = backward ? road_load_prev_block(block, 0xffffffff) : road_load_next_block(block, 0xffffffff);
        if (!block)
            goto tail;
        XASSERT(block->file);

        route_group = (!((uint32)block->file->kind)) ? block->groups : road_block_find_group(block, source_block->file->junction_id);
        if (route_group)
            selection_case = 1;
        goto tail;
    }
    junction = track_map_find_bit(block->file->road_id);
    if (!junction)
        goto tail;
    XASSERT(route_group);

    if (route_group == block->groups)
        route_group = road_block_group(block, 0);
    if (block->file->junction_flags == 1)
    {
        junction_link = track_map_find_junction_link(junction, route_group->road_id);
        if (!junction_link)
            goto tail;
        road_id = route_group->road_id;
        block = backward ? road_load_prev_block(block, road_id) : road_load_next_block(block, road_id);
        if (!block)
            goto tail;
        XASSERT(block->file);

        route_group = (!((uint32)block->file->kind)) ? block->groups : road_block_find_group(block, junction_link->road_id);
        if (route_group)
            selection_case = 1;
        goto tail;
    }
    if (route_group->flags)
    {
        if (!backward && !route_connection)
            goto tail;
        if (backward)
            route_group = NULL;
        road_id = 0xffffffff;
        if (route_connection)
        {
            connection = route_connection;
            projection = track_map_find_gpdt(connection);
            if (!projection)
                goto tail;
            road_id = connection->road_ids[((uint32)(((sint32)((uint32)connection->direction)) > 0) == (uint32)(((sint32)((uint32)projection->direction)) > 0)) ? (backward ? 0 : 1) : (backward ? 1 : 0)];
        }
        route_group = NULL;
        junction_link = track_map_find_junction_link(junction, road_id);
        if (junction_link)
            route_group = road_block_find_group(block, junction_link->road_id);
        if (route_group)
        {
            route_segment = road_block_subrecord(block, route_group->first_subrecord);
            piece_idx = route_segment->first_piece;
            if (backward ? (((sint32)((uint32)junction_link->direction)) <= 0) : (((sint32)((uint32)junction_link->direction)) < 0))
                piece_idx += route_segment->piece_count - 1;
            selected_piece = road_block_piece(block, piece_idx);
            selection_case = 2;
            route_directions[0] = junction_link->direction;
        }
        goto tail;
    }
    junction_link = track_map_find_junction_link(junction, route_group->road_id);
    if (!junction_link)
        goto tail;
    if (((sint32)((uint32)junction_link->direction)) > 0 != backward)
    {
        road_id = route_group->road_id;
        route_group = NULL;
        block = backward ? road_load_prev_block(block, road_id) : road_load_next_block(block, road_id);
        if (block)
            route_group = road_block_find_group(block, junction_link->road_id);
        if (route_group)
            selection_case = 1;
        goto tail;
    }
    intersection = track_map_find_ipt(block->file->road_id);
    if (!intersection)
        goto tail;
    connection_capacity = intersection->pdt_count;
    connections = malloc(((uintptr)((connection_capacity > 0) ? connection_capacity : 1)) * (sizeof(*connections)));
    XASSERT(connections);

    connection_count = track_map_collect_pdt(intersection, junction_link->road_id, connections, route_limit);
    if (((sint32)connection_count) <= 0 || ((sint32)connection_count) >= ((sint32)route_limit))
    {
        free(connections);
        goto tail;
    }
    for (connection_idx = 0; connection_idx < connection_count; ++connection_idx)
    {
        route_connection = connections[connection_idx];
        connection = route_connection;
        projection = track_map_find_gpdt(connection);
        if (!projection)
            continue;
        route_group = road_block_group(block, projection->route_index);
        route_segment = road_block_subrecord(block, route_group->first_subrecord + projection->segment_index);
        positive_connection_dir = ((sint32)((uint32)connection->direction)) > 0;
        piece_idx = route_segment->first_piece;
        if (positive_connection_dir != ((uint32)(((sint32)((uint32)projection->direction)) > 0)))
            piece_idx += route_segment->piece_count - 1;
        selected_piece = road_block_piece(block, piece_idx);
        route_directions[0] = positive_connection_dir ? (uint32)projection->direction : (0 - (uint32)projection->direction);
        ++route_directions;
        candidate_route = candidate_routes + route_count;
        candidate_route->state.progress = input_route->state.progress;
        sint32 lateral = input_route->state.lateral;
        candidate_route->state.block_ref = block;
        candidate_route->state.route_ref = route_group;
        candidate_route->state.segment_ref = route_segment;
        candidate_route->state.piece_ref = selected_piece;
        candidate_route->state.connection_ref = route_connection;
        candidate_route->state.intersection_ref = intersection;
        candidate_route->state.lateral = lateral;
        ++route_count;
        selection_case = 1;
    }

    free(connections);
tail:
    if (!selection_case)
    {
        candidate_route = candidate_routes + route_count;
        *candidate_route = *input_route;
        return route_count + 1;
    }

    if (route_count)
        return route_count;
    if (!route_group)
    {
        if (route_segment == input_route->state.segment_ref || selected_piece == input_piece)
        {
            candidate_routes[0] = *input_route;
            candidate_routes[0].state.piece_ref = selected_piece;
            return 1;
        }
    }
    if (selection_case != 2)
    {
        if (route_group == block->groups)
            route_group = road_block_group(block, 0);
        route_segment = road_block_subrecord(block, route_group->first_subrecord);
        piece_idx = route_segment->first_piece;
        if (backward)
            piece_idx += route_segment->piece_count - 1;
        route_directions[0] = backward ? 0xffffffff : 1;
        selected_piece = road_block_piece(block, piece_idx);
    }
    candidate_routes[0].state.progress = input_route->state.progress;
    sint32 lateral = input_route->state.lateral;
    candidate_routes[0].state.block_ref = block;
    candidate_routes[0].state.route_ref = route_group;
    candidate_routes[0].state.segment_ref = route_segment;
    candidate_routes[0].state.piece_ref = selected_piece;
    candidate_routes[0].state.intersection_ref = 0;
    candidate_routes[0].state.connection_ref = 0;
    candidate_routes[0].state.lateral = lateral;
    return 1;
}

static uint32 road_collect_next_routes(ROAD_ROUTE *route, ROAD_ROUTE next_routes[3], uint32 directions[3], uint32 route_capacity)
{
    FUNCTION_MARKER(0x80037A30, "SLUS_010.53");
    return collect_adjacent_routes(route, next_routes, directions, route_capacity, 0);
}

static uint32 road_collect_prev_routes(ROAD_ROUTE *route, ROAD_ROUTE previous_routes[3], uint32 directions[3], uint32 route_capacity)
{
    FUNCTION_MARKER(0x80037FBC, "SLUS_010.53");
    return collect_adjacent_routes(route, previous_routes, directions, route_capacity, 1);
}

const ROAD_PIECE *road_route_update_piece(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, ROAD_ROUTE *route, const sint32 point[3])
{
    XASSERT(spatial && descriptor && route);

    ROAD_ROUTE traversal_route = {0};
    ROAD_ROUTE candidates[3] = {0};
    uint32 directions[3] = {0};
    const ROAD_PIECE *selected_piece;
    const ROAD_PIECE *candidate_piece;
    uint32 distance = 0;
    uint32 previous_direction;
    uint32 direction;
    uint32 last_distance = 0;
    uint32 route_count;
    uint32 piece_idx;
    uint32 difference;
    uint32 sign;
    uint32 axis;
    uint32 (*collect_neighbors)(ROAD_ROUTE *, ROAD_ROUTE *, uint32 *, uint32);
    FUNCTION_MARKER(0x80036B14, "SLUS_010.53");
    traversal_route.state.segment_ref = route->state.segment_ref;
    traversal_route.state.piece_ref = route->state.piece_ref;
    selected_piece = route->state.piece_ref;
    XASSERT(selected_piece);

    for (axis = 0; axis < 3; ++axis)
    {
        distance += (uint32)(((uint64)(((sint64)((point[axis] - selected_piece->origin.values[axis]))) * (selected_piece->tangent[axis] * 16))) >> 16);
    }

    if (!distance)
        goto done;
    direction = (((sint32)distance) > 0) ? 1 : (UINT32_MAX);
    previous_direction = direction;
    directions[0] = direction;
    candidate_piece = selected_piece;
    piece_idx = traversal_route.state.piece_ref->index;
    XASSERT(!piece_idx || traversal_route.state.segment_ref);

    if (piece_idx && piece_idx != ((uint32)traversal_route.state.segment_ref->piece_count) - 1)
    {
        const ROAD_BLOCK *block = traversal_route.state.block_ref ? traversal_route.state.block_ref : route->state.block_ref;
        candidate_piece = road_block_piece(block, road_block_piece_index(block, candidate_piece) + previous_direction);
        traversal_route.state.piece_ref = candidate_piece;
    }
    else
    {
        traversal_route = *route;
        traversal_route.state.piece_ref = candidate_piece;
        collect_neighbors = (((sint32)direction) <= 0) ? road_collect_prev_routes : road_collect_next_routes;
        route_count = collect_neighbors(&traversal_route, candidates, directions, 3);
        candidate_piece = road_select_route(descriptor, candidates, directions, route_count, &traversal_route, &direction);
    }
    distance = road_piece_distance(previous_direction, direction, candidate_piece, point);
    while (((sint32)direction) > 0 && ((sint32)distance) >= 0 || ((sint32)direction) < 0 && ((sint32)distance) < 0)
    {
        if (route->state.segment_ref == traversal_route.state.segment_ref)
            route->state.piece_ref = traversal_route.state.piece_ref;
        else
            *route = traversal_route;
        selected_piece = route->state.piece_ref;
        if (spatial->surface_contact.state.flags & 128 && selected_piece->support_direction)
        {
            uint32 slot = descriptor->state.tag;
            HEAP_BLOCK *pool_base = actor_pool_state[0].allocation.reservation;
            XASSERT((pool_base && (slot < actor_pool_state[0].capacity)) && (slot < RIDER_ACTOR_LIMIT));

            rider_actors[slot].pose.ground_ref = (RIDER_SUPPORT){.kind = RIDER_SUPPORT_PIECE, .source.piece = selected_piece};
        }
        previous_direction = direction;
        piece_idx = traversal_route.state.piece_ref->index;
        XASSERT(!piece_idx || traversal_route.state.segment_ref);

        if (piece_idx && piece_idx != ((uint32)traversal_route.state.segment_ref->piece_count) - 1)
        {
            const ROAD_BLOCK *block = traversal_route.state.block_ref ? traversal_route.state.block_ref : route->state.block_ref;
            candidate_piece = road_block_piece(block, road_block_piece_index(block, candidate_piece) + previous_direction);
            traversal_route.state.piece_ref = candidate_piece;
        }
        else
        {
            if (!traversal_route.state.block_ref)
            {
                traversal_route = *route;
                traversal_route.state.piece_ref = candidate_piece;
            }
            if (road_route_exit_unavailable(&traversal_route, direction))
            {
                if (descriptor->state.tag < cur_session->player_count)
                    (void)0;
                break;
            }
            collect_neighbors = (((sint32)direction) <= 0) ? road_collect_prev_routes : road_collect_next_routes;
            route_count = collect_neighbors(&traversal_route, candidates, directions, 3);
            candidate_piece = road_select_route(descriptor, candidates, directions, route_count, &traversal_route, &direction);
        }
        distance = road_piece_distance(previous_direction, direction, candidate_piece, point);
        difference = distance - last_distance;
        sign = ((sint32)difference) >> 31;
        difference = difference + sign ^ sign;
        last_distance = distance;
        if (((sint32)difference) < 131)
            break;
    }

    if (((sint32)previous_direction) < 0 && ((sint32)direction) < 0 && ((sint32)distance) > 0 && ((sint32)distance) < (sint32)traversal_route.state.piece_ref->length)
    {
        if (route->state.segment_ref == traversal_route.state.segment_ref)
            route->state.piece_ref = traversal_route.state.piece_ref;
        else
            *route = traversal_route;
        selected_piece = route->state.piece_ref;
        if (spatial->surface_contact.state.flags & 128 && selected_piece->support_direction)
        {
            uint32 slot = descriptor->state.tag;
            HEAP_BLOCK *pool_base = actor_pool_state[0].allocation.reservation;
            XASSERT((pool_base && (slot < actor_pool_state[0].capacity)) && (slot < RIDER_ACTOR_LIMIT));

            rider_actors[slot].pose.ground_ref = (RIDER_SUPPORT){.kind = RIDER_SUPPORT_PIECE, .source.piece = selected_piece};
        }
    }
done:
    spatial->surface_contact.state.flags &= 0xFFFFFF7F;

    return selected_piece;
}

static uint32 road_junction_build_contact(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, const TRACK_MAP_JUNCTION *header, ROAD_SURFACE_CONTACT *output, ROAD_ROUTE *track_output, uint32 hint)
{
    XASSERT(spatial);

    FUNCTION_MARKER(0x8003E754, "SLUS_010.53");
    const ROAD_BLOCK *root = spatial->route.state.block_ref;
    uint32 connection_direction = 1;
    const TRACK_MAP_CONNECTION *connection = NULL;
    const TRACK_MAP_JUNCTION_LINK *sector_end = 0;
    const TRACK_MAP_JUNCTION_LINK *sector_begin = 0;
    ROAD_ROUTE junction_route;
    ROAD_POSITION road_position = {0};
    const ROAD_SUBRECORD *segment;
    const ROAD_PIECE *piece;
    uint32 blend_limit;
    uint32 lateral_offset;
    uint32 piece_progress;
    uint32 interval_idx;
    const ROAD_JUNCTION_SURFACE *pair;
    const ROAD_INTERVAL_DATA *interval;
    uint32 surface_idx0;
    uint32 surface_idx1;
    uint32 surface_direction;
    uint32 next_surface_direction;
    uint32 remaining_progress;
    uint32 blend_progress;
    uint32 blend_ratio;
    uint32 contact_status;
    uint32 contact_flags;
    uint32 component;
    uint32 lateral_sign;
    const ROAD_SURFACE_DATA *surface;
    const ROAD_SURFACE_DATA *next_surface;
    ACTOR_DIRECTION tangent;
    if (!header)
        goto missing;
    XASSERT(root && root->file);

    if (!root->ai)
        goto missing;
    if (((sint32)road_junction_select(spatial->position.values, header, &sector_begin, &sector_end, hint)) < 0)
        goto missing;
    XASSERT(sector_begin && sector_end);

    segment = find_connection_piece(&spatial->route, sector_begin->road_id, sector_end->road_id, &connection_direction, &connection);
    XASSERT(segment != NULL);
    XASSERT(segment);

    blend_limit = segment->first_progress;
    junction_route = spatial->route;
    junction_route.state.segment_ref = segment;
    junction_route.state.piece_ref = road_block_piece(root, segment->first_piece);
    piece = road_route_update_piece(spatial, descriptor, &junction_route, spatial->position.values);
    road_piece_coordinates(spatial->position.values, piece, &lateral_offset, &piece_progress);
    if (header->link_count == 2)
    {
        lateral_sign = ((sint32)lateral_offset) >> 31;
        lateral_offset = lateral_offset + lateral_sign ^ lateral_sign;
    }
    junction_route.state.lateral = lateral_offset;
    junction_route.state.progress = piece_progress;
    XASSERT(piece != NULL);
    XASSERT(piece);

    for (component = 0; component < 3; ++component)
    {
        tangent.values[component] = piece->tangent[component];
    }

    road_route_update_position(tangent.values, &junction_route, &road_position);
    interval_idx = segment->first_interval;
    if (((sint32)interval_idx) < 0)
        goto missing;
    interval = road_block_interval(root, interval_idx);
    XASSERT(interval_idx < root->section_bytes[ROAD_SECTION_AI] / sizeof(*pair));

    pair = root->ai + interval_idx;
    surface_idx0 = pair->surface_indices[0];
    if (surface_idx0 == 0xffffffff)
        goto missing;
    surface_idx1 = pair->surface_indices[1];
    if (surface_idx1 == 0xffffffff)
        goto missing;
    if (((uint32)sector_begin->road_id) == ((uint32)pair->road_ids[0]) && ((uint32)sector_end->road_id) == ((uint32)pair->road_ids[1]))
    {
        surface_direction = sector_begin->direction;
        next_surface_direction = sector_end->direction;
        surface = road_block_surface(root, surface_idx0);
        next_surface = road_block_surface(root, surface_idx1);
    }
    else
    {
        surface_idx0 = pair->surface_indices[0];
        surface = road_block_surface(root, pair->surface_indices[1]);
        next_surface = road_block_surface(root, surface_idx0);
        surface_direction = sector_end->direction;
        next_surface_direction = sector_begin->direction;
    }
    remaining_progress = blend_limit - road_position.progress;
    blend_progress = (~(((sint32)road_position.progress) >> 31) & road_position.progress) + (((sint32)remaining_progress) >> 31 & remaining_progress);
    blend_ratio = fixed_unsigned_ratio((((sint32)blend_progress) <= 0) ? (0 - blend_progress) : blend_progress, (((sint32)blend_limit) <= 0) ? (0 - blend_limit) : blend_limit);
    if (((sint32)blend_progress) > 0 != ((sint32)blend_limit) > 0)
        blend_ratio = 0 - blend_ratio;
    if (!surface)
        goto missing;
    contact_status = road_surface_blend_contact(surface, interval, surface_direction, next_surface_direction, next_surface, lateral_offset, blend_ratio, output, connection_direction);
    if (track_output)
    {
        XASSERT(junction_route.state.route_ref != NULL);
        XASSERT(junction_route.state.route_ref);

        if ((uint32)junction_route.state.route_ref->flags == 1)
        {
            track_output->state.block_ref = junction_route.state.block_ref;
            track_output->state.segment_ref = segment;
            track_output->state.piece_ref = piece;
            track_output->state.lateral = lateral_offset;
            track_output->state.progress = piece_progress;
            track_output->state.route_ref = junction_route.state.route_ref;
            track_output->state.connection_ref = connection;
            track_output->state.intersection_ref = junction_route.state.intersection_ref;
        }
        else
            track_output->state.piece_ref = 0;
    }
    return contact_status & 255;
missing:
    contact_flags = output->state.flags;

    output->state.first_surface_ref = NULL;
    output->state.flags = contact_flags & 0xfffffff0;
    if (track_output)
        track_output->state.piece_ref = 0;
    return 1;
}

static uint32 road_junction_update_contact(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, ROAD_SURFACE_CONTACT *output, ROAD_ROUTE *track_output, uint32 hint)
{
    XASSERT(spatial);

    FUNCTION_MARKER(0x8003EE68, "SLUS_010.53");
    const ROAD_GROUP *group = spatial->route.state.route_ref;
    XASSERT(group);

    const ROAD_BLOCK *block = spatial->route.state.block_ref;
    uint32 contact_reply = 0;
    uint32 contact_flags;
    const ROAD_SURFACE_DATA *selected = NULL;
    const TRACK_MAP_JUNCTION *header;
    if ((uint32)group->flags == 1)
    {
        XASSERT(block && block->file);

        header = track_map_find_bit(block->file->road_id);
        if (header)
        {
            contact_reply = road_junction_build_contact(spatial, descriptor, header, output, track_output, hint);
            selected = output->state.first_surface_ref;
        }
    }
    if (!selected)
    {
        contact_flags = output->state.flags;
        output->state.first_surface_ref = NULL;
        output->state.flags = contact_flags & 0xfffffff0;
        if (track_output)
            track_output->state.piece_ref = 0;
    }
    return contact_reply & 255;
}

uint32 road_refresh_contact(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, uint32 reset, ROAD_ROUTE *track_output, uint32 hint)
{
    XASSERT(spatial);

    FUNCTION_MARKER(0x8003DE28, "SLUS_010.53");
    uint32 previous = 0;
    uint32 contact_status;
    const ROAD_INTERVAL_DATA *interval;
    if (spatial->surface_contact.state.first_surface_ref)
        previous = spatial->surface_contact.state.flags & 1;
    if (reset == 1)
    {
        spatial->surface_contact.state.first_surface_ref = NULL;
        spatial->surface_contact.state.first_interval_ref = NULL;
        spatial->surface_contact.state.next_surface_ref = NULL;
        spatial->surface_contact.state.next_interval_ref = NULL;
    }
    if (((uint16)(spatial->road_position.route_key >> 16)) == 1)
    {
        interval = spatial->surface_contact.state.first_interval_ref;
        if (interval && ((sint32)((uint32)interval->surface_index)) >= 0)
            spatial->surface_contact.state.first_interval_ref = NULL;
        contact_status = road_junction_update_contact(spatial, descriptor, &spatial->surface_contact, track_output, hint);
    }
    else
    {
        interval = spatial->surface_contact.state.first_interval_ref;
        if (interval && ((sint32)((uint32)interval->surface_index)) < 0)
            spatial->surface_contact.state.first_interval_ref = NULL;
        contact_status = road_update_surface_contact(&spatial->route, &spatial->road_position, &spatial->surface_contact);
        if (track_output)
            track_output->state.piece_ref = 0;
    }
    if (spatial->surface_contact.state.first_surface_ref && (spatial->surface_contact.state.flags & 1 || previous))
        contact_status = 1;
    return contact_status & 255;
}

uint32 road_follow_position(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor)
{
    XASSERT(spatial);

    FUNCTION_MARKER(0x8003701C, "SLUS_010.53");
    const ROAD_SUBRECORD *sub = spatial->route.state.segment_ref;
    XASSERT(sub);

    const ROAD_PIECE *old_piece = spatial->route.state.piece_ref;
    uint32 old_id = ((sint16)(sub->parameters[1] >> 16));
    const ROAD_PIECE *piece = road_route_update_piece(spatial, descriptor, &spatial->route, (&spatial->position.values[0]));
    uint32 mask;
    uint32 flags;
    sub = spatial->route.state.segment_ref;
    XASSERT(sub);

    mask = (((uint32)(sint16)(sub->parameters[1] >> 16)) == old_id) ? 0xffffffff : 0;
    spatial->road_position.direction = ((((sint32)((uint32)spatial->road_position.direction)) > 0) ? (5 + (mask & (uint32)spatial->road_position.direction - 5)) : (0xfffffffb + (mask & (uint32)spatial->road_position.direction + 5)));
    road_piece_coordinates((&spatial->position.values[0]), piece, (uint32 *)(&spatial->route.state.lateral), (uint32 *)(&spatial->route.state.progress));
    {
        const sint16 route_direction[3] = {(uint16)spatial->direction.x, (uint16)spatial->direction.y, (uint16)spatial->direction.z};
        const ROAD_ROUTE route_record = spatial->route;
        ROAD_POSITION updated_position = spatial->road_position;
        road_route_update_position(route_direction, &route_record, &updated_position);
        spatial->road_position = updated_position;
    }
    flags = spatial->surface_contact.state.flags;
    flags = (piece == old_piece) ? (flags & 0xffffffbf) : (flags | 64);
    spatial->surface_contact.state.flags = flags;
    return flags;
}

uint32 road_find_junction_hint(const ACTOR_SPATIAL *spatial)
{
    FUNCTION_MARKER(0x8003DDB0, "SLUS_010.53");
    const TRACK_MAP_JUNCTION *header;
    if (!spatial || ((uint16)(spatial->road_position.route_key >> 16)) != 1)
        return 0xffffffff;
    const ROAD_BLOCK *block = spatial->route.state.block_ref;
    XASSERT(block && block->file);

    header = track_map_find_bit(block->file->road_id);
    if (!header)
        return 0xffffffff;
    return road_junction_select((&spatial->position.values[0]), header, NULL, NULL, 0xffffffff);
}

uint32 road_update_surface(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor)
{
    XASSERT(spatial);

    FUNCTION_MARKER(0x8003DFF4, "SLUS_010.53");
    uint32 hint = road_find_junction_hint(spatial);
    uint32 contact_status;
    uint32 contact_flag;
    ROAD_ROUTE record = {0};
    contact_status = road_refresh_contact(spatial, descriptor, 0, &record, hint) & 255;
    if (descriptor->state.tag >> 5 < 2)
    {
        if ((spatial->surface_contact.state.flags & 32 || spatial->surface_contact.state.first_surface_ref && spatial->surface_contact.state.flags & 1) && spatial->road_position.route_key >> 16 == 1)
        {
            const ROAD_GROUP *group = spatial->route.state.route_ref;
            XASSERT(group != NULL);
            XASSERT(group);

            if (group->flags == 1 && record.state.piece_ref && spatial->route.state.segment_ref != record.state.segment_ref && record.state.route_ref && record.state.route_ref->flags == 1)
            {
                spatial->route = record;
                {
                    const sint16 route_direction[3] = {(uint16)spatial->direction.x, (uint16)spatial->direction.y, (uint16)spatial->direction.z};
                    const ROAD_ROUTE route_record = spatial->route;
                    ROAD_POSITION updated_position = spatial->road_position;
                    road_route_update_position(route_direction, &route_record, &updated_position);
                    spatial->road_position = updated_position;
                }
            }
        }
    }
    if (spatial->surface_contact.state.flags & 65)
        contact_status = 1;
    road_refresh_selection(spatial, 0, hint);
    contact_flag = (0 - contact_status) & 64;
    spatial->surface_contact.state.flags |= contact_flag;
    return contact_flag;
}

uint32 road_compute_distance(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor)
{
    XASSERT(spatial && descriptor);

    FUNCTION_MARKER(0x8003B61C, "SLUS_010.53");
    uint32 intersection_count = ((sint16)race_layout.intersection_count);
    ROAD_INTERSECTION_REFERENCE current_intersection = spatial->intersection;
    ROAD_INTERSECTION_REFERENCE connected_intersection;
    uint32 route_key;
    const ROAD_SUBRECORD *junction_segment;
    uint32 distance;
    uint32 progress;
    uint32 direction = 0;
    uint32 id;
    uint32 finish_delta;
    uint32 sign;
    const ROAD_PIECE *piece;
    uint32 offset;
    ROAD_ROUTE projected_route = {0};
    if (intersection_count == 0xffffffff)
        return 0;
    if (!road_intersection_present(current_intersection))
        return spatial->road_position.progress;
    route_key = spatial->road_position.route_key;
    if (route_key >> 16 == 1)
    {
        connected_intersection = road_intersection_find_connected(current_intersection, route_key & 65535);
        if (!road_intersection_present(connected_intersection))
            goto fallback;
        sint32 road_count = road_intersection_road_count(connected_intersection);
        distance = road_intersection_base_distance(connected_intersection);
        if (road_count > 0)
        {
            const ROAD_ROUTE route_geometry = spatial->route;
            junction_segment = find_junction_segment(&route_geometry, road_intersection_junction_distance(connected_intersection), road_intersection_road(connected_intersection, 0), &direction);
            if (junction_segment)
            {
                if (junction_segment == spatial->route.state.segment_ref)
                    progress = spatial->road_position.progress;
                else
                {
                    projected_route.state.block_ref = spatial->route.state.block_ref;
                    projected_route.state.route_ref = spatial->route.state.route_ref;
                    projected_route.state.segment_ref = junction_segment;
                    projected_route.state.piece_ref = road_block_piece(spatial->route.state.block_ref, junction_segment->first_piece);
                    piece = road_route_update_piece(spatial, descriptor, &projected_route, (&spatial->position.values[0]));
                    offset = vector3_dot_offset((&spatial->position.values[0]), piece->tangent, piece->origin.values);
                    progress = piece->progress + offset;
                }
                if (((sint32)direction) > 0)
                    distance = distance - road_intersection_junction_distance(connected_intersection) + ((sint32)(junction_segment->first_progress - progress) >> 4);
                else
                    distance = distance - road_intersection_junction_distance(connected_intersection) + ((!4) ? progress : (progress >> ((uint32)4) | ((progress & 0x80000000) ? (0xFFFFFFFF << 28) : 0)));
            }
        }
    }
    else
    {
        const RACE_CHECKPOINT_POSITION *finish = &race_layout.finish;
        id = finish->link;
        if ((id == road_intersection_id(current_intersection) || id == 0xffffffff) && !(route_key >> 16) && (route_key & 65535) == finish->route)
        {
            direction = finish->direction;
            if (((sint32)direction) > 0 && ((sint32)spatial->road_position.progress) >= ((sint32)finish->progress) || ((sint32)direction) < 0 && ((sint32)finish->progress) >= ((sint32)spatial->road_position.progress))
                return 0;
            finish_delta = finish->progress - spatial->road_position.progress;
            sign = ((!31) ? finish_delta : (finish_delta >> ((uint32)31) | ((finish_delta & 0x80000000) ? (0xFFFFFFFF << 1) : 0)));
            distance = (sint32)(sign + finish_delta ^ sign) >> 4;
        }
        else
        {
            RACE_INTERSECTION_LINK road_link;
            if (!road_intersection_find_link(current_intersection, (uint16)spatial->road_position.route_key, &road_link))
                goto fallback;
            if (road_link.direction > 0)
            {
                progress = road_link.length - spatial->road_position.progress;
                id = road_link.next_junction;
            }
            else
            {
                progress = spatial->road_position.progress;
                id = road_link.previous_junction;
            }
            distance = ((!4) ? progress : (progress >> ((uint32)4) | ((progress & 0x80000000) ? (0xFFFFFFFF << 28) : 0)));
            if (id != 0xffffffff)
            {
                connected_intersection = road_intersection_find_connected(current_intersection, id);
                if (road_intersection_present(connected_intersection))
                    distance += road_intersection_base_distance(connected_intersection);
            }
        }
    }
    return (((sint32)distance) < 0) ? 0 : distance;
fallback:
    distance = (sint32)spatial->road_position.progress >> 4;

    return (((sint32)distance) < 0) ? 0 : distance;
}

static void road_select_junction_zones(ACTOR_SPATIAL *spatial, uint32 hint)
{
    FUNCTION_MARKER(0x8003F204, "SLUS_010.53");
    uint32 sector_idx;
    const ROAD_BLOCK *block;
    sint32 selection_count;
    const ROAD_JUNCTION_SELECTION *entry;
    uint32 selection_idx;
    uint32 selection_road;
    uint32 begin_road;
    uint32 found = 0;
    const TRACK_MAP_JUNCTION_LINK *sector_end = 0;
    const TRACK_MAP_JUNCTION_LINK *sector_begin = 0;
    const TRACK_MAP_JUNCTION *junction;
    if (!spatial)
        return;
    block = spatial->route.state.block_ref;
    XASSERT(block && block->file);

    junction = track_map_find_bit(block->file->road_id);
    if (!junction)
        return;
    sector_idx = road_junction_select(spatial->position.values, junction, &sector_begin, &sector_end, hint);
    if (((sint32)sector_idx) < 0)
        return;
    block = spatial->route.state.block_ref;
    XASSERT(block && block->file);

    selection_count = ((sint16)(block->file->metadata[0] >> 16));
    if (selection_count >= 4)
        selection_count = 3;
    entry = block->bgdt;
    if (entry && selection_count > 0)
    {
        for (selection_idx = 0; ((sint32)selection_idx) < selection_count; ++selection_idx)
        {
            XASSERT(selection_idx < block->section_bytes[ROAD_SECTION_BGDT] / sizeof(*entry));

            entry = block->bgdt + selection_idx;
            if (((uint32)entry->match_kind) != 1)
                continue;
            selection_road = entry->road_ids[0];
            if (selection_road == 255)
            {
                if (sector_idx == ((uint32)entry->junction_index))
                    found = 1;
            }
            else
            {
                XASSERT(sector_begin != NULL);
                XASSERT(sector_begin);

                begin_road = sector_begin->road_id;
                if (selection_road == begin_road)
                {
                    XASSERT(sector_end != NULL);
                    XASSERT(sector_end);

                    if ((uint32)entry->road_ids[1] == (uint32)sector_end->road_id)
                        found = 1;
                }
                if (!found && (uint32)entry->road_ids[1] == begin_road)
                {
                    XASSERT(sector_end != NULL);
                    XASSERT(sector_end);

                    if (selection_road == (uint32)sector_end->road_id)
                        found = 1;
                }
            }
            if (found)
                break;
        }
    }
    if (!found)
    {
        spatial->road_selection.state.record_ref = NULL;
        return;
    }
    spatial->road_selection.state.record_ref = &spatial->road_selection.state.record;
    spatial->road_selection.state.record.fields.source_kind = entry->source_kind;
    spatial->road_selection.state.record.fields.first_segment = entry->first_zone;
    spatial->road_selection.state.record.fields.segment_count = entry->zone_count;
}

static void road_select_piece_zones(ACTOR_SPATIAL *spatial)
{
    FUNCTION_MARKER(0x8003F1F0, "SLUS_010.53");
    const ROAD_PIECE *piece = spatial->route.state.piece_ref;
    XASSERT(piece != NULL);
    XASSERT(piece);

    spatial->road_selection.state.side_ref = piece->side_selection;
}

const ROAD_BLOCK *road_select_actor_block(const ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, const ROAD_POSITION *position)
{
    uint32 prior_road_id = 0xFFFFFFFF;
    const ROAD_BLOCK *prior_road_block = NULL;
    const TRACK_MAP_BLOCK *map_block;
    uint32 road_id;
    uint32 cache_idx;
    uint32 actor_tag;
    FUNCTION_MARKER(0x80039DFC, "SLUS_010.53");
    XASSERT((spatial == NULL) == (descriptor == NULL));

    if (spatial && ((sint16)spatial->participation_flags.parts.active_flags))
    {
        XASSERT(spatial->route.state.block_ref && spatial->route.state.block_ref->file);

        map_block = track_map_find_btt(spatial->route.state.block_ref->file->road_id);
        if (!map_block)
            return NULL;
        actor_tag = descriptor->state.tag;
        if (actor_tag >> 5 < 2 && ((sint32)(actor_tag & 31)) < ((sint32)cur_session->player_count) || track_map_block_contains_position(map_block, position))
            return (map_block->slot ? &map_block->slot->road : NULL);
        prior_road_block = (map_block->slot ? &map_block->slot->road : NULL);
        prior_road_id = spatial->route.state.block_ref->file->road_id;
    }
    for (cache_idx = 0; ((sint32)cache_idx) <= ((sint32)track_map.cache_last); ++cache_idx)
    {
        road_id = track_map.cache[cache_idx].id;
        if (road_id == 0xFFFFFFFF || road_id == prior_road_id)
            continue;
        map_block = track_map_find_btt(road_id);
        if (map_block && track_map_block_contains_position(map_block, position))
            return (prior_road_id == 0xFFFFFFFF) ? (map_block->slot ? &map_block->slot->road : NULL) : prior_road_block;
    }

    return NULL;
}

static void offset_piece(ROAD_ROUTE *route_state, uint32 delta)
{
    FUNCTION_MARKER(0x80037524, "SLUS_010.53");
    const ROAD_SUBRECORD *segment;
    const ROAD_BLOCK *block;
    const ROAD_GROUP *group;
    const ROAD_DISTANCE *distance_table;
    const ROAD_PIECE *candidate = NULL, *last;
    uint32 last_piece_idx, candidate_piece_idx, progress;
    sint32 distance_idx, search_limit, progress_high;
    if (!route_state)
        return;
    segment = route_state->state.segment_ref;
    block = route_state->state.block_ref;
    group = route_state->state.route_ref;
    XASSERT(segment && block && block->file && group && route_state->state.piece_ref);

    distance_table = block->distances;
    last_piece_idx = segment->first_piece + segment->piece_count - 1;
    progress = (sint32)delta > 0 ? route_state->state.piece_ref->progress + delta : route_state->state.piece_ref->progress - delta;
    if (group == block->groups)
        group = road_block_group(block, 0);
    if (group->flags || block->file->distance_count <= 0 || !distance_table)
        return;
    progress_high = (sint32)progress >> 16;
    if (progress_high >= (sint32)group->first_progress >> 16 && progress_high <= (sint16)(group->last_progress >> 16))
    {
        distance_idx = ((sint32)(progress - group->first_progress) >> 16) / 50 - 1;
        search_limit = segment->distance_count - 1;
        if (search_limit < distance_idx)
            distance_idx = search_limit;
        if (distance_idx < 0)
            candidate_piece_idx = segment->first_piece;
        else
            candidate_piece_idx = segment->first_piece + road_block_distance(block, segment->first_distance + (uint32)distance_idx)->piece_offset;
        search_limit = segment->piece_count;
        for (; (sint32)candidate_piece_idx <= (sint32)last_piece_idx; ++candidate_piece_idx)
        {
            candidate = road_block_piece(block, candidate_piece_idx);
            if (candidate->index >= search_limit)
                break;
            if ((sint32)candidate->length >= (sint32)(progress - candidate->progress))
                break;
        }
        /* Signed relative indices preserve the original canonical-cache address order */
        if ((sint32)candidate_piece_idx <= (sint32)last_piece_idx)
        {
            route_state->state.piece_ref = candidate;
            route_state->state.progress = progress - candidate->progress;
            return;
        }
    }
    else if (progress_high < (sint16)(group->last_progress >> 16))
    {
        route_state->state.progress = 0;
        route_state->state.piece_ref = road_block_piece(block, segment->first_piece);
        return;
    }
    last = road_block_piece(block, last_piece_idx);
    route_state->state.piece_ref = last;
    route_state->state.progress = last->length;
}

static const ROAD_SUBRECORD *find_junction_segment(const ROAD_ROUTE *record, uint32 position, uint32 selector, uint32 *output)
{
    FUNCTION_MARKER(0x8003BE1C, "SLUS_010.53");
    const ROAD_GROUP *route;
    const ROAD_BLOCK *segment;
    const ROAD_SUBRECORD *piece;
    const TRACK_MAP_PROJECTION *link;
    const TRACK_MAP_CONNECTION *connection;
    const TRACK_MAP_INTERSECTION *metadata;
    const TRACK_MAP_HEADER *manager;
    uint32 piece_index;
    sint32 i, j;
    if (!record || selector == 0xFFFFFFFF)
        return NULL;
    route = record->state.route_ref;
    segment = record->state.block_ref;
    XASSERT(route);

    if (segment && route == segment->groups)
        route = road_block_group(segment, 0);
    for (i = 0; i < route->subrecord_count; ++i)
    {
        piece_index = route->first_subrecord + (uint32)i;
        piece = road_block_subrecord(segment, piece_index);
        if ((sint32)(piece->first_progress + 0x8000) >> 16 != (sint32)position >> 12)
            continue;
        metadata = track_map_find_ipt(segment->file->road_id);
        if (!metadata)
            continue;
        for (j = 0; j < metadata->pdt_count; ++j)
        {
            manager = &track_map.header;
            connection = (const TRACK_MAP_CONNECTION *)track_map_record_bytes(manager->pdt, metadata->pdt_first + (uint32)j, 12, 12);
            if ((uint32)connection->road_ids[1] != selector)
                continue;
            link = (const TRACK_MAP_PROJECTION *)track_map_record_bytes(manager->gpdt, connection->projection_index, 12, 12);
            if (piece_index != route->first_subrecord + (uint32)link->segment_index)
                continue;
            *output = link->direction;
            if (connection->direction <= 0)
                *output = 0 - *output;
            return piece;
        }
    }
    return NULL;
}

uint32 road_route_from_block_position(const ROAD_BLOCK *segment, const ROAD_POSITION *position, ROAD_ROUTE *output)
{
    FUNCTION_MARKER(0x8003A700, "SLUS_010.53");
    uint32 route_word, high;
    const TRACK_MAP_CONNECTION *entry = NULL;
    const ROAD_GROUP *route;
    const ROAD_SUBRECORD *subrecord;
    ROAD_INTERSECTION_REFERENCE intersection;
    const TRACK_MAP_INTERSECTION *metadata;
    const TRACK_MAP_CONNECTION *connections;
    const TRACK_MAP_PROJECTION *projections;
    const ROAD_SUBRECORD *pieces;
    uint32 start, direction;
    const TRACK_MAP_PROJECTION *link;
    const TRACK_MAP_CONNECTION *connection;
    sint32 i, count;
    const TRACK_MAP_HEADER *header;
    if (!segment)
        return 0;
    route_word = position->route_key;
    high = route_word >> 16;
    XASSERT(segment->file);

    if (!high)
    {
        route = segment->file->kind ? road_block_find_group(segment, route_word & 0xFFFF) : segment->groups;
        if (!route)
            return 0;
        if (!segment->file->kind)
            route = road_block_group(segment, 0);
        subrecord = road_block_subrecord(segment, route->first_subrecord);
        output->state.block_ref = segment;
        output->state.route_ref = route;
        output->state.segment_ref = subrecord;
        output->state.lateral = 0;
        output->state.progress = 0;
        output->state.intersection_ref = 0;
        output->state.connection_ref = 0;
        output->state.piece_ref = road_block_piece(segment, subrecord->first_piece);
        offset_piece(output, position->progress - route->first_progress);
        return 1;
    }
    if ((uint32)segment->file->kind != high || segment->file->junction_id != (route_word & 0xFFFF) || segment->file->junction_flags)
        return 0;
    route = segment->groups;
    subrecord = segment->subrecords;
    intersection = road_intersection_find(segment->file->junction_id);
    if (!road_intersection_present(intersection))
        return 0;
    if ((sint32)road_intersection_road_count(intersection) > 0)
    {
        output->state.block_ref = segment;
        output->state.route_ref = route;
        subrecord = find_junction_segment(output, road_intersection_junction_distance(intersection), road_intersection_road(intersection, 0), &direction);
    }
    if (!subrecord)
        return 0;
    if (subrecord == segment->subrecords)
        subrecord = road_block_subrecord(segment, 0);
    output->state.block_ref = segment;
    output->state.route_ref = route;
    output->state.segment_ref = subrecord;
    output->state.piece_ref = road_block_piece(segment, subrecord->first_piece);
    metadata = track_map_find_ipt(segment->file->road_id);
    if (metadata)
    {
        count = metadata->pdt_count;
        if (count > 0)
        {
            start = metadata->pdt_first;
            header = &track_map.header;
            pieces = segment->subrecords;
            connections = header->pdt;
            projections = header->gpdt;
            for (i = 0; i < count; ++i)
            {
                connection = (const TRACK_MAP_CONNECTION *)track_map_record_bytes(connections, start + i, 12, 12);
                entry = connection;
                link = (const TRACK_MAP_PROJECTION *)track_map_record_bytes(projections, connection->projection_index, 12, 12);
                if (link->selection_flag && (uint32)((sint16)link->segment_index) == (uint32)(subrecord - pieces))
                    break;
            }
        }
        output->state.intersection_ref = metadata;
        output->state.connection_ref = entry;
    }
    else
    {
        output->state.intersection_ref = 0;
        output->state.connection_ref = 0;
    }
    output->state.progress = 0;
    output->state.lateral = 0;
    return 1;
}

uint32 actor_update_road_presence(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor)
{
    SESSION_STATE *session_addr;
    FUNCTION_MARKER(0x80039F68, "SLUS_010.53");
    XASSERT(spatial && descriptor);

    const ROAD_BLOCK *segment = road_select_actor_block(spatial, descriptor, &spatial->road_position);
    uint32 state;
    uint32 aggregate = 0;
    uint32 tag;
    RIDER_ACTOR *rider;
    const ROAD_PIECE *piece;
    uint32 i;
    uint32 count;
    sint32 minimum = 999;
    if (!segment)
        return 0;
    state = ((sint16)spatial->participation_flags.word);
    if ((uint32)descriptor->state.tag >> 5 < 2 && !state)
    {
        uint32 geometry_result;
        {
            const ROAD_POSITION route_position = spatial->road_position;
            geometry_result = road_route_from_block_position(segment, &route_position, &spatial->route);
        }
        if (!geometry_result)
            return 0;
        piece = spatial->route.state.piece_ref;
        XASSERT(piece != NULL);
        XASSERT(piece);

        vector3_add_scaled(piece->origin.values, piece->tangent, spatial->route.state.progress, spatial->position.values);
        vector3_add_scaled(spatial->position.values, piece->normal, spatial->route.state.lateral, spatial->position.values);
    }
    tag = descriptor->state.tag;
    if (tag >> 5 < 2 && ((sint32)(tag & 31)) < ((sint32)cur_session->player_count))
    {
        if (tag >> 5)
            state = 1;
        else
        {
            if (actor_pool_state[0].allocation.reservation || tag)
            {
                XASSERT(actor_pool_state[0].allocation.reservation && tag < actor_pool_state[0].capacity && tag < RIDER_ACTOR_LIMIT);

                rider = &rider_actors[tag];
                if (!rider->list_node.next)
                    rider = rider->motion.paired_rider;
                if (rider && rider_body_require(rider->motion.body)->mode < 3)
                    state = 1;
            }
        }
        if (state)
            return state;
    }
    i = 0;
    do
    {
        XASSERT(i < CAMERA_COUNT);

        const CAMERA *camera = &cameras[i];
        uint32 x = ((sint16)((uint32)camera->spatial.position.x >> 16)) - ((sint16)((uint32)spatial->position.x >> 16));
        uint32 y = ((sint16)((uint32)camera->spatial.position.z >> 16)) - ((sint16)((uint32)spatial->position.z >> 16));
        uint32 sign;
        uint32 t;
        sint32 d;
        sign = ((!31) ? x : (x >> ((uint32)31) | ((x & 0x80000000) ? (0xFFFFFFFF << 1) : 0)));
        x = x + sign ^ sign;
        sign = ((!31) ? y : (y >> ((uint32)31) | ((y & 0x80000000) ? (0xFFFFFFFF << 1) : 0)));
        y = y + sign ^ sign;
        if (((sint32)x) < ((sint32)y))
        {
            t = x;
            x = y;
            y = t;
        }
        t = y + ((!1) ? y : (y >> ((uint32)1) | ((y & 0x80000000) ? (0xFFFFFFFF << 31) : 0)));
        d = x - ((!5) ? x : (x >> ((uint32)5) | ((x & 0x80000000) ? (0xFFFFFFFF << 27) : 0))) - ((!7) ? x : (x >> ((uint32)7) | ((x & 0x80000000) ? (0xFFFFFFFF << 25) : 0))) + ((!2) ? t : (t >> ((uint32)2) | ((t & 0x80000000) ? (0xFFFFFFFF << 30) : 0))) + ((!6) ? t : (t >> ((uint32)6) | ((t & 0x80000000) ? (0xFFFFFFFF << 26) : 0)));
        if (d < minimum)
            minimum = d;
        count = cur_session->player_count;
        ++i;
    } while (i < count);
    if (state)
    {
        for (i = 0; ((sint32)i) < ((sint32)cur_session->player_count); ++i)
        {
            aggregate |= point_is_near_player(descriptor->state.tag >> 5, spatial->position.values, i, 0x140000, 1);
        }

        state = aggregate;
    }
    if (!(sint16)spatial->participation_flags.word)
    {
        for (i = 0; ((sint32)i) < ((sint32)cur_session->player_count); ++i)
        {
            aggregate |= point_is_near_player(descriptor->state.tag >> 5, spatial->position.values, i, 0, 0);
        }

        state = aggregate;
    }
    if (!state)
        return 0;
    tag = descriptor->state.tag;
    if (tag >> 5)
        return state;
    session_addr = cur_session;
    count = session_addr->player_count;
    XASSERT(actor_pool_state[0].allocation.reservation && tag < actor_pool_state[0].capacity && tag < RIDER_ACTOR_LIMIT);

    rider = &rider_actors[tag];
    if (rider->motion.descriptor.state.tag < count)
        return state;
    XASSERT(rider->descriptor);

    if ((rider->descriptor->kind_flags & 15) != 2)
    {
        return state;
    }

    {
        uint32 distances[2] = {0, 0};
        for (i = 0; ((sint32)i) < ((sint32)session_addr->player_count); ++i)
        {
            RIDER_ACTOR *peer;
            uint32 d;
            XASSERT(i < 2u);

            peer = rider_actor_roots.players[i];
            XASSERT(peer);

            d = (sint32)(rider->motion.spatial.race_progress - (uint32)peer->motion.spatial.race_progress) >> 12;
            if (((sint32)d) < 0)
                d = 0 - d;
            distances[i] = d;
        }

        if (cur_session->player_count == 2 && ((sint32)distances[0]) < 201)
            return state;
        if (((sint32)distances[((cur_session->player_count == 2) ? 1 : 0)]) >= 201)
            rider->speed.flags = (uint8)(rider->speed.flags | 32);
    }
    return state;
}

uint32 road_route_update_position(const sint16 direction[3], const ROAD_ROUTE *track, ROAD_POSITION *output)
{
    const ROAD_GROUP *record;
    const ROAD_BLOCK *block;
    sint32 dot;
    uint32 sign;
    uint32 magnitude;
    sint32 next_direction;
    uint32 progress;
    uint32 segment;
    uint32 last;
    sint16 tangent[3];
    uint32 i;
    FUNCTION_MARKER(0x8003662C, "SLUS_010.53");
    XASSERT(track && track->state.route_ref);

    record = track->state.route_ref;
    output->route_key = (uint32)(uint16)record->flags << 16 | (uint16)record->road_id;
    XASSERT(track->state.piece_ref);

    for (i = 0; i < 3; ++i)
    {
        tangent[i] = track->state.piece_ref->tangent[i];
    }
    dot = vector3_dot(direction, tangent);
    sign = output->direction >> 31;
    magnitude = output->direction + sign ^ sign;
    if (dot >= 0)
        next_direction = (magnitude == 5 ? 3 : 1) + (output->direction < 1);
    else
        next_direction = (magnitude == 5 ? -3 : -1) - (output->direction >= 0);
    output->direction = next_direction;
    progress = track->state.piece_ref->progress + track->state.progress;
    output->progress = progress;
    if (track->state.route_ref->flags)
        return 1;
    block = track->state.block_ref;
    XASSERT(block && block->file);

    if (block->file->kind == 1 && !block->file->junction_flags)
    {
        uint32 initial_progress = (sint32)progress < 0 ? 0 : progress;
        output->progress = initial_progress;
        XASSERT(track && track->state.route_ref);

        record = track->state.route_ref;
        if (record->first_progress)
        {
            if ((sint32)record->last_progress < (sint32)initial_progress)
                output->progress = record->last_progress;
        }
    }
    segment = track->state.piece_ref->index;
    if (segment)
    {
        XASSERT(track->state.segment_ref);

        last = track->state.segment_ref->piece_count - 1;
        if (segment != last)
            return last;
    }
    if (!road_route_exit_unavailable(track, output->direction))
        return 0;
    XASSERT(track && track->state.route_ref);

    record = track->state.route_ref;
    uint32 bounded_progress = output->progress;
    if ((sint32)record->last_progress < (sint32)bounded_progress)
        bounded_progress = record->last_progress;
    output->progress = bounded_progress;
    if ((sint32)bounded_progress < 0)
        bounded_progress = 0;
    output->progress = bounded_progress;
    return bounded_progress;
}

uint32 road_route_from_position(const ROAD_POSITION *position, ROAD_ROUTE *output)
{
    FUNCTION_MARKER(0x8003A468, "SLUS_010.53");
    const ROAD_BLOCK *segment = road_select_actor_block(NULL, NULL, position);
    const ROAD_GROUP *route = NULL;
    const ROAD_SUBRECORD *subrecord;
    const ROAD_PIECE *piece;
    sint32 count;
    uint32 i;
    uint32 route_key;
    uint32 delta;
    if (!segment)
        return 0;
    XASSERT(segment->file);

    if (!(uint32)segment->file->kind)
        route = road_block_group(segment, 0);
    else
    {
        count = segment->file->group_count;
        if (count > 0)
        {
            route_key = position->route_key;
            for (i = 0; ((sint32)i) < count; ++i)
            {
                route = road_block_group(segment, i);
                if ((uint32)route->flags == route_key >> 16 && route->road_id == (route_key & 65535))
                    break;
            }
        }
        XASSERT(route);

        if (route->flags)
            return 0;
    }
    subrecord = road_block_subrecord(segment, route->first_subrecord);
    piece = road_block_piece(segment, subrecord->first_piece);
    output->state.block_ref = segment;
    output->state.route_ref = route;
    output->state.segment_ref = subrecord;
    output->state.piece_ref = piece;
    output->state.progress = 0;
    output->state.lateral = 0;
    output->state.intersection_ref = 0;
    output->state.connection_ref = 0;
    delta = position->progress - route->first_progress;
    if (((sint32)delta) < 0)
        delta = 0;
    if (((sint32)route->last_progress) < ((sint32)delta))
        delta = route->last_progress;
    {
        ROAD_ROUTE route_geometry = *output;
        offset_piece(&route_geometry, delta);
        output->state.piece_ref = route_geometry.state.piece_ref;
        output->state.progress = route_geometry.state.progress;
    }
    return 1;
}

static uint32 road_junction_select(const sint32 point[3], const TRACK_MAP_JUNCTION *header, const TRACK_MAP_JUNCTION_LINK **sector_begin, const TRACK_MAP_JUNCTION_LINK **sector_end, uint32 hint)
{
    uint32 sector_idx = 0xFFFFFFFF, plane_idx = 0, next_plane_idx = 0, plane_distances[4];
    const TRACK_MAP_JUNCTION_LINK *entry;
    sint32 link_count;
    ACTOR_DIRECTION plane_normal;
    FUNCTION_MARKER(0x8003EB58, "SLUS_010.53");
    if ((sint32)hint >= 0)
    {
        link_count = header->link_count;
        if ((sint32)hint < link_count)
        {
            sector_idx = hint;
            plane_idx = hint;
            if ((sint32)hint < link_count - 1)
                next_plane_idx = hint + 1;
            goto outputs;
        }
    }
    link_count = header->link_count;
    if (link_count > 0)
    {
        do
        {
            /* Reject input exceeding the original four-plane local buffer */
            XASSERT(!(plane_idx >= 4));

            entry = &header->links[plane_idx];
            plane_normal.x = (uint16)-entry->plane[2];
            plane_normal.y = entry->plane[1];
            plane_normal.z = entry->plane[0];
            plane_distances[plane_idx++] = vector3_dot_offset(point, plane_normal.values, entry->position.values);
            link_count = header->link_count;
        } while ((sint32)plane_idx < link_count);
        link_count = header->link_count;
    }
    plane_idx = 0;
    if (link_count > 0)
    {
        do
        {
            next_plane_idx = (sint32)plane_idx < link_count - 1 ? plane_idx + 1 : 0;
            ++sector_idx;
            if ((sint32)plane_distances[plane_idx] <= 0 && (sint32)plane_distances[next_plane_idx] > 0)
                break;
            ++plane_idx;
        } while ((sint32)plane_idx < link_count);
    }
outputs:
    if ((sint32)sector_idx >= 0)
    {
        if (sector_begin)
            *sector_begin = &header->links[plane_idx];
        if (sector_end)
            *sector_end = &header->links[next_plane_idx];
    }
    return sector_idx;
}

static const ROAD_SUBRECORD *find_connection_piece(const ROAD_ROUTE *record, uint32 begin_road, uint32 end_road, uint32 *connection_direction_out, const TRACK_MAP_CONNECTION **connection_out)
{
    const TRACK_MAP_INTERSECTION *metadata;
    uint32 connection_idx = 0, segment_idx, connection_direction;
    const ROAD_GROUP *route;
    const ROAD_BLOCK *block;
    const TRACK_MAP_PROJECTION *projection;
    const TRACK_MAP_CONNECTION *connection;
    const TRACK_MAP_HEADER *map_header;
    FUNCTION_MARKER(0x8003BD2C, "SLUS_010.53");
    if (!record)
        return 0;
    metadata = record->state.intersection_ref;
    if (!metadata || metadata->pdt_count <= 0)
        return 0;
    do
    {
        map_header = &track_map.header;
        connection = (const TRACK_MAP_CONNECTION *)track_map_record_bytes(map_header->pdt, metadata->pdt_first + connection_idx, 12, 12);
        if ((uint32)connection->road_ids[0] == begin_road && (uint32)connection->road_ids[1] == end_road)
        {
            projection = (const TRACK_MAP_PROJECTION *)track_map_record_bytes(map_header->gpdt, connection->projection_index, 12, 12);
            route = record->state.route_ref;
            XASSERT(route != NULL);
            XASSERT(route);

            segment_idx = projection->segment_index + route->first_subrecord;
            block = record->state.block_ref;
            connection_direction = projection->direction;
            *connection_direction_out = connection_direction;
            *connection_out = connection;
            return road_block_subrecord(block, segment_idx);
        }
        metadata = record->state.intersection_ref;
        ++connection_idx;
    } while ((sint32)connection_idx < metadata->pdt_count);
    return 0;
}

void road_piece_coordinates(const sint32 point[3], const ROAD_PIECE *piece, uint32 *lateral, uint32 *longitudinal)
{
    uint32 sum, axis;
    FUNCTION_MARKER(0x80036800, "SLUS_010.53");
    XASSERT(!(lateral || longitudinal) || piece);

    if (lateral)
    {
        sum = 0;
        for (axis = 0; axis < 3; ++axis)
        {
            sum += (uint32)((uint64)((sint64)(piece->normal[axis] * 16) * (point[axis] - piece->origin.values[axis])) >> 16);
        }
        *lateral = sum;
    }
    if (longitudinal)
    {
        sum = 0;
        for (axis = 0; axis < 3; ++axis)
        {
            sum += (uint32)((uint64)((sint64)(piece->tangent[axis] * 16) * (point[axis] - piece->origin.values[axis])) >> 16);
        }
        *longitudinal = sum;
    }
}

static uint32 road_piece_distance(uint32 previous, uint32 direction, const ROAD_PIECE *piece, const sint32 point[3])
{
    FUNCTION_MARKER(0x8003697C, "SLUS_010.53");
    uint32 origin[3], axis[3], i, length, projected_distance = 0;
    XASSERT(piece);

    for (i = 0; i < 3; ++i)
    {
        origin[i] = piece->origin.values[i];
        axis[i] = (uint32)piece->tangent[i] << 4;
    }
    if (((sint32)direction) <= 0 && previous != direction)
    {
        length = piece->length;
        for (i = 0; i < 3; ++i)
        {
            sint64 product = ((sint32)axis[i]) * (sint64)((sint32)length);
            origin[i] += (uint32)((uint64)product >> 16);
        }
    }
    for (i = 0; i < 3; ++i)
    {
        projected_distance += (uint32)((uint64)(((sint32)axis[i]) * (sint64)((sint32)(point[i] - origin[i]))) >> 16);
    }
    return projected_distance;
}

uint32 road_distance_to_junction(const ROAD_POSITION *position, uint32 *junction_out, uint32 mode)
{
    uint32 route_key, id = 0xFFFFFFFF, distance = 0;
    const RESOURCE_GRAPH_ROAD *road;
    const RESOURCE_GRAPH_JUNCTION *junction;
    FUNCTION_MARKER(0x8003A5F4, "SLUS_010.53");
    route_key = position->route_key;
    if (route_key >> 16 == 1)
        id = route_key & 65535;
    else
    {
        road = resource_graph_find_road(route_key & 65535);
        if (road)
        {
            id = road->junctions[1];
            distance = ((road->length >> 6) << 16) - position->progress;
            if (!mode && (sint32)position->progress < (sint32)distance || position->direction < 0 && mode == 1)
            {
                distance = position->progress;
                id = road->junctions[0];
            }
        }
    }
    if (id != 0xFFFFFFFF)
    {
        junction = resource_graph_find_junction(id);
        if (junction)
        {
            id = 0xFFFFFFFF;
            if (junction->link_count >= 3)
                id = junction->id;
        }
    }
    *junction_out = id;
    return distance;
}

static uint32 road_zone_contains_position(const ACTOR_SPATIAL *spatial, const ROAD_ZONE *zone)
{
    XASSERT(spatial && zone && spatial->route.state.piece_ref);

    FUNCTION_MARKER(0x8003DCB8, "SLUS_010.53");
    sint32 nx = ((uint32)spatial->route.state.piece_ref->tangent[0]) << 4;
    sint32 nz = ((uint32)spatial->route.state.piece_ref->tangent[2]) << 4;
    return (((uint32)(((uint64)(((sint64)nx) * (spatial->position.x - zone->endpoints[1].x))) >> 16)) + ((uint32)(((uint64)(((sint64)nz) * (spatial->position.z - zone->endpoints[1].z))) >> 16)) ^ ((uint32)(((uint64)(((sint64)nx) * (spatial->position.x - zone->endpoints[0].x))) >> 16)) + ((uint32)(((uint64)(((sint64)nz) * (spatial->position.z - zone->endpoints[0].z))) >> 16))) >> 31;
}

uint32 road_update_environment_flags(uint32 *actor_flags, const ACTOR_DESCRIPTOR *actor_desc, ACTOR_SPATIAL *spatial, MODEL_BINDING *root)
{
    FUNCTION_MARKER(0x8003A9D8, "SLUS_010.53");
    static const uint32 speed_flag_limits[6] = {15, 15, 15, 7, 1, 1};
    uint32 i;
    uint32 j;
    uint32 flags;
    uint32 previous;
    uint32 count;
    ROAD_ZONE *zone;
    uint32 first_zone;
    uint32 first_selection = 0;
    uint32 kind;
    uint32 index;
    uint32 limit;
    MODEL_BINDING *node;
    const ROAD_SELECTION_RECORD *descriptor;
    const ROAD_SIDE_SELECTION *side = NULL;
    XASSERT(spatial);

    XASSERT(actor_flags);

    flags = *actor_flags;
    descriptor = spatial->road_selection.state.record_ref;
    previous = flags >> 5 & 3;
    flags &= 0xfffffc9f;
    *actor_flags = flags;
    if (descriptor)
        count = 1;
    else
    {
        side = spatial->road_selection.state.side_ref;
        if (!side)
            return flags;
        if (((sint32)((uint32)spatial->route.state.lateral)) >= 0)
            side += 1;
        count = side->selection_count;
    }
    if (count)
    {
        if (!descriptor && side)
            first_selection = side->first_selection;
        for (i = 0; i < count; ++i)
        {
            if (side)
                descriptor = road_block_selection(spatial->route.state.block_ref, first_selection + i);
            first_zone = descriptor->fields.first_segment;
            for (j = 0; j < ((uint32)descriptor->fields.segment_count); ++j)
            {
                zone = road_block_zone(spatial->route.state.block_ref, first_zone + j);
                if (road_zone_contains_position(spatial, zone))
                {
                    kind = zone->flags & 15;
                    switch (kind)
                    {
                        case 1:

                        case 2:
                            flags = *actor_flags;
                            flags = flags & 0xfffffdff | zone->flags & 512;
                            *actor_flags = flags;
                            break;

                        case 3:
                            *actor_flags |= 768;
                            break;

                        case 5:
                            *actor_flags = (*actor_flags) & 0xffffff9f | 800u;
                            break;

                        case 4:

                        case 6:

                        case 7:

                        case 8:
                        {
                            XASSERT(actor_desc);
                        }
                            if ((uint32)actor_desc->state.tag >> 5 != 4 || ((uint32)actor_desc->state.tag & 31) < 30)
                            {
                                if (((!16) ? ((uint32)spatial->speed) : (((uint32)spatial->speed) >> ((uint32)16) | ((spatial->speed & 0x80000000) ? (0xFFFFFFFF << 16) : 0))))
                                {
                                    index = ((!20) ? ((uint32)spatial->speed) : (((uint32)spatial->speed) >> ((uint32)20) | ((spatial->speed & 0x80000000) ? (0xFFFFFFFF << 12) : 0)));
                                    index = (((sint32)index) < 0) ? 0 : ((index > 5) ? 5 : index);
                                    limit = speed_flag_limits[index];
                                    flags = *actor_flags;
                                    if ((flags >> 1 & 15) < limit)
                                        *actor_flags = flags & 0xffffff9f | (previous ? 64 : 0);
                                    else if (previous)
                                    {
                                        *actor_flags = flags & 0xffffffe1;
                                        if (random_next() & limit)
                                        {
                                            *actor_flags &= 0xffffff9f;
                                            index = random_next() % limit;
                                            *actor_flags = (*actor_flags) & 0xffffffe1 | (index & 15) << 1;
                                        }
                                    }
                                    else
                                        *actor_flags = flags & 0xffffffe1 & 0xffffff9f | 64;
                                    flags = *actor_flags;
                                    *actor_flags = flags & 0xffffffe1 | ((flags >> 1 & 15) + 1 & 15) << 1;
                                }
                            }
                            flags = (*actor_flags) | 512;
                            *actor_flags = flags;
                            kind = zone->flags & 15;
                            *actor_flags = flags & 0xfffffeff | ((kind != 6 && kind != 8) ? 256 : 0);
                            break;

                        default:
                            break;
                    }
                }
                if ((*actor_flags) & 96)
                    break;
            }

            if ((*actor_flags) & 96)
                break;
        }
    }
    for (i = 0; root && i < 2; ++i)
    {
        node = root->children[i].model;
        while (node)
        {
            flags = node->flags;
            flags = flags & 0xffffff9f | (*actor_flags) & 96;
            node->flags = flags;
            node = node->children[i].model;
        }
    }

    return 0;
}

uint32 road_correct_route(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor)
{
    uint16 old_id;
    const ROAD_GROUP *route;
    const ROAD_BLOCK *block;
    const ROAD_SUBRECORD *segment;
    const ROAD_PIECE *piece;
    uint32 index, point;
    const TRACK_MAP_JUNCTION_LINK *selected = 0;
    const TRACK_MAP_JUNCTION_LINK *entry;
    const TRACK_MAP_JUNCTION *header;
    uint32 best = 0xFFFF0000, delta[3], saved[3], x, z, sign, minimum, score;
    uint32 dot, mask;
    FUNCTION_MARKER(0x800396A8, "SLUS_010.53");
    XASSERT(spatial && spatial->route.state.segment_ref);

    old_id = (uint16)(spatial->route.state.segment_ref->parameters[1] >> 16);
    if (!(spatial->road_position.route_key >> 16))
    {
        try_adjacent(spatial, descriptor);
        goto update_direction;
    }
    route = spatial->route.state.route_ref;
    block = spatial->route.state.block_ref;
    XASSERT(route);

    if (route->flags != 1 || (sint16)route->parameter)
        goto update_direction;
    XASSERT(block && block->file);

    header = track_map_find_bit(block->file->road_id);
    if (!header)
        return 0;
    uint32 link_count = header->link_count;
    uint32 scanned_link = 0;
    uint32 last_link_test;
    for (index = 0; (sint32)index < header->link_count; ++index)
    {
        entry = &header->links[index];
        delta[0] = spatial->position.x - entry->position.x;
        delta[1] = spatial->position.y - entry->position.y;
        delta[2] = spatial->position.z - entry->position.z;
        sign = (sint32)delta[0] >> 31;
        x = delta[0] + sign ^ sign;
        sign = (sint32)delta[2] >> 31;
        z = delta[2] + sign ^ sign;
        if ((sint32)x > 0x5A8000 || (sint32)z > 0x5A8000)
            score = 0x7FFF0000;
        else
        {
            x = spatial->position.x - entry->position.x;
            z = spatial->position.z - entry->position.z;
            sign = (sint32)x >> 31;
            x = x + sign ^ sign;
            sign = (sint32)z >> 31;
            z = z + sign ^ sign;
            minimum = (sint32)x < (sint32)z ? x : z;
            score = x + z - ((sint32)(minimum + (minimum >> 31)) >> 1);
        }
        if (best == 0xFFFF0000 || (sint32)score < (sint32)best)
        {
            selected = entry;
            best = score;
            saved[0] = delta[0];
            saved[1] = delta[1];
            saved[2] = delta[2];
        }
        last_link_test = (sint32)(index + 1) < header->link_count;
        scanned_link = 1;
    }
    if (!selected)
        return scanned_link ? last_link_test : link_count;
    dot = 0;
    for (point = 0; point < 3; ++point)
    {
        dot += (uint32)((uint64)((sint64)(sint32)saved[point] * (selected->plane[point] * 16)) >> 16);
    }
    if ((sint32)dot < -131)
    {
        route = road_block_find_group(block, selected->road_id);
        if (!route)
            return 0;
        segment = road_block_subrecord(block, route->first_subrecord);
        index = segment->first_piece;
        if (selected->direction <= 0)
            index += segment->piece_count - 1;
        piece = road_block_piece(block, index);
        road_piece_coordinates(spatial->position.values, piece, (uint32 *)&spatial->route.state.lateral, (uint32 *)&spatial->route.state.progress);
        spatial->route.state.route_ref = route;
        spatial->route.state.segment_ref = segment;
        spatial->route.state.piece_ref = piece;
        spatial->route.state.intersection_ref = 0;
        spatial->route.state.connection_ref = 0;
    }
update_direction:
    mask = (sint16)(spatial->route.state.segment_ref->parameters[1] >> 16) == (sint16)old_id ? UINT32_MAX : 0;
    uint32 next_direction = (sint32)(uint32)spatial->road_position.direction > 0 ? 5 + (mask & (uint32)spatial->road_position.direction - 5) : 0xFFFFFFFB + (mask & (uint32)spatial->road_position.direction + 5);
    spatial->road_position.direction = next_direction;
    return next_direction;
}

uint32 road_refresh_actor(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, uint32 *actor_flags, MODEL_BINDING *model)
{
    XASSERT(spatial);

    FUNCTION_MARKER(0x80037450, "SLUS_010.53");
    road_follow_position(spatial, descriptor);
    if (!(descriptor->state.tag >> 5))
    {
        XASSERT(model && model->owner.kind == MODEL_OWNER_RIDER && model->owner.actor.rider);

        rider_update_pair_route(model->owner.actor.rider);
    }
    road_update_surface(spatial, descriptor);
    road_sync_intersection(spatial, descriptor, 1, NULL);
    spatial->race_progress = road_compute_distance(spatial, descriptor);
    road_update_environment_flags(actor_flags, descriptor, spatial, model);
    return spatial->surface_contact.state.flags >> 6 & 1;
}

uint32 road_update_actor(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, uint32 *actor_flags, MODEL_BINDING *model, uint32 correct)
{
    XASSERT(spatial);

    FUNCTION_MARKER(0x800374D4, "SLUS_010.53");
    uint32 flags;
    if (correct)
    {
        road_correct_route(spatial, descriptor);
        flags = spatial->surface_contact.state.flags | 32;
    }
    else
        flags = spatial->surface_contact.state.flags & ~32;
    spatial->surface_contact.state.flags = flags;
    return road_refresh_actor(spatial, descriptor, actor_flags, model);
}

static uint32 try_adjacent(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor)
{
    uint32 nearest;
    sint32 distance;
    sint32 best;
    uint32 index;
    const ROAD_BLOCK *block;
    const TRACK_MAP_JUNCTION_LINK *entry;
    const TRACK_MAP_JUNCTION *header;
    const ROAD_GROUP *route;
    const ROAD_SUBRECORD *segment;
    const ROAD_PIECE *piece;
    uint32 progress, bit, threshold, mask;
    ROAD_INTERSECTION_REFERENCE found, table;
    ROAD_ROUTE record = {0};
    ROAD_POSITION candidate_position = {0};
    VEC3 projected;
    sint16 direction[3];
    FUNCTION_MARKER(0x8003BFE8, "SLUS_010.53");
    uint32 route_kind = spatial->road_position.route_key >> 16;
    if (route_kind)
        return route_kind;
    if (!spatial->surface_contact.state.first_surface_ref)
        return 0;
    uint32 contact_active = spatial->surface_contact.state.flags & 1;
    if (!contact_active)
        return contact_active;
    block = spatial->route.state.block_ref;
    record.state.block_ref = block;
    distance = road_distance_to_junction(&spatial->road_position, &nearest, 0);
    if (nearest == UINT32_MAX)
        return 0x310000;
    if (distance > 0x31FFFF)
        return 1;
    piece = spatial->route.state.piece_ref;
    XASSERT(piece);

    vector3_add_scaled(piece->origin.values, piece->tangent, spatial->route.state.progress, projected.values);
    best = vector3_distance_estimate((spatial->position.x - projected.x) >> 16, (spatial->position.y - projected.y) >> 16, (spatial->position.z - projected.z) >> 16);
    XASSERT(block && block->file);

    if (block->file->kind != 1)
        return 1;
    uint32 junction_flags = block->file->junction_flags;
    if (junction_flags)
        return junction_flags;
    header = track_map_find_bit(block->file->road_id);
    if (!header)
        return 0;
    uint32 link_count = header->link_count;
    if ((sint32)link_count <= 0)
        return link_count;
    /* Repair the original uninitialized direction with the actor's current direction */
    candidate_position.direction = spatial->road_position.direction;
    index = 0;
    do
    {
        entry = &header->links[index];
        if (!(spatial->road_position.route_key >> 16) && (spatial->road_position.route_key & 0xFFFF) == (uint32)entry->road_id)
            goto next_road;
        route = road_block_find_group(block, entry->road_id);
        if (!route)
            return 0;
        segment = road_block_subrecord(block, route->first_subrecord);
        if (entry->direction > 0)
        {
            piece = road_block_piece(block, segment->first_piece);
            progress = 0;
        }
        else
        {
            piece = road_block_piece(block, segment->first_piece + segment->piece_count - 1);
            progress = piece->length;
        }
        record.state.route_ref = route;
        record.state.segment_ref = segment;
        record.state.piece_ref = piece;
        record.state.progress = progress;
        piece = road_route_update_piece(spatial, descriptor, &record, spatial->position.values);
        record.state.lateral = vector3_dot_offset(spatial->position.values, piece->normal, piece->origin.values);
        record.state.progress = vector3_dot_offset(spatial->position.values, piece->tangent, piece->origin.values);
        direction[0] = spatial->direction.x;
        direction[1] = spatial->direction.y;
        direction[2] = spatial->direction.z;
        road_route_update_position(direction, &record, &candidate_position);
        vector3_add_scaled(piece->origin.values, piece->tangent, record.state.progress, projected.values);
        if ((sint32)vector3_distance_estimate((spatial->position.x - projected.x) >> 16, (spatial->position.y - projected.y) >> 16, (spatial->position.z - projected.z) >> 16) >= best)
            goto next_road;
        if (spatial->road_position.route_key >> 16 || candidate_position.route_key >> 16 || spatial->road_position.route_key == candidate_position.route_key)
            goto next_road;
        spatial->route = record;
        spatial->road_position = candidate_position;
        road_refresh_contact(spatial, descriptor, 1, 0, UINT32_MAX);
        road_refresh_selection(spatial, 1, UINT32_MAX);
        found = road_intersection_find(nearest);
        if (road_intersection_present(found))
            spatial->intersection = found;
        table = spatial->intersection;
        if (road_intersection_present(table))
        {
            if ((uint32)descriptor->state.tag >> 5 < 2)
            {
                bit = descriptor->state.tag & 31;
                threshold = actor_pool_state[0].active_count;
                if ((sint32)bit >= (sint32)threshold)
                    bit -= threshold;
                mask = 1u << (bit & 31);
                uint32 members = road_intersection_members(table);
                road_intersection_set_members(table, road_intersection_present(found) ? members | mask : members & ~mask);
            }
        }
        road_sync_intersection(spatial, descriptor, 1, NULL);
        uint32 race_distance = road_compute_distance(spatial, descriptor);
        spatial->race_progress = race_distance;
        return race_distance;
    next_road:
        ++index;
    } while ((sint32)index < header->link_count);
    return index << 1;
}

uint32 road_route_length(const ROAD_ROUTE *object)
{
    XASSERT(object);

    const ROAD_GROUP *entry = object->state.route_ref;
    XASSERT(entry);

    const RESOURCE_GRAPH_ROAD *route;

    FUNCTION_MARKER(0x8003C520, "SLUS_010.53");
    if (entry->flags == 1)
    {
        const ROAD_SUBRECORD *segment = object->state.segment_ref;
        XASSERT(segment);

        return segment->first_progress;
    }
    route = resource_graph_find_road(entry->road_id);
    if (route)
        return (route->length >> 6) << 16;
    return 0;
}

uint32 road_position_offset(const ROAD_POSITION *source, ROAD_POSITION *destination, sint32 offset)
{
    uint32 sign = offset >> 31;
    uint32 distance = offset + sign ^ sign;
    uint32 route_id;

    FUNCTION_MARKER(0x80012C1C, "SLUS_010.53");
    *destination = *source;
    if (offset < 0)
        destination->direction = 0 - (uint32)destination->direction;
    route_id = destination->route_key & 0xFFFF;

    while (((sint32)distance) > 0)
    {
        uint32 route_word = destination->route_key;

        if (!(route_word >> 16))
        {
            const RESOURCE_GRAPH_ROAD *route = resource_graph_find_road(route_word & 0xFFFF);
            uint32 length = (route->length >> 6) << 16;
            sint32 position = destination->progress;

            if (destination->direction <= 0)
                position -= distance;
            else
                position += distance;
            destination->progress = position;
            if (position < 0)
            {
                route_id = route->junctions[0];
                distance = 0 - (uint32)position;
            }
            else if (position > (sint32)length)
            {
                route_id = route->junctions[1];
                distance = position - length;
            }
            else
            {
                distance = 0;
                continue;
            }
            destination->route_key = route_id & 0xFFFF | 0x10000;
            destination->progress = 0;
        }
        else
        {
            const RESOURCE_GRAPH_JUNCTION *junction = resource_graph_find_junction(route_id);
            uint32 count;
            const RESOURCE_GRAPH_LINK *selected = NULL;
            uint32 found = 0;

            if (!junction || (count = junction->link_count) < 2)
            {
                distance = 0;
                continue;
            }
            if ((sint16)race_layout.intersection_count != -1)
            {
                uint32 i;

                if (offset <= 0)
                {
                    for (i = 0; i < count; ++i)
                    {
                        const RESOURCE_GRAPH_LINK *entry = junction->links + i;
                        RACE_INTERSECTION_LINK link;
                        int has_link = road_intersection_find_link((ROAD_INTERSECTION_REFERENCE){0}, entry->road_id, &link);

                        if (has_link && (link.direction < 0 && ((sint32)((uint32)entry->direction)) > 0 || link.direction > 0 && ((sint32)((uint32)entry->direction)) < 0))
                        {
                            selected = entry;
                            found = 1;
                            break;
                        }
                    }
                }
                else
                {
                    ROAD_INTERSECTION_REFERENCE connected = road_intersection_find_connected((ROAD_INTERSECTION_REFERENCE){0}, route_id);

                    if (road_intersection_present(connected))
                    {
                        uint32 connected_count = road_intersection_road_count(connected);
                        uint32 choice = connected_count < 2 ? road_intersection_road(connected, 0) : road_intersection_road(connected, random_next() % connected_count);

                        for (i = 0; i < count; ++i)
                        {
                            const RESOURCE_GRAPH_LINK *entry = junction->links + i;

                            if (entry->road_id == choice)
                            {
                                selected = entry;
                                found = 1;
                                break;
                            }
                        }
                    }
                }
            }
            if (!found)
                selected = junction->links + random_next() % count;
            destination->route_key = (uint16)selected->road_id;
            destination->direction = selected->direction;
            if (((sint32)((uint32)selected->direction)) <= 0)
            {
                const RESOURCE_GRAPH_ROAD *route = resource_graph_find_road(destination->route_key & 0xFFFF);

                destination->progress = (route->length >> 6) << 16;
            }
            else
                destination->progress = 0;
        }
    }

    destination->direction = 1;
    if (destination->route_key == source->route_key)
        destination->direction = source->direction;
    if ((sint16)race_layout.intersection_count == -1)
        return 0xFFFFFFFF;
    if (destination->route_key >> 16)
        return destination->route_key >> 16;
    {
        RACE_INTERSECTION_LINK link;

        if (road_intersection_find_link((ROAD_INTERSECTION_REFERENCE){0}, destination->route_key & 0xFFFF, &link))
        {
            sint32 link_direction = link.direction;

            destination->direction = link_direction;
            return link_direction;
        }
    }
    return 0;
}

static void road_assign_intersection(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, RIDER_ACTOR *player, uint32 kind, const ROAD_INTERSECTION_REFERENCE *src_intersection);
static void road_refresh_intersection(ACTOR_SPATIAL *spatial, uint32 kind, RIDER_ACTOR *player);

static void road_assign_intersection(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, RIDER_ACTOR *player, uint32 kind, const ROAD_INTERSECTION_REFERENCE *src_intersection)
{
    FUNCTION_MARKER(0x8003B024, "SLUS_010.53");
    ROAD_INTERSECTION_REFERENCE table;
    ROAD_INTERSECTION_REFERENCE found = {0};
    uint32 id;
    uint32 flags;
    uint32 count;
    if (!spatial)
        return;
    if (player)
    {
        count = cur_session->player_count;
        if (player->motion.descriptor.state.tag < count || (player->descriptor->kind_flags & 15u) != 2)
        {
            count = ((sint16)race_layout.intersection_count);
            XASSERT(race_layout.intersections && (sint32)count >= 0);

            table = (ROAD_INTERSECTION_REFERENCE){.record = &race_layout.intersections[count]};
            spatial->intersection = table;
        }
        else if (src_intersection)
            spatial->intersection = *src_intersection;
        else
        {
            found = road_intersection_find_road_link((uint16)spatial->road_position.route_key);
            if (road_intersection_present(found))
                spatial->intersection = found;
        }
        table = player->motion.spatial.intersection;
        id = player->motion.descriptor.state.tag;
        flags = road_intersection_members(table);
        road_intersection_set_members(table, flags | 1u << (id & 31));
        return;
    }
    if (kind == 1)
    {
        id = descriptor->state.tag & 31;
        HEAP_BLOCK *pool_base = actor_pool_state[1].allocation.reservation;
        if (!pool_base && !id)
        {
            spatial->intersection = (ROAD_INTERSECTION_REFERENCE){0};
            return;
        }
        XASSERT(pool_base && (id < RIDER_ACTOR_LIMIT));

        const RIDER_BODY_STATE *body = &rider_body_states[id];
        const RIDER_ACTOR *linked_rider = body->rider;
        XASSERT(linked_rider);

        table = linked_rider->motion.spatial.intersection;
        spatial->intersection = table;
        return;
    }
    if (!src_intersection || !road_intersection_find_link(*src_intersection, (uint16)spatial->road_position.route_key, NULL))
    {
        found = road_intersection_find_road_link((uint16)spatial->road_position.route_key);
        if (road_intersection_present(found))
        {
            spatial->intersection = found;
            return;
        }
        if (!src_intersection)
            return;
    }
    spatial->intersection = *src_intersection;
}

static void road_refresh_intersection(ACTOR_SPATIAL *spatial, uint32 kind, RIDER_ACTOR *player)
{
    FUNCTION_MARKER(0x8003B1C4, "SLUS_010.53");
    uint32 route_key = spatial->road_position.route_key;
    uint32 junction;
    uint32 junction_id;
    uint32 i;
    sint32 count;
    uint32 flags;
    uint32 mask;
    ROAD_INTERSECTION_REFERENCE table;
    ROAD_INTERSECTION_REFERENCE found;
    if (route_key >> 16 == 1)
    {
        if (kind == 1 || !kind && player)
        {
            table = spatial->intersection;
            if (!road_intersection_present(table) || ((sint32)road_intersection_road_count(table)) <= 0)
                return;
            junction_id = route_key & 65535;
            if (road_intersection_id(table) == junction_id)
            {
                if (player)
                {
                    mask = 1u << (player->motion.descriptor.state.tag & 31u);
                    flags = road_intersection_members(table);
                    road_intersection_set_members(table, flags | mask);
                }
                return;
            }
            i = 0;
            do
            {
                junction = road_intersection_connection(table, i);
                if (junction != 0xffffffff && junction == junction_id)
                {
                    found = road_intersection_find(junction);
                    if (road_intersection_present(found))
                        spatial->intersection = found;
                    if (player)
                    {
                        if (road_intersection_present(found))
                        {
                            table = spatial->intersection;
                        }
                        else
                        {
                            table = spatial->intersection;
                        }
                        mask = 1u << ((uint32)player->motion.descriptor.state.tag & 31);
                        flags = road_intersection_members(table);
                        road_intersection_set_members(table, road_intersection_present(found) ? (flags | mask) : (flags & ~mask));
                    }
                    return;
                }
                count = road_intersection_road_count(table);
                ++i;
            } while (((sint32)i) < count);
            if (player)
            {
                uint32 player_tag = player->motion.descriptor.state.tag;
                table = spatial->intersection;
                flags = road_intersection_members(table);
                road_intersection_set_members(table, flags & ~(1u << (player_tag & 31)));
            }
            return;
        }
        found = road_intersection_find((uint16)spatial->road_position.route_key);
        if (road_intersection_present(found))
            spatial->intersection = found;
        return;
    }
    if (road_intersection_find_link(spatial->intersection, route_key & 65535, NULL))
        return;
    if (kind >= 2 || player && !kind && (player->descriptor->kind_flags & 15u) != 2 && player->motion.descriptor.state.tag >= cur_session->player_count)
    {
        found = road_intersection_find_road_link((uint16)spatial->road_position.route_key);
        if (road_intersection_present(found))
            spatial->intersection = found;
        return;
    }
    table = spatial->intersection;
    if (!road_intersection_present(table) || !player || ((sint32)road_intersection_road_count(table)) <= 0)
        return;
    if (((sint32)road_distance_to_junction(&player->motion.spatial.road_position, &junction_id, 0)) > 0x320000)
        return;
    if (((sint32)road_intersection_road_count(table)) <= 0)
        return;
    i = 0;
    do
    {
        junction = road_intersection_connection(table, i);
        if (junction != 0xffffffff && junction == junction_id)
        {
            found = road_intersection_find(junction);
            if (road_intersection_present(found) && road_intersection_has_road(found, (uint16)player->motion.spatial.road_position.route_key))
                spatial->intersection = found;
            return;
        }
        count = road_intersection_road_count(table);
        ++i;
    } while (((sint32)i) < count);
}

void road_sync_intersection(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, uint32 refresh, const ROAD_INTERSECTION_REFERENCE *src_intersection)
{
    FUNCTION_MARKER(0x8003AF9C, "SLUS_010.53");
    uint32 tag, kind;
    RIDER_ACTOR *player = NULL;
    XASSERT(spatial && descriptor);

    tag = descriptor->state.tag;
    kind = tag >> 5;
    if (!kind)
    {
        HEAP_BLOCK *pool_base = actor_pool_state[0].allocation.reservation;
        if (pool_base || tag)
        {
            XASSERT(pool_base && tag < actor_pool_state[0].capacity && tag < RIDER_ACTOR_LIMIT);

            player = &rider_actors[tag];
        }
    }
    if (road_intersection_present(spatial->intersection) && refresh)
        road_refresh_intersection(spatial, kind, player);
    else
        road_assign_intersection(spatial, descriptor, player, kind, src_intersection);
}
