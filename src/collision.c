#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "track_map.h"
#include "arena_actors.h"
#include "rider.h"
#include "actors.h"
#include "passing_actors.h"
#include "ambient_actors.h"
#include "input.h"
#include "environment.h"
#include "collision.h"
#include "menu_render.h"
#include "animation.h"
#include "camera.h"
#include "rider_body.h"
#include "session.h"
#include "menu_assets.h"
#include "menu_entries.h"
#include "menu.h"
#include "psx.h"
#include "audio.h"
#include "runtime.h"
#include "xport.h"
#include "common.h"
#include "font.h"
#include "model.h"
#include "geometry.h"
#include "traffic.h"
#include "effects.h"
#include "render.h"
#include "resource_io.h"
#include "scene_resources.h"
#include "road_route.h"
#include "resource_stream.h"
#include "mission_placements.h"
#include "race.h"
#include "race_hud.h"
#include "psx_gpu.h"
#include "save.h"
#include "resource_decoder.h"
#include "race_audio.h"
#include "video.h"
#include "menu_input.h"
#include "race_ui.h"
#include "audio_stream.h"
#include "psx_spu.h"

static uint32 propagate_motion(RIDER_ACTOR *actor, const sint32 delta[3], uint32 excluded);
static uint32 propagate_motion_count(RIDER_ACTOR *actor, const sint32 delta[3], uint32 excluded, uint32 initial_count);
static void apply_rider_response(struct RIDER_ACTOR *primary_rider, struct RIDER_ACTOR *other, uint32 actor_face, uint32 other_face);

const uint32 collision_record_offsets[COLLISION_SECONDARY_GROUP_COUNT] = {172, 172, 172, 172, 0};
static const uint32 group_radius[5] = {393216, 294912, 294912, 458752, 196608};
static const uint32 probe_order[8] = {68499238, 70718758, 1079079778, 1081299298, 1363174003, 1365393523, 352593463, 354812983};

COLLISION_STATE collision_state;
COLLISION_PLAYER_BARRIER collision_player_barriers[2];

typedef struct COLLISION_BARRIER_INPUT
{
    uint8 prefix[8];
    uint32 road_key;
    uint16 reserved;
    uint16 normal[3];
    uint32 pos[3];
} COLLISION_BARRIER_INPUT;

typedef char collision_barrier_input_layout[(sizeof(COLLISION_BARRIER_INPUT) == 32 && offsetof(COLLISION_BARRIER_INPUT, road_key) == 8 && offsetof(COLLISION_BARRIER_INPUT, normal) == 14 && offsetof(COLLISION_BARRIER_INPUT, pos) == 20) ? 1 : -1];

uint32 actor_apply_impact_response(RIDER_BODY_STATE *body, AMBIENT_ACTOR_STATE *ambient, const sint16 normal[3], sint32 impact_speed, const sint16 other_direction[3], uint32 same_actor, uint32 force)
{
    RIDER_BODY_STATE *contact_body;
    uint32 stop = 0;
    uint32 strong = 0;
    uint32 accepted = 0;
    uint32 flags;
    sint32 original_speed;
    FUNCTION_MARKER(0x800A9868, "RASHCDG.BIN");
    XASSERT((body != NULL) != (ambient != NULL));

    ACTOR_SPATIAL *spatial = body ? (&body->spatial) : (&ambient->spatial);
    const ACTOR_DESCRIPTOR *descriptor = body ? (&body->descriptor) : (&ambient->descriptor);
    uint32 *flags_owner = body ? (&body->flags) : (&ambient->flags);
    const uint32 *action_selection = body ? (&body->action_selection) : (&ambient->action_selection);
    ANIMATION_INSTANCE *const *animation_reference = body ? (&body->animation_instance) : (&ambient->animation_instance);
    contact_body = (((uint16)descriptor->state.tag) >> 5 == 1) ? body : (NULL);
    XASSERT(((((uint16)descriptor->state.tag) >> 5) != 1) || contact_body);
    XASSERT(!(descriptor->state.tag >> 5 == 1 && !contact_body));

    flags = *flags_owner;
    original_speed = spatial->speed;
    if (!(flags & 0x40000000) && impact_speed <= 146486 && !force)
    {
        uint32 state;
        sint32 dot;
        uint32 z;
        uint32 ratio;
        if (!contact_body || flags & 0x20000000)
        {
            stop = 1;
            goto finish;
        }
        state = contact_body->flags;
        if (state & 0x800)
        {
            contact_body->flags = state & 0xFFEFFEFF | 0x80;
            stop = 1;
            goto finish;
        }
        if (((uint16)contact_body->action_selection) - 69u < 2 || state & 0x100018)
            goto finish;
        if ((sint32)vector3_dot(normal, spatial->direction.values) >= 0)
            goto finish;
        contact_body->flags |= 0x100001;
        if (same_actor != 0)
        {
            ratio = fixed_unsigned_ratio(0x40000, 0x80000);
        }
        else
        {
            uint32 sum = spatial->collision.half_width;
            sint32 half;
            sum += spatial->collision.half_length;
            half = ((sint32)(sum + (sum >> 31))) >> 1;
            ratio = (half > 0) ? fixed_unsigned_ratio(half, 0x80000) : (0 - fixed_unsigned_ratio(0u - half, 0x80000));
        }
        contact_body->recovery.response.time_left = ratio;
        dot = vector3_dot(normal, spatial->collision.basis.values);
        spatial->collision.basis.values[0] = normal[0];
        spatial->collision.basis.values[1] = normal[1];
        state = contact_body->flags;
        z = (uint16)normal[2];
        state &= 0xFFF9FFFF;
        contact_body->flags = state;
        spatial->collision.basis.values[2] = ((uint16)z);
        if (dot < 0)
        {
            spatial->collision.basis.values[0] = ((uint16)-spatial->collision.basis.values[0]);
            spatial->collision.basis.values[2] = ((uint16)(0 - z));
            spatial->collision.basis.values[1] = ((uint16)-spatial->collision.basis.values[1]);
            state = contact_body->flags | 0x40000;
        }
        else
        {
            state |= 0x20000;
        }
        contact_body->flags = state;
        spatial->motion_response.state.accumulator = 0;
        goto finish;
    }
    if (((uint16)(*action_selection)) - 60u < 4 && !force)
        goto finish;
    if (contact_body && animation_action_kind((uint16)*action_selection) == 5)
        rider_body_resolve_launch(contact_body);
    accepted = 1;
    if ((*flags_owner) & 0x40000000)
    {
        uint32 contact = actor_resolve_normal_contact(spatial, descriptor, normal, 0x80000);
        if (contact == 2)
        {
            if (((uint16)(*action_selection)) != 43)
                actor_play_action(43, body ? &body->model : &ambient->model, 3);
        }
        else if (!contact)
            accepted = 0;
    }
    else
    {
        ANIMATION_INSTANCE *animation = *animation_reference;
        ANIMATION_RESOURCE *resource = animation->resource;
        ANIMATION_COMMAND *frames = animation->commands;
        uint32 frame_kind = frames[animation->command_index].clip;
        ANIMATION_RESOURCE *sequences = animation_resource_require(resource);
        const ANIMATION_CLIP *sequence = animation_resource_clip(sequences, frame_kind);
        sint32 frame = animation->clock.frame;
        uint32 event = 0;
        sint32 signed_count = (sint16)((uint16)((uint32)sequence->frame_count - 1));
        sint32 halfway = (signed_count + (signed_count < 0)) >> 1;
        if (!force)
            event = (uint16)(*action_selection);
        if (force || event == 67 || event == 68 || event - 69 < 2 && frame < halfway)
        {
            if (((uint16)(*action_selection)) - 67u >= 2 || animation_instance_is_complete(*animation_reference))
            {
                event = (uint16)(*action_selection);
                event = 67u + (event == 70 || event == 51 || event == 45 || event == 61 || event == 62 || event == 68 || event == 57 || event == 53);
                actor_play_action(event, body ? &body->model : &ambient->model, 2);
            }
            stop = 1;
        }
        else if (impact_speed > 585944)
        {
            strong = 1;
        }
        else
        {
            stop = 1;
            if (!((*flags_owner) & 0x20000000))
            {
                sint32 dot = vector3_dot(other_direction, (spatial->world_basis.values + 6));
                sint32 magnitude = ((dot < 0) ? (0 - ((uint32)dot)) : ((uint32)dot));
                event = (dot > 0) ? ((magnitude < 0x4000) ? 61 : 60) : ((magnitude < 0x4000) ? 63 : 62);
                actor_play_action(event, body ? &body->model : &ambient->model, 2);
            }
        }
    }
    if (strong)
    {
        uint32 forward = ((sint32)vector3_dot(other_direction, (spatial->world_basis.values + 6))) > 0;
        uint32 random;
        sint32 rotation;
        uint32 x;
        uint32 y;
        uint32 z;
        uint32 angle;
        sint32 speed;
        uint32 event;
        if (!((*flags_owner) & 0x20000000))
            vector3_add_scaled(spatial->position.values, (spatial->world_basis.values + 3), 0xFFFF0000, spatial->position.values);
        spatial->speed = ((uint32)fixed_mul(72089, impact_speed));
        rotation = (sint16)((uint16)(random_next() % 714 - 357));
        spatial->direction.x = ((uint16)(other_direction[0] + ((sint32)((uint32)(((sint64)rotation) * other_direction[2])) >> 12)));
        spatial->direction.y = other_direction[1];
        spatial->direction.z = ((uint16)(other_direction[2] - ((sint32)((uint32)(((sint64)rotation) * other_direction[0])) >> 12)));
        angle = fixed_asin_angle(((uint32)spatial->direction.y) << 4);
        speed = spatial->speed;
        vector3_adjust_vertical_direction(spatial->direction.values, speed, ((sint16)((uint16)rcos(1365 - angle & 0xFFF))), 580648);
        vector3_scale_short(spatial->speed, spatial->direction.values, spatial->movement.values);
        spatial->world_basis.values[1] = (uint16)0;
        spatial->world_basis.values[6] = ((uint16)(forward ? (uint32)(uint16)spatial->direction.x : (0 - (uint32)(uint16)spatial->direction.x)));
        z = (uint16)spatial->direction.z;
        spatial->world_basis.values[7] = ((uint16)(forward ? (uint32)(uint16)spatial->direction.y : (0 - (uint32)(uint16)spatial->direction.y)));
        z = forward ? z : (0 - z);
        spatial->world_basis.values[8] = ((uint16)z);
        spatial->world_basis.values[0] = ((uint16)z);
        spatial->world_basis.values[2] = ((uint16)-spatial->world_basis.values[6]);
        vector3_normalize(spatial->world_basis.values);
        y = spatial->world_basis.values[7];
        xport_gte_write_control(0, spatial->world_basis.values[6]);
        z = spatial->world_basis.values[8];
        xport_gte_write_control(2, y);
        xport_gte_write_control(4, z);
        y = spatial->world_basis.values[1];
        z = spatial->world_basis.values[2];
        xport_gte_write_data(9, spatial->world_basis.values[0]);
        xport_gte_write_data(10, y);
        xport_gte_write_data(11, z);
        xport_gte_execute(0x178000C);
        x = xport_gte_read_data(9);
        y = xport_gte_read_data(10);
        z = xport_gte_read_data(11);
        spatial->world_basis.values[3] = ((uint16)x);
        spatial->world_basis.values[4] = ((uint16)y);
        spatial->world_basis.values[5] = ((uint16)z);
        *flags_owner |= 0xC0000000;
        event = 43;
        if (forward)
        {
            random = random_next() % 3;
            event = (random == 0) ? 49 : (46 + (random == 1));
        }
        if (event != ((uint16)(*action_selection)))
            actor_play_action(event, body ? &body->model : &ambient->model, 3);
        if (contact_body)
        {
            uint32 tag = descriptor->state.tag;
            SESSION_STATE *session = cur_session;
            contact_body->flags |= 0x20;
            contact_body->recovery.drag = environment_tuning.body_drag;
            if (tag >> 5 == 1 && ((sint32)(tag & 31)) < (sint32)session->player_count)
            {
                RIDER_ACTOR *owner_rider = contact_body->rider;
                XASSERT(owner_rider);

                uint32 player_index = owner_rider->motion.descriptor.state.tag;
                XASSERT(player_index < CAMERA_COUNT);

                CAMERA *camera = &cameras[player_index];
                if (!camera->director.active)
                {
                    if (!(camera->flags & 0x8000))
                    {
                        camera->flags |= 0x600000;
                        camera->path.durations[0] = camera->eye_pos.x;
                        camera->path.durations[1] = camera->eye_pos.y;
                        camera->path.durations[2] = camera->eye_pos.z;
                    }
                }
                camera->flags &= 0xFFE1FFFF;
            }
        }
    }
finish:
    if (stop)
    {
        spatial->movement.z = 0;
        spatial->movement.y = 0;
        spatial->movement.x = 0;
        spatial->speed = 0;
        if (contact_body)
        {
            contact_body->contact_normal[0] = normal[0];
            contact_body->contact_normal[1] = normal[1];
            contact_body->contact_normal[2] = normal[2];
        }
    }

    if (accepted && contact_body)
    {
        uint32 state = contact_body->flags;
        RIDER_ACTOR *owner_rider = contact_body->rider;
        XASSERT(owner_rider);

        uint32 tag;
        SESSION_STATE *session;
        contact_body->flags = state & 0xFFEFFFE7;
        owner_rider->descriptor->strength = (uint8)0;
        tag = descriptor->state.tag;
        session = cur_session;
        spatial->motion_response.state.accumulator = 0;
        if ((tag >> 5 == 1 && ((sint32)(tag & 31)) < (sint32)session->player_count || (contact_body->action_flags & 0x60) == 0x20) && !session_state.race_control.demo_mode)
        {
            rider_collision_feedback(contact_body->rider, contact_body, ((impact_speed < original_speed) ? original_speed : impact_speed), 1464860, 2);
        }
    }
    return accepted;
}

static uint32 actor_resolve_passing_contact(RIDER_BODY_STATE *body, AMBIENT_ACTOR_STATE *ambient, PASSING_ACTOR_STATE *passing)
{
    sint16 normal[3];
    VEC3 translation;
    uint32 actor_face;
    uint32 candidate_face;
    FUNCTION_MARKER(0x800B2844, "RASHCDG.BIN");
    XASSERT((body != NULL) != (ambient != NULL));

    ACTOR_SPATIAL *spatial = body ? (&body->spatial) : (&ambient->spatial);
    XASSERT(passing);

    ACTOR_SPATIAL *other_spatial = &passing->spatial;
    MODEL_BINDING *model = body ? (&body->model) : (&ambient->model);
    if (actor_update_camera_visibility(spatial, model->view_distance, 0x140000, 0x1C0000))
    {
        uint32 face;
        uint32 depth;
        uint32 vertex = collision_find_box_vertex(spatial->geometry.vertices, other_spatial->world_basis.values, other_spatial->geometry.vertices, 16, &face, &depth);
        if (vertex == 8)
            return 8;
        collision_box_face_basis(other_spatial->geometry.vertices, other_spatial->world_basis.values, face, normal, NULL);
        depth += 0x2000;
        vector3_scale_short(depth, normal, translation.values);
        actor_translate_bounds(body ? &body->model : &ambient->model, NULL, translation.values, 1);
        actor_face = vertex | 0x100;
        candidate_face = face | 0x200;
    }
    else
    {
        if (actor_overlap_bounds(spatial, other_spatial->geometry.vertices, &other_spatial->collision.heading, &actor_face, &candidate_face, translation.values))
            actor_translate_bounds(&passing->model, NULL, translation.values, 1);
        normal[0] = (uint16)-other_spatial->world_basis.values[3];
        normal[1] = (uint16)-other_spatial->world_basis.values[4];
        normal[2] = (uint16)-other_spatial->world_basis.values[5];
    }
    if (actor_face)
    {
        uint32 alignment = (uint32)fixed_mul(spatial->collision.heading_cosine, other_spatial->collision.heading_cosine);
        uint32 difference;
        uint32 separation;
        sint32 relative_speed;
        alignment += (uint32)fixed_mul(spatial->collision.heading_sine, other_spatial->collision.heading_sine);
        difference = other_spatial->position.x;
        difference -= spatial->position.x;
        separation = (uint32)(((sint64)spatial->direction.x) * (((sint32)(difference + (difference >> 31))) >> 1));
        difference = other_spatial->position.z;
        difference -= spatial->position.z;
        relative_speed = spatial->speed - ((uint32)fixed_mul(alignment, other_spatial->speed));
        separation += (uint32)(((sint64)spatial->direction.z) * (((sint32)(difference + (difference >> 31))) >> 1));
        if (((sint32)separation) > 0 && relative_speed <= 0 || ((sint32)separation) <= 0 && relative_speed >= 0)
            candidate_face = 0;
        if (actor_face && actor_apply_impact_response(body, ambient, normal, other_spatial->speed, other_spatial->direction.values, model == &passing->model, 0))
        {
            if (spatial->speed > 65918 || other_spatial->speed > 65918)
            {
                race_audio_play_positioned_sound(spatial->position.x, spatial->position.z, 19, 0);
            }
        }
    }
    if (((uint8)candidate_face) == 3)
    {
        uint32 state = passing->control.state.behavior_flags;
        if (!(state & 0x10))
            passing->control.state.behavior_flags = ((uint8)(state | 0x80));
        state = passing->control.state.behavior_flags | 0x10;
        passing->control.state.behavior_flags = ((uint8)state);
        return state;
    }
    return 3;
}

uint32 actor_resolve_normal_contact(ACTOR_SPATIAL *spatial, const ACTOR_DESCRIPTOR *descriptor, const sint16 normal[3], sint32 minimum)
{
    sint32 dot;
    uint32 near;
    uint32 backwards;
    uint32 zero_vertical = 0;
    sint32 contact;
    FUNCTION_MARKER(0x800A966C, "RASHCDG.BIN");
    XASSERT(spatial && descriptor);

    dot = vector3_dot(spatial->world_basis.values, normal);
    near = ((sint32)((dot < 0) ? (0 - ((uint32)dot)) : ((uint32)dot))) <= 45874;
    backwards = vector3_dot(spatial->direction.values, (spatial->world_basis.values + 6)) >> 31;
    if (near)
        zero_vertical = descriptor->state.tag >> 5 == 1;
    contact = collision_reflect_motion(normal, spatial->direction.values, &spatial->speed, spatial->movement.values, 5, minimum, zero_vertical);
    if (contact < 0)
        return 0;
    if (contact)
    {
        uint32 x = (uint16)spatial->direction.x;
        uint32 y = (uint16)spatial->direction.y;
        uint32 z = (uint16)spatial->direction.z;
        spatial->world_basis.values[6] = ((uint16)x);
        spatial->world_basis.values[7] = ((uint16)y);
        spatial->world_basis.values[8] = ((uint16)z);
        if (backwards)
        {
            spatial->world_basis.values[6] = ((uint16)(0 - x));
            spatial->world_basis.values[7] = ((uint16)(0 - y));
            spatial->world_basis.values[8] = ((uint16)(0 - z));
        }
        if (zero_vertical)
        {
            spatial->world_basis.values[6] = ((uint16)-spatial->world_basis.values[6]);
            spatial->world_basis.values[8] = ((uint16)-spatial->world_basis.values[8]);
            spatial->world_basis.values[7] = ((uint16)-spatial->world_basis.values[7]);
        }
        spatial->world_basis.values[1] = (uint16)0;
        spatial->world_basis.values[0] = spatial->world_basis.values[8];
        spatial->world_basis.values[2] = ((uint16)-spatial->world_basis.values[6]);
        if (!vector3_normalize(spatial->world_basis.values))
        {
            spatial->world_basis.values[0] = (uint16)4096;
            spatial->world_basis.values[2] = (uint16)0;
        }
        y = spatial->world_basis.values[7];
        xport_gte_write_control(0, spatial->world_basis.values[6]);
        z = spatial->world_basis.values[8];
        xport_gte_write_control(2, y);
        xport_gte_write_control(4, z);
        y = spatial->world_basis.values[1];
        z = spatial->world_basis.values[2];
        xport_gte_write_data(9, spatial->world_basis.values[0]);
        xport_gte_write_data(10, y);
        xport_gte_write_data(11, z);
        xport_gte_execute(0x178000C);
        x = xport_gte_read_data(9);
        y = xport_gte_read_data(10);
        z = xport_gte_read_data(11);
        spatial->world_basis.values[3] = ((uint16)x);
        spatial->world_basis.values[4] = ((uint16)y);
        spatial->world_basis.values[5] = ((uint16)z);
    }
    return (contact & near) ? 2 : 1;
}

uint32 collision_box_face_basis(const VEC3 *box, const sint16 basis[9], uint32 face, sint16 normal[3], sint32 corner[3])
{
    static const uint8 axes[6] = {0, 2, 0, 2, 1, 1};
    uint32 normal_component;
    const sint32 *origin;
    uint32 axis;
    int negate;
    FUNCTION_MARKER(0x800B675C, "RASHCDG.BIN");

    basis += 3 * (sint8)axes[face];
    negate = face < 2 || face == 5;
    for (axis = 0; axis < 3; ++axis)
    {
        normal_component = (uint16)basis[axis];
        if (negate)
            normal_component = 0 - normal_component;
        normal[axis] = (uint16)normal_component;
    }
    origin = box[negate ? 4 : 2].values;
    if (corner)
    {
        uint32 corner_component;
        for (axis = 0; axis < 3; ++axis)
        {
            corner_component = origin[axis];
            corner[axis] = corner_component;
        }
        return corner_component;
    }
    return normal_component;
}

uint32 collision_find_box_vertex(const VEC3 *points, const sint16 basis[9], const VEC3 *box, uint32 excluded_faces, uint32 *face, uint32 *depth)
{
    sint32 min_depth = 0x7FFF0000;
    uint32 vertex_idx;
    FUNCTION_MARKER(0x800B7030, "RASHCDG.BIN");
    *face = 6;
    for (vertex_idx = 0; vertex_idx < 8; ++vertex_idx)
    {
        uint32 plane_idx;
        for (plane_idx = 0; plane_idx < 6; ++plane_idx)
        {
            sint32 signed_axis = ((sint32)(0x002EDF31u << (28 - 4 * plane_idx))) >> 28;
            uint32 distance = vector3_dot_offset(points[vertex_idx].values, basis + 3 * ((uint32)(signed_axis < 0 ? -signed_axis : signed_axis) - 1), box[0x00606600u >> (4 * plane_idx) & 15u].values);
            if (signed_axis < 0)
                distance = 0 - distance;
            if (((sint32)distance) < 0)
                break;
            if (!(excluded_faces >> plane_idx & 1u) && ((sint32)distance) < min_depth)
            {
                *face = plane_idx;
                min_depth = distance;
            }
        }
        if (plane_idx == 6)
        {
            if (depth)
                *depth = min_depth;
            return vertex_idx;
        }
    }
    return 8;
}

typedef struct ROAD_PLANE_BOUNDS
{
    sint32 lateral_min, longitudinal_min, lateral_max, longitudinal_max;
} ROAD_PLANE_BOUNDS;

static void project_box_on_road_piece(const VEC3 *points, const ROAD_PIECE *piece, ROAD_PLANE_BOUNDS *bounds)
{
    uint32 vertex_order = 0x7520;
    FUNCTION_MARKER(0x800AA34C, "RASHCDG.BIN");
    bounds->longitudinal_min = 0x3FFF0000;
    bounds->lateral_min = 0x3FFF0000;
    bounds->longitudinal_max = 0xC0010000;
    bounds->lateral_max = 0xC0010000;
    for (uint32 sample_idx = 0; sample_idx < 4; ++sample_idx)
    {
        const sint32 *point = points[vertex_order & 3].values;
        sint32 lateral = vector3_dot_offset(point, piece->normal, piece->origin.values);
        sint32 longitudinal = vector3_dot_offset(point, piece->tangent, piece->origin.values);
        sint32 minimum = bounds->lateral_min;
        sint32 maximum = bounds->lateral_max;
        if (lateral < minimum)
            minimum = lateral;
        bounds->lateral_min = minimum;
        if (maximum < lateral)
            maximum = lateral;
        minimum = bounds->longitudinal_min;
        bounds->lateral_max = maximum;
        if (longitudinal < minimum)
            minimum = longitudinal;
        maximum = bounds->longitudinal_max;
        bounds->longitudinal_min = minimum;
        if (maximum < longitudinal)
            maximum = longitudinal;
        bounds->longitudinal_max = maximum;
        vertex_order >>= 4;
    }
}

uint32 actor_overlap_bounds(const ACTOR_SPATIAL *actor, const VEC3 *other_geometry, const uint32 *other_heading, uint32 *actor_face, uint32 *other_face, sint32 translation[3])
{
    const ROAD_PIECE *piece;
    ROAD_PLANE_BOUNDS actor_bounds;
    ROAD_PLANE_BOUNDS other_bounds;
    uint32 lateral_near_overlap;
    uint32 lateral_far_overlap;
    uint32 longitudinal_near_overlap;
    uint32 longitudinal_far_overlap;
    uint32 lateral_depth;
    uint32 longitudinal_depth;
    uint32 penetration;
    uint32 face;
    const sint16 *normal;
    uint32 angle;
    uint32 quadrant;
    int lateral_negative;
    int longitudinal_negative;
    FUNCTION_MARKER(0x800AA140, "RASHCDG.BIN");
    XASSERT(actor != NULL && other_geometry != NULL && other_heading != NULL);
    XASSERT(!(!actor || !other_geometry || !other_heading));

    piece = actor->route.state.piece_ref;
    XASSERT(piece);

    project_box_on_road_piece(actor->geometry.vertices, piece, &actor_bounds);
    project_box_on_road_piece(other_geometry, piece, &other_bounds);
    lateral_near_overlap = other_bounds.lateral_max - (uint32)actor_bounds.lateral_min;
    lateral_far_overlap = actor_bounds.lateral_max - (uint32)other_bounds.lateral_min;
    if (((sint32)lateral_near_overlap) < 0 || ((sint32)lateral_far_overlap) < 0)
    {
        *other_face = 0;
        *actor_face = 0;
        return 0;
    }
    longitudinal_near_overlap = other_bounds.longitudinal_max - (uint32)actor_bounds.longitudinal_min;
    longitudinal_far_overlap = actor_bounds.longitudinal_max - (uint32)other_bounds.longitudinal_min;
    if (((sint32)longitudinal_near_overlap) < 0 || ((sint32)longitudinal_far_overlap) < 0)
    {
        *other_face = 0;
        *actor_face = 0;
        return 0;
    }
    lateral_negative = ((sint32)lateral_near_overlap) < ((sint32)lateral_far_overlap);
    longitudinal_negative = ((sint32)longitudinal_near_overlap) < ((sint32)longitudinal_far_overlap);
    lateral_depth = lateral_negative ? lateral_near_overlap : lateral_far_overlap;
    longitudinal_depth = longitudinal_negative ? longitudinal_near_overlap : longitudinal_far_overlap;
    if (((sint32)lateral_depth) < ((sint32)longitudinal_depth))
    {
        penetration = lateral_negative ? (0 - lateral_depth) : lateral_depth;
        face = 2u * lateral_negative;
        normal = actor->route.state.piece_ref->normal;
    }
    else
    {
        penetration = longitudinal_negative ? (0 - longitudinal_depth) : longitudinal_depth;
        face = longitudinal_negative ? 3 : 1;
        normal = actor->route.state.piece_ref->tangent;
    }
    vector3_scale_short(penetration, normal, translation);
    angle = fixed_atan2_angle(piece->tangent[0] * 16, piece->tangent[2] * 16);
    quadrant = ((*other_heading - angle + 0x2000u & 0xFFFu) + 0x300u) >> 10;
    *other_face = face + quadrant & 3 | 0x200;
    quadrant = ((actor->collision.heading - angle + 0x2000 & 0xFFF) + 0x300) >> 10;
    *actor_face = (face ^ 2) + quadrant & 3 | 0x200;
    return 1;
}

static uint32 actor_pair_contact_state(RIDER_ACTOR *actor, RIDER_ACTOR *other, uint32 *linked, uint32 *angle, sint32 *forward_offset, sint32 *lateral_offset)
{
    uint32 state;
    uint32 limit;
    uint32 half;
    sint32 magnitude;
    uint32 mask;
    uint32 width;
    FUNCTION_MARKER(0x800ABE78, "RASHCDG.BIN");
    uint32 height_delta = actor->motion.spatial.position.y;
    height_delta -= other->motion.spatial.position.y;
    state = (((sint32)((sint32)height_delta < 0 ? (0 - height_delta) : height_delta)) < ((sint32)actor->motion.spatial.collision.height)) ? 4 : 0;
    if (state)
    {
        uint32 heading_delta = actor->motion.spatial.collision.heading;
        heading_delta = heading_delta - other->motion.spatial.collision.heading + 0x1000 & 0xFFF;
        if (((sint32)(heading_delta + (0x1000 - (heading_delta << 1) & ((sint32)(0x800 - heading_delta)) >> 31))) < 0x180)
            state += 8;
        *angle = heading_delta;
    }
    if (state == 12)
    {
        sint32 lateral_projection = vector3_dot_offset(other->motion.spatial.collision.origin.values, actor->motion.spatial.collision.basis.values, actor->motion.spatial.collision.origin.values);
        *lateral_offset = lateral_projection;
        mask = actor->motion.paired_rider && lateral_projection > 0;
        mask |= (other->motion.paired_rider ? ((uint32)lateral_projection >> 31) : 0) << 1;
        *linked = mask;
        limit = actor->motion.spatial.collision.half_length << 1;
        width = actor->motion.spatial.collision.half_width;
        limit += width << 2;
        half = ((sint32)(width + (width >> 31))) >> 1;
        sint32 lateral_snapshot = *lateral_offset;
        magnitude = (lateral_snapshot < 0 ? (0 - ((uint32)lateral_snapshot)) : (uint32)lateral_snapshot);
        if (mask & 1)
        {
            limit += actor->motion.paired_rider->motion.spatial.collision.half_width << 1;
            half += actor->motion.paired_rider->motion.spatial.collision.half_width + width;
        }
        else if (mask & 2)
        {
            limit += other->motion.paired_rider->motion.spatial.collision.half_width << 1;
            half += other->motion.spatial.collision.half_width + other->motion.paired_rider->motion.spatial.collision.half_width;
        }
        if (magnitude >= ((sint32)limit))
            return UINT32_MAX;
        if (((sint32)half) < magnitude)
            state = 13;
    }
    if (state == 13)
    {
        sint32 forward_projection = vector3_dot_offset(other->motion.spatial.collision.origin.values, (actor->motion.spatial.collision.basis.values + 6), actor->motion.spatial.collision.origin.values);
        *forward_offset = forward_projection;
        mask = (*linked);
        if (mask & 3)
        {
            RIDER_ACTOR *partner = ((mask & 1) ? actor : other)->motion.paired_rider;
            width = other->motion.spatial.collision.half_length;
            width += partner->motion.spatial.collision.half_length;
            uint32 weighted_length = (width << 3) - width;
            if (((sint32)weighted_length) < 0)
                weighted_length += 7;
            limit = ((sint32)weighted_length) >> 3;
        }
        else
        {
            width = actor->motion.spatial.collision.half_length;
            width += other->motion.spatial.collision.half_length;
            uint32 weighted_length = (width << 3) + width;
            if (((sint32)weighted_length) < 0)
                weighted_length += 15;
            limit = ((sint32)weighted_length) >> 4;
        }
        sint32 forward_snapshot = *forward_offset;
        if (((sint32)(forward_snapshot < 0 ? (0 - ((uint32)forward_snapshot)) : (uint32)forward_snapshot)) < ((sint32)limit))
            state = 15;
    }
    if (state == 15)
    {
        uint32 speed_delta = actor->motion.spatial.speed;
        speed_delta -= other->motion.spatial.speed;
        if (((sint32)((sint32)speed_delta < 0 ? (0 - speed_delta) : speed_delta)) <= 0xEFFFF)
            state = 31;
    }
    return state;
}

static uint32 rider_pair_impulse_normal(const RIDER_ACTOR *actor, const RIDER_ACTOR *other, sint16 output[3])
{
    uint32 response_ratio;
    uint32 weighted_other_speed;
    sint32 summed_velocity[3];
    uint32 axis;
    uint32 normalized_component = 0;
    FUNCTION_MARKER(0x800B5B48, "RASHCDG.BIN");
    response_ratio = other->motion.spatial.mass;
    response_ratio = fixed_unsigned_ratio(response_ratio, actor->motion.spatial.mass);
    weighted_other_speed = (uint32)fixed_mul(other->motion.spatial.speed, response_ratio);
    for (axis = 0; axis < 3; ++axis)
    {
        uint32 actor_velocity = (uint32)fixed_mul(actor->motion.spatial.speed, actor->motion.spatial.direction.values[axis] * 16);
        uint32 other_velocity = (uint32)fixed_mul(weighted_other_speed, other->motion.spatial.direction.values[axis] * 16);
        summed_velocity[axis] = actor_velocity + other_velocity;
    }
    while ((sint32)(summed_velocity[0] < 0 ? (0 - ((uint32)summed_velocity[0])) : (uint32)summed_velocity[0]) > 0x5A8000 || (sint32)(summed_velocity[1] < 0 ? (0 - ((uint32)summed_velocity[1])) : (uint32)summed_velocity[1]) > 0x5A8000 || (sint32)(summed_velocity[2] < 0 ? (0 - ((uint32)summed_velocity[2])) : (uint32)summed_velocity[2]) > 0x5A8000)
    {
        summed_velocity[0] >>= 1;
        summed_velocity[1] >>= 1;
        summed_velocity[2] >>= 1;
    }
    uint32 length_sq = (uint32)fixed_mul(summed_velocity[0], summed_velocity[0]) + (uint32)fixed_mul(summed_velocity[1], summed_velocity[1]);
    length_sq += (uint32)fixed_mul(summed_velocity[2], summed_velocity[2]);
    uint32 length = fixed_sqrt12(length_sq);
    uint32 scaled_length = length << 2;
    uint32 normalization_denominator = ((sint32)scaled_length >> 1) + ((sint32)(scaled_length - 2) >> 31);
    uint32 reciprocal = normalization_denominator ? 0x80000000 / normalization_denominator : UINT32_MAX;
    for (axis = 0; axis < 3; ++axis)
    {
        normalized_component = (sint32)(uint32)fixed_mul(reciprocal, summed_velocity[axis]) >> 4;
        output[axis] = (uint16)normalized_component;
    }
    return normalized_component;
}

static uint32 contact_pair_index(const RIDER_ACTOR *actor, const RIDER_ACTOR *other, uint32 count)
{
    uint32 index = 0;
    if (((sint32)count) > 0)
    {
        XASSERT(count <= COLLISION_CONTACT_COUNT);

        uint32 identity = actor->motion.descriptor.state.tag;
        do
        {
            COLLISION_CONTACT *pair = collision_state.contacts + index;
            if ((uint32)pair->actor_id == identity)
            {
                if ((uint32)pair->other_id == (uint32)other->motion.descriptor.state.tag)
                    break;
            }
            if ((uint32)pair->actor_id == other->motion.descriptor.state.tag)
            {
                if (pair->other_id == identity)
                    break;
            }
            ++index;
        } while (((sint32)index) < ((sint32)count));
    }
    return index;
}

static void contact_direction(RIDER_ACTOR *actor)
{
    uint32 angle = fixed_atan2_angle((uint32)actor->motion.spatial.direction.x << 4, (uint32)actor->motion.spatial.direction.z << 4);
    uint32 cosine;
    actor->motion.spatial.collision.heading = angle;
    cosine = (uint32)((sint16)rcos(angle & 0xFFF)) << 4;
    actor->motion.spatial.collision.heading_cosine = cosine;
    actor->motion.spatial.collision.heading_sine = ((uint32)((sint16)rsin(actor->motion.spatial.collision.heading & 0xFFF))) << 4;
}

static uint32 resolve_riders(RIDER_ACTOR *primary_rider, RIDER_ACTOR *other, uint32 propagated)
{
    uint32 linked = 0;
    uint32 angle = 0;
    sint32 forward_offset = 0;
    sint32 lateral_offset = 0;
    uint32 actor_face;
    uint32 other_face;
    VEC3 translation;
    uint32 power = 0;
    RIDER_ACTOR *selected;
    RIDER_ACTOR *partner;
    uint32 selected_face;
    uint32 partner_face;
    uint32 count;
    uint32 index;
    uint32 kind;
    uint32 direction_flags;
    FUNCTION_MARKER(0x800AB7A0, "RASHCDG.BIN");
    direction_flags = rider_update_displacement_motion(primary_rider);
    direction_flags |= rider_update_displacement_motion(other) << 1;
    if (actor_update_camera_visibility(&primary_rider->motion.spatial, primary_rider->motion.model.view_distance, 0x140000, 0x1C0000))
    {
        uint32 identity;
        other->motion.spatial.participation_flags.word |= 12;
        identity = other->motion.descriptor.state.tag;
        if (identity < cur_session->player_count)
        {
            uint32 linked_player = (identity == 1) & (collision_state.player_links[0] >> 2 & 1);
            RIDER_ACTOR *player = rider_actor_roots.secondary;
            uint32 encoded = identity - (linked_player - 1);
            uint32 actor_identity = primary_rider->motion.descriptor.state.tag;
            XASSERT((actor_identity >> 4) < COLLISION_PLAYER_MASK_COUNT);

            uint32 *player_links = &collision_state.player_links[actor_identity >> 4];
            uint32 flags = *player_links;
            uint32 player_bit = other == player && !linked_player;
            *player_links = flags | encoded << (2 * (actor_identity & 15));
            collision_state.player_links[0] |= player_bit << 3;
        }
        identity = primary_rider->motion.descriptor.state.tag;
        XASSERT((identity >> 4) < COLLISION_PLAYER_MASK_COUNT);

        count = collision_state.prev_player_links[identity >> 4];
        count = count >> (2 * (identity & 15)) & 3u;
        index = collision_state.propagation_mask;
        if (count)
            index |= 1u << (identity & 31);
        collision_state.propagation_mask = index;
        identity = other->motion.descriptor.state.tag;
        XASSERT((identity >> 4) < COLLISION_PLAYER_MASK_COUNT);

        count = collision_state.prev_player_links[identity >> 4];
        count = count >> (2 * (identity & 15)) & 3u;
        index = collision_state.propagation_mask;
        if (count)
            index |= 1u << (identity & 31);
        collision_state.propagation_mask = index;
        if (!propagated)
        {
            count = collision_state.contact_count;
            if (((sint32)count) > 0 && contact_pair_index(primary_rider, other, count) < count)
                return 0;
        }
        index = actor_pair_contact_state(primary_rider, other, &linked, &angle, &forward_offset, &lateral_offset);
        kind = (index == 31) + 1;
        if (index == UINT32_MAX)
            return 0;
    }
    else
    {
        if (direction_flags & 1)
            contact_direction(primary_rider);
        if (direction_flags & 2)
            contact_direction(other);
        kind = 0;
    }
    if (kind == 2)
    {
        RIDER_ACTOR *owner = actor_project_pair_contact(primary_rider, other, linked, angle, forward_offset, lateral_offset, &actor_face, &other_face, translation.values);
        selected = owner;
    }
    else if (kind == 1)
    {
        {
            ACTOR_SWEEP_RESULT contact = actor_sweep_pair(other, &primary_rider->motion.spatial, &primary_rider->motion.descriptor, primary_rider, &other_face, &actor_face, translation.values, &power);
            selected = contact.rider ? contact.rider : (contact.other ? primary_rider : NULL);
        }
        if (primary_rider->motion.paired_rider && !selected)
        {
            ACTOR_SWEEP_RESULT contact = actor_sweep_pair(primary_rider, &other->motion.spatial, &other->motion.descriptor, other, &actor_face, &other_face, translation.values, &power);
            selected = contact.rider ? contact.rider : (contact.other ? other : NULL);
        }
    }
    else
        selected = actor_overlap_bounds(&other->motion.spatial, primary_rider->motion.spatial.geometry.vertices, &primary_rider->motion.spatial.collision.heading, &other_face, &actor_face, translation.values) ? primary_rider : 0;
    if (!actor_face && !other_face)
        return 0;
    XASSERT(selected);

    if (!selected->list_node.next)
        selected = selected->motion.paired_rider;
    XASSERT(selected);

    if (selected == primary_rider)
    {
        partner = other;
        partner_face = other_face;
        selected_face = actor_face;
    }
    else
    {
        partner = primary_rider;
        selected_face = other_face;
        partner_face = actor_face;
    }
    if (!propagated)
        actor_translate_bounds(&selected->motion.model, NULL, translation.values, 1);
    if (!kind)
    {
        apply_rider_response(selected, partner, selected_face, partner_face);
        return 0;
    }
    if (((sint32)power) > 0)
    {
        sint16 normal[3];
        VEC3 delta;
        rider_pair_impulse_normal(partner, selected, normal);
        vector3_scale_short(((uint32)fixed_mul(partner->motion.speed, power)), normal, delta.values);
        actor_translate_bounds(&primary_rider->motion.model, NULL, delta.values, 1);
        actor_translate_bounds(&other->motion.model, NULL, delta.values, 1);
        primary_rider->motion.impact_state = ((power < primary_rider->motion.impact_state) ? primary_rider->motion.impact_state : power);
        other->motion.impact_state = (power < other->motion.impact_state) ? other->motion.impact_state : power;
    }
    index = contact_pair_index(selected, partner, collision_state.contact_count);
    if (index >= 8)
    {
        apply_rider_response(selected, partner, selected_face, partner_face);
        return 1;
    }
    if (propagated && ((sint32)index) < ((sint32)collision_state.contact_count))
        return 1;
    {
        COLLISION_CONTACT *pair = collision_state.contacts + index;
        uint32 flags;
        uint32 partner_identity;
        pair->actor_id = selected->motion.descriptor.state.tag;
        pair->translation.x = translation.x;
        pair->translation.y = translation.y;
        collision_state.contact_count += 1;
        pair->translation.z = translation.z;
        partner_identity = partner->motion.descriptor.state.tag;
        pair->faces = selected_face | partner_face << 16;
        flags = collision_state.propagation_mask;
        pair->other_id = ((uint16)partner_identity);
        if (flags & 1u << ((uint32)selected->motion.descriptor.state.tag & 31))
            propagate_motion(selected, translation.values, partner->motion.descriptor.state.tag);
    }
    return 1;
}

static uint32 propagate_motion(RIDER_ACTOR *actor, const sint32 delta[3], uint32 excluded)
{
    FUNCTION_MARKER(0x800A7AB4, "RASHCDG.BIN");
    return propagate_motion_count(actor, delta, excluded, actor_pool_state[0].active_count);
}

static uint32 propagate_motion_count(RIDER_ACTOR *actor, const sint32 delta[3], uint32 excluded, uint32 initial_count)
{
    uint32 index = 0;
    FUNCTION_MARKER(0x800A7ABC, "RASHCDG.BIN");
    if (((sint32)initial_count) <= 0)
        return initial_count;
    do
    {
        uint32 identity = actor->motion.descriptor.state.tag;
        if (index != identity && index != (excluded & 0xFFFF))
        {
            XASSERT((index >> 4) < COLLISION_PLAYER_MASK_COUNT);

            uint32 flags = collision_state.prev_player_links[index >> 4];
            uint32 actor_flags;
            identity = actor->motion.descriptor.state.tag;
            flags >>= 2 * (index & 15);
            XASSERT((identity >> 4) < COLLISION_PLAYER_MASK_COUNT);

            actor_flags = collision_state.prev_player_links[identity >> 4];
            actor_flags = actor_flags >> (2 * (identity & 15)) & 3u;
            if (flags & actor_flags)
            {
                XASSERT(actor_pool_state[0].allocation.reservation && index < actor_pool_state[0].capacity && index < RIDER_ACTOR_LIMIT);

                RIDER_ACTOR *candidate = &rider_actors[index];
                uint32 has_contact;
                if (index < identity)
                    has_contact = resolve_riders(actor, candidate, 1);
                else
                    has_contact = resolve_riders(candidate, actor, 1);
                if (has_contact)
                    actor_translate_bounds(&candidate->motion.model, NULL, delta, 1);
            }
        }
        index = index + 1 & 0xFFFF;
    } while (((sint32)index) < ((sint32)actor_pool_state[0].active_count));
    return 0;
}

static uint32 contact_side(uint32 alignment, uint32 actor_side, uint32 other_mode)
{
    FUNCTION_MARKER(0x800AC56C, "RASHCDG.BIN");
    if (((sint32)alignment) > 56754)
        return other_mode < 4 ? other_mode ^ 2 : 4;
    if (((sint32)alignment) < -56754)
        return other_mode;
    return actor_side & 2 ? 3 : 1;
}

static void contact_player_feedback(RIDER_ACTOR *actor, uint32 difference)
{
    sint32 impact_speed;
    if ((uint32)actor->motion.descriptor.state.tag >= cur_session->player_count)
        return;
    if (rider_body_require(actor->motion.body)->mode >= 2)
        return;
    if (session_state.race_control.demo_mode)
        return;
    impact_speed = actor->motion.spatial.speed;
    if (actor->motion.mode_flags & 0x20D)
        impact_speed = difference;
    rider_collision_feedback(actor, NULL, impact_speed, 0x165A1C, 1);
}

static void apply_rider_response(RIDER_ACTOR *primary_rider, RIDER_ACTOR *other, uint32 actor_face, uint32 other_face)
{
    uint32 actor_side = 8;
    uint32 other_side = 8;
    uint32 actor_mode = 6;
    uint32 other_mode = 6;
    uint32 high_speed;
    uint32 alignment;
    sint32 response;
    sint16 normal[3];
    FUNCTION_MARKER(0x800AC130, "RASHCDG.BIN");
    if (!(primary_rider->motion.mode_flags & 1) && !(other->motion.mode_flags & 1))
    {
        if (rider_support_is_actor(&primary_rider->pose.ground_ref, &other->motion.descriptor))
            return;
        if (rider_support_is_actor(&other->pose.ground_ref, &primary_rider->motion.descriptor))
            return;
    }
    high_speed = primary_rider->motion.spatial.speed > 65918;
    if (!high_speed)
        high_speed = other->motion.spatial.speed > 65918;
    if (!((uint16)rider_body_require(primary_rider->motion.body)->action_selection) || primary_rider->motion.mode_flags & 14 || !((uint16)rider_body_require(other->motion.body)->action_selection) || other->motion.mode_flags & 14)
        return;
    if (other_face & 0x200)
    {
        if (actor_face & 0x200)
            actor_mode = actor_face & 255;
        else
            actor_side = actor_face & 255;
        other_mode = other_face & 255;
        collision_box_face_basis(other->motion.spatial.geometry.vertices, other->motion.spatial.world_basis.values, other_mode, normal, NULL);
    }
    else
    {
        actor_mode = actor_face & 255;
        collision_box_face_basis(primary_rider->motion.spatial.geometry.vertices, primary_rider->motion.spatial.world_basis.values, actor_mode, normal, NULL);
        other_side = other_face & 255;
        normal[0] = (uint16)-normal[0];
        normal[1] = (uint16)-normal[1];
        normal[2] = (uint16)-normal[2];
    }
    if (!rider_resolve_pair_response(primary_rider, other, actor_face, other_face, normal))
        return;
    alignment = (uint32)fixed_mul(primary_rider->motion.spatial.collision.heading_cosine, other->motion.spatial.collision.heading_cosine);
    alignment += (uint32)fixed_mul(primary_rider->motion.spatial.collision.heading_sine, other->motion.spatial.collision.heading_sine);
    uint32 other_projected_speed = (uint32)fixed_mul(alignment, other->motion.spatial.speed);
    sint32 actor_speed_delta = primary_rider->motion.spatial.speed - other_projected_speed;
    uint32 actor_impact_speed = actor_speed_delta < 0 ? (0 - ((uint32)actor_speed_delta)) : (uint32)actor_speed_delta;
    if (actor_mode == 6)
        actor_mode = contact_side(alignment, actor_side, other_mode);
    rider_apply_collision_damage(primary_rider, actor_impact_speed, other->motion.spatial.mass, primary_rider->motion.spatial.mass, actor_mode);
    if (high_speed)
        contact_player_feedback(primary_rider, actor_impact_speed);
    uint32 actor_projected_speed = (uint32)fixed_mul(alignment, primary_rider->motion.spatial.speed);
    sint32 other_speed_delta = other->motion.spatial.speed - actor_projected_speed;
    uint32 other_impact_speed = other_speed_delta < 0 ? (0 - ((uint32)other_speed_delta)) : (uint32)other_speed_delta;
    if (other_mode == 6)
        other_mode = contact_side(alignment, other_side, actor_mode);
    response = rider_apply_collision_damage(other, other_impact_speed, primary_rider->motion.spatial.mass, other->motion.spatial.mass, other_mode);
    if (high_speed)
    {
        uint32 sound;
        if (response >= 3)
            sound = 48;
        else if (response >= 2)
            sound = 18;
        else
            sound = ((5 * (runtime_frame_sample() & 255u)) >> 8) + 50;
        race_audio_play_positioned_sound(other->motion.spatial.position.x, other->motion.spatial.position.z, sound, 0);
        contact_player_feedback(other, other_impact_speed);
    }
    packed_rider_list_insert(other->motion.descriptor.state.tag, &primary_rider->contact.contact_ids);
    packed_rider_list_insert(primary_rider->motion.descriptor.state.tag, &other->contact.contact_ids);
}

static uint32 find_swept_vertex(const VEC3 *points, const sint16 direction[3], sint32 distance, const VEC3 *box, const sint16 basis[9], uint32 excluded_faces, uint32 *face, uint32 *depth)
{
    uint8 candidate_vertices[8];
    uint8 candidate_faces[8];
    uint32 distances[8];
    sint16 reverse[3];
    uint32 count = 0;
    uint32 vertex;
    uint32 index;
    uint32 best = 0;

    FUNCTION_MARKER(0x800B71AC, "RASHCDG.BIN");
    for (vertex = 0; vertex < 8; ++vertex)
    {
        uint32 side;
        for (side = 0; side < 6; ++side)
        {
            if (!(excluded_faces & 1u << side))
            {
                sint32 axis = ((sint32)(0x2EDF31u << (28 - 4 * side))) >> 28;
                const sint16 *normal = basis + 3 * ((uint32)(axis < 0 ? -axis : axis) - 1);
                const sint32 *corner = box[0x606600u >> (4 * side) & 15u].values;
                uint32 plane_distance = vector3_dot_offset(points[vertex].values, normal, corner);
                if (axis < 0)
                    plane_distance = 0 - plane_distance;
                if (((sint32)plane_distance) < 0)
                    break;
            }
        }
        if (side == 6)
            candidate_vertices[count++] = (uint8)vertex;
    }
    if (!count)
        return 8;
    for (index = 0; index < 3; ++index)
    {
        uint32 direction_component = direction[index];
        if (distance >= 0)
            direction_component = 0 - direction_component;
        reverse[index] = (uint16)direction_component;
    }
    for (index = 0; index < 8; ++index)
    {
        candidate_faces[index] = 6;
    }
    for (index = 0; index < count; ++index)
    {
        uint32 side;
        distances[index] = 0x100000;
        for (side = 0; side < 6; ++side)
        {
            if (!(excluded_faces & 1u << side))
            {
                sint32 axis = ((sint32)(0x2EDF31u << (28 - 4 * side))) >> 28;
                const sint16 *normal = basis + 3 * ((uint32)(axis < 0 ? -axis : axis) - 1);
                const sint32 *corner = box[0x606600u >> (4 * side) & 15u].values;
                uint32 intersection_distance = plane_intersection_scale(points[candidate_vertices[index]].values, reverse, normal, corner);
                if (((sint32)intersection_distance) > -2048)
                {
                    if (((sint32)intersection_distance) <= 2048)
                        intersection_distance = 2048;
                    if (((sint32)intersection_distance) < ((sint32)distances[index]))
                    {
                        distances[index] = intersection_distance;
                        candidate_faces[index] = (uint8)side;
                    }
                }
            }
        }
    }
    for (index = 1; index < count; ++index)
    {
        if (((sint32)distances[best]) < ((sint32)distances[index]))
            best = index;
    }
    *face = candidate_faces[best];
    *depth = distances[best];
    return candidate_vertices[best];
}

static void extract_box_face(const VEC3 *points, const sint16 basis[9], uint32 face, VEC3 *face_vertices, sint16 planes[12])
{
    static const uint8 face_vertex_indices[6][4] = {
        {3, 0, 4, 7},
        {0, 1, 5, 4},
        {1, 2, 6, 5},
        {2, 3, 7, 6},
        {1, 0, 3, 2},
        {4, 5, 6, 7},
    };
    uint32 u_axis_idx;
    uint32 v_axis_idx;
    uint32 u_plane_idx;
    uint32 v_plane_idx;
    uint32 component_idx;
    uint32 u_y;
    uint32 u_x;
    uint32 u_z;
    uint32 v_x;
    uint32 v_y;
    uint32 v_z;
    uint32 basis_v_z;

    FUNCTION_MARKER(0x800B7810, "RASHCDG.BIN");
    if (face >= 6)
        return;
    for (component_idx = 0; component_idx < 12; ++component_idx)
    {
        face_vertices[component_idx / 3].values[component_idx % 3] = points[face_vertex_indices[face][component_idx / 3]].values[component_idx % 3];
    }
    u_axis_idx = face < 4 ? 1 : 2;
    v_axis_idx = face == 0 || face == 2 ? 2 : 0;
    for (component_idx = 0; component_idx < 3; ++component_idx)
    {
        planes[component_idx] = basis[3 * u_axis_idx + component_idx];
    }
    planes[6] = basis[3 * u_axis_idx];
    planes[7] = basis[1 + 3 * u_axis_idx];
    u_y = (uint16)planes[(face < 4 ? 1 : 7)];
    planes[8] = basis[2 + 3 * u_axis_idx];
    for (component_idx = 0; component_idx < 3; ++component_idx)
    {
        planes[3 + component_idx] = basis[3 * v_axis_idx + component_idx];
    }
    planes[9] = basis[3 * v_axis_idx];
    planes[10] = basis[1 + 3 * v_axis_idx];
    basis_v_z = (uint16)basis[2 + 3 * v_axis_idx];
    u_plane_idx = face < 4 ? 0 : 6;
    v_plane_idx = face == 0 || face == 3 || face == 4 ? 9 : 3;
    u_x = (uint16)planes[u_plane_idx];
    planes[1 + u_plane_idx] = (uint16)(0 - u_y);
    v_x = (uint16)planes[v_plane_idx];
    planes[u_plane_idx] = (uint16)(0 - u_x);
    u_z = (uint16)planes[2 + u_plane_idx];
    planes[v_plane_idx] = (uint16)(0 - v_x);
    v_z = v_plane_idx == 9 ? basis_v_z : (uint16)planes[2 + v_plane_idx];
    planes[11] = (uint16)basis_v_z;
    planes[2 + u_plane_idx] = (uint16)(0 - u_z);
    v_y = (uint16)planes[1 + v_plane_idx];
    planes[2 + v_plane_idx] = (uint16)(0 - v_z);
    planes[1 + v_plane_idx] = (uint16)(0 - v_y);
}

static uint32 point_in_planes(const sint32 point[3], const VEC3 *vertices, const sint16 planes[], sint32 count, uint32 tolerance)
{
    sint32 plane_idx;
    FUNCTION_MARKER(0x800B6D70, "RASHCDG.BIN");
    for (plane_idx = 0; plane_idx < count; ++plane_idx)
    {
        if (((sint32)vector3_dot_offset(point, planes, vertices->values)) < (sint32)(0 - tolerance))
            return 0;
        ++vertices;
        planes += 3;
    }
    return 1;
}

static uint32 sweep_box(const VEC3 *points, const sint16 direction[3], sint32 distance, const VEC3 *box, const sint16 basis[9], uint32 excluded_faces, uint32 *face, uint32 *depth)
{
    VEC3 face_vertices[6][4];
    sint16 planes[6][12];
    sint16 reverse[3];
    sint16 outward[3];
    VEC3 projected;
    uint32 current_face;
    uint32 running_vertex = 8;
    uint32 running_depth = 0;
    uint32 saved_vertex = 8;
    uint32 saved_face = 6;
    uint32 saved_depth = 0;
    uint32 magnitude = distance < 0 ? 0 - (uint32)distance : (uint32)distance;
    uint32 axis;
    FUNCTION_MARKER(0x800B74F0, "RASHCDG.BIN");
    for (axis = 0; axis < 3; ++axis)
    {
        uint16 direction_component = direction[axis];
        reverse[axis] = distance < 0 ? direction_component : (uint16)(0 - (uint32)direction_component);
    }
    for (current_face = 0; current_face < 6; ++current_face)
    {
        const sint32 *corner;
        sint32 vertex;
        if (excluded_faces >> current_face & 1u)
            continue;
        extract_box_face(box, basis, current_face, face_vertices[current_face], planes[current_face]);
        collision_box_face_basis(box, basis, current_face, outward, NULL);
        corner = box[0x606600u >> (4 * current_face) & 15u].values;
        outward[0] = (uint16)-outward[0];
        outward[2] = (uint16)-outward[2];
        outward[1] = (uint16)-outward[1];
        for (vertex = 7; vertex >= 0; --vertex)
        {
            const sint32 *position = points[(uint32)vertex].values;
            uint32 contact_depth;
            if (((sint32)vector3_dot_offset(position, outward, corner)) < 0)
                continue;
            contact_depth = plane_intersection_scale(position, reverse, outward, corner);
            if (((sint32)contact_depth) < -2048 || ((sint32)(magnitude + 2048)) < ((sint32)contact_depth))
                continue;
            vector3_add_scaled(position, reverse, 0 - contact_depth, projected.values);
            if (!point_in_planes(projected.values, face_vertices[current_face], planes[current_face], 4, 2048))
                continue;
            if (((sint32)contact_depth) <= 2048)
                contact_depth = 2048;
            if (((sint32)running_depth) < ((sint32)contact_depth))
            {
                running_depth = contact_depth;
                running_vertex = vertex;
            }
        }
        if (running_vertex < 8)
        {
            if (((sint32)vector3_dot(outward, reverse)) < 4097)
            {
                *face = current_face;
                *depth = running_depth;
                return running_vertex;
            }
            saved_face = current_face;
            saved_vertex = running_vertex;
            saved_depth = running_depth;
        }
    }
    *face = saved_face;
    *depth = saved_depth;
    return saved_vertex;
}

ACTOR_SWEEP_RESULT actor_sweep_pair(RIDER_ACTOR *actor, ACTOR_SPATIAL *other, const ACTOR_DESCRIPTOR *other_descriptor, RIDER_ACTOR *other_rider, uint32 *actor_face, uint32 *other_face, sint32 translation[3], uint32 *power)
{
    ACTOR_SPATIAL *groups[4];
    const ACTOR_DESCRIPTOR *descriptors[4];
    RIDER_ACTOR *group_riders[4];
    RIDER_ACTOR *paired;
    ACTOR_SWEEP_RESULT contact = {NULL, 0};
    ACTOR_SPATIAL *primary;
    sint16 normal[3];
    uint32 saved_translation[3];
    uint32 relative_actor;
    uint32 relative_other;
    uint32 actor_distance;
    uint32 other_distance;
    uint32 step_time;
    ACTOR_SPATIAL *selected = NULL;
    uint32 selected_vertex = 8;
    uint32 selected_face = 6;
    uint32 saved_vertex = 8;
    uint32 saved_face = 6;
    ACTOR_SPATIAL *saved_actor = NULL;
    ACTOR_SPATIAL *saved_other = NULL;
    sint32 saved_depth = 0;
    uint32 depth = 0;
    uint32 pass_count;
    uint32 step = 0;
    uint32 kind;
    sint32 dot;
    uint32 lateral_separation;
    uint32 actor_speed;
    sint32 speed;
    uint32 time;
    sint32 steps;
    uint32 axis;
    int searching = 1;
    FUNCTION_MARKER(0x800AAD30, "RASHCDG.BIN");
    XASSERT(actor && other && other_descriptor);

    XASSERT((other_descriptor->state.tag >> 5) != 0 || other_rider);

    paired = actor->motion.paired_rider;
    primary = &actor->motion.spatial;
    *other_face = 0;
    *actor_face = 0;
    ACTOR_SPATIAL *other_spatial = other;
    sint32 height_delta = actor->motion.spatial.position.y - other_spatial->position.y;
    if ((sint32)(height_delta < 0 ? (0 - ((uint32)height_delta)) : (uint32)height_delta) > 0x140000)
        return contact;
    groups[0] = primary;
    groups[1] = other;
    groups[2] = paired ? (&paired->motion.spatial) : (NULL);
    groups[3] = other;
    descriptors[0] = &actor->motion.descriptor;
    descriptors[1] = other_descriptor;
    descriptors[2] = paired ? (&paired->motion.descriptor) : (NULL);
    descriptors[3] = other_descriptor;
    group_riders[0] = actor;
    group_riders[1] = other_rider;
    group_riders[2] = paired;
    group_riders[3] = other_rider;
    pass_count = 2u << (actor->motion.paired_rider != 0 && actor->list_node.next != 0);
    dot = vector3_dot(actor->motion.spatial.direction.values, other_spatial->direction.values);
    actor_speed = actor->motion.spatial.speed;
    relative_actor = actor_speed - ((uint32)fixed_mul(dot, other_spatial->speed));
    speed = relative_actor;
    if (other_spatial->speed < ((sint32)actor_speed) && ((sint32)relative_actor) < ((sint32)actor_speed) || other_spatial->speed >= ((sint32)actor_speed) && ((sint32)relative_actor) < other_spatial->speed)
    {
        speed = (other_spatial->speed < actor->motion.spatial.speed) ? (uint32)actor->motion.spatial.speed : (uint32)other_spatial->speed;
    }
    steps = ((sint32)((((sint32)(((uint32)fixed_mul(collision_state.time_step, speed)) + 0x8000)) >> 16) * 3u)) / 4;
    if (steps < 1)
        steps = 1;
    if (steps > 4)
        steps = 4;
    step_time = collision_state.time_step;
    if (steps >= 2)
    {
        time = step_time;
        step_time = ((sint32)time) / steps;
        vector3_scale_short(((uint32)fixed_mul(actor->motion.spatial.speed, step_time - time)), actor->motion.spatial.direction.values, translation);
        actor_translate_vectors(primary->position.values, primary->geometry.vertices, &actor->motion.descriptor.state.tag, actor, translation);
        vector3_scale_short(((uint32)fixed_mul(other_spatial->speed, step_time - collision_state.time_step)), other_spatial->direction.values, translation);
        actor_translate_vectors(other->position.values, other->geometry.vertices, &other_descriptor->state.tag, other_rider, translation);
    }
    actor_distance = (uint32)fixed_mul(step_time, relative_actor);
    dot = vector3_dot(other_spatial->direction.values, actor->motion.spatial.direction.values);
    relative_other = other_spatial->speed - ((uint32)fixed_mul(dot, actor->motion.spatial.speed));
    other_distance = (uint32)fixed_mul(step_time, relative_other);
    for (;;)
    {
        uint32 pass = 0;
        do
        {
            ACTOR_SPATIAL *candidate = groups[pass + 3 & 3];
            uint32 distance = (pass & 1) ? other_distance : actor_distance;
            uint32 relative = (pass & 1) ? relative_other : relative_actor;
            uint32 excluded = 0;
            sint32 sweep;
            uint32 allowance;
            uint32 alignment;
            selected = groups[pass];
            ACTOR_SPATIAL *selected_spatial = selected;
            const ACTOR_DESCRIPTOR *selected_descriptor = descriptors[pass];
            const ACTOR_DESCRIPTOR *candidate_descriptor = descriptors[pass + 3 & 3];
            RIDER_ACTOR *selected_rider = group_riders[pass];
            ACTOR_SPATIAL *candidate_spatial = candidate;
            kind = candidate_descriptor->state.tag >> 5;
            if (kind == 3)
            {
                excluded = 0x10;
                if (!(selected_descriptor->state.tag >> 5) && !(selected_rider->motion.mode_flags & 0x600))
                    excluded = 0x30;
            }
            if (((sint32)((sint32)relative < 0 ? (0 - relative) : relative)) < (sint32)((kind == 0 || kind == 3) ? (((((sint32)candidate_spatial->collision.half_width) < ((sint32)candidate_spatial->collision.half_length)) ? candidate_spatial->collision.half_width : candidate_spatial->collision.half_length) * 20) : 0))
            {
                sweep = ((uint32)fixed_mul(selected_spatial->collision.heading_sine, candidate_spatial->previous_position.x - selected_spatial->previous_position.x)) + ((uint32)fixed_mul(selected_spatial->collision.heading_cosine, candidate_spatial->previous_position.z - selected_spatial->previous_position.z));
                selected_vertex = find_swept_vertex(selected_spatial->geometry.vertices, selected_spatial->direction.values, sweep, candidate_spatial->geometry.vertices, candidate_spatial->world_basis.values, excluded, &selected_face, &depth);
            }
            else
            {
                sweep = distance;
                selected_vertex = sweep_box(selected_spatial->geometry.vertices, selected_spatial->direction.values, sweep, candidate_spatial->geometry.vertices, candidate_spatial->world_basis.values, excluded, &selected_face, &depth);
            }
            if (selected_vertex < 8)
            {
                searching = 0;
                collision_box_face_basis(candidate_spatial->geometry.vertices, candidate_spatial->world_basis.values, selected_face, normal, NULL);
                alignment = vector3_dot(normal, selected_spatial->direction.values);
                if (sweep < 0)
                    alignment = 0 - alignment;
                allowance = selected_spatial->collision.half_length;
                if (((sint32)allowance) >= ((sint32)distance))
                {
                    uint32 numerator = distance;
                    uint32 denominator = allowance;
                    int negate = 0;
                    if (((sint32)distance) <= 0)
                    {
                        numerator = 0 - distance;
                        if (((sint32)allowance) <= 0)
                            denominator = 0 - allowance;
                        else
                            negate = 1;
                    }
                    else if (((sint32)allowance) <= 0)
                    {
                        denominator = 0 - allowance;
                        negate = 1;
                    }
                    allowance = fixed_unsigned_ratio(numerator, denominator);
                    if (negate)
                        allowance = 0 - allowance;
                }
                if (((sint32)alignment) < -3275)
                {
                    depth += 8192 + allowance;
                    vector3_scale_short(depth, normal, translation);
                }
                else
                {
                    depth += allowance;
                    vector3_combine(selected_spatial->direction.values, normal, translation, 0 - depth, 8192);
                }
                kind = other_descriptor->state.tag >> 5;
                if ((kind == 0 || kind == 3) && (selected_vertex & 2 && selected_face == 3 || !(selected_vertex & 2) && selected_face == 1))
                {
                    if (((sint32)vector3_dot(actor->motion.spatial.direction.values, other_spatial->direction.values)) > 0)
                    {
                        depth = vector3_dot_offset(selected_spatial->previous_position.values, candidate_spatial->world_basis.values, candidate_spatial->previous_position.values);
                        if (((sint32)depth) < 0)
                        {
                            selected_face = 0;
                            selected_vertex = (selected_vertex & 2) ? 2 : 1;
                            lateral_separation = 0 - candidate_spatial->collision.half_width - selected_spatial->collision.half_width;
                        }
                        else
                        {
                            selected_face = 2;
                            selected_vertex = (selected_vertex & 2) ? 3 : 0;
                            lateral_separation = candidate_spatial->collision.half_width + selected_spatial->collision.half_width;
                        }
                        vector3_scale_short(lateral_separation, candidate_spatial->world_basis.values, translation);
                        depth = candidate_spatial->collision.half_width + selected_spatial->collision.half_width;
                    }
                }
                if (pass + 2 < pass_count && (candidate == primary && selected_face == 2 || selected == primary && (selected_vertex & 1) != (selected_vertex & 2) >> 1))
                {
                    saved_vertex = selected_vertex;
                    saved_actor = selected;
                    saved_face = selected_face;
                    saved_other = candidate;
                    for (axis = 0; axis < 3; ++axis)
                    {
                        saved_translation[axis] = translation[axis];
                    }

                    pass = 1;
                    searching = 1;
                    saved_depth = depth;
                }
                else if (saved_vertex < 8)
                {
                    if (candidate != saved_other)
                    {
                        saved_translation[0] = 0 - saved_translation[0];
                        saved_translation[2] = 0 - saved_translation[2];
                        saved_translation[1] = 0 - saved_translation[1];
                    }
                    if (candidate != saved_other || saved_face != selected_face)
                    {
                        for (axis = 0; axis < 3; ++axis)
                        {
                            sint32 translation_component = translation[axis];
                            translation[axis] = translation_component + saved_translation[axis];
                        }
                    }
                    else if (((sint32)depth) < saved_depth)
                    {
                        for (axis = 0; axis < 3; ++axis)
                        {
                            translation[axis] = saved_translation[axis];
                        }
                    }
                }
            }
            if (!searching)
                break;
            ++pass;
        } while (pass < pass_count);
        if (saved_vertex < 8)
            searching = 0;
        if (!searching)
            break;
        selected = 0;
        if (step >= ((uint32)(steps - 1)))
            break;
        vector3_scale_short(((uint32)fixed_mul(actor->motion.spatial.speed, step_time)), actor->motion.spatial.direction.values, translation);
        actor_translate_vectors(primary->position.values, primary->geometry.vertices, &actor->motion.descriptor.state.tag, actor, translation);
        vector3_scale_short(((uint32)fixed_mul(other_spatial->speed, step_time)), other_spatial->direction.values, translation);
        actor_translate_vectors(other->position.values, other->geometry.vertices, &other_descriptor->state.tag, other_rider, translation);
        kind = other_descriptor->state.tag >> 5;
        ++step;
        if (!kind && saved_vertex == 8)
        {
            uint32 linked = 0;
            uint32 angle = 0;
            sint32 forward_offset = 0;
            sint32 lateral_offset = 0;
            if (((sint32)actor_pair_contact_state(actor, other_rider, &linked, &angle, &forward_offset, &lateral_offset)) >= 15)
            {
                RIDER_ACTOR *result_owner = actor_project_pair_contact(actor, other_rider, linked, angle, forward_offset, lateral_offset, actor_face, other_face, translation);
                contact.rider = result_owner;
                selected = result_owner ? (&result_owner->motion.spatial) : (NULL);
            }
            searching = 1;
            if (selected)
                goto remaining_power;
        }
    }

    if (saved_vertex < 8 && selected_vertex == 8)
    {
        selected_face = saved_face;
        for (axis = 0; axis < 3; ++axis)
        {
            translation[axis] = saved_translation[axis];
        }

        selected_vertex = saved_vertex;
        selected = saved_actor;
    }
    if (selected_vertex >= 8)
        goto selected_result;
    if (selected == other)
    {
        *other_face = selected_vertex | 0x100;
        *actor_face = selected_face | 0x200;
    }
    else
    {
        *actor_face = selected_vertex | 0x100;
        *other_face = selected_face | 0x200;
    }
remaining_power:
    if (power)
    {
        uint32 remaining = 0;
        if (step < ((uint32)(steps - 1)))
            remaining = collision_state.time_step - (step + 1) * step_time;
        *power = remaining;
    }

selected_result:
    if (!contact.rider && selected)
    {
        if (selected == primary)
            contact.rider = actor;
        else if (selected == groups[2])
            contact.rider = paired;
        else if (selected == other)
        {
            contact.rider = other_rider;
            contact.other = other_rider == NULL;
        }
    }

    return contact;
}

uint32 collision_resolve_box_contact(ARENA_ACTOR *arena, CAMERA *camera, const ACTOR_SPATIAL *bounds)
{
    uint32 face, depth;
    sint32 corner[3];
    VEC3 translation;
    uint32 identity;
    sint16 normal[3];
    FUNCTION_MARKER(0x800B2E64, "RASHCDG.BIN");
    XASSERT((arena != NULL) != (camera != NULL) && bounds != NULL);

    ACTOR_SPATIAL *spatial = camera ? &camera->spatial : &arena->spatial;
    ACTOR_DESCRIPTOR *descriptor = camera ? &camera->descriptor : &arena->descriptor;
    const VEC3 *box = bounds->geometry.vertices;
    const sint16 *basis = bounds->world_basis.values;
    if (collision_find_box_vertex(spatial->geometry.vertices, basis, box, 16, &face, &depth) == 8)
        return 0;
    collision_box_face_basis(box, basis, face, normal, corner);
    vector3_scale_short(depth + 0x2000, normal, translation.values);
    identity = descriptor->state.tag;
    actor_translate_bounds(arena ? &arena->model : NULL, camera, translation.values, identity >> 5 != 4 || (identity & 31) < 30);
    if ((uint32)descriptor->state.tag >> 5 != 4 || ((uint32)descriptor->state.tag & 31) < 30)
    {
        if ((camera ? camera->basis.contact.flags : arena->contact_motion.flags) & 2)
            arena_apply_plane_contact(arena, NULL, normal, 0xFFFFFFFF);
        else
            spatial->speed = 0;
    }
    return 1;
}

uint32 collision_merge_contact(COLLISION_CONTACT *record)
{
    uint32 index;
    COLLISION_CONTACT *existing = NULL;
    sint32 alignment;
    int found = 0;
    FUNCTION_MARKER(0x800B59F0, "RASHCDG.BIN");
    index = collision_state.contact_count - 1;
    while (((sint32)index) >= 0)
    {
        existing = collision_state.contacts + index;
        if (existing->actor_id == record->actor_id && existing->other_id == record->other_id)
        {
            found = 1;
            break;
        }
        --index;
    }
    if (!found)
        return 1;
    alignment = vector3_dot(record->normal, existing->normal);
    if (alignment > 0xE000)
    {
        if (((sint32)record->depth) >= ((sint32)existing->depth))
            *existing = *record;
    }
    else if (alignment > -46333)
    {
        existing->translation.x += (uint32)record->translation.x;
        existing->translation.y += (uint32)record->translation.y;
        existing->translation.z += (uint32)record->translation.z;
    }
    return 0;
}

void collision_init(void)
{
    FUNCTION_MARKER(0x800A41EC, "RASHCDG.BIN");
    collision_state.links[128].next = (uint8)0x80;
    collision_state.links[128].actor_id = (uint8)0xFF;
    collision_state.player_links[0] = 1;
    collision_state.player_links[1] = 0;
    return;
}

static void step_hook(void)
{
    FUNCTION_MARKER(0x800B2AF8, "RASHCDG.BIN");
}

void collision_register_surface(ACTOR_SPATIAL *actor, uint32 view_distance[2], const ACTOR_DESCRIPTOR *surface)
{
    uint32 count, index, identity;
    FUNCTION_MARKER(0x800B2C98, "RASHCDG.BIN");
    if (((sint32)collision_state.surface_count) >= 8)
        return;
    if (!actor_update_camera_visibility(actor, view_distance, 0x140000, 0x1C0000))
        return;
    count = collision_state.surface_count;
    XASSERT(surface != NULL);
    XASSERT(surface);

    identity = (uint8)surface->state.tag;
    for (index = 0; (sint32)index < (sint32)count; ++index)
    {
        if ((uint32)collision_state.surface_ids[index] == identity)
            return;
    }
    count = collision_state.surface_count;
    XASSERT(count < 8);
    collision_state.surface_ids[count] = (uint8)surface->state.tag;
    collision_state.surface_count = count + 1;
    return;
}

static uint32 passing_resolve_pair_contact(PASSING_ACTOR_STATE *actor, PASSING_ACTOR_STATE *other)
{
    uint32 actor_face, other_face;
    VEC3 translation;
    FUNCTION_MARKER(0x800B2D44, "RASHCDG.BIN");
    XASSERT(actor && other);

    if (actor_overlap_bounds(&actor->spatial, other->spatial.geometry.vertices, &other->spatial.collision.heading, &actor_face, &other_face, translation.values))
        return actor_translate_bounds(&other->model, NULL, translation.values, 1);
    return 0;
}

static uint32 actor_resolve_bounds_contact(RIDER_BODY_STATE *body, AMBIENT_ACTOR_STATE *ambient, const ACTOR_SPATIAL *other_spatial, const ACTOR_DESCRIPTOR *bounds_descriptor)
{
    uint32 contact_vertex;
    uint32 accepted = 1;
    uint32 face;
    uint32 depth;
    VEC3 translation;
    uint32 sign;
    uint32 magnitude;
    uint32 level;
    uint32 difference;
    sint16 normal[3];
    uint32 quotient;
    FUNCTION_MARKER(0x800B2B00, "RASHCDG.BIN");
    XASSERT((body != NULL) != (ambient != NULL));

    ACTOR_SPATIAL *spatial = body ? (&body->spatial) : (&ambient->spatial);
    XASSERT(other_spatial && bounds_descriptor);

    const ACTOR_DESCRIPTOR *descriptor = body ? (&body->descriptor) : (&ambient->descriptor);
    if (bounds_descriptor->state.tag >> 5 == 6 && ((sint32)other_spatial->collision.height) > 0x20000 && bounds_descriptor->state.geometry_kind != 1)
        collision_register_surface(spatial, body ? body->model.view_distance : ambient->model.view_distance, bounds_descriptor);
    contact_vertex = collision_find_box_vertex(spatial->geometry.vertices, other_spatial->world_basis.values, other_spatial->geometry.vertices, 16, &face, &depth);
    if (contact_vertex == 8)
        return contact_vertex;
    collision_box_face_basis(other_spatial->geometry.vertices, other_spatial->world_basis.values, face, normal, NULL);
    depth += 0x2000;
    vector3_scale_short(depth, normal, translation.values);
    actor_translate_bounds(body ? &body->model : &ambient->model, NULL, translation.values, 1);
    sign = spatial->speed >> 31;
    magnitude = spatial->speed + sign ^ sign;
    if (((sint32)magnitude) < 0)
        magnitude += 0x1FFFF;
    quotient = ((sint32)magnitude) >> 17;
    level = ~(((sint32)magnitude) >> 31) & quotient;
    difference = 4 - quotient;
    level += ((sint32)difference) >> 31 & difference;
    if ((uint32)(descriptor->state.tag >> 5) == 1 || ((sint32)level) > 0)
    {
        accepted = actor_apply_impact_response(body, ambient, normal, 0, normal, bounds_descriptor == descriptor, 0);
    }
    if (accepted)
        return race_audio_play_positioned_sound(spatial->position.x, spatial->position.z, 19, 0);
    return accepted;
}

static uint32 adjust_edge_contact(uint32 actor_face, uint32 other_face, const ACTOR_SPATIAL *actor, const ACTOR_SPATIAL *other, sint32 translation[3])
{
    VEC3 point;
    uint32 vertex, axis, width, three_width, eighth;
    sint32 sign;
    uint32 distance_word;
    uint32 corrected_face;
    sint32 distance, cross, threshold, edge;
    FUNCTION_MARKER(0x800A91AC, "RASHCDG.BIN");
    if (!(other_face & 0x200) || (other_face & 255) != 3 && (other_face & 255) != 1)
        return other_face;
    vertex = actor_face & 255;
    XASSERT(actor && other && vertex < 8);

    for (axis = 0; axis < 3; ++axis)
    {
        point.values[axis] = translation[axis] + actor->geometry.vertices[vertex].values[axis];
    }
    cross = actor->direction.x * other->world_basis.values[8] - actor->direction.z * other->world_basis.values[6];
    distance = vector3_dot_offset(point.values, other->world_basis.values, other->position.values);
    width = other->collision.half_width;
    three_width = 3 * width;
    if ((sint32)three_width < 0)
        three_width += 3;
    threshold = (sint32)three_width >> 2;
    eighth = width;
    if ((sint32)eighth < 0)
        eighth += 7;
    eighth = (sint32)eighth >> 3;
    if (distance > threshold && distance < (sint32)(width + eighth) && cross > 0)
    {
        distance_word = distance - (uint32)threshold;
        corrected_face = 0x202;
    }
    else if (distance < (sint32)(0 - (uint32)threshold) && distance > (sint32)(0 - width - eighth) && cross < 0)
    {
        distance_word = distance + (uint32)threshold;
        corrected_face = 0x200;
    }
    else
        return other_face;
    vector3_scale_short(distance_word, other->world_basis.values, point.values);
    edge = vector3_dot_offset(actor->previous_position.values, other->world_basis.values + 6, other->previous_position.values);
    sign = edge >> 31;
    if ((sint32)(edge + (uint32)sign ^ sign) < (sint32)(other->collision.half_length + actor->collision.half_length - 4096))
    {
        for (axis = 0; axis < 3; ++axis)
        {
            translation[axis] = point.values[axis];
        }
    }
    else
    {
        for (axis = 0; axis < 3; ++axis)
        {
            translation[axis] += (uint32)point.values[axis];
        }
    }
    return corrected_face;
}

static void resolve_rider_contact(RIDER_ACTOR *primary_rider, PASSING_ACTOR_STATE *other)
{
    uint32 forced = 0;
    VEC3 response = {
        .values = {0, 0, 0}
    };
    uint32 actor_face = 0;
    uint32 other_face = 0;
    uint32 power = 0;
    ACTOR_SWEEP_RESULT movable = {0};
    RIDER_ACTOR *linked;
    uint32 allow_adjust;
    uint32 heading;
    uint32 count;
    COLLISION_CONTACT *entry;
    VEC3 displacement;
    int rotate;
    FUNCTION_MARKER(0x800AC5BC, "RASHCDG.BIN");
    XASSERT(primary_rider && other);

    if (rider_support_is_actor(&primary_rider->pose.contact_ref, &other->descriptor))
        forced = ((uint8)(primary_rider->motion.state_flags >> 8)) >> 7;
    if (!(primary_rider->motion.mode_flags & 1))
    {
        if (rider_support_is_actor(&primary_rider->pose.ground_ref, &other->descriptor) && !forced)
            return;
    }
    rotate = rider_update_displacement_motion(primary_rider) != 0;
    if (actor_update_camera_visibility(&primary_rider->motion.spatial, primary_rider->motion.model.view_distance, 0x140000, 0x1C0000))
    {
        movable = actor_sweep_pair(primary_rider, &other->spatial, &other->descriptor, NULL, &actor_face, &other_face, response.values, &power);
        allow_adjust = actor_face >> 8 & 1;
        if (movable.rider || movable.other)
        {
            linked = primary_rider->motion.paired_rider;
            if (linked)
            {
                uint32 identity = movable.rider ? (uint16)movable.rider->motion.descriptor.state.tag : (uint16)other->descriptor.state.tag;
                int equal_sides = (actor_face & 1) == (actor_face & 2) >> 1;
                allow_adjust &= identity == linked->motion.descriptor.state.tag && !equal_sides || identity == primary_rider->motion.descriptor.state.tag && (actor_face & 255) < 8 && equal_sides;
                if (movable.rider && movable.rider == primary_rider->motion.paired_rider)
                {
                    movable.rider = primary_rider;
                    movable.other = 0;
                }
            }
        }
    }
    else
    {
        if (rotate)
        {
            heading = fixed_atan2_angle(primary_rider->motion.spatial.direction.x * 16, primary_rider->motion.spatial.direction.z * 16);
            primary_rider->motion.spatial.collision.heading = heading;
            primary_rider->motion.spatial.collision.heading_cosine = ((sint16)rcos(heading & 4095)) * 16;
            primary_rider->motion.spatial.collision.heading_sine = ((sint16)rsin(primary_rider->motion.spatial.collision.heading & 4095)) * 16;
        }
        movable = (ACTOR_SWEEP_RESULT){.other = actor_overlap_bounds(&primary_rider->motion.spatial, other->spatial.geometry.vertices, &other->spatial.collision.heading, &actor_face, &other_face, response.values) != 0};
        allow_adjust = 0;
    }
    if (!actor_face && !forced)
        return;
    if (forced)
    {
        response.x = 0;
        response.y = 0;
        response.z = 0;
    }
    else
    {
        if (allow_adjust)
            other_face = adjust_edge_contact(actor_face, other_face, &primary_rider->motion.spatial, &other->spatial, response.values);
        if (movable.other)
        {
            response.x = -response.x;
            response.y = -response.y;
            response.z = -response.z;
        }
    }
    if (((sint32)power) > 0)
    {
        vector3_scale_short(((uint32)fixed_mul(other->spatial.speed, power)), other->spatial.direction.values, displacement.values);
        actor_translate_bounds(&primary_rider->motion.model, NULL, displacement.values, 1);
        actor_translate_bounds(&other->model, NULL, displacement.values, 1);
        primary_rider->motion.impact_state = ((power < primary_rider->motion.impact_state) ? primary_rider->motion.impact_state : power);
    }
    if (forced || !(((uint16)primary_rider->motion.spatial.participation_flags.word) & 4) || ((sint32)collision_state.contact_count) >= 8)
    {
        rider_resolve_passing_contact(primary_rider, other, actor_face, other_face, response.values);
        return;
    }
    count = collision_state.contact_count;
    XASSERT(count < 8);
    entry = collision_state.contacts + count;
    entry->actor_id = primary_rider->motion.descriptor.state.tag;
    entry->other_id = other->descriptor.state.tag;
    entry->translation.x = response.x;
    collision_state.contact_count = count + 1;
    entry->translation.y = response.y;
    entry->faces = actor_face | other_face << 16;
    entry->translation.z = response.z;
    return;
}

static uint32 apply_contacts(void)
{
    RIDER_ACTOR *rider;
    uint32 count = collision_state.contact_count;
    uint32 marked = 0;
    uint32 identity;
    uint32 kind;
    uint32 packed;
    uint32 flags;
    uint32 queued_count;
    uint32 more_contacts;
    uint32 index;
    COLLISION_CONTACT *queue;
    sint32 remaining;
    FUNCTION_MARKER(0x800A77B0, "RASHCDG.BIN");
    XASSERT(count <= 8);
    for (remaining = count - 1; remaining >= 0; --remaining)
    {
        queue = collision_state.contacts + ((uint32)remaining);
        identity = queue->other_id;
        kind = identity >> 5;
        if (!kind)
            continue;
        XASSERT(actor_pool_state[0].allocation.reservation && queue->actor_id < actor_pool_state[0].capacity && queue->actor_id < RIDER_ACTOR_LIMIT);

        rider = &rider_actors[queue->actor_id];
        if (kind == 8)
            rider_resolve_surface_contact(rider, queue->normal, queue->flags & 0xFFF, queue->faces, queue->zone, queue->translation.values);
        else if (kind == 3)
        {
            uint32 slot = identity & 31;
            packed = queue->faces;
            XASSERT(slot < PASSING_ACTOR_LIMIT);

            rider_resolve_passing_contact(rider, &passing_actor_states[slot], packed & 0xFFFF, ((sint32)packed) >> 16, queue->translation.values);
        }
        else
        {
            const ACTOR_DESCRIPTOR *source_descriptor;
            const ACTOR_SPATIAL *source_spatial;
            if (kind == 6)
            {
                uint32 slot = identity & 31;
                XASSERT(actor_pool_state[6].allocation.reservation && slot < actor_pool_state[6].capacity && slot < COMPACT_ACTOR_LIMIT);

                const COMPACT_ACTOR *compact_surface = &compact_actors[slot];
                source_descriptor = &compact_surface->descriptor;
                source_spatial = &compact_surface->spatial;
            }
            else
            {
                uint32 slot = identity & 31;
                XASSERT(kind == 5);
                XASSERT((slot < ARENA_REVERSE_ACTOR_COUNT) && actor_pool_state[5].allocation.arena);

                source_descriptor = &arena_reverse_actors[slot].descriptor;
                source_spatial = &arena_reverse_actors[slot].spatial;
            }
            if (source_descriptor->state.tag >> 5 == 6 && source_descriptor->state.geometry_kind == 1)
            {
                flags = queue->flags;
                rider_resolve_surface_plane_contact(rider, source_spatial, source_descriptor, queue->normal, flags & 0xFFEF, flags & 16, queue->translation.values);
            }
            else
            {
                packed = queue->faces;
                rider_resolve_surface_impact(rider, source_spatial, source_descriptor, packed & 0xFFFF, ((sint32)packed) >> 16, queue->translation.values, queue->normal);
            }
        }
        identity = rider->motion.descriptor.state.tag;
        marked |= 1u << (identity & 31);
        XASSERT((identity >> 4) < COLLISION_PLAYER_MASK_COUNT);

        if (collision_state.prev_player_links[identity >> 4] >> (2 * (identity & 15)) & 3)
            propagate_motion(rider, queue->translation.values, 31);
    }

    queued_count = collision_state.contact_count;
    index = 0;
    if (((sint32)queued_count) > 0)
    {
        do
        {
            XASSERT(index < 8);
            queue = collision_state.contacts + index;
            if (!(queue->other_id >> 5))
            {
                XASSERT(actor_pool_state[0].allocation.reservation && queue->actor_id < actor_pool_state[0].capacity && queue->actor_id < RIDER_ACTOR_LIMIT);

                rider = &rider_actors[queue->actor_id];
                if (!(marked >> (((uint16)rider->motion.descriptor.state.tag) & 31) & 1))
                {
                    uint32 slot = queue->other_id;
                    XASSERT(actor_pool_state[0].allocation.reservation && slot < actor_pool_state[0].capacity && slot < RIDER_ACTOR_LIMIT);

                    packed = queue->faces;
                    apply_rider_response(rider, &rider_actors[slot], packed & 0xFFFF, ((sint32)packed) >> 16);
                }
            }
            ++index;
            more_contacts = ((sint32)index) < ((sint32)collision_state.contact_count);
        } while (more_contacts);
        return more_contacts;
    }
    return queued_count;
}

static void resolve_surface(RIDER_ACTOR *rider, const ACTOR_SPATIAL *surface_spatial, const ACTOR_DESCRIPTOR *surface_descriptor)
{
    XASSERT(rider);

    XASSERT(surface_spatial && surface_descriptor);

    uint32 force = 0;
    uint32 moved;
    uint32 max_vertex_y;
    uint32 min_vertex_y;
    uint32 point;
    uint32 axis;
    uint32 radius;
    uint32 raised = 0;
    uint32 mode;
    uint32 valid;
    uint32 follow;
    RIDER_ACTOR *linked;
    uint32 power = 0;
    VEC3 translation = {.values = {0}};
    sint16 normal[3] = {0};
    uint16 saved_normal[3] = {0};
    uint16 saved_identity = 0;
    uint16 saved_flags = 0;
    uint32 saved_translation[3] = {0};
    uint32 saved_power = 0;
    const sint16 *source;
    uint32 angle;
    uint32 width;
    uint32 length;
    uint32 forward;
    uint32 lateral;
    uint32 fast;
    uint32 extension;
    uint32 correction;
    uint32 sign;
    uint32 queue;
    COLLISION_CONTACT *contact;
    FUNCTION_MARKER(0x800AE794, "RASHCDG.BIN");
    if (rider_support_is_actor(&rider->pose.contact_ref, surface_descriptor))
        force = ((uint8)(rider->motion.state_flags >> 8)) >> 7;
    if (rider_support_is_actor(&rider->pose.ground_ref, surface_descriptor) && !force)
        return;
    moved = rider_update_displacement_motion(rider);
    max_vertex_y = rider->motion.spatial.geometry.vertices[0].y;
    if (rider->motion.mode_flags & 0x600)
    {
        min_vertex_y = max_vertex_y;
        for (point = 1; point < 8; ++point)
        {
            uint32 vertex_y = rider->motion.spatial.geometry.vertices[point].y;
            if (((sint32)max_vertex_y) < ((sint32)vertex_y))
                max_vertex_y = vertex_y;
            else if (((sint32)vertex_y) < ((sint32)min_vertex_y))
                min_vertex_y = vertex_y;
        }
    }
    else
    {
        min_vertex_y = rider->motion.spatial.geometry.vertices[4].y;
        for (point = 1; point < 4; ++point)
        {
            uint32 high = rider->motion.spatial.geometry.vertices[point].y;
            uint32 low = rider->motion.spatial.geometry.vertices[point + 4].y;
            if (((sint32)max_vertex_y) < ((sint32)high))
                max_vertex_y = high;
            if (((sint32)low) < ((sint32)min_vertex_y))
                min_vertex_y = low;
        }
    }
    if (((sint32)surface_spatial->collision.height) < ((sint32)(rider->motion.spatial.collision.origin.y - max_vertex_y)))
    {
        (void)1;
        return;
    }
    sint32 bottom_clearance = rider->motion.spatial.collision.origin.y - min_vertex_y;
    if (surface_descriptor->state.tag >> 5 == 6)
    {
        uint32 step = surface_spatial->geometry.vertices[5].y < bottom_clearance;
        radius = surface_spatial->collision.half_width + ((0 - step) & surface_spatial->geometry.vertices[5].x - surface_spatial->collision.half_width) - 16;
        if (((sint32)radius) > 65536)
            raised = step;
    }
    else
    {
        radius = surface_spatial->collision.half_length;
        if (((sint32)surface_spatial->collision.half_width) < ((sint32)radius))
            radius = surface_spatial->collision.half_width;
        radius -= 16;
    }
    do
    {
        mode = 6;
        power = 0;
        follow = rider->motion.paired_rider && rider->list_node.next && !force;
        if (actor_update_camera_visibility(&rider->motion.spatial, rider->motion.model.view_distance, 1310720, 1835008) && ((sint32)((uint32)rider->dynamics.heading_angle)) > -102943 && ((sint32)((uint32)rider->dynamics.heading_angle)) <= 102942 && rider->dynamics.heading_angle)
        {
            mode = rider_resolve_tilted_surface_contact(rider, surface_spatial, radius, translation.values, &power);
            valid = mode < 6;
        }
        else
        {
            valid = 0;
            if (moved)
            {
                angle = fixed_atan2_angle(16 * rider->motion.spatial.direction.x, 16 * rider->motion.spatial.direction.z);
                rider->motion.spatial.collision.heading = angle;
                rider->motion.spatial.collision.heading_cosine = 16 * ((sint16)rcos(angle & 0xFFF));
                rider->motion.spatial.collision.heading_sine = 16 * ((sint16)rsin(rider->motion.spatial.collision.heading & 0xFFF));
            }
            width = rider->motion.spatial.collision.half_width + radius;
            length = rider->motion.spatial.collision.half_length + radius;
            forward = (uint32)fixed_mul(rider->motion.spatial.collision.heading_sine, surface_spatial->position.x - rider->motion.spatial.position.x);
            forward += (uint32)fixed_mul(rider->motion.spatial.collision.heading_cosine, surface_spatial->position.z - rider->motion.spatial.position.z);
            lateral = (uint32)fixed_mul(rider->motion.spatial.collision.heading_cosine, surface_spatial->position.x - rider->motion.spatial.position.x);
            lateral += (uint32)fixed_mul(0 - rider->motion.spatial.collision.heading_sine, surface_spatial->position.z - rider->motion.spatial.position.z);
            fast = rider->motion.spatial.speed > 1048576;
            extension = (0 - fast) & ((uint32)fixed_mul(collision_state.time_step, rider->motion.spatial.speed));
            if (((sint32)forward) < ((sint32)length) && ((sint32)(0 - length - extension)) < ((sint32)forward))
            {
                power = 16 * ((sint16)rsin(((163 * ((uint32)rider->dynamics.bank_angle)) >> 12 & 0x3FFC) >> 2));
                power = (uint32)fixed_mul(power, rider->motion.spatial.collision.height);
                if (((sint32)((uint32)rider->dynamics.bank_angle)) >= 0)
                    valid = ((sint32)lateral) < ((sint32)(width + power)) && ((sint32)(0 - width)) < ((sint32)lateral);
                else
                    valid = ((sint32)lateral) < ((sint32)width) && ((sint32)(power - width)) < ((sint32)lateral);
            }
            if (valid)
            {
                sign = ((sint32)lateral) >> 31;
                if (((sint32)((lateral + sign ^ sign) - radius)) >= 8519)
                {
                    power = (((sint32)lateral) >= 0) ? (lateral - width) : (lateral + width);
                    mode = ((sint32)~lateral) >> 31 & 2;
                    translation.x = (uint32)fixed_mul(rider->motion.spatial.collision.heading_cosine, power);
                    translation.z = 0 - ((uint32)fixed_mul(rider->motion.spatial.collision.heading_sine, power));
                }
                else
                {
                    correction = 0 - length;
                    if (((sint32)forward) <= 0)
                        correction = length + ((0 - fast) & 0 - length - length);
                    power = forward + correction;
                    mode = (((sint32)forward) > 0) ? 3 : (2 * fast + 1);
                    translation.x = (uint32)fixed_mul(rider->motion.spatial.collision.heading_sine, power);
                    translation.z = (uint32)fixed_mul(rider->motion.spatial.collision.heading_cosine, power);
                }
                translation.y = 0;
            }
        }
        follow = follow && (!valid || mode == 2 || mode == 3);
        if (valid)
        {
            source = ((mode & 5) == 1) ? rider->motion.spatial.direction.values : rider->pose.support_n;
            for (axis = 0; axis < 3; ++axis)
            {
                normal[axis] = source[axis];
            }

            if (mode & 2)
            {
                normal[0] = (uint16)-normal[0];
                normal[1] = (uint16)-normal[1];
                normal[2] = (uint16)-normal[2];
            }

            if (follow)
            {
                saved_identity = surface_descriptor->state.tag;
                saved_normal[0] = normal[0];
                saved_translation[0] = translation.x;
                saved_normal[1] = normal[1];
                saved_translation[1] = translation.y;
                saved_normal[2] = normal[2];
                saved_translation[2] = translation.z;

                sign = ((sint32)power) >> 31;
                saved_power = power + sign ^ sign;
                saved_flags = (uint16)(mode | raised << 4);
            }
        }
        if (!rider->list_node.next)
            follow = 2;
        if (follow)
        {
            linked = rider->motion.paired_rider;
            /* Keep the primary object when the original final handoff has no linked object */
            if (linked)
                rider = linked;
            moved = 1;
        }
    } while (follow == 1);
    if (saved_identity == (uint32)surface_descriptor->state.tag)
    {
        sign = ((sint32)power) >> 31;
        power = power + sign ^ sign;
        if (valid)
        {
            if (!mode || (saved_flags & 15) == 2)
            {
                mode = 3;
                normal[0] = (uint16)-rider->motion.spatial.direction.x;
                normal[1] = (uint16)-rider->motion.spatial.direction.y;
                normal[2] = (uint16)-rider->motion.spatial.direction.z;

                RIDER_ACTOR *partner = rider->motion.paired_rider;
                XASSERT(partner);

                vector3_add_scaled(translation.values, normal, rider->motion.spatial.collision.half_length - partner->motion.spatial.collision.half_length, translation.values);
                translation.x += saved_translation[0];
                translation.y += saved_translation[1];
                translation.z += saved_translation[2];

                power += saved_power;
            }
            else if (mode != 3 || (saved_flags & 15) != 3)
            {
                translation.x += saved_translation[0];
                translation.y += saved_translation[1];
                translation.z += saved_translation[2];
            }
        }
        if (!valid || ((sint32)power) < ((sint32)saved_power) && mode == 3 && (saved_flags & 15) == 3)
        {
            valid = 1;
            mode = saved_flags & 15;
            normal[0] = saved_normal[0];
            translation.x = saved_translation[0];
            normal[1] = saved_normal[1];
            translation.y = saved_translation[1];
            normal[2] = saved_normal[2];
            translation.z = saved_translation[2];
        }
        raised |= saved_flags >> 4;
    }
    if (!valid)
    {
        return;
    }
    if (force || surface_descriptor->state.tag >> 5 != 6 || !(((uint16)rider->motion.spatial.participation_flags.word) & 4))
    {
        rider_resolve_surface_plane_contact(rider, surface_spatial, surface_descriptor, normal, mode, raised, translation.values);
        return;
    }
    queue = collision_state.contact_count;
    if (((sint32)queue) < 0 || ((sint32)queue) >= 8)
    {
        rider_resolve_surface_plane_contact(rider, surface_spatial, surface_descriptor, normal, mode, raised, translation.values);
        return;
    }
    contact = collision_state.contacts + queue;
    contact->actor_id = rider->motion.descriptor.state.tag;
    contact->other_id = surface_descriptor->state.tag;
    for (axis = 0; axis < 3; ++axis)
    {
        contact->normal[axis] = normal[axis];
    }

    contact->translation.x = translation.x;
    collision_state.contact_count = queue + 1;
    contact->translation.y = translation.y;
    contact->flags = (uint16)(mode | raised << 4);
    contact->translation.z = translation.z;
    return;
}

uint32 collision_query_neighbors(uint16 *output, uint32 *count_io, const sint32 position[3], sint32 radius, uint32 mask, uint16 exclude_id)
{
    uint32 players = cur_session->player_count;
    uint32 x_cell = (((sint32)(position[0] - collision_state.origin_x[0])) >> 21) + 11;
    sint32 z_cell = (((sint32)(position[2] - collision_state.origin_z[0])) >> 21) + 11;
    sint32 expanded = radius + ((radius + (sint32)((uint32)radius >> 31)) >> 1);
    uint32 plane;
    sint32 x_first;
    sint32 x_last;
    sint32 z_first;
    sint32 z_last;
    uint32 count = 0;
    uint32 capacity = (*count_io);
    FUNCTION_MARKER(0x8008AE94, "RASHCDG.BIN");
    if (players != 1 && (x_cell >= 24 || (uint32)z_cell >= 24))
    {
        z_cell = (((sint32)(position[2] - collision_state.origin_z[1])) >> 21) + 11;
        if (z_cell < 0)
            z_cell += 24;
    }
    plane = z_cell >= 24 && z_cell < 24 << (players - 1 & 31);
    x_first = (((sint32)((uint32)position[0] - expanded - collision_state.origin_x[plane])) >> 21) + 11;
    x_last = (((sint32)((uint32)position[0] + expanded - collision_state.origin_x[plane])) >> 21) + 11;
    z_first = (((sint32)((uint32)position[2] - expanded - collision_state.origin_z[plane])) >> 21) + 11;
    z_last = (((sint32)((uint32)position[2] + expanded - collision_state.origin_z[plane])) >> 21) + 11;
    if (x_first < 0)
        x_first = 0;
    if (z_first < 0)
        z_first = 0;
    if (x_last >= 24)
        x_last = 23;
    if (z_last >= 24)
        z_last = 23;
    if (x_first >= 24 || z_first >= 24 || x_last < 0 || z_last < 0)
    {
        (*count_io) = 0;
        return 0;
    }
    {
        sint32 z;
        uint32 plane_offset = plane ? 24 : 0;
        for (z = z_first; z <= z_last; ++z)
        {
            sint32 x;
            for (x = x_first; x <= x_last; ++x)
            {
                uint32 node = collision_state.cells[plane_offset + z][(uint32)x];
                while (node != 0x80)
                {
                    XASSERT(node < COLLISION_LINK_COUNT);

                    const COLLISION_LINK *link = collision_state.links + node;
                    uint32 next = link->next;
                    uint32 group = (uint32)link->actor_id >> 5;
                    if (mask & 1u << (group & 31))
                    {
                        uint32 slot = link->actor_id & 31;
                        const ACTOR_SPATIAL *candidate_spatial;
                        const ACTOR_DESCRIPTOR *candidate_descriptor;
                        switch (group)
                        {
                            case 0:
                                XASSERT(slot < RIDER_ACTOR_LIMIT && slot < actor_pool_state[0].capacity && actor_pool_state[0].allocation.reservation);

                                candidate_spatial = &rider_actors[slot].motion.spatial;
                                candidate_descriptor = &rider_actors[slot].motion.descriptor;
                                break;
                            case 1:
                                XASSERT(slot < RIDER_ACTOR_LIMIT && slot < actor_pool_state[1].capacity && actor_pool_state[1].allocation.reservation);

                                candidate_spatial = &rider_body_states[slot].spatial;
                                candidate_descriptor = &rider_body_states[slot].descriptor;
                                break;
                            case 2:
                                XASSERT(slot < AMBIENT_ACTOR_LIMIT && actor_pool_state[2].allocation.reservation);

                                candidate_spatial = &ambient_actor_states[slot].spatial;
                                candidate_descriptor = &ambient_actor_states[slot].descriptor;
                                break;
                            case 3:
                                XASSERT(slot < PASSING_ACTOR_LIMIT);

                                candidate_spatial = &passing_actor_states[slot].spatial;
                                candidate_descriptor = &passing_actor_states[slot].descriptor;
                                break;
                            case 4:
                                XASSERT(slot < ARENA_FORWARD_ACTOR_COUNT && actor_pool_state[4].allocation.arena);

                                candidate_spatial = &arena_forward_actors[slot].spatial;
                                candidate_descriptor = &arena_forward_actors[slot].descriptor;
                                break;
                            case 5:
                                XASSERT(slot < ARENA_REVERSE_ACTOR_COUNT && actor_pool_state[5].allocation.arena);

                                candidate_spatial = &arena_reverse_actors[slot].spatial;
                                candidate_descriptor = &arena_reverse_actors[slot].descriptor;
                                break;
                            case 6:
                                XASSERT(slot < COMPACT_ACTOR_LIMIT && slot < actor_pool_state[6].capacity && actor_pool_state[6].allocation.reservation);

                                candidate_spatial = &compact_actors[slot].spatial;
                                candidate_descriptor = &compact_actors[slot].descriptor;
                                break;
                            default:
                                XASSERT(0);
                        }
                        const sint32 *candidate_point = candidate_spatial->position.values;
                        uint16 id = candidate_descriptor->state.tag;
                        if (id != exclude_id)
                        {
                            sint32 delta_x = candidate_point[0] - (uint32)position[0];
                            uint32 dx = delta_x < 0 ? (0 - ((uint32)delta_x)) : (uint32)delta_x;
                            sint32 delta_z = candidate_point[2] - (uint32)position[2];
                            uint32 dz = delta_z < 0 ? (0 - ((uint32)delta_z)) : (uint32)delta_z;
                            uint32 minimum = dx < dz ? dx : dz;
                            uint32 duplicate = 0;
                            uint32 index;
                            if ((uint32)radius >= dx + dz - ((minimum + (minimum >> 31)) >> 1))
                            {
                                for (index = 0; index < count; ++index)
                                {
                                    if (output[index] == id)
                                    {
                                        duplicate = 1;
                                        break;
                                    }
                                }
                                if (!duplicate)
                                {
                                    output[count] = id;
                                    ++count;
                                    if (count == capacity)
                                        return count;
                                }
                            }
                        }
                    }
                    node = next;
                }
            }
        }
    }
    (*count_io) = count;
    return count;
}

uint32 collision_step(sint32 delta)
{
    uint32 nodes[4];
    uint32 keys[4];
    sint16 normal[3];
    uint32 node_count = 0;
    ACTOR_POOL_DESC *group;
    uint32 actor_index;
    const VEC3 *position;
    uint32 point_count;
    uint32 identity;
    uint32 point;
    uint32 old;
    uint32 enabled;
    uint32 phase;
    uint32 pass;
    sint32 radius;
    uint32 special;
    uint32 packed;
    uint32 dx;
    uint32 dz;
    uint32 sign;
    uint32 old_first;
    uint32 old_second;
    uint32 state;
    RIDER_ACTOR *linked;
    uint32 actor_moving;
    uint32 candidate_moving;
    sint32 magnitude;
    sint32 kind;
    uint32 column;
    sint32 row;
    sint32 remaining;
    uint8 *cell;
    FUNCTION_MARKER(0x800A4774, "RASHCDG.BIN");
    collision_state.time_step = delta;
    memset(collision_state.cells, 128, sizeof(collision_state.cells));
    RIDER_ACTOR *grid_origin = rider_actor_roots.primary;
    XASSERT(grid_origin);

    collision_state.origin_x[0] = grid_origin->motion.spatial.position.x;
    collision_state.origin_z[0] = grid_origin->motion.spatial.position.z;
    if (cur_session->player_count >= 2)
    {
        grid_origin = rider_actor_roots.secondary;
        XASSERT(grid_origin);

        collision_state.origin_x[1] = grid_origin->motion.spatial.position.x;
        collision_state.origin_z[1] = grid_origin->motion.spatial.position.z;
    }
    for (kind = 6; kind >= 0; --kind)
    {
        group = actor_pools + ((uint32)kind);
        if (!(*group[0].active_count))
            continue;
        actor_index = 0;
        remaining = (*group[0].last_idx);
        while (remaining >= 0)
        {
            ACTOR_SPATIAL *spatial_owner = NULL;
            ACTOR_DESCRIPTOR *descriptor_owner = NULL;
            RIDER_ACTOR *rider_owner = NULL;
            RIDER_BODY_STATE *body_owner = NULL;
            AMBIENT_ACTOR_STATE *ambient_owner = NULL;
            PASSING_ACTOR_STATE *passing_owner = NULL;
            ARENA_ACTOR *arena_owner = NULL;
            COMPACT_ACTOR *compact_actor = NULL;
            switch (kind)
            {
                case 0:
                    XASSERT(actor_pool_state[0].allocation.reservation && actor_index < RIDER_ACTOR_LIMIT && actor_index < actor_pool_state[0].capacity);

                    rider_owner = &rider_actors[actor_index];
                    spatial_owner = &rider_owner->motion.spatial;
                    descriptor_owner = &rider_owner->motion.descriptor;
                    break;
                case 1:
                    XASSERT(actor_pool_state[1].allocation.reservation && actor_index < RIDER_ACTOR_LIMIT && actor_index < actor_pool_state[1].capacity);

                    body_owner = &rider_body_states[actor_index];
                    spatial_owner = &body_owner->spatial;
                    descriptor_owner = &body_owner->descriptor;
                    break;
                case 2:
                    XASSERT(actor_pool_state[2].allocation.reservation && actor_index < AMBIENT_ACTOR_LIMIT);

                    ambient_owner = &ambient_actor_states[actor_index];
                    spatial_owner = &ambient_owner->spatial;
                    descriptor_owner = &ambient_owner->descriptor;
                    break;
                case 3:
                    XASSERT(actor_index < PASSING_ACTOR_LIMIT);

                    passing_owner = &passing_actor_states[actor_index];
                    spatial_owner = &passing_owner->spatial;
                    descriptor_owner = &passing_owner->descriptor;
                    break;
                case 4:
                    XASSERT(actor_pool_state[4].allocation.arena && actor_index < ARENA_FORWARD_ACTOR_COUNT);

                    arena_owner = &arena_forward_actors[actor_index];
                    spatial_owner = &arena_owner->spatial;
                    descriptor_owner = &arena_owner->descriptor;
                    break;
                case 5:
                    XASSERT(actor_pool_state[5].allocation.arena && actor_index < ARENA_REVERSE_ACTOR_COUNT);

                    arena_owner = &arena_reverse_actors[actor_index];
                    spatial_owner = &arena_owner->spatial;
                    descriptor_owner = &arena_owner->descriptor;
                    break;
                case 6:
                    XASSERT(actor_pool_state[6].allocation.reservation && actor_index < COMPACT_ACTOR_LIMIT && actor_index < actor_pool_state[6].capacity);

                    compact_actor = &compact_actors[actor_index];
                    spatial_owner = &compact_actor->spatial;
                    descriptor_owner = &compact_actor->descriptor;
                    break;
                default:
                    XASSERT(0);
            }
            XASSERT(spatial_owner && descriptor_owner);

            point_count = 4;
            position = spatial_owner->geometry.vertices;
            if (kind == 1 && body_owner->mode < 2)
                goto next_insert;
            if (kind == 6)
            {
                identity = compact_actor->descriptor.state.tag;
                if (!identity || !((sint16)compact_actor->spatial.participation_flags.word))
                    goto next_insert;
                position = compact_actor->spatial.geometry.vertices;
                if (compact_actor->descriptor.state.geometry_kind == 1)
                {
                    position = &compact_actor->spatial.position;
                    point_count = 1;
                }
            }
            else
            {
                identity = descriptor_owner->state.tag;
                if (!((sint16)spatial_owner->participation_flags.parts.active_flags) || kind && !identity)
                    goto next_insert;
                if (!kind)
                {
                    RIDER_ACTOR *rider = rider_owner;
                    enabled = rider->controls.pitch_angle;
                    rider->motion.mode_flags &= 0xFDFFFFFF;
                    if (!enabled)
                        enabled = rider->dynamics.heading_angle;
                    rider->motion.impact_state = 0;
                    rider->motion.mode_flags |= (enabled != 0) << 24;
                }
            }
            for (point = 0; point < point_count; ++point, ++position)
            {
                column = (((sint32)(position->x - collision_state.origin_x[0])) >> 21) + 11;
                row = (((sint32)(position->z - collision_state.origin_z[0])) >> 21) + 11;
                if (cur_session->player_count != 1 && (column >= 24 || ((uint32)row) >= 24))
                {
                    column = (((sint32)(position->x - collision_state.origin_x[1])) >> 21) + 11;
                    row = (((sint32)(position->z - collision_state.origin_z[1])) >> 21) + 11;
                    if (row >= 0)
                        row += 24;
                }
                if (column >= 24)
                    continue;
                if (((uint32)row) >= 24u << (cur_session->player_count - 1 & 31))
                    continue;
                cell = &collision_state.cells[(uint32)row][column];
                old = *cell;
                if (old == 128 || collision_state.links[old].actor_id != identity)
                {
                    collision_state.links[node_count].next = (uint8)old;
                    collision_state.links[node_count].actor_id = (uint8)identity;
                    *cell = (uint8)node_count;
                    if ((++node_count) == 128)
                        goto grid_ready;
                }
            }

        next_insert:
            --remaining;
            ++actor_index;
        }
    }

grid_ready:
    if (!node_count)
        return 0;

    collision_state.contact_count = 0;
    memset(collision_state.contacts, 0, sizeof(collision_state.contacts));
    old_first = collision_state.player_links[0];
    old_second = collision_state.player_links[1];
    collision_state.player_links[0] = 1;
    collision_state.propagation_mask = 0;
    collision_state.surface_count = 0;
    collision_state.player_links[1] = 0;
    collision_state.prev_player_links[0] = old_first;
    collision_state.prev_player_links[1] = old_second;
    memset(collision_state.surface_ids, 0, sizeof(collision_state.surface_ids));
    for (phase = 0; phase < 6; ++phase)
    {
        pass = phase ? (phase - 1) : 0;
        group = actor_pools + pass;
        if (!(*group[0].active_count))
            continue;
        actor_index = 0;
        remaining = (*group[0].last_idx);
        while (remaining >= 0)
        {
            ACTOR_SPATIAL *spatial_owner = NULL;
            ACTOR_DESCRIPTOR *descriptor_owner = NULL;
            RIDER_ACTOR *rider_owner = NULL;
            RIDER_BODY_STATE *body_owner = NULL;
            AMBIENT_ACTOR_STATE *ambient_owner = NULL;
            PASSING_ACTOR_STATE *passing_owner = NULL;
            ARENA_ACTOR *arena_owner = NULL;
            MODEL_BINDING *model_owner = NULL;
            switch (pass)
            {
                case 0:
                    XASSERT(actor_pool_state[0].allocation.reservation && actor_index < RIDER_ACTOR_LIMIT && actor_index < actor_pool_state[0].capacity);

                    rider_owner = &rider_actors[actor_index];
                    spatial_owner = &rider_owner->motion.spatial;
                    descriptor_owner = &rider_owner->motion.descriptor;
                    model_owner = &rider_owner->motion.model;
                    break;
                case 1:
                    XASSERT(actor_pool_state[1].allocation.reservation && actor_index < RIDER_ACTOR_LIMIT && actor_index < actor_pool_state[1].capacity);

                    body_owner = &rider_body_states[actor_index];
                    spatial_owner = &body_owner->spatial;
                    descriptor_owner = &body_owner->descriptor;
                    model_owner = &body_owner->model;
                    break;
                case 2:
                    XASSERT(actor_pool_state[2].allocation.reservation && actor_index < AMBIENT_ACTOR_LIMIT);

                    ambient_owner = &ambient_actor_states[actor_index];
                    spatial_owner = &ambient_owner->spatial;
                    descriptor_owner = &ambient_owner->descriptor;
                    model_owner = &ambient_owner->model;
                    break;
                case 3:
                    XASSERT(actor_index < PASSING_ACTOR_LIMIT);

                    passing_owner = &passing_actor_states[actor_index];
                    spatial_owner = &passing_owner->spatial;
                    descriptor_owner = &passing_owner->descriptor;
                    model_owner = &passing_owner->model;
                    break;
                case 4:
                    XASSERT(actor_pool_state[4].allocation.arena && actor_index < ARENA_FORWARD_ACTOR_COUNT);

                    arena_owner = &arena_forward_actors[actor_index];
                    spatial_owner = &arena_owner->spatial;
                    descriptor_owner = &arena_owner->descriptor;
                    model_owner = &arena_owner->model;
                    break;
                default:
                    XASSERT(0);
            }
            XASSERT(spatial_owner && descriptor_owner);

            if (!((sint16)spatial_owner->participation_flags.parts.active_flags))
                goto next_actor;
            radius = group_radius[0];
            if (phase)
            {
                if (pass && !descriptor_owner->state.tag || pass == 1 && body_owner->mode < 2)
                    goto next_actor;
                special = (spatial_owner->surface_contact.state.flags & 1) != 0;
                if (!special && spatial_owner->surface_contact.state.first_surface_ref && ((sint16)spatial_owner->surface_contact.state.band.kind) != 4)
                    special = 1;
                radius = group_radius[pass] + (special ? 0xA0000 : 0);
            }
            identity = descriptor_owner->state.tag;
            if (phase && pass == 4 && !spatial_owner->speed)
                goto next_actor;
            for (point = 0; point < 4; ++point)
            {
                position = spatial_owner->geometry.vertices + point;
                column = (((sint32)(position->x - collision_state.origin_x[0])) >> 21) + 11;
                row = (((sint32)(position->z - collision_state.origin_z[0])) >> 21) + 11;
                if (cur_session->player_count != 1 && (column >= 24 || ((uint32)row) >= 24))
                {
                    column = (((sint32)(position->x - collision_state.origin_x[1])) >> 21) + 11;
                    row = (((sint32)(position->z - collision_state.origin_z[1])) >> 21) + 11;
                    if (row >= 0)
                        row += 24;
                }
                nodes[point] = 128;
                if (column >= 24)
                    continue;
                if (((uint32)row) >= 24u << (cur_session->player_count - 1 & 31))
                    continue;
                old = collision_state.cells[(uint32)row][column];
                while (old != 128 && collision_state.links[old].actor_id != identity)
                {
                    old = collision_state.links[old].next;
                }

                nodes[point] = collision_state.links[old].next;
            }

            while (nodes[0] != 128 || nodes[1] != 128 || nodes[2] != 128 || nodes[3] != 128)
            {
                for (point = 0; point < 4; ++point)
                {
                    keys[point] = collision_state.links[nodes[point]].actor_id;
                }

                packed = (keys[0] < keys[1]) ? keys[0] : keys[1];
                old = (keys[2] < keys[3]) ? keys[2] : keys[3];
                if (old < packed)
                    packed = old;
                uint32 candidate_index = packed & 31;
                ACTOR_SPATIAL *candidate_spatial = NULL;
                ACTOR_DESCRIPTOR *candidate_descriptor = NULL;
                RIDER_ACTOR *rider_candidate = NULL;
                RIDER_BODY_STATE *body_candidate = NULL;
                AMBIENT_ACTOR_STATE *ambient_candidate = NULL;
                PASSING_ACTOR_STATE *passing_candidate = NULL;
                ARENA_ACTOR *arena_candidate = NULL;
                COMPACT_ACTOR *compact_candidate = NULL;
                switch (packed >> 5)
                {
                    case 0:
                        XASSERT(actor_pool_state[0].allocation.reservation && candidate_index < RIDER_ACTOR_LIMIT && candidate_index < actor_pool_state[0].capacity);

                        rider_candidate = &rider_actors[candidate_index];
                        candidate_spatial = &rider_candidate->motion.spatial;
                        candidate_descriptor = &rider_candidate->motion.descriptor;
                        break;
                    case 1:
                        XASSERT(actor_pool_state[1].allocation.reservation && candidate_index < RIDER_ACTOR_LIMIT && candidate_index < actor_pool_state[1].capacity);

                        body_candidate = &rider_body_states[candidate_index];
                        candidate_spatial = &body_candidate->spatial;
                        candidate_descriptor = &body_candidate->descriptor;
                        break;
                    case 2:
                        XASSERT(actor_pool_state[2].allocation.reservation && candidate_index < AMBIENT_ACTOR_LIMIT);

                        ambient_candidate = &ambient_actor_states[candidate_index];
                        candidate_spatial = &ambient_candidate->spatial;
                        candidate_descriptor = &ambient_candidate->descriptor;
                        break;
                    case 3:
                        XASSERT(candidate_index < PASSING_ACTOR_LIMIT);

                        passing_candidate = &passing_actor_states[candidate_index];
                        candidate_spatial = &passing_candidate->spatial;
                        candidate_descriptor = &passing_candidate->descriptor;
                        break;
                    case 4:
                        XASSERT(actor_pool_state[4].allocation.arena && candidate_index < ARENA_FORWARD_ACTOR_COUNT);

                        arena_candidate = &arena_forward_actors[candidate_index];
                        candidate_spatial = &arena_candidate->spatial;
                        candidate_descriptor = &arena_candidate->descriptor;
                        break;
                    case 5:
                        XASSERT(actor_pool_state[5].allocation.arena && candidate_index < ARENA_REVERSE_ACTOR_COUNT);

                        arena_candidate = &arena_reverse_actors[candidate_index];
                        candidate_spatial = &arena_candidate->spatial;
                        candidate_descriptor = &arena_candidate->descriptor;
                        break;
                    case 6:
                        XASSERT(actor_pool_state[6].allocation.reservation && candidate_index < COMPACT_ACTOR_LIMIT && candidate_index < actor_pool_state[6].capacity);

                        compact_candidate = &compact_actors[candidate_index];
                        candidate_spatial = &compact_candidate->spatial;
                        candidate_descriptor = &compact_candidate->descriptor;
                        break;
                    default:
                        XASSERT(0);
                }
                XASSERT(candidate_spatial);

                dx = candidate_spatial->position.x - spatial_owner->position.x;
                dz = candidate_spatial->position.z - spatial_owner->position.z;
                sign = ((sint32)dx) >> 31;
                dx = dx + sign ^ sign;
                sign = ((sint32)dz) >> 31;
                dz = dz + sign ^ sign;
                if (((sint32)(dx + dz - ((sint32)((((sint32)dx) < ((sint32)dz)) ? dx : dz)) / 2)) < radius)
                {
                    kind = packed >> 5;
                    if (!phase)
                    {
                        RIDER_ACTOR *rider = rider_owner;
                        if (!kind)
                        {
                            RIDER_ACTOR *other_rider = rider_candidate;
                            magnitude = rider->dynamics.steer_angle;
                            sign = magnitude >> 31;
                            magnitude = magnitude + sign ^ sign;
                            actor_moving = rider->motion.mode_flags & 0x1E0 && (rider->motion.mode_flags & 0x200000 || magnitude > 45752);
                            magnitude = other_rider->dynamics.steer_angle;
                            sign = magnitude >> 31;
                            magnitude = magnitude + sign ^ sign;
                            candidate_moving = other_rider->motion.mode_flags & 0x1E0 && (other_rider->motion.mode_flags & 0x200000 || magnitude > 45752);
                            if ((candidate_moving || !actor_moving) && ((uint16)rider_body_require(rider->motion.body)->action_selection))
                            {
                                if ((actor_moving || !candidate_moving) && ((uint16)rider_body_require(other_rider->motion.body)->action_selection))
                                    resolve_riders(rider, other_rider, 0);
                                else
                                    rider_resolve_actor_motion_contact(rider, candidate_spatial, candidate_descriptor);
                            }
                            else
                                rider_resolve_actor_motion_contact(other_rider, &rider->motion.spatial, &rider->motion.descriptor);
                        }
                    }
                    else if (!pass)
                    {
                        RIDER_ACTOR *rider = rider_owner;
                        switch (kind)
                        {
                            case 1:

                            case 2:
                                if (((uint32)(((uint16)((kind == 1) ? body_candidate->action_selection : ambient_candidate->action_selection)) - 60)) >= 4)
                                    rider_resolve_dynamic_actor_contact(rider, kind == 1 ? body_candidate : NULL, kind == 2 ? ambient_candidate : NULL);
                                break;

                            case 3:
                                resolve_rider_contact(rider, passing_candidate);
                                break;

                            case 4:
                            {
                                ARENA_CONTACT_MOTION *candidate_motion = &arena_candidate->contact_motion;
                                ARENA_ACTOR *candidate_owner = arena_candidate;
                                XASSERT(candidate_motion && candidate_owner);

                                if (geometry_model_header(candidate_owner->model.geometry).flags & 2 && !(candidate_motion->flags & 0x1A06))
                                    resolve_surface(rider, candidate_spatial, candidate_descriptor);
                                else
                                    rider_resolve_actor_motion_contact(rider, candidate_spatial, candidate_descriptor);
                                break;
                            }

                            case 5:
                                if (((sint32)candidate_spatial->collision.half_width) > 65536 && ((sint32)candidate_spatial->collision.half_length) > 65536)
                                    rider_resolve_box_surface_contact(rider, candidate_spatial, candidate_descriptor);
                                else
                                    rider_resolve_actor_motion_contact(rider, candidate_spatial, candidate_descriptor);
                                break;

                            case 6:
                                if (compact_candidate->descriptor.state.geometry_kind)
                                    resolve_surface(rider, candidate_spatial, candidate_descriptor);
                                else if (((sint32)compact_candidate->spatial.collision.half_width) > 65536 && ((sint32)compact_candidate->spatial.collision.half_length) > 65536)
                                    rider_resolve_box_surface_contact(rider, candidate_spatial, candidate_descriptor);
                                else
                                    rider_resolve_actor_motion_contact(rider, candidate_spatial, candidate_descriptor);
                                break;
                        }
                    }
                    else if (pass == 1 || pass == 2)
                    {
                        if (kind == 1 || kind == 2)
                            step_hook();
                        else if (kind == 3)
                            actor_resolve_passing_contact(pass == 1 ? body_owner : NULL, pass == 2 ? ambient_owner : NULL, passing_candidate);
                        else if (kind == 4 || kind == 5)
                            actor_resolve_bounds_contact(pass == 1 ? body_owner : NULL, pass == 2 ? ambient_owner : NULL, candidate_spatial, candidate_descriptor);
                        else if (kind == 6)
                            actor_resolve_bounds_contact(pass == 1 ? body_owner : NULL, pass == 2 ? ambient_owner : NULL, candidate_spatial, candidate_descriptor);
                    }
                    else if (pass == 3)
                    {
                        if (kind == 3)
                            passing_resolve_pair_contact(passing_owner, passing_candidate);
                        else if (kind == 4)
                            arena_resolve_actor_bounds(spatial_owner, arena_candidate);
                    }
                    else if (pass == 4)
                    {
                        if (kind == 5)
                            collision_resolve_box_contact(arena_owner, NULL, candidate_spatial);
                        else if (kind == 6)
                            collision_resolve_box_contact(arena_owner, NULL, candidate_spatial);
                    }
                }
                for (point = 0; point < 4; ++point)
                {
                    if (collision_state.links[nodes[point]].actor_id == packed)
                        nodes[point] = collision_state.links[nodes[point]].next;
                }
            }

            if (phase && !pass)
            {
                RIDER_ACTOR *rider = rider_owner;
                state = actor_resolve_road_contact(model_owner, NULL, (rider->motion.mode_flags & 0x600) != 0);
                linked = rider->motion.paired_rider;
                if (linked && ((state & 1) != (state & 2) >> 1 || !state && ((sint32)spatial_owner->surface_contact.state.flags) >> 20 & 15))
                    actor_resolve_road_contact(&linked->motion.model, NULL, (rider->motion.mode_flags & 0x600) != 0);
                if (!(rider->motion.mode_flags & 0x600) || rider->motion.state_flags & 0x800000)
                {
                    if (rider->motion.state_flags & 0x400000 && !(rider->motion.mode_flags & 15) && rider_apply_contact_normal(rider_owner, (RIDER_SUPPORT){.kind = RIDER_SUPPORT_ACTOR, .source.actor = {&rider_owner->motion.descriptor, &rider_owner->motion.spatial}}, &rider->pose.steer_dir[0], 4))
                    {
                        race_audio_play_positioned_sound(spatial_owner->position.x, spatial_owner->position.z, ((rider->motion.state_flags & 14) ? 17 : 3), 0);
                        if (descriptor_owner->state.tag < cur_session->player_count && rider_body_require(rider->motion.body)->mode < 2 && !session_state.race_control.demo_mode)
                            rider_collision_feedback(rider, NULL, spatial_owner->speed, 1464860, 1);
                    }
                }
                else
                    rider_resolve_vertical_contact(rider);
            }
            else if (phase && (pass == 1 || pass == 2))
            {
                actor_resolve_road_contact(model_owner, NULL, ((pass == 1) ? body_owner->flags : ambient_owner->flags) >> 30 & 1);
                if ((((pass == 1) ? body_owner->flags : ambient_owner->flags) & 0xC0000000) == 0x40000000 && ((sint32)vector3_dot((spatial_owner->collision.basis.values + 3), spatial_owner->direction.values)) > 0)
                    actor_resolve_airborne_contact(pass == 1 ? body_owner : NULL, pass == 2 ? ambient_owner : NULL);
            }
            else if (phase && pass == 4)
            {
                ARENA_CONTACT_MOTION *contact_motion = &arena_owner->contact_motion;
                XASSERT(contact_motion);

                actor_resolve_road_contact(model_owner, NULL, contact_motion->flags >> 1 & 1);
                if ((contact_motion->flags & 3) == 2 && ((sint32)vector3_dot((spatial_owner->collision.basis.values + 3), spatial_owner->direction.values)) > 0)
                {
                    for (point = 0; point < 3; ++point)
                    {
                        normal[point] = (uint16)-spatial_owner->collision.basis.values[3 + point];
                    }

                    arena_apply_plane_contact(arena_owner, spatial_owner->collision.origin.values, normal, 1);
                }
            }
        next_actor:
            --remaining;
            ++actor_index;
        }

        if (phase == 1 && collision_state.contact_count)
            apply_contacts();
    }

    return 0;
}

uint32 collision_clear_player_barrier(uint32 object, uint32 index)
{
    COLLISION_PLAYER_BARRIER *record = &collision_player_barriers[index];
    uint32 active = record->active;

    FUNCTION_MARKER(0x800A3ECC, "RASHCDG.BIN");
    if ((sint16)active)
    {
        uint32 resource_id = record->resource_id;
        if (resource_id == object)
        {
            record->active = 0;
            record->resource_id = 0;
        }
        return resource_id;
    }
    return active;
}

void collision_cache_player_barrier(const void *definition_bytes, uint32 resource_id, uint32 player_index)
{
    FUNCTION_MARKER(0x80012BA8, "SLUS_010.53");
    COLLISION_PLAYER_BARRIER *barrier = &collision_player_barriers[player_index];
    COLLISION_BARRIER_INPUT definition;
    memcpy(&definition, definition_bytes, sizeof(definition));
    barrier->road_key = definition.road_key;
    barrier->position[0] = definition.pos[0];
    barrier->position[1] = definition.pos[1];
    barrier->position[2] = definition.pos[2];
    barrier->normal[0] = definition.normal[0];
    barrier->normal[1] = definition.normal[1];
    barrier->normal[2] = definition.normal[2];
    barrier->resource_id = resource_id;
    barrier->active = 1;
    return;
}

static void negate_normal(sint16 normal[3])
{
    uint32 axis;
    for (axis = 0; axis < 3; ++axis)
    {
        normal[axis] = (uint16)-normal[axis];
    }
}

uint32 actor_resolve_road_contact(MODEL_BINDING *binding, CAMERA *camera, uint32 mode)
{
    sint16 normal[3];
    VEC3 edge_a;
    VEC3 edge_b;
    VEC3 probe_a;
    VEC3 forward_probe;
    VEC3 response;
    VEC3 contact_point;
    uint32 contact_depth;
    uint32 contact_count;
    uint32 vertex_group = 1;
    uint32 camera_contact = 0;
    uint32 side_flags = 0;
    sint32 side_limit = 2048;
    RIDER_ACTOR *tracked = NULL;
    sint32 best_distance = 0x7FFF0000;
    uint32 surface_time = 0;
    ROAD_ZONE *best_surface = NULL;
    uint32 contact_face = 0;
    uint32 previous_material;
    uint32 flags = 0;
    const ROAD_BLOCK *road_block;
    CAMERA *contact_camera = NULL;
    uint32 group_count;
    uint32 group_index = 0;
    uint32 segment_count;
    uint32 segment_start;
    uint32 outer_index;
    FUNCTION_MARKER(0x800B3AD0, "RASHCDG.BIN");
    XASSERT((binding != NULL) != (camera != NULL));

    ACTOR_SPATIAL *spatial_owner = camera ? (&camera->spatial) : model_owner_spatial(binding);
    ACTOR_DESCRIPTOR *descriptor_owner = camera ? (&camera->descriptor) : model_owner_descriptor(binding);
    RIDER_ACTOR *primary_rider = (binding && binding->owner.kind == MODEL_OWNER_RIDER) ? binding->owner.actor.rider : (NULL);
    RIDER_BODY_STATE *primary_body = (binding && binding->owner.kind == MODEL_OWNER_BODY) ? binding->owner.actor.body : (NULL);
    XASSERT(spatial_owner && descriptor_owner);

    const sint16 *actor_normal = spatial_owner->direction.values;
    previous_material = spatial_owner->surface_contact.state.flags >> 20;
    spatial_owner->surface_contact.state.flags &= 0x000FFFEF;
    road_block = spatial_owner->route.state.block_ref;
    if (descriptor_owner->state.tag >> 5 == 4 && (descriptor_owner->state.tag & 31) >= 30)
    {
        camera_contact = 1;
        contact_camera = camera;
        XASSERT(contact_camera);

        contact_camera->contact.surface_ref = NULL;
    }
    {
        const ROAD_SELECTION_RECORD *direct_group = spatial_owner->road_selection.state.record_ref;
        if (direct_group)
        {
            const ROAD_SELECTION_RECORD *native_group = direct_group;
            segment_count = native_group->fields.segment_count;
            if (!segment_count)
                return 0;
            if (!(spatial_owner->surface_contact.state.flags & 1))
            {
                if (!spatial_owner->surface_contact.state.first_surface_ref || spatial_owner->surface_contact.state.band.kind == 4)
                    return 0;
            }
            side_flags = 0;
            flags = 0x100;
            group_count = 1;
            segment_start = native_group->fields.first_segment;
        }
        else
        {
            const ROAD_SIDE_SELECTION *selector = spatial_owner->road_selection.state.side_ref;
            const ROAD_SELECTION_RECORD *entry;
            if (!selector || !spatial_owner->surface_contact.state.first_surface_ref)
                return 0;
            if (spatial_owner->route.state.lateral >= 0)
            {
                group_count = selector[1].selection_count;
                if (!group_count)
                    return 0;
                group_index = selector[1].first_selection;
                if (((sint32)(spatial_owner->surface_contact.state.surface_parameter * ((sint16)((uint16)spatial_owner->surface_contact.state.sides[1].material_word)) - 0x8000)) < spatial_owner->route.state.lateral)
                    flags = 0x80;
            }
            else
            {
                group_count = selector[0].selection_count;
                if (!group_count)
                    return 0;
                group_index = selector[0].first_selection;
                if (((sint32)(spatial_owner->surface_contact.state.surface_parameter * ((sint16)((uint16)spatial_owner->surface_contact.state.sides[0].material_word)) - 0x8000)) < ((sint32)(0u - spatial_owner->route.state.lateral)))
                    flags = 0x40;
            }
            entry = road_block_selection(road_block, group_index);
            segment_count = entry->fields.segment_count;
            segment_start = entry->fields.first_segment;
            if (!mode && !camera_contact && !flags)
                return 0;
        }
    }
    {
        uint32 type = descriptor_owner->state.tag >> 5;
        uint32 rider_contact_mode = type == 0;
        if (!type)
        {
            RIDER_ACTOR *rider = primary_rider;
            XASSERT(rider);

            tracked = rider;
            rider_contact_mode += rider->list_node.next == 0;
            if (rider->list_node.next)
                rider_update_displacement_motion(rider);
            if ((sint32)(rider->dynamics.heading_angle < 0 ? (0 - ((uint32)rider->dynamics.heading_angle)) : (uint32)rider->dynamics.heading_angle) >= 2130)
                vertex_group = 2;
            if (rider->motion.paired_rider && rider->list_node.next && !(spatial_owner->participation_flags.word & 8))
            {
                actor_update_camera_visibility(spatial_owner, camera ? camera->view_distance : binding->view_distance, 1310720, 1835008);
                rider->motion.paired_rider->motion.spatial.participation_flags.word = rider->motion.paired_rider->motion.spatial.participation_flags.word & 0xFFFF0000 | (uint16)spatial_owner->participation_flags.word;
            }
            if (((sint32)((uint32)rider->dynamics.bank_angle)) < 0)
                side_flags |= 2;
        }
        for (outer_index = 0; outer_index < group_count; ++outer_index, ++group_index)
        {
            ROAD_ZONE *geometry;
            ROAD_ZONE *surface;
            ROAD_ZONE *last_surface;
            uint32 zone_index;
            uint32 last_zone_index;
            sint32 direction;
            uint32 surface_index;
            uint16 previous_flags = 0;
            if (outer_index)
            {
                const ROAD_SELECTION_RECORD *entry = road_block_selection(road_block, group_index);
                segment_start = entry->fields.first_segment;
                segment_count = entry->fields.segment_count;
                if (camera_contact && contact_camera->contact.surface_ref)
                    return 1;
            }
            geometry = road_block_zone(road_block, segment_start);
            zone_index = segment_start;
            surface = geometry;
            last_zone_index = segment_start + segment_count - 1;
            last_surface = road_block_zone(road_block, last_zone_index);
            direction = 1;
            {
                const ROAD_PIECE *basis = spatial_owner->route.state.piece_ref;
                XASSERT(basis);

                sint32 start_plane_projection = vector3_dot_offset(geometry->endpoints[0].values, basis->normal, basis->origin.values);
                sint32 end_plane_projection = vector3_dot_offset(last_surface->endpoints[1].values, basis->normal, basis->origin.values);
                vector3_add_scaled(last_surface->endpoints[1].values, basis->normal, (uint32)(start_plane_projection - end_plane_projection), edge_b.values);
                if (((sint32)vector3_dot_offset(edge_b.values, actor_normal, spatial_owner->position.values)) < ((sint32)vector3_dot_offset(geometry->endpoints[0].values, actor_normal, spatial_owner->position.values)))
                {
                    direction = -1;
                    surface = last_surface;
                    zone_index = last_zone_index;
                }
            }
            flags &= 0xFFFEF3FF;
            surface_index = 0;
            while (surface_index < segment_count)
            {
                ROAD_ZONE *selected = NULL;
                surface = road_block_zone(road_block, zone_index);
                uint32 material;
                uint32 contact_flags;
                uint32 contact_vertex = 8;
                sint32 contact_distance = 0;
                sint32 motion_distance;
                sint32 surface_offset;
                sint32 tangent_ratio;
                sint32 start_distance_estimate = 0;
                sint32 end_distance_estimate = 0;
                if ((surface->flags & 15) == 0 || (surface->flags & 15) >= 9)
                    surface->flags = 1026;
                if (camera_contact)
                {
                    if (!(surface->flags & 0x100))
                        goto reject_surface;
                    if (contact_camera->contact.surface_ref)
                    {
                        if ((flags & 0x10800) != 0x10000)
                            return 1;
                        camera_update_contact_motion(contact_camera, 1);
                        flags |= 0x800;
                    }
                    flags &= ~0x20000;
                    if (!(flags & 0x18))
                    {
                        if (!(flags & 0x800))
                            flags &= ~0x10000;
                        if (flags & 0x400)
                        {
                            selected = road_block_zone(road_block, last_zone_index - direction);
                            flags &= ~0x400;
                        }
                        else if (surface_index < segment_count - 1 && road_block_zone(road_block, zone_index + direction)->flags & 0x100)
                        {
                            sint32 current_dot;
                            sint32 next_dot;
                            last_zone_index = zone_index + direction;
                            last_surface = road_block_zone(road_block, last_zone_index);
                            edge_a.x = (last_surface->endpoints[0].x + last_surface->endpoints[1].x) / 2;
                            edge_a.y = (last_surface->endpoints[0].y + last_surface->endpoints[1].y) / 2;
                            edge_a.z = (last_surface->endpoints[0].z + last_surface->endpoints[1].z) / 2;
                            contact_distance = vector3_dot_offset(edge_a.values, surface->normal, surface->endpoints[1].values);
                            current_dot = vector3_dot(surface->normal, actor_normal);
                            next_dot = vector3_dot(last_surface->normal, actor_normal);
                            if (contact_distance <= 0x8000)
                            {
                                if (!(flags & 0x10000) && current_dot < -46333)
                                    flags |= 0x400;
                            }
                            else if ((current_dot < 0 ? (0 - ((uint32)current_dot)) : (uint32)current_dot) < (next_dot < 0 ? (0 - ((uint32)next_dot)) : (uint32)next_dot))
                                flags |= 0x10400;
                            else
                                flags |= 0x10000;
                        }
                        if (!(flags & 0x400) && surface_index && road_block_zone(road_block, zone_index - direction)->flags & 0x100)
                        {
                            sint32 previous_dot = vector3_dot(surface->normal, road_block_zone(road_block, zone_index - direction)->normal);
                            sint32 actor_dot = vector3_dot(surface->normal, actor_normal);
                            if (previous_dot <= 46332 && actor_dot > 56754)
                                flags |= 0x20000;
                            if (flags & 0x20000)
                                flags &= ~0x10000;
                        }
                        if (flags & 0x400)
                            selected = last_surface;
                    }
                }
                if (!selected)
                    selected = surface;
                contact_flags = flags & ~0x200;
                material = selected->flags;
                if (((sint16)material) != ((sint16)previous_flags))
                    contact_flags |= 0x200;
                normal[0] = selected->normal[0];
                normal[1] = selected->normal[1];
                normal[2] = selected->normal[2];
                edge_a.x = selected->endpoints[0].x;
                edge_a.y = selected->endpoints[0].y;
                edge_a.z = selected->endpoints[0].z;
                edge_b.x = selected->endpoints[1].x;
                edge_b.y = selected->endpoints[1].y;
                edge_b.z = selected->endpoints[1].z;
                previous_flags = (uint16)material;
                surface_offset = selected->retained_word;
                if ((uint32)(normal[1] < 0 ? -normal[1] : (sint32)normal[1]) >= 65)
                {
                    normal[1] = (uint16)0;
                    vector3_normalize(normal);
                }
                flags = contact_flags & 0xFFFFFFE0;
                if (flags & 0x200 && (material & 15) == 5 && (mode || camera_contact))
                {
                    if ((previous_material & 15) != 5 && !camera_contact && spatial_owner->position.y < spatial_owner->route.state.piece_ref->origin.y - surface_offset + 65536)
                    {
                        normal[0] = spatial_owner->route.state.piece_ref->tangent[0];
                        normal[1] = spatial_owner->route.state.piece_ref->tangent[1];
                        normal[2] = spatial_owner->route.state.piece_ref->tangent[2];
                        flags |= 8;
                        ++segment_count;
                        if (((sint32)((uint32)spatial_owner->road_position.direction)) > 0)
                            negate_normal(normal);
                        if (direction < 0)
                        {
                            edge_a.x = selected->endpoints[1].x;
                            edge_a.y = selected->endpoints[1].y;
                            edge_a.z = selected->endpoints[1].z;
                        }
                        {
                            const ROAD_PIECE *basis = spatial_owner->route.state.piece_ref;
                            XASSERT(basis);

                            const ROAD_SURFACE_DATA *collision = spatial_owner->surface_contact.state.first_surface_ref;
                            vector3_add_scaled(edge_a.values, basis->normal, ((((sint32)((uint32)spatial_owner->route.state.lateral)) >= 0) ? (0 - collision->profiles[1].main_width) : (0 - collision->profiles[0].main_width)), edge_b.values);
                        }
                    }
                    else if (camera_contact || spatial_owner->direction.y < 0)
                    {
                        flags |= 0x10;
                        normal[0] = 0;
                        normal[1] = 0x1000;
                        normal[2] = (uint16)0;
                        ++segment_count;
                        const ROAD_PIECE *basis = spatial_owner->route.state.piece_ref;
                        XASSERT(basis);

                        const ROAD_SURFACE_DATA *collision = spatial_owner->surface_contact.state.first_surface_ref;
                        vector3_add_scaled(basis->origin.values, basis->side_axis, surface_offset, edge_a.values);
                        vector3_add_scaled(edge_a.values, basis->normal, collision->profiles[1].main_width, edge_b.values);
                        vector3_add_scaled(edge_a.values, basis->normal, collision->profiles[0].main_width, edge_a.values);
                    }
                }
                if (!(flags & 0x1D8))
                    goto outer_next;
                {
                    uint32 axis;
                    for (axis = 0; axis < 2; ++axis)
                    {
                        const sint32 *endpoint = axis ? edge_b.values : edge_a.values;
                        uint32 dx = spatial_owner->position.x - (uint32)endpoint[0];
                        uint32 dz = spatial_owner->position.z - (uint32)endpoint[2];
                        sint32 sign_x = ((sint32)dx) >> 31;
                        sint32 sign_z = ((sint32)dz) >> 31;
                        sint32 high = dx + sign_x ^ sign_x;
                        sint32 low = dz + sign_z ^ sign_z;
                        sint32 combined;
                        sint32 estimate;
                        if (high < low)
                        {
                            sint32 swap = high;
                            high = low;
                            low = swap;
                        }
                        combined = low + ((uint32)(low >> 1));
                        estimate = high - ((uint32)(high >> 5)) - (high >> 7) + (combined >> 2) + (combined >> 6);
                        if (axis)
                            end_distance_estimate = estimate;
                        else
                            start_distance_estimate = estimate;
                    }

                    if (start_distance_estimate > 12517376 || end_distance_estimate > 12517376)
                        goto reject_surface;
                }
                if (material & 0x400)
                {
                    if (descriptor_owner->state.tag >> 5 == 1 && (material & 0xA00) == 0 && rider_body_require(primary_body)->mode == 4)
                        goto reject_surface;
                    flags |= vector3_dot_offset(spatial_owner->previous_position.values, normal, edge_a.values) >> 31;
                    if ((material & 15) == 1 && flags & 1)
                        goto reject_surface;
                }
                motion_distance = ((uint32)fixed_mul(collision_state.time_step, spatial_owner->speed));
                side_flags &= 0xFFFFFFF2;
                if (!camera_contact && !(flags & 0x18) && !(material & 0x800))
                {
                    int test = (uint32)(descriptor_owner->state.tag >> 5) < 2 && ((uint32)(descriptor_owner->state.tag & 31)) < cur_session->player_count;
                    if (!test)
                        test = actor_update_camera_visibility(spatial_owner, camera ? camera->view_distance : binding->view_distance, 1310720, 1835008) != 0;
                    if (test)
                    {
                        sint32 dot = vector3_dot(actor_normal, normal);
                        uint32 absolute = (dot < 0 ? (0 - ((uint32)dot)) : (uint32)dot);
                        if ((previous_material & 15) == 0 || motion_distance >= 132 && absolute > 5701)
                        {
                            flags |= 4;
                            if (motion_distance < 0x20000)
                                motion_distance = 0x20000;
                            if (rider_contact_mode)
                            {
                                side_flags |= 4 * ((spatial_owner->direction.z * normal[0] >= spatial_owner->direction.x * normal[2]) ^ flags & 1) | (absolute <= 37485);
                            }
                        }
                    }
                    else if ((previous_material & 15) == 0 || ((sint32)(motion_distance < 0 ? (0 - ((uint32)motion_distance)) : (uint32)motion_distance)) >= 131)
                    {
                        sint32 dot = vector3_dot(actor_normal, normal);
                        if ((dot < 0 ? (0 - ((uint32)dot)) : (uint32)dot) >= 11469)
                        {
                            flags |= 2;
                            if (!(flags & 0x20))
                            {
                                vector3_add_scaled(spatial_owner->position.values, actor_normal, (uint32)-motion_distance, probe_a.values);
                                vector3_add_scaled(spatial_owner->position.values, actor_normal, (uint32)fixed_mul(46333, spatial_owner->collision.half_width + spatial_owner->collision.half_length), forward_probe.values);
                                if (vertex_group == 1)
                                    vertex_group = ((sint32)vector3_dot(actor_normal, (spatial_owner->world_basis.values + 6))) >= 0;
                                flags |= 0x20;
                            }
                        }
                    }
                }
                if (flags & 4)
                {
                    uint32 order = probe_order[side_flags];
                    uint32 index;
                    sint32 travel_distance = motion_distance;
                    for (index = 0; index < 8; ++index)
                    {
                        sint32 candidate;
                        contact_vertex = rider_contact_mode ? (order >> (4 * index) & 7) : (7 - index & 7);
                        vector3_add_scaled(spatial_owner->geometry.vertices[contact_vertex].values, actor_normal, (uint32)-travel_distance, probe_a.values);
                        candidate = plane_intersection_scale(probe_a.values, actor_normal, normal, edge_a.values);
                        if (candidate >= -4096 && candidate <= ((sint32)(travel_distance + 4096u)))
                        {
                            vector3_add_scaled(probe_a.values, actor_normal, candidate, contact_point.values);
                            contact_distance = -((sint32)vector3_dot_offset(spatial_owner->geometry.vertices[contact_vertex].values, normal, edge_a.values));
                            if (contact_distance < 4096)
                                contact_distance = 4096;
                            if (rider_contact_mode)
                            {
                                sint32 normal_dot = -((sint32)vector3_dot(normal, actor_normal));
                                if (normal_dot >= 132 && travel_distance >= 132)
                                {
                                    sint32 time_numerator = (sint32)fixed_mul(collision_state.time_step, contact_distance);
                                    sint32 time_denominator = (sint32)fixed_mul(normal_dot, travel_distance);
                                    uint32 ratio = fixed_unsigned_ratio(time_numerator > 0 ? (uint32)time_numerator : (0 - ((uint32)time_numerator)), time_denominator > 0 ? (uint32)time_denominator : (0 - ((uint32)time_denominator)));
                                    if (time_numerator > 0 != time_denominator > 0)
                                        ratio = 0 - ratio;
                                    surface_time = ratio;
                                }
                                if (((sint32)surface_time) > ((sint32)collision_state.time_step))
                                    surface_time = collision_state.time_step;
                            }
                            break;
                        }
                    }

                    if (index >= 8)
                        contact_vertex = 8;
                }
                else
                {
                    if (flags & 2)
                    {
                        sint32 probe_plane_distance = vector3_dot_offset(probe_a.values, normal, edge_a.values);
                        contact_vertex = 8;
                        if ((probe_plane_distance ^ ((sint32)vector3_dot_offset(forward_probe.values, normal, edge_a.values))) < 0)
                        {
                            uint32 index;
                            sint32 chosen = ((0 - (flags & 1)) & 0x80020000) + 0x3FFF0000;
                            for (index = 0; index < 8; ++index)
                            {
                                if (vertex_group == 2 || (index >> 1 & 1) == vertex_group)
                                {
                                    sint32 candidate = plane_intersection_scale(spatial_owner->geometry.vertices[index].values, actor_normal, normal, edge_a.values);
                                    if (flags & 1 && chosen < candidate || candidate < chosen)
                                    {
                                        contact_vertex = index;
                                        chosen = candidate;
                                    }
                                }
                            }

                            contact_distance = chosen;
                            if (contact_vertex < 8)
                                vector3_add_scaled(spatial_owner->geometry.vertices[contact_vertex].values, actor_normal, chosen, contact_point.values);
                        }
                    }
                    else
                    {
                        sint32 threshold = camera_contact ? 0x80000 : (((sint32)(3 * (spatial_owner->collision.half_length + spatial_owner->collision.half_width + ((sint32)spatial_owner->collision.height) / 2))) / 4);
                        if (flags & 1)
                            negate_normal(normal);
                        {
                            contact_vertex = actor_find_penetrating_vertex(spatial_owner->geometry.vertices, normal, edge_a.values, &contact_depth, &contact_count);
                        }
                        if (contact_count == 8)
                        {
                            uint32 identity = descriptor_owner->state.tag;
                            uint32 player_count = cur_session->player_count;
                            int apply_threshold = !(material & 0x800);
                            if (!apply_threshold && identity < player_count)
                            {
                                RIDER_ACTOR *rider = primary_rider;
                                XASSERT(rider);

                                RIDER_BODY_STATE *body = rider->motion.body;
                                rider_body_require(body);
                                apply_threshold = (body->flags & 0x80000) != 0;
                            }
                            if (!apply_threshold && identity >> 5 == 1 && ((sint32)(identity & 31)) < ((sint32)player_count))
                                apply_threshold = (rider_body_require(primary_body)->flags & 0x80000) != 0;
                            if (apply_threshold)
                            {
                                if (threshold < ((sint32)contact_depth))
                                    contact_vertex = 8;
                                if ((material & 15) == 2 && group_count >= 2)
                                    contact_vertex = 8;
                            }
                        }
                        if (contact_vertex < 8)
                        {
                            contact_distance = contact_depth;
                            vector3_add_scaled(spatial_owner->geometry.vertices[contact_vertex].values, normal, contact_distance, contact_point.values);
                        }
                    }
                }
                spatial_owner->surface_contact.state.flags = material << 20 | spatial_owner->surface_contact.state.flags & 0x000FFFEF;
                if (flags & 1)
                {
                    sint32 dx = edge_a.x - spatial_owner->position.x;
                    sint32 dz = edge_a.z - spatial_owner->position.z;
                    sint32 distance = ((uint32)fixed_mul(dx, dx)) + ((uint32)fixed_mul(dz, dz));
                    if (distance < best_distance)
                    {
                        best_surface = selected;
                        best_distance = distance;
                    }
                }
                if (contact_vertex == 8)
                    goto reject_surface;
                {
                    sint32 tangent_x;
                    sint32 tangent_z;
                    sint32 start_tangent_projection;
                    sint32 end_tangent_projection;
                    sint32 front_limit = 2048;
                    uint32 index;
                    if (flags & 0x10)
                    {
                        tangent_x = selected->normal[0] * 16;
                        tangent_z = selected->normal[2] * 16;
                    }
                    else
                    {
                        tangent_x = normal[2] * 16;
                        tangent_z = -normal[0] * 16;
                        if ((uint32)(normal[1] < 0 ? -normal[1] : (sint32)normal[1]) >= 65)
                        {
                            uint32 length = (uint32)fixed_mul(tangent_x, tangent_x);
                            uint32 tangent_norm;
                            uint32 rounding_norm;
                            uint32 denominator;
                            uint32 reciprocal;
                            int negative;
                            sint32 scale;
                            length += (uint32)fixed_mul(tangent_z, tangent_z);
                            negative = ((sint32)(fixed_sqrt12(length) << 2)) < 0;
                            tangent_norm = fixed_sqrt12(length) << 2;
                            rounding_norm = fixed_sqrt12(length) << 2;
                            if (negative)
                            {
                                tangent_norm = 0 - tangent_norm;
                                rounding_norm = 0 - rounding_norm;
                            }
                            denominator = (((sint32)tangent_norm) >> 1) + (((sint32)(rounding_norm - 2)) >> 31);
                            reciprocal = denominator ? (0x80000000 / denominator) : 0xffffffff;
                            scale = (negative ? (0 - reciprocal) : reciprocal);
                            tangent_x = (sint32)fixed_mul(tangent_x, scale);
                            tangent_z = (sint32)fixed_mul(tangent_z, scale);
                        }
                    }
                    start_tangent_projection = ((uint32)fixed_mul(tangent_x, contact_point.x - edge_a.x)) + ((uint32)fixed_mul(tangent_z, contact_point.z - edge_a.z));
                    end_tangent_projection = ((uint32)fixed_mul(tangent_x, edge_b.x - contact_point.x)) + ((uint32)fixed_mul(tangent_z, edge_b.z - contact_point.z));
                    tangent_ratio = start_tangent_projection;
                    if (material & 0x400)
                        front_limit = ((sint16)(uint16)((uint32)spatial_owner->speed >> 16)) / 16 * spatial_owner->collision.half_width + 2048;
                    if (!(material & 0x400) && camera_contact && flags & 0x10000)
                    {
                        side_limit = vector3_dot_offset(edge_b.values, (flags & 0x400) ? surface->normal : last_surface->normal, (flags & 0x400) ? surface->endpoints[0].values : last_surface->endpoints[0].values);
                        if ((side_limit < 0 ? (0 - ((uint32)side_limit)) : (uint32)side_limit) <= 0x8000)
                            side_limit = ((sint32)(3 * spatial_owner->collision.half_length)) / 2 + 2048 + 2 * spatial_owner->collision.half_width;
                        else
                        {
                            side_limit = 2048;
                            front_limit = ((sint32)(3 * spatial_owner->collision.half_length)) / 2 + 2 * spatial_owner->collision.half_width + 2048;
                        }
                    }
                    if (!(flags & 0x10000))
                        side_limit = front_limit;
                    if (front_limit < ((sint32)(start_tangent_projection < 0 ? (0 - ((uint32)start_tangent_projection)) : (uint32)start_tangent_projection)) && side_limit < ((sint32)(end_tangent_projection < 0 ? (0 - ((uint32)end_tangent_projection)) : (uint32)end_tangent_projection)) && (start_tangent_projection ^ end_tangent_projection) < 0)
                        goto reject_surface;
                    if ((material & 15) == 1 || mode && material & 0x400)
                    {
                        sint32 height = edge_a.y;
                        if (descriptor_owner->state.tag >> 5 < 3)
                        {
                            height = spatial_owner->collision.origin.y;
                            edge_a.y = height;
                        }
                        if ((material & 15) == 1 && selected->normal_parameter)
                        {
                            sint32 start_projection_mag = (start_tangent_projection < 0 ? (0 - ((uint32)start_tangent_projection)) : (uint32)start_tangent_projection);
                            sint32 projection_span = start_projection_mag + (end_tangent_projection < 0 ? (0 - ((uint32)end_tangent_projection)) : (uint32)end_tangent_projection);
                            uint32 ratio = fixed_unsigned_ratio((start_projection_mag > 0) ? ((uint32)start_projection_mag) : (0 - ((uint32)start_projection_mag)), (projection_span > 0) ? ((uint32)projection_span) : (0 - ((uint32)projection_span)));
                            if (start_projection_mag > 0 != projection_span > 0)
                                ratio = 0 - ratio;
                            tangent_ratio = ratio;
                            surface_offset = (selected->normal_parameter == 1) ? ((sint32)(0x10000 - ((uint32)tangent_ratio))) : tangent_ratio;
                        }
                        for (index = 0; index < 8; ++index)
                        {
                            if (height - surface_offset < spatial_owner->geometry.vertices[index].y)
                                break;
                        }

                        if (index >= 8)
                        {
                            int reject = 1;
                            if ((uint32)descriptor_owner->state.tag >> 5 < 2 && ((uint32)descriptor_owner->state.tag & 31) < cur_session->player_count && material & 0x200)
                            {
                                if (actor_find_penetrating_vertex(spatial_owner->geometry.vertices, normal, edge_a.values, NULL, &contact_count) != 8)
                                {
                                    sint32 dot = vector3_dot(actor_normal, normal);
                                    if ((dot < 0 ? (0 - ((uint32)dot)) : (uint32)dot) >= 22413)
                                    {
                                        if (contact_count == 8)
                                        {
                                            RIDER_BODY_STATE *owner = rider_contact_mode ? primary_rider->motion.body : primary_body;
                                            rider_body_require(owner);
                                            uint32 owner_identity;
                                            if (rider_contact_mode)
                                                owner_identity = descriptor_owner->state.tag;
                                            else
                                            {
                                                RIDER_ACTOR *owner_rider = owner->rider;
                                                XASSERT(owner_rider);

                                                owner_identity = owner_rider->motion.descriptor.state.tag;
                                            }
                                            XASSERT(owner_identity < CAMERA_COUNT);

                                            CAMERA *feedback_camera = &cameras[owner_identity];
                                            feedback_camera->director.play_ticks = 0xFFFF0000;
                                            feedback_camera->flags |= 0x40000;
                                            owner->flags |= 0x80000;
                                        }
                                    }
                                    else
                                    {
                                        reject = 0;
                                        if (dot > 0)
                                            negate_normal(normal);
                                        flags &= ~1;
                                    }
                                }
                            }
                            if (reject)
                                goto reject_surface;
                        }
                    }
                    if (flags & 2)
                    {
                        tangent_ratio = ((0 - (flags & 1)) & 0xFFFFC000) + 0x2000;
                        vector3_combine(actor_normal, normal, response.values, contact_distance - ((uint32)motion_distance) - 4096, tangent_ratio);
                        if (flags & 1)
                            negate_normal(normal);
                    }
                    else
                    {
                        if ((flags & 5) == 5)
                            negate_normal(normal);
                        if (descriptor_owner->state.tag >> 5 != 1 && !(flags & 4))
                            contact_distance += 0x2000u;
                        if (material & 0x400 && !(flags & 1))
                            contact_distance += ((uint32)(((sint16)(uint16)((uint32)spatial_owner->speed >> 16)) / 16)) << 13;
                        vector3_scale_short(contact_distance, normal, response.values);
                    }
                    if (rider_contact_mode)
                    {
                        RIDER_ACTOR *owner = tracked;
                        if (!tracked->list_node.next)
                        {
                            tracked = tracked->motion.paired_rider;
                            XASSERT(tracked);

                            owner = tracked;
                        }
                        owner->motion.impact_state = ((surface_time < owner->motion.impact_state) ? owner->motion.impact_state : surface_time);
                        if (spatial_owner->participation_flags.word & 4 && collision_state.contact_count < 8)
                        {
                            uint32 count = collision_state.contact_count;
                            COLLISION_CONTACT *queued_contact = collision_state.contacts + count;
                            queued_contact->actor_id = owner->motion.descriptor.state.tag;
                            queued_contact->zone = selected;
                            queued_contact->other_id = selected->parameter;
                            queued_contact->normal[0] = normal[0];
                            queued_contact->normal[1] = normal[1];
                            queued_contact->flags = ((uint16)material);
                            queued_contact->normal[2] = normal[2];
                            queued_contact->translation.x = response.x;
                            queued_contact->translation.y = response.y;
                            queued_contact->faces = surface_offset;
                            queued_contact->depth = contact_distance;
                            queued_contact->translation.z = response.z;
                            if (rider_contact_mode < 2)
                                collision_state.contact_count = count + 1;
                            else
                                collision_state.contact_count = count + collision_merge_contact(queued_contact);
                        }
                        else
                        {
                            sint16 contact_normal[3];
                            VEC3 contact_translation;
                            contact_normal[0] = normal[0];
                            contact_translation.x = response.x;
                            contact_normal[1] = normal[1];
                            contact_translation.y = response.y;
                            contact_normal[2] = normal[2];
                            contact_translation.z = response.z;

                            rider_resolve_surface_contact(tracked, contact_normal, material, surface_offset, selected, contact_translation.values);
                            response.x = contact_translation.x;
                            response.y = contact_translation.y;
                            response.z = contact_translation.z;
                        }
                    }
                    else if (camera_contact)
                    {
                        if (flags & 0x20000)
                        {
                            sint32 chosen = tangent_ratio;
                            sint32 cross = road_block_zone(road_block, zone_index - direction)->normal[0] * ((sint16)(tangent_x >> 4)) / 4 + road_block_zone(road_block, zone_index - direction)->normal[2] * ((sint16)(tangent_z >> 4)) / 4;
                            sint32 impulse;
                            if ((cross ^ (sint32)(((uint32)fixed_mul(edge_b.x - edge_a.x, tangent_x)) + ((uint32)fixed_mul(edge_b.z - edge_a.z, tangent_z)))) >= 0)
                                chosen = end_tangent_projection;
                            impulse = (chosen < 0 ? (0 - ((uint32)chosen)) : (uint32)chosen) + 0x4000;
                            if (cross < 0)
                                impulse = 0u - impulse;
                            response.x = response.x + ((uint32)fixed_mul(tangent_x, impulse));
                            response.z = response.z + ((uint32)fixed_mul(tangent_z, impulse));
                        }
                        actor_translate_bounds(binding, camera, response.values, 0);
                        if (!contact_camera->contact.surface_ref)
                            contact_camera->contact.surface_ref = selected;
                    }
                    else
                    {
                        actor_translate_bounds(binding, camera, response.values, 1);
                        uint32 actor_type = (uint32)descriptor_owner->state.tag >> 5;
                        if (actor_type == 2)
                        {
                            uint32 slot = descriptor_owner->state.tag & 31;
                            XASSERT(slot < AMBIENT_ACTOR_LIMIT);

                            AMBIENT_ACTOR_STATE *target = actor_pool_state[2].allocation.reservation ? &ambient_actor_states[slot] : NULL;
                            actor_apply_impact_response(NULL, target, normal, 0, normal, 1, 0);
                        }
                        else if (actor_type == 4)
                        {
                            uint32 slot = descriptor_owner->state.tag & 31;
                            XASSERT(slot < ARENA_FORWARD_ACTOR_COUNT && actor_pool_state[4].allocation.arena);

                            arena_apply_plane_contact(&arena_forward_actors[slot], NULL, normal, 0xFFFFFFFF);
                        }
                        else if (actor_type == 1)
                        {
                            uint32 slot = descriptor_owner->state.tag & 31;
                            XASSERT(slot < RIDER_ACTOR_LIMIT);

                            rider_body_resolve_surface_impact(&rider_body_states[slot], normal);
                        }
                    }
                    contact_face = contact_vertex | 0x100;
                }
                if (!camera_contact)
                {
                    spatial_owner->surface_contact.state.flags |= 16 * (flags & 1);
                    return contact_face;
                }
            reject_surface:
                ++surface_index;

                if (!(flags & 0x18))
                {
                    zone_index += direction;
                }
                continue;
            }

        outer_next:
            continue;
        }
    }
    if (!contact_face && best_surface)
    {
        sint32 start_plane_projection;
        sint32 end_plane_projection;
        spatial_owner->surface_contact.state.flags |= 0x10;
        const ROAD_PIECE *basis = spatial_owner->route.state.piece_ref;
        XASSERT(basis);

        start_plane_projection = vector3_dot_offset(best_surface->endpoints[0].values, basis->normal, basis->origin.values);
        end_plane_projection = vector3_dot_offset(best_surface->endpoints[1].values, basis->normal, basis->origin.values);
        start_plane_projection = start_plane_projection < 0 ? (0 - ((uint32)start_plane_projection)) : (uint32)start_plane_projection;
        end_plane_projection = end_plane_projection < 0 ? (0 - ((uint32)end_plane_projection)) : (uint32)end_plane_projection;
        spatial_owner->surface_contact.state.flags = ((uint32)((sint16)(((end_plane_projection < start_plane_projection) ? start_plane_projection : end_plane_projection) >> 13))) << 8 | spatial_owner->surface_contact.state.flags & 0xFFF000FF;
    }
    return contact_face;
}

uint32 collision_reflect_motion(const sint16 surface_normal[3], sint16 *direction, sint32 *speed, sint32 movement[3], sint32 response_weight, sint32 min_speed, uint32 zero_vertical)
{
    sint32 normal_projection;
    sint32 normal_y_mag;
    int wall_contact;
    sint32 reflection_scale;
    uint32 i;

    FUNCTION_MARKER(0x80084564, "RASHCDG.BIN");
    normal_projection = vector3_dot(direction, surface_normal);
    if (normal_projection >= 0)
        return 0xFFFFFFFF;
    normal_y_mag = surface_normal[1];
    if (normal_y_mag < 0)
        normal_y_mag = -normal_y_mag;
    wall_contact = normal_y_mag < 2048;

    if (wall_contact && direction[1] < 0)
    {
        sint32 tangent_x = -surface_normal[2] * 16;
        sint32 tangent_z = surface_normal[0] * 16;
        uint32 tangent_roots[3];
        uint32 normalization_denominator;
        uint32 reciprocal_bits;
        int negative_length;
        sint32 unit_tangent_x;

        for (i = 0; i < 3; ++i)
        {
            uint32 tangent_x_sq = (uint32)fixed_mul(tangent_x, tangent_x);
            uint32 tangent_z_sq = (uint32)fixed_mul(tangent_z, tangent_z);

            tangent_roots[i] = fixed_sqrt12(tangent_x_sq + tangent_z_sq);
        }
        negative_length = ((sint32)(tangent_roots[0] << 2)) < 0;
        if (negative_length)
        {
            normalization_denominator = (((sint32)(0 - (tangent_roots[1] << 2))) >> 1) + (((sint32)(0 - (tangent_roots[2] << 2) - 2)) >> 31);
        }
        else
        {
            normalization_denominator = (((sint32)(tangent_roots[1] << 2)) >> 1) + (((sint32)((tangent_roots[2] << 2) - 2)) >> 31);
        }
        reciprocal_bits = normalization_denominator ? 0x80000000 / normalization_denominator : 0xFFFFFFFF;
        if (negative_length)
            reciprocal_bits = 0 - reciprocal_bits;
        unit_tangent_x = (sint32)fixed_mul(tangent_x, reciprocal_bits);
        sint32 unit_tangent_z = (sint32)fixed_mul(tangent_z, reciprocal_bits);
        sint32 direction_x = (sint16)(*direction) * 16;
        sint32 direction_z = direction[2] * 16;
        sint32 doubled_projection = (((uint32)fixed_mul(unit_tangent_x, direction_x)) + ((uint32)fixed_mul(unit_tangent_z, direction_z))) << 1;
        sint32 reflected_x = (uint32)fixed_mul(doubled_projection, unit_tangent_x) - direction_x;
        direction[0] = (sint16)(reflected_x >> 4);
        if (zero_vertical)
        {
            direction[1] = 0;
        }
        else
        {
            direction[1] = (sint16)((sint32)(46333 - ((uint32)direction[1] << 4)) >> 5);
        }
        sint32 reflected_z = (uint32)fixed_mul(doubled_projection, unit_tangent_z) - direction_z;
        direction[2] = (sint16)(reflected_z >> 4);
        min_speed /= 2;
    }
    else
    {
        sint32 incidence_projection = 0u - normal_projection;
        sint32 incidence_angle;

        if (!min_speed)
        {
            sint32 incoming_speed = (*speed);

            if (incoming_speed <= 0x1FFFF)
                response_weight = 0;
            else if (incoming_speed <= 0x9FFFF)
            {
                response_weight = (sint32)fixed_mul(((sint32)fixed_mul(incoming_speed - 0x20000, 0x2000)), (uint32)response_weight << 16) >> 16;
            }
        }
        incidence_angle = fixed_asin_angle(incidence_projection);
        reflection_scale = incidence_projection;
        if (response_weight)
        {
            sint32 tangent_angle = ((sint32)((uint32)((sint64)response_weight * incidence_angle))) / 10;
            sint32 tangent;

            if (tangent_angle < 56)
                tangent_angle = 56;
            if (tangent_angle > 512)
                tangent_angle = 512;
            tangent = angle_tangent(tangent_angle);
            reflection_scale = incidence_projection + (uint32)fixed_mul((sint16)(uint16)rcos(incidence_angle & 4095) * 16, tangent);
        }
        if (incidence_projection > 64552 && reflection_scale < 72089)
            reflection_scale = 72089;
        vector3_add_scaled_short(direction, surface_normal, reflection_scale, movement);
        for (i = 0; i < 3; ++i)
        {
            direction[i] = ((sint16)(movement[i] >> 4));
        }
    }

    sint32 retained_speed = (sint32)fixed_mul(wall_contact ? 6553 : 52428, *speed);
    *speed = retained_speed;
    if (min_speed < retained_speed)
        min_speed = retained_speed;
    (*speed) = min_speed;
    vector3_normalize(direction);
    vector3_scale_short((*speed), direction, movement);
    return wall_contact;
}

uint32 actor_select_contact_axis(const ACTOR_SPATIAL *actor, ACTOR_SPATIAL *other, sint16 output[3])
{
    VEC3 position_difference;
    VEC3 velocity_difference;
    XASSERT(actor && other);

    const sint16 *selected_axis = actor->world_basis.values + 3;
    uint32 axis;
    uint32 pass;
    int negate = 0;

    FUNCTION_MARKER(0x800B0510, "RASHCDG.BIN");
    position_difference.x = other->position.x - actor->position.x;
    position_difference.y = other->position.y - actor->position.y;
    position_difference.z = other->position.z - actor->position.z;
    vector3_scale_short(other->speed, other->direction.values, other->movement.values);
    velocity_difference.x = other->movement.x - (uint32)actor->movement.x;
    velocity_difference.y = other->movement.y - (uint32)actor->movement.y;
    velocity_difference.z = other->movement.z - (uint32)actor->movement.z;
    if ((sint32)vector3_dot_wide(position_difference.values, velocity_difference.values) > 0)
        return 0;

    for (pass = 0; pass < 5; ++pass)
    {
        uint32 projection = 0;

        if (pass == 2)
        {
            position_difference.x = other->position.x - actor->geometry.vertices[0].x;
            position_difference.y = other->position.y - actor->geometry.vertices[0].y;
            position_difference.z = other->position.z - actor->geometry.vertices[0].z;
        }
        selected_axis = actor->world_basis.values + (pass == 0 || pass == 3 ? 6 : pass == 4 ? 3 : 0);
        for (axis = 0; axis < 3; ++axis)
        {
            projection += (uint32)(((sint64)position_difference.values[axis] * (16 * selected_axis[axis])) >> 16);
        }
        if (pass < 2 && (sint32)projection >= 0)
            break;
        if (pass >= 2 && pass < 4 && (sint32)projection <= 0)
        {
            negate = 1;
            break;
        }
        if (pass == 4)
            negate = (sint32)projection < 0;
    }
    XASSERT(output);

    output[0] = selected_axis[0];
    output[1] = selected_axis[1];
    if (negate)
    {
        uint16 axis_y;
        uint16 axis_z = selected_axis[2];

        output[0] = (uint16)-output[0];
        axis_y = output[1];
        output[2] = (uint16)-axis_z;
        output[1] = (uint16)-axis_y;
    }
    else
        output[2] = selected_axis[2];
    return 1;
}

uint32 actor_find_penetrating_vertex(const VEC3 *points, const sint16 normal[3], const sint32 origin[3], uint32 *distance_out, uint32 *count_out)
{
    uint32 contact_vertex_idx = 8;
    uint32 negative_count = 0;
    uint32 vertex_idx;
    sint32 min_plane_distance = 0;

    FUNCTION_MARKER(0x800B6F40, "RASHCDG.BIN");
    for (vertex_idx = 0; vertex_idx < 8; ++vertex_idx)
    {
        sint32 distance = vector3_dot_offset(points[vertex_idx].values, normal, origin);
        if (distance < 0)
        {
            ++negative_count;
            if (distance < min_plane_distance)
            {
                min_plane_distance = distance;
                contact_vertex_idx = vertex_idx;
            }
        }
    }
    if (count_out)
        *count_out = negative_count;
    if (contact_vertex_idx != 8 && distance_out)
        *distance_out = 0 - (uint32)min_plane_distance;
    return contact_vertex_idx;
}
