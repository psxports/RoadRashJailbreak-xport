#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "actors.h"
#include "rider.h"
#include "rider_body.h"
#include "race.h"
#include "session.h"
#include "camera.h"
#include "race_hud.h"
#include "animation.h"
#include "effects.h"
#include "passing_actors.h"
#include "race_audio.h"
#include "input.h"
#include "common.h"

static const uint8 action_queues[][BODY_ACTION_QUEUE_COUNT] = {
    {0, 1, 63, 63, 63, 63},
    {0, 1, 1,  63, 63, 63},
    {0, 1, 2,  3,  63, 63},
    {0, 1, 2,  3,  4,  63},
    {0, 1, 63, 63, 63, 63},
    {0, 1, 2,  63, 63, 63},
    {0, 1, 63, 63, 63, 63},
    {0, 1, 63, 63, 63, 63},
    {0, 1, 1,  63, 63, 63},
    {0, 1, 2,  63, 63, 63},
    {0, 1, 2,  3,  63, 63},
    {0, 1, 63, 63, 63, 63},
    {0, 1, 2,  63, 63, 63},
    {0, 1, 63, 63, 63, 63},
    {0, 1, 63, 63, 63, 63},
    {0, 1, 1,  63, 63, 63},
    {0, 1, 2,  3,  63, 63},
    {0, 1, 2,  3,  4,  63},
    {0, 1, 63, 63, 63, 63},
    {0, 1, 2,  63, 63, 63},
    {0, 1, 3,  5,  63, 63},
    {0, 1, 2,  4,  6,  63},
    {0, 1, 5,  1,  63, 63},
    {0, 1, 63, 63, 63, 63},
    {0, 3, 63, 63, 63, 63},
    {0, 1, 2,  4,  63, 63},
};

static uint32 mark_peer_finished(RIDER_ACTOR *rider);
static void record_hit(RIDER_ACTOR *attacker, RIDER_ACTOR *target);
static void apply_steer(RIDER_ACTOR *rider, uint32 expected, uint32 index, uint32 direction);
static uint32 pulse_motors(const RIDER_ACTOR *rider, sint32 value);
static uint32 select_fight_queue(struct RIDER_ACTOR *rider);
static uint32 dispatch_fight_action(RIDER_ACTOR *primary_rider, uint32 flags);
static uint32 apply_response(RIDER_ACTOR *object_rider_owner, uint8 event, uint32 direction, RIDER_ACTOR *peer);

static uint32 mark_peer_finished(RIDER_ACTOR *rider)
{
    RIDER_BODY_STATE *body = rider->motion.body;
    RIDER_STATE *control = rider->descriptor;
    uint32 finish_ticks;
    FUNCTION_MARKER(0x80097308, "RASHCDG.BIN");
    control->rank = 0xFE;
    rider_body_require(body);
    body->flags &= 0xFFEFF067;
    rider->dynamics.control_lock_time = 0x20000;
    if (body->action_selection < 72 || body->action_selection >= 74)
    {
        rider->motion.spatial.speed = 0;
        body->spatial.motion_response.state.accumulator = 0;
        body->spatial.motion_response.state.parameter = 0;
        body->spatial.speed = 0;
        body->spatial.movement.z = 0;
        body->spatial.movement.y = 0;
        body->spatial.movement.x = 0;
    }
    finish_ticks = cur_session->race_ticks;
    control->finish_ticks = finish_ticks;
    rider->speed.target_speed = 0;
    return finish_ticks;
}

static void record_hit(RIDER_ACTOR *attacker, RIDER_ACTOR *target)
{
    uint32 slot = attacker->motion.descriptor.state.tag;
    COMBAT_HIT *hit;
    FUNCTION_MARKER(0x800BF424, "RASHCDG.BIN");
    if (slot >= cur_session->player_count)
    {
        if (attacker->list_node.next)
            return;
        XASSERT(attacker->motion.paired_rider != NULL);
        if (!attacker->motion.paired_rider)
            return;
        slot = attacker->motion.paired_rider->motion.descriptor.state.tag + 2;
    }
    XASSERT(slot < COMBAT_HIT_HISTORY_COUNT);
    if (slot >= COMBAT_HIT_HISTORY_COUNT)
        return;
    hit = &cur_session->race_control.combat_hits[slot];
    hit->attacker = attacker;
    hit->target = target;
    hit->ticks = cur_session->race_ticks;
}

static void apply_steer(RIDER_ACTOR *rider, uint32 expected, uint32 index, uint32 direction)
{
    const RIDER_STEER_REACTION *reaction;
    uint32 magnitude;
    FUNCTION_MARKER(0x800BF604, "RASHCDG.BIN");
    if (index >= RIDER_STEER_REACTION_COUNT)
        return;
    reaction = &rider_ai_tuning.steer_reactions[index];
    if (expected != reaction->action_step)
        return;
    magnitude = (uint32)reaction->rate << 10;
    rider->dynamics.control_lock_time = (uint32)reaction->lock_ticks << 8;
    rider->motion.state_flags |= 0x01000000;
    rider->dynamics.steer_rate = magnitude + ((0 - direction) & (0 - 2 * magnitude));
}

static uint32 pulse_motors(const RIDER_ACTOR *rider, sint32 damage)
{
    sint32 level_product = damage * 150u;
    sint32 motor_level = level_product < 0 ? (level_product + 127) >> 7 : level_product >> 7;
    sint32 pad_idx;
    uint32 clamped_level = motor_level < 0 ? 0 : motor_level > 255 ? 255 : (uint32)motor_level;
    FUNCTION_MARKER(0x800BFD74, "RASHCDG.BIN");
    XASSERT(rider);

    if (rider->list_node.next)
        pad_idx = rider->motion.descriptor.state.tag;
    else
    {
        const RIDER_BODY_STATE *body = rider->motion.body;
        XASSERT(body);

        if (!(body->action_flags & 0x40))
        {
            const RIDER_ACTOR *paired = rider->motion.paired_rider;
            XASSERT(paired);

            pad_idx = paired->motion.descriptor.state.tag + 1 + (cur_session->player_count >= 2);
        }
        else
            pad_idx = -1;
    }
    if (pad_idx >= 0)
    {
        sint32 delay_product = damage * 100u;
        return pad_motors_pulse(pad_idx, delay_product < 0 ? (delay_product + 127) >> 7 : delay_product >> 7, 100, clamped_level);
    }
    return (uint32)damage << 1;
}

uint32 rider_resolve_peer_fight(RIDER_ACTOR *rider, RIDER_ACTOR *other, sint32 delta, uint32 flags)
{
    FUNCTION_MARKER(0x800C0BE8, "RASHCDG.BIN");
    if (!(flags & 1))
    {
        if (rider->list_node.next && rider_peer_follow_allowed(rider, other, 0u - delta))
        {
            XASSERT(other);

            RIDER_EVENT event = {0};
            event.code = 6;
            event.arg = other->motion.descriptor.state.tag;
            rider_event_enqueue(rider, &event, 2);
            return 0;
        }
    }
    else
    {
        XASSERT(other);

        RIDER_ACTOR *related = flags & 2 ? other->motion.paired_rider : other;
        XASSERT(related);

        if (((uint32)rider->descriptor->behavior_levels & 15) < (uint32)rider->descriptor->behavior_levels >> 4 && related->descriptor->strength)
            return 1;
    }
    RIDER_BODY_STATE *target = rider->motion.body;
    rider_body_require(target);
    if (target->action_flags & 0x40)
        actor_play_action(77, &target->model, 1);
    rider_pop_event(rider);
    return 0;
}

uint32 rider_update_close_peer(RIDER_ACTOR *rider, RIDER_ACTOR *other, sint32 delta)
{
    sint32 position_delta = other->motion.spatial.speed - (uint32)rider->motion.spatial.speed;
    sint32 threshold = (position_delta < 0 ? (0 - ((uint32)position_delta)) : (uint32)position_delta) * 4;
    sint32 magnitude = (delta < 0 ? (0 - ((uint32)delta)) : (uint32)delta);
    FUNCTION_MARKER(0x800C0CE8, "RASHCDG.BIN");
    if (threshold < ((sint32)rider_ai_tuning.interaction[19]))
        threshold = rider_ai_tuning.interaction[19];
    if (magnitude < threshold)
    {
        sint32 lateral = ((sint32)(((uint32)other->motion.spatial.road_position.direction) ^ ((uint32)rider->motion.spatial.road_position.direction))) < 0 ? ((sint32)((uint32)other->motion.spatial.route.state.lateral + (uint32)rider->motion.spatial.route.state.lateral)) : ((sint32)((uint32)other->motion.spatial.route.state.lateral - (uint32)rider->motion.spatial.route.state.lateral));
        uint32 kind = 10;
        sint32 response;
        if (magnitude <= ((sint32)rider_ai_tuning.interaction[8]))
        {
            kind = ((uint32)((sint32)(lateral < 0 ? (0 - ((uint32)lateral)) : (uint32)lateral))) < rider_ai_tuning.interaction[9] ? 9 : 11;
        }
        if (kind == 11 && other->motion.descriptor.state.tag < cur_session->player_count)
            rider_play_voice(rider, 0);
        response = rider_ai_tuning.interaction[kind];
        if (lateral > 0)
            response = 0u - response;
        if (rider_peer_response_shift(other, rider->motion.descriptor.state.tag, response))
            response = 0u - response;
        rider_apply_peer_contact(rider, other, response);
    }
    rider_update_follow_speed(rider, other, delta);
    rider->speed.target_distance = 0;
    rider->speed.target_speed_sq = 0;
    rider->motion.state_flags &= 0xFFF7FFFF;
    return rider->motion.state_flags;
}

uint32 rider_update_fight_step(RIDER_ACTOR *rider)
{
    RIDER_BODY_STATE *body;
    uint32 index;
    uint32 animation;
    uint32 action = 0;
    FUNCTION_MARKER(0x800C09B0, "RASHCDG.BIN");
    body = rider->motion.body;
    XASSERT(body != NULL);
    XASSERT(body);

    index = body->action.queue_step;
    XASSERT(index < BODY_ACTION_QUEUE_COUNT);

    animation = body->action_queue[index];
    if (animation == 63)
    {
        if (animation_instance_is_complete(body->animation_instance))
            action = 8;
    }
    else if (animation_instance_is_complete(body->animation_instance))
    {
        uint32 next;
        index = body->action.queue_step + 1;
        XASSERT(index < BODY_ACTION_QUEUE_COUNT);

        next = body->action_queue[index];
        body->action.queue_step = ((uint8)index);
        if (next == 63)
            action = 4;
        else
        {
            animation = next;
            action = 2;
        }
    }
    else if (!((uint8)(body->action_selection >> 16)))
    {
        uint32 group_index = body->action.group_idx;
        FIGHT_MOVE move;
        ANIMATION_INSTANCE *animation_object = body->animation_instance;
        sint32 frame = animation_object->clock.frame;
        XASSERT(group_index < FIGHT_GROUP_COUNT);

        const FIGHT_GROUP *group = fight_data.groups + group_index;
        {
            uint32 field_offset = FIGHT_RECORD_BYTES * animation + (uint32)offsetof(FIGHT_MOVE, step_frame);
            XASSERT(group->moves && field_offset <= group->move_bytes && sizeof(move.step_frame) <= group->move_bytes - field_offset);

            memcpy(&move.step_frame, group->moves + field_offset, sizeof(move.step_frame));
        }
        action = frame >= move.step_frame;
        body->action_selection = body->action_selection & ~0xff0000 | ((uint32)((uint8)action)) << 16;
    }
    if (action & 14)
    {
        uint32 flags = (body->flags & 0x08000000) ? 0x110 : 0x10;
        uint32 group_index = body->action.group_idx;
        uint32 type;
        if (action & 2)
        {
            FIGHT_MOVE move;
            XASSERT(group_index < FIGHT_GROUP_COUNT);

            const FIGHT_GROUP *group = fight_data.groups + group_index;
            {
                uint32 field_offset = FIGHT_RECORD_BYTES * animation + (uint32)offsetof(FIGHT_MOVE, clip);
                XASSERT(group->moves && field_offset <= group->move_bytes && sizeof(move.clip) <= group->move_bytes - field_offset);

                memcpy(&move.clip, group->moves + field_offset, sizeof(move.clip));
            }
            type = move.clip;
        }
        else if (action & 4)
        {
            FIGHT_MOVE move;
            XASSERT(group_index < FIGHT_GROUP_COUNT);

            const FIGHT_GROUP *group = fight_data.groups + group_index;
            {
                uint32 field_offset = FIGHT_RECORD_BYTES * animation + (uint32)offsetof(FIGHT_MOVE, end_clip);
                XASSERT(group->moves && field_offset <= group->move_bytes && sizeof(move.end_clip) <= group->move_bytes - field_offset);

                memcpy(&move.end_clip, group->moves + field_offset, sizeof(move.end_clip));
            }
            type = move.end_clip;
            if (type == 224)
            {
                {
                    FIGHT_GROUP_HEADER header;
                    uint32 field_offset = FIGHT_RECORD_BYTES * group_index + (uint32)offsetof(FIGHT_GROUP_HEADER, default_clip);
                    XASSERT(fight_data.file && field_offset <= fight_data.file_bytes && sizeof(header.default_clip) <= fight_data.file_bytes - field_offset);

                    memcpy(&header.default_clip, fight_data.file + field_offset, sizeof(header.default_clip));
                    type = header.default_clip;
                }
                flags |= 2;
            }
        }
        else
        {
            FIGHT_GROUP_HEADER header;
            uint32 field_offset = FIGHT_RECORD_BYTES * group_index + (uint32)offsetof(FIGHT_GROUP_HEADER, default_clip);
            XASSERT(fight_data.file && field_offset <= fight_data.file_bytes && sizeof(header.default_clip) <= fight_data.file_bytes - field_offset);

            memcpy(&header.default_clip, fight_data.file + field_offset, sizeof(header.default_clip));
            type = header.default_clip;
        }
        actor_play_action(type, &body->model, flags);
    }
    return action & 1;
}

uint32 rider_check_fight_contact(const RIDER_ACTOR *attacker, const RIDER_ACTOR *defender, sint32 lateral_offset, sint32 forward_offset, uint32 *hit_flags_io)
{
    RIDER_BODY_STATE *attacker_body;
    XASSERT(attacker != NULL);
    XASSERT(attacker);

    attacker_body = attacker->motion.body;
    XASSERT(attacker_body != NULL);
    XASSERT(attacker_body);

    uint32 fight_group_idx = attacker_body->action.group_idx;
    FIGHT_MOVE move;
    XASSERT(attacker_body->action.queue_step < BODY_ACTION_QUEUE_COUNT);

    uint32 move_idx = attacker_body->action_queue[attacker_body->action.queue_step];
    XASSERT(defender != NULL);
    XASSERT(defender);

    sint32 height_delta = defender->motion.spatial.position.y - attacker->motion.spatial.position.y;
    sint32 height_distance = (height_delta < 0 ? (0 - ((uint32)height_delta)) : (uint32)height_delta);
    uint32 hit_flags = (*hit_flags_io);
    XASSERT(fight_group_idx < FIGHT_GROUP_COUNT);

    const FIGHT_GROUP *group = fight_data.groups + fight_group_idx;
    {
        uint32 field_offset = FIGHT_RECORD_BYTES * move_idx + (uint32)offsetof(FIGHT_MOVE, hit_power);
        XASSERT(group->moves && field_offset <= group->move_bytes && sizeof(move.hit_power) <= group->move_bytes - field_offset);

        memcpy(&move.hit_power, group->moves + field_offset, sizeof(move.hit_power));
    }
    uint32 contact_enabled = move.hit_power && height_distance < ((sint32)attacker->motion.spatial.collision.height) || hit_flags >> 8 & 1;
    FUNCTION_MARKER(0x800C159C, "RASHCDG.BIN");
    if (contact_enabled && ((uint32)((sint32)(forward_offset < 0 ? (0 - ((uint32)forward_offset)) : (uint32)forward_offset))) <= 65534)
    {
        uint32 bank_delta = attacker->dynamics.bank_angle - ((uint32)defender->dynamics.bank_angle);
        if (lateral_offset > 0)
            bank_delta = 0 - bank_delta;
        if (height_distance < (sint32)defender->motion.spatial.collision.height / 2)
        {
            uint32 bank_reach_adjust = ((uint32)fixed_mul((sint16)rsin(((bank_delta * 163) >> 12 & 0x3FFC) >> 2) * 16, defender->motion.spatial.position.y - attacker->motion.spatial.position.y + 3 * (sint32)defender->motion.spatial.collision.height / 4));
            {
                uint32 field_offset = FIGHT_RECORD_BYTES * move_idx + (uint32)offsetof(FIGHT_MOVE, reach);
                XASSERT(group->moves && field_offset <= group->move_bytes && sizeof(move.reach) <= group->move_bytes - field_offset);

                memcpy(&move.reach, group->moves + field_offset, sizeof(move.reach));
            }
            uint32 reach_limit = bank_reach_adjust + ((uint32)move.reach << 12);
            reach_limit += attacker->descriptor->attack_reach + attacker->motion.spatial.collision.half_width + defender->motion.spatial.collision.half_width;
            if (((sint32)((uint32)((sint32)(lateral_offset < 0 ? (0 - ((uint32)lateral_offset)) : (uint32)lateral_offset)))) < ((sint32)reach_limit))
                hit_flags |= 1;
        }
    }
    hit_flags |= 2;
    *hit_flags_io = hit_flags;
    return contact_enabled && !(hit_flags & 0x80);
}

static uint32 select_fight_queue(struct RIDER_ACTOR *rider)
{
    RIDER_STATE *descriptor = rider->descriptor;
    RIDER_BODY_STATE *body = rider->motion.body;
    uint32 kind = descriptor->action;
    uint32 variant = kind & 0x1F;
    uint32 state = 0;
    FUNCTION_MARKER(0x800BF978, "RASHCDG.BIN");
    if (kind & 0x40)
    {
        if (kind >= 0x47 && kind <= 0x4A)
            state = 10;
        else if (kind >= 0x4B && kind <= 0x4C)
            state = 11;
        else
        {
            state = 17;
            if (kind == 0x4D)
                variant = 23;
        }
    }
    else if (kind & 0x20)
    {
        if (kind <= 0x23)
            state = 0;
        else if (kind <= 0x25)
            state = 1;
        else
        {
            state = 16;
            if (kind == 0x26)
                variant = 23;
        }
    }
    else
    {
        if ((uint32)descriptor->inventory.selected_item == 0)
        {
            state = 6;
            if ((uint8)(kind + 0x72) < 4)
            {
                if (kind == 0x8F)
                    variant = 22;
            }
            else if ((uint8)(kind + 0x6E) < 2)
                state = 7;
            else
            {
                state = 14;
                variant = 23;
            }
        }
        else if ((uint32)descriptor->inventory.selected_item == 2 || (uint32)descriptor->inventory.selected_item == 3)
        {
            state = 2;
            if ((uint8)(kind + 0x72) < 4)
            {
                if (kind == 0x8F)
                    variant = 22;
            }
            else if ((uint8)(kind + 0x6E) < 2)
                state = 3;
            else
            {
                state = 12;
                variant = 23;
            }
        }
        else if ((uint32)descriptor->inventory.selected_item == 1 || (uint32)descriptor->inventory.selected_item == 5)
        {
            state = 4;
            if ((uint8)(kind + 0x72) < 4)
            {
                if (kind == 0x8F)
                    variant = 22;
            }
            else if ((uint8)(kind + 0x6E) < 2)
                state = 5;
            else
            {
                state = 13;
                variant = 23;
            }
        }
        else if ((uint32)descriptor->inventory.selected_item == 4)
        {
            if ((uint8)(kind + 0x72) < 4)
                state = 8;
            else if ((uint8)(kind + 0x6E) < 2)
                state = 9;
            else
                state = 15;
        }
        else if ((uint32)descriptor->inventory.selected_item == 6 || (uint32)descriptor->inventory.selected_item == 7)
        {
            state = 18;
            variant = 25 - (variant & 1);
        }
        else if ((uint32)descriptor->inventory.selected_item == 8)
        {
            state = 19;
            variant = 25 - (variant & 1);
        }
    }
    rider_body_require(body);
    if (body->action_flags & 0x20)
        state = state == 19 ? 32 : state + 20;
    body->action.group_idx = ((uint8)state);
    body->action.queue_step = (uint8)0;
    if (!(rider->motion.input_flags & 0x08000000) && !(body->action_flags & 0x40))
    {
        body->action_queue[0] = (uint8)0;
        memset(&body->action_queue[1], 0x3F, BODY_ACTION_QUEUE_COUNT - 1);
    }
    else
    {
        XASSERT(!(variant >= sizeof(action_queues) / sizeof(action_queues[0])));

        memcpy(body->action_queue, action_queues[variant], sizeof(action_queues[variant]));
    }
    return state & 0xFF;
}

static uint32 dispatch_fight_action(RIDER_ACTOR *primary_rider, uint32 flags)
{
    RIDER_BODY_STATE *fight_body = primary_rider->motion.body;
    rider_body_require(fight_body);
    uint32 state;
    FIGHT_MOVE move;
    uint32 index;
    FUNCTION_MARKER(0x800C12D8, "RASHCDG.BIN");
    fight_body->action_flags = (uint8)(fight_body->action_flags & 0xFD);
    select_fight_queue(primary_rider);
    XASSERT(fight_body->action.queue_step < BODY_ACTION_QUEUE_COUNT);

    index = (sint8)fight_body->action_queue[0 + fight_body->action.queue_step];
    state = fight_body->action.group_idx;
    fight_body->action_ticks = 0;
    fight_body->action_base = 0;
    fight_body->action.event_step = (uint8)0;
    XASSERT(state < FIGHT_GROUP_COUNT);

    const FIGHT_GROUP *group = fight_data.groups + state;
    {
        uint32 field_offset = FIGHT_RECORD_BYTES * index + (uint32)offsetof(FIGHT_MOVE, clip);
        XASSERT(group->moves && field_offset <= group->move_bytes && sizeof(move.clip) <= group->move_bytes - field_offset);

        memcpy(&move.clip, group->moves + field_offset, sizeof(move.clip));
    }
    return actor_play_action(move.clip, &fight_body->model, flags | 0x10);
}

uint32 rider_begin_peer_fight(RIDER_ACTOR *rider, RIDER_ACTOR *other)
{
    RIDER_BODY_STATE *secondary = rider->motion.body;
    RIDER_ACTOR *linked = rider->motion.paired_rider;
    uint32 flags = 0;
    FUNCTION_MARKER(0x800C110C, "RASHCDG.BIN");
    rider_body_require(secondary);
    secondary->action_flags &= 0xFE;
    if (!other && !linked)
        flags = (random_next() & 1) << 8;
    else if (!rider->list_node.next)
    {
        if (other == linked)
            flags = 0x100;
    }
    else if (linked)
    {
        if (other != linked)
            flags = 0x100;
    }
    else
    {
        XASSERT(other);

        if (other->motion.spatial.road_position.route_key != rider->motion.spatial.road_position.route_key || other->motion.spatial.road_position.route_key >> 16 && other->motion.spatial.route.state.segment_ref != rider->motion.spatial.route.state.segment_ref)
            vector3_dot_offset(other->motion.spatial.position.values, rider->motion.spatial.world_basis.values, rider->motion.spatial.position.values);
        if ((sint32)vector3_dot_offset(other->motion.spatial.position.values, rider->motion.spatial.world_basis.values, rider->motion.spatial.position.values) < 0)
            flags = 0x100;
    }
    return dispatch_fight_action(rider, flags);
}

uint32 rider_prepare_fight_action(RIDER_ACTOR *actor_rider_owner, uint32 flags)
{
    RIDER_STATE *descriptor = actor_rider_owner->descriptor;
    FUNCTION_MARKER(0x800C122C, "RASHCDG.BIN");
    if ((descriptor->behavior_levels & 3) == 2)
    {
        rider_choose_strategy(descriptor);
        descriptor = actor_rider_owner->descriptor;
    }
    if (descriptor->action & 0x80 && (!descriptor->inventory.selected_item || descriptor->inventory.selected_item == 4) && animation_pool.active_count == animation_pool.capacity)
        descriptor->action = (uint8)0x20;
    return dispatch_fight_action(actor_rider_owner, flags);
}

void rider_transfer_peer_item(RIDER_ACTOR *recipient, RIDER_ACTOR *donor, uint32 flags, uint32 *transfer_flags_io)
{
    XASSERT(recipient && donor);

    RIDER_BODY_STATE *recipient_body = recipient->motion.body;
    RIDER_BODY_STATE *donor_body = donor->motion.body;
    uint32 recipient_id = recipient->motion.descriptor.state.tag;
    uint32 donor_id = donor->motion.descriptor.state.tag;
    uint32 player_count = cur_session->player_count;
    uint32 has_transfer_participant;
    uint32 transfer_flags;
    FUNCTION_MARKER(0x800BFF04, "RASHCDG.BIN");
    has_transfer_participant = recipient_id < player_count || donor_id < player_count || rider_body_require(recipient_body)->action_flags & 0x20 || rider_body_require(donor_body)->action_flags & 0x20;
    if (!has_transfer_participant)
        return;
    if (animation_action_kind((uint16)rider_body_require(donor_body)->action_selection) != 3)
        return;
    {
        RIDER_STATE *donor_state = donor->descriptor;
        RIDER_STATE *recipient_state = recipient->descriptor;
        ANIMATION_INSTANCE *donor_animation;
        const ANIMATION_CLIP *clip;
        sint32 last_frame;
        uint32 cur_frame;
        if (!(donor_state->action & 0x80))
            return;
        rider_body_require(recipient_body);
        if (!rider_body_can_transfer_item(recipient_body, donor_state->inventory.selected_item))
            return;
        donor_animation = rider_body_require(donor_body)->animation_instance;
        clip = animation_resource_clip(donor_animation->resource, donor_animation->commands[donor_animation->command_index].clip);
        last_frame = (sint16)(clip->frame_count - 1);
        cur_frame = donor_animation->clock.frame;
        if (3 * last_frame < ((sint32)(4 * cur_frame)))
            *transfer_flags_io |= 0x40;
        if ((*transfer_flags_io) & 0x40)
        {
            race_audio_play_positioned_sound(recipient->motion.spatial.position.x, recipient->motion.spatial.position.z, 88, 0);
            return;
        }
        transfer_flags = (*transfer_flags_io) | 0x80;
        if (last_frame >= ((sint32)(2 * cur_frame)))
            return;
        *transfer_flags_io = transfer_flags;
        recipient_state->inventory.selected_item = donor_state->inventory.selected_item;
        recipient_state->inventory.inventory_mask = (uint16)(recipient_state->inventory.inventory_mask | ((uint16)(1u << (donor_state->inventory.selected_item & 31))));
        donor_state->inventory.inventory_mask = (uint16)(donor_state->inventory.inventory_mask & ((uint16) ~(1u << (donor_state->inventory.selected_item & 31))));
        donor_state->inventory.selected_item = (uint8)9;
        donor_state->last_source = ((uint8)recipient_id);
        recipient_state->last_target = ((uint8)donor_id);
        rider_increment_stat(recipient, 0, 0);
        rider_increment_stat(donor, 0, 1);
        {
            uint32 fight_group_idx = rider_body_require(donor_body)->action.group_idx;
            uint32 move_step_idx = rider_body_require(donor_body)->action.queue_step;
            XASSERT(move_step_idx < BODY_ACTION_QUEUE_COUNT);

            uint32 move_idx = ((sint8)rider_body_require(donor_body)->action_queue[move_step_idx]);
            FIGHT_MOVE move;
            uint32 attachment_action;
            XASSERT(fight_group_idx < FIGHT_GROUP_COUNT);

            const FIGHT_GROUP *group = fight_data.groups + fight_group_idx;
            {
                uint32 field_offset = FIGHT_RECORD_BYTES * move_idx + (uint32)offsetof(FIGHT_MOVE, clip);
                XASSERT(group->moves && field_offset <= group->move_bytes && sizeof(move.clip) <= group->move_bytes - field_offset);

                memcpy(&move.clip, group->moves + field_offset, sizeof(move.clip));
            }
            attachment_action = move.clip;
            uint32 transfers_amount = rider_body_require(donor_body)->action_flags >> 7;
            race_audio_play_positioned_sound(recipient->motion.spatial.position.x, recipient->motion.spatial.position.z, ((recipient_state->kind_flags & 0x0F) ? 0x61 : 0x60), 0);
            recipient_state->action = (uint8)0x8E;
            donor_state->action = (uint8)0x20;
            rider_body_require(donor_body);
            actor_play_action(16, &donor_body->model, flags & 0xFFFFFFF0 ^ 0x100 | 0x10);
            rider_body_require(recipient_body);
            rider_item_attach(recipient_body, flags & 0x100);
            if (transfers_amount)
            {
                uint32 item_idx = recipient_state->inventory.selected_item;
                uint32 item_amount = donor_state->inventory.selected_amount;
                rider_body_require(donor_body);
                donor_body->action_flags = (uint8)(rider_body_require(donor_body)->action_flags & 0x7F);
                if (item_idx < 8)
                    item_amount += recipient_state->inventory.packed_amounts >> (4 * item_idx) & 0x0F;
                recipient_state->inventory.packed_amounts = recipient_state->inventory.packed_amounts & ~(0x0Fu << (4 * item_idx & 31)) | (item_amount & 0x0F) << (4 * item_idx & 31);
                recipient_state->inventory.selected_amount = ((uint8)item_amount);
                donor_state->inventory.packed_amounts &= ~(0x0Fu << (4 * item_idx & 31));
                uint32 attachment_slot = rider_body_require(recipient_body)->action.attachment_slot;
                XASSERT(attachment_slot < ACTOR_ATTACHMENT_SLOTS);

                effect_spawn(&attachment_model_bindings[attachment_slot], 0, 1500, 6, 0);
                rider_body_require(recipient_body);
                recipient_body->action_flags = (uint8)(rider_body_require(recipient_body)->action_flags | 0x80);
            }
            donor_state->inventory.selected_amount = (uint8)0;
            rider_body_require(recipient_body);
            rider_body_play_attachment(attachment_action, recipient_body, flags >> 8 & 0xFF, flags >> 16 & 0xFF);
            rider_body_require(recipient_body);
            rider_body_clear_action_tail(recipient_body);
            return;
        }
    }
}

uint32 rider_finish_against_peer(RIDER_ACTOR *rider, RIDER_ACTOR *peer, uint32 mode)
{
    SESSION_STATE *race = cur_session;
    RIDER_STATE *descriptor;
    RIDER_BODY_STATE *body;
    uint32 terminal_rank;
    FUNCTION_MARKER(0x80096F30, "RASHCDG.BIN");
    XASSERT(rider);

    if (rider->motion.descriptor.state.tag >= race->player_count)
        return 0;
    descriptor = rider->descriptor;
    if ((descriptor->kind_flags & 0x0F) != 2)
        return 0;
    body = rider->motion.body;
    rider_body_require(body);
    if (body->mode >= 2 || body->flags & 0x8000 || session_state.race_control.outcome_flags)
        return 0;
    XASSERT(peer);

    if (peer->descriptor->finish_ticks)
        return 0;
    if (peer->motion.descriptor.state.tag == race->target_player)
    {
        if (race->race_mode == 33)
        {
            descriptor->rank = 0xF8;
            descriptor->finish_ticks = race->race_ticks;
        }
        else
        {
            descriptor->rank = 0xFC;
            race_audio_play_cue(0);
        }
    }
    else
    {
        if (race->race_mode == 33)
            return 33;
        session_state.race_control.rounds_remaining -= 1;
        if ((sint32)session_state.race_control.rounds_remaining <= 0)
            descriptor->rank = 0xFD;
    }
    mark_peer_finished(peer);
    if (race->race_mode != 33)
    {
        PASSING_ACTOR_STATE *obstacle = passing_spawn_obstacle_for_rider(rider, peer);
        if (obstacle)
        {
            uint32 tag = rider->motion.descriptor.state.tag;
            XASSERT(tag < CAMERA_COUNT);

            CAMERA *camera = &cameras[tag];
            camera->director.scene_idx = 8;
            camera_director_set_actor(camera, &obstacle->spatial);
            camera->effect_flags |= 0x10;
            camera_request_mode(camera, 12);
        }
    }
    rider->motion.input_flags |= 0x28000000;
    if (rider->motion.input_flags & 0x08000000)
    {
        if (animation_action_kind(((uint16)body->action_selection)) == 3)
        {
            uint32 clip;
            {
                FIGHT_GROUP_HEADER header;
                uint32 field_offset = FIGHT_RECORD_BYTES * (uint32)body->action.group_idx + (uint32)offsetof(FIGHT_GROUP_HEADER, default_clip);
                XASSERT(fight_data.file && field_offset <= fight_data.file_bytes && sizeof(header.default_clip) <= fight_data.file_bytes - field_offset);

                memcpy(&header.default_clip, fight_data.file + field_offset, sizeof(header.default_clip));
                clip = header.default_clip;
            }
            actor_play_action(clip, &body->model, 2);
        }
    }
    rider_events_clear(&rider->events);
    {
        RIDER_EVENT event = {0};
        event.code = (uint16)(rider->motion.spatial.speed > 585944 ? 4 : 1);
        event.arg = 224;
        rider_event_enqueue(rider, &event, 1);
        session_state.race_control.outcome_flags |= 2;
        if (event.code == 1)
        {
            rider->dynamics.control_lock_time = 0x20000;
            rider->motion.spatial.motion_response.state.parameter = 0;
            rider->motion.speed = 0;
            rider->motion.spatial.speed = 0;
            rider->speed.target_speed = 0;
            event.timer = 0;
            rider->motion.spatial.movement.z = 0;
            rider->motion.spatial.movement.y = 0;
            rider->motion.spatial.movement.x = 0;
        }
        else
        {
            rider->speed.target_speed = race_rules.alternate_player_start_speed[race->difficulty];
        }
    }
    terminal_rank = (uint8)(descriptor->rank + 4) < 2;
    if (terminal_rank)
    {
        uint32 tag = rider->motion.descriptor.state.tag;
        XASSERT(tag < CAMERA_COUNT);

        CAMERA *camera = &cameras[tag];
        session_state.race_control.transition_ticks = 0;
        if (!(camera->effect_flags & 0x44))
            camera_request_mode(camera, mode);
        descriptor->finish_ticks = race->race_ticks;
        if (descriptor->rank == 0xFD && race->player_count == 2)
        {
            RIDER_ACTOR *other = rider_actor_roots.players[rider->motion.descriptor.state.tag == 0];
            uint32 finish_ticks = race->race_ticks;
            XASSERT(other);

            other->descriptor->finish_ticks = finish_ticks;
            return finish_ticks;
        }
        return 2;
    }
    return terminal_rank;
}

static uint32 apply_response(RIDER_ACTOR *rider, uint8 event_code, uint32 direction, RIDER_ACTOR *peer)
{
    RIDER_BODY_STATE *body = rider->motion.body;
    uint32 mode_flags = rider->motion.mode_flags;
    uint32 special_event = (uint8)(event_code - 36) < 2 || event_code == 75 || event_code == 76 || event_code == 146 || event_code == 147;
    SESSION_STATE *race = cur_session;
    XASSERT(peer);

    uint32 peer_tag = peer->motion.descriptor.state.tag;
    uint32 peer_is_player;
    FUNCTION_MARKER(0x800BF674, "RASHCDG.BIN");
    if (((sint32)((uint32)rider->motion.spatial.road_position.direction)) < 0)
        mode_flags |= 0x400000;
    else
        mode_flags &= 0xFFBFFFFF;
    rider->motion.mode_flags = mode_flags;
    rider_body_require(body);
    body->flags &= 0xFFF9FFFF;
    if (rider->motion.paired_rider || mode_flags & 0x400)
    {
        uint32 body_response_flags;
        if (special_event)
            body_response_flags = 0x8000;
        else
            body_response_flags = ((0 - direction) & 0xFFFE0000) + 0x40000 | 0x8000;
        body->flags |= body_response_flags;
        rider->dynamics.control_lock_time = 0xFFFF0000;
    }
    else
    {
        uint32 negated = 0 - direction;
        uint32 rider_response_flags;
        if (special_event)
        {
            rider_response_flags = 0x880;
        }
        else
        {
            rider_response_flags = (negated & 0x8000) + 0x8000 | 0x840;
            body->flags = body->flags | 0x8000 | (negated & 0xFFFE0000) + 0x40000;
        }
        rider->motion.mode_flags = rider->motion.mode_flags & 0xFFFF9FC0 | rider_response_flags;
    }
    peer_is_player = peer_tag < race->player_count;
    if (peer_is_player)
    {
        uint32 slot = peer_tag > 1 ? 1 : peer_tag;
        race_hud.blink[slot][4].toggle_count = 1;
        uint32 finish_mode = race->race_mode & 1;
        if (finish_mode)
            return rider_finish_against_peer(peer, rider, 9);
        return finish_mode;
    }
    return peer_is_player;
}

uint32 rider_apply_combat_hit(struct RIDER_ACTOR *attacker, struct RIDER_ACTOR *defender, uint32 side_flags, uint32 hit_flags)
{
    RIDER_BODY_STATE *attacker_body = attacker->motion.body;
    rider_body_require(attacker_body);
    RIDER_BODY_STATE *defender_body = defender->motion.body;
    rider_body_require(defender_body);
    RIDER_STATE *attacker_state = attacker->descriptor;
    RIDER_STATE *defender_state = defender->descriptor;
    SESSION_STATE *session = cur_session;
    uint32 hit_power;
    uint32 response_action = rider_body_select_combat_response(attacker_body, defender_body, hit_flags & 1, &hit_power);
    sint32 damage = 0;
    uint32 response_dispatched = 0;
    FUNCTION_MARKER(0x800C17B0, "RASHCDG.BIN");
    if (hit_flags & 1)
    {
        uint8 behavior_levels = attacker_state->behavior_levels;
        behavior_levels = (uint8)((behavior_levels & 0x0F) + 1 & 0x0F | behavior_levels & 0xF0);
        attacker_state->behavior_levels = behavior_levels;
        if (!(attacker_body->action_flags & 0x20))
        {
            XASSERT(defender->list_node.next || defender->motion.paired_rider);

            uint32 hit_targets = attacker_state->hit_targets;
            packed_rider_list_insert((uint16)(uint32)(defender->list_node.next ? ((sint32)((uint16)defender->motion.descriptor.state.tag)) : ((uint16)defender->motion.paired_rider->motion.descriptor.state.tag)), &hit_targets);
            attacker_state->hit_targets = ((uint16)hit_targets);
        }
        if (!(defender_body->action_flags & 0x20))
        {
            uint32 hit_sources = defender_state->hit_sources;
            packed_rider_list_insert(attacker->motion.descriptor.state.tag, &hit_sources);
            defender_state->hit_sources = ((uint16)hit_sources);
        }
        if (attacker_body->action_flags & 0x80)
        {
            hit_power = 3 * hit_power;
            race_audio_play_positioned_sound(attacker->motion.spatial.position.x, attacker->motion.spatial.position.z, 105, 0);
        }
        {
            uint32 attack_strength = attacker_state->strength;
            sint32 damage_product;
            sint32 damage_divisor;
            sint32 remaining_strength;
            if (attack_strength < 0x61)
                attack_strength = 0x60;
            damage_product = hit_power * attack_strength * attacker_state->damage_factor;
            damage = (damage_product < 0) ? ((damage_product + 0x3FFF) >> 14) : (damage_product >> 14);
            damage_divisor = race_rules.damage_divisor[session->difficulty];
            remaining_strength = defender_state->strength - damage;
            {
                sint32 limit_damage = damage + 1;
                sint32 limit_loss = damage_divisor ? limit_damage / damage_divisor : (limit_damage < 0 ? 1 : -1);
                if (remaining_strength < 0)
                {
                    uint32 victory_sound = (attacker_state->kind_flags & 0x0F) ? 97 : 96;
                    defender_state->strength = (uint8)0;
                    uint32 listener_idx = attacker->motion.descriptor.state.tag;
                    if (listener_idx < session->player_count || !attacker->list_node.next)
                    {
                        if (listener_idx >= session->player_count)
                        {
                            XASSERT(attacker->motion.paired_rider);

                            listener_idx = attacker->motion.paired_rider->motion.descriptor.state.tag;
                        }
                        race_audio_queue_delayed(attacker, 109, 4, listener_idx);
                        race_audio_queue_delayed(attacker, victory_sound, 10, listener_idx);
                    }
                }
                else
                {
                    uint8 event_marks = defender_state->event_marks;
                    if ((uint32)defender_state->strength >= 0x40 && remaining_strength < 0x40 || (uint32)defender_state->strength >= 0x20 && remaining_strength < 0x20)
                        event_marks |= 0x20;
                    defender_state->event_marks = event_marks;
                    defender_state->strength = ((uint8)remaining_strength);
                }
                sint32 remaining_limit = defender_state->strength_limit - limit_loss;
                if (defender_body->action_flags & 0x20)
                {
                    XASSERT(defender->motion.paired_rider);

                    if (defender->motion.paired_rider->descriptor->strength_limit >= remaining_limit)
                        remaining_limit = defender->motion.paired_rider->descriptor->strength_limit;
                }
                if (remaining_limit > 0)
                {
                    uint8 event_marks = defender_state->event_marks;
                    if ((uint32)defender_state->strength_limit >= 0x40 && remaining_limit < 0x40 || (uint32)defender_state->strength_limit >= 0x20 && remaining_limit < 0x20)
                        event_marks |= 0x20;
                    defender_state->event_marks = event_marks;
                    defender_state->strength_limit = ((uint8)remaining_limit);
                }
                else
                {
                    defender_state->strength_limit = (uint8)0;
                }
            }
        }
        rider_increment_stat(attacker, 2, 0);
        rider_increment_stat(defender, 2, 1);
    }
    if (!defender_state->strength)
    {
        if (!(defender->motion.mode_flags & 0x3EC) && !(defender->motion.input_flags & 0x20000000))
        {
            apply_response(defender, attacker_state->action, side_flags >> 8 & 1, attacker);
            rider_increment_stat(attacker, 1, 0);
            rider_increment_stat(defender, 1, 1);
        }
        if (defender->motion.paired_rider != attacker)
        {
            RIDER_ACTOR *durability_rider = defender->list_node.next ? defender : defender->motion.paired_rider;
            XASSERT(durability_rider);

            RIDER_STATE *durability_state = durability_rider->descriptor;
            sint32 remaining_durability = durability_state->durability - (durability_state->base_durability >> 4);
            durability_state->durability = ((uint8)((remaining_durability < 0) ? 0 : remaining_durability));
        }
    }
    record_hit(attacker, defender);
    if (defender_body->mode < 2)
    {
        uint32 action_flags = side_flags & 0xFFFFFFF0;
        uint32 defender_action_flags = action_flags ^ 0x100;
        if (hit_flags & 1)
        {
            if (!(defender->motion.mode_flags & 0x7FF))
            {
                if (defender->list_node.next)
                {
                    uint32 fight_group_idx = attacker_body->action.group_idx;
                    if (attacker_body->action_flags & 0x20)
                        fight_group_idx -= 20;
                    apply_steer(defender, attacker_body->action.queue_step, fight_group_idx, action_flags >> 8 & 1);
                }
                if ((defender->motion.descriptor.state.tag < session->player_count || !defender->list_node.next && !(defender_body->action_flags & 0x40)) && !session_state.race_control.demo_mode)
                    pulse_motors(defender, damage);
            }
            {
                ANIMATION_INSTANCE *attacker_animation = attacker_body->animation_instance;
                attacker_animation->flags |= 0x80;
            }
            defender_action_flags = action_flags ^ 0x100;
        }
        response_dispatched = 1;
        actor_play_action(response_action, &defender_body->model, defender_action_flags | 0x10);
    }
    if (!(hit_flags & 1))
        return response_dispatched;
    if ((attacker->motion.descriptor.state.tag < session->player_count || !attacker->list_node.next && !(attacker_body->action_flags & 0x40)) && !session_state.race_control.demo_mode)
        pulse_motors(attacker, damage);
    return response_dispatched;
}

uint32 rider_update_peer_fight(RIDER_ACTOR *rider, RIDER_ACTOR *other)
{
    RIDER_BODY_STATE *attacker_body = rider->motion.body;
    RIDER_STATE *attacker_state = rider->descriptor;
    XASSERT(other != NULL);
    XASSERT(other);

    uint32 route_key = other->motion.spatial.road_position.route_key;
    sint32 lateral_offset;
    sint32 forward_offset;
    uint32 side_flags;
    uint32 hit_flags = 0;
    FUNCTION_MARKER(0x800C1370, "RASHCDG.BIN");
    if (route_key == rider->motion.spatial.road_position.route_key && (!(route_key >> 16) || other->motion.spatial.route.state.segment_ref == rider->motion.spatial.route.state.segment_ref))
    {
        lateral_offset = other->motion.spatial.route.state.lateral - ((uint32)rider->motion.spatial.route.state.lateral);
        if (((sint32)((uint32)rider->motion.spatial.road_position.direction)) < 0)
            lateral_offset = -lateral_offset;
    }
    else
    {
        lateral_offset = vector3_dot_offset(other->motion.spatial.position.values, rider->motion.spatial.world_basis.values, rider->motion.spatial.position.values);
    }
    side_flags = (lateral_offset > 0) ? 0x100 : 0;
    sint32 lateral_distance = (lateral_offset < 0 ? (0 - ((uint32)lateral_offset)) : (uint32)lateral_offset);
    forward_offset = vector3_dot_offset(rider->motion.spatial.collision.origin.values, (other->motion.spatial.collision.basis.values + 6), other->motion.spatial.collision.origin.values);
    XASSERT(attacker_body != NULL);
    XASSERT(attacker_body);

    if (animation_action_kind((uint16)attacker_body->action_selection) == 3)
    {
        attacker_state->action = (uint8)71;
        if (rider_update_fight_step(rider))
            hit_flags = 32;
    }
    else if (((sint32)((uint32)((sint32)(forward_offset < 0 ? (0 - ((uint32)forward_offset)) : (uint32)forward_offset)))) <= 65534 && lateral_distance < ((sint32)(attacker_state->attack_reach + rider->motion.spatial.collision.half_width)))
    {
        attacker_state->action = (uint8)71;
        rider_prepare_fight_action(rider, side_flags);
        hit_flags = 48;
    }
    if (hit_flags)
    {
        uint32 contact_active = rider_check_fight_contact(rider, other, lateral_distance, forward_offset, &hit_flags);
        if (contact_active)
            return rider_apply_combat_hit(rider, other, side_flags, hit_flags);
        return contact_active;
    }
    if (attacker_body->mode == 1)
    {
        uint32 action_id = (uint16)attacker_body->action_selection;
        if (animation_action_kind(action_id) != 3)
        {
            if (action_id != 16 || animation_instance_is_complete(attacker_body->animation_instance))
                return actor_play_action(16, &attacker_body->model, side_flags | 2);
        }
        return 16;
    }
    return 1;
}

void rider_increment_stat(RIDER_ACTOR *rider, uint32 kind, uint32 side)
{
    uint32 slot = rider->motion.descriptor.state.tag;
    PLAYER_STATISTICS *stats;
    uint8 *counter;
    FUNCTION_MARKER(0x800BFE58, "RASHCDG.BIN");
    if (slot >= cur_session->player_count)
    {
        if (rider->list_node.next)
            return;
        XASSERT(rider->motion.paired_rider != NULL);
        if (!rider->motion.paired_rider)
            return;
        slot = rider->motion.paired_rider->motion.descriptor.state.tag + 2;
    }
    XASSERT(slot < sizeof(player_profiles) / sizeof(player_profiles[0]));
    if (slot >= sizeof(player_profiles) / sizeof(player_profiles[0]))
        return;
    stats = &player_profiles[slot].statistics[side];
    if (kind == 2)
        stats->hit_count = stats->hit_count & 0xFF00 | stats->hit_count + 1 & 0xFF;
    else
    {
        counter = kind == 0 ? &stats->item_transfers : &stats->knockdowns;
        ++*counter;
    }
}

void rider_credit_recent_hits(RIDER_ACTOR *target)
{
    uint32 slot;
    FUNCTION_MARKER(0x800BF51C, "RASHCDG.BIN");
    for (slot = 0; slot < COMBAT_HIT_HISTORY_COUNT; ++slot)
    {
        COMBAT_HIT *hit = &cur_session->race_control.combat_hits[slot];
        uint32 tag;
        if (hit->target != target)
            continue;
        if ((sint32)(cur_session->race_ticks - hit->ticks) >= 240)
            continue;
        rider_increment_stat(hit->attacker, 1, 0);
        rider_increment_stat(target, 1, 1);
        tag = hit->attacker->motion.descriptor.state.tag;
        if (tag > 1)
            tag = 1;
        race_hud.blink[tag][4].toggle_count = 1;
    }
}
