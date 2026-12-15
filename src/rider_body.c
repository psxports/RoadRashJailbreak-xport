#include <string.h>
#include <stdlib.h>

#include "model.h"
#include "race.h"
#include "rider.h"
#include "animation.h"
#include "actors.h"
#include "race_audio.h"
#include "environment.h"
#include "collision.h"
#include "render.h"
#include "xport.h"
#include "rider_body.h"
#include "track_map.h"
#include "road_route.h"
#include "camera.h"
#include "resource_stream.h"
#include "session.h"
#include "common.h"
#include "input.h"
#include "effects.h"

static uint32 update_damped_motion(struct RIDER_BODY_STATE *body, sint32 delta);
static uint32 sync_road_contact(RIDER_BODY_STATE *body);

static uint32 update_lean_animation(RIDER_BODY_STATE *body_state);

static void activate_fight_event(RIDER_BODY_STATE *body_state, const FIGHT_EVENT *entry, uint32 word, uint32 index);
static void mark_fight_event(RIDER_BODY_STATE *body_state, uint32 index);

void rider_update_post_collision(sint32 delta);
static uint32 dispatch_action(RIDER_BODY_STATE *body);
static uint32 try_pending_transition(RIDER_BODY_STATE *body_state);
static uint32 try_motion_action(RIDER_BODY_STATE *body_state);
static uint32 try_flagged_action(RIDER_BODY_STATE *body_state);
static uint32 try_ride_action(RIDER_BODY_STATE *body_state);
static uint32 try_nearby_action(RIDER_BODY_STATE *body_state);

RIDER_BODY_STATE rider_body_states[RIDER_ACTOR_LIMIT];

const RIDER_BODY_STATE *rider_body_require(const RIDER_BODY_STATE *body)
{
    XASSERT(body);

    return body;
}

static void clear_runtime(RIDER_BODY_STATE *state)
{
    state->descriptor = (ACTOR_DESCRIPTOR){0};
    state->animation_instance = NULL;
    state->action_selection = 0;
    state->action_selection_ticks = 0;
    state->spatial = (ACTOR_SPATIAL){0};
    state->flags = 0;
    state->mode = 0;
    state->attachment_animation = NULL;
    state->action_ticks = 0;
    state->action_base = 0;
    memset(&state->action, 0, sizeof(state->action));
    state->action_flags = 0;
    state->event_marks = 0;
    memset(state->action_queue, 0, sizeof(state->action_queue));
    state->transition_count = 0;
    memset(state->transitions, 0, sizeof(state->transitions));
    memset(&state->recovery.anchor, 0, sizeof(state->recovery.anchor));
    state->recovery.correction.start_offset = 0;
    state->recovery.response.time_left = 0;
    state->rider = 0;
    memset(state->contact_normal, 0, sizeof(state->contact_normal));
}

void rider_body_reset_all(void)
{
    uint32 index;
    for (index = 0; index < RIDER_ACTOR_LIMIT; ++index)
    {
        clear_runtime(&rider_body_states[index]);
    }
}

static uint32 reconcile_road_position(RIDER_BODY_STATE *body)
{
    rider_body_require(body);
    FUNCTION_MARKER(0x80099D48, "RASHCDG.BIN");
    const RESOURCE_GRAPH_ROAD *body_road = NULL;
    const RESOURCE_GRAPH_ROAD *rider_road = NULL;
    RIDER_ACTOR *rider = body->rider;
    XASSERT(rider);

    uint32 body_route_id = body->spatial.road_position.route_key & 0xFFFF;
    uint32 rider_route_id = ((uint16)rider->motion.spatial.road_position.route_key);
    const RESOURCE_GRAPH_JUNCTION *body_junction = NULL;
    const RESOURCE_GRAPH_JUNCTION *rider_junction = NULL;
    uint32 progress_step = 0;
    uint32 route_unmatched = 1;
    const RESOURCE_GRAPH_LINK *junction_link;
    const RESOURCE_GRAPH_LINK *links_end;
    uint32 rider_road_length;
    uint32 use_zero_progress = 0;
    uint32 prev_progress;
    uint32 progress;
    uint32 route_key;
    if (body_route_id == rider_route_id)
    {
        if (!(body->spatial.road_position.route_key >> 16))
            progress_step = (((sint32)body->spatial.road_position.progress) < ((sint32)rider->motion.spatial.road_position.progress)) ? 0x50000 : 0xFFFB0000;
        goto finish;
    }
    if (body->spatial.road_position.route_key >> 16)
        body_junction = resource_graph_find_junction(body_route_id);
    else
        body_road = resource_graph_find_road(body_route_id);
    if (((uint16)(rider->motion.spatial.road_position.route_key >> 16)))
        rider_junction = resource_graph_find_junction(rider_route_id);
    else
        rider_road = resource_graph_find_road(rider_route_id);
    if (rider_road)
    {
        rider_road_length = (rider_road->length >> 6) << 16;
        if (body_junction)
        {
            junction_link = body_junction->links;
            links_end = junction_link + body_junction->link_count;
            while (junction_link < links_end)
            {
                if (junction_link->road_id == rider_route_id)
                {
                    body_road = rider_road;
                    body->spatial.road_position.route_key = rider_route_id;
                    route_unmatched = 0;
                    use_zero_progress = ((sint32)((uint32)junction_link->direction)) > 0;
                    break;
                }
                ++junction_link;
            }
        }
        else
        {
            if (body_road->junctions[0] == rider_road->junctions[0] || body_road->junctions[0] == rider_road->junctions[1])
            {
                route_unmatched = 0;
                progress_step = 0xFFFB0000;
            }
            else
            {
                if (body_road->junctions[1] == rider_road->junctions[0] || body_road->junctions[1] == rider_road->junctions[1])
                {
                    route_unmatched = 0;
                    progress_step = 0x50000;
                }
            }
        }
        if (route_unmatched)
        {
            body_road = rider_road;
            body->spatial.road_position.route_key = rider_route_id;
            use_zero_progress = ((sint32)(rider_road_length >> 1 | ((rider_road_length & 0x80000000) ? (0xFFFFFFFF << 31) : 0))) < ((sint32)rider->motion.spatial.road_position.progress);
        }
        if (!progress_step)
            body->spatial.road_position.progress = (use_zero_progress ? 0 : rider_road_length);
    }
    else
    {
        junction_link = rider_junction->links;
        if (body_road)
        {
            links_end = junction_link + rider_junction->link_count;
            while (junction_link < links_end)
            {
                if (junction_link->road_id == body_route_id)
                {
                    progress_step = (((sint32)((uint32)junction_link->direction)) < 0) ? 0x50000 : 0xFFFB0000;
                    route_unmatched = 0;
                    break;
                }
                ++junction_link;
            }
        }
        if (route_unmatched)
        {
            body_route_id = rider_junction->links[0].road_id;
            body->spatial.road_position.route_key = body_route_id;
            body_road = resource_graph_find_road(body_route_id);
            body->spatial.road_position.progress = ((((sint32)((uint32)rider_junction->links[0].direction)) < 0) ? 0 : ((body_road->length >> 6) << 16));
        }
    }
finish:
    prev_progress = body->spatial.road_position.progress;

    progress = prev_progress + progress_step;
    body->spatial.road_position.progress = progress;
    if (!body_road)
        return prev_progress;
    if (((sint32)progress) < 0)
        route_key = ((uint16)body_road->junctions[0]) | 0x10000;
    else
    {
        if (((sint32)((body_road->length >> 6) << 16)) >= ((sint32)progress))
            return 0;
        route_key = ((uint16)body_road->junctions[1]) | 0x10000;
    }
    body->spatial.road_position.route_key = route_key;
    return route_key;
}

static void apply_participation(RIDER_BODY_STATE *body, uint32 requested)
{
    FUNCTION_MARKER(0x800952AC, "RASHCDG.BIN");
    uint32 active;
    RIDER_ACTOR *linked;
    const ROAD_PIECE *piece;
    RIDER_EVENT event = {0};
    if (!body)
        return;
    active = ((uint16)body->spatial.participation_flags.word);
    if ((active & 1) == (requested & 1))
        return;
    if (active)
    {
        if (!road_route_from_position(&body->spatial.road_position, &body->spatial.route))
        {
            body->spatial.participation_flags.word &= 0xFFFF0000;
            return;
        }
        body->recovery.response.time_left = -65536;
        road_refresh_contact(&body->spatial, &body->descriptor, 1, 0, 0xffffffff);
        road_refresh_selection(&body->spatial, 1, 0xffffffff);
        piece = body->spatial.route.state.piece_ref;
        XASSERT(piece);

        vector3_add_scaled(piece->origin.values, piece->tangent, body->spatial.route.state.progress, body->spatial.position.values);
        piece = body->spatial.route.state.piece_ref;
        XASSERT(piece);

        vector3_add_scaled(body->spatial.position.values, piece->normal, body->spatial.route.state.lateral, body->spatial.position.values);
        body->spatial.collision.origin.y = 0;
        body->flags = 0;
        body->action_selection = body->action_selection & ~0xffff | ((uint32)((uint16)224)) << 0;
        body->mode = 0;
        actor_play_action(73, &body->model, 17);
    }
    else
    {
        linked = body->rider;
        XASSERT(linked);

        if (((sint16)linked->motion.spatial.participation_flags.word))
        {
            rider_body_reset_action(body, 0);
            linked = body->rider;
            XASSERT(linked);

            rider_events_clear(&linked->events);
            linked = body->rider;
            XASSERT(linked);

            event.code = 4;
            event.arg = linked->motion.descriptor.state.tag;
            linked = body->rider;
            XASSERT(linked);

            /* Mode zero overwrites both queued tail halves before their use. */
            rider_event_enqueue(linked, &event, 0);
            event.code = 18;
            linked = body->rider;
            XASSERT(linked);

            rider_event_enqueue(linked, &event, 0);
        }
        else
            rider_restore_participation(linked, 1);
    }
}

void rider_body_refresh_participation(RIDER_BODY_STATE *body, uint32 force_inactive)
{
    FUNCTION_MARKER(0x800951B8, "RASHCDG.BIN");
    rider_body_require(body);
    uint32 previous = ((sint16)body->spatial.participation_flags.word);
    if (!previous)
        reconcile_road_position(body);
    else if (body->flags & 0x04000000)
    {
        if (((uint32)body->descriptor.state.tag >> 5 != 1 || (body->descriptor.state.tag & 31) >= (sint32)cur_session->player_count) && !(body->action_flags & 32))
        {
            force_inactive = 1;
            RIDER_ACTOR *linked = body->rider;
            XASSERT(linked);

            uint32 route_key = linked->motion.spatial.road_position.route_key;
            body->flags &= 0xFBFFFFFF;
            body->spatial.road_position.route_key = route_key + 1;
        }
    }
    if (force_inactive)
        body->spatial.participation_flags.word &= 0xFFFF0000;
    else
    {
        uint16 active = (uint16)actor_update_road_presence(&body->spatial, &body->descriptor);
        body->spatial.participation_flags.word = body->spatial.participation_flags.word & 0xFFFF0000 | active;
    }
    apply_participation(body, previous);
}

uint32 rider_body_prepare_view(RIDER_BODY_STATE *body, uint32 player_index)
{
    sint32 z;
    sint16 *rotation = NULL;
    sint32 shape;
    FUNCTION_MARKER(0x80085224, "RASHCDG.BIN");
    rider_body_require(body);
    MODEL_BINDING *model = &body->model;
    z = body->spatial.position.z;
    model->display_position.x = body->spatial.position.x >> 10;
    model->display_position.y = body->spatial.position.y >> 10;
    model->display_position.z = z >> 10;
    shape = (sint8)model->transform_mode;
    if (shape != 3)
    {
        MODEL_TRANSFORM_RANGE transforms = model->transforms;
        rotation = model_transform_rotation(&transforms, 0);
    }
    matrix_transpose_basis(body->spatial.world_basis.values, shape == 3 ? model->basis_coefficients : rotation);
    return model_prepare_view(model, player_index);
}

uint32 rider_body_resolve_surface_impact(RIDER_BODY_STATE *body, const sint16 normal[3])
{
    uint32 sign;
    uint32 magnitude;
    uint32 difference;
    uint32 level;
    uint32 impact_accepted;
    uint32 quotient;
    FUNCTION_MARKER(0x800B2794, "RASHCDG.BIN");
    XASSERT(body);

    ACTOR_SPATIAL *spatial = &body->spatial;
    sign = spatial->speed >> 31;
    magnitude = spatial->speed + sign ^ sign;
    if (((sint32)magnitude) < 0)
        magnitude += 0x1FFFF;
    quotient = ((sint32)magnitude) >> 17;
    level = ~(((sint32)magnitude) >> 31) & quotient;
    difference = 4 - quotient;
    level += ((sint32)difference) >> 31 & difference;
    impact_accepted = actor_apply_impact_response(body, NULL, normal, 0, normal, 1, 0);
    if (impact_accepted && ((sint32)level) > 0)
        return race_audio_play_positioned_sound(spatial->position.x, spatial->position.z, 19, 0);
    return impact_accepted;
}

uint32 rider_body_update(RIDER_BODY_STATE *body, sint32 delta)
{
    uint32 elapsed;
    uint32 lateral;
    sint32 speed;
    uint32 nonnegative;
    sint16 perpendicular[3];
    unsigned axis;
    FUNCTION_MARKER(0x8008F404, "RASHCDG.BIN");
    XASSERT(body);

    ACTOR_SPATIAL *spatial = &body->spatial;
    const ACTOR_DESCRIPTOR *descriptor = &body->descriptor;
    if (animation_action_kind((uint16)body->action_selection) != 5)
    {
        if (body->flags & 2)
        {
            road_update_actor(&body->spatial, &body->descriptor, &body->model.flags, &body->model, 1);
            actor_snap_to_surface(&body->spatial, body->model.view_distance, body->flags);
            body->flags = (body->flags | 1) & 0xFFFFFFFD;
        }
        if (body->flags & 0x40000000)
            update_damped_motion(body, delta);
        else if (!(body->flags & 0x04000000))
            rider_body_update_ground_state(body, delta);
    }
    uint32 player_body = (uint32)descriptor->state.tag >> 5 == 1 && (descriptor->state.tag & 31) < ((sint32)cur_session->player_count);
    if (!player_body)
        return player_body;
    const RIDER_ACTOR *rider = body->rider;
    XASSERT(rider);

    uint32 player_index = rider->motion.descriptor.state.tag;
    XASSERT(player_index < CAMERA_COUNT);

    CAMERA *camera = &cameras[player_index];
    uint32 director_active = camera->flags & 0x20000;
    if (!director_active)
        return director_active;
    elapsed = camera->director.duration + delta;
    camera->director.duration = elapsed;
    if (((sint32)elapsed) <= 32768)
        return 43;
    camera->director.duration = 0;
    if (((uint16)body->action_selection) == 43)
    {
        uint32 camera_flags = camera->flags & 0xFFF1FFFF;
        camera->flags = camera_flags;
        return camera_flags;
    }
    for (axis = 0; axis < 3; ++axis)
    {
        xport_gte_write_control(2 * axis, spatial->collision.basis.values[3 + axis]);
    }

    for (axis = 0; axis < 3; ++axis)
    {
        xport_gte_write_data(9 + axis, spatial->direction.values[axis]);
    }

    xport_gte_execute(0x178000C);
    for (axis = 0; axis < 3; ++axis)
    {
        perpendicular[axis] = (uint16)xport_gte_read_data(9 + axis);
    }

    vector3_normalize(perpendicular);
    nonnegative = camera->flags >> 31 ^ 1;
    if (random_next() & 1)
    {
        lateral = (random_next() & 0xFFFF) - 32768;
        speed = spatial->speed / 3;
    }
    else
    {
        lateral = ((0 - nonnegative) & random_next() % 196608) + 196608;
        if (random_next() & 1)
            lateral = 0 - lateral;
        speed = spatial->speed;
    }
    if (speed < 786432)
        speed = 786432;
    camera->spatial.position.x = spatial->position.x + ((uint32)fixed_mul(spatial->direction.x * 16, speed));
    camera->spatial.position.z = spatial->position.z + ((uint32)fixed_mul(spatial->direction.z * 16, speed));
    camera->spatial.position.x = camera->spatial.position.x + ((uint32)fixed_mul(perpendicular[0] * 16, lateral));
    uint32 lateral_z = (uint32)fixed_mul(perpendicular[2] * 16, lateral);
    camera->spatial.position.z += lateral_z;
    camera->flags = camera->flags & 0x7FFDFFFF | 0xC0000;
    return lateral_z;
}

static uint32 update_damped_motion(RIDER_BODY_STATE *body, sint32 delta)
{
    COLLISION_PLAYER_BARRIER *table;
    uint32 category;
    const sint16 *normal_source = NULL;
    const ROAD_PIECE *wall, *normal_piece;
    const ROAD_JUNCTION_BARRIER *record;
    sint32 x;
    sint32 z;
    uint32 larger;
    uint32 smaller;
    uint32 approximation;
    uint32 sign;
    uint32 dot;
    sint32 damping;
    uint32 speed;
    uint32 magnitude;
    uint32 denominator;
    uint32 reciprocal;
    sint32 distance;
    sint32 facing;
    int nearby = 0;
    int barrier = 0;
    sint16 reversed[3];
    const sint16 *normal = NULL;
    FUNCTION_MARKER(0x800976C4, "RASHCDG.BIN");
    XASSERT(body);

    ACTOR_SPATIAL *spatial = &body->spatial;
    const ACTOR_DESCRIPTOR *descriptor = &body->descriptor;
    if (!(body->flags & 0x80000))
    {
        if ((uint32)descriptor->state.tag >> 5 == 1 && (descriptor->state.tag & 31) < ((sint32)cur_session->player_count))
        {
            const RIDER_ACTOR *rider = body->rider;
            XASSERT(rider);

            uint32 player_index = rider->motion.descriptor.state.tag;
            XASSERT(player_index < ((sizeof(collision_player_barriers)) / (sizeof(collision_player_barriers[0]))));

            table = &collision_player_barriers[player_index];
            if (table->active && table->road_key == spatial->road_position.route_key)
            {
                x = table->position[0] - spatial->position.x;
                z = table->position[2] - spatial->position.z;
                sign = x >> 31;
                larger = sign + (x >> 16) ^ sign;
                sign = z >> 31;
                smaller = sign + (z >> 16) ^ sign;
                if (((sint32)larger) < ((sint32)smaller))
                {
                    uint32 larger_distance = larger;
                    larger = smaller;
                    smaller = larger_distance;
                }
                sint32 weighted_minor = smaller + (((sint32)smaller) >> 1);
                approximation = larger - (((sint32)larger) >> 5) - (((sint32)larger) >> 7);
                approximation += (weighted_minor >> 2) + (weighted_minor >> 6);
                if (((sint32)approximation) < 50)
                {
                    if (((sint32)vector3_dot(spatial->direction.values, table->normal)) <= 0)
                    {
                        dot = table->normal[0] * (((sint32)(table->position[0] - spatial->position.x)) >> 16);
                        dot += table->normal[2] * (((sint32)(table->position[2] - spatial->position.z)) >> 16);
                        nearby = ((sint32)dot) > 0;
                    }
                    normal_source = table->normal;
                }
            }
        }
        if (spatial->surface_contact.state.flags & 1 && spatial->surface_contact.state.first_surface_ref && !(body->model.flags & 0x200))
        {
            wall = spatial->route.state.piece_ref;
            XASSERT(wall != NULL);
            XASSERT(wall);

            distance = spatial->route.state.lateral;
            if (distance > 0 && wall->barrier_reach[0] || distance <= 0 && wall->barrier_reach[1])
            {
                normal_piece = spatial->route.state.piece_ref;
                XASSERT(normal_piece != NULL);
                XASSERT(normal_piece);

                facing = vector3_dot(spatial->direction.values, normal_piece->normal);
                wall = spatial->route.state.piece_ref;
                XASSERT(wall != NULL);
                XASSERT(wall);

                barrier = wall->barrier_reach[0] << 15 < distance && facing > 0 || distance < -(wall->barrier_reach[1] << 15) && facing < 0;
                if (barrier)
                {
                    normal_piece = spatial->route.state.piece_ref;
                    XASSERT(normal_piece != NULL);
                    XASSERT(normal_piece);

                    normal_source = normal_piece->normal;
                    if (facing > 0)
                    {
                        reversed[0] = (uint16)-normal_source[0];
                        reversed[1] = (uint16)-normal_source[1];
                        reversed[2] = (uint16)-normal_source[2];
                        normal = reversed;
                    }
                }
            }
            else
            {
                record = road_find_junction_barrier(spatial);
                if (record)
                {
                    if (((sint32)vector3_dot(spatial->direction.values, record->normal)) <= 0)
                    {
                        dot = record->normal[0] * (((sint32)(record->position[0] - spatial->position.x)) >> 16);
                        dot += record->normal[2] * (((sint32)(record->position[2] - spatial->position.z)) >> 16);
                        barrier = ((sint32)dot) > 0;
                    }
                    if (barrier)
                        normal_source = record->normal;
                }
            }
        }
        if (barrier || nearby)
        {
            if (!normal)
                normal = normal_source;
            if (actor_resolve_normal_contact(spatial, descriptor, normal, 0x80000) == 2)
                actor_play_action(43, &body->model, 3);
        }
    }
    damping = (uint32)fixed_mul(body->recovery.drag, delta);
    spatial->movement.x = spatial->movement.x - ((uint32)fixed_mul(damping, spatial->movement.x));
    spatial->movement.y = spatial->movement.y - (((uint32)fixed_mul(damping, spatial->movement.y)) - ((uint32)fixed_mul(643207, delta)));
    spatial->movement.z -= ((uint32)fixed_mul(damping, spatial->movement.z));
    speed = vector3_length(spatial->movement.values);
    spatial->speed = speed;
    if (speed)
    {
        magnitude = (((sint32)speed) < 0) ? (0 - speed) : speed;
        denominator = (((sint32)magnitude) >> 1) + (((sint32)(magnitude - 2)) >> 31);
        reciprocal = denominator ? (0x80000000 / denominator) : 0xFFFFFFFF;
        if (((sint32)speed) < 0)
            reciprocal = 0 - reciprocal;
        vector3_scale_to_short(reciprocal, spatial->movement.values, spatial->direction.values);
    }
    actor_rebuild_collision_basis(spatial);
    category = descriptor->state.tag;
    if (category >> 5 == 1 && ((sint32)(category & 31)) < ((sint32)cur_session->player_count) && !(spatial->surface_contact.state.flags & 1) && road_blend_next_normal(spatial->route.state.progress, spatial->route.state.lateral, &spatial->route, (spatial->collision.basis.values + 3)) == 1)
    {
        spatial->collision.basis.values[3] = ((uint16)-spatial->collision.basis.values[3]);
        spatial->collision.basis.values[5] = ((uint16)-spatial->collision.basis.values[5]);
        spatial->collision.basis.values[4] = ((uint16)-spatial->collision.basis.values[4]);
    }
    uint32 body_flags = body->flags & 0x7FF9FFFF;
    body->flags = body_flags;
    return body_flags;
}

void rider_update_post_collision(sint32 delta)
{
    sint32 count = actor_pool_state[0].last_idx;
    uint32 slot = 0;
    FUNCTION_MARKER(0x80090814, "RASHCDG.BIN");
    while (count >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && slot < actor_pool_state[0].capacity && slot < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[slot];
        SESSION_STATE *config = cur_session;
        if ((uint32)rider->motion.descriptor.state.tag < config->player_count || (rider->descriptor->kind_flags & 15) != 2 || rider->speed.flags & 0x10)
        {
            if ((uint16)rider->motion.spatial.participation_flags.word)
            {
                if ((uint32)rider->motion.descriptor.state.tag < config->player_count && (uint32)rider->motion.descriptor.state.tag == 0 && (((uint32)config->race_mode) & 0x18) == 0x10 || !(config->race_mode & 0x10) && config->race_mode & 1 && (uint32)rider->motion.descriptor.state.tag == config->target_player)
                {
                    uint32 timer = session_state.race_control.police_flash_ticks + delta;
                    sint32 sequence = session_state.race_control.police_flash_sequence;
                    uint32 index = config->difficulty;
                    session_state.race_control.police_flash_ticks = timer;
                    if (sequence < 0)
                    {
                        if (((sint32)timer) >= ((sint32)race_rules.police_flash_pause_ticks[index]))
                        {
                            RIDER_BODY_STATE *body = rider->motion.body;
                            rider->motion.model.flags |= 0x800;
                            rider_body_require(body);
                            body->model.flags |= 0x800;
                            session_state.race_control.police_flash_sequence = 1;
                            session_state.race_control.police_flash_ticks = 0;
                        }
                    }
                    else if (((sint32)timer) >= ((sint32)race_rules.police_flash_interval_ticks[index]))
                    {
                        RIDER_BODY_STATE *body = rider->motion.body;
                        rider->motion.model.flags ^= 0x800;
                        rider_body_require(body);
                        body->model.flags ^= 0x800;
                        if (rider->motion.model.flags & 0x800)
                            sequence = ((uint32)sequence) + 1;
                        if (sequence >= ((sint32)race_rules.police_flash_cycles[index]) && !(rider->motion.model.flags & 0x800))
                            sequence = -1;
                        session_state.race_control.police_flash_sequence = sequence;
                        session_state.race_control.police_flash_ticks = 0;
                    }
                }
                uint32 remaining = rider_body_require(rider->motion.body)->action_flags >> 4 & 1;
                RIDER_ACTOR *shadow = rider->motion.paired_rider;
                if (shadow)
                {
                    memory_copy_halfwords(9, rider->motion.spatial.world_basis.values, shadow->motion.spatial.world_basis.values);
                    memory_copy_halfwords(9, rider->motion.spatial.collision.basis.values, shadow->motion.spatial.collision.basis.values);
                    shadow->motion.spatial.direction.x = rider->motion.spatial.direction.x;
                    shadow->motion.spatial.direction.y = rider->motion.spatial.direction.y;
                    shadow->motion.spatial.direction.z = rider->motion.spatial.direction.z;
                    shadow->motion.mode_flags = rider->motion.mode_flags;
                    shadow->motion.state_flags = rider->motion.state_flags;
                    shadow->motion.spatial.speed = rider->motion.spatial.speed;
                    shadow->dynamics.bank_angle = rider->dynamics.bank_angle;
                    shadow->dynamics.steer_angle = rider->dynamics.steer_angle;
                    shadow->controls.pitch_angle = rider->controls.pitch_angle;
                    shadow->controls.pitch.motion.rate = rider->controls.pitch.motion.rate;
                    shadow->dynamics.heading_angle = rider->dynamics.heading_angle;
                    shadow->motion.spatial.participation_flags.word = shadow->motion.spatial.participation_flags.word & 0xFFFF0000 | (uint16)rider->motion.spatial.participation_flags.word;
                }
                {
                    RIDER_BODY_STATE *body = rider->motion.body;
                    do
                    {
                        rider_body_require(body);
                        uint32 flags = body->flags;
                        uint32 event;
                        if (flags & 0x4000)
                        {
                            RIDER_ACTOR *owner = body->rider;
                            body->flags = flags | 0x8000;
                            XASSERT(owner);

                            owner->motion.mode_flags |= 8;
                        }
                        if (body->flags & 0x8000)
                        {
                            if (body->mode - 1 < 2 || !body->mode && ((uint16)body->action_selection))
                                rider_body_begin_recovery(body);
                        }
                        flags = body->flags;
                        if (flags & 0x4000)
                        {
                            RIDER_ACTOR *owner = body->rider;
                            body->flags = flags & ~0x4000;
                            XASSERT(owner);

                            owner->motion.mode_flags &= ~8;
                        }
                        if (body->mode != 2)
                        {
                            if (!(body->flags & 0x02000000))
                                dispatch_action(body);
                        }
                        else
                        {
                            event = (uint16)body->action_selection;
                            if (event == 88 || event == 40)
                                rider_body_update_pitch_animation(body);
                            else if (event == 38 || (event == 39 || event == 89) && (body->action_flags & 0x20 && rider->motion.mode_flags & 0x40))
                                rider_body_update_steer_animation(body);
                            else if ((event == 39 || event == 89) && rider->motion.mode_flags & 0x200)
                                rider_body_resolve_launch(body);
                            else if (event != 39 && event != 89 && animation_instance_is_complete(body->animation_instance))
                                rider_body_resolve_launch(body);
                            else if (event == 39 || event == 89)
                                rider_body_update_bank_animation(body);
                        }
                        if (remaining)
                        {
                            RIDER_ACTOR *paired = rider->motion.paired_rider;
                            XASSERT(paired);

                            body = paired->motion.body;
                        }
                    } while ((remaining--) > 0);
                }
            }
            rider->motion.input_flags &= 0xFFFFFFDE;
            rider->speed.flags = (uint8)(rider->speed.flags & 0xFD);
        }
        --count;
        ++slot;
    }

    return;
}

static uint32 dispatch_action(RIDER_BODY_STATE *body)
{
    uint32 event = (uint16)body->action_selection;
    uint32 action_reply;
    FUNCTION_MARKER(0x800C5078, "RASHCDG.BIN");
    if (animation_action_kind(event) == 3)
        return 3;
    action_reply = try_pending_transition(body);
    if (action_reply)
        return action_reply;
    action_reply = try_motion_action(body);
    if (action_reply)
        return action_reply;
    action_reply = try_flagged_action(body);
    if (action_reply)
        return action_reply;
    action_reply = try_ride_action(body);
    if (action_reply)
        return action_reply;
    action_reply = try_nearby_action(body);
    if (action_reply)
        return action_reply;
    event = (uint16)body->action_selection;
    if (animation_action_kind(event) == 2 || event == 39)
        return 39;
    uint32 animation_complete = animation_instance_is_complete(body->animation_instance);
    if (animation_complete)
    {
        uint32 next_action_flags;
        uint32 next_action = actor_next_action(&body->model, &next_action_flags);
        return actor_play_action(next_action & 0xFFFF, &body->model, next_action_flags);
    }
    return animation_complete;
}

static uint32 try_pending_transition(RIDER_BODY_STATE *body_state)
{
    uint32 count = body_state->transition_count;
    uint32 options;
    FUNCTION_MARKER(0x800C47CC, "RASHCDG.BIN");
    if (!count)
        return 0;
    options = (body_state->flags & 0x10000000) ? 34 : 36;
    if (body_state->flags & 0x08000000)
        options |= 0x100;
    if (actor_play_action(body_state->transitions[2 * (count - 1) / 2], &body_state->model, options))
        body_state->transition_count = ((uint16)(count - 1));
    return 1;
}

static uint32 try_motion_action(RIDER_BODY_STATE *body_state)
{
    RIDER_ACTOR *mount = body_state->rider;
    XASSERT(mount);

    uint32 mode = body_state->mode;
    sint32 selector = (sint8)rider_event_count(&mount->events);
    uint32 event;
    uint32 type;
    FUNCTION_MARKER(0x800C4860, "RASHCDG.BIN");
    body_state->flags &= 0xEFFFFFFF;
    if (!(body_state->action_flags & 0x20) && mode == 0 && selector && rider_event_at(&mount->events, selector - 1)->code >= 3 && mount->motion.spatial.speed > 0x8000)
    {
        event = (uint16)body_state->action_selection;
        if (event == 4)
            return actor_play_action(3, &body_state->model, 0x10);
        if (event == 6)
            return actor_play_action(7, &body_state->model, 0x10);
        return 0;
    }
    if (mode < 2 && mount->motion.state_flags & 0x08000000 && !(body_state->action_flags & 0x20))
    {
        if ((uint32)((uint16)body_state->action_selection) == 9)
            return 1;
        const ANIMATION_EVENT *link = animation_event_lookup(9);
        animation_instance_play_range(body_state->animation_instance, animation_action_at(9)->clip_idx, 0, 0, mount->motion.paired_rider ? 4 : 13, 0, link);
        actor_publish_action(9, &body_state->model, 0);
        return 1;
    }
    if (mode != 1)
        return 0;
    event = (uint16)body_state->action_selection;
    if (event != 9 && event != 10 && event != 76 && mount->motion.spatial.speed > 0x8000 && mount->controls.brake_limit < 3 * mount->controls.brake_command)
    {
        return actor_play_action(((body_state->action_flags & 0x20) ? 76 : 10), &body_state->model, 10);
    }
    if (body_state->action_flags & 0x20 || mount->motion.spatial.speed > 0x7FFF || mount->motion.mode_flags & 15 || mount->motion.state_flags & 0x0021D000)
        return 0;
    type = 5;
    if (mount->motion.descriptor.state.tag < cur_session->player_count)
    {
        if (mount->descriptor->finish_ticks && mount->descriptor->rank < 4 && cur_session->mission_phase)
            type = 1;
    }
    return actor_play_action(type, &body_state->model, 12);
}

static uint32 try_flagged_action(RIDER_BODY_STATE *body_state)
{
    uint32 flags = body_state->action_flags;
    uint32 action_reply = 0;
    FUNCTION_MARKER(0x800C4B30, "RASHCDG.BIN");
    if (!(flags & 0x20) && flags & 0x0C)
    {
        action_reply = actor_play_action(0x10, &body_state->model, flags << 5 & 0x100);
        if (action_reply)
            body_state->action_flags &= 0xF3;
    }
    return action_reply;
}

static uint32 try_ride_action(RIDER_BODY_STATE *body_state)
{
    RIDER_ACTOR *mount = body_state->rider;
    XASSERT(mount);

    uint32 state = (uint16)body_state->action_selection;
    uint32 action_reply;
    FUNCTION_MARKER(0x800C4BA0, "RASHCDG.BIN");
    if (body_state->mode != 1 || animation_action_kind(state) != 2 && state - 77 >= 3 && state - 11 >= 3)
        return 0;
    action_reply = update_lean_animation(body_state) & 0xFF;
    if (!action_reply && mount->motion.input_flags & 1)
        action_reply = actor_play_action((body_state->action_flags & 0x20) ? 77 : 8, &body_state->model, 4);
    if (!action_reply)
    {
        state = (uint16)body_state->action_selection;
        if ((state == 11 || state == 14 || state == 77 || state == 80) && mount->motion.spatial.speed > 2050790)
            action_reply = actor_play_action((body_state->action_flags & 0x20) ? 78 : 12, &body_state->model, 20);
        else if ((state == 12 || state == 13 || state == 78 || state == 79) && mount->motion.spatial.speed <= 1757819)
            action_reply = actor_play_action((body_state->action_flags & 0x20) ? 80 : 14, &body_state->model, 20);
    }
    if (!(body_state->action_flags & 0x20) && !action_reply)
    {
        if (((sint32)session_state.race_control.combat_idle_delay_ticks) < ((sint32)cur_session->race_ticks) - ((sint32)body_state->action_selection_ticks))
        {
            uint32 type;
            state = (uint16)body_state->action_selection;
            if (state == 11)
                type = (((sint32)mount->controls.pitch_angle) > 0) ? 25 : 24;
            else if (state == 13)
                type = 23;
            else
                return 0;
            action_reply = actor_play_action(type, &body_state->model, 4);
            session_state.race_control.combat_idle_delay_ticks = 300 * (random_next() % 6 + 3);
        }
    }
    return action_reply;
}

static uint32 try_nearby_action(RIDER_BODY_STATE *body_state)
{
    RIDER_ACTOR *mount;
    RIDER_ACTOR *other_rider;
    uint32 distance;
    uint32 target_state = 224;
    sint32 separation;
    uint32 road;
    uint32 index;
    int collision;
    FUNCTION_MARKER(0x800C4E18, "RASHCDG.BIN");
    if (body_state->action_flags & 0x20 || body_state->mode != 1)
        return 0;
    mount = body_state->rider;
    XASSERT(mount);

    uint32 queued = rider_event_count(&mount->events);
    XASSERT(queued <= RIDER_EVENT_CAPACITY);

    if (!queued)
        return 0;
    const RIDER_EVENT *owner_event = rider_event_at(&mount->events, queued - 1);
    if ((uint32)owner_event->code < 4 || (uint32)owner_event->code >= 13)
        return 0;
    index = rider_find_nearest(mount) & 0xFFFF;
    if (index == 224)
        return 0;
    XASSERT(actor_pool_state[0].allocation.reservation && (uint32)index < actor_pool_state[0].capacity && (uint32)index < RIDER_ACTOR_LIMIT);

    other_rider = &rider_actors[index];
    uint32 other_queued = rider_event_count(&other_rider->events);
    XASSERT(other_queued <= RIDER_EVENT_CAPACITY);

    const RIDER_EVENT *other_event = other_queued ? rider_event_at(&other_rider->events, other_queued - 1) : NULL;
    collision = (uint32)owner_event->code == 16 || (uint32)owner_event->code == 6;
    if (!collision && other_event)
    {
        collision = (uint32)other_event->code == 16 || (uint32)other_event->code == 6;
    }
    distance = (other_rider->motion.spatial.race_progress - ((uint32)mount->motion.spatial.race_progress)) << 4;
    if (distance - 0xA0000 <= 0x13FFFF)
    {
        if (collision)
            target_state = 15;
    }
    else if (distance <= 0x9FFFF && collision)
    {
        target_state = 16;
        if (body_state->action_selection == 13 || body_state->action_selection == 20)
            target_state = 17;
    }
    if (target_state == 224 || target_state == body_state->action_selection)
        return 0;
    road = other_rider->motion.spatial.road_position.route_key;
    if (road == mount->motion.spatial.road_position.route_key && (!(road >> 16) || other_rider->motion.spatial.route.state.segment_ref == mount->motion.spatial.route.state.segment_ref))
        separation = other_rider->motion.spatial.route.state.lateral - ((uint32)mount->motion.spatial.route.state.lateral);
    else
        separation = vector3_dot_offset(other_rider->motion.spatial.position.values, mount->motion.spatial.world_basis.values, mount->motion.spatial.position.values);
    if (((sint32)((uint32)mount->motion.spatial.road_position.direction)) < 0 && road == mount->motion.spatial.road_position.route_key && (!(road >> 16) || other_rider->motion.spatial.route.state.segment_ref == mount->motion.spatial.route.state.segment_ref))
        separation = -separation;
    if (((separation < 0) ? (0 - ((uint32)separation)) : ((uint32)separation)) > 983039)
        return 0;
    return actor_play_action(target_state, &body_state->model, (separation < 0) ? 260 : 4);
}

static void activate_fight_event(RIDER_BODY_STATE *body_state, const FIGHT_EVENT *entry, uint32 command, uint32 index)
{
    uint32 channel = command >> 8 & 0x3F;
    body_state->action_ticks = 0;
    body_state->action.event_step = ((uint8)channel);
    body_state->action_base = entry->end_ticks;
    XASSERT(channel < BODY_ACTION_QUEUE_COUNT);

    body_state->action_queue[channel] = ((uint8)(command >> 20 & 0x3F));
    body_state->event_marks = (uint8)(body_state->event_marks | ((uint8)(1u << (index & 31))));
}

static void mark_fight_event(RIDER_BODY_STATE *body_state, uint32 index)
{
    body_state->event_marks = (uint8)(body_state->event_marks | ((uint8)(1u << (index & 31))));
}

uint32 rider_body_process_fight_input(const PAD_INPUT *input, RIDER_BODY_STATE *body)
{
    rider_body_require(body);
    const FIGHT_EVENT *table = NULL;
    uint32 group_index = body->action.group_idx;
    uint32 base;
    uint32 current;
    uint32 count;
    uint32 index;
    int active = 1;
    FUNCTION_MARKER(0x800C258C, "RASHCDG.BIN");
    if (body->action_flags & 2)
        return 0;
    base = body->action_base;
    current = body->action_ticks + cur_session->animation_ticks;
    body->action_ticks = current;
    if (body->action.event_step < body->action.queue_step)
        body->action.event_step = body->action.queue_step;
    {
        FIGHT_GROUP_HEADER header;
        uint32 field_offset = FIGHT_RECORD_BYTES * group_index + (uint32)offsetof(FIGHT_GROUP_HEADER, event_count);
        XASSERT(fight_data.file && field_offset <= fight_data.file_bytes && sizeof(header.event_count) <= fight_data.file_bytes - field_offset);

        memcpy(&header.event_count, fight_data.file + field_offset, sizeof(header.event_count));
        count = header.event_count;
    }
    if (count)
    {
        XASSERT(group_index < FIGHT_GROUP_COUNT);

        const FIGHT_GROUP *group = fight_data.groups + group_index;
        XASSERT(group->events);

        table = group->events;
    }
    for (index = 0; active && index < count; ++index)
    {
        const FIGHT_EVENT *entry = table + index;
        uint32 command = entry->command;
        uint32 channel = command >> 8 & 0x3F;
        sint32 event_time = entry->end_ticks - base;
        int condition = 0;
        uint8 marks = body->event_marks;
        uint32 kind = ((uint8)entry->command) >> 4;
        if (body->action.event_step < channel)
        {
            XASSERT(channel <= BODY_ACTION_QUEUE_COUNT);
        }
        if (body->action.event_step < channel && body->action_queue[-1 + channel] == (command >> 14 & 0x3F) && ((sint32)current) >= ((sint32)(entry->start_ticks - base)))
            condition = ((sint32)current) < event_time;
        if (kind == 0)
        {
            if (condition && rider_input_chord_recent_release(input, command & 15))
                activate_fight_event(body, entry, command, index);
            else if (!(marks & 1u << (index & 31)) && (body->action.event_step >= channel || event_time < ((sint32)current)))
                mark_fight_event(body, index);
        }
        else if (kind == 1 || kind == 2)
        {
            if (condition && rider_input_primary_released(input, command & 15))
                activate_fight_event(body, entry, command, index);
            else if (condition && rider_input_primary_held(input, command & 15))
            {
                XASSERT(channel < BODY_ACTION_QUEUE_COUNT);

                body->action_queue[channel] = ((uint8)(command >> 26));
            }
            else if (!(marks & 1u << (index & 31)) && (body->action.event_step >= channel || event_time < ((sint32)current)))
                mark_fight_event(body, index);
        }
        else if (kind == 3)
        {
            if (!(marks & 1u << (index & 31)))
            {
                if (!rider_input_primary_held(input, command & 15))
                    activate_fight_event(body, entry, command, index);
                active = 0;
            }
        }
        else if (kind == 4 && !(marks & 1u << (index & 31)) && body->action.event_step < channel && body->action_queue[-1 + channel] == (command >> 14 & 0x3F))
        {
            activate_fight_event(body, entry, command, index);
            base = body->action_base;
        }
    }

    return 0;
}

static uint32 update_lean_animation(RIDER_BODY_STATE *body_state)
{
    RIDER_ACTOR *mount = body_state->rider;
    XASSERT(mount);

    ANIMATION_INSTANCE *animation = body_state->animation_instance;
    sint32 steer_blend = mount->dynamics.steer_blend;
    sint32 steer_weight = (steer_blend < 0) ? ((sint32)(0 - ((uint32)steer_blend))) : steer_blend;
    ANIMATION_COMMAND *command = animation->commands + animation->command_index;
    ANIMATION_RESOURCE *clip_resource = animation_resource_require(animation->resource);
    const ANIMATION_CLIP *clip = animation_resource_clip(clip_resource, command[0].clip);
    uint32 last_frame = (sint16)(clip->frame_count - 1);
    uint32 mirrored = body_state->action_flags >> 5 & 1;
    uint32 reverse = 0;
    sint32 frame_limit = last_frame << 16;

    FUNCTION_MARKER(0x800C3950, "RASHCDG.BIN");
    if (mirrored)
    {
        if (((sint32)body_state->model.scale) <= 0xFFFF && steer_blend < 0)
            frame_limit = 229376;
        if (!steer_weight)
        {
            RIDER_ACTOR *paired = mount->motion.paired_rider;
            XASSERT(paired);

            if (!(paired->motion.state_flags & 2))
            {
                steer_weight = paired->dynamics.steer_blend;
                steer_blend = (((sint32)((uint32)mount->dynamics.bank_angle)) < 0) ? (0u - steer_weight) : steer_weight;
                frame_limit = (steer_blend > 0) ? 0x40000 : 98304;
            }
        }
    }
    else if (((sint32)((uint32)mount->dynamics.bank_angle)) > 0)
    {
        reverse = 1;
        if (mount->motion.paired_rider && mount->list_node.next)
            frame_limit = 327680;
    }
    {
        if ((sint32)(cur_session->race_ticks - body_state->action_selection_ticks) >= 301)
        {
            sint32 speed_units = mount->motion.spatial.speed >> 16;
            sint32 effect_duration = (speed_units < 0) ? 150 : (150 - speed_units);
            if (effect_duration < 0)
                effect_duration = 0;
            if (steer_weight > 58982)
            {
                body_state->action_selection_ticks = cur_session->race_ticks;
                effect_spawn(&body_state->model, (((sint32)((uint32)mount->dynamics.bank_angle)) > 0) ? 15 : 12, effect_duration, 3, 2);
            }
        }
    }
    uint32 action_id = (uint16)body_state->action_selection;
    uint32 action_kind = animation_action_kind(action_id);
    if (steer_weight)
    {
        uint32 change_action;
        if (mirrored)
            change_action = !(steer_blend > 0 && (action_id == 75 || action_id == 82) || steer_blend < 0 && (action_id == 74 || action_id == 81));
        else
            change_action = action_kind != 2;
        if (change_action)
        {
            body_state->flags = ((action_kind == 2) ? (body_state->flags & 0xFFBFFFFF) : (body_state->flags | 0x400000));
            if (mirrored)
                action_id = (action_id == 79) ? ((steer_blend > 0) ? 82 : 81) : ((steer_blend > 0) ? 75 : 74);
            else
                action_id = (mount->motion.descriptor.state.geometry_kind >= 9) ? ((action_id == 13) ? 20 : 18) : 19;
            body_state->action_selection = body_state->action_selection & 0xFFFF0000 | (uint16)action_id;
            animation = body_state->animation_instance;
            XASSERT(animation);
            animation_instance_play_loop(animation, animation_action_at(action_id)->clip_idx, reverse, 0, animation_event_lookup(18));
            if (body_state->transition_count)
                body_state->transition_count = (uint16)0;
        }
        {
            sint32 weighted_frame = steer_weight * last_frame;
            sint32 target_frame = (weighted_frame < frame_limit) ? weighted_frame : frame_limit;
            uint32 flags = body_state->flags;
            animation = body_state->animation_instance;
            XASSERT(animation);
            command = animation->commands + animation->command_index;
            command[0].flags = (uint8)reverse;
            if (flags & 0x400000)
            {
                sint32 fraction_numerator = animation->clock.fraction << 16;
                uint32 current_frame = (animation->clock.frame << 16) + (animation->clock.period ? (sint32)((sint64)fraction_numerator / (sint32)animation->clock.period) : (fraction_numerator < 0 ? 1 : -1));
                sint32 frame_delta = target_frame - current_frame;
                if (frame_delta > 0x20000)
                    target_frame = current_frame + 0x20000;
                else if (frame_delta < -0x20000)
                    target_frame = current_frame - 0x20000;
                else
                    body_state->flags = flags & 0xFFBFFFFF;
            }
            animation->flags |= 8;
            animation->clock.frame = target_frame >> 16;
            animation->clock.fraction = (sint32)(animation->clock.period * (target_frame - (animation->clock.frame << 16))) >> 16;
            animation->clock.remainder = 0;
        }
        return 1;
    }
    if (action_kind == 2)
    {
        uint32 next_action_id;
        uint32 action_mode = 0;
        switch (action_id)
        {
            case 18:

            case 19:
                next_action_id = 11;
                break;

            case 20:
                next_action_id = 13;
                action_mode = 1;
                break;

            case 74:

            case 75:
                next_action_id = 77;
                break;

            case 81:

            case 82:
                next_action_id = 79;
                action_mode = 1;
                break;

            default:
                return 0;
        }

        return actor_play_action(next_action_id, &body_state->model, action_mode) & 0xFF;
    }
    return 0;
}

static void cross_signed_short(const sint16 diagonal[3], const sint16 direction[3], sint16 output[3]);
static uint32 pose_action_38(RIDER_BODY_STATE *body_state);
static void pose_read_timing(const RIDER_BODY_STATE *body_state, sint32 *last_frame_ret, sint32 *frame_phase_ret);
static void place_from_axes(RIDER_BODY_STATE *body_state, const sint32 origin[3], const sint16 lateral_axis[3], const sint16 vertical_axis[3], const sint16 forward_axis[3], const VEC3 *pose_offset);
static sint32 inverse_vector_len(sint32 magnitude);
static void pose_action_42_91(RIDER_BODY_STATE *body_state, uint32 *height_ret);
static void pose_action_40_88(RIDER_BODY_STATE *body_state);
static void pose_action_39_89(RIDER_BODY_STATE *body_state, uint32 *height_ret);
static void pose_default(RIDER_BODY_STATE *body_state, uint32 *height_ret);
static void copy_vector16(sint16 output[3], const sint16 input[3]);
static void negate_vector16(sint16 vector[3]);
static void select_launch_dir(RIDER_BODY_STATE *actor, const RIDER_ACTOR *rider);
static void tilt_launch_dir(RIDER_BODY_STATE *actor);
static void mark_player_event(const RIDER_BODY_STATE *actor, const RIDER_ACTOR *rider, uint32 require_flag);
static void rotate_launch(RIDER_BODY_STATE *body, sint32 angle, uint32 second_plane);
static void send_body_event(RIDER_ACTOR *primary_rider, uint16 type, uint32 mode);
static uint32 step_detached(RIDER_BODY_STATE *body_state, sint32 delta);

static void cross_signed_short(const sint16 diagonal[3], const sint16 direction[3], sint16 output[3])
{
    sint64 cross[3];
    uint32 index;
    cross[0] = direction[2] * diagonal[1] - direction[1] * diagonal[2];
    cross[1] = direction[0] * diagonal[2] - direction[2] * diagonal[0];
    cross[2] = direction[1] * diagonal[0] - direction[0] * diagonal[1];
    for (index = 0; index < 3; ++index)
    {
        sint64 cross_component = cross[index] / 4096 - (cross[index] < 0 && cross[index] % 4096 != 0);
        if (cross_component > 32767)
            cross_component = 32767;
        if (cross_component < -32768)
            cross_component = -32768;
        output[index] = (sint16)cross_component;
    }
}

uint32 rider_body_select_combat_response(RIDER_BODY_STATE *attacker_body, const RIDER_BODY_STATE *defender_body, uint32 use_contact_response, uint32 *hit_power_out)
{
    uint32 fight_group_idx = attacker_body->action.group_idx;
    XASSERT(attacker_body->action.queue_step < BODY_ACTION_QUEUE_COUNT);

    uint32 move_idx = attacker_body->action_queue[0 + attacker_body->action.queue_step];
    FIGHT_MOVE move;
    XASSERT(fight_group_idx < FIGHT_GROUP_COUNT);

    const FIGHT_GROUP *group = fight_data.groups + fight_group_idx;
    uint32 response_action;
    FUNCTION_MARKER(0x800BF860, "RASHCDG.BIN");
    if (use_contact_response)
    {
        {
            uint32 field_offset = FIGHT_RECORD_BYTES * move_idx + (uint32)offsetof(FIGHT_MOVE, hit_power);
            XASSERT(group->moves && field_offset <= group->move_bytes && sizeof(move.hit_power) <= group->move_bytes - field_offset);

            memcpy(&move.hit_power, group->moves + field_offset, sizeof(move.hit_power));
        }
        *hit_power_out = move.hit_power;
        {
            uint32 field_offset = FIGHT_RECORD_BYTES * move_idx + (uint32)offsetof(FIGHT_MOVE, response[0]);
            XASSERT(group->moves && field_offset <= group->move_bytes && sizeof(move.response[0]) <= group->move_bytes - field_offset);

            memcpy(&move.response[0], group->moves + field_offset, sizeof(move.response[0]));
        }
        response_action = move.response[0];
    }
    else
    {
        {
            uint32 field_offset = FIGHT_RECORD_BYTES * move_idx + (uint32)offsetof(FIGHT_MOVE, response[1]);
            XASSERT(group->moves && field_offset <= group->move_bytes && sizeof(move.response[1]) <= group->move_bytes - field_offset);

            memcpy(&move.response[1], group->moves + field_offset, sizeof(move.response[1]));
        }
        response_action = move.response[1];
    }
    XASSERT(defender_body);

    if (defender_body->action_flags & 0x20)
    {
        switch (response_action)
        {
            case 30:

            case 35:
                response_action = 83;
                break;

            case 31:

            case 32:
                response_action = 85;
                break;

            case 33:
                response_action = 86;
                break;

            case 34:
                response_action = 84;
                break;

            default:
                response_action = 87;
                break;
        }
    }
    return response_action;
}

void rider_body_clear_action_tail(RIDER_BODY_STATE *body_state)
{
    uint32 index = body_state->action.queue_step + 1;
    FUNCTION_MARKER(0x800C2030, "RASHCDG.BIN");
    body_state->action_flags = (uint8)(body_state->action_flags | 2);
    while (index < BODY_ACTION_QUEUE_COUNT)
    {
        body_state->action_queue[index] = (uint8)63;
        ++index;
    }
}

uint32 rider_body_can_transfer_item(RIDER_BODY_STATE *body_state, uint8 event)
{
    uint32 state_index = body_state->action.queue_step;
    XASSERT(state_index < BODY_ACTION_QUEUE_COUNT);

    uint32 state = body_state->action_queue[state_index];
    ANIMATION_INSTANCE *context;
    sint32 frame;
    sint32 boundary;
    FUNCTION_MARKER(0x800C2E9C, "RASHCDG.BIN");
    if (body_state->action.group_idx || ((sint8)state) != 1)
        return 0;
    context = body_state->animation_instance;
    frame = context->clock.frame << 2;
    {
        uint32 selector = context->commands[context->command_index].clip;
        ANIMATION_RESOURCE *table = animation_resource_require(context->resource);
        boundary = (sint16)(animation_resource_clip(table, selector)->frame_count - 1);
    }
    if (boundary < frame && frame < 3 * boundary && (!(body_state->action_flags & 0x20) || !event || event == 2 || event == 6 || event == 7))
        return 1;
    return 0;
}

void rider_body_update_basis_response(RIDER_BODY_STATE *body, const ACTOR_DIRECTION *recovery_axis, const ACTOR_DIRECTION *recovery_dir, uint32 delta)
{
    sint32 scaled_angle = basis_vector_angle((body->spatial.collision.basis.values + 6), recovery_axis->values, recovery_dir->values) * 25736u;
    sint32 turn_angle = scaled_angle >> 8;
    sint32 angle_threshold = (sint32)fixed_mul(0x40000, delta);
    FUNCTION_MARKER(0x80099710, "RASHCDG.BIN");
    if (angle_threshold < 3431)
        angle_threshold = 3431;
    if (((uint32)((sint32)(turn_angle < 0 ? (0 - ((uint32)turn_angle)) : (uint32)turn_angle))) < (uint32)angle_threshold)
    {
        rider_enter_wait(body->rider);
        return;
    }
    if (body->recovery.response.target_offset > 0)
    {
        if (turn_angle < 0)
            turn_angle += 0x6487Eu;
        body->spatial.motion_response.state.accumulator = -262144;
    }
    else
    {
        if (turn_angle < 0)
            turn_angle = -turn_angle;
        else
            turn_angle = 0x6487E - turn_angle;
        body->spatial.motion_response.state.accumulator = 0x40000;
    }
    if (!body->spatial.speed)
    {
        sint32 delta = body->recovery.correction.start_offset - (uint32)body->recovery.response.target_offset;
        uint32 correction_rate = fixed_unsigned_ratio((delta > 0 ? (uint32)delta : (uint32)-delta), (turn_angle > 0 ? (uint32)turn_angle : (uint32)-turn_angle));
        if (delta > 0 && turn_angle <= 0 || delta <= 0 && turn_angle > 0)
            correction_rate = 0 - correction_rate;
        body->recovery.correction.rate = correction_rate;
        body->spatial.speed = 0x80000;
    }
    uint32 correction_offset = (uint32)fixed_mul(body->recovery.correction.rate, turn_angle);
    body->spatial.motion_response.state.parameter = body->recovery.response.target_offset + correction_offset;
}

uint32 rider_body_update_recovery_pos(RIDER_BODY_STATE *body, const ACTOR_DIRECTION *recovery_axis, const ACTOR_DIRECTION *recovery_dir, uint32 distance_sq, uint32 use_fixed_response)
{
    sint32 alignment = vector3_dot(body->spatial.collision.basis.values, recovery_axis->values);
    VEC3 origin_delta;
    sint32 inv_alignment;
    sint32 direction_projection;
    sint32 forward_projection;
    sint32 lateral_correction;
    sint32 forward_correction;
    FUNCTION_MARKER(0x80098F2C, "RASHCDG.BIN");
    origin_delta.x = body->spatial.position.x - body->recovery.anchor.x;
    origin_delta.y = body->spatial.position.y - body->recovery.anchor.y;
    origin_delta.z = body->spatial.position.z - body->recovery.anchor.z;
    if (alignment < 655)
    {
        if (alignment > 0)
            alignment = 655;
        else if (alignment >= -654)
            alignment = -655;
    }
    if (alignment >= 0)
        inv_alignment = 0x80000000 / (alignment >> 1);
    else
        inv_alignment = 0u - 0x80000000 / ((uint32)-alignment >> 1);
    direction_projection = ((sint32)(((sint64)origin_delta.x * (recovery_axis->x * 16)) >> 16));
    direction_projection += (uint32)((sint32)(((sint64)origin_delta.y * (recovery_axis->y * 16)) >> 16));
    direction_projection += (uint32)((sint32)(((sint64)origin_delta.z * (recovery_axis->z * 16)) >> 16));
    lateral_correction = (uint32)fixed_mul(direction_projection, inv_alignment);
    body->recovery.correction.start_offset = lateral_correction;
    forward_projection = ((sint32)(((sint64)origin_delta.x * (body->spatial.collision.basis.values[6] * 16)) >> 16));
    forward_projection += (uint32)((sint32)(((sint64)origin_delta.y * (body->spatial.collision.basis.values[7] * 16)) >> 16));
    forward_projection += (uint32)((sint32)(((sint64)origin_delta.z * (body->spatial.collision.basis.values[8] * 16)) >> 16));
    forward_correction = (uint32)fixed_mul(forward_projection, inv_alignment);
    body->recovery.response.target_offset = forward_correction;
    if ((lateral_correction ^ forward_correction) < 0)
    {
        body->flags = body->flags | ((inv_alignment >= 0) ? 0x500 : 0x300);
        uint32 response_parameter = use_fixed_response ? 0x7FFF0000 : fixed_sqrt12(distance_sq) << 2;
        body->spatial.motion_response.state.parameter = response_parameter;
        return response_parameter;
    }
    vector3_add_scaled(&body->recovery.anchor.values[0], recovery_dir->values, 0 - ((uint32)forward_correction), body->spatial.movement.values);
    body->spatial.speed = 0;
    uint32 response_flags = body->flags & 0xFFFFFFE7 | 0x10;
    body->flags = response_flags;
    return response_flags;
}

uint32 rider_body_prepare_recovery_axes(RIDER_BODY_STATE *body, RIDER_ACTOR *rider, ACTOR_DIRECTION *recovery_axis, ACTOR_DIRECTION *recovery_dir)
{
    sint32 steer_angle = rider->dynamics.steer_angle;
    uint32 index;
    uint32 scale = 0x10000;
    FUNCTION_MARKER(0x80098A50, "RASHCDG.BIN");
    if ((steer_angle < 0 ? (0 - ((uint32)steer_angle)) : (uint32)steer_angle) == 102943)
    {
        for (index = 0; index < 3; ++index)
        {
            recovery_axis->values[index] = rider->motion.spatial.world_basis.values[3 + index];
            recovery_dir->values[index] = rider->motion.spatial.world_basis.values[6 + index];
        }
    }
    else
    {
        for (index = 0; index < 3; ++index)
        {
            uint16 axis = rider->motion.spatial.collision.basis.values[index];
            if (steer_angle > 0)
                axis = (uint16)-axis;
            recovery_axis->values[index] = axis;
            recovery_dir->values[index] = rider->motion.spatial.collision.basis.values[6 + index];
        }
    }
    vector3_add_scaled(rider->motion.spatial.collision.origin.values, recovery_axis->values, 0xFFFEE000, &body->recovery.anchor.values[0]);
    vector3_add_scaled(&body->recovery.anchor.values[0], recovery_dir->values, 0xFFFFF7FD, &body->recovery.anchor.values[0]);
    if (steer_angle < 0)
    {
        recovery_dir->x = ((uint16)-recovery_dir->x);
        recovery_dir->y = ((uint16)-recovery_dir->y);
        recovery_dir->z = ((uint16)-recovery_dir->z);
    }
    if (body->flags & 0x18)
        return 1;
    if (!body->spatial.speed)
    {
        sint32 dx = body->spatial.position.x - body->recovery.anchor.x;
        sint32 dz = body->spatial.position.z - body->recovery.anchor.z;
        sint32 sign_x = dx >> 31;
        sint32 sign_z = dz >> 31;
        sint32 sx = (dx >> 16) + sign_x ^ sign_x;
        sint32 sz = (dz >> 16) + sign_z ^ sign_z;
        sint32 maximum = sx > sz ? sx : sz;
        sint32 minimum = sx > sz ? sz : sx;
        sint32 mixed = minimum + (minimum >> 1);
        if (maximum - (maximum >> 5) - (maximum >> 7) + (mixed >> 2) + (mixed >> 6) < 6)
        {
            VEC3 anchor_delta;
            anchor_delta.x = dx;
            anchor_delta.y = body->spatial.position.y - body->recovery.anchor.y;
            anchor_delta.z = dz;
            scale = vector3_length(anchor_delta.values) >> 1;
            if (scale > 0x10000)
                scale = 0x10000;
            if (scale < 0x1999)
            {
                rider_enter_wait(rider);
                return 0;
            }
        }
    }
    if (!(body->flags & 0x800))
    {
        VEC3 approach_delta;
        ACTOR_DIRECTION approach_dir;
        ACTOR_ORIENTATION matrix;
        ACTOR_DIRECTION rotated_dir;
        sint32 side = ((sint32)fixed_mul((uint32)(((sint16)recovery_axis->z) << 4), body->spatial.position.x - body->recovery.anchor.x)) - ((sint32)fixed_mul((uint32)(((sint16)recovery_axis->x) << 4), body->spatial.position.z - body->recovery.anchor.z));
        uint32 valid = 1;
        uint32 length;
        uint32 reciprocal;
        const ACTOR_DIRECTION *anchor_dir = &approach_dir;
        vector3_add_scaled(&body->recovery.anchor.values[0], recovery_dir->values, side > 0 ? scale : 0 - scale, body->spatial.movement.values);
        approach_delta.x = body->spatial.position.x - body->spatial.movement.x;
        approach_delta.y = body->spatial.position.y - body->spatial.movement.y;
        approach_delta.z = body->spatial.position.z - body->spatial.movement.z;
        while ((approach_delta.x < 0 ? (0 - ((uint32)approach_delta.x)) : (uint32)approach_delta.x) > 0x5A8000 || (approach_delta.y < 0 ? (0 - ((uint32)approach_delta.y)) : (uint32)approach_delta.y) > 0x5A8000 || (approach_delta.z < 0 ? (0 - ((uint32)approach_delta.z)) : (uint32)approach_delta.z) > 0x5A8000)
        {
            valid = 0;
            for (index = 0; index < 3; ++index)
            {
                approach_delta.values[index] >>= 1;
            }
        }
        length = vector3_length(approach_delta.values);
        if (length < 655)
            length = 655;
        reciprocal = 0x80000000 / (length >> 1);
        vector3_scale_to_short(reciprocal, approach_delta.values, approach_dir.values);
        if (valid)
        {
            uint32 ratio = (uint32)fixed_mul(scale, reciprocal);
            uint32 angle;
            if (ratio > 0x10000)
                ratio = 0x10000;
            angle = fixed_asin_angle(ratio);
            {
                const ACTOR_DIRECTION rotation_axis = {
                    .values = {((uint16)rider->motion.spatial.collision.basis.values[3]), ((uint16)rider->motion.spatial.collision.basis.values[4]), ((uint16)rider->motion.spatial.collision.basis.values[5])}
                };
                ACTOR_ORIENTATION rotation;
                uint32 rotation_index;
                matrix_from_axis_angle(rotation_axis.values, side < 0 ? angle - 1024 : 1024 - angle, rotation.values);
                for (rotation_index = 0; rotation_index < 9; ++rotation_index)
                {
                    matrix.values[rotation_index] = rotation.values[rotation_index];
                }
            }
            vector3_rotate_short(approach_dir.values, matrix.values, rotated_dir.values);
            anchor_dir = &rotated_dir;
        }
        vector3_add_scaled(body->spatial.movement.values, anchor_dir->values, scale, &body->recovery.anchor.values[0]);
    }
    return 1;
}

uint32 rider_body_update_recovery_approach(RIDER_BODY_STATE *body, RIDER_ACTOR *rider, VEC3 *anchor_delta, uint32 distance_sq, uint32 use_fixed_response, uint32 delta)
{
    uint32 response_distance;
    uint32 measured_distance;
    uint32 reached_anchor;
    uint32 response_flags;
    FUNCTION_MARKER(0x8009989C, "RASHCDG.BIN");
    if (use_fixed_response)
    {
        while ((anchor_delta->x < 0 ? (0 - ((uint32)anchor_delta->x)) : (uint32)anchor_delta->x) > 0x5A8000 || (anchor_delta->y < 0 ? (0 - ((uint32)anchor_delta->y)) : (uint32)anchor_delta->y) > 0x5A8000 || (anchor_delta->z < 0 ? (0 - ((uint32)anchor_delta->z)) : (uint32)anchor_delta->z) > 0x5A8000)
        {
            anchor_delta->x >>= 1;
            anchor_delta->y >>= 1;
            anchor_delta->z >>= 1;
        }

        measured_distance = vector3_length(anchor_delta->values);
        response_distance = 0x7FFF0000;
    }
    else
    {
        response_distance = fixed_sqrt12(distance_sq) << 2;
        measured_distance = response_distance;
    }
    body->spatial.motion_response.state.parameter = response_distance;
    if (!(response_distance < 655 || body->spatial.speed && response_distance <= 0x7FFF))
    {
        ACTOR_DIRECTION target_dir;
        ACTOR_DIRECTION up_dir;
        ACTOR_DIRECTION lateral_dir;
        ACTOR_DIRECTION forward_dir;
        uint32 index;
        sint32 turn_angle;
        uint32 max_turn;
        vector3_scale_to_short(0x80000000 / (measured_distance >> 1), anchor_delta->values, target_dir.values);
        for (index = 0; index < 3; ++index)
        {
            up_dir.values[index] = body->spatial.collision.basis.values[3 + index];
        }

        cross_signed_short(up_dir.values, target_dir.values, lateral_dir.values);
        if (!vector3_normalize(lateral_dir.values))
        {
            for (index = 0; index < 3; ++index)
            {
                lateral_dir.values[index] = body->spatial.collision.basis.values[6 + index];
            }
        }
        for (index = 0; index < 3; ++index)
        {
            up_dir.values[index] = body->spatial.collision.basis.values[3 + index];
        }

        cross_signed_short(lateral_dir.values, up_dir.values, forward_dir.values);
        turn_angle = basis_vector_angle(forward_dir.values, (body->spatial.collision.basis.values + 6), body->spatial.collision.basis.values);
        sint32 angular_step = (sint32)fixed_mul(body->spatial.motion_response.state.accumulator, delta);
        max_turn = angular_step < 0 ? (0 - ((uint32)angular_step)) : (uint32)angular_step;
        if (max_turn < 3431)
            max_turn = 3431;
        if (((uint32)((((uint64)25736) * ((uint32)((sint32)(turn_angle < 0 ? (0 - ((uint32)turn_angle)) : (uint32)turn_angle)))) >> 8)) >= max_turn)
        {
            response_flags = body->flags | ((turn_angle >= 0) ? 0x500 : 0x300);
            body->flags = response_flags;
            return response_flags;
        }
        for (index = 0; index < 3; ++index)
        {
            body->spatial.collision.basis.values[6 + index] = forward_dir.values[index];
            body->spatial.collision.basis.values[index] = lateral_dir.values[index];
        }
    }
    body->spatial.motion_response.state.accumulator = 0;
    if (response_distance < 0x3333)
    {
        reached_anchor = 1;
    }
    else
    {
        sint64 dot = 0;
        uint32 index;
        for (index = 0; index < 3; ++index)
        {
            dot += ((sint64)anchor_delta->values[index]) * (((sint16)body->spatial.collision.basis.values[6 + index]) << 4);
        }

        reached_anchor = dot < 0;
    }
    if (reached_anchor)
    {
        uint32 index;
        for (index = 0; index < 3; ++index)
        {
            body->spatial.position.values[index] = body->recovery.anchor.values[4 * index / 4];
            body->spatial.direction.values[index] = body->spatial.collision.basis.values[6 + index];
        }

        body->flags |= 8;
        rider->motion.speed = 0;
        rider->motion.spatial.speed = 0;
    }
    response_flags = body->flags & 0xFFFFFE7F | 0x100;
    body->flags = response_flags;
    return response_flags;
}

uint32 rider_body_reset_pos(RIDER_ACTOR *rider, RIDER_BODY_STATE *body_state)
{
    const ROAD_PIECE *track = body_state->spatial.route.state.piece_ref;
    uint32 scale = body_state->spatial.collision.half_width + 2 * rider->motion.spatial.collision.half_width;
    uint32 index;
    rider->motion.spatial.speed = 0;
    body_state->spatial.speed = 0;
    body_state->spatial.motion_response.state.accumulator = 0;
    body_state->spatial.route.state.progress = 0;
    body_state->spatial.route.state.lateral = scale;
    XASSERT(track);

    vector3_add_scaled(track->origin.values, track->normal, scale, body_state->spatial.position.values);
    body_state->spatial.collision.origin.y = 0;
    for (index = 0; index < 3; ++index)
    {
        body_state->spatial.collision.basis.values[3 + index] = (uint16)-track->side_axis[index];
        body_state->spatial.collision.basis.values[index] = track->tangent[index];
        body_state->spatial.collision.basis.values[6 + index] = (uint16)-track->normal[index];
        body_state->spatial.world_basis.values[index] = body_state->spatial.collision.basis.values[3 + index];
        body_state->spatial.world_basis.values[3 + index] = body_state->spatial.collision.basis.values[index];
        body_state->spatial.world_basis.values[6 + index] = body_state->spatial.collision.basis.values[6 + index];
        body_state->spatial.direction.values[index] = body_state->spatial.collision.basis.values[6 + index];
    }
    body_state->spatial.movement.x = 0;
    body_state->spatial.movement.y = 0;
    body_state->spatial.movement.z = 0;
    road_sync_intersection(&body_state->spatial, &body_state->descriptor, 1, NULL);
    {
        const sint16 route_direction[3] = {((uint16)body_state->spatial.direction.x), ((uint16)body_state->spatial.direction.y), ((uint16)body_state->spatial.direction.z)};
        const ROAD_ROUTE route_record = body_state->spatial.route;
        ROAD_POSITION updated_position = body_state->spatial.road_position;
        road_route_update_position(route_direction, &route_record, &updated_position);
        body_state->spatial.road_position = updated_position;
    }
    body_state->spatial.surface_contact.state.band.kind = ((uint16)4);
    body_state->spatial.surface_contact.state.band.material = ((uint16)1);
    body_state->spatial.surface_contact.state.flags &= 0xFFFFFFFE;
    return road_update_environment_flags(&body_state->model.flags, &body_state->descriptor, &body_state->spatial, &body_state->model);
}

static uint32 pose_action_38(RIDER_BODY_STATE *body_state)
{
    XASSERT(body_state);

    FUNCTION_MARKER(0x8008EE60, "RASHCDG.BIN");
    ANIMATION_INSTANCE *config = body_state->animation_instance;
    RIDER_ACTOR *mount = body_state->rider;
    XASSERT(mount);

    ANIMATION_COMMAND *record = config->commands + config->command_index;
    ANIMATION_RESOURCE *table = animation_resource_require(config->resource);
    const ANIMATION_CLIP *item = animation_resource_clip(table, record[0].clip);
    sint32 fraction_numerator = config->clock.fraction << 16;
    sint32 longitudinal = ((sint32)fixed_mul(-71683, (config->clock.frame << 16) + (config->clock.period ? (sint32)((sint64)fraction_numerator / (sint32)config->clock.period) : (fraction_numerator < 0 ? 1 : -1)))) / ((sint16)(item->frame_count - 1));
    uint32 axis;
    uint32 i;
    for (axis = 0; axis < 3; ++axis)
    {
        uint32 position = mount->motion.spatial.position.values[axis];
        position += (uint32)fixed_mul(32768, mount->motion.spatial.world_basis.values[2 * axis / 2] * 16);
        position += (uint32)fixed_mul(-60417, mount->motion.spatial.world_basis.values[(6 + 2 * axis) / 2] * 16);
        position += (uint32)fixed_mul(longitudinal, mount->motion.spatial.world_basis.values[(12 + 2 * axis) / 2] * 16);
        body_state->spatial.position.values[4 * axis / 4] = position;
    }

    for (i = 0; i < 9; ++i)
    {
        body_state->spatial.world_basis.values[2 * i / 2] = mount->motion.spatial.world_basis.values[2 * i / 2];
    }

    for (i = 0; i < 3; ++i)
    {
        body_state->spatial.direction.values[2 * i / 2] = mount->motion.spatial.direction.values[2 * i / 2];
    }

    i = mount->motion.spatial.speed;
    if (((sint32)i) <= 327679)
        i = 327680;
    body_state->spatial.speed = i;
    return i;
}

static void pose_read_timing(const RIDER_BODY_STATE *body_state, sint32 *last_frame_ret, sint32 *frame_phase_ret)
{
    XASSERT(body_state);

    ANIMATION_INSTANCE *animation = body_state->animation_instance;
    const ANIMATION_COMMAND *command = animation->commands + animation->command_index;
    ANIMATION_RESOURCE *resource = animation_resource_require(animation->resource);
    const ANIMATION_CLIP *clip = animation_resource_clip(resource, command[0].clip);
    *last_frame_ret = (sint16)(clip->frame_count - 1);
    sint32 fraction_numerator = animation->clock.fraction << 16;
    sint32 frame_fraction = animation->clock.period ? (sint32)((sint64)fraction_numerator / (sint32)animation->clock.period) : (fraction_numerator < 0 ? 1 : -1);
    *frame_phase_ret = (animation->clock.frame << 16) + frame_fraction;
}

static void place_from_axes(RIDER_BODY_STATE *body_state, const sint32 origin[3], const sint16 lateral_axis[3], const sint16 vertical_axis[3], const sint16 forward_axis[3], const VEC3 *pose_offset)
{
    XASSERT(body_state);

    uint32 axis;
    for (axis = 0; axis < 3; ++axis)
    {
        uint32 position_component = origin[axis];
        position_component += (uint32)fixed_mul(pose_offset->x, lateral_axis[axis] * 16);
        position_component += (uint32)fixed_mul(pose_offset->y, vertical_axis[axis] * 16);
        position_component += (uint32)fixed_mul(pose_offset->z, forward_axis[axis] * 16);
        body_state->spatial.position.values[axis] = position_component;
    }
}

static sint32 inverse_vector_len(sint32 magnitude)
{
    uint32 absolute = magnitude < 0 ? 0 - (uint32)magnitude : (uint32)magnitude;
    sint32 scale = 0x80000000 / ((absolute >> 1) + ((sint32)(absolute - 2) >> 31));
    return magnitude < 0 ? -scale : scale;
}

static void pose_action_42_91(RIDER_BODY_STATE *body_state, uint32 *height_ret)
{
    XASSERT(body_state);

    FUNCTION_MARKER(0x8008E044, "RASHCDG.BIN");
    VEC3 launch_velocity;
    sint32 last_frame;
    sint32 frame_phase;
    uint32 mirrored = body_state->flags >> 27 & 1;
    RIDER_ACTOR *mount;
    VEC3 pose_offset;
    uint32 launch_speed;
    sint32 inv_launch_speed;
    uint32 i;
    pose_read_timing(body_state, &last_frame, &frame_phase);
    if (body_state->action_flags & 0x20)
    {
        pose_offset.x = -77594 - (mirrored ? 65536 : 0);
        pose_offset.y = -59814;
        pose_offset.z = -47874;
        mount = body_state->rider ? body_state->rider->motion.paired_rider : (NULL);
        XASSERT(mount);
    }
    else
    {
        mount = body_state->rider;
        XASSERT(mount);

        sint32 steer_phase = ((sint32)(652 * ((uint32)mount->dynamics.steer_angle))) >> 16;
        sint32 steer_angle = (steer_phase < 0 ? -steer_phase : steer_phase) & 0xFFF;
        pose_offset.x = -72862 - ((sint32)fixed_mul(65536 - ((sint16)rcos(steer_angle)) * 16, 117964));
        pose_offset.y = -70405;
        pose_offset.z = -18821;
    }
    pose_offset.x = ((sint32)fixed_mul(pose_offset.x, frame_phase)) / last_frame;
    if (mirrored)
        pose_offset.x = -pose_offset.x;
    place_from_axes(body_state, mount->motion.spatial.position.values, mount->motion.spatial.collision.basis.values, mount->motion.spatial.collision.basis.values + 3, mount->motion.spatial.world_basis.values + 6, &pose_offset);
    memory_copy_halfwords(3, (mount->motion.spatial.collision.basis.values + 3), (body_state->spatial.world_basis.values + 6));
    memory_copy_halfwords(3, mount->motion.spatial.collision.basis.values, (body_state->spatial.world_basis.values + 3));
    memory_copy_halfwords(3, (mount->motion.spatial.collision.basis.values + 6), body_state->spatial.world_basis.values);
    if (!mirrored)
    {
        for (i = 0; i < 3; ++i)
        {
            body_state->spatial.world_basis.values[(6 + 2 * i) / 2] = ((uint16)-body_state->spatial.world_basis.values[(6 + 2 * i) / 2]);
            body_state->spatial.world_basis.values[2 * i / 2] = ((uint16)-body_state->spatial.world_basis.values[2 * i / 2]);
        }
    }
    vector3_scale_short(((body_state->action_flags & 0x20) ? (-786432 + (mirrored ? 1572864 : 0)) : (-655360 + (mirrored ? 1310720 : 0))), mount->motion.spatial.collision.basis.values, launch_velocity.values);
    for (i = 0; i < 3; ++i)
    {
        launch_velocity.values[i] += (uint32)mount->motion.spatial.movement.values[4 * i / 4];
    }

    launch_speed = vector3_length(launch_velocity.values);
    body_state->spatial.speed = launch_speed;
    inv_launch_speed = inverse_vector_len(launch_speed);
    vector3_scale_to_short(inv_launch_speed, launch_velocity.values, body_state->spatial.direction.values);
    if (height_ret)
    {
        if (frame_phase < 19660)
        {
            *height_ret = body_state->spatial.collision.height;
            body_state->spatial.collision.height = ((sint32)body_state->spatial.collision.height) / 4;
        }
        else if (frame_phase <= 216267)
        {
            *height_ret = body_state->spatial.collision.height;
            body_state->spatial.collision.height = ((sint32)body_state->spatial.collision.height) / 3;
        }
    }
}

static void pose_action_40_88(RIDER_BODY_STATE *body_state)
{
    XASSERT(body_state);

    FUNCTION_MARKER(0x8008E50C, "RASHCDG.BIN");
    sint32 last_frame;
    sint32 frame_phase;
    RIDER_ACTOR *mount;
    const sint16 *basis;
    sint32 *origin;
    VEC3 pose_offset;
    uint32 i;
    sint32 speed;
    pose_read_timing(body_state, &last_frame, &frame_phase);
    if (body_state->action_flags & 0x20)
    {
        pose_offset.x = 36929;
        pose_offset.y = -135030;
        pose_offset.z = -21725;
        mount = body_state->rider ? body_state->rider->motion.paired_rider : (NULL);
        XASSERT(mount);
    }
    else
    {
        mount = body_state->rider;
        XASSERT(mount);

        pose_offset.x = -65;
        pose_offset.y = -121910;
        pose_offset.z = 4384;
    }
    basis = mount->motion.spatial.collision.basis.values;
    if (body_state->flags & 0x10000)
    {
        pose_offset.z = 0;
        pose_offset.y = -170393;
        origin = (mount->motion.mode_flags & 0x600) ? ((void *)mount->motion.spatial.position.values) : ((void *)mount->motion.spatial.collision.origin.values);
        memory_copy_halfwords(9, mount->motion.spatial.world_basis.values, body_state->spatial.world_basis.values);
    }
    else
    {
        basis = body_state->spatial.world_basis.values;
        origin = body_state->spatial.position.values;
        for (i = 0; i < 3; ++i)
        {
            origin[i] = mount->motion.spatial.collision.origin.values[4 * i / 4] + body_state->recovery.pose_offset.values[4 * i / 4];
        }

        pose_offset.y = ((sint32)fixed_mul(pose_offset.y + 42598, frame_phase)) / last_frame - 42598;
    }
    place_from_axes(body_state, origin, basis, basis + 3, basis + 6, &pose_offset);
    for (i = 0; i < 3; ++i)
    {
        body_state->spatial.direction.values[2 * i / 2] = ((uint16)-body_state->spatial.world_basis.values[(6 + 2 * i) / 2]);
    }

    speed = mount->motion.spatial.speed;
    if (speed <= 327679)
        speed = 327680;
    body_state->spatial.speed = speed;
}

static void pose_action_39_89(RIDER_BODY_STATE *body_state, uint32 *height_ret)
{
    XASSERT(body_state);

    FUNCTION_MARKER(0x8008E818, "RASHCDG.BIN");
    sint32 last_frame;
    sint32 frame_phase;
    RIDER_ACTOR *mount;
    VEC3 pose_offset;
    sint32 speed;
    uint32 i;
    pose_read_timing(body_state, &last_frame, &frame_phase);
    if (body_state->action_flags & 0x20)
    {
        pose_offset.x = 36536 + ((sint32)fixed_mul(23429 - 36536, frame_phase)) / last_frame;
        pose_offset.y = -65536 + ((sint32)fixed_mul(-90885 + 65536, frame_phase)) / last_frame;
        pose_offset.z = -51393;
        mount = body_state->rider ? body_state->rider->motion.paired_rider : (NULL);
        XASSERT(mount);
    }
    else
    {
        pose_offset.x = ((sint32)fixed_mul(-11396, frame_phase)) / last_frame;
        pose_offset.y = -49152 + ((sint32)fixed_mul(-71106 + 49152, frame_phase)) / last_frame;
        pose_offset.z = -18435;
        mount = body_state->rider;
        XASSERT(mount);
    }
    if (body_state->flags & 0x08000000)
        pose_offset.x = -pose_offset.x;
    place_from_axes(body_state, mount->motion.spatial.position.values, mount->motion.spatial.world_basis.values, mount->motion.spatial.world_basis.values + 3, mount->motion.spatial.world_basis.values + 6, &pose_offset);
    memory_copy_halfwords(3, (mount->motion.spatial.world_basis.values + 3), (body_state->spatial.world_basis.values + 6));
    memory_copy_halfwords(3, mount->motion.spatial.world_basis.values, body_state->spatial.world_basis.values);
    memory_copy_halfwords(3, (mount->motion.spatial.world_basis.values + 6), (body_state->spatial.world_basis.values + 3));
    for (i = 0; i < 3; ++i)
    {
        body_state->spatial.direction.values[2 * i / 2] = ((uint16)-body_state->spatial.world_basis.values[(6 + 2 * i) / 2]);
    }

    if (height_ret)
    {
        *height_ret = body_state->spatial.collision.height;
        body_state->spatial.collision.height = ((sint32)body_state->spatial.collision.height) / 2;
    }
    speed = mount->motion.spatial.speed;
    if (!(speed > 327679))
        speed = 327680;
    body_state->spatial.speed = speed;
}

static void pose_default(RIDER_BODY_STATE *body_state, uint32 *height_ret)
{
    XASSERT(body_state);

    FUNCTION_MARKER(0x8008EB88, "RASHCDG.BIN");
    sint32 last_frame;
    sint32 frame_phase;
    RIDER_ACTOR *mount;
    VEC3 pose_offset;
    uint32 speed;
    uint32 i;
    pose_read_timing(body_state, &last_frame, &frame_phase);
    if (body_state->action_flags & 0x20)
    {
        pose_offset.x = 36739;
        pose_offset.y = -72207 + ((sint32)fixed_mul(-85314 + 72207, frame_phase)) / last_frame;
        pose_offset.z = ((sint32)fixed_mul(-108678, frame_phase)) / last_frame;
        mount = body_state->rider ? body_state->rider->motion.paired_rider : (NULL);
        XASSERT(mount);
    }
    else
    {
        pose_offset.x = 1218;
        pose_offset.y = -52114 + ((sint32)fixed_mul(-65221 + 52114, frame_phase)) / last_frame;
        pose_offset.z = ((sint32)fixed_mul(-67718, frame_phase)) / last_frame;
        mount = body_state->rider;
        XASSERT(mount);
    }
    place_from_axes(body_state, mount->motion.spatial.position.values, mount->motion.spatial.world_basis.values, mount->motion.spatial.world_basis.values + 3, mount->motion.spatial.world_basis.values + 6, &pose_offset);
    memory_copy_halfwords(9, mount->motion.spatial.world_basis.values, body_state->spatial.world_basis.values);
    memory_copy_halfwords(3, (body_state->spatial.world_basis.values + 6), body_state->spatial.direction.values);
    speed = (uint32)mount->motion.spatial.speed - 327680;
    if (mount->motion.spatial.speed <= 327680)
    {
        for (i = 0; i < 3; ++i)
        {
            body_state->spatial.direction.values[2 * i / 2] = ((uint16)-body_state->spatial.direction.values[2 * i / 2]);
        }

        speed = 327680 - (uint32)mount->motion.spatial.speed;
    }
    body_state->spatial.speed = speed;
    if (height_ret)
    {
        *height_ret = body_state->spatial.collision.height;
        body_state->spatial.collision.height = ((sint32)body_state->spatial.collision.height) / 2;
    }
}

static void copy_vector16(sint16 output[3], const sint16 input[3])
{
    uint32 axis;
    for (axis = 0; axis < 3; ++axis)
    {
        output[axis] = input[axis];
    }
}

static void negate_vector16(sint16 vector[3])
{
    uint32 i;
    for (i = 0; i < 3; ++i)
    {
        sint16 component = vector[i];
        vector[i] = (uint16)-component;
    }
}

static void select_launch_dir(RIDER_BODY_STATE *actor, const RIDER_ACTOR *rider)
{
    const sint16 *source = (actor->flags & 0x200000) ? actor->spatial.movement.launch_dir.values : rider->motion.spatial.direction.values;
    copy_vector16(actor->spatial.direction.values, source);
}

static void tilt_launch_dir(RIDER_BODY_STATE *actor)
{
    sint32 x = (uint16)actor->spatial.direction.x;
    sint32 z = actor->spatial.direction.z;
    x += (357 * z) >> 12;
    actor->spatial.direction.x = (uint16)x;
    z -= (357 * (sint16)x) >> 12;
    actor->spatial.direction.z = (uint16)z;
}

static void mark_player_event(const RIDER_BODY_STATE *actor, const RIDER_ACTOR *rider, uint32 require_flag)
{
    uint32 player;
    uint32 bits;
    if (require_flag && !(rider->motion.mode_flags & require_flag))
        return;
    player = rider->motion.descriptor.state.tag;
    if (player >= cur_session->player_count)
        return;
    bits = (actor->flags & 0x10000) ? 0x0E000000 : 0x06000000;
    cameras[player].flags = cameras[player].flags | bits | 0x80;
}

static void rotate_launch(RIDER_BODY_STATE *body, sint32 angle, uint32 rotate_about_x)
{
    QUAT root_quat;
    QUAT rotated_quat;
    XASSERT(body);

    animation_instance_read_root_quat(body->animation_instance, &root_quat);
    /* Q14 half-angle factors */
    sint32 s = 4 * rsin(angle / 2 & 0xFFF);
    sint32 c = 4 * rcos(angle / 2 & 0xFFF);
    if (!rotate_about_x)
    {
        rotated_quat.x = (sint16)(((c * root_quat.x) >> 14) + ((s * root_quat.z) >> 14));
        rotated_quat.y = (sint16)(((c * root_quat.y) >> 14) + ((s * root_quat.w) >> 14));
        rotated_quat.z = (sint16)(((c * root_quat.z) >> 14) - ((s * root_quat.x) >> 14));
        rotated_quat.w = (sint16)(((c * root_quat.w) >> 14) - ((s * root_quat.y) >> 14));
    }
    else
    {
        rotated_quat.x = (sint16)(((c * root_quat.x) >> 14) + ((s * root_quat.w) >> 14));
        rotated_quat.y = (sint16)(((c * root_quat.y) >> 14) - ((s * root_quat.z) >> 14));
        rotated_quat.z = (sint16)(((c * root_quat.z) >> 14) + ((s * root_quat.y) >> 14));
        rotated_quat.w = (sint16)(((c * root_quat.w) >> 14) - ((s * root_quat.x) >> 14));
    }
    animation_instance_write_root_quat(body->animation_instance, &rotated_quat);
}

uint32 rider_body_resolve_launch(RIDER_BODY_STATE *actor_body)
{
    FUNCTION_MARKER(0x80091468, "RASHCDG.BIN");
    rider_body_require(actor_body);
    uint32 attached = actor_body->action_flags >> 5 & 1;
    RIDER_ACTOR *launch_rider = attached ? actor_body->rider->motion.paired_rider : actor_body->rider;
    uint32 mirrored;
    uint32 options = 1;
    uint32 duration = 10;
    uint32 event;
    sint32 root_y_rotation = 0;
    sint32 root_x_rotation = 0;
    uint32 launch_speed;
    if (attached)
        launch_rider->dynamics.effect_time = 0;
    actor_body->spatial.motion_response.state.accumulator = 0;
    actor_body->recovery.drag = environment_tuning.body_drag;
    mirrored = actor_body->flags >> 27 & 1;
    event = (uint16)actor_body->action_selection;
    switch (event)
    {
        case 38:
        {
            sint32 speed = actor_body->spatial.speed;
            actor_body->flags &= ~0x40000000;
            if (speed < 196608)
                speed = 196608;
            actor_body->spatial.speed = speed;
            event = speed > 1310720 ? 48 : 51;
            options = (actor_body->flags & 0x08000000) ? 387 : 131;
            pose_action_38(actor_body);
            select_launch_dir(actor_body, launch_rider);
            actor_body->spatial.speed = ((uint32)fixed_mul((event == 48 ? 55705 : 58982), launch_rider->motion.spatial.speed));
            vector3_scale_short(actor_body->spatial.speed, actor_body->spatial.direction.values, actor_body->spatial.movement.values);
            copy_vector16(actor_body->spatial.world_basis.values + 3, launch_rider->motion.spatial.collision.basis.values + 3);
            copy_vector16(actor_body->spatial.world_basis.values + 6, actor_body->spatial.direction.values);
            vector3_cross_short_saturated(actor_body->spatial.world_basis.values + 3, actor_body->spatial.world_basis.values + 6, actor_body->spatial.world_basis.values);
            if (!vector3_normalize(actor_body->spatial.world_basis.values))
                actor_reset_spatial_basis(&actor_body->spatial);
            actor_body->recovery.response.time_left = 196608;
            actor_body->spatial.collision.origin.y = 0;
            break;
        }
        case 39:
        case 89:
        {
            sint32 angle;
            options = (mirrored ? 0x100 : 0) | 1;
            event = 48;
            duration = attached ? 25 : 40;
            actor_body->flags |= 0x40000000;
            pose_action_39_89(actor_body, 0);
            copy_vector16(actor_body->spatial.world_basis.values, launch_rider->motion.spatial.world_basis.values + 6);
            copy_vector16(actor_body->spatial.world_basis.values + 6, launch_rider->motion.spatial.world_basis.values);
            copy_vector16(actor_body->spatial.world_basis.values + 3, launch_rider->motion.spatial.world_basis.values + 3);
            negate_vector16(actor_body->spatial.world_basis.values + (mirrored ? 0 : 6));
            root_y_rotation = 1024;
            if (launch_rider->motion.mode_flags & 0x140)
                launch_speed = 327680;
            else
                launch_speed = (uint32)fixed_mul(78643, launch_rider->motion.spatial.speed);
            actor_body->spatial.speed = launch_speed;
            select_launch_dir(actor_body, launch_rider);
            if (attached)
                tilt_launch_dir(actor_body);
            angle = fixed_asin_angle((uint32)(((sint16)actor_body->spatial.direction.y) << 4));
            vector3_adjust_vertical_direction(actor_body->spatial.direction.values, launch_speed, ((sint16)rcos(1137 - angle & 0xFFF)), 406454);
            vector3_scale_short(actor_body->spatial.speed, actor_body->spatial.direction.values, actor_body->spatial.movement.values);
            rider_play_voice(launch_rider, 1);
            if (!attached)
            {
                uint32 player = launch_rider->motion.descriptor.state.tag;
                CAMERA *record = player < cur_session->player_count ? &cameras[player] : NULL;
                if (record)
                    record->flags |= 0x06000080;
            }
            actor_body->recovery.drag = 65;
            break;
        }
        case 40:
        case 88:
        {
            sint32 angle;
            sint32 avoid = -1;
            options = 131;
            actor_body->flags |= 0x40000000;
            pose_action_40_88(actor_body);
            select_launch_dir(actor_body, launch_rider);
            if (attached)
                tilt_launch_dir(actor_body);
            if (actor_body->flags & 0x10000)
            {
                sint32 speed;
                vector3_adjust_vertical_direction(actor_body->spatial.direction.values, 0, (uint32)-2868, 0);
                speed = actor_body->spatial.speed / 3;
                if (speed < 327680)
                    speed = 327680;
                actor_body->spatial.speed = speed;
            }
            else
            {
                angle = fixed_asin_angle((uint32)(((sint16)actor_body->spatial.direction.y) << 4));
                vector3_adjust_vertical_direction(actor_body->spatial.direction.values, actor_body->spatial.speed, ((sint16)rcos(1137 - angle & 0xFFF)), 406454);
                root_x_rotation = (sint32)fixed_asin_angle(vector3_dot(actor_body->spatial.world_basis.values + 6, actor_body->spatial.direction.values)) - 1024;
            }
            copy_vector16(actor_body->spatial.world_basis.values + 3, launch_rider->motion.spatial.collision.basis.values + 3);
            vector3_cross_short_saturated(actor_body->spatial.world_basis.values + 3, actor_body->spatial.direction.values, actor_body->spatial.world_basis.values);
            if (!vector3_normalize(actor_body->spatial.world_basis.values))
                actor_reset_spatial_basis(&actor_body->spatial);
            vector3_cross_short_saturated(actor_body->spatial.world_basis.values, actor_body->spatial.world_basis.values + 3, actor_body->spatial.world_basis.values + 6);
            vector3_scale_short(actor_body->spatial.speed, actor_body->spatial.direction.values, actor_body->spatial.movement.values);
            {
                RIDER_BODY_STATE *peer_body = launch_rider->motion.body;
                if (peer_body->action_flags & 0x10)
                {
                    uint32 candidate = attached ? (uint16)peer_body->action_selection : (uint16)launch_rider->motion.paired_rider->motion.body->action_selection;
                    if (animation_action_kind(candidate) == 6)
                        avoid = candidate;
                }
            }
            do
            {
                uint32 remainder = random_next() % 3;
                event = remainder == 0 ? 49 : 46 + (remainder == 1);
            } while ((sint32)event == avoid);
            if (event == 47)
                duration = 20;
            rider_play_voice(launch_rider, 1);
            if (!attached)
                mark_player_event(actor_body, launch_rider, 0);
            actor_body->recovery.drag = 65;
            break;
        }
        case 41:
        case 90:
        {
            sint32 speed;
            options = 131;
            event = 43;
            actor_body->flags |= 0x40000000;
            pose_default(actor_body, 0);
            select_launch_dir(actor_body, launch_rider);
            copy_vector16(actor_body->spatial.world_basis.values + 6, actor_body->spatial.direction.values);
            speed = launch_rider->motion.spatial.speed;
            if (speed <= 327680)
            {
                negate_vector16(actor_body->spatial.direction.values);
                speed = 327680 - speed;
            }
            else
                speed = (sint32)fixed_mul(32768, speed);
            actor_body->spatial.speed = speed;
            vector3_scale_short(speed, actor_body->spatial.direction.values, actor_body->spatial.movement.values);
            actor_body->spatial.world_basis.values[0] = actor_body->spatial.world_basis.values[8];
            actor_body->spatial.world_basis.values[1] = (uint16)0;
            actor_body->spatial.world_basis.values[2] = (uint16)-actor_body->spatial.world_basis.values[6];
            if (!vector3_normalize(actor_body->spatial.world_basis.values))
                actor_reset_spatial_basis(&actor_body->spatial);
            vector3_cross_short_saturated(actor_body->spatial.world_basis.values + 6, actor_body->spatial.world_basis.values, actor_body->spatial.world_basis.values + 3);
            rider_play_voice(launch_rider, 1);
            if (!attached)
                mark_player_event(actor_body, launch_rider, 0x200);
            break;
        }
        case 42:
        case 91:
        {
            sint32 angle;
            options = 131;
            actor_body->flags |= 0x40000000;
            pose_action_42_91(actor_body, 0);
            vector3_scale_short(actor_body->spatial.speed, actor_body->spatial.direction.values, actor_body->spatial.movement.values);
            copy_vector16(actor_body->spatial.world_basis.values + 3, launch_rider->motion.spatial.collision.basis.values + 3);
            copy_vector16(actor_body->spatial.world_basis.values + 6, actor_body->spatial.direction.values);
            vector3_cross_short_saturated(actor_body->spatial.world_basis.values + 3, actor_body->spatial.world_basis.values + 6, actor_body->spatial.world_basis.values);
            vector3_normalize(actor_body->spatial.world_basis.values);
            vector3_cross_short_saturated(actor_body->spatial.world_basis.values + 6, actor_body->spatial.world_basis.values, actor_body->spatial.world_basis.values + 3);
            angle = 1024 - (sint32)fixed_asin_angle(vector3_dot(actor_body->spatial.direction.values, launch_rider->motion.spatial.world_basis.values + 6));
            root_y_rotation = angle;
            if (angle < 683)
            {
                duration = 20;
                event = 48;
                if (!mirrored)
                    options = 387;
            }
            else
                event = 46;
            rider_play_voice(launch_rider, 1);
            if (!attached)
                mark_player_event(actor_body, launch_rider, 0);
            break;
        }
        default:
            break;
    }
    sync_road_contact(actor_body);
    if (!attached)
    {
        uint32 player = launch_rider->motion.descriptor.state.tag;
        if (player < cur_session->player_count)
            resource_route_bind_position(player, &actor_body->spatial.road_position);
    }
    if (root_y_rotation)
        rotate_launch(actor_body, root_y_rotation, 0);
    if (root_x_rotation)
        rotate_launch(actor_body, root_x_rotation, 1);
    actor_play_action(event & 0xFFFF, &actor_body->model, options | 0x800 | duration << 16);
    actor_snap_to_surface(&actor_body->spatial, actor_body->model.view_distance, actor_body->flags);
    actor_update_action_bounds(&actor_body->spatial, &actor_body->descriptor, &actor_body->action_selection);
    actor_body->spatial.collision.response = 0;
    uint32 launch_flags = (actor_body->flags | 1) & 0xFFD8FFFF;
    actor_body->flags = launch_flags;
    return launch_flags;
}

static void send_body_event(RIDER_ACTOR *primary_rider, uint16 type, uint32 mode)
{
    RIDER_EVENT packet = {0};
    packet.code = type;
    packet.arg = (uint16)224;
    rider_event_enqueue(primary_rider, &packet, mode);
}

uint32 rider_body_begin_recovery(RIDER_BODY_STATE *body_state)
{
    FUNCTION_MARKER(0x80090D84, "RASHCDG.BIN");
    uint32 active = 1;
    RIDER_ACTOR *mount;
    uint32 attached;
    uint32 mount_modes;
    uint32 recovery_flags;
    if (body_state->mode >= 2)
        goto finish;
    mount = body_state->rider;
    XASSERT(mount);

    attached = body_state->action_flags >> 5 & 1;
    mount->descriptor->strength = (uint8)0;
    mount_modes = mount->motion.mode_flags;
    if (!(mount_modes & 0x7FF))
    {
        uint32 actor_flags = body_state->flags;
        if (actor_flags & 0x60000)
            actor_play_action(((0 - attached) & 0x31) + 42, &body_state->model, (actor_flags & 0x40000) ? 0x100 : 0);
        else
            actor_play_action(((0 - attached) & 0x31) + 41, &body_state->model, 0);
    }
    else if (mount_modes & 0x18000 || mount_modes & 0x400 && body_state->flags & 0x60000)
        actor_play_action(42, &body_state->model, (body_state->flags & 0x40000) ? 0x100 : 0);
    else if (mount_modes & 0x20)
    {
        actor_play_action(((0 - attached) & 0x32) + 39, &body_state->model, (uint32)(((sint32)((uint32)mount->dynamics.heading_angle)) < 0 || mount_modes & 0x40 && ((sint32)((uint32)mount->dynamics.steer_angle)) > 0) << 8);
        active = 0;
    }
    else if (mount_modes & 0x140)
    {
        actor_play_action(((0 - attached) & 0x33) + 38, &body_state->model, (((uint32)((sint32)((uint32)mount->dynamics.heading_angle))) >> 31) << 8);
        active = 0;
    }
    else if (mount_modes & 0x680 && !(mount_modes & 0x40000))
    {
        actor_play_action(((0 - attached) & 0x31) + 41, &body_state->model, 0);
        active = (mount->motion.mode_flags & 0x480) != 0;
    }
    else
    {
        actor_play_action(((0 - attached) & 0x30) + 40, &body_state->model, 0);
        if (!(mount->motion.mode_flags & 0x20000))
            body_state->spatial.speed = ((uint32)fixed_mul(body_state->spatial.speed, 49152));
        if (body_state->spatial.speed < 327680)
            body_state->spatial.speed = 327680;
        memory_copy_halfwords(9, mount->motion.spatial.world_basis.values, body_state->spatial.world_basis.values);
        mount->motion.mode_flags &= 0xFFF9FFFF;
        active = 0;
        if ((uint32)body_state->descriptor.state.tag >> 5 == 1 && ((uint32)body_state->descriptor.state.tag & 0x1F) < cur_session->player_count)
        {
            /* Keep the camera source live after action dispatch */
            RIDER_ACTOR *player_rider = body_state->rider;
            XASSERT(player_rider);

            if (attached)
            {
                player_rider = player_rider->motion.paired_rider;
                XASSERT(player_rider);
            }
            uint32 camera_index = player_rider->motion.descriptor.state.tag;
            XASSERT(camera_index < CAMERA_COUNT);

            CAMERA *camera = &cameras[camera_index];
            uint32 choice;
            const RIDER_SUPPORT *linked;
            camera->flags &= 0xFFFD7FFF;
            if (!camera->director.active)
            {
                linked = &mount->pose.ground_ref;
                int camera_contact = 0;
                switch (linked->kind)
                {
                    case RIDER_SUPPORT_NONE:
                        break;
                    case RIDER_SUPPORT_ACTOR:
                        XASSERT(linked->source.actor.descriptor);

                        camera_contact = linked->source.actor.descriptor->state.tag >> 5 == 8 && linked->source.actor.descriptor->state.attributes & 0x200;
                        break;
                    case RIDER_SUPPORT_ZONE:
                        XASSERT(linked->source.zone);

                        camera_contact = linked->source.zone->parameter >> 5 == 8 && linked->source.zone->flags & 0x200;
                        break;
                    case RIDER_SUPPORT_PIECE:
                        XASSERT(linked->source.piece);

                        camera_contact = (uint16)linked->source.piece->index >> 5 == 8 && (uint16)linked->source.piece->normal[0] & 0x200;
                        break;
                    default:
                        XASSERT(0);
                }
                if (camera_contact)
                    choice = 1;
                else
                {
                    choice = 0;
                    if (!(body_state->flags & 0x10000))
                    {
                        const ROAD_PIECE *piece = mount->motion.spatial.route.state.piece_ref;
                        XASSERT(piece);

                        sint32 steer_tangent_dot = vector3_dot(&mount->pose.steer_dir[0], piece->tangent);
                        if (steer_tangent_dot < -56753 || steer_tangent_dot > 56753)
                        {
                            if (random_next() % 100 >= 50)
                                choice = 2;
                        }
                    }
                }
                if (choice == 1)
                    camera->flags |= 0x8000;
                else if (choice == 2)
                {
                    camera->director.duration = 0;
                    camera->flags = camera->flags | ((mount->motion.mode_flags & 4) ? 0x80020000 : 0x20000);
                }
            }
        }
    }
    if (!active)
        rider_credit_recent_hits(mount);
    vector3_add_scaled(mount->motion.spatial.position.values, (mount->motion.spatial.world_basis.values + 3), (uint32)-65536, body_state->spatial.position.values);
    body_state->spatial.previous_position = body_state->spatial.position;
    rider_events_clear(&mount->events);
    RIDER_STATE *event_descriptor = mount->descriptor;
    send_body_event(mount, ((uint16)((0u - (event_descriptor->finish_ticks || event_descriptor->rank >= 0xF8)) & 0xFFFE)) + 4, 1);
    mount->speed.target_speed = 0;
    mount->speed.target_distance = 0;
    mount->speed.target_speed_sq = 0;
    mount->motion.state_flags &= 0xFFF7FFFF;
    send_body_event(mount, 0, 0);
    if (!attached)
    {
        uint32 player = mount->motion.descriptor.state.tag;
        if (player < cur_session->player_count)
            race_audio_player_reset_effects(player, 1);
    }
    if (body_state->flags & 0x10000)
        rider_body_resolve_launch(body_state);
    if (cur_session->race_mode & 1 && (mount->descriptor->kind_flags & 0xF) != 2 && cur_session->race_mode != 33)
    {
        uint32 i;
        for (i = 0; i < cur_session->player_count; ++i)
        {
            RIDER_ACTOR *other_rider = rider_actor_roots.players[i];
            XASSERT(other_rider);

            if ((other_rider->descriptor->kind_flags & 0xF) == 2 && actor_pool_state[0].active_count >= mount->descriptor->rank)
            {
                sint32 pursuer_delta_x = (other_rider->motion.spatial.position.x >> 16) - (mount->motion.spatial.position.x >> 16);
                sint32 pursuer_delta_z = (other_rider->motion.spatial.position.z >> 16) - (mount->motion.spatial.position.z >> 16);
                uint32 pursuer_distance_x = pursuer_delta_x < 0 ? -pursuer_delta_x : pursuer_delta_x;
                uint32 pursuer_distance_z = pursuer_delta_z < 0 ? -pursuer_delta_z : pursuer_delta_z;
                uint32 major_distance = pursuer_distance_x < pursuer_distance_z ? pursuer_distance_z : pursuer_distance_x;
                uint32 minor_distance = pursuer_distance_x < pursuer_distance_z ? pursuer_distance_x : pursuer_distance_z;
                uint32 diagonal_term = minor_distance + (minor_distance >> 1);
                sint32 pursuit_distance = major_distance - (major_distance >> 5) - (major_distance >> 7) + (diagonal_term >> 2) + (diagonal_term >> 6);
                if (other_rider->motion.spatial.speed > 585944)
                {
                    if (pursuit_distance < ((sint16)(race_rules.pursuit_intercept_distance_q16[cur_session->difficulty] >> 16)))
                        rider_finish_against_peer(other_rider, mount, 9);
                }
            }
        }
    }
finish:
    recovery_flags = body_state->flags & 0xFFFF7FFF;

    body_state->flags = recovery_flags;
    return recovery_flags;
}

void rider_body_resolve_pending_launch(RIDER_BODY_STATE *body_state)
{
    uint32 crashed = (body_state->flags & 0x8000) != 0;
    uint32 type;
    if (crashed)
        rider_body_begin_recovery(body_state);
    type = (uint16)body_state->action_selection;
    if (type == 89 || type == 39 || type == 88 || type == 40 || type == 38)
    {
        if (crashed)
            body_state->flags |= 0x10000;
        rider_body_resolve_launch(body_state);
    }
}

static uint32 step_detached(RIDER_BODY_STATE *body_state, sint32 delta)
{
    XASSERT(body_state);

    uint32 pose_height = 0;
    FUNCTION_MARKER(0x8008F138, "RASHCDG.BIN");
    uint32 participation_flags = ((sint16)((uint16)body_state->spatial.participation_flags.word));
    if (!participation_flags)
        return participation_flags;
    body_state->spatial.previous_position.y = body_state->spatial.position.y;
    body_state->spatial.previous_position.x = body_state->spatial.position.x;
    body_state->spatial.previous_position.z = body_state->spatial.position.z;
    if (body_state->mode == 2)
    {
        uint32 *height_output = &pose_height;
        uint16 kind = (uint16)body_state->action_selection;
        RIDER_ACTOR *source_rider;
        pose_height = 0;
        if (kind == 38)
            pose_action_38(body_state);
        else if (kind == 39 || kind == 89)
            pose_action_39_89(body_state, height_output);
        else if (kind == 40 || kind == 88)
            pose_action_40_88(body_state);
        else if (kind == 42 || kind == 91)
            pose_action_42_91(body_state, height_output);
        else
            pose_default(body_state, height_output);
        source_rider = body_state->rider;
        XASSERT(source_rider);

        body_state->spatial.collision.origin.x = source_rider->motion.spatial.collision.origin.x;
        body_state->spatial.collision.origin.y = source_rider->motion.spatial.collision.origin.y;
        body_state->spatial.collision.origin.z = source_rider->motion.spatial.collision.origin.z;
        body_state->spatial.geometry.action.center_offset.z = 0;
        body_state->spatial.geometry.action.center_offset.y = 0;
        body_state->spatial.geometry.action.center_offset.x = 0;
        body_state->flags |= 0xC0000000;
        body_state->action_selection = body_state->action_selection & ~0xff000000 | ((uint32)((uint8)1)) << 24;
        memory_copy_halfwords(9, body_state->spatial.world_basis.values, body_state->spatial.geometry.action.basis.coefficients);
        sync_road_contact(body_state);
    }
    else
    {
        uint32 flags = body_state->flags;
        uint32 active;
        if (flags & 0x40000000)
            vector3_add_scaled_wide(body_state->spatial.position.values, body_state->spatial.movement.values, delta, body_state->spatial.position.values);
        else if (!(flags & 0x18))
        {
            vector3_add_scaled(body_state->spatial.position.values, body_state->spatial.direction.values, ((uint32)fixed_mul(delta, body_state->spatial.speed)), body_state->spatial.position.values);
            if (body_state->spatial.collision.origin.y > 0)
            {
                sint32 next = body_state->spatial.collision.origin.y - 6553;
                sint32 displacement = body_state->spatial.collision.origin.y;
                body_state->spatial.collision.origin.y = next;
                if (next < 0)
                    body_state->spatial.collision.origin.y = 0;
                else
                    displacement = 6553;
                vector3_add_scaled(body_state->spatial.position.values, (body_state->spatial.collision.basis.values + 3), displacement, body_state->spatial.position.values);
            }
        }
        active = road_update_actor(&body_state->spatial, &body_state->descriptor, &body_state->model.flags, &body_state->model, 1) == 1;
        if (!active)
        {
            if (body_state->flags & 0x40000000)
                active = 1;
            else
            {
                RIDER_ACTOR *source_rider = body_state->rider;
                XASSERT(source_rider);

                uint32 queued = rider_event_count(&source_rider->events);
                XASSERT(queued <= RIDER_EVENT_CAPACITY);

                const RIDER_EVENT *entry = queued ? rider_event_at(&source_rider->events, queued - 1) : NULL;
                active = entry && (entry->stamp & 0x8000u) != 0;
            }
        }
        if (active)
        {
            actor_snap_to_surface(&body_state->spatial, body_state->model.view_distance, body_state->flags);
            flags = body_state->flags;
            if (!(flags & 0x40000000))
                body_state->flags = flags | 1;
        }
    }
    actor_update_action_bounds(&body_state->spatial, &body_state->descriptor, &body_state->action_selection);
    if (pose_height)
        body_state->spatial.collision.height = pose_height;
    uint32 heading = fixed_atan2_angle(body_state->spatial.direction.x * 16, body_state->spatial.direction.z * 16);
    body_state->spatial.collision.heading = heading;
    uint32 heading_sine;
    {
        uint32 heading_cosine = ((sint16)rcos(heading & 0xFFF)) * 16;
        body_state->spatial.collision.heading_cosine = heading_cosine;
        heading_sine = ((sint16)rsin(body_state->spatial.collision.heading & 0xFFF)) * 16;
    }
    body_state->spatial.collision.heading_sine = heading_sine;
    return heading_sine;
}

void rider_bodies_step_detached(sint32 delta)
{
    FUNCTION_MARKER(0x8008F068, "RASHCDG.BIN");
    sint32 count = (*actor_pools[0].last_idx);
    uint32 rider_index = 0;
    while (count-- >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && rider_index < actor_pool_state[0].capacity && rider_index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[rider_index];
        RIDER_BODY_STATE *specification = rider->motion.body;
        XASSERT(specification);

        if (specification->mode >= 2)
            step_detached(specification, delta);
        if (specification->action_flags & 0x10)
        {
            RIDER_ACTOR *paired = rider->motion.paired_rider;
            XASSERT(paired && paired->motion.body);

            specification = paired->motion.body;
            if (specification->mode >= 2)
                step_detached(specification, delta);
        }
        ++rider_index;
    }
}

typedef struct ANIMATION_ROUTE
{
    uint8 state, count;
    uint8 queued[2], targets[6];
} ANIMATION_ROUTE;

static const ANIMATION_ROUTE animation_routes[6] = {
    {1,  1, {5, 0},   {4, 255, 255, 255, 255, 255}},
    {5,  2, {11, 26}, {26, 16, 255, 255, 255, 255}},
    {6,  2, {7, 3},   {3, 11, 255, 255, 255, 255} },
    {12, 1, {14, 0},  {1, 8, 9, 15, 16, 255}      },
    {13, 1, {14, 0},  {8, 9, 15, 16, 255, 255}    },
    {20, 1, {14, 0},  {9, 255, 255, 255, 255, 255}},
};

uint32 rider_body_queue_action_route(RIDER_BODY_STATE *body, uint32 target)
{
    XASSERT(body != NULL);
    XASSERT(body);

    uint32 state = ((uint16)body->action_selection), idx = 0, i = 0;
    uint16 sequence[3];
    const ANIMATION_ROUTE *route;
    FUNCTION_MARKER(0x800C37B0, "RASHCDG.BIN");
    while (idx < 6 && animation_routes[idx].state < state)
    {
        ++idx;
    }
    if (idx == 6 || animation_routes[idx].state != state)
        return 224;
    route = &animation_routes[idx];
    target &= 65535;
    while (route->targets[i] < target)
    {
        ++i;
    }
    if (route->targets[i] != target)
        return 224;
    sequence[0] = (uint16)target;
    for (i = 0; i < route->count; ++i)
    {
        sequence[i + 1] = route->queued[i];
    }
    for (i = 0; i < route->count; ++i)
    {
        body->transitions[i] = sequence[i];
    }
    body->transition_count = route->count;
    return sequence[route->count];
}

void rider_body_play_attachment(uint32 type, RIDER_BODY_STATE *body_state, uint32 flags, uint32 speed)
{
    FUNCTION_MARKER(0x800C2F84, "RASHCDG.BIN");
    ANIMATION_INSTANCE *animation = body_state->attachment_animation;
    if (!animation)
        return;
    if (((uint16)body_state->action_selection) == (type & 65535))
    {
        animation_instance_restart(animation);
    }
    else if ((type - 145 & 65535) < 41)
    {
        animation_instance_play_once(body_state->attachment_animation, (type & 65535) - 145, flags & 255, speed, 0);
    }
}

void rider_body_begin_fight_action(RIDER_BODY_STATE *body, uint32 previous, uint32 type, uint32 flags)
{
    RIDER_ACTOR *parent;
    FUNCTION_MARKER(0x800BFC5C, "RASHCDG.BIN");
    if (animation_action_kind(previous & 65535) != 3)
    {
        XASSERT(body != NULL);
        XASSERT(body);

        parent = body->rider;
        XASSERT(parent != NULL);
        XASSERT(parent);

        if (!(parent->descriptor->action & 128))
            return;
        rider_item_attach(body, flags & 256);
    }
    XASSERT(body != NULL);
    XASSERT(body);

    parent = body->rider;
    XASSERT(parent != NULL);
    XASSERT(parent);

    if (parent->descriptor->action & 128)
        rider_body_play_attachment(type & 65535, body, flags >> 8 & 255, flags >> 16 & 255);
}

uint32 rider_body_finish_item_action(RIDER_BODY_STATE *body)
{
    FUNCTION_MARKER(0x800C1014, "RASHCDG.BIN");
    RIDER_ACTOR *rider = body->rider;
    uint32 count;
    RIDER_EVENT *last;
    SESSION_STATE *session;
    uint32 player_idx;
    uint32 action_flags;
    ANIMATION_INSTANCE *animation;
    body->action.group_idx = (uint8)41;
    body->action.queue_step = (uint8)0;
    if (!(rider->motion.input_flags & 0x08000000) && !(body->action_flags & 64))
    {
        count = (((uint32)rider_event_count(&rider->events)) ^ 128) - 128;
        last = count ? rider_event_at(&rider->events, count - 1) : NULL;
        if (last && last->code == 16)
        {
            session = cur_session;
            player_idx = rider->motion.descriptor.state.tag;
            if (player_idx < session->player_count && player_idx < SESSION_PLAYER_COUNT)
            {
                COMBAT_TARGET_CACHE *cache = &session_state.race_control.combat_targets[player_idx];
                cache->target_slot = last->arg;
                cache->ticks = session->race_ticks;
            }
            rider_pop_event(rider);
        }
    }
    animation = body->animation_instance;
    animation->flags &= 0xffffff7f;
    action_flags = body->action_flags & 253;
    body->action_flags = ((uint8)action_flags);
    return action_flags;
}

uint32 rider_body_finish_fight_action(RIDER_BODY_STATE *body, uint32 previous, uint32 type)
{
    FUNCTION_MARKER(0x800BFD24, "RASHCDG.BIN");
    if (animation_action_kind(type & 65535) == 3)
        return 3;
    XASSERT(body != NULL);
    XASSERT(body);

    rider_item_detach(body);
    return rider_body_finish_item_action(body);
}

uint32 rider_body_reset_action(RIDER_BODY_STATE *body_state, uint32 inactive)
{
    FUNCTION_MARKER(0x800C3104, "RASHCDG.BIN");
    uint32 type;
    ANIMATION_INSTANCE *animation;
    body_state->mode = 0;
    body_state->transition_count = (uint16)0;
    if (((uint16)body_state->spatial.participation_flags.word))
    {
        type = (uint16)body_state->action_selection;
        if (type == 6 || type == 77)
            return 77;
        return actor_play_action((((uint32)body_state->action_flags) & 32) ? 77 : 6, &body_state->model, 16);
    }
    actor_finish_prev_action(224, &body_state->model, 0);
    animation = body_state->animation_instance;
    if (animation)
        animation_instance_pause(animation);
    if (inactive)
    {
        body_state->action_selection = body_state->action_selection & ~0xffff | ((uint32)((uint16)224)) << 0;
        return 224;
    }
    body_state->action_selection = body_state->action_selection & ~0xffff | ((uint32)((uint16)73)) << 0;
    body_state->mode = 4;
    return 4;
}

static uint32 sync_road_contact(RIDER_BODY_STATE *body)
{
    FUNCTION_MARKER(0x8008DF74, "RASHCDG.BIN");
    RIDER_ACTOR *rider = body->rider;
    if (body->action_flags & 0x20)
        rider = rider ? rider->motion.paired_rider : NULL;
    XASSERT(rider);

    ACTOR_SPATIAL *target = &body->spatial;
    const ACTOR_SPATIAL *source = &rider->motion.spatial;
    for (uint32 i = 0; i < 9; ++i)
    {
        target->collision.basis.values[i] = target->world_basis.values[i];
    }
    target->route = source->route;
    target->road_position = source->road_position;
    target->road_selection.state.side_ref = source->road_selection.state.side_ref;
    target->road_selection.state.record_ref = source->road_selection.state.record_ref;
    target->surface_contact = source->surface_contact;
    target->intersection = source->intersection;
    road_sync_intersection(&body->spatial, &body->descriptor, 1, NULL);
    target->race_progress = source->race_progress;
    uint16 flags = (uint16)source->participation_flags.word;
    target->participation_flags.word = target->participation_flags.word & 0xffff0000 | flags;
    return flags;
}

void rider_refresh_pool_bodies(void)
{
    uint32 count, rider_index;
    FUNCTION_MARKER(0x800950E8, "RASHCDG.BIN");
    count = *actor_pools[0].last_idx;
    rider_index = 0;
    while ((sint32)count >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && rider_index < actor_pool_state[0].capacity && rider_index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[rider_index];
        RIDER_BODY_STATE *body = rider->motion.body;
        rider_body_require(body);
        if (body->mode - 3 < 2)
            rider_body_refresh_participation(body, 0);
        body = rider->motion.body;
        rider_body_require(body);
        if (body->action_flags & 16)
        {
            RIDER_ACTOR *paired = rider->motion.paired_rider;
            XASSERT(paired);

            body = paired->motion.body;
            rider_body_require(body);
            if (body->mode - 3 < 2)
                rider_body_refresh_participation(body, 0);
        }
        --count;
        ++rider_index;
    }
    return;
}
