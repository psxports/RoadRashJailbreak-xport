#ifndef CAMERA_H
#define CAMERA_H

#include <stddef.h>

#include "common.h"
#include "xport.h"
#include "psx.h"
#include "track_map.h"
#include "actors.h"

enum
{
    CAMERA_COUNT = 2,
    CAMERA_CONFIG_COUNT = 4
};

enum
{
    CAMERA_SCENE_COUNT = 20,
    CAMERA_SCENE_CUE_BYTES = 23,
    CAMERA_SCENE_POINT_KINDS = 4,
    CAMERA_SCENE_POINT_COUNT = 50,
    CAMERA_SCENE_PAYLOAD_BYTES = 4 + CAMERA_SCENE_COUNT * (3 + CAMERA_SCENE_CUE_BYTES) + 2 * CAMERA_SCENE_POINT_KINDS + 6 * CAMERA_SCENE_POINT_COUNT
};

typedef struct CAMERA_SCENE
{
    uint16 marker;
    uint8 cue_count;
    uint8 cues[CAMERA_SCENE_CUE_BYTES];
} CAMERA_SCENE;

typedef struct CAMERA_SCENE_POINT
{
    sint16 axes[3];
} CAMERA_SCENE_POINT;

typedef struct CAMERA_SCENE_DATA
{
    sint32 scene_count;
    CAMERA_SCENE scenes[CAMERA_SCENE_COUNT];
    sint16 point_bases[CAMERA_SCENE_POINT_KINDS];
    CAMERA_SCENE_POINT points[CAMERA_SCENE_POINT_COUNT];
} CAMERA_SCENE_DATA;

typedef char camera_scene_file_layout[(sizeof(CAMERA_SCENE) == 26 && offsetof(CAMERA_SCENE, cue_count) == 2 && offsetof(CAMERA_SCENE, cues) == 3 && sizeof(CAMERA_SCENE_POINT) == 6 && offsetof(CAMERA_SCENE_DATA, scenes) == 4 && offsetof(CAMERA_SCENE_DATA, point_bases) == 524 && offsetof(CAMERA_SCENE_DATA, points) == 532 && sizeof(CAMERA_SCENE_DATA) == CAMERA_SCENE_PAYLOAD_BYTES) ? 1 : -1];

typedef struct CAMERA_RESPONSE
{
    uint32 spring, damping;
} CAMERA_RESPONSE;

typedef struct CAMERA_CONFIG
{
    uint32 angle_response;
    uint32 distance[2], height[2], focus_distance[2];
    CAMERA_RESPONSE distance_response[2], height_response;
    uint32 shake_scale;
} CAMERA_CONFIG;

typedef struct CAMERA_BLEND
{
    /* Current, target and initial camera interpolation channels */
    sint32 cur[3], target[3], start[3];
} CAMERA_BLEND;

typedef struct CAMERA_MOTION
{
    uint32 accel, velocity, offset;
} CAMERA_MOTION;

enum
{
    CAMERA_PATH_COMPONENTS = 6,
    CAMERA_PATH_KEY_CAPACITY = 6
};

typedef struct CAMERA_PATH
{
    uint32 segment, key_count;

    /* Path timing and follow interpolation reuse the same storage */
    union
    {
        sint32 durations[CAMERA_PATH_KEY_CAPACITY];
        VEC3 follow_start_pos;
    };

    /* Three orbit components followed by three focus components */
    sint32 keys[CAMERA_PATH_COMPONENTS][CAMERA_PATH_KEY_CAPACITY];
    sint32 tangents[CAMERA_PATH_COMPONENTS][CAMERA_PATH_KEY_CAPACITY];
} CAMERA_PATH;

typedef char CAMERA_PATH_LAYOUT_CHECK[(offsetof(CAMERA_PATH, durations) == offsetof(CAMERA_PATH, follow_start_pos) && offsetof(CAMERA_PATH, keys) == 2 * sizeof(uint32) + CAMERA_PATH_KEY_CAPACITY * sizeof(sint32) && sizeof(CAMERA_PATH) == (2 + CAMERA_PATH_KEY_CAPACITY + 2 * CAMERA_PATH_COMPONENTS * CAMERA_PATH_KEY_CAPACITY) * sizeof(sint32)) ? 1 : -1];

typedef struct CAMERA_DIRECTOR_TARGET
{
    const sint32 *position;
    const uint32 *participation;
} CAMERA_DIRECTOR_TARGET;

typedef struct CAMERA_DIRECTOR
{
    uint32 active, scene_idx, cue_idx, cue_span;
    /* Shared playhead/duration cells retain their original mode-specific uses */
    uint32 play_ticks, duration;
    CAMERA_DIRECTOR_TARGET target;
} CAMERA_DIRECTOR;

typedef struct CAMERA_AIM
{
    uint32 yaw, pitch;
} CAMERA_AIM;

typedef struct CAMERA_FOLLOW
{
    uint32 scale, distance, limit;
} CAMERA_FOLLOW;

typedef struct CAMERA_CONTACT
{
    uint32 height_target, entry_yaw;
    struct ROAD_ZONE *surface_ref;
} CAMERA_CONTACT;

struct RIDER_ACTOR;
struct RIDER_BODY_STATE;

typedef enum CAMERA_TARGET_KIND
{
    CAMERA_TARGET_NONE,
    CAMERA_TARGET_RIDER,
    CAMERA_TARGET_BODY
} CAMERA_TARGET_KIND;

typedef struct CAMERA_TARGET
{
    CAMERA_TARGET_KIND kind;

    union
    {
        struct RIDER_ACTOR *rider;
        struct RIDER_BODY_STATE *body;
    } actor;
} CAMERA_TARGET;

typedef union CAMERA_BASIS
{
    struct
    {
        ACTOR_DIRECTION side, up, forward;
    } axes;

    sint16 coefficients[9];

    /* Contact flags overlap side Z; packed replies retain up X */
    struct
    {
        uint32 side_xy;
        uint16 flags, up_x;
    } contact;
} CAMERA_BASIS;

typedef char camera_basis_extent[sizeof(CAMERA_BASIS) == 20 ? 1 : -1];
typedef char camera_basis_coefficients[sizeof(((CAMERA_BASIS *)0)->coefficients) == 18 ? 1 : -1];
typedef char camera_basis_contact_lanes[offsetof(CAMERA_BASIS, contact.flags) == 4 && offsetof(CAMERA_BASIS, contact.up_x) == 6 ? 1 : -1];
typedef char camera_basis_axes[offsetof(CAMERA_BASIS, axes.up) == 6 && offsetof(CAMERA_BASIS, axes.forward) == 12 ? 1 : -1];

typedef struct CAMERA
{
    ACTOR_DESCRIPTOR descriptor;
    uint32 actor_flags;
    uint32 view_distance[2];
    ACTOR_SPATIAL spatial;
    uint32 mode, sel_mode;
    uint32 flags, effect_flags;
    VEC3 target_pos;
    CAMERA_TARGET tracked;
    VEC3 eye_pos;
    uint32 blend_phase;
    CAMERA_BASIS basis;
    uint32 yaw, pitch, pitch_rate, yaw_response;
    uint32 yaw_sample_ticks;
    CAMERA_BLEND orbit, focus;
    uint32 blend_ticks, mode_ticks, blend_duration;
    CAMERA_MOTION height_motion, distance_motion;
    CAMERA_DIRECTOR director;
    CAMERA_PATH path;
    CAMERA_AIM aim;
    CAMERA_FOLLOW follow;
    CAMERA_CONTACT contact;
} CAMERA;

typedef char camera_basis_native_alignment[offsetof(CAMERA, basis) % 4 == 0 ? 1 : -1];
typedef char camera_basis_successor[offsetof(CAMERA, yaw) - offsetof(CAMERA, basis) == 20 ? 1 : -1];

extern CAMERA cameras[CAMERA_COUNT];
extern CAMERA_CONFIG camera_configs[CAMERA_CONFIG_COUNT];
extern CAMERA_SCENE_DATA camera_scene_data;
void camera_scene_load(const uint8 *scene_bytes, uintptr byte_count);

void camera_track_rider(CAMERA *camera, struct RIDER_ACTOR *rider);

void camera_director_set_actor(CAMERA *camera, const ACTOR_SPATIAL *spatial);

uint32 camera_request_mode(CAMERA *camera, uint32 requested);
/* Packed word view shared by native basis and contact consumers */
uint32 camera_resolve_contact(CAMERA *camera);

uint32 camera_init_race(void);

uint32 camera_surface_flags(uint32 *state_flags);
uint32 camera_update(struct CAMERA *camera, sint32 delta);
void camera_aim_step(struct CAMERA *camera);

uint32 camera_update_contact_motion(CAMERA *camera, uint32 mode);

uint32 camera_reset_follow(CAMERA *camera);

#endif
