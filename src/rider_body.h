#ifndef RIDER_BODY_H
#define RIDER_BODY_H

#include "common.h"
#include "xport.h"
#include "actors.h"
#include "model.h"

enum
{
    BODY_ACTION_QUEUE_COUNT = 6
};

struct RIDER_ACTOR;
struct PAD_INPUT;

typedef struct RIDER_BODY_ACTION
{
    uint8 event_step, group_idx, queue_step;
    sint8 attachment_slot;
} RIDER_BODY_ACTION;

_Static_assert(sizeof(RIDER_BODY_ACTION) == 4 && offsetof(RIDER_BODY_ACTION, attachment_slot) == 3, "Body action state extent");

/* Existing modes select overlapping recovery quantities */
typedef struct RIDER_BODY_RECOVERY
{
    union
    {
        VEC3 anchor;
        VEC3 pose_offset;
        sint32 drag;
    };

    union
    {
        sint32 start_offset;
        sint32 rate;
    } correction;

    union
    {
        sint32 time_left;
        sint32 target_offset;
    } response;
} RIDER_BODY_RECOVERY;

_Static_assert(sizeof(RIDER_BODY_RECOVERY) == 5 * sizeof(uint32), "Body recovery phase extent");

typedef struct RIDER_BODY_STATE
{
    /* Canonical position, geometry, motion and road state */
    MODEL_BINDING model;
    ACTOR_DESCRIPTOR descriptor;
    /* Borrowed pool instance; cleared by the existing actor lifecycle */
    struct ANIMATION_INSTANCE *animation_instance;
    /* Action id and command marks share a packed word */
    uint32 action_selection;
    uint32 action_selection_ticks;
    ACTOR_SPATIAL spatial;
    uint32 flags, mode;
    /* Borrowed attachment animation instance */
    struct ANIMATION_INSTANCE *attachment_animation;
    uint32 action_ticks, action_base;
    RIDER_BODY_ACTION action;
    uint8 action_flags, event_marks;
    uint8 action_queue[BODY_ACTION_QUEUE_COUNT];
    uint16 transition_count, transitions[3];
    RIDER_BODY_RECOVERY recovery;
    struct RIDER_ACTOR *rider;
    uint16 contact_normal[3];
} RIDER_BODY_STATE;

extern RIDER_BODY_STATE rider_body_states[RIDER_ACTOR_LIMIT];
/* Require a native body owner */
const RIDER_BODY_STATE *rider_body_require(const RIDER_BODY_STATE *body);

void rider_body_reset_all(void);
uint32 rider_body_resolve_launch(RIDER_BODY_STATE *body);

void rider_body_refresh_participation(RIDER_BODY_STATE *body, uint32 force_inactive);

void rider_bodies_step_detached(sint32 delta);

/* Borrow live BODY rows published by the rider constructors */

void rider_body_update_bank_animation(RIDER_BODY_STATE *body_state);
void rider_body_update_pitch_animation(RIDER_BODY_STATE *body_state);
void rider_body_update_steer_animation(RIDER_BODY_STATE *body_state);
uint32 rider_body_begin_recovery(RIDER_BODY_STATE *body_state);
uint32 rider_body_select_combat_response(RIDER_BODY_STATE *attacker_body, const RIDER_BODY_STATE *defender_body, uint32 use_contact_response, uint32 *hit_power_out);
void rider_body_clear_action_tail(RIDER_BODY_STATE *body_state);
uint32 rider_body_can_transfer_item(RIDER_BODY_STATE *body_state, uint8 event);
void rider_body_play_attachment(uint32 type, RIDER_BODY_STATE *body_state, uint32 flags, uint32 speed);
uint32 rider_body_reset_action(RIDER_BODY_STATE *body_state, uint32 inactive);

struct RIDER_BODY_STATE;

uint32 rider_body_prepare_view(struct RIDER_BODY_STATE *body, uint32 player_index);

uint32 rider_body_resolve_surface_impact(struct RIDER_BODY_STATE *body, const sint16 normal[3]);

uint32 rider_body_update(struct RIDER_BODY_STATE *body, sint32 delta);

void rider_update_post_collision(sint32 delta);

uint32 rider_body_process_fight_input(const struct PAD_INPUT *input, struct RIDER_BODY_STATE *body);

void rider_body_update_basis_response(RIDER_BODY_STATE *body, const ACTOR_DIRECTION *recovery_axis, const ACTOR_DIRECTION *recovery_dir, uint32 delta);
uint32 rider_body_update_recovery_pos(RIDER_BODY_STATE *body, const ACTOR_DIRECTION *recovery_axis, const ACTOR_DIRECTION *recovery_dir, uint32 distance_sq, uint32 use_fixed_response);
uint32 rider_body_prepare_recovery_axes(RIDER_BODY_STATE *body, struct RIDER_ACTOR *rider, ACTOR_DIRECTION *recovery_axis, ACTOR_DIRECTION *recovery_dir);
uint32 rider_body_update_recovery_approach(RIDER_BODY_STATE *body, struct RIDER_ACTOR *rider, VEC3 *anchor_delta, uint32 distance_sq, uint32 use_fixed_response, uint32 delta);
uint32 rider_body_reset_pos(struct RIDER_ACTOR *rider, RIDER_BODY_STATE *body_state);
void rider_body_resolve_pending_launch(RIDER_BODY_STATE *body_state);

uint32 rider_body_queue_action_route(RIDER_BODY_STATE *body, uint32 target);
void rider_body_begin_fight_action(RIDER_BODY_STATE *body, uint32 previous, uint32 type, uint32 flags);
uint32 rider_body_finish_item_action(RIDER_BODY_STATE *body);
uint32 rider_body_finish_fight_action(RIDER_BODY_STATE *body, uint32 previous, uint32 type);

void rider_refresh_pool_bodies(void);

#endif
