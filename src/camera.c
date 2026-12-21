#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#include "audio.h"
#include "race_hud.h"
#include "common.h"
#include "resource_io.h"
#include "xport.h"
#include "passing_actors.h"
#include "rider.h"
#include "rider_body.h"
#include "ambient_actors.h"
#include "camera.h"
#include "hd.h"
#include "session.h"
#include "collision.h"
#include "actors.h"
#include "race_audio.h"
#include "model.h"
#include "geometry.h"
#include "race.h"
#include "mission_placements.h"
#include "traffic.h"
#include "animation.h"
#include "track_map.h"
#include "psx.h"
#include "road_route.h"
#include "race_ui.h"
#include "font.h"
#include "render.h"
#include "scene_resources.h"

static uint32 config_load(const char *path);
static uint32 initialize_tracking(CAMERA *camera, struct RIDER_ACTOR *source, uint32 kind, uint32 mode, uint32 option);

static uint32 height_step(CAMERA *camera, sint32 delta, sint32 target);
static uint32 blend_step(CAMERA *camera, sint32 delta);
static uint32 angle_spring(uint32 *angle_io, sint32 target, sint32 delta, uint32 *angular_velocity_io, sint32 spring, sint32 damping);
static sint32 contact_speed_ratio(sint32 numerator, sint32 denominator);

static void camera_project_offset(const sint16 basis[9], const sint32 origin[3], const sint32 target[3], sint32 output[3]);
static void camera_offset_to_orbit(sint32 offset[3]);
uint32 camera_surface_flags(uint32 *state_flags);
static void follow_step(CAMERA *camera, sint32 delta);
static uint32 path_reciprocal(uint32 input);

static sint32 path_segment(const CAMERA_PATH *path, sint32 last);
static const sint32 *director_position(const CAMERA *camera);
static uint32 path_spline(const sint32 *durations, const sint32 *key_values, sint32 *key_tangents, sint32 count);
static uint32 refresh_route_flags(CAMERA *camera);
uint32 camera_update(CAMERA *camera, sint32 delta);
static void load_path_point(CAMERA_PATH *path, unsigned slot, int secondary, sint32 kind, sint32 point_idx, unsigned shift);
static void clear_secondary_path(CAMERA_PATH *path, unsigned slot);
static void mirror_path(CAMERA_PATH *path);
static uint32 load_scene(CAMERA *camera, const CAMERA_SCENE *scene, unsigned cue);
void camera_aim_step(CAMERA *camera);

CAMERA cameras[CAMERA_COUNT];
CAMERA_CONFIG camera_configs[CAMERA_CONFIG_COUNT];
CAMERA_SCENE_DATA camera_scene_data;

void camera_scene_load(const uint8 *scene_bytes, uintptr byte_count)
{
    CAMERA_SCENE_DATA decoded_scenes;
    uint32 scene_count;
    FUNCTION_MARKER(0x800626E4, "RASHCDI.BIN");
    if (byte_count != CAMERA_SCENE_PAYLOAD_BYTES)
        return;
    memcpy(&scene_count, scene_bytes, sizeof(scene_count));
    if (scene_count > CAMERA_SCENE_COUNT)
        return;
    memcpy(&decoded_scenes, scene_bytes, sizeof(decoded_scenes));
    decoded_scenes.scene_count = scene_count;
    camera_scene_data = decoded_scenes;
}

static const CAMERA_SCENE *scene_at(sint32 index)
{
    static const CAMERA_SCENE missing = {
        .cues = {0, 255}
    };
    /* Race events may select an authored scene beyond the active scene count */
    return (uint32)index < CAMERA_SCENE_COUNT ? &camera_scene_data.scenes[index] : &missing;
}

static sint32 scene_cue_byte(const CAMERA_SCENE *scene, unsigned offset)
{
    return offset < CAMERA_SCENE_CUE_BYTES ? (sint8)scene->cues[offset] : -1;
}

static const CAMERA_SCENE_POINT *scene_point(sint32 point_kind, sint32 point_idx, unsigned point_part)
{
    static const CAMERA_SCENE_POINT missing = {
        {0, 0, 0}
    };
    unsigned index;
    if ((uint32)point_kind >= CAMERA_SCENE_POINT_KINDS)
        return &missing;
    index = camera_scene_data.point_bases[point_kind] + point_idx * (point_kind < 2 ? 2 : 1u) + point_part;
    return index < CAMERA_SCENE_POINT_COUNT ? &camera_scene_data.points[index] : &missing;
}

void camera_track_rider(CAMERA *camera, RIDER_ACTOR *rider)
{
    camera->tracked = (CAMERA_TARGET){.kind = rider ? CAMERA_TARGET_RIDER : CAMERA_TARGET_NONE, .actor.rider = rider};
}

static void track_body(CAMERA *camera, RIDER_BODY_STATE *body)
{
    camera->tracked = (CAMERA_TARGET){.kind = body ? CAMERA_TARGET_BODY : CAMERA_TARGET_NONE, .actor.body = body};
}

void camera_director_set_actor(CAMERA *camera, const ACTOR_SPATIAL *spatial)
{
    camera->director.target = spatial ? (CAMERA_DIRECTOR_TARGET){spatial->position.values, &spatial->participation_flags.word} : (CAMERA_DIRECTOR_TARGET){0};
}

static const ACTOR_DESCRIPTOR *tracked_descriptor(const CAMERA *camera)
{
    if (camera->tracked.kind == CAMERA_TARGET_RIDER)
        return &camera->tracked.actor.rider->motion.descriptor;
    if (camera->tracked.kind == CAMERA_TARGET_BODY)
        return &camera->tracked.actor.body->descriptor;
    return NULL;
}

static const ACTOR_SPATIAL *tracked_spatial(const CAMERA *camera)
{
    if (camera->tracked.kind == CAMERA_TARGET_RIDER)
        return &camera->tracked.actor.rider->motion.spatial;
    if (camera->tracked.kind == CAMERA_TARGET_BODY)
        return &camera->tracked.actor.body->spatial;
    return NULL;
}

uint32 camera_request_mode(CAMERA *camera, uint32 requested)
{
    FUNCTION_MARKER(0x8008A998, "RASHCDG.BIN");
    XASSERT(camera);

    uint32 same = requested == camera->sel_mode, flags;
    if (requested < 4 && camera->mode != requested)
    {
        uint32 entry_flags = camera->flags;
        camera->sel_mode = requested;
        const ACTOR_DESCRIPTOR *target = tracked_descriptor(camera);
        camera->flags = entry_flags & 0xffffffe7 | (same ? 2 : 6);
        if (target && target->state.tag >> 5)
            camera_track_rider(camera, rider_actor_roots.players[camera->descriptor.state.tag == 158]);
    }
    camera->director.active = requested >= 7;
    if (camera->effect_flags & 1)
        camera->flags |= 256;
    flags = camera->effect_flags & 0xfffffffa;
    camera->effect_flags = flags;
    uint32 next_effect_flags = camera->mode == 12 ? flags | 128 : flags & 0xfffffc7f;
    camera->effect_flags = next_effect_flags;
    camera->mode = requested;
    if (same)
    {
        uint32 repeat_effect = camera->effect_flags & 64;
        if (repeat_effect)
        {
            uint32 repeated_flags = camera->effect_flags;
            camera->director.active = 1;
            repeated_flags |= 16;
            camera->effect_flags = repeated_flags;
            return repeated_flags;
        }
        return repeat_effect;
    }
    return next_effect_flags;
}

uint32 camera_resolve_contact(CAMERA *camera)
{
    VEC3 contact_vector;
    sint16 contact_normal[3];
    uint32 contact_depth;
    uint32 saved_position[3];
    uint16 saved_normal[3];
    sint32 saved_speed;
    const sint32 *position = NULL;
    const sint16 *normal = NULL;
    uint32 collision_result;
    sint32 surface_result;
    unsigned axis;

    FUNCTION_MARKER(0x800A421C, "RASHCDG.BIN");
    XASSERT(camera != NULL);
    XASSERT(camera);

    camera->flags &= 0xFFFFF1FF;
    actor_update_bounds(&camera->spatial, &camera->descriptor, NULL);
    camera_update_contact_motion(camera, 1);
    saved_position[0] = camera->spatial.previous_position.x;
    saved_normal[0] = camera->spatial.direction.x;
    saved_position[1] = camera->spatial.previous_position.y;
    saved_normal[1] = camera->spatial.direction.y;
    saved_position[2] = camera->spatial.previous_position.z;
    saved_normal[2] = camera->spatial.direction.z;
    saved_speed = camera->spatial.speed;
    camera_update_contact_motion(camera, 0);
    {
        sint32 index;
        for (index = 0; index < (sint32)collision_state.surface_count; ++index)
        {
            XASSERT(index < COLLISION_SURFACE_COUNT);

            uint32 slot = collision_state.surface_ids[index] & 31;
            XASSERT(actor_pool_state[6].allocation.reservation && slot < actor_pool_state[6].capacity);

            if (collision_resolve_box_contact(NULL, camera, &compact_actors[slot].spatial))
            {
                camera_update_contact_motion(camera, 1);
                break;
            }
        }
    }
    collision_result = actor_resolve_road_contact(NULL, camera, 0);
    camera->spatial.previous_position.x = saved_position[0];
    camera->spatial.direction.x = saved_normal[0];
    camera->spatial.previous_position.y = saved_position[1];
    camera->spatial.direction.y = saved_normal[1];
    camera->spatial.previous_position.z = saved_position[2];
    camera->spatial.direction.z = saved_normal[2];
    camera->spatial.speed = saved_speed;
    if (camera->spatial.surface_contact.state.flags & 1)
    {
        position = contact_vector.values;
        normal = contact_normal;
        surface_result = scene_query_surface_contact(&camera->spatial, camera->view_distance, NULL, contact_vector.values, contact_normal, camera->spatial.collision.surface_result);
        camera->spatial.collision.surface_result = surface_result;
    }
    else
    {
        surface_result = 0;
        camera->spatial.collision.material = camera->spatial.surface_contact.state.first_surface_ref ? camera->spatial.surface_contact.state.band.material : 1;
        camera->spatial.collision.surface_result = 0;
    }
    if (surface_result <= 0)
    {
        const ROAD_PIECE *piece = camera->spatial.route.state.piece_ref;
        if (surface_result < 0)
        {
            position = camera->spatial.collision.origin.values;
            if (!camera->spatial.speed)
            {
                camera->spatial.speed = 117188;
                vector3_scale_short(117188, camera->spatial.direction.values, camera->spatial.movement.values);
            }
            normal = camera->spatial.collision.basis.values + 3;
        }
        else
        {
            XASSERT(piece != NULL);
            XASSERT(piece);

            position = piece->origin.values;
            normal = piece->side_axis;
        }
    }
    if (normal[1] >= -614)
    {
        position = camera->spatial.collision.origin.values;
        normal = camera->spatial.collision.basis.values + 3;
    }
    else
    {
        for (axis = 0; axis < 3; ++axis)
        {
            camera->spatial.collision.basis.values[3 + axis] = normal[axis];
        }
        for (axis = 0; axis < 3; ++axis)
        {
            camera->spatial.collision.origin.values[axis] = position[axis];
        }
    }
    if (actor_find_penetrating_vertex(camera->spatial.geometry.vertices, normal, position, &contact_depth, NULL) >= 8)
        return collision_result;
    vector3_add_scaled(camera->spatial.position.values, normal, contact_depth, camera->spatial.position.values);
    return 1;
}

static uint32 follow_point(const sint32 position[3], const sint32 origin[3], sint32 distance_scale, CAMERA *camera, uint32 slow_mode, sint32 output[3])
{
    VEC3 displacement;
    uint32 length, requested = 0xE0000, limit, ratio;
    FUNCTION_MARKER(0x800871A8, "RASHCDG.BIN");
    displacement.x = position[0] - (uint32)origin[0];
    displacement.y = position[1] - (uint32)origin[1];
    displacement.z = position[2] - (uint32)origin[2];
    length = vector3_length_sq(displacement.values);
    if ((sint32)length <= 0x3FFEFFFF)
    {
        length = fixed_sqrt12(length) << 2;
        requested = (uint32)fixed_mul(distance_scale, length);
    }
    limit = slow_mode ? 0x40000 : 0x70000;
    if (camera->follow.limit)
        camera->follow.limit = (sint32)(camera->follow.limit * 7 + limit) / 8;
    else
        camera->follow.limit = limit;
    limit = camera->follow.limit;
    if ((sint32)requested < (sint32)limit)
    {
        if (camera->follow.distance && ((sint32)requested > 0x1FFFF || !(camera->effect_flags & 0x400)))
        {
            camera->follow.distance = (sint32)(camera->follow.distance + requested * 3) / 4;
            camera->effect_flags &= 0xFFFFFBFF;
        }
        else
        {
            camera->follow.distance = requested;
            camera->effect_flags |= 0x400;
        }
    }
    else
    {
        if (camera->follow.distance)
            camera->follow.distance = (sint32)(camera->follow.distance * 3 + limit) / 4;
        else
            camera->follow.distance = limit;
    }
    if ((sint32)length < 6553)
        length = 6553;
    uint32 follow_distance = camera->follow.distance;
    ratio = (sint32)follow_distance > 0 ? fixed_unsigned_ratio(follow_distance, length) : 0 - fixed_unsigned_ratio(0 - follow_distance, length);
    vector3_scale(ratio, displacement.values, displacement.values);
    output[0] = origin[0] + displacement.x;
    output[1] = origin[1] + displacement.y;
    uint32 output_z = origin[2] + (uint32)displacement.z;
    output[2] = output_z;
    return output_z;
}

uint32 camera_init_race(void)
{
    char path[128];
    const char *suffix;
    const SESSION_STATE *owner;
    RIDER_ACTOR *selected = NULL;
    RIDER_ACTOR *secondary;
    uint32 kind, option = 0;
    sint32 length;
    FUNCTION_MARKER(0x80067564, "RASHCDI.BIN");
    cameras[0].mode = cameras[0].sel_mode;
    owner = cur_session;
    kind = rider_actor_roots.primary->motion.descriptor.state.geometry_kind;
    if (owner->player_count == 2)
        suffix = kind - 6 < 3 || kind - 15 < 3 ? "2S" : "2";
    else
        suffix = kind - 6 < 3 || kind - 15 < 3 ? "S" : "";
    length = snprintf(path, sizeof(path), "DATA\\CAMERA%s.ca", suffix);
    XASSERT(!(length < 0 || (uint32)length >= sizeof(path)));

    config_load(path);
    cameras[0].director.scene_idx = 0;
    if (session_state.race_control.demo_mode)
        option = camera_scene_data.scene_count != 0;
    owner = cur_session;
    if (owner->race_mode & 1)
    {
        XASSERT(!(owner->target_player >= RIDER_ACTOR_LIMIT || owner->target_player >= actor_pool_state[0].capacity));

        selected = &rider_actors[owner->target_player];
    }
    initialize_tracking(&cameras[0], selected ? selected : rider_actor_roots.primary, 159, 0, option);
    secondary = rider_actor_roots.secondary;
    cameras[0].view_distance[0] = 0;
    if (secondary)
    {
        initialize_tracking(&cameras[1], selected ? selected : secondary, 158, 0, option);
        cameras[0].view_distance[1] = 0x8000;
        cameras[1].view_distance[0] = 0x8000;
        cameras[1].view_distance[1] = 0;
        uint32 secondary_flags = cameras[1].flags | 0x1000000;
        cameras[1].flags = secondary_flags;
        return secondary_flags;
    }
    return 0;
}

static uint32 config_load(const char *path)
{
    typedef struct CAMERA_CONFIG_RECORD
    {
        uint32 angle_response;
        uint32 distance[2], height[2], focus_distance[2];
        CAMERA_RESPONSE distance_response[2];
        uint32 height_damping, height_spring, shake_scale;
    } CAMERA_CONFIG_RECORD;

    _Static_assert(sizeof(CAMERA_CONFIG_RECORD) == 56, "Camera profile record size");
    CAMERA_CONFIG_RECORD profile_records[CAMERA_CONFIG_COUNT];
    uint32 file_handle, bytes_read, close_status, profile_idx;
    FUNCTION_MARKER(0x80069618, "RASHCDI.BIN");
    file_handle = data_file_open_device(path, data_file_service.default_device);
    XASSERT((sint32)file_handle >= 0);
    bytes_read = data_file_read_bytes(file_handle, profile_records, sizeof(profile_records));
    close_status = data_file_close_handle(file_handle);
    XASSERT(bytes_read == sizeof(profile_records));
    for (profile_idx = 0; profile_idx < CAMERA_CONFIG_COUNT; ++profile_idx)
    {
        const CAMERA_CONFIG_RECORD *record = &profile_records[profile_idx];
        CAMERA_CONFIG *cfg = &camera_configs[profile_idx];
        cfg->angle_response = record->angle_response;
        memcpy(cfg->distance, record->distance, sizeof(cfg->distance));
        memcpy(cfg->height, record->height, sizeof(cfg->height));
        memcpy(cfg->focus_distance, record->focus_distance, sizeof(cfg->focus_distance));
        memcpy(cfg->distance_response, record->distance_response, sizeof(cfg->distance_response));
        cfg->height_response.damping = record->height_damping;
        cfg->height_response.spring = record->height_spring;
        cfg->shake_scale = record->shake_scale;
    }
    return close_status;
}

static void camera_project_offset(const sint16 basis[9], const sint32 origin[3], const sint32 target[3], sint32 output[3])
{
    VEC3 world_offset;
    uint32 row;
    uint32 column;

    FUNCTION_MARKER(0x80086584, "RASHCDG.BIN");
    /* The two-word entry prefix supplies X before falling through 8008658C */
    for (column = 0; column < 3; ++column)
    {
        world_offset.values[column] = (sint64)target[column] - origin[column];
    }
    for (row = 0; row < 3; ++row)
    {
        sint64 projection = 0;
        for (column = 0; column < 3; ++column)
        {
            projection += fixed_mul(world_offset.values[column], basis[3 * row + column] * 16);
        }
        output[row] = projection;
    }
}

static void camera_offset_to_orbit(sint32 offset[3])
{
    sint32 lateral_offset = offset[0];
    sint32 forward_offset = offset[2];
    sint32 azimuth;
    uint32 azimuth_magnitude;
    sint32 radial_component;
    sint32 radial_basis;
    uint32 radius;

    FUNCTION_MARKER(0x800863EC, "RASHCDG.BIN");
    azimuth = fixed_atan2_angle(lateral_offset, forward_offset);
    if (forward_offset < 0)
        azimuth += azimuth < 0 ? 2048 : -2048;
    azimuth_magnitude = azimuth < 0 ? 0u - azimuth : azimuth;
    if (azimuth_magnitude >= 513 && azimuth_magnitude < 1536)
    {
        radial_component = lateral_offset;
        radial_basis = (sint16)rsin(azimuth & 4095);
    }
    else
    {
        radial_component = forward_offset;
        radial_basis = (sint16)rcos(azimuth & 4095);
    }
    radial_basis *= 16;
    if (radial_component > 0)
    {
        if (radial_basis > 0)
            radius = fixed_unsigned_ratio(radial_component, radial_basis);
        else
            radius = 0 - fixed_unsigned_ratio(radial_component, 0u - radial_basis);
    }
    else
    {
        if (radial_basis > 0)
            radius = 0 - fixed_unsigned_ratio(0u - radial_component, radial_basis);
        else
            radius = fixed_unsigned_ratio(0u - radial_component, 0u - radial_basis);
    }
    offset[2] = radius;
    /* Quantize the wrapped azimuth to Q16 radians; preserve vertical offset */
    offset[0] = fixed_asr(azimuth * 25736u, 8);
}

uint32 camera_surface_flags(uint32 *state_flags)
{
    uint32 flags;

    FUNCTION_MARKER(0x8008AAB0, "RASHCDG.BIN");
    flags = (*state_flags);
    if ((flags & 0x8000) != 0)
    {
        *state_flags = flags | 0x10006;
        flags = (*state_flags);
    }
    if ((flags & 0x40000) != 0)
        *state_flags = flags | 6;
    flags = (*state_flags) & 0xFFF17FFF;
    *state_flags = flags;
    return flags;
}

static void follow_step(CAMERA *camera, sint32 delta)
{
    const ACTOR_DESCRIPTOR *tracked = tracked_descriptor(camera);
    RIDER_ACTOR *rider;
    const RIDER_BODY_STATE *body;
    uint32 flags;
    const sint16 *source_direction;
    VEC3 source_position;
    VEC3 target_position;
    VEC3 displacement;
    const sint32 *source;
    const sint32 *destination;
    const sint16 *direction;
    sint16 normalized[3];
    uint16 angles[3];
    uint32 phase_step;
    uint32 phase;
    uint32 strength;
    uint32 old_yaw;
    int blocked = 0;
    int dynamic_yaw = 0;
    int reversed;
    int follow_owner = 0;
    int doubled;
    int keep_direction;
    int keep_pitch = 0;
    int keep_yaw;
    int special;
    int no_pitch;
    sint32 desired_yaw;
    sint32 desired_pitch;
    FUNCTION_MARKER(0x80087420, "RASHCDG.BIN");
    if (!tracked)
        return;
    if (tracked->state.tag >> 5 || camera->tracked.kind == CAMERA_TARGET_BODY)
    {
        const ACTOR_SPATIAL *spatial = tracked_spatial(camera);
        camera->eye_pos.x = spatial->position.x;
        camera->eye_pos.y = spatial->position.y;
        camera->eye_pos.z = spatial->position.z;
        memory_copy_halfwords(9, spatial->world_basis.values, camera->basis.coefficients);
        camera->flags &= 0xEFFFFFFF;
        return;
    }
    rider = camera->tracked.actor.rider;
    body = rider_body_require(rider->motion.body);
    if (rider->motion.mode_flags & 0x400 || rider->motion.state_flags & 0x8800)
        blocked = 1;
    camera->flags = camera->flags & ~(blocked ? 0x2000000 : 0);
    doubled = camera->flags >> 25 & 1;
    if (rider->motion.mode_flags & 0x100 && (body->flags & 0x18 || !((uint16)body->action_selection)))
        dynamic_yaw = 1;
    if (dynamic_yaw)
    {
        camera->yaw_response = camera->spatial.movement.angle_response;
        flags = camera->flags | 0x20000000;
    }
    else
    {
        if (body->mode < 2 && camera->flags & 0x20000000)
        {
            sint32 smoothing = camera_configs[camera->sel_mode].angle_response;
            camera->yaw_sample_ticks = 0;
            camera->spatial.motion_response.state.parameter = 0;
            camera->spatial.movement.angle_response = smoothing;
        }
        flags = camera->flags & 0xDFFFFFFF;
    }
    camera->flags = flags;
    reversed = camera->flags >> 15 & 1;
    keep_direction = camera->flags >> 17 & 1;
    if (body->mode < 3 || dynamic_yaw || reversed)
        follow_owner = 1;
    phase_step = (camera->flags & 2) ? 65536000 : 0x20000;
    source_direction = body->spatial.direction.values;
    if (follow_owner)
    {
        uint32 alternate = rider->motion.mode_flags & 31 || rider->motion.state_flags & 0x3400;
        source_direction = alternate ? ((const void *)(rider->motion.spatial.collision.basis.values + 6)) : ((const void *)rider->motion.spatial.direction.values);
        if (rider->motion.mode_flags & 0x400)
            keep_pitch = vector3_dot(rider->motion.spatial.direction.values, (rider->motion.spatial.world_basis.values + 6)) >> 31;
        keep_yaw = 0;
        phase_step = 0 - phase_step;
    }
    else
        keep_yaw = keep_direction;
    phase_step += doubled ? phase_step : 0;
    special = 0;
    if (camera->flags & 0x10000000)
        special = (rider->motion.mode_flags & 0x200) != 0;
    if (!camera->follow.scale && (blocked || body->flags & 0x40000000 || reversed))
    {
        uint32 distance = 52428;
        if (!special && !blocked)
        {
            distance = 13107;
            if (!(camera->actor_flags & 0x100))
            {
                uint32 random = random_next();
                distance = random - (((uint32)((((uint64)random) * 0x35558AAB) >> 32)) >> 13) * 39321 + 13107;
            }
        }
        camera->follow.scale = distance;
    }
    flags = camera->flags;
    if (flags & 0x400000)
    {
        source = camera->path.follow_start_pos.values;
        if (flags & 0x200000)
        {
            camera->blend_phase = 0;
            camera->flags &= 0xFFDFFFFF;
        }
        phase_step = 0x20000;
        if (camera->blend_phase == 0x10000)
            camera->flags &= 0xFFBFFFFF;
        camera->flags &= 0xEFFFFFFF;
    }
    else
    {
        strength = 0;
        source = source_position.values;
        if (blocked || special)
        {
            strength = camera->follow.scale;
            flags |= 0x10000000;
        }
        else
        {
            if (reversed)
                strength = camera->follow.scale;
            else if (source_direction == rider->motion.spatial.direction.values && rider->dynamics.heading_angle)
            {
                vector3_add_scaled(rider->motion.spatial.collision.origin.values, &rider->pose.support_n[0], ((uint32)fixed_mul(((sint16)rsin(((((uint32)rider->dynamics.heading_angle) * 163) >> 12 & 0x3FFC) >> 2)) * 16, rider->motion.spatial.collision.half_length)), source_position.values);
            }
            else
            {
                source_position.x = rider->motion.spatial.collision.origin.x;
                source_position.y = rider->motion.spatial.collision.origin.y;
                source_position.z = rider->motion.spatial.collision.origin.z;
            }
            flags = camera->flags & 0xEFFFFFFF;
        }
        camera->flags = flags;
        if (strength)
            follow_point(rider->motion.spatial.position.values, rider->motion.spatial.collision.origin.values, strength, camera, camera->actor_flags & 0x100, source_position.values);
        {
            if (rider->motion.descriptor.state.geometry_kind - 6 < 3 || rider->motion.descriptor.state.geometry_kind - 15 < 3)
                vector3_add_scaled(source_position.values, rider->motion.spatial.collision.basis.values, 18022, source_position.values);
        }
    }
    if (body->flags & 0x40000000)
    {
        destination = target_position.values;
        follow_point(body->spatial.position.values, body->spatial.collision.origin.values, camera->follow.scale, camera, camera->actor_flags & 0x100, target_position.values);
    }
    else
    {
        destination = body->spatial.position.values;
        if (!reversed && !blocked)
        {
            camera->follow.limit = 0;
            camera->follow.distance = 0;
            camera->follow.scale = 0;
        }
    }
    phase = camera->blend_phase + ((uint32)fixed_mul(phase_step, delta));
    {
        uint32 excess = 0x10000 - phase;
        phase = (phase & ~(((sint32)phase) >> 31)) + (excess & ((sint32)excess) >> 31);
    }
    camera->blend_phase = phase;
    flags = camera->flags;
    if ((flags & 0x110000) != 0x100000)
    {
        if (flags & 0x10000)
        {
            camera->flags = flags & 0xFFFE7FFF;
            camera->blend_phase = (follow_owner ? 0 : 0x10000);
        }
        phase = camera->blend_phase;
        vector3_combine_wide(source, destination, &camera->eye_pos.values[0], 0x10000 - phase, phase);
    }
    no_pitch = (rider->motion.mode_flags & 0x400) != 0;
    if (!no_pitch && body->flags & 0x40000000 && !doubled)
        no_pitch = 1;
    direction = source_direction;
    if (reversed || !follow_owner && !(body->flags & 0x800) && (((uint32)((uint16)body->action_selection)) - 72 >= 2 || !(body->flags & 0x1000000)) && !no_pitch)
    {
        uint32 axis;
        uint32 length;
        uint32 format;
        int unscaled = 1;
        int can_turn = 0;
        int direct_direction = 1;
        for (axis = 0; axis < 3; ++axis)
        {
            const sint32 *position = ((body->flags & 0x40000000) ? body->spatial.collision.origin.values : body->spatial.position.values) + axis;
            displacement.values[axis] = (uint32)rider->motion.spatial.collision.origin.values[axis] - (uint32)(*position);
        }

        for (;;)
        {
            if (((sint32)((uint32)displacement.x + (displacement.x >> 31) ^ displacement.x >> 31)) <= 5931008 && ((sint32)((uint32)displacement.y + (displacement.y >> 31) ^ displacement.y >> 31)) <= 5931008 && ((sint32)((uint32)displacement.z + (displacement.z >> 31) ^ displacement.z >> 31)) <= 5931008)
                break;
            unscaled = 0;
            displacement.x >>= 1;
            displacement.y >>= 1;
            displacement.z >>= 1;
        }

        length = vector3_length(displacement.values);
        format = (uint16)body->action_selection;
        if (animation_action_kind(format) != 8)
            can_turn = format - 69 >= 2;
        if (unscaled && ((sint32)length) < 655)
        {
            const sint16 *vector;
            if (camera->flags & 0x8000000)
            {
                vector = rider->pose.steer_dir;
                direct_direction = 0;
            }
            else
                vector = reversed ? ((const void *)(body->spatial.collision.basis.values + 6)) : ((const void *)(rider->motion.spatial.collision.basis.values + 6));
            normalized[0] = (uint16)-vector[0];
            normalized[1] = (uint16)-vector[1];
            normalized[2] = (uint16)-vector[2];
        }
        else
        {
            uint32 magnitude = (((sint32)length) < 0) ? (0 - length) : length;
            uint32 denominator = (((sint32)magnitude) >> 1) + (((sint32)(magnitude - 2)) >> 31);
            uint32 reciprocal = denominator ? (0x80000000 / denominator) : 0xFFFFFFFF;
            if (((sint32)length) < 0)
                reciprocal = 0 - reciprocal;
            vector3_scale_to_short(reciprocal, displacement.values, normalized);
            if (camera->flags & 0x8000000)
            {
                if (can_turn)
                {
                    if (((sint32)length) > 0x1FFFF)
                    {
                        direct_direction = 0;
                        if (((sint32)vector3_dot(&rider->pose.steer_dir[0], normalized)) <= 0)
                            goto DirectionReady;
                    }
                    normalized[0] = (uint16)-rider->pose.steer_dir[0];
                    normalized[1] = (uint16)-rider->pose.steer_dir[1];
                    normalized[2] = (uint16)-rider->pose.steer_dir[2];
                }
                direct_direction = 0;
            }
        }
    DirectionReady:
        direction = normalized;

        if (reversed)
        {
            normalized[0] = (uint16)-normalized[0];
            normalized[1] = (uint16)-normalized[1];
            normalized[2] = (uint16)-normalized[2];
        }
        no_pitch = 0;
        if (can_turn && direct_direction && !keep_direction)
            camera->flags |= 0x4000;
    }
    {
        sint32 x = direction[0];
        sint32 z = direction[2];
        if (keep_pitch || ((x < 0) ? (-x) : x) < 409 && ((z < 0) ? (-z) : z) < 409)
        {
            desired_yaw = camera->yaw;
            desired_pitch = camera->pitch;
        }
        else
        {
            uint32 pitch;
            desired_yaw = keep_yaw ? ((sint32)camera->yaw) : ((sint32)fixed_atan2_angle(x, z));
            desired_pitch = 0;
            pitch = fixed_asin_angle(direction[1] * 16);
            if (!no_pitch)
                desired_pitch = 0 - pitch;
        }
    }
    old_yaw = camera->yaw;
    if ((camera->flags & 6) == 6)
    {
        camera->yaw = desired_yaw;
        camera->pitch = desired_pitch;
        camera->yaw_response = camera_configs[camera->sel_mode].angle_response;
        camera->pitch_rate = 0;
    }
    else
    {
        if (dynamic_yaw)
        {
            if (((sint32)old_yaw) >= desired_yaw && ((sint32)camera->yaw_response) > 0 || desired_yaw >= ((sint32)old_yaw) && ((sint32)camera->yaw_response) < 0)
                camera->yaw_response = 0;
            angle_spring(&camera->yaw, desired_yaw, delta, &camera->yaw_response, 100007, 30015);
        }
        else
        {
            strength = camera_configs[camera->sel_mode].angle_response;
            camera->yaw_response = strength;
            angle_smooth(&camera->yaw, desired_yaw, delta, strength);
        }
        angle_spring(&camera->pitch, desired_pitch, delta, &camera->pitch_rate, 100007, 30015);
    }
    if (body->mode >= 2 && !dynamic_yaw)
    {
        uint32 accumulated = camera->spatial.motion_response.state.parameter;
        camera->yaw_sample_ticks += delta;
        accumulated += camera->yaw - old_yaw;
        camera->spatial.motion_response.state.parameter = accumulated;
        if (((sint32)camera->yaw_sample_ticks) > 0x10000)
        {
            uint32 numerator = accumulated << 16;
            camera->spatial.movement.angle_response = ((((sint32)numerator) > 0) ? fixed_unsigned_ratio(numerator, camera->yaw_sample_ticks) : (0 - fixed_unsigned_ratio(0 - numerator, camera->yaw_sample_ticks)));
            camera->yaw_sample_ticks = 0;
            camera->spatial.motion_response.state.parameter = 0;
        }
    }
    angles[0] = (uint16) - ((uint16)(camera->pitch >> 0));
    angles[1] = (uint16) - ((uint16)(camera->yaw >> 0));
    angles[2] = 0;
    SVECTOR sdk_angles = {(sint16)angles[0], (sint16)angles[1], (sint16)angles[2], 0};
    MATRIX sdk_matrix;
    gte_rot_matrix_scalar(&sdk_angles, &sdk_matrix);
    memcpy(camera->basis.coefficients, sdk_matrix.m, sizeof(sdk_matrix.m));
    return;
}

static uint32 path_reciprocal(uint32 input)
{
    uint32 magnitude = (sint32)input < 0 ? 0 - input : input;
    uint32 denominator = ((sint32)magnitude >> 1) + ((sint32)(magnitude - 2) >> 31);
    uint32 reciprocal = denominator ? 0x80000000 / denominator : 0xFFFFFFFF;
    return (sint32)input < 0 ? 0 - reciprocal : reciprocal;
}

static sint32 path_segment(const CAMERA_PATH *path, sint32 last)
{
    return last >= 0 && path->segment <= (uint32)last ? (sint32)path->segment : 0;
}

static const sint32 *director_position(const CAMERA *camera)
{
    static const VEC3 origin = {.values = {0}};
    return camera->director.target.position ? camera->director.target.position : origin.values;
}

static uint32 path_spline(const sint32 *durations, const sint32 *key_values, sint32 *key_tangents, sint32 count)
{
    uint32 coefficient[10] = {0};
    uint32 constant[10] = {0};
    sint32 first_interior_tangent = 0;
    sint32 index;

    XASSERT(count < CAMERA_PATH_KEY_CAPACITY);
    coefficient[1] = 0x10000;
    for (index = 1; index < count; ++index)
    {
        uint32 left = durations[index - 1];
        uint32 right = durations[index];
        uint32 ratio = fixed_unsigned_ratio(((sint32)right <= 0 ? 0 - right : right), ((sint32)left <= 0 ? 0 - left : left));
        uint32 reciprocal;
        sint32 row2;
        uint32 slope;
        uint32 intercept;
        if ((sint32)right > 0 != (sint32)left > 0)
            ratio = 0 - ratio;
        reciprocal = path_reciprocal(ratio);
        row2 = (left + right) << 1;
        slope = ((sint32)fixed_mul(right, coefficient[index - 1]));
        slope += ((sint32)fixed_mul(row2, coefficient[index]));
        intercept = 3 * (((sint32)fixed_mul(key_values[index - 1], ratio)) + (uint32)((sint32)fixed_mul(key_values[index], reciprocal - ratio)) - ((sint32)fixed_mul(key_values[index + 1], reciprocal))) + ((sint32)fixed_mul(right, constant[index - 1]));
        intercept += ((sint32)fixed_mul(row2, constant[index]));
        if (index == count - 1)
        {
            uint32 mixed = intercept + ((sint32)fixed_mul(left, key_tangents[index + 1]));
            uint32 quotient = fixed_unsigned_ratio(((sint32)mixed <= 0 ? 0 - mixed : mixed), ((sint32)slope <= 0 ? 0 - slope : slope));
            first_interior_tangent = ((sint32)mixed > 0 == (sint32)slope > 0) ? 0 - quotient : quotient;
        }
        else
        {
            sint32 factor = path_reciprocal(left);
            coefficient[index + 1] = 0u - ((sint32)fixed_mul(slope, factor));
            constant[index + 1] = 0u - ((sint32)fixed_mul(intercept, factor));
        }
    }
    key_tangents[1] = first_interior_tangent;
    for (index = 2; index < count; ++index)
    {
        key_tangents[index] = (uint32)fixed_mul(coefficient[index], first_interior_tangent) + constant[index];
    }
    return 0;
}

static uint32 refresh_route_flags(CAMERA *camera)
{
    uint32 prior = camera->actor_flags >> 8 & 1;
    uint32 retained_route_flag;

    FUNCTION_MARKER(0x80088140, "RASHCDG.BIN");
    camera->spatial.route.state.lateral = 0u - camera->spatial.route.state.lateral;
    road_update_environment_flags(&camera->actor_flags, &camera->descriptor, &camera->spatial, NULL);
    retained_route_flag = (camera->actor_flags >> 8 & 1 | prior) << 8;
    camera->spatial.route.state.lateral = 0u - camera->spatial.route.state.lateral;
    camera->actor_flags = camera->actor_flags & ~0x100 | retained_route_flag;
    return retained_route_flag;
}

uint32 camera_update(CAMERA *camera, sint32 delta)
{
    CAMERA_PATH *path;
    sint32 director_transition;
    sint32 skip_first_cue;
    sint32 entry_scene_idx;
    sint32 entry_mode;
    sint32 restore_follow_mode;
    sint32 scene_minor_distance;
    const ACTOR_SPATIAL *director_spatial;
    const CAMERA_SCENE *current_scene;
    sint32 route_marker;
    sint32 introductory_mode;
    sint16 marker_snapshot;
    sint32 change_director_mode;
    sint32 cue_point_kind;
    sint32 cue_point_idx;
    const CAMERA_SCENE_POINT *scene_probe_point;
    sint32 scene_dx;
    sint32 scene_dz;
    sint32 scene_max_distance;
    sint32 scene_distance_swap;
    sint32 director_flags;
    SESSION_STATE *session_snapshot;
    uint32 race_scene_idx;
    uint32 next_director_flags;
    sint32 has_next_scene;
    sint32 new_scene_idx;
    sint32 selected_scene_idx;
    sint32 retreat_scene_idx;
    const CAMERA_SCENE *selected_scene;
    unsigned selected_cue;
    sint32 cue_ordinal;
    sint32 selected_point_kind;
    sint32 selected_point_idx;
    const CAMERA_SCENE_POINT *selected_point;
    sint32 cue_dx;
    sint32 cue_dz;
    sint32 cue_max_distance;
    sint32 cue_min_distance;
    sint32 cue_distance_swap;
    sint32 selectable_cue_count;
    sint32 matched_cue_ordinal;
    unsigned cue_cursor;
    sint32 continue_cue_scan;
    sint32 elapsed_mode_ticks;
    uint32 mode_tag;
    sint32 initial_orbit_height;
    sint32 initial_orbit_distance;
    sint32 initial_focus_x;
    sint32 initial_focus_y;
    sint32 initial_focus_z;
    uint32 next_path_flags;
    sint32 interval_idx;
    sint32 path_yaw;
    sint32 blend_active;
    sint32 yaw_key_count;
    sint32 first_yaw_key;
    sint32 yaw_segment;
    sint32 last_yaw_key_idx;
    sint32 yaw_segment_idx;
    sint32 before_yaw_segment;
    sint32 following_yaw_key_idx;
    sint32 segment_start_idx;
    sint32 segment_start_yaw;
    sint32 yaw_delta_magnitude;
    sint32 next_height_key;
    sint32 next_height_tangent;
    sint32 next_distance_key;
    sint32 yaw_span;
    uint32 positive_yaw_divisor;
    uint32 negative_yaw_divisor;
    sint32 yaw_fraction;
    sint32 height_start_term;
    sint32 *orbit_output;
    sint32 height_start_tangent_term;
    sint32 height_end_term;
    sint32 height_end_tangent_term;
    sint32 distance_end_term;
    sint32 distance_start_term;
    sint32 distance_end_tangent_term;
    sint32 distance_start_tangent_term;
    sint32 unblended_focus_y;
    sint32 unblended_focus_z;
    sint32 single_key_height;
    sint32 completed_blend_focus_y;
    sint32 completed_blend_focus_z;
    sint32 entry_orbit_height;
    sint32 entry_orbit_distance;
    sint32 entry_focus_x;
    sint32 entry_focus_y;
    sint32 entry_focus_z;
    uint32 next_spline_flags;
    sint32 saved_orbit_height;
    sint32 saved_orbit_distance;
    sint32 saved_focus_x;
    sint32 saved_focus_y;
    sint32 saved_focus_z;
    sint32 spline_segment_idx;
    sint32 spline_duration;
    sint32 spline_elapsed;
    sint32 next_spline_segment_idx;
    sint32 spline_start_tick;
    uint32 spline_ratio_magnitude;
    uint32 positive_spline_divisor;
    uint32 negative_spline_divisor;
    sint32 spline_fraction;
    unsigned orbit_blend_idx;
    sint32 orbit_end_term;
    sint32 orbit_start_term;
    sint32 orbit_end_tangent_term;
    sint32 orbit_start_tangent_term;
    sint32 focus_start_term;
    sint32 focus_end_term;
    sint32 focus_start_tangent_term;
    sint32 focus_end_tangent_term;
    sint32 orbit_angle_idx;
    sint32 orbit_lateral;
    const RIDER_ACTOR *follow_rider;
    const RIDER_BODY_STATE *follow_body;
    sint32 body_ahead;
    sint32 follow_mode;
    sint32 follow_flags;
    const CAMERA_CONFIG *mode_cfg;
    sint32 cfg_variant;
    sint32 shake_weight;
    sint32 speed_fraction;
    sint32 follow_height_key;
    sint32 shake_height;
    sint32 requested_height;
    const CAMERA_CONFIG *distance_cfg;
    sint32 distance_damping;
    sint32 distance_spring;
    sint32 damping_term;
    sint32 spring_term;
    sint32 distance_offset;
    sint32 distance_velocity;
    sint32 distance_step;
    uint32 orbit_distance_target;
    uint32 next_follow_flags;
    uint32 cleared_yaw_flags;
    uint32 next_yaw_flags;
    sint32 orbit_pos_angle;
    sint32 focus_angle;
    sint32 focus_height;
    sint32 orbit_mode_flags;
    const ACTOR_SPATIAL *orbit_spatial;
    const RIDER_ACTOR *orbit_rider;
    sint32 initial_orbit_flags;
    sint32 orbit_mode_initial_height;
    sint32 orbit_mode_initial_distance;
    sint32 orbit_mode_initial_focus_x;
    sint32 orbit_mode_initial_focus_y;
    sint32 orbit_mode_initial_focus_z;
    uint32 next_orbit_mode_flags;
    sint32 retained_orbit_height;
    sint32 retained_orbit_distance;
    sint32 retained_focus_x;
    sint32 retained_focus_y;
    sint32 retained_focus_z;
    sint32 support_angle;
    sint32 support_forward_offset;
    sint32 focus_copy_count;
    unsigned focus_copy_idx;
    sint32 eye_y_snapshot;
    sint32 eye_z_snapshot;
    sint32 position_z;
    sint32 focus_key_value;
    const sint16 *blend_axis;
    sint32 focus_segment_idx;
    sint32 focus_segment_duration;
    sint32 focus_elapsed;
    sint32 next_focus_segment_idx;
    sint32 focus_start_tick;
    uint32 focus_ratio_magnitude;
    uint32 positive_focus_divisor;
    uint32 negative_focus_divisor;
    sint32 focus_fraction;
    unsigned focus_blend_idx;
    sint32 focus_orbit_end_term;
    sint32 focus_orbit_start_term;
    sint32 focus_orbit_end_tangent_term;
    sint32 focus_orbit_start_tangent_term;
    sint32 final_focus_start_term;
    sint32 final_focus_end_term;
    sint32 final_focus_start_tangent_term;
    sint32 final_focus_end_tangent_term;
    sint32 closing_key_idx;
    sint32 target_eye_y_snapshot;
    sint32 target_eye_z_snapshot;
    sint32 target_z;
    sint32 mode_after_position;
    sint32 surface_probe_height;
    sint32 align_to_surface;
    sint32 probe_count;
    sint32 lateral_probe;
    sint32 negative_probe_height;
    sint32 piece_tangent_x_offset;
    const ROAD_PIECE *piece;
    sint32 piece_tangent_z_offset;
    sint32 piece_normal_x_offset;
    sint32 piece_relative_x;
    sint32 negative_piece_origin_y;
    sint32 piece_relative_z;
    sint32 clamped_side_y;
    sint32 projected_surface_distance;
    uint32 positive_surface_divisor;
    uint32 negative_surface_divisor;
    sint32 surface_height;
    sint32 probe_result;
    sint32 lateral_step;
    uint32 updated_camera_flags;
    sint32 *camera_vector_ptr;
    sint32 next_distance_tangent;
    VEC3 camera_position;
    VEC3 camera_vector;

    union
    {
        VEC3 target_offset;
        sint32 segment_durations[CAMERA_PATH_KEY_CAPACITY];
    } camera_workspace;

    HERMITE_WEIGHTS yaw_weights, orbit_weights, focus_weights;
    sint16 camera_normal[3];
    sint32 camera_sine;

    FUNCTION_MARKER(0x800881B4, "RASHCDG.BIN");
    XASSERT(camera == &cameras[0] || camera == &cameras[1]);

    path = &camera->path;
    director_transition = 1;
    if (camera->director.active)
    {
        skip_first_cue = 0;
        entry_scene_idx = camera->director.scene_idx;
        entry_mode = camera->mode;
        director_spatial = tracked_spatial(camera);
        XASSERT(director_spatial);

        current_scene = scene_at(entry_scene_idx);
        route_marker = ((sint16)(director_spatial->road_position.progress >> 16));
        introductory_mode = (uint32)(entry_mode - 7) < 4;
        marker_snapshot = ((sint16)(director_spatial->road_position.progress >> 16));
        if ((uint32)(entry_mode - 7) >= 4)
        {
            director_transition = 0;
            if ((uint32)(entry_mode - 13) >= 2)
            {
                if (entry_mode == 12)
                {
                    if (cur_session->race_mode == 44)
                    {
                        if ((sint32)camera->director.duration > 0 && (sint32)camera->director.duration >= ((sint32)camera->mode_ticks))
                        {
                            change_director_mode = 0;
                        }
                        else if (entry_scene_idx == 5)
                        {
                            change_director_mode = ((sint32)camera->effect_flags) >> 4 & 1;
                        }
                        else if (entry_scene_idx >= 6)
                        {
                            if (entry_scene_idx == 6)
                            {
                                RIDER_ACTOR *primary = rider_actor_roots.primary;
                                XASSERT(primary);

                                change_director_mode = (((sint32)primary->motion.input_flags) >> 27 ^ 1) & 1;
                            }
                            else
                                change_director_mode = 0;
                        }
                        else
                        {
                            change_director_mode = 0;
                            if (entry_scene_idx == 4)
                            {
                                XASSERT(rider_actor_roots.primary);

                                change_director_mode = rider_actor_roots.primary->motion.spatial.speed == 0;
                            }
                        }
                    }
                    else
                    {
                        change_director_mode = 0;
                        if (camera->director.duration)
                            change_director_mode = (sint32)camera->director.duration < ((sint32)camera->mode_ticks);
                    }
                    const uint32 *participation = camera->director.target.participation;
                    if (participation && !(uint16)*participation || change_director_mode)
                    {
                        restore_follow_mode = 1;
                        if (cur_session->race_mode == 44)
                        {
                            restore_follow_mode = 0;
                            if ((sint32)camera->director.scene_idx == 4)
                            {
                                RIDER_ACTOR *primary = rider_actor_roots.primary;
                                RIDER_ACTOR *paired = primary ? primary->motion.paired_rider : NULL;
                                camera->director.target = (CAMERA_DIRECTOR_TARGET){.position = mission_placements.exit_camera_position.values};
                                track_body(camera, paired ? paired->motion.body : NULL);
                            }
                            else if ((sint32)camera->director.scene_idx == 5)
                            {
                                const RIDER_ACTOR *leader = mission_placements.leader;
                                camera_track_rider(camera, rider_actor_roots.primary);
                                camera_director_set_actor(camera, leader ? &leader->motion.spatial : NULL);
                            }
                            else
                            {
                                restore_follow_mode = 1;
                                {
                                    uint32 *camera_flags_ptr = &camera->flags;
                                    uint32 camera_flags = (*camera_flags_ptr);
                                    *camera_flags_ptr = camera_flags | 4;
                                }
                                {
                                    uint32 *effect_flags_ptr = &camera->effect_flags;
                                    uint32 effect_flags = (*effect_flags_ptr);
                                    *effect_flags_ptr = effect_flags & ~2;
                                }
                            }
                        }
                        if (restore_follow_mode)
                        {
                            camera_request_mode(camera, camera->sel_mode);
                            camera_reset_follow(camera);
                            {
                                uint32 *effect_flags_ptr = &camera->effect_flags;
                                uint32 effect_flags = (*effect_flags_ptr);
                                *effect_flags_ptr = effect_flags & ~0x10;
                            }
                        }
                        else
                        {
                            director_transition = 1;
                            {
                                uint32 *effect_flags_ptr = &camera->effect_flags;
                                uint32 effect_flags = (*effect_flags_ptr);
                                *effect_flags_ptr = effect_flags | 2;
                            }
                        }
                    }
                }
                else
                {
                    if (((sint32)camera->effect_flags & 7) != 0)
                    {
                        if (cur_session->race_mode != 44 || cur_session->mission_phase < 4)
                            director_transition = (uint32)(sint32)camera->effect_flags >> 5 & 1;
                    }
                    else
                    {
                        director_transition = current_scene->marker < route_marker;
                        if (current_scene->marker >= route_marker)
                        {
                            if (entry_scene_idx > 0)
                                director_transition = (sint16)route_marker < scene_at(entry_scene_idx - 1)->marker;
                        }
                        else
                        {
                            director_transition = entry_scene_idx < camera_scene_data.scene_count - 1;
                        }
                        if (director_transition)
                            goto director_transition_entry;
                        if (scene_cue_byte(current_scene, 1) == 2)
                        {
                            cue_point_kind = scene_cue_byte(current_scene, 2);
                            cue_point_idx = scene_cue_byte(current_scene, 3);
                            scene_probe_point = scene_point(cue_point_kind, cue_point_idx, 0);
                            scene_dx = (sint32)((uint32)scene_probe_point->axes[0] << 16) - director_spatial->position.x;
                            scene_dz = (sint32)((uint32)scene_probe_point->axes[2] << 16) - director_spatial->position.z;
                            scene_max_distance = (scene_dx >> 31) + (scene_dx >> 16) ^ scene_dx >> 31;
                            scene_minor_distance = (scene_dz >> 31) + (scene_dz >> 16) ^ scene_dz >> 31;
                            scene_distance_swap = scene_max_distance;
                            if (scene_max_distance < scene_minor_distance)
                            {
                                scene_max_distance = (scene_dz >> 31) + (scene_dz >> 16) ^ scene_dz >> 31;
                                scene_minor_distance = scene_distance_swap;
                            }
                            skip_first_cue = 1;
                            director_transition = (scene_max_distance - (scene_max_distance >> 5) - (scene_max_distance >> 7) + ((scene_minor_distance + (scene_minor_distance >> 1)) >> 2) + ((scene_minor_distance + (scene_minor_distance >> 1)) >> 6)) << 16 <= 3932159;
                        }
                    }
                }
            }
            else
            {
                camera_position.x = director_spatial->position.x - camera->spatial.position.x;
                camera_position.y = director_spatial->position.y - camera->spatial.position.y;
                camera_position.z = director_spatial->position.z - camera->spatial.position.z;
                director_transition = (int)(((camera_position.z * (sint64)(16 * camera->basis.axes.forward.z)) >> 16) + ((sint32)(((camera_position.y * (sint64)(16 * camera->basis.axes.forward.y)) >> 16) + ((camera_position.x * (sint64)(16 * camera->basis.axes.forward.x)) >> 16)))) > 3932160;
            }
        }
        if (!director_transition && (((sint32)camera->effect_flags) & 0x10) == 0)
            goto clear_director_transition_flags;
    director_transition_entry:
        director_flags = camera->effect_flags;
        if ((director_flags & 1) != 0)
        {
            camera->director.active = 0;
            camera->mode = camera->sel_mode;
            camera->effect_flags = director_flags & 0xFFFFFFFE;
            camera->flags |= 0x102;
        clear_director_transition_flags:
        {
            uint32 *camera_flags_ptr = &camera->flags;
            uint32 camera_flags = (*camera_flags_ptr);
            *camera_flags_ptr = camera_flags & 0xFF9FFFFF;
        }
            goto update_mode_clock;
        }
        if ((director_flags & 0xC) != 0)
        {
            camera->effect_flags = director_flags & 0xFFFFFFF3 | 8;
            camera->mode = 6;
            goto clear_director_transition_flags;
        }
        camera->effect_flags = director_flags & 0xFFFFFFEF;
        if ((director_flags & 2) != 0)
        {
            session_snapshot = cur_session;
            camera->director.scene_idx += 1;
            if ((session_snapshot->race_mode & 1) != 0)
            {
                camera->effect_flags = camera->effect_flags & 0xFFFFFFFC | 1;
                audio_levels_suspend(0);
                const ACTOR_SPATIAL *previous_target = tracked_spatial(camera);
                camera->director.target = previous_target ? (CAMERA_DIRECTOR_TARGET){previous_target->collision.origin.values, &previous_target->participation_flags.word} : (CAMERA_DIRECTOR_TARGET){0};
                if (camera == &cameras[0])
                    camera_track_rider(camera, rider_actor_roots.primary);
                else
                    camera_track_rider(camera, rider_actor_roots.secondary);
            }
        }
        else if (introductory_mode)
        {
            if ((cur_session->race_mode & 1) != 0 && ((sint32)camera->mode) == 7)
            {
                race_scene_idx = 4;
                if (((sint32)session_state.race_control.alternate_spawn_side) == 1)
                    race_scene_idx = 6;
                camera->director.scene_idx = race_scene_idx;
                next_director_flags = camera->effect_flags | 2;
            }
            else
            {
                camera->director.scene_idx = ((sint32)camera->mode) - 7;
                next_director_flags = camera->effect_flags | 4;
                if (((sint32)camera->mode) == 7)
                    next_director_flags = camera->effect_flags | 1;
            }
            camera->effect_flags = next_director_flags;
        }
        else if (current_scene->marker >= marker_snapshot)
        {
            selected_scene_idx = camera->director.scene_idx;
            if (selected_scene_idx <= 0)
                goto select_director_scene;
            if (marker_snapshot < scene_at(selected_scene_idx - 1)->marker)
            {
                do
                {
                    retreat_scene_idx = camera->director.scene_idx;
                    camera->director.scene_idx = retreat_scene_idx - 1;
                } while (retreat_scene_idx - 1 > 0 && marker_snapshot < scene_at(retreat_scene_idx - 2)->marker);
            }
        }
        else
        {
            do
            {
                has_next_scene = (sint32)camera->director.scene_idx < camera_scene_data.scene_count - 1;
                new_scene_idx = (sint32)camera->director.scene_idx + has_next_scene;
                camera->director.scene_idx = new_scene_idx;
            } while (has_next_scene && scene_at(new_scene_idx)->marker < marker_snapshot);
        }
        selected_scene_idx = camera->director.scene_idx;
    select_director_scene:
        selected_scene = scene_at(selected_scene_idx);
        if ((((sint32)camera->effect_flags) & 7) != 0)
            camera->director.duration = (uint32)selected_scene->marker << 16;
        else
            camera->director.duration = 0;
        selected_cue = 0;
        cue_ordinal = 0;
        if (selected_scene->cue_count >= 2)
        {
            if (scene_cue_byte(selected_scene, 1) == 2)
            {
                selected_point_kind = scene_cue_byte(selected_scene, 2);
                selected_point_idx = scene_cue_byte(selected_scene, 3);
                selected_point = scene_point(selected_point_kind, selected_point_idx, 0);
                cue_dx = (sint32)((uint32)selected_point->axes[0] << 16) - director_spatial->position.x;
                cue_dz = (sint32)((uint32)selected_point->axes[2] << 16) - director_spatial->position.z;
                cue_max_distance = (cue_dx >> 31) + (cue_dx >> 16) ^ cue_dx >> 31;
                cue_min_distance = (cue_dz >> 31) + (cue_dz >> 16) ^ cue_dz >> 31;
                cue_distance_swap = cue_max_distance;
                if (cue_max_distance < cue_min_distance)
                {
                    cue_max_distance = (cue_dz >> 31) + (cue_dz >> 16) ^ cue_dz >> 31;
                    cue_min_distance = cue_distance_swap;
                }
                skip_first_cue = 1;
                if (scene_cue_byte(selected_scene, 1) == 2)
                {
                    if ((cue_max_distance - (cue_max_distance >> 5) - (cue_max_distance >> 7) + ((cue_min_distance + (cue_min_distance >> 1)) >> 2) + ((cue_min_distance + (cue_min_distance >> 1)) >> 6)) << 16 <= 3932159)
                        goto load_selected_cue;
                }
            }
            selectable_cue_count = selected_scene->cue_count - skip_first_cue;
            if (selectable_cue_count == 1)
            {
                cue_ordinal = 1;
            }
            else
            {
                do
                {
                    cue_ordinal = skip_first_cue + (((selectable_cue_count + 1) * (uint8)(uint32)runtime_frame_sample()) >> 8);
                } while (cue_ordinal == ((sint32)camera->director.cue_span));
            }
            matched_cue_ordinal = 0;
            if (cue_ordinal > 0)
            {
                cue_cursor = 2;
                do
                {
                    continue_cue_scan = matched_cue_ordinal < cue_ordinal;
                    if (scene_cue_byte(selected_scene, cue_cursor) == 7)
                        continue_cue_scan = ++matched_cue_ordinal < cue_ordinal;
                    cue_cursor += 2;
                } while (continue_cue_scan && cue_cursor < CAMERA_SCENE_CUE_BYTES);
                if (!continue_cue_scan)
                    selected_cue = cue_cursor - 2;
            }
        }
    load_selected_cue:
        load_scene(camera, selected_scene, selected_cue);
        camera->director.cue_idx = selected_cue >> 1;
        camera->director.cue_span = cue_ordinal;
        camera->mode_ticks = 0;
        goto clear_director_transition_flags;
    }
update_mode_clock:
    elapsed_mode_ticks = camera->mode_ticks;
    if (elapsed_mode_ticks <= 655359999)
        elapsed_mode_ticks += delta;
    mode_tag = camera->mode;
    camera->mode_ticks = elapsed_mode_ticks;
    if (mode_tag < 4 || mode_tag - 7 < 6)
    {
        if (!camera->director.active)
        {
            follow_rider = camera->tracked.kind == CAMERA_TARGET_RIDER ? camera->tracked.actor.rider : NULL;
            XASSERT(follow_rider);

            follow_body = follow_rider->motion.body;
            if ((((sint32)camera->flags) & 0x48000) != 0 && (uint32)((sint32)rider_body_require(follow_body)->mode) >= 3 && (((sint32)follow_body->flags) & 0x80000) == 0 && vector3_distance_estimate((follow_body->spatial.position.x - camera->spatial.position.x) >> 16, (follow_body->spatial.position.y - camera->spatial.position.y) >> 16, (follow_body->spatial.position.z - camera->spatial.position.z) >> 16) >= 61)
            {
                if ((((sint32)camera->flags) & 0x40000) != 0)
                {
                    camera_workspace.target_offset.x = follow_body->spatial.position.x - camera->spatial.position.x;
                    camera_workspace.target_offset.y = follow_body->spatial.position.y - camera->spatial.position.y;
                    camera_workspace.target_offset.z = follow_body->spatial.position.z - camera->spatial.position.z;
                    body_ahead = (int)(((camera_workspace.target_offset.z * (sint64)(16 * camera->spatial.world_basis.values[8])) >> 16) + ((sint32)(((camera_workspace.target_offset.y * (sint64)(16 * camera->spatial.world_basis.values[7])) >> 16) + ((camera_workspace.target_offset.x * (sint64)(16 * camera->spatial.world_basis.values[6])) >> 16)))) > 0;
                }
                else
                {
                    body_ahead = 1;
                }
                if (body_ahead)
                    camera_surface_flags((uint32 *)&camera->flags);
            }
            follow_mode = camera->mode;
            follow_flags = camera->flags;
            camera->focus.target[0] = 0;
            camera->orbit.target[0] = 0;
            mode_cfg = &camera_configs[follow_mode];
            cfg_variant = follow_flags & 1;
            if ((follow_flags & 0x800000) != 0 && (((sint32)follow_rider->motion.spatial.surface_contact.state.flags) & 1) != 0 && follow_rider->motion.spatial.speed > 146486)
            {
                shake_weight = (16843009 * (uint32)((uint8)runtime_frame_sample())) >> 24;
                if (follow_rider->motion.spatial.speed <= 0)
                    speed_fraction = -((sint32)fixed_unsigned_ratio(((uint32)-follow_rider->motion.spatial.speed), 3932160));
                else
                    speed_fraction = fixed_unsigned_ratio(follow_rider->motion.spatial.speed, 3932160);
                follow_height_key = mode_cfg->height[cfg_variant];
                shake_height = (((sint32)fixed_mul(shake_weight, ((sint32)fixed_mul(speed_fraction, camera_configs[camera->mode].shake_scale)))) >> 31) + ((sint32)fixed_mul(shake_weight, ((sint32)fixed_mul(speed_fraction, camera_configs[camera->mode].shake_scale)))) ^ ((sint32)fixed_mul(shake_weight, ((sint32)fixed_mul(speed_fraction, camera_configs[camera->mode].shake_scale)))) >> 31;
                camera->focus.target[1] = shake_height;
                camera->orbit.target[1] = follow_height_key + shake_height;
            }
            else
            {
                if ((((sint32)follow_rider->motion.state_flags) & 0x800) != 0)
                    requested_height = camera->contact.height_target;
                else
                    requested_height = camera->height_motion.offset;
                height_step(camera, delta, requested_height);
                camera->orbit.target[1] = (sint32)mode_cfg->height[cfg_variant] - (sint32)camera->height_motion.offset;
                camera->focus.target[1] = 0;
            }
            if ((((sint32)camera->flags) & 1) != 0)
            {
                orbit_distance_target = mode_cfg->distance[cfg_variant];
            }
            else
            {
                distance_cfg = &camera_configs[camera->mode];
                if (follow_rider->motion.spatial.motion_response.state.parameter <= 0)
                {
                    distance_damping = distance_cfg->distance_response[1].damping;
                    distance_spring = distance_cfg->distance_response[1].spring;
                }
                else
                {
                    distance_damping = distance_cfg->distance_response[0].damping;
                    distance_spring = distance_cfg->distance_response[0].spring;
                }
                damping_term = ((sint32)fixed_mul(distance_damping, camera->distance_motion.offset));
                spring_term = ((sint32)fixed_mul(((sint32)camera->distance_motion.velocity) - follow_rider->motion.spatial.speed, distance_spring));
                distance_offset = camera->distance_motion.offset;
                camera->distance_motion.accel = -damping_term - spring_term;
                if (distance_offset > 0)
                {
                    uint32 *distance_accel_ptr = &camera->distance_motion.accel;
                    uint32 distance_accel = (*distance_accel_ptr);
                    *distance_accel_ptr = distance_accel - ((sint32)fixed_mul(distance_offset, 2 * distance_damping));
                }
                distance_velocity = ((sint32)camera->distance_motion.velocity) + ((sint32)fixed_mul(camera->distance_motion.accel, delta));
                camera->distance_motion.velocity = distance_velocity;
                distance_step = ((sint32)fixed_mul(distance_velocity - follow_rider->motion.spatial.speed, delta));
                camera->distance_motion.offset = ((sint32)camera->distance_motion.offset) + distance_step + ((((sint32)camera->distance_motion.offset) + distance_step + 6553600) >> 31 & -6553600 - (((sint32)camera->distance_motion.offset) + distance_step)) + ((52428 - (((sint32)camera->distance_motion.offset) + distance_step)) >> 31 & 52428 - (((sint32)camera->distance_motion.offset) + distance_step));
                orbit_distance_target = ((sint32)mode_cfg->distance[cfg_variant]) + (sint32)camera->distance_motion.offset;
            }
            camera->orbit.target[2] = orbit_distance_target;
            camera->focus.target[2] = mode_cfg->focus_distance[cfg_variant];
            if (((sint32)camera->flags & 2) != 0)
            {
                if (((sint32)camera->flags & 4) != 0)
                {
                    camera->orbit.cur[0] = camera->orbit.target[0];
                    camera->orbit.cur[1] = camera->orbit.target[1];
                    camera->orbit.cur[2] = camera->orbit.target[2];
                    camera->focus.cur[0] = camera->focus.target[0];
                    camera->focus.cur[1] = camera->focus.target[1];
                    camera->focus.cur[2] = camera->focus.target[2];
                    next_follow_flags = camera->flags & 0xFFFFEFA7 | 0x20;
                }
                else
                {
                    if (((sint32)camera->effect_flags & 0x80) != 0)
                    {
                        cleared_yaw_flags = camera->effect_flags & 0xFFFFFCFF;
                        camera->effect_flags = cleared_yaw_flags;
                        if (((camera->orbit.cur[0] >> 31) + camera->orbit.cur[0] ^ camera->orbit.cur[0] >> 31) > 102942)
                        {
                            next_yaw_flags = cleared_yaw_flags | 0x100;
                            if (((sint32)camera->contact.entry_yaw) >= camera->orbit.cur[0])
                                next_yaw_flags = cleared_yaw_flags | 0x200;
                        }
                        else
                        {
                            next_yaw_flags = cleared_yaw_flags | 0x200;
                            if (camera->orbit.cur[0] <= 0)
                                next_yaw_flags = cleared_yaw_flags | 0x100;
                        }
                        camera->effect_flags = next_yaw_flags;
                        const sint32 *focus = director_position(camera);
                        camera_workspace.target_offset.x = focus[0] - camera->eye_pos.x;
                        camera_workspace.target_offset.y = focus[1] - camera->eye_pos.y;
                        camera_workspace.target_offset.z = focus[2] - camera->eye_pos.z;
                        camera->focus.cur[0] = 0;
                        camera->focus.cur[2] = vector3_distance_estimate(((sint16)((uint32)camera_workspace.target_offset.x >> 16)), ((sint16)((uint32)camera_workspace.target_offset.y >> 16)), ((sint16)((uint32)camera_workspace.target_offset.z >> 16))) << 16;
                    }
                    else if (((sint32)camera->flags & 0x40) == 0)
                    {
                        camera_project_offset(camera->basis.coefficients, &camera->eye_pos.values[0], camera->spatial.position.values, camera->orbit.cur);
                        camera_project_offset(camera->basis.coefficients, &camera->eye_pos.values[0], &camera->target_pos.values[0], camera->focus.cur);
                        camera_offset_to_orbit(camera->orbit.cur);
                        camera->flags = camera->flags & 0xFFFFFF9F | 0x40;
                    }
                    next_follow_flags = camera->flags | 0x3018;
                }
                camera->flags = next_follow_flags;
                {
                    uint32 *camera_flags_ptr = &camera->flags;
                    uint32 camera_flags = (*camera_flags_ptr);
                    *camera_flags_ptr = camera_flags & ~0x1000000;
                }
            }
            if (((sint32)camera->flags & 8) != 0)
            {
                if (((sint32)camera->flags & 0x40) != 0)
                    camera->orbit.target[0] = 0;
                blend_step(camera, delta);
            }
            else
            {
                camera->orbit.cur[0] = camera->orbit.target[0];
                camera->orbit.cur[1] = camera->orbit.target[1];
                camera->orbit.cur[2] = camera->orbit.target[2];
                camera->focus.cur[0] = camera->focus.target[0];
                camera->focus.cur[1] = camera->focus.target[1];
                camera->focus.cur[2] = camera->focus.target[2];
            }
            if ((((sint32)camera->flags) & 0x20) != 0)
            {
                camera_vector.x = camera->orbit.cur[0];
                camera_vector.z = camera->orbit.cur[2];
            }
            else
            {
                if (camera->orbit.cur[0])
                {
                    orbit_pos_angle = (uint32)(163 * camera->orbit.cur[0]) >> 14 & 0xFFF;
                    camera_vector.x = ((sint32)fixed_mul(camera->orbit.cur[2], 16 * ((sint16)rsin(orbit_pos_angle))));
                    camera_vector.z = ((sint32)fixed_mul(camera->orbit.cur[2], 16 * ((sint16)rcos(orbit_pos_angle))));
                }
                else
                {
                    camera_vector.x = 0;
                    camera_vector.z = camera->orbit.cur[2];
                }
                if (((sint32)camera->flags & 8) == 0)
                    camera->flags = camera->flags & 0xFFFFFF9F | 0x20;
            }
            follow_step(camera, delta);
        place_follow_camera:;
            if (((sint32)camera->flags & 0x40004) != 0x40000)
            {
                if (((sint32)camera->flags & 0x1000000) != 0)
                    camera_vector.x = -camera_vector.x;
                vector3_combine(camera->basis.axes.forward.values, camera->basis.axes.side.values, &camera->spatial.position.values[0], camera_vector.z, camera_vector.x);
                vector3_add_scaled(camera->spatial.position.values, camera->basis.axes.up.values, camera->orbit.cur[1], camera_vector.values);
                camera->spatial.position.x = camera->eye_pos.x + camera_vector.x;
                camera->spatial.position.y = camera->eye_pos.y + camera_vector.y;
                camera->spatial.position.z = camera->eye_pos.z + camera_vector.z;
            }
            if ((((sint32)camera->flags) & 8) != 0 && ((((sint32)camera->effect_flags) & 0x80) != 0 || ((sint32)camera->mode) == 12))
            {
                if (camera->orbit.cur[0])
                {
                    focus_angle = (uint32)(163 * camera->orbit.cur[0]) >> 14 & 0xFFF;
                    camera_vector.x = ((sint32)fixed_mul(camera->focus.cur[2], 16 * ((sint16)rsin(focus_angle))));
                    camera_vector.z = ((sint32)fixed_mul(camera->focus.cur[2], 16 * ((sint16)rcos(focus_angle))));
                    goto place_follow_focus;
                }
                camera_vector.x = 0;
            }
            else
            {
                camera_vector.x = camera->focus.cur[0];
            }
            camera_vector.z = camera->focus.cur[2];
        place_follow_focus:
            if ((((sint32)camera->flags) & 0x1000000) != 0)
                camera_vector.x = -camera_vector.x;
            vector3_combine(camera->basis.axes.forward.values, camera->basis.axes.side.values, &camera->target_pos.values[0], camera_vector.z, camera_vector.x);
            focus_height = camera->focus.cur[1];
            if (focus_height)
                vector3_add_scaled(&camera->target_pos.values[0], camera->basis.axes.up.values, focus_height, &camera->target_pos.values[0]);
            if (((sint32)camera->mode) == 12 && (((sint32)camera->flags) & 8) == 0)
            {
                const sint32 *focus = director_position(camera);
                camera->target_pos.x += (uint32)focus[0];
                camera->target_pos.y += (uint32)focus[1];
                camera->target_pos.z += (uint32)focus[2];
                goto update_camera_route;
            }
            goto add_target_eye_origin;
        }
        camera_vector_ptr = camera_vector.values;
        if (mode_tag == 12)
        {
            if (((sint32)camera->flags & 2) != 0)
            {
                if (((sint32)camera->flags & 4) != 0)
                {
                    initial_orbit_height = path->keys[1][0];
                    initial_orbit_distance = path->keys[2][0];
                    initial_focus_x = path->keys[3][0];
                    initial_focus_y = path->keys[4][0];
                    initial_focus_z = path->keys[5][0];
                    camera->orbit.cur[0] = path->keys[0][0];
                    camera->orbit.cur[1] = initial_orbit_height;
                    camera->orbit.cur[2] = initial_orbit_distance;
                    camera->focus.cur[0] = initial_focus_x;
                    camera->focus.cur[1] = initial_focus_y;
                    camera->focus.cur[2] = initial_focus_z;
                    next_path_flags = camera->flags & 0xFFFFEFE7;
                }
                else
                {
                    camera_project_offset(camera->basis.coefficients, &camera->eye_pos.values[0], &camera->target_pos.values[0], camera->focus.cur);
                    if ((((sint32)camera->flags) & 0x40) == 0)
                    {
                        camera_project_offset(camera->basis.coefficients, &camera->eye_pos.values[0], camera->spatial.position.values, camera->orbit.cur);
                        camera_offset_to_orbit(camera->orbit.cur);
                    }
                    next_path_flags = camera->flags | 0x3018;
                }
                camera->flags = next_path_flags;
                camera->flags = camera->flags & 0xFFFFFF9F | 0x40;
                if ((sint32)camera->path.key_count >= 3)
                {
                    interval_idx = 0;
                    if ((sint32)camera->path.key_count - 1 > 0)
                    {
                        do
                        {
                            camera_workspace.segment_durations[interval_idx] = path->keys[0][interval_idx + 1] - (uint32)path->keys[0][interval_idx];
                            ++interval_idx;
                        } while (interval_idx < ((sint32)camera->path.key_count) - 1);
                    }
                    path_spline(camera_workspace.segment_durations, path->keys[1], path->tangents[1], ((sint32)camera->path.key_count) - 1);
                    path_spline(camera_workspace.segment_durations, path->keys[2], path->tangents[2], ((sint32)camera->path.key_count) - 1);
                }
                {
                    uint32 *effect_flags_ptr = &camera->effect_flags;
                    uint32 effect_flags = (*effect_flags_ptr);
                    *effect_flags_ptr = effect_flags & ~0x20;
                }
            }
            follow_step(camera, delta);
            const sint32 *focus = camera->director.target.position;
            if (focus)
            {
                camera_workspace.target_offset.x = focus[0] - camera->eye_pos.x;
                camera_workspace.target_offset.y = focus[1] - camera->eye_pos.y;
                camera_workspace.target_offset.z = focus[2] - camera->eye_pos.z;
                path_yaw = (sint32)(25736 * fixed_atan2_angle((uint32)(((camera_workspace.target_offset.z * (sint64)(16 * camera->basis.axes.side.z)) >> 16) + ((camera_workspace.target_offset.y * (sint64)(16 * camera->basis.axes.side.y)) >> 16) + ((camera_workspace.target_offset.x * (sint64)(16 * camera->basis.axes.side.x)) >> 16)), (uint32)(((camera_workspace.target_offset.z * (sint64)(16 * camera->basis.axes.forward.z)) >> 16) + ((camera_workspace.target_offset.y * (sint64)(16 * camera->basis.axes.forward.y)) >> 16) + ((camera_workspace.target_offset.x * (sint64)(16 * camera->basis.axes.forward.x)) >> 16)))) >> 8;
            }
            else
            {
                path_yaw = 0;
            }
            blend_active = ((sint32)camera->flags) >> 3 & 1;
            (blend_active ? camera->orbit.target : camera->orbit.cur)[0] = path_yaw;
            if ((((sint32)camera->flags) & 2) != 0)
                camera->contact.entry_yaw = path_yaw;
            yaw_key_count = camera->path.key_count;
            if (yaw_key_count >= 2)
            {
                first_yaw_key = path->keys[0][0];
                yaw_segment = path_segment(path, yaw_key_count - 1);
                last_yaw_key_idx = yaw_key_count - 1;
                if (path_yaw >= first_yaw_key)
                {
                    before_yaw_segment = path_yaw < path->keys[0][yaw_segment];
                    if (yaw_segment == last_yaw_key_idx)
                    {
                        yaw_segment = 0;
                        before_yaw_segment = path_yaw < first_yaw_key;
                    }
                    if (before_yaw_segment)
                    {
                        yaw_segment_idx = yaw_segment - 1;
                        if (yaw_segment_idx >= 0)
                        {
                            while (1)
                            {
                                segment_start_idx = yaw_segment_idx;
                                if (path_yaw >= path->keys[0][yaw_segment_idx])
                                    break;
                                --yaw_segment_idx;
                                if (yaw_segment_idx < 0)
                                    goto resolve_yaw_segment_start;
                            }
                        interpolate_yaw_segment:
                            camera->path.segment = yaw_segment_idx;
                            segment_start_yaw = path->keys[0][segment_start_idx];
                            yaw_delta_magnitude = path_yaw - segment_start_yaw;
                            if (yaw_segment_idx >= last_yaw_key_idx)
                            {
                                next_height_key = path->keys[1][0];
                                next_height_tangent = path->tangents[1][0];
                                next_distance_key = path->keys[2][0];
                                next_distance_tangent = path->tangents[2][0];
                                yaw_span = path->keys[0][0] - (segment_start_yaw - 411774);
                            }
                            else
                            {
                                next_height_key = path->keys[1][yaw_segment_idx + 1];
                                next_height_tangent = path->tangents[1][yaw_segment_idx + 1];
                                next_distance_key = path->keys[2][yaw_segment_idx + 1];
                                yaw_span = path->keys[0][segment_start_idx + 1] - segment_start_yaw;
                                next_distance_tangent = path->tangents[2][yaw_segment_idx + 1];
                            }
                            if (yaw_delta_magnitude <= 0)
                            {
                                if (yaw_span > 0)
                                {
                                    yaw_delta_magnitude = segment_start_yaw - path_yaw;
                                    negative_yaw_divisor = yaw_span;
                                    goto negative_yaw_ratio;
                                }
                                yaw_delta_magnitude = segment_start_yaw - path_yaw;
                                positive_yaw_divisor = -yaw_span;
                            }
                            else
                            {
                                positive_yaw_divisor = yaw_span;
                                if (yaw_span <= 0)
                                {
                                    negative_yaw_divisor = -yaw_span;
                                negative_yaw_ratio:
                                    yaw_fraction = -((sint32)fixed_unsigned_ratio(yaw_delta_magnitude, negative_yaw_divisor));
                                evaluate_yaw_path:
                                    curve_hermite_weights(yaw_fraction, &yaw_weights);
                                    orbit_output = blend_active ? camera->orbit.target : camera->orbit.cur;
                                    height_start_term = ((sint32)fixed_mul(path->keys[1][yaw_segment_idx], yaw_weights.start_position));
                                    height_end_term = ((sint32)fixed_mul(next_height_key, yaw_weights.end_position));
                                    height_start_tangent_term = ((sint32)fixed_mul(path->tangents[1][yaw_segment_idx], yaw_weights.start_tangent));
                                    height_end_tangent_term = ((sint32)fixed_mul(next_height_tangent, yaw_weights.end_tangent));
                                    orbit_output[1] = height_start_term + height_end_term + ((sint32)fixed_mul(yaw_span, height_start_tangent_term + height_end_tangent_term));
                                    distance_start_term = ((sint32)fixed_mul(path->keys[2][yaw_segment_idx], yaw_weights.start_position));
                                    distance_end_term = ((sint32)fixed_mul(next_distance_key, yaw_weights.end_position));
                                    distance_start_tangent_term = ((sint32)fixed_mul(path->tangents[2][yaw_segment_idx], yaw_weights.start_tangent));
                                    distance_end_tangent_term = ((sint32)fixed_mul(next_distance_tangent, yaw_weights.end_tangent));
                                    orbit_output[2] = distance_start_term + distance_end_term + ((sint32)fixed_mul(yaw_span, distance_start_tangent_term + distance_end_tangent_term));
                                    if (!blend_active)
                                    {
                                        unblended_focus_y = path->keys[4][0];
                                        unblended_focus_z = path->keys[5][0];
                                        camera->focus.cur[0] = path->keys[3][0];
                                        camera->focus.cur[1] = unblended_focus_y;
                                        camera->focus.cur[2] = unblended_focus_z;
                                    finish_polar_blend:
                                        if (blend_active)
                                        {
                                            blend_step(camera, delta);
                                            if ((((sint32)camera->flags) & 8) == 0)
                                            {
                                                completed_blend_focus_y = path->keys[4][0];
                                                completed_blend_focus_z = path->keys[5][0];
                                                camera->focus.cur[0] = path->keys[3][0];
                                                camera->focus.cur[1] = completed_blend_focus_y;
                                                camera->focus.cur[2] = completed_blend_focus_z;
                                            }
                                        }
                                        goto build_orbit_vector;
                                    }
                                    camera->focus.target[1] = 0;
                                    camera->focus.target[0] = 0;
                                set_director_focus_distance:
                                    camera->focus.target[2] = vector3_distance_estimate(((sint16)((uint32)camera_workspace.target_offset.x >> 16)), ((sint16)((uint32)camera_workspace.target_offset.y >> 16)), ((sint16)((uint32)camera_workspace.target_offset.z >> 16))) << 16;
                                    goto finish_polar_blend;
                                }
                            }
                            yaw_fraction = fixed_unsigned_ratio(yaw_delta_magnitude, positive_yaw_divisor);
                            goto evaluate_yaw_path;
                        }
                    }
                    else
                    {
                        following_yaw_key_idx = yaw_segment + 1;
                        if (following_yaw_key_idx < last_yaw_key_idx)
                        {
                            do
                            {
                                if (path_yaw < path->keys[0][following_yaw_key_idx])
                                    break;
                                ++following_yaw_key_idx;
                            } while (following_yaw_key_idx < last_yaw_key_idx);
                        }
                        yaw_segment_idx = following_yaw_key_idx - 1;
                    }
                }
                else
                {
                    path_yaw += 411774;
                    yaw_segment_idx = yaw_key_count - 1;
                }
            resolve_yaw_segment_start:
                segment_start_idx = yaw_segment_idx;
                goto interpolate_yaw_segment;
            }
            if (blend_active)
            {
                single_key_height = path->keys[1][0];
                camera->orbit.target[2] = path->keys[2][0];
                camera->focus.target[1] = 0;
                camera->focus.target[0] = 0;
                camera->orbit.target[1] = single_key_height;
                goto set_director_focus_distance;
            }
        build_orbit_vector:;
            if (camera->orbit.cur[0])
            {
                orbit_angle_idx = (uint32)(163 * camera->orbit.cur[0]) >> 14 & 0xFFF;
                orbit_lateral = ((sint32)fixed_mul(camera->orbit.cur[2], 16 * ((sint16)rsin(orbit_angle_idx))));
                *camera_vector_ptr = orbit_lateral;
                camera_vector_ptr[2] = ((sint32)fixed_mul(camera->orbit.cur[2], 16 * ((sint16)rcos(orbit_angle_idx))));
            }
            else
            {
                *camera_vector_ptr = 0;
                camera_vector.z = camera->orbit.cur[2];
            }
            goto place_follow_camera;
        }
        if (((sint32)camera->flags & 2) != 0)
        {
            if (((sint32)camera->flags & 4) != 0)
            {
                entry_orbit_height = path->keys[1][0];
                entry_orbit_distance = path->keys[2][0];
                entry_focus_x = path->keys[3][0];
                entry_focus_y = path->keys[4][0];
                entry_focus_z = path->keys[5][0];
                camera->orbit.cur[0] = path->keys[0][0];
                camera->orbit.cur[1] = entry_orbit_height;
                camera->orbit.cur[2] = entry_orbit_distance;
                camera->focus.cur[0] = entry_focus_x;
                camera->focus.cur[1] = entry_focus_y;
                camera->focus.cur[2] = entry_focus_z;
                next_spline_flags = camera->flags & 0xFFFFEFE7;
            }
            else
            {
                if (((sint32)camera->flags & 0x40) == 0)
                {
                    camera_project_offset(camera->basis.coefficients, &camera->eye_pos.values[0], camera->spatial.position.values, camera->orbit.cur);
                    camera_project_offset(camera->basis.coefficients, &camera->eye_pos.values[0], &camera->target_pos.values[0], camera->focus.cur);
                    camera_offset_to_orbit(camera->orbit.cur);
                }
                saved_orbit_height = camera->orbit.cur[1];
                saved_orbit_distance = camera->orbit.cur[2];
                saved_focus_x = camera->focus.cur[0];
                saved_focus_y = camera->focus.cur[1];
                saved_focus_z = camera->focus.cur[2];
                next_spline_flags = camera->flags | 0x3018;
                path->keys[0][0] = camera->orbit.cur[0];
                path->keys[1][0] = saved_orbit_height;
                path->keys[2][0] = saved_orbit_distance;
                path->keys[3][0] = saved_focus_x;
                path->keys[4][0] = saved_focus_y;
                path->keys[5][0] = saved_focus_z;
            }
            camera->flags = next_spline_flags;
            camera->flags = camera->flags & 0xFFFFFF9F | 0x40;
            if (!(((sint32)camera->path.key_count) < 3))
            {
                unsigned component;
                for (component = 0; component < CAMERA_PATH_COMPONENTS; ++component)
                {
                    path_spline(path->durations, path->keys[component], path->tangents[component], (sint32)path->key_count - 1);
                }
            }
            camera->path.segment = 0;
            camera->director.play_ticks = 0;
            camera->effect_flags &= 0xFFFFFFDF;
        }
        if (((sint32)camera->path.key_count) < 2)
        {
        finish_timed_path:
            follow_step(camera, delta);
            goto build_orbit_vector;
        }
        spline_segment_idx = path_segment(path, (sint32)path->key_count - 2);
        spline_duration = path->durations[spline_segment_idx];
        spline_elapsed = ((sint32)camera->mode_ticks) - ((sint32)camera->director.play_ticks);
        next_spline_segment_idx = spline_segment_idx + 1;
        if (spline_elapsed >= spline_duration)
        {
            camera->path.segment = next_spline_segment_idx;
            spline_elapsed = spline_duration;
            if (next_spline_segment_idx < (sint32)camera->path.key_count - 1)
            {
                spline_segment_idx = path_segment(path, (sint32)path->key_count - 2);
                spline_start_tick = ((sint32)camera->director.play_ticks) + spline_duration;
                spline_elapsed = ((sint32)camera->mode_ticks) - spline_start_tick;
                camera->director.play_ticks = spline_start_tick;
                spline_duration = path->durations[spline_segment_idx];
            }
            else
            {
                camera->path.segment = (sint32)camera->path.key_count - 2;
                if (!(((sint32)camera->director.duration) >= ((sint32)camera->mode_ticks)))
                {
                    uint32 *effect_flags_ptr = &camera->effect_flags;
                    uint32 effect_flags = (*effect_flags_ptr);
                    *effect_flags_ptr = effect_flags | 0x20;
                }
            }
        }
        if (spline_elapsed <= 0)
        {
            spline_ratio_magnitude = -spline_elapsed;
            if (spline_duration <= 0)
            {
                positive_spline_divisor = -spline_duration;
                goto positive_spline_ratio;
            }
            negative_spline_divisor = spline_duration;
        }
        else
        {
            spline_ratio_magnitude = spline_elapsed;
            if (spline_duration > 0)
            {
                positive_spline_divisor = spline_duration;
            positive_spline_ratio:
                spline_fraction = fixed_unsigned_ratio(spline_ratio_magnitude, positive_spline_divisor);
            evaluate_timed_path:
                curve_hermite_weights(spline_fraction, &orbit_weights);
                orbit_blend_idx = 0;
                do
                {
                    orbit_start_term = ((sint32)fixed_mul(path->keys[orbit_blend_idx][spline_segment_idx], orbit_weights.start_position));
                    orbit_end_term = ((sint32)fixed_mul(path->keys[orbit_blend_idx][spline_segment_idx + 1], orbit_weights.end_position));
                    orbit_start_tangent_term = ((sint32)fixed_mul(path->tangents[orbit_blend_idx][spline_segment_idx], orbit_weights.start_tangent));
                    orbit_end_tangent_term = ((sint32)fixed_mul(path->tangents[orbit_blend_idx][spline_segment_idx + 1], orbit_weights.end_tangent));
                    camera->orbit.cur[orbit_blend_idx] = orbit_start_term + orbit_end_term + ((sint32)fixed_mul(spline_duration, orbit_start_tangent_term + orbit_end_tangent_term));
                    focus_start_term = ((sint32)fixed_mul(path->keys[3 + orbit_blend_idx][spline_segment_idx], orbit_weights.start_position));
                    focus_end_term = ((sint32)fixed_mul(path->keys[3 + orbit_blend_idx][spline_segment_idx + 1], orbit_weights.end_position));
                    focus_start_tangent_term = ((sint32)fixed_mul(path->tangents[3 + orbit_blend_idx][spline_segment_idx], orbit_weights.start_tangent));
                    focus_end_tangent_term = ((sint32)fixed_mul(path->tangents[3 + orbit_blend_idx][spline_segment_idx + 1], orbit_weights.end_tangent));
                    camera->focus.cur[orbit_blend_idx] = focus_start_term + focus_end_term + ((sint32)fixed_mul(spline_duration, focus_start_tangent_term + focus_end_tangent_term));
                    ++orbit_blend_idx;
                } while (orbit_blend_idx < 3);
                goto finish_timed_path;
            }
            negative_spline_divisor = -spline_duration;
        }
        spline_fraction = -((sint32)fixed_unsigned_ratio(spline_ratio_magnitude, negative_spline_divisor));
        goto evaluate_timed_path;
    }
    if (mode_tag - 13 >= 2)
        goto update_camera_route;
    orbit_mode_flags = camera->flags;
    orbit_spatial = tracked_spatial(camera);
    orbit_rider = camera->tracked.kind == CAMERA_TARGET_RIDER ? camera->tracked.actor.rider : NULL;
    if ((orbit_mode_flags & 2) != 0)
    {
        XASSERT(orbit_spatial);

        if (mode_tag == 13)
        {
            initial_orbit_flags = orbit_mode_flags | 4;
            camera->flags = initial_orbit_flags;
            if ((initial_orbit_flags & 4) != 0)
            {
                orbit_mode_initial_height = path->keys[1][0];
                orbit_mode_initial_distance = path->keys[2][0];
                orbit_mode_initial_focus_x = path->keys[3][0];
                orbit_mode_initial_focus_y = path->keys[4][0];
                orbit_mode_initial_focus_z = path->keys[5][0];
                camera->orbit.cur[0] = path->keys[0][0];
                camera->orbit.cur[1] = orbit_mode_initial_height;
                camera->orbit.cur[2] = orbit_mode_initial_distance;
                camera->focus.cur[0] = orbit_mode_initial_focus_x;
                camera->focus.cur[1] = orbit_mode_initial_focus_y;
                camera->focus.cur[2] = orbit_mode_initial_focus_z;
                next_orbit_mode_flags = camera->flags & 0xFFFFEFE7;
            }
            else
            {
                if ((initial_orbit_flags & 0x40) == 0)
                {
                    camera_project_offset(camera->basis.coefficients, &camera->eye_pos.values[0], camera->spatial.position.values, camera->orbit.cur);
                    camera_project_offset(camera->basis.coefficients, &camera->eye_pos.values[0], &camera->target_pos.values[0], camera->focus.cur);
                    camera_offset_to_orbit(camera->orbit.cur);
                }
                retained_orbit_height = camera->orbit.cur[1];
                retained_orbit_distance = camera->orbit.cur[2];
                retained_focus_x = camera->focus.cur[0];
                retained_focus_y = camera->focus.cur[1];
                retained_focus_z = camera->focus.cur[2];
                next_orbit_mode_flags = camera->flags | 0x3018;
                path->keys[0][0] = camera->orbit.cur[0];
                path->keys[1][0] = retained_orbit_height;
                path->keys[2][0] = retained_orbit_distance;
                path->keys[3][0] = retained_focus_x;
                path->keys[4][0] = retained_focus_y;
                path->keys[5][0] = retained_focus_z;
            }
            camera->flags = next_orbit_mode_flags;
            camera->flags = camera->flags & 0xFFFFFF9F | 0x40;
            if (!(((sint32)camera->path.key_count) < 3))
            {
                unsigned component;
                for (component = 0; component < CAMERA_PATH_COMPONENTS; ++component)
                {
                    path_spline(path->durations, path->keys[component], path->tangents[component], (sint32)path->key_count - 1);
                }
            }
            camera->path.segment = 0;
            camera->director.play_ticks = 0;
            camera->effect_flags &= 0xFFFFFFDF;
        }
        else
        {
            support_angle = (uint32)(163 * path->keys[0][0]) >> 14 & 0xFFF;
            support_forward_offset = ((sint32)fixed_mul(path->keys[2][0], 16 * (sint16)rcos(support_angle)));
            camera_sine = ((sint32)fixed_mul(path->keys[2][0], 16 * ((sint16)rsin(support_angle))));
            XASSERT(orbit_rider);

            vector3_combine(orbit_spatial->direction.values, orbit_rider->pose.support_n, &camera->spatial.position.values[0], support_forward_offset, camera_sine);
            vector3_add_scaled(&camera->spatial.position.values[0], (orbit_spatial->collision.basis.values + 3), path->keys[1][0], &camera->spatial.position.values[0]);
            focus_copy_count = 0;
            focus_copy_idx = 0;
            eye_y_snapshot = camera->eye_pos.y;
            eye_z_snapshot = camera->eye_pos.z;
            {
                sint32 *position_x_ptr = &camera->spatial.position.values[0];
                sint32 position_x = *position_x_ptr;
                *position_x_ptr = position_x + camera->eye_pos.x;
            }
            position_z = camera->spatial.position.z + eye_z_snapshot;
            {
                sint32 *position_y_ptr = &camera->spatial.position.values[1];
                sint32 position_y = *position_y_ptr;
                *position_y_ptr = position_y + eye_y_snapshot;
            }
            camera->spatial.position.z = position_z;
            do
            {
                ++focus_copy_count;
                focus_key_value = path->keys[3 + focus_copy_idx][0];
                camera->focus.cur[focus_copy_idx] = focus_key_value;
                ++focus_copy_idx;
            } while (focus_copy_count < 3);
        }
        XASSERT(orbit_spatial->route.state.piece_ref);

        camera->basis.axes.forward.x = orbit_spatial->route.state.piece_ref->tangent[0];
        camera->basis.axes.forward.y = orbit_spatial->route.state.piece_ref->tangent[1];
        camera->basis.axes.forward.z = orbit_spatial->route.state.piece_ref->tangent[2];
        if (orbit_spatial->road_position.direction < 0)
        {
            camera->basis.axes.forward.x = (uint16)-camera->basis.axes.forward.x;
            camera->basis.axes.forward.z = (uint16)-camera->basis.axes.forward.z;
            camera->basis.axes.forward.y = (uint16)-camera->basis.axes.forward.y;
        }
        {
            uint32 *camera_flags_ptr = &camera->flags;
            uint32 camera_flags = (*camera_flags_ptr);
            *camera_flags_ptr = camera_flags & 0xFFFFFF9F;
        }
    }
    follow_step(camera, delta);
    blend_axis = camera->basis.axes.forward.values;
    if (((sint32)camera->mode) == 13)
    {
        if (((sint32)camera->path.key_count) < 2)
        {
        close_focus_path:
            closing_key_idx = path->key_count;
            camera->spatial.position.x = path->keys[0][closing_key_idx] + camera->orbit.cur[0];
            camera->spatial.position.y = path->keys[1][closing_key_idx] + camera->orbit.cur[1];
            camera->spatial.position.z = path->keys[2][closing_key_idx] + camera->orbit.cur[2];
            blend_axis = camera->basis.axes.forward.values;
            goto place_orbit_focus;
        }
        focus_segment_idx = path_segment(path, (sint32)path->key_count - 2);
        focus_segment_duration = path->durations[focus_segment_idx];
        focus_elapsed = ((sint32)camera->mode_ticks) - ((sint32)camera->director.play_ticks);
        next_focus_segment_idx = focus_segment_idx + 1;
        if (focus_elapsed >= focus_segment_duration)
        {
            camera->path.segment = next_focus_segment_idx;
            focus_elapsed = focus_segment_duration;
            if (next_focus_segment_idx < (sint32)camera->path.key_count - 1)
            {
                focus_segment_idx = path_segment(path, (sint32)path->key_count - 2);
                focus_start_tick = ((sint32)camera->director.play_ticks) + focus_segment_duration;
                focus_elapsed = ((sint32)camera->mode_ticks) - focus_start_tick;
                camera->director.play_ticks = focus_start_tick;
                focus_segment_duration = path->durations[focus_segment_idx];
            }
            else
            {
                camera->path.segment = (sint32)camera->path.key_count - 2;
                if (!(((sint32)camera->director.duration) >= ((sint32)camera->mode_ticks)))
                {
                    uint32 *effect_flags_ptr = &camera->effect_flags;
                    uint32 effect_flags = (*effect_flags_ptr);
                    *effect_flags_ptr = effect_flags | 0x20;
                }
            }
        }
        if (focus_elapsed <= 0)
        {
            focus_ratio_magnitude = -focus_elapsed;
            if (focus_segment_duration <= 0)
            {
                positive_focus_divisor = -focus_segment_duration;
                goto positive_focus_ratio;
            }
            negative_focus_divisor = focus_segment_duration;
        }
        else
        {
            focus_ratio_magnitude = focus_elapsed;
            if (focus_segment_duration > 0)
            {
                positive_focus_divisor = focus_segment_duration;
            positive_focus_ratio:
                focus_fraction = fixed_unsigned_ratio(focus_ratio_magnitude, positive_focus_divisor);
            evaluate_focus_path:
                curve_hermite_weights(focus_fraction, &focus_weights);
                focus_blend_idx = 0;
                do
                {
                    focus_orbit_start_term = ((sint32)fixed_mul(path->keys[focus_blend_idx][focus_segment_idx], focus_weights.start_position));
                    focus_orbit_end_term = ((sint32)fixed_mul(path->keys[focus_blend_idx][focus_segment_idx + 1], focus_weights.end_position));
                    focus_orbit_start_tangent_term = ((sint32)fixed_mul(path->tangents[focus_blend_idx][focus_segment_idx], focus_weights.start_tangent));
                    focus_orbit_end_tangent_term = ((sint32)fixed_mul(path->tangents[focus_blend_idx][focus_segment_idx + 1], focus_weights.end_tangent));
                    camera->orbit.cur[focus_blend_idx] = focus_orbit_start_term + focus_orbit_end_term + ((sint32)fixed_mul(focus_segment_duration, focus_orbit_start_tangent_term + focus_orbit_end_tangent_term));
                    final_focus_start_term = ((sint32)fixed_mul(path->keys[3 + focus_blend_idx][focus_segment_idx], focus_weights.start_position));
                    final_focus_end_term = ((sint32)fixed_mul(path->keys[3 + focus_blend_idx][focus_segment_idx + 1], focus_weights.end_position));
                    final_focus_start_tangent_term = ((sint32)fixed_mul(path->tangents[3 + focus_blend_idx][focus_segment_idx], focus_weights.start_tangent));
                    final_focus_end_tangent_term = ((sint32)fixed_mul(path->tangents[3 + focus_blend_idx][focus_segment_idx + 1], focus_weights.end_tangent));
                    camera->focus.cur[focus_blend_idx] = final_focus_start_term + final_focus_end_term + ((sint32)fixed_mul(focus_segment_duration, final_focus_start_tangent_term + final_focus_end_tangent_term));
                    ++focus_blend_idx;
                } while (focus_blend_idx < 3);
                goto close_focus_path;
            }
            negative_focus_divisor = -focus_segment_duration;
        }
        focus_fraction = -((sint32)fixed_unsigned_ratio(focus_ratio_magnitude, negative_focus_divisor));
        goto evaluate_focus_path;
    }
place_orbit_focus:
    vector3_combine(blend_axis, camera->basis.axes.side.values, &camera->target_pos.values[0], camera->focus.cur[2], camera->focus.cur[0]);
    vector3_add_scaled(&camera->target_pos.values[0], camera->basis.axes.up.values, camera->focus.cur[1], &camera->target_pos.values[0]);
add_target_eye_origin:
    target_eye_y_snapshot = camera->eye_pos.y;
    target_eye_z_snapshot = camera->eye_pos.z;
    {
        sint32 *target_x_ptr = &camera->target_pos.values[0];
        sint32 target_x = (*target_x_ptr);
        *target_x_ptr = target_x + camera->eye_pos.x;
    }
    target_z = camera->target_pos.z + target_eye_z_snapshot;
    {
        sint32 *target_y_ptr = &camera->target_pos.values[1];
        sint32 target_y = (*target_y_ptr);
        *target_y_ptr = target_y + target_eye_y_snapshot;
    }
    camera->target_pos.z = target_z;
update_camera_route:
    mode_after_position = camera->mode;
    {
        uint32 *camera_flags_ptr = &camera->flags;
        uint32 camera_flags = (*camera_flags_ptr);
        *camera_flags_ptr = camera_flags & 0xFFFFFFF9;
    }
    if (mode_after_position != 6)
        camera_aim_step(camera);
    road_update_actor(&camera->spatial, &camera->descriptor, &camera->actor_flags, NULL, 1);
    refresh_route_flags(camera);
    if ((((sint32)camera->flags) & 0x80000) != 0)
    {
        surface_probe_height = 0x20000;
        if ((((sint32)camera->actor_flags) >> 8 & 1) == 0)
            surface_probe_height = (random_next() & 0x1FFFF) + 0x20000;
        align_to_surface = 0;
        if ((((sint32)camera->actor_flags) >> 8 & 1) != 0)
            align_to_surface = camera->spatial.surface_contact.state.flags & 1;
        probe_count = 0;
        if (camera->spatial.route.state.lateral <= 0)
            lateral_probe = camera->spatial.surface_contact.state.sides[0].width;
        else
            lateral_probe = camera->spatial.surface_contact.state.sides[1].width;
        negative_probe_height = -surface_probe_height;
        while (1)
        {
            XASSERT(camera->spatial.route.state.piece_ref);

            if (align_to_surface)
            {
                piece_tangent_x_offset = ((sint32)fixed_mul(16 * camera->spatial.route.state.piece_ref->tangent[0], camera->spatial.route.state.progress));
                piece = camera->spatial.route.state.piece_ref;
                camera->spatial.position.x = piece->origin.x + piece_tangent_x_offset;
                piece_tangent_z_offset = ((sint32)fixed_mul(16 * piece->tangent[2], camera->spatial.route.state.progress));
                piece = camera->spatial.route.state.piece_ref;
                camera->spatial.position.z = piece->origin.z + piece_tangent_z_offset;
                camera->spatial.route.state.lateral = lateral_probe;
                piece_normal_x_offset = ((sint32)fixed_mul(16 * piece->normal[0], lateral_probe));
                piece = camera->spatial.route.state.piece_ref;
                {
                    sint32 *position_x_ptr = &camera->spatial.position.values[0];
                    sint32 position_x = *position_x_ptr;
                    *position_x_ptr = (uint32)position_x + piece_normal_x_offset;
                }
                {
                    sint32 *position_z_component_ptr = &camera->spatial.position.values[2];
                    sint32 position_z_component = *position_z_component_ptr;
                    *position_z_component_ptr = (uint32)position_z_component + ((sint32)fixed_mul(16 * piece->normal[2], camera->spatial.route.state.lateral));
                }
            }
            piece_relative_x = camera->spatial.position.x - camera->spatial.route.state.piece_ref->origin.x;
            camera_position.x = piece_relative_x;
            negative_piece_origin_y = -camera->spatial.route.state.piece_ref->origin.y;
            camera_position.y = negative_piece_origin_y;
            piece_relative_z = camera->spatial.position.z - camera->spatial.route.state.piece_ref->origin.z;
            camera_position.z = piece_relative_z;
            piece = camera->spatial.route.state.piece_ref;
            clamped_side_y = 16 * piece->side_axis[1];
            if (16 * piece->side_axis[1] >= -6552)
                clamped_side_y = -6553;
            projected_surface_distance = (sint32)(((piece_relative_z * (sint64)(16 * piece->side_axis[2])) >> 16) + ((negative_piece_origin_y * (sint64)(16 * piece->side_axis[1])) >> 16) + ((piece_relative_x * (sint64)(16 * piece->side_axis[0])) >> 16));
            if (projected_surface_distance <= 0)
            {
                negative_surface_divisor = clamped_side_y;
                if (clamped_side_y <= 0)
                {
                    projected_surface_distance = -projected_surface_distance;
                    positive_surface_divisor = -clamped_side_y;
                positive_surface_ratio:
                    surface_height = negative_probe_height - ((sint32)fixed_unsigned_ratio(projected_surface_distance, positive_surface_divisor));
                    goto publish_surface_height;
                }
                projected_surface_distance = -projected_surface_distance;
            }
            else
            {
                positive_surface_divisor = clamped_side_y;
                if (clamped_side_y > 0)
                    goto positive_surface_ratio;
                negative_surface_divisor = -clamped_side_y;
            }
            surface_height = negative_probe_height + ((sint32)fixed_unsigned_ratio(projected_surface_distance, negative_surface_divisor));
        publish_surface_height:
            camera->spatial.position.y = surface_height;
            road_update_actor(&camera->spatial, &camera->descriptor, &camera->actor_flags, NULL, 1);
            refresh_route_flags(camera);
            if ((((sint32)camera->spatial.surface_contact.state.flags) & 1) != 0)
            {
                probe_result = scene_query_surface_contact(&camera->spatial, camera->view_distance, NULL, camera_position.values, camera_normal, camera->spatial.collision.surface_result);
                camera->spatial.collision.surface_result = probe_result;
            }
            else
            {
                probe_result = 0;
                if (camera->spatial.surface_contact.state.first_surface_ref)
                    camera->spatial.collision.material = ((uint8)camera->spatial.surface_contact.state.band.material);
                else
                    camera->spatial.collision.material = (uint8)1;
                camera->spatial.collision.surface_result = 0;
            }
            if (probe_result < 0 && !camera->spatial.speed)
            {
                camera->spatial.speed = 117188;
                vector3_scale_short(117188, &camera->spatial.direction.values[0], &camera->spatial.movement.values[0]);
            }
            lateral_step = 0x10000;
            if (lateral_probe > 0)
                lateral_step = -65536;
            lateral_probe += lateral_step;
            align_to_surface = 1;
            ++probe_count;
            if (probe_result >= 0 || probe_count >= 10)
            {
                camera_aim_step(camera);
                {
                    uint32 *camera_flags_ptr = &camera->flags;
                    uint32 camera_flags = (*camera_flags_ptr);
                    *camera_flags_ptr = camera_flags & ~0x80000;
                }
                break;
            }
        }
    }
    updated_camera_flags = camera->flags & 0xFFFFBFFF;
    camera->flags = updated_camera_flags;
    return updated_camera_flags;
}

static void load_path_point(CAMERA_PATH *path, unsigned slot, int secondary, sint32 kind, sint32 point_idx, unsigned shift)
{
    const CAMERA_SCENE_POINT *point = scene_point(kind, point_idx, 0);
    sint32(*coordinates)[CAMERA_PATH_KEY_CAPACITY] = secondary ? path->tangents : path->keys;
    sint32(*tangents)[CAMERA_PATH_KEY_CAPACITY] = coordinates + 3;
    unsigned i;

    for (i = 0; i < 3; ++i)
    {
        coordinates[i][slot] = (uint32)point->axes[i] << shift;
    }
    if ((uint32)kind < 2)
    {
        const CAMERA_SCENE_POINT *tangent = scene_point(kind, point_idx, 1);
        for (i = 0; i < 3; ++i)
        {
            tangents[i][slot] = tangent->axes[i] * 256;
        }
    }
    else
    {
        for (i = 3; i > 0; --i)
        {
            tangents[i - 1][slot] = 0;
        }
    }
}

static void clear_secondary_path(CAMERA_PATH *path, unsigned slot)
{
    unsigned i;
    for (i = 6; i > 0; --i)
    {
        path->tangents[i - 1][slot] = 0;
    }
}

static void mirror_path(CAMERA_PATH *path)
{
    sint32 count = path->key_count;
    sint32 source = 0;
    uint32 destination;
    FUNCTION_MARKER(0x800852E8, "RASHCDG.BIN");
    if (!count)
        return;
    while (source < count)
    {
        if (path->keys[0][source] > 0)
            return;
        ++source;
    }
    source = count - 1;
    if (path->keys[0][source] == 0)
    {
        path->tangents[2][source] = 0;
        path->tangents[1][source] = 0;
        --source;
    }
    destination = count;
    while (source >= 0 && destination < CAMERA_PATH_KEY_CAPACITY)
    {
        path->keys[0][destination] = 0u - path->keys[0][source];
        path->keys[1][destination] = path->keys[1][source];
        path->tangents[1][destination] = 0u - path->tangents[1][source];
        path->keys[2][destination] = path->keys[2][source];
        path->tangents[2][destination] = 0u - path->tangents[2][source];
        ++destination;
        --source;
    }
    path->key_count = destination;
}

static uint32 load_scene(CAMERA *camera, const CAMERA_SCENE *scene, unsigned cue)
{
    CAMERA_PATH *path = &camera->path;
    sint32 mode, kind;
    unsigned cursor, slot = 0, point_capacity;
    unsigned i;
    FUNCTION_MARKER(0x800853E4, "RASHCDG.BIN");
    camera->flags |= 6;
    mode = scene_cue_byte(scene, cue + 1);
    cursor = cue + 2;
    if (mode < 0)
        return 1;
    if (mode > 3)
        return 14;
    hd_camera_history_reset(camera);
    if (mode == 3)
    {
        camera->mode = 14;
        load_path_point(path, 0, 0, scene_cue_byte(scene, cursor), scene_cue_byte(scene, cursor + 1), 8);
        path->key_count = 2;
        return 2;
    }
    /* Relative paths reserve one slot for the closing point */
    point_capacity = mode == 2 ? CAMERA_PATH_KEY_CAPACITY - 1 : CAMERA_PATH_KEY_CAPACITY;
    kind = scene_cue_byte(scene, cursor);
    if (kind == 0 || kind == 2)
    {
        load_path_point(path, 0, 0, kind, scene_cue_byte(scene, cursor + 1), mode == 2 ? 16 : 8);
        if (mode == 1)
            slot = 1;
        cursor += 2;
    }
    else if (mode != 2)
    {
        camera->flags &= ~4;
        if (mode == 1 && kind == 4)
        {
            camera->blend_duration = (uint32)scene_cue_byte(scene, cursor + 1) << 16;
            cursor += 2;
        }
    }
    kind = scene_cue_byte(scene, cursor);
    if (kind == 1 || kind == 3)
    {
        load_path_point(path, slot, 1, kind, scene_cue_byte(scene, cursor + 1), 8);
        cursor += 2;
    }
    else
        clear_secondary_path(path, 0);
    if (mode == 1)
    {
        sint32 tail;
        while (slot < point_capacity && (scene_cue_byte(scene, cursor) == 0 || scene_cue_byte(scene, cursor) == 2))
        {
            load_path_point(path, slot, 0, scene_cue_byte(scene, cursor), scene_cue_byte(scene, cursor + 1), 8);
            cursor += 2;
            ++slot;
        }
        kind = scene_cue_byte(scene, cursor);
        tail = (sint32)slot - 1;
        if ((kind == 1 || kind == 3) && slot < point_capacity)
        {
            ++tail;
            load_path_point(path, tail, 1, kind, scene_cue_byte(scene, cursor + 1), 8);
            cursor += 2;
            kind = scene_cue_byte(scene, cursor);
            if (kind == 0 || kind == 2)
                load_path_point(path, tail, 0, kind, scene_cue_byte(scene, cursor + 1), 8);
            else
                --tail;
        }
        else
        {
            if (tail >= 0)
                clear_secondary_path(path, tail);
            if (kind == 4)
                camera->blend_duration = (uint32)scene_cue_byte(scene, cursor + 1) << 16;
        }
        path->key_count = tail + 1;
        mirror_path(path);
        camera->mode = 12;
        return 12;
    }
    if (scene_cue_byte(scene, cursor) == 5)
    {
        path->durations[0] = (uint32)scene_cue_byte(scene, cursor + 1) << 16;
        cursor += 2;
    }
    else
        path->durations[0] = 0;
    while (slot + 1 < point_capacity && (scene_cue_byte(scene, cursor) == 0 || scene_cue_byte(scene, cursor) == 2))
    {
        ++slot;
        load_path_point(path, slot, 0, scene_cue_byte(scene, cursor), scene_cue_byte(scene, cursor + 1), mode == 2 ? 16 : 8);
        if (mode == 2)
        {
            for (i = 0; i < 3; ++i)
            {
                path->keys[i][slot] -= (uint32)path->keys[i][0];
            }
        }
        cursor += 2;
        if (scene_cue_byte(scene, cursor) == 5)
        {
            path->durations[slot] = (uint32)scene_cue_byte(scene, cursor + 1) << 16;
            cursor += 2;
        }
    }
    if (mode == 2)
    {
        path->key_count = slot + 1;
        for (i = 0; i < 3; ++i)
        {
            path->keys[i][path->key_count] = path->keys[i][0];
        }
        path->keys[2][0] = 0;
        path->keys[1][0] = 0;
        path->keys[0][0] = 0;
        camera->mode = 13;
        return 13;
    }
    if (slot + 1 < point_capacity && scene_cue_byte(scene, cursor - 2) == 5)
    {
        ++slot;
        kind = scene_cue_byte(scene, cursor);
        if (kind == 1 || kind == 3)
        {
            load_path_point(path, slot, 1, kind, scene_cue_byte(scene, cursor + 1), 8);
            cursor += 2;
        }
        else
            clear_secondary_path(path, slot);
        kind = scene_cue_byte(scene, cursor);
        if (kind == 0 || kind == 2)
            load_path_point(path, slot, 0, kind, scene_cue_byte(scene, cursor + 1), 8);
        else
        {
            const CAMERA_CONFIG *defaults = &camera_configs[camera->sel_mode];
            path->keys[4][slot] = 0;
            path->keys[3][slot] = 0;
            path->keys[0][slot] = 0;
            path->keys[1][slot] = defaults->height[0];
            path->keys[2][slot] = defaults->distance[0];
            path->keys[5][slot] = defaults->focus_distance[0];
        }
    }
    path->key_count = slot + 1;
    camera->mode = 11;
    return 11;
}

void camera_aim_step(CAMERA *camera)
{
    const sint32 *position = camera->spatial.position.values;
    const RIDER_ACTOR *rider = camera->tracked.kind == CAMERA_TARGET_RIDER ? camera->tracked.actor.rider : NULL;
    const RIDER_BODY_STATE *body = rider ? rider->motion.body : NULL;
    uint32 dx, dy, dz, sum, horizontal, other_pitch, pitch, yaw;
    uint32 previous;
    uint32 difference;
    sint32 sign;
    uint16 angles[3];
    FUNCTION_MARKER(0x80086E1C, "RASHCDG.BIN");
    if (!camera->director.active && camera->flags & 0x4000 && body)
    {
        const sint32 *rider_position = rider->motion.spatial.position.values;
        const sint32 *body_position = body->spatial.position.values;
        dx = position[0] - (uint32)rider_position[0];
        dy = position[1] - (uint32)rider_position[1];
        dz = position[2] - (uint32)rider_position[2];
        sum = (uint32)fixed_mul(dx, dx);
        sum += (uint32)fixed_mul(dz, dz);
        horizontal = fixed_sqrt12(sum);
        other_pitch = fixed_atan2_angle(dy, horizontal << 2);
        dx = position[0] - (uint32)body_position[0];
        dy = position[1] - (uint32)body_position[1];
        dz = position[2] - (uint32)body_position[2];
        camera->aim.yaw = fixed_atan2_angle(0 - dx, 0 - dz);
        sum = (uint32)fixed_mul(dx, dx);
        sum += (uint32)fixed_mul(dz, dz);
        horizontal = fixed_sqrt12(sum);
        pitch = fixed_atan2_angle(dy, horizontal << 2);
        if (!(body->flags & 0x80000))
        {
            camera->aim.pitch = (sint32)(pitch + other_pitch) / 2;
        }
        camera->flags |= 0x1000;
    }
    else
    {
        dx = position[0] - camera->target_pos.x;
        dy = position[1] - camera->target_pos.y;
        dz = position[2] - camera->target_pos.z;
        yaw = fixed_atan2_angle(0 - dx, 0 - dz);
        sum = (uint32)fixed_mul(dx, dx);
        sum += (uint32)fixed_mul(dz, dz);
        horizontal = fixed_sqrt12(sum);
        pitch = fixed_atan2_angle(dy, horizontal << 2);
        if (camera->flags & 0x1000)
        {
            previous = camera->aim.pitch;
            difference = pitch - previous;
            if ((sint32)difference >= 2049)
                camera->aim.pitch = previous + 4096;
            else if ((sint32)difference < -2048)
                camera->aim.pitch = previous - 4096;
            previous = camera->aim.pitch;
            difference = pitch - previous;
            sign = (sint32)difference >> 31;
            if ((sint32)(difference + sign ^ sign) < 3)
            {
                camera->aim.pitch = pitch;
                camera->flags &= 0xFFFFEFFF;
            }
            else
            {
                camera->aim.pitch = (sint32)(3 * previous + pitch) / 4;
            }
        }
        else
            camera->aim.pitch = pitch;
        if (camera->flags & 0x2000)
        {
            previous = camera->aim.yaw;
            difference = yaw - previous;
            if ((sint32)difference >= 2049)
                camera->aim.yaw = previous + 4096;
            else if ((sint32)difference < -2048)
                camera->aim.yaw = previous - 4096;
            previous = camera->aim.yaw;
            difference = yaw - previous;
            sign = (sint32)difference >> 31;
            if ((sint32)(difference + sign ^ sign) < 23)
            {
                camera->aim.yaw = yaw;
                camera->flags &= 0xFFFFDFFF;
            }
            else if (camera->flags & 8)
            {
                camera->aim.yaw = (sint32)(3 * previous + yaw) / 4;
            }
            else
            {
                camera->aim.yaw = (sint32)(previous + yaw) / 2;
            }
        }
        else
            camera->aim.yaw = yaw;
    }
    angles[0] = (uint16) - ((uint16)camera->aim.pitch);
    angles[2] = 0;
    angles[1] = (uint16) - ((uint16)camera->aim.yaw);
    SVECTOR sdk_angles = {(sint16)angles[0], (sint16)angles[1], (sint16)angles[2], 0};
    MATRIX sdk_matrix;
    gte_rot_matrix_scalar(&sdk_angles, &sdk_matrix);
    memcpy(camera->spatial.world_basis.values, sdk_matrix.m, sizeof(sdk_matrix.m));
}

static uint32 initialize_tracking(CAMERA *camera, RIDER_ACTOR *source, uint32 kind, uint32 mode, uint32 option)
{
    const ACTOR_SPATIAL *spatial = &source->motion.spatial;
    FUNCTION_MARKER(0x8002F308, "SLUS_010.53");
    hd_camera_history_reset(camera);
    camera_track_rider(camera, source);
    camera->actor_flags = 0;
    camera->view_distance[0] = 0;
    camera->view_distance[1] = 0;
    camera->spatial.collision.half_width = 0x18000;
    camera->spatial.collision.half_length = 0x2000;
    camera->spatial.participation_flags.word = camera->spatial.participation_flags.word & ~0xffff | 1;
    camera->flags = 256;
    camera->descriptor.state.tag = (uint16)kind;
    camera->sel_mode = mode;
    camera->mode = mode;
    camera->descriptor.state.geometry_kind = 0;
    camera->spatial.collision.height = 0x1cccc;
    camera->yaw_sample_ticks = 0;
    camera->effect_flags = 0;
    camera->focus.cur[0] = 0;
    camera->blend_phase = 0;
    camera->yaw_response = 0;
    camera->pitch_rate = 0;
    camera->blend_duration = 0x10000;
    if (option)
    {
        camera->director.active = 1;
        camera->effect_flags |= 64;
    }
    else
    {
        int special = (source->descriptor->flags & 32u) != 0 || (cur_session->race_mode & 1u) != 0;
        camera->director.active = special;
        if (special)
        {
            camera->mode = 7;
            camera->flags &= ~256;
        }
        else
            camera->flags |= 6;
    }
    camera->spatial.route = spatial->route;
    camera->spatial.road_position = spatial->road_position;
    road_sync_intersection(&camera->spatial, &camera->descriptor, 0, &source->motion.spatial.intersection);
    camera->spatial.road_selection.state.side_ref = spatial->road_selection.state.side_ref;
    camera->spatial.road_selection.state.record_ref = spatial->road_selection.state.record_ref;
    camera->spatial.surface_contact = spatial->surface_contact;
    camera->spatial.position.x = spatial->collision.origin.x;
    camera->spatial.position.y = spatial->collision.origin.y;
    camera->distance_motion.velocity = 0;
    camera->height_motion.velocity = 0;
    camera->distance_motion.offset = 0;
    camera->height_motion.offset = 0;
    camera->spatial.position.z = spatial->collision.origin.z;
    return spatial->collision.origin.z;
}

static uint32 height_step(CAMERA *camera, sint32 delta, sint32 target)
{
    const CAMERA_CONFIG *cfg = &camera_configs[camera->mode];
    sint32 force;
    sint32 velocity;
    uint32 flags;

    FUNCTION_MARKER(0x80086B1C, "RASHCDG.BIN");
    force = -(sint32)fixed_mul(cfg->height_response.spring, target) - (sint32)fixed_mul(camera->height_motion.velocity, cfg->height_response.damping);
    camera->height_motion.accel = force;
    velocity = ((sint32)camera->height_motion.velocity) + (sint32)fixed_mul(force, delta);
    camera->height_motion.velocity = velocity;
    camera->height_motion.offset = camera->height_motion.offset + (uint32)fixed_mul(velocity, delta);
    flags = camera->flags;
    flags = (force < 0 ? -force : force) < 656 ? flags | 0x00800000 : flags & 0xFF7FFFFF;
    camera->flags = flags;
    return flags;
}

static uint32 blend_step(CAMERA *camera, sint32 delta)
{
    uint32 flags, elapsed, duration, phase;
    HERMITE_WEIGHTS weights;
    uint32 orbit_start[3], focus_start[3], orbit_delta[3], focus_delta[3];
    uint32 adjustment;
    uint32 index;
    FUNCTION_MARKER(0x8008676C, "RASHCDG.BIN");
    if (camera->flags & 0x10)
    {
        orbit_start[0] = camera->orbit.cur[0];
        orbit_start[1] = camera->orbit.cur[1];
        orbit_start[2] = camera->orbit.cur[2];
        focus_start[0] = camera->focus.cur[0];
        focus_start[1] = camera->focus.cur[1];
        focus_start[2] = camera->focus.cur[2];
        camera->orbit.start[0] = orbit_start[0];
        camera->orbit.start[1] = orbit_start[1];
        camera->orbit.start[2] = orbit_start[2];
        camera->focus.start[0] = focus_start[0];
        camera->focus.start[1] = focus_start[1];
        camera->focus.start[2] = focus_start[2];
        if (camera->flags & 0x40 && (sint32)(orbit_start[2] ^ camera->orbit.target[2]) < 0)
        {
            camera->orbit.start[2] = 0 - orbit_start[2];
            camera->orbit.start[0] = orbit_start[0] + ((sint32)orbit_start[0] > 0 ? 0xFFFCDBC1 : 205887);
        }
        camera->blend_ticks = 0;
        camera->flags &= 0xFFFFFFEF;
    }
    elapsed = camera->blend_ticks;
    duration = camera->blend_duration;
    elapsed += delta;
    camera->blend_ticks = elapsed;
    if ((sint32)elapsed >= (sint32)duration)
    {
        orbit_start[0] = camera->orbit.target[0];
        orbit_start[1] = camera->orbit.target[1];
        orbit_start[2] = camera->orbit.target[2];
        focus_start[0] = camera->focus.target[0];
        focus_start[1] = camera->focus.target[1];
        focus_start[2] = camera->focus.target[2];
        camera->orbit.cur[0] = orbit_start[0];
        camera->orbit.cur[1] = orbit_start[1];
        camera->orbit.cur[2] = orbit_start[2];
        camera->focus.cur[0] = focus_start[0];
        camera->focus.cur[1] = focus_start[1];
        camera->focus.cur[2] = focus_start[2];
        camera->flags &= 0xFFFFFFF7;
        flags = camera->effect_flags & 0xFFFFFC7F;
        camera->effect_flags = flags;
        return flags;
    }
    if ((sint32)elapsed > 0)
        phase = (sint32)duration > 0 ? fixed_unsigned_ratio(elapsed, duration) : 0 - fixed_unsigned_ratio(elapsed, 0 - duration);
    else
        phase = (sint32)duration > 0 ? 0 - fixed_unsigned_ratio(0 - elapsed, duration) : fixed_unsigned_ratio(0 - elapsed, 0 - duration);
    curve_hermite_weights(phase, &weights);
    for (index = 0; index < 3; ++index)
    {
        orbit_delta[index] = (sint64)camera->orbit.target[index] - camera->orbit.start[index];
        focus_delta[index] = (sint64)camera->focus.target[index] - camera->focus.start[index];
    }
    if (camera->flags & 0x40)
    {
        adjustment = 0;
        if (camera->effect_flags & 0x100)
        {
            if ((sint32)orbit_delta[0] < 0)
                adjustment = 411774;
        }
        else if (camera->effect_flags & 0x200)
        {
            if ((sint32)orbit_delta[0] > 0)
                adjustment = 0 - (uint32)411774;
        }
        else if ((sint32)orbit_delta[0] > 205887)
            adjustment = 0 - (uint32)411774;
        else if ((sint32)orbit_delta[0] < -205887)
            adjustment = 411774;
        orbit_delta[0] += adjustment;
    }
    for (index = 0; index < 3; ++index)
    {
        uint32 orbit_component = camera->orbit.target[index] - (((uint32)fixed_mul(orbit_delta[index], weights.start_position)) + ((uint32)fixed_mul(0, weights.end_position)) + ((uint32)fixed_mul(camera->blend_duration, ((uint32)fixed_mul(0, weights.start_tangent)) + ((uint32)fixed_mul(0, weights.end_tangent)))));
        camera->orbit.cur[index] = orbit_component;
        uint32 focus_component = camera->focus.target[index] - (((uint32)fixed_mul(focus_delta[index], weights.start_position)) + ((uint32)fixed_mul(0, weights.end_position)) + ((uint32)fixed_mul(camera->blend_duration, ((uint32)fixed_mul(0, weights.start_tangent)) + ((uint32)fixed_mul(0, weights.end_tangent)))));
        camera->focus.cur[index] = focus_component;
    }
    return 0;
}

static uint32 angle_spring(uint32 *angle_io, sint32 target, sint32 delta, uint32 *angular_velocity_io, sint32 spring, sint32 damping)
{
    sint32 current_angle = (*angle_io);
    sint32 angle_error = target - current_angle;
    sint32 wrap_adjustment = angle_error < -2048 ? -4096 : 0;
    sint32 angular_velocity;
    uint32 angle_step;

    FUNCTION_MARKER(0x80086D54, "RASHCDG.BIN");
    if (angle_error >= 2049)
        wrap_adjustment += 4096;
    current_angle += wrap_adjustment;
    *angle_io = current_angle;
    angle_error = target - current_angle;
    angular_velocity = (*angular_velocity_io);
    angular_velocity += (sint32)fixed_mul(spring, (uint32)angle_error << 16) - (sint32)fixed_mul(damping, angular_velocity);
    *angular_velocity_io = angular_velocity;
    angle_step = (sint32)fixed_mul(angular_velocity, delta) >> 16;
    *angle_io += angle_step;
    return angle_step;
}

static sint32 contact_speed_ratio(sint32 numerator, sint32 denominator)
{
    uint32 ratio = fixed_unsigned_ratio((numerator < 0 ? 0 - (uint32)numerator : (uint32)numerator), (denominator < 0 ? 0 - (uint32)denominator : (uint32)denominator));

    return ((numerator > 0 != denominator > 0) ? 0 - ratio : ratio);
}

uint32 camera_update_contact_motion(CAMERA *camera, uint32 mode)
{
    XASSERT(camera);

    ACTOR_SPATIAL *spatial = &camera->spatial;
    sint32 time_step = collision_state.time_step;
    const RIDER_BODY_STATE *linked_body = NULL;
    sint32 magnitude;
    sint16 *direction;
    uint16 y;
    uint16 z;
    FUNCTION_MARKER(0x800A451C, "RASHCDG.BIN");
    if (mode)
    {
        VEC3 vector;
        uint32 squared;
        unsigned axis;
        for (axis = 0; axis < 3; ++axis)
        {
            sint32 position = spatial->position.values[axis];
            sint32 previous = spatial->previous_position.values[axis];
            vector.values[axis] = position - previous;
        }

        squared = vector3_length_sq(vector.values);
        if (((sint32)squared) > 0x3FFEFFFF)
            return 1;
        magnitude = fixed_sqrt12(squared) << 2;
        spatial->speed = contact_speed_ratio(magnitude, time_step);
        if (magnitude < 132)
            return 1;
        direction = spatial->direction.values;
        return vector3_scale_to_short(0x80000000 / (((uint32)magnitude) >> 1), vector.values, direction);
    }
    if (camera->flags & 0x40000)
        return 0x40000;
    if (camera->mode - 13 < 2)
        return 1;
    {
        const RIDER_ACTOR *rider = (camera->tracked.kind == CAMERA_TARGET_RIDER) ? camera->tracked.actor.rider : (NULL);
        if (rider && !(rider->motion.descriptor.state.tag >> 5))
            linked_body = rider->motion.body;
    }
    magnitude = (camera->orbit.cur[2] < 0) ? ((sint32)(0 - ((uint32)camera->orbit.cur[2]))) : camera->orbit.cur[2];
    if (linked_body)
        magnitude = magnitude - ((linked_body->mode >= 3) ? 32768 : 98304u);
    z = (uint16)-camera->basis.axes.forward.z;
    y = (uint16)-camera->basis.axes.forward.y;
    spatial->direction.x = ((uint16)-camera->basis.axes.forward.x);
    spatial->direction.z = z;
    spatial->direction.y = y;
    spatial->speed = contact_speed_ratio(magnitude, time_step);
    return vector3_add_scaled(spatial->position.values, spatial->direction.values, 0u - magnitude, spatial->previous_position.values);
}

uint32 camera_reset_follow(CAMERA *camera)
{
    FUNCTION_MARKER(0x80086AF8, "RASHCDG.BIN");
    const ACTOR_SPATIAL *followed = tracked_spatial(camera);
    uint32 tracked_speed = followed ? (uint32)followed->speed : 0;
    camera->distance_motion.offset = 0;
    camera->height_motion.velocity = 0;
    camera->height_motion.offset = 0;
    camera->height_motion.accel = 0;
    camera->distance_motion.velocity = tracked_speed;
    return tracked_speed;
}
