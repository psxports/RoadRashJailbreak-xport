#ifndef ROAD_ROUTE_H
#define ROAD_ROUTE_H

#include "track_map.h"
#include "xport.h"

struct MODEL_BINDING;
struct ROAD_BLOCK;
struct ROAD_PIECE;
struct ROAD_SUBRECORD;
struct TRACK_MAP_CONNECTION;
struct TRACK_MAP_JUNCTION_LINK;

struct ACTOR_SPATIAL;
union ACTOR_DESCRIPTOR;
struct RIDER_ACTOR;
struct TRACK_MAP_JUNCTION;

uint32 road_blend_next_normal(uint32 distance, uint32 direction, const ROAD_ROUTE *track_record, sint16 output[3]);
const ROAD_JUNCTION_BARRIER *road_find_junction_barrier(const struct ACTOR_SPATIAL *spatial);
void road_project_curve(const union ACTOR_DESCRIPTOR *descriptor, uint32 target_distance, uint32 initial_distance, uint32 input_direction, ROAD_ROUTE *input_route, sint32 position_output[3], ROAD_ROUTE *route_output);
const ROAD_PIECE *road_advance_route(const union ACTOR_DESCRIPTOR *descriptor, const struct ACTOR_SPATIAL *spatial, ROAD_ROUTE *route, uint32 delta);
uint32 road_route_exit_unavailable(const ROAD_ROUTE *track, uint32 direction);
void road_refresh_selection(struct ACTOR_SPATIAL *spatial, uint32 reset, uint32 hint);

const ROAD_PIECE *road_route_update_piece(struct ACTOR_SPATIAL *spatial, const union ACTOR_DESCRIPTOR *descriptor, ROAD_ROUTE *route, const sint32 point[3]);

uint32 road_refresh_contact(struct ACTOR_SPATIAL *spatial, const union ACTOR_DESCRIPTOR *descriptor, uint32 reset, ROAD_ROUTE *track_output, uint32 hint);
uint32 road_follow_position(struct ACTOR_SPATIAL *spatial, const union ACTOR_DESCRIPTOR *descriptor);
uint32 road_find_junction_hint(const struct ACTOR_SPATIAL *spatial);
uint32 road_update_surface(struct ACTOR_SPATIAL *spatial, const union ACTOR_DESCRIPTOR *descriptor);
uint32 road_compute_distance(struct ACTOR_SPATIAL *spatial, const union ACTOR_DESCRIPTOR *descriptor);

const struct ROAD_BLOCK *road_select_actor_block(const struct ACTOR_SPATIAL *spatial, const union ACTOR_DESCRIPTOR *descriptor, const ROAD_POSITION *position);

uint32 road_route_from_block_position(const struct ROAD_BLOCK *segment, const ROAD_POSITION *position, ROAD_ROUTE *output);
uint32 actor_update_road_presence(struct ACTOR_SPATIAL *spatial, const union ACTOR_DESCRIPTOR *descriptor);
uint32 road_route_update_position(const sint16 direction[3], const ROAD_ROUTE *track, ROAD_POSITION *output);
uint32 road_route_from_position(const ROAD_POSITION *position, ROAD_ROUTE *output);

void road_piece_coordinates(const sint32 point[3], const struct ROAD_PIECE *piece, uint32 *lateral, uint32 *longitudinal);

uint32 road_distance_to_junction(const ROAD_POSITION *position, uint32 *junction_out, uint32 mode);

uint32 road_update_environment_flags(uint32 *actor_flags, const union ACTOR_DESCRIPTOR *actor_desc, struct ACTOR_SPATIAL *spatial, struct MODEL_BINDING *root);
uint32 road_correct_route(struct ACTOR_SPATIAL *spatial, const union ACTOR_DESCRIPTOR *descriptor);
uint32 road_refresh_actor(struct ACTOR_SPATIAL *spatial, const union ACTOR_DESCRIPTOR *descriptor, uint32 *actor_flags, struct MODEL_BINDING *model);
uint32 road_update_actor(struct ACTOR_SPATIAL *spatial, const union ACTOR_DESCRIPTOR *descriptor, uint32 *actor_flags, struct MODEL_BINDING *model, uint32 correct);

uint32 road_route_length(const ROAD_ROUTE *object);
uint32 road_position_offset(const ROAD_POSITION *source, ROAD_POSITION *destination, sint32 offset);

struct ROAD_INTERSECTION_REFERENCE;

void road_sync_intersection(struct ACTOR_SPATIAL *spatial, const union ACTOR_DESCRIPTOR *descriptor, uint32 refresh, const struct ROAD_INTERSECTION_REFERENCE *src_intersection);

#endif
