#ifndef ANIMATION_H
#define ANIMATION_H

#include "xport.h"
#include "common.h"

struct MODEL_BINDING;

enum
{
    ANIMATION_ACTION_RECORDS = 225,
    ANIMATION_ACTION_CTOR_ALIAS = 223
};

typedef struct ANIMATION_ACTION
{
    uint16 clip_idx, kind;
    uint8 group;
    /* Reserved record223 also owns the original empty-constructor guard */
    uint32 next_mask;
} ANIMATION_ACTION;

void animation_actions_init_guard(void);
void animation_actions_reset(void);
const ANIMATION_ACTION *animation_action_at(uint32 idx);
uint16 animation_action_kind(uint32 idx);

uint32 actor_next_action(struct MODEL_BINDING *binding, uint32 *flags_out);

uint32 actor_publish_action(uint32 action_id, struct MODEL_BINDING *binding, uint32 flags);
uint32 actor_finish_prev_action(uint32 type, struct MODEL_BINDING *binding, uint32 flags);
uint32 actor_play_action(uint32 action_id, struct MODEL_BINDING *binding, uint32 flags);

struct ANIMATION_INSTANCE;

typedef union ANIMATION_TRANSLATION
{
    struct
    {
        sint16 x, y, z;
    };

    sint16 v[3];
} ANIMATION_TRANSLATION;

enum
{
    ANIMATION_POSE_JOINTS = 17
};

enum
{
    ANIMATION_TRANSITION_JOINTS = 20
};

typedef struct ANIMATION_TRANSITION_POSE
{
    uint8 joint_count;
    uint32 period, mask;
    ANIMATION_TRANSLATION translation[2];
    QUAT quats[ANIMATION_TRANSITION_JOINTS][2];
} ANIMATION_TRANSITION_POSE;

typedef struct ANIMATION_POSE_RULES
{
    uint8 mirrored_joint[ANIMATION_POSE_JOINTS];
    uint32 correction_mask;
    ANIMATION_TRANSLATION translation;
    /* Signed Q14 components preserve the original wrapped product */
    QUAT correction[ANIMATION_POSE_JOINTS];
} ANIMATION_POSE_RULES;

extern const ANIMATION_POSE_RULES animation_pose_rules;
struct ANIMATION_COMMAND;

uint32 animation_pose_blend(struct ANIMATION_INSTANCE *actor);
void animation_pose_apply(struct ANIMATION_INSTANCE *actor);
uint32 animation_pose_capture_transition(struct ANIMATION_INSTANCE *instance, const struct ANIMATION_COMMAND *transition_commands, ANIMATION_TRANSITION_POSE *transition_pose);

struct ANIMATION_RESOURCE;

enum
{
    ANIMATION_COMMAND_CAPACITY = 5
};

typedef struct ANIMATION_EVENT
{
    uint32 frame, descriptor;
    const struct ANIMATION_EVENT *next;
} ANIMATION_EVENT;

typedef struct ANIMATION_COMMAND
{
    uint8 clip, kind, flags, frame_period;

    union
    {
        uint16 repeat_code;
        sint16 start_frame;
        sint16 jump_idx;
        sint16 blend_frames;
        uint16 clip_id;
    } arg;

    union
    {
        sint16 end_frame;
        uint16 source_frame;
    } boundary;

    const ANIMATION_EVENT *payload;
} ANIMATION_COMMAND;

enum
{
    ANIMATION_CLIP_CAPACITY = 124
};

typedef struct ANIMATION_CLIP
{
    const uint8 *data, *file_end;
    uint32 size;
    uint8 id, flags, joint_count;
    uint16 frame_count, period;
} ANIMATION_CLIP;

typedef struct ANIMATION_CHANNEL
{
    const uint8 *stream, *file_end;
    uint32 accumulator, remaining;
    uint16 scale;
    uint8 delta, repeat_code, flags, decoded, width, bit;
} ANIMATION_CHANNEL;

typedef struct ANIMATION_CLOCK
{
    uint32 frame, period, remainder, fraction;
} ANIMATION_CLOCK;

typedef struct ANIMATION_INSTANCE
{
    uint32 flags;
    /* Stable model borrow published before instance activation */
    struct MODEL_BINDING *target;
    uint32 command_count;
    const ANIMATION_CLIP *clip;
    ANIMATION_COMMAND commands[ANIMATION_COMMAND_CAPACITY];
    uint32 command_index;
    /* Loop counter; 65535 bypasses the decrement */
    uint32 repeat_count;
    ANIMATION_CLOCK clock;
    uint16 channel_samples[4 * ANIMATION_POSE_JOINTS + 3][2];
    ANIMATION_TRANSITION_POSE transition;
    ANIMATION_CHANNEL channels[4 * ANIMATION_POSE_JOINTS + 3];
    struct ANIMATION_RESOURCE *resource;
    /* Event cursor reloads after each sound callback */
    const ANIMATION_EVENT *event_cursor;
    uint32 joint_mask;
    /* Initialized by clip selection; native stream and pose state share the instance lifetime */
    uint16 cache_frame, cache_channel_count;
    /* Ordinary playback initializes the command and clock history */
    uint32 playback_initialized;
} ANIMATION_INSTANCE;

enum
{
    ANIMATION_RESOURCE_SLOTS = 10,
    ANIMATION_RESOURCE_GROUPS = 7
};

typedef struct ANIMATION_RESOURCE
{
    /* Reserved byte retains the original unobserved clears */
    uint8 reserved, flags;
    uint16 clip_count;
    /* Native reservations preserve original allocation and release order */
    HEAP_BLOCK *clip_table_allocation, *file_reservation;
    /* Owns file bytes; clips and channel streams borrow this lifetime */
    uint8 *file;
    uint32 file_bytes;
    ANIMATION_CLIP clips[ANIMATION_CLIP_CAPACITY];
} ANIMATION_RESOURCE;

typedef struct ANIMATION_POOL
{
    /* Native reservations account for instance and control storage */
    HEAP_BLOCK *instances_allocation, *controls_allocation;
    uint32 active_count, capacity;
    ANIMATION_INSTANCE *instances;
    uint32 instance_count;
    uint32 resource_count, resource_capacity;
    ANIMATION_RESOURCE resources[ANIMATION_RESOURCE_SLOTS];
    ANIMATION_RESOURCE *groups[ANIMATION_RESOURCE_GROUPS];
} ANIMATION_POOL;

typedef struct ANIMATION_EVENT_DATA
{
    /* Native reservation accounts for the DATA payload */
    HEAP_BLOCK *allocation_ref;
    uint32 record_count, table_count;
    ANIMATION_EVENT *records;
    const ANIMATION_EVENT **table;
} ANIMATION_EVENT_DATA;

extern ANIMATION_EVENT_DATA animation_event_data;

extern ANIMATION_POOL animation_pool;
/* Require a member of the stable native resource owner */
uint32 animation_resource_decode(ANIMATION_RESOURCE *entry, uint8 *file, uint32 bytes);

/* Native instance receivers borrow stable pool rows */
uint32 animation_channel_cache_initialize(struct ANIMATION_INSTANCE *instance);
uint32 animation_channel_cache_update(struct ANIMATION_INSTANCE *instance);

uint32 animation_pool_init(ANIMATION_POOL *owner);
void animation_pool_allocate(ANIMATION_POOL *owner, sint32 instance_capacity);
ANIMATION_RESOURCE *animation_resource_require(ANIMATION_RESOURCE *resource);
void animation_events_reset(void);
const ANIMATION_EVENT *animation_event_lookup(uint32 id);
void animation_events_load(void);
const ANIMATION_CLIP *animation_resource_clip(ANIMATION_RESOURCE *resource, uint32 id);
ANIMATION_RESOURCE *animation_resource_load(ANIMATION_POOL *owner, const char *path);

uint32 animation_pool_release(ANIMATION_POOL *owner);
void animation_events_unload(void);
uint32 animation_pool_step(ANIMATION_POOL *pool);
ANIMATION_INSTANCE *animation_instance_allocate(ANIMATION_POOL *pool, struct MODEL_BINDING *target);
uint32 animation_pool_dispatch_events(ANIMATION_POOL *pool);

uint32 animation_instance_suspend(struct ANIMATION_INSTANCE *animation);
uint32 animation_instance_resume(struct ANIMATION_INSTANCE *animation);
uint32 animation_instance_evaluate_pose(struct ANIMATION_INSTANCE *actor);
void animation_instance_step(struct ANIMATION_INSTANCE *actor, uint32 delta);

uint32 animation_instance_pause(struct ANIMATION_INSTANCE *animation);
uint32 animation_instance_set_resource(struct ANIMATION_INSTANCE *instance, struct ANIMATION_RESOURCE *resource);
uint32 animation_instance_can_transition(struct ANIMATION_INSTANCE *instance);
uint32 animation_instance_is_complete(struct ANIMATION_INSTANCE *instance);

const struct ANIMATION_CLIP *animation_instance_select_clip(struct ANIMATION_INSTANCE *instance, uint32 clip_id);
uint32 animation_instance_restart(struct ANIMATION_INSTANCE *instance);
void animation_instance_play_once(struct ANIMATION_INSTANCE *instance, uint32 clip_id, uint32 flags, uint32 frame_period, const ANIMATION_EVENT *payload);
void animation_instance_play_loop(struct ANIMATION_INSTANCE *instance, uint32 clip_id, uint32 flags, uint32 frame_period, const ANIMATION_EVENT *payload);
void animation_instance_play_range(struct ANIMATION_INSTANCE *instance, uint32 clip_id, uint32 flags, uint32 start_frame, uint32 end_frame, uint32 frame_period, const ANIMATION_EVENT *payload);
void animation_instance_queue_transition(struct ANIMATION_INSTANCE *instance, uint32 target_clip_id, uint32 mode, uint32 flags, uint32 play_once_after, uint32 extra, uint32 frame_period, const ANIMATION_EVENT *payload);
void animation_instance_read_root_quat(struct ANIMATION_INSTANCE *actor, QUAT *output);
void animation_instance_write_root_quat(struct ANIMATION_INSTANCE *actor, const QUAT *input);

#endif
