#include <stdlib.h>
#include <string.h>

#include "actors.h"
#include "model.h"
#include "track_map.h"
#include "rider.h"
#include "camera.h"
#include "race.h"
#include "audio.h"
#include "xport.h"
#include "rider_body.h"
#include "animation.h"
#include "session.h"
#include "collision.h"
#include "common.h"
#include "road_route.h"
#include "resource_stream.h"
#include "effects.h"
#include "ambient_actors.h"
#include "passing_actors.h"
#include "race_audio.h"
#include "race_hud.h"

static void update_resume(RIDER_ACTOR *rider);
static uint32 update_steering(RIDER_ACTOR *rider);
static void update_peer_speed_target(RIDER_ACTOR *rider, uint16 other_id);
static void update_peer_target_distance(RIDER_ACTOR *rider, uint16 other_id);
static void update_peer_speed_gap(RIDER_ACTOR *rider, uint16 other_id);
static void update_peer_lateral_target(RIDER_ACTOR *rider, uint16 other_id);
static void update_wait(RIDER_ACTOR *rider, RIDER_EVENT *event, uint32 delta);
static void update_peer_follow_target(RIDER_ACTOR *rider, uint16 other_id);
static uint32 dispatch_finish_events(uint32 mode);
static uint32 update_mission_target(void);
static void update_motion(RIDER_ACTOR *rider, const RIDER_EVENT *contact);
static void update_peer_fight_approach(RIDER_ACTOR *rider, uint16 other_id);
static void update_peer_combat(RIDER_ACTOR *rider, uint16 other_id);
static uint32 prepare_events(uint32 delta, uint32 skip_mask, uint32 *active_out, uint32 *marked_out);
static void update_finish(RIDER_ACTOR *rider, uint32 delta);

RIDER_EVENT *rider_event_at(RIDER_EVENT_QUEUE *queue, uint32 index)
{
    XASSERT(queue && index < RIDER_EVENT_CAPACITY);

    return &queue->packets[index];
}

uint8 rider_event_count(const RIDER_EVENT_QUEUE *queue)
{
    return queue->count;
}

void rider_event_set_count(RIDER_EVENT_QUEUE *queue, uint8 count)
{
    queue->count = count;
}

void rider_events_clear(RIDER_EVENT_QUEUE *queue)
{
    uint32 count;
    FUNCTION_MARKER(0x800BCD10, "RASHCDG.BIN");
    XASSERT(queue);

    count = rider_event_count(queue);
    XASSERT(count <= RIDER_EVENT_CAPACITY);

    memset(queue->packets, 0, count * sizeof(*queue->packets));
    rider_event_set_count(queue, 0);
}

uint32 rider_event_enqueue(RIDER_ACTOR *rider, RIDER_EVENT *event, uint32 mode)
{
    FUNCTION_MARKER(0x800BCA68, "RASHCDG.BIN");
    XASSERT(rider && event);

    uint32 count;
    uint32 search;
    RIDER_EVENT *destination;
    RIDER_EVENT *cursor;
    RIDER_EVENT *records = rider->events.packets;
    SESSION_STATE *session;
    uint32 fight_group_idx;
    uint32 action_id;
    RIDER_EVENT_QUEUE *queue = &rider->events;
    count = rider_event_count(queue);
    XASSERT(count <= RIDER_EVENT_CAPACITY);

    if (((sint32)count) >= 16)
    {
        (rider_event_set_count(queue, (uint8)1));
        memset(rider_event_at(&rider->events, 1), 0, 15 * sizeof(RIDER_EVENT));
    }
    count = ((uint32)rider_event_count(queue) ^ 128) - 128;
    search = rider_event_count(queue);
    destination = &records[count];
    if (count && mode == 1)
    {
        cursor = destination - 1;
        if (cursor->code == event->code && cursor->arg == event->arg)
            return 1;
    }
    else if (count && mode == 2)
    {
        cursor = &records[(count - 1)];
        for (;;)
        {
            if (cursor->code == event->code && cursor->arg == event->arg)
                break;
            --search;
            count = (search & 255 ^ 128) - 128;
            if (((sint32)count) <= 0)
                break;
            cursor = &records[(count - 1)];
        }
        count = (search & 255 ^ 128) - 128;
        if (((sint32)count) > 0)
        {
            if (count == ((uint32)rider_event_count(queue) ^ 128) - 128)
                return 1;
            event->stamp = cursor->stamp;
            do
            {
                ++search;
                *cursor = cursor[1];
                count = ((uint32)rider_event_count(queue) ^ 128) - 128;
                ++cursor;
            } while (((sint32)((search & 255 ^ 128) - 128)) < ((sint32)count));
            *cursor = *event;
            return 1;
        }
        count = ((uint32)rider_event_count(queue) ^ 128) - 128;
        destination = &records[count];
    }
    (rider_event_set_count(queue, ((uint8)(rider_event_count(queue) + 1))));
    session = cur_session;
    *destination = *event;
    destination->timer = (uint16)0;
    destination->stamp = (uint16)0;
    destination->stamp = (uint16)((2180 * session->race_ticks + 0x8000) >> 16 | 0xc000);
    if (rider->motion.input_flags & 0x08000000)
    {
        RIDER_BODY_STATE *body = rider->motion.body;
        XASSERT(body);

        action_id = (uint16)body->action_selection;
        if (animation_action_kind(action_id) == 3)
        {
            fight_group_idx = body->action.group_idx;
            {
                FIGHT_GROUP_HEADER header;
                uint32 field_offset = FIGHT_RECORD_BYTES * fight_group_idx + (uint32)offsetof(FIGHT_GROUP_HEADER, default_clip);
                XASSERT(fight_data.file && field_offset <= fight_data.file_bytes && sizeof(header.default_clip) <= fight_data.file_bytes - field_offset);

                memcpy(&header.default_clip, fight_data.file + field_offset, sizeof(header.default_clip));
                action_id = header.default_clip;
            }
            actor_play_action(action_id, &body->model, 2);
        }
    }
    return 1;
}

void rider_update_target_event(RIDER_ACTOR *rider)
{
    sint32 target_delta_x;
    sint32 target_x_sign_mask;
    sint32 target_delta_z;
    sint32 target_z_sign_mask;

    RIDER_STATE *state = rider->descriptor;
    uint16 identity;

    FUNCTION_MARKER(0x800C1DD4, "RASHCDG.BIN");
    if (state->finish_ticks)
        return;
    if (state->rank >= 248)
        return;

    if (rider->list_node.next)
    {
        const RIDER_BODY_STATE *body = rider->motion.body;
        XASSERT(body);

        if (body->action_flags & 0x10 && body->flags & 0x800000)
        {
            const RIDER_ACTOR *paired = rider->motion.paired_rider;
            XASSERT(paired);

            identity = paired->motion.descriptor.state.tag;
        }
        else
        {
            uint32 actor_identity = rider->motion.descriptor.state.tag;
            const COMBAT_TARGET_CACHE *cache = NULL;
            const RIDER_ACTOR *candidate = NULL;

            if (actor_identity < SESSION_PLAYER_COUNT && actor_identity < cur_session->player_count)
                cache = &session_state.race_control.combat_targets[actor_identity];
            if (cache && cache->target_slot != COMBAT_TARGET_NONE && (sint32)(cur_session->race_ticks - 59) < (sint32)cache->ticks)
            {
                if (actor_pool_state[0].allocation.reservation && cache->target_slot < actor_pool_state[0].capacity && cache->target_slot < RIDER_ACTOR_LIMIT)
                    candidate = &rider_actors[cache->target_slot];
            }
            if (candidate)
            {
                sint32 actor_x;
                sint32 candidate_x;
                sint32 candidate_z;
                sint32 actor_z;
                sint32 x;
                sint32 z;
                sint32 major;
                sint32 minor;
                sint32 diagonal;

                actor_x = rider->motion.spatial.collision.origin.x;
                candidate_x = candidate->motion.spatial.collision.origin.x;
                candidate_z = candidate->motion.spatial.collision.origin.z;
                actor_z = rider->motion.spatial.collision.origin.z;
                x = (target_delta_x = actor_x - candidate_x, target_x_sign_mask = target_delta_x >> 31, ((target_delta_x >> 16) + target_x_sign_mask ^ target_x_sign_mask));
                z = (target_delta_z = actor_z - candidate_z, target_z_sign_mask = target_delta_z >> 31, ((target_delta_z >> 16) + target_z_sign_mask ^ target_z_sign_mask));
                major = x < z ? z : x;
                minor = x < z ? x : z;
                diagonal = minor + (minor >> 1);
                if (major - (major >> 5) - (major >> 7) + (diagonal >> 2) + (diagonal >> 6) >= 2)
                    candidate = NULL;
            }
            identity = candidate ? cache->target_slot : (uint16)rider_find_nearest(rider);
        }
    }
    else
    {
        RIDER_ACTOR *nearest_rider = rider->motion.paired_rider;
        XASSERT(nearest_rider);

        identity = (uint16)rider_find_nearest(nearest_rider);
        const RIDER_BODY_STATE *body = rider->motion.body;
        XASSERT(body);

        if (body->flags & 0x800000)
        {
            const RIDER_ACTOR *paired = rider->motion.paired_rider;
            XASSERT(paired);

            identity = paired->motion.descriptor.state.tag;
        }
    }

    uint32 queued = rider_event_count(&rider->events);
    XASSERT(queued <= RIDER_EVENT_CAPACITY);

    const RIDER_EVENT *history_event = queued ? rider_event_at(&rider->events, queued - 1) : NULL;
    if (!history_event || history_event->code != 16 || history_event->arg != identity)
    {
        RIDER_EVENT packet = {0};
        packet.code = (uint16)16;
        packet.arg = identity;
        rider_event_enqueue(rider, &packet, 2);
    }
}

uint32 rider_reset_finish_events(RIDER_ACTOR *actor_rider_owner)
{
    FUNCTION_MARKER(0x800BC7CC, "RASHCDG.BIN");
    uint32 count = rider_event_count(&actor_rider_owner->events);
    XASSERT(count <= RIDER_EVENT_CAPACITY);

    uint32 flags = actor_rider_owner->motion.input_flags;
    RIDER_BODY_STATE *body = actor_rider_owner->motion.body;
    uint32 last, type;
    uint32 had_last = count != 0;
    if (had_last)
        last = rider_event_at(&actor_rider_owner->events, count - 1)->code;
    RIDER_EVENT event = {0};
    if (flags & 0x08000000)
    {
        XASSERT(body);

        type = (uint16)body->action_selection;
        if (animation_action_kind(type) == 3)
        {
            {
                FIGHT_GROUP_HEADER header;
                uint32 field_offset = FIGHT_RECORD_BYTES * (uint32)body->action.group_idx + (uint32)offsetof(FIGHT_GROUP_HEADER, default_clip);
                XASSERT(fight_data.file && field_offset <= fight_data.file_bytes && sizeof(header.default_clip) <= fight_data.file_bytes - field_offset);

                memcpy(&header.default_clip, fight_data.file + field_offset, sizeof(header.default_clip));
                type = header.default_clip;
            }
            actor_play_action(type, &body->model, 2);
        }
    }
    rider_events_clear(&actor_rider_owner->events);
    event.code = (uint16)2;
    event.arg = (uint16)224;
    rider_event_enqueue(actor_rider_owner, &event, 1);
    if (had_last && (last == 0 || last == 18))
    {
        event.code = ((uint16)last);
        event.arg = (uint16)((last == 18) ? ((sint32)((uint16)actor_rider_owner->motion.descriptor.state.tag)) : 224);
        uint32 enqueue_status = rider_event_enqueue(actor_rider_owner, &event, 0);
        actor_rider_owner->events.control_timer = (uint16)0;
        actor_rider_owner->contact.blend_phase = 0;
        return enqueue_status;
    }
    actor_rider_owner->events.control_timer = (uint16)0;
    actor_rider_owner->contact.blend_phase = 0;
    return 18;
}

static void update_events(uint32 delta, uint32 skip_mask, uint32 active_mask)
{
    sint32 count = actor_pool_state[0].active_count;
    sint32 index;
    FUNCTION_MARKER(0x800BA4CC, "RASHCDG.BIN");
    if (count <= 0)
        return;
    index = 0;
    do
    {
        uint32 bit = 1u << (index & 31);
        if (!(skip_mask & bit))
        {
            XASSERT(actor_pool_state[0].allocation.reservation && (uint32)index < actor_pool_state[0].capacity && (uint32)index < RIDER_ACTOR_LIMIT);

            RIDER_ACTOR *rider = &rider_actors[index];
            RIDER_BODY_STATE *secondary = rider->motion.body;
            RIDER_STATE *descriptor = rider->descriptor;
            uint32 slot = ((sint8)rider_event_count(&rider->events));
            if (slot)
            {
                RIDER_EVENT *contact = rider_event_at(&rider->events, slot - 1);
                uint32 actor_id = rider->motion.descriptor.state.tag;
                uint32 players = cur_session->player_count;
                uint32 state = contact->code;
                uint16 other_id = contact->arg;
                if (actor_id >= players && other_id < players && state >= 14 && state < 17)
                {
                    XASSERT(other_id < COLLISION_PLAYER_MASK_COUNT);

                    collision_state.pending_player_interactions[other_id] |= (uint16)(1u << (actor_id - 1 & 31));
                }
                switch (state)
                {
                    case 1:
                        rider_body_require(secondary);
                        if (!(secondary->flags & 0x40))
                        {
                            if (contact->timer || actor_id < players && (descriptor->kind_flags & 15) == 2 && session_state.race_control.outcome_flags & 0x1F)
                            {
                                RIDER_ACTOR *linked;
                                update_wait(rider, contact, delta);
                                linked = rider->motion.paired_rider;
                                if (linked && contact->code == 4)
                                {
                                    uint32 linked_slot = ((sint8)rider_event_count(&linked->events));
                                    if (linked_slot)
                                        update_wait(linked, rider_event_at(&linked->events, linked_slot - 1), delta);
                                }
                            }
                            else if (secondary->flags & 0x40)
                            {
                                update_resume(rider);
                            }
                        }
                        else
                        {
                            update_resume(rider);
                        }
                        break;
                    case 2:
                        update_motion(rider, contact);
                        break;
                    case 4:
                        if (!(active_mask & bit) && rider->motion.input_flags & 0x08000000)
                        {
                            update_steering(rider);
                        }
                        break;
                    case 5:
                        update_peer_speed_target(rider, other_id);
                        break;
                    case 6:
                        update_peer_follow_target(rider, other_id);
                        break;
                    case 7:
                        update_peer_speed_gap(rider, other_id);
                        break;
                    case 8:
                        update_peer_lateral_target(rider, other_id);
                        break;
                    case 9:
                        update_peer_fight_approach(rider, other_id);
                        break;
                    case 16:
                        update_peer_combat(rider, other_id);
                        break;
                    case 17:
                        update_peer_target_distance(rider, other_id);
                        break;
                    case 18:
                        update_finish(rider, delta);
                        break;
                    default:
                        break;
                }
                contact->stamp = (uint16)(contact->stamp & 0x7FFF);
            }
        }
        ++index;
    } while (index < (sint32)actor_pool_state[0].active_count);
}

uint32 rider_events_step_frame(uint32 delta)
{
    uint32 inactive_out = 0;
    uint32 active_out = 0;
    uint32 marked_out = 0;
    uint32 finished_mask = 0;
    uint32 index;
    FUNCTION_MARKER(0x800B941C, "RASHCDG.BIN");
    for (index = 0; index < cur_session->player_count; ++index)
    {
        XASSERT(index < 2);

        RIDER_ACTOR *actor = rider_actor_roots.players[index];
        XASSERT(actor);

        RIDER_BODY_STATE *secondary = actor->motion.body;
        rider_body_require(secondary);
        uint32 finished = 0;
        if (secondary->action_flags & 0x10)
        {
            RIDER_ACTOR *linked = actor->motion.paired_rider;
            XASSERT(linked);

            RIDER_BODY_STATE *linked_secondary = linked->motion.body;
            rider_body_require(linked_secondary);
            linked_secondary->flags &= 0xFDFFFFFF;
            if (secondary->mode < 2 && animation_action_kind((uint16)linked_secondary->action_selection) == 8 && !actor->motion.spatial.speed && !cur_session->mission_phase)
                rider_restore_participation(actor, 1);
        }
        if (actor->descriptor->finish_ticks || actor->descriptor->rank >= 0xF8)
            finished = 1u << (index & 31);
        finished_mask |= finished;
        SESSION_STATE *finish_session = cur_session;
        if (finished_mask == (1u << (finish_session->player_count & 31)) - 1)
        {
            sint32 timer = session_state.race_control.transition_ticks;
            CAMERA *player = &cameras[index];
            if (timer < 0)
                timer = 0;
            timer += delta;
            session_state.race_control.transition_ticks = timer;
            if (player->effect_flags & 8 || timer >= (sint32)session_state.race_control.completion_delay)
            {
                if (session_state.race_control.demo_mode)
                    finish_session->mode = 2;
                else
                {
                    race_results_complete();
                    cur_session->mode = 6;
                }
                audio_levels_suspend(1);
            }
        }
    }
    rider_collect_inactive(&inactive_out);
    prepare_events(delta, inactive_out, &active_out, &marked_out);
    update_events(delta, inactive_out, active_out);
    rider_update_peer_responses(delta, inactive_out, marked_out);
    for (index = 0; index < cur_session->player_count; ++index)
    {
        XASSERT(index < 2);

        RIDER_ACTOR *actor = rider_actor_roots.players[index];
        XASSERT(actor);

        RIDER_BODY_STATE *secondary = actor->motion.body;
        rider_body_require(secondary);
        RIDER_ACTOR *linked;
        if (secondary->action_flags & 0x10)
        {
            linked = actor->motion.paired_rider;
            XASSERT(linked);

            uint32 queued = rider_event_count(&linked->events);
            XASSERT(queued <= RIDER_EVENT_CAPACITY);

            const RIDER_EVENT *contact = queued ? rider_event_at(&linked->events, queued - 1) : NULL;
            if (contact && contact->code == 16)
                update_peer_combat(linked, contact->arg);
        }
        linked = actor->motion.paired_rider;
        if (linked && cur_session->mission_phase == 2)
        {
            uint32 queued = rider_event_count(&linked->events);
            XASSERT(queued <= RIDER_EVENT_CAPACITY);

            const RIDER_EVENT *last = queued ? rider_event_at(&linked->events, queued - 1) : NULL;
            if (last && last->code == 18)
                update_finish(linked, delta);
        }
    }
    return 0;
}

static void update_resume(RIDER_ACTOR *rider)
{
    sint32 camera_delta_x;

    sint32 camera_delta_z;

    RIDER_BODY_STATE *secondary = rider->motion.body;
    uint32 action_code = (uint16)secondary->action_selection;
    uint32 action_kind = animation_action_kind(action_code);
    FUNCTION_MARKER(0x80092AD4, "RASHCDG.BIN");
    if (!action_kind && action_code)
    {
        ANIMATION_INSTANCE *linked;
        uint32 i;
        rider->motion.model.transform_mode = 0;
        rider_pop_event(rider);
        secondary->flags &= 0xFFFE7FBF;
        rider_reset_motion(rider);
        rider->motion.mode_flags |= 0x08000000;
        if (rider->motion.descriptor.state.tag >= cur_session->player_count)
        {
            uint32 dx = (camera_delta_x = rider->motion.spatial.position.x - cameras[0].spatial.position.x, (uint32)((sint32)(camera_delta_x < 0 ? (0 - ((uint32)camera_delta_x)) : (uint32)camera_delta_x)));
            uint32 dz = (camera_delta_z = rider->motion.spatial.position.z - cameras[0].spatial.position.z, (uint32)((sint32)(camera_delta_z < 0 ? (0 - ((uint32)camera_delta_z)) : (uint32)camera_delta_z)));
            if (((sint32)(dx + dz - ((dx < dz) ? dx : dz) / 2)) > 0x780000)
            {
                rider_align_road_heading(rider);
                for (i = 0; i < 9; ++i)
                {
                    rider->motion.spatial.world_basis.values[i] = rider->motion.spatial.collision.basis.values[i];
                }

                rider->motion.spatial.direction.x = rider->motion.spatial.collision.basis.values[6];
                rider->motion.spatial.direction.y = rider->motion.spatial.collision.basis.values[7];
                rider->motion.spatial.direction.z = rider->motion.spatial.collision.basis.values[8];
                rider->pose.support_n[0] = rider->motion.spatial.collision.basis.values[0];
                rider->pose.support_n[1] = rider->motion.spatial.collision.basis.values[1];
                rider->pose.support_n[2] = rider->motion.spatial.collision.basis.values[2];
            }
        }
        const ROAD_PIECE *resume_piece = rider->motion.spatial.route.state.piece_ref;
        XASSERT(resume_piece);

        vector3_add_scaled(resume_piece->origin.values, (rider->motion.spatial.world_basis.values + 6), 0x1E0000, rider->contact.target_pos.values);
        linked = rider->motion.animation_instance;
        if (linked)
        {
            linked->flags = 0;
            animation_pool.active_count -= 1;
        }
        rider->motion.animation_instance = NULL, 1;
    }
    return;
}

static uint32 update_steering(RIDER_ACTOR *rider)
{
    SESSION_STATE *session = cur_session;
    RIDER_STATE *descriptor = rider->descriptor;
    uint32 outcome_flags = session_state.race_control.outcome_flags;
    uint32 tag_idx = 0;
    uint32 enabled;
    uint32 descriptor_flags;
    FUNCTION_MARKER(0x800BA7FC, "RASHCDG.BIN");
    if (((sint32)session->race_ticks) < 900 || descriptor->flags & 1)
    {
        sint32 zero_based_tag = rider->motion.descriptor.state.tag - 1;
        tag_idx = zero_based_tag < 0 ? 0 : (uint32)zero_based_tag;
    }
    enabled = outcome_flags & 1 || (descriptor->kind_flags & 15) == 2 && outcome_flags & 4;
    if (!enabled && session->mission_phase >= 4)
        enabled = ((uint8)(rider->motion.descriptor.state.tag >> 1) - 1 & 1) != 0;
    if (!enabled)
        enabled = tag_idx & 1;
    if (enabled)
    {
        sint32 steer_offset;
        if (!(session->race_mode & 1) || !(outcome_flags & 1) && ((descriptor->kind_flags & 15) != 2 || !(outcome_flags & 4)))
        {
            const ROAD_PIECE *piece = rider->motion.spatial.route.state.piece_ref;
            XASSERT(piece != NULL);
            XASSERT(piece);

            sint32 normal_x_term = piece->normal[0] * rider->contact.target_dir.x;
            sint32 normal_z_term = piece->normal[2] * rider->contact.target_dir.z;
            sint32 direction = ((sint32)((uint32)rider->motion.spatial.road_position.direction)) < 0 ? 0x20000 : -0x20000;
            steer_offset = (((sint32)((uint32)normal_x_term << 4)) >> 16) + (((sint32)((uint32)normal_z_term << 4)) >> 16) < 0 ? -direction : direction;
        }
        else
        {
            sint32 offset = ((sint16)rider->contact.side_speed) * 32;
            steer_offset = ((uint16)((uint16)rider->motion.spatial.surface_contact.state.band.kind)) == 4 ? ((sint32)(((uint32)rider->motion.spatial.route.state.lateral) - ((uint32)offset))) : offset;
        }
        rider_apply_contact_blend(rider, NULL, &rider->contact.target_dir, &steer_offset, 1);
        rider->events.control_timer = (uint16)1;
        rider->contact.blend_phase = 0x10000;
        descriptor_flags = descriptor->flags | 4;
    }
    else
    {
        rider->events.control_timer = (uint16)0;
        descriptor_flags = descriptor->flags & 0xFB;
    }
    descriptor->flags = ((uint8)descriptor_flags);
    return descriptor_flags;
}

static void update_peer_speed_target(RIDER_ACTOR *rider, uint16 other_id)
{
    RIDER_ACTOR *other;
    sint32 delta;
    FUNCTION_MARKER(0x800BB280, "RASHCDG.BIN");
    if (other_id == 224)
        return;
    if (rider->motion.mode_flags & 0x600)
        return;
    XASSERT(actor_pool_state[0].allocation.reservation && (uint32)other_id < actor_pool_state[0].capacity && (uint32)other_id < RIDER_ACTOR_LIMIT);

    other = &rider_actors[other_id];
    delta = (rider->motion.spatial.race_progress - ((uint32)other->motion.spatial.race_progress)) << 4;
    if (!rider_peer_clearance_allowed(rider, other, delta))
    {
        rider_pop_event(rider);
        return;
    }
    if (((sint32)rider_ai_tuning.interaction[5]) < delta)
    {
        uint32 target_speed = rider->speed.target_speed;
        if (rider->motion.spatial.participation_flags.parts.active_flags & 2)
            target_speed = rider->physics->max_speed;
        rider->speed.target_speed = target_speed;
        if (!(rider->motion.state_flags & 0x80000))
        {
            rider->speed.target_distance = delta;
            rider->speed.target_speed_sq = ((uint32)fixed_mul(target_speed, target_speed));
            rider->motion.state_flags &= 0xFFF7FFFF;
        }
        return;
    }
    {
        uint32 queued = rider_event_count(&rider->events);
        XASSERT(queued <= RIDER_EVENT_CAPACITY);

        RIDER_EVENT *record = queued >= 2 ? rider_event_at(&rider->events, queued - 2) : NULL;
        if (record && record->code == 7 && record->arg == other_id)
        {
            uint32 other_queued = rider_event_count(&other->events);
            XASSERT(other_queued <= RIDER_EVENT_CAPACITY);

            if (other_queued)
            {
                uint16 type = rider_event_at(&other->events, other_queued - 1)->code;
                record->code = type;
                if ((uint16)(type - 4) < 2)
                {
                    rider_pop_event(rider);
                    return;
                }
            }
        }
    }
    rider->speed.target_speed = other->speed.target_speed;
    if (!(rider->motion.state_flags & 0x80000))
    {
        rider->speed.target_distance = other->speed.target_distance;
        rider->motion.state_flags &= 0xFFF7FFFF;
        rider->speed.target_speed_sq = other->speed.target_speed_sq;
    }
    return;
}

static void update_peer_target_distance(RIDER_ACTOR *rider, uint16 other_id)
{
    sint32 peer_progress_delta;

    RIDER_ACTOR *other;
    const ACTOR_SPATIAL *comparison;
    sint32 target_distance;
    FUNCTION_MARKER(0x800BBEBC, "RASHCDG.BIN");
    if (other_id == 224)
        return;
    if (rider->motion.mode_flags & 0x7FF)
        return;
    XASSERT((actor_pool_state[0].allocation.reservation && (other_id < actor_pool_state[0].capacity)) && (other_id < RIDER_ACTOR_LIMIT));

    other = &rider_actors[other_id];
    comparison = &other->motion.spatial;
    RIDER_BODY_STATE *other_body = other->motion.body;
    rider_body_require(other_body);
    if (other_body->mode >= 3)
        comparison = &other_body->spatial;
    if (comparison->road_position.route_key == rider->motion.spatial.road_position.route_key)
        target_distance = (peer_progress_delta = comparison->road_position.progress - rider->motion.spatial.road_position.progress, (uint32)((sint32)(peer_progress_delta < 0 ? (0 - ((uint32)peer_progress_delta)) : (uint32)peer_progress_delta)));
    else
    {
        sint32 dx = (comparison->position.x - rider->motion.spatial.position.x) >> 16;
        sint32 dz = (comparison->position.z - rider->motion.spatial.position.z) >> 16;
        sint32 maximum = (dx < 0 ? (0 - ((uint32)dx)) : (uint32)dx);
        sint32 minimum = (dz < 0 ? (0 - ((uint32)dz)) : (uint32)dz);
        sint32 mixed;
        if (maximum < minimum)
        {
            sint32 swap = maximum;
            maximum = minimum;
            minimum = swap;
        }
        mixed = minimum + (minimum >> 1);
        target_distance = ((uint32)(maximum - (maximum >> 5) - (maximum >> 7) + (mixed >> 2) + (mixed >> 6))) << 16;
    }
    if (!rider_peer_finish_target_allowed(rider, other, target_distance))
    {
        rider_pop_event(rider);
        return;
    }
    {
        sint32 lateral_offset = (((((sint32)(((uint32)comparison->road_position.direction) ^ ((uint32)rider->motion.spatial.road_position.direction))) < 0) ? ((sint32)(((uint32)comparison->route.state.lateral) + ((uint32)rider->motion.spatial.route.state.lateral))) : ((sint32)(((uint32)comparison->route.state.lateral) - ((uint32)rider->motion.spatial.route.state.lateral)))) >= 0) ? ((sint32)(0 - rider_ai_tuning.interaction[2])) : ((sint32)rider_ai_tuning.interaction[2]);
        VEC3 target_delta;
        uint32 target_distance_mag;
        uint32 target_distance_sq = 0;
        vector3_add_scaled(comparison->position.values, comparison->world_basis.values, lateral_offset, rider->contact.target_pos.values);
        target_delta.x = rider->contact.target_pos.x - rider->motion.spatial.collision.origin.x;
        target_delta.y = rider->contact.target_pos.y - rider->motion.spatial.collision.origin.y;
        target_delta.z = rider->contact.target_pos.z - rider->motion.spatial.collision.origin.z;

        if (((uint32)((sint32)(target_delta.x < 0 ? (0 - ((uint32)target_delta.x)) : (uint32)target_delta.x))) > 0x5A8000 || ((uint32)((sint32)(target_delta.y < 0 ? (0 - ((uint32)target_delta.y)) : (uint32)target_delta.y))) > 0x5A8000 || ((uint32)((sint32)(target_delta.z < 0 ? (0 - ((uint32)target_delta.z)) : (uint32)target_delta.z))) > 0x5A8000)
            target_distance_mag = 0x7FFF0000;
        else
        {
            target_distance_sq += (uint32)(((uint64)(((sint64)target_delta.x) * target_delta.x)) >> 16);
            target_distance_sq += (uint32)(((uint64)(((sint64)target_delta.y) * target_delta.y)) >> 16);
            target_distance_sq += (uint32)(((uint64)(((sint64)target_delta.z) * target_delta.z)) >> 16);

            target_distance_mag = fixed_sqrt12(target_distance_sq) << 2;
        }
        if (!(rider->motion.state_flags & 0x80000))
        {
            rider->speed.target_distance = target_distance_mag;
            rider->speed.target_speed_sq = 0;
            rider->motion.state_flags &= 0xFFF7FFFF;
        }
    }
    return;
}

static void update_peer_speed_gap(RIDER_ACTOR *rider, uint16 other_id)
{
    RIDER_ACTOR *other_actor;
    sint32 delta;
    FUNCTION_MARKER(0x800BBA18, "RASHCDG.BIN");
    if (other_id == 224)
        return;
    if (rider->motion.mode_flags & 0x600)
        return;
    XASSERT(actor_pool_state[0].allocation.reservation && other_id < actor_pool_state[0].capacity && other_id < RIDER_ACTOR_LIMIT);

    other_actor = &rider_actors[other_id];
    delta = (rider->motion.spatial.race_progress - ((uint32)other_actor->motion.spatial.race_progress)) << 4;
    if (!rider_peer_speed_gap_allowed(rider, other_actor, delta))
    {
        if (delta < -((sint32)rider_ai_tuning.interaction[4]))
        {
            RIDER_STATE *state = rider->descriptor;
            RIDER_STATE *other_state = other_actor->descriptor;
            state->event_marks |= (uint8)0x10;
            other_state->event_marks |= (uint8)8;
        }
        rider_pop_event(rider);
        return;
    }
    {
        sint32 response = (((sint32)(((uint32)other_actor->motion.spatial.road_position.direction) ^ ((uint32)rider->motion.spatial.road_position.direction))) < 0 ? ((sint32)((uint32)other_actor->motion.spatial.route.state.lateral + (uint32)rider->motion.spatial.route.state.lateral)) : ((sint32)((uint32)other_actor->motion.spatial.route.state.lateral - (uint32)rider->motion.spatial.route.state.lateral))) < 0 ? ((sint32)rider_ai_tuning.interaction[2]) : ((sint32)(0 - rider_ai_tuning.interaction[2]));
        response = (uint32)response << rider_peer_response_shift(other_actor, rider->motion.descriptor.state.tag, response);
        rider_apply_peer_contact(rider, other_actor, response);
    }
    uint32 target_speed = rider->speed.target_speed;
    if (rider->motion.spatial.participation_flags.parts.active_flags & 2)
    {
        target_speed = (sint32)(rider->physics->max_speed + rider->motion.spatial.speed) / 2;
    }
    rider->speed.target_speed = target_speed;
    rider->speed.target_distance = 0;
    rider->speed.target_speed_sq = 0;
    rider->motion.state_flags &= 0xFFF7FFFF;
    return;
}

static void update_peer_lateral_target(RIDER_ACTOR *rider, uint16 other_id)
{
    RIDER_ACTOR *other;
    FUNCTION_MARKER(0x800BBC20, "RASHCDG.BIN");
    if (other_id == 224)
        return;
    if (rider->motion.mode_flags & 0x600)
        return;
    XASSERT(actor_pool_state[0].allocation.reservation && other_id < actor_pool_state[0].capacity && other_id < RIDER_ACTOR_LIMIT);

    other = &rider_actors[other_id];
    if (!rider_peer_lateral_allowed(rider, other, (rider->motion.spatial.race_progress - ((uint32)other->motion.spatial.race_progress)) << 4))
    {
        rider_pop_event(rider);
        return;
    }
    {
        sint32 response = rider_ai_tuning.interaction[7] + 0x10000;
        if ((((sint32)(((uint32)other->motion.spatial.road_position.direction) ^ ((uint32)rider->motion.spatial.road_position.direction))) < 0 ? ((sint32)((uint32)other->motion.spatial.route.state.lateral + (uint32)rider->motion.spatial.route.state.lateral)) : ((sint32)((uint32)other->motion.spatial.route.state.lateral - (uint32)rider->motion.spatial.route.state.lateral))) > 0)
            response = 0u - response;
        rider_apply_peer_contact(rider, other, response);
    }
    uint32 target_speed = rider->speed.target_speed;
    if (((uint16)rider->motion.spatial.participation_flags.word) & 2)
        target_speed = rider->physics->max_speed;
    rider->speed.target_speed = target_speed;
    rider->speed.target_distance = 0;
    rider->speed.target_speed_sq = 0;
    rider->motion.state_flags &= 0xFFF7FFFF;
    return;
}

void rider_enter_wait(RIDER_ACTOR *rider)
{
    SESSION_STATE *state = cur_session;
    RIDER_BODY_STATE *secondary = rider->motion.body;
    ANIMATION_INSTANCE *animation = rider->motion.animation_instance;
    uint32 options = 0x10;
    RIDER_EVENT *record;
    uint32 i;
    FUNCTION_MARKER(0x80092784, "RASHCDG.BIN");
    if (state->mission_phase >= 2 && secondary->action.attachment_slot != -1)
        rider_item_detach(secondary);
    if (session_state.race_control.extra_actors_enabled && (((uint32)rider->motion.descriptor.state.tag) < state->player_count || rider->motion.spatial.participation_flags.parts.active_flags & 4) && animation_pool.active_count == animation_pool.capacity)
        ambient_evict_farthest();
    if (!animation)
    {
        animation = animation_instance_allocate(&animation_pool, &rider->motion.model);
        rider->motion.animation_instance = animation;
        if (!animation)
        {
            rider_restore_participation(rider, 0);
            return;
        }
    }
    uint32 queued = rider_event_count(&rider->events);
    XASSERT(queued && queued <= RIDER_EVENT_CAPACITY);

    record = rider_event_at(&rider->events, queued - 1);
    record->code = (uint16)1;
    record->arg = (uint16)224;
    record->stamp = ((uint16)((2180 * state->race_ticks + 0x8000) >> 16 | 0xC000));
    secondary->flags = (secondary->flags | 0x40) & 0xBFE67FC7;
    rider->dynamics.control_lock_time = 0;
    model_attach_child(&rider->motion.model, &secondary->model, 2, 0);
    rider->motion.model.transform_mode = 3;
    if (rider->motion.paired_rider && rider->list_node.next)
    {
        RIDER_ACTOR *linked = rider->motion.paired_rider;
        actor_play_action(4, secondary ? &secondary->model : NULL, options);
        if (secondary->action_flags & 0x10 && state->mission_phase != 1)
        {
            XASSERT(linked);

            RIDER_BODY_STATE *linked_secondary = linked->motion.body;
            XASSERT(linked_secondary);

            linked_secondary->spatial.participation_flags.word = linked_secondary->spatial.participation_flags.word & 0xFFFF0000 | (uint16)rider->motion.spatial.participation_flags.word;
            model_attach_child(&rider->motion.model, &linked_secondary->model, 2, 1);
            rider->motion.model.transform_mode = 3;
            linked_secondary->flags = (linked_secondary->flags | 0x40) & 0xBFE67FE7;
            actor_play_action(77, &linked_secondary->model, options);
        }
        linked->dynamics.control_lock_time = 0;
        update_resume(rider);
    }
    else
    {
        sint32 velocity = rider->dynamics.steer_angle;
        animation_instance_set_resource(animation, animation_pool.groups[4]);
        if (((sint16)rider->motion.spatial.participation_flags.parts.active_flags) != 0 && velocity < 0)
            options |= 0x100;
        if (((uint32)((sint32)(velocity < 0 ? (0 - ((uint32)velocity)) : (uint32)velocity))) != 102943)
            options |= 0x8000;
        actor_play_action(0, secondary ? &secondary->model : NULL, options);
    }
    for (i = 0; i < 9; ++i)
    {
        rider->motion.spatial.world_basis.values[i] = rider->motion.spatial.collision.basis.values[i];
    }

    {
        uint32 id = rider->motion.descriptor.state.tag;
        if (id < state->player_count)
        {
            XASSERT(id < CAMERA_COUNT);

            CAMERA *player = &cameras[id];
            race_audio_player_reset_effects(id, 0);
            player->flags &= 0xF5FFFF7F;
            resource_route_bind_position(id, &rider->motion.spatial.road_position);
            return;
        }
    }
}

static void update_wait(RIDER_ACTOR *rider, RIDER_EVENT *event, uint32 delta)
{
    SESSION_STATE *state = cur_session;
    uint32 actor_id = rider->motion.descriptor.state.tag;
    uint32 players = state->player_count;
    uint32 selected = 0;
    uint8 mode = state->race_mode;
    FUNCTION_MARKER(0x800BAA2C, "RASHCDG.BIN");
    if (mode & 1)
    {
        if (actor_id < players)
        {
            RIDER_STATE *descriptor = rider->descriptor;
            if ((descriptor->kind_flags & 0x0F) == 2)
            {
                uint32 flags = session_state.race_control.outcome_flags;
                if (flags & 1)
                {
                    uint32 active = 0;
                    uint32 slot = 0;
                    sint32 index = (*actor_pools[0].last_idx);
                    sint32 rank = rider_compute_race_rank(rider, 0);
                    while (index >= 0)
                    {
                        XASSERT(slot < RIDER_ACTOR_LIMIT && slot < actor_pool_state[0].capacity && actor_pool_state[0].allocation.reservation);

                        RIDER_ACTOR *other = &rider_actors[slot];
                        RIDER_BODY_STATE *other_secondary = other->motion.body;
                        XASSERT(other_secondary);

                        if ((uint16)other->motion.spatial.participation_flags.word && other_secondary->mode - 3 < 2)
                            ++active;
                        --index;
                        ++slot;
                    }
                    uint32 rank_ahead = rank < ((sint32)(actor_pool_state[0].active_count - (active + 1)));
                    if (rank_ahead)
                        return;
                    goto activate_event;
                }
                else if (flags & 2)
                {
                    RACE_HUD_BLINK *player = race_hud.blink[actor_id];
                    session_state.race_control.wait_event_ticks = 0;
                    player[3].anchor_tick = state->race_ticks;
                    session_state.race_control.outcome_flags = flags & 0xFFFFFFFD | 4;
                    player[3].toggle_count = 0;
                    return;
                }
                else if (flags & 4)
                {
                    uint32 stopped = 0;
                    session_state.race_control.wait_event_ticks += delta;
                    uint32 nearest_distance = passing_nearest_geometry_kind_zero(&rider->motion.spatial, &stopped);
                    if (((sint32)nearest_distance) < 0 || ((sint32)race_rules.recovery_wait_ticks[state->difficulty]) < ((sint32)session_state.race_control.wait_event_ticks) || stopped)
                    {
                        uint32 terminal_rank = (uint8)(descriptor->rank + 4) < 2;
                        if (terminal_rank)
                            return;
                        rider_respawn_at_track_offset(rider);
                        goto activate_event;
                    }
                    return;
                }
            }
        }
        return;
    }
    else if (mode == 44 && actor_id >= players)
    {
        RIDER_ACTOR *primary = rider_actor_roots.primary;
        XASSERT(primary);

        sint32 distance = primary->motion.spatial.road_position.progress - (race_rules_checkpoint_progress(3) << 16);
        sint32 magnitude = (distance < 0 ? (0 - ((uint32)distance)) : (uint32)distance);
        if (rider->motion.descriptor.state.geometry_kind < 18)
        {
            if (state->mission_phase == 4 && ((sint32)((uint32)((sint8)race_rules.mission_offset) << 16)) < magnitude)
                selected = 1;
        }
        else
        {
            if ((uint32)state->mission_phase == 1 || (uint32)state->mission_phase == 3)
                selected = 1;
        }
    }
    else
    {
        selected = ((sint32)(27904 * state->race_ticks)) >= ((sint32)(uint32)(event->timer << 16));
    }
    if (!selected)
        return;
activate_event:
{
    uint32 event_stamp;
    if (((sint8)rider_event_count(&rider->events)) >= 2)
        event = (&rider->events.packets[0]);
    event->code = (uint16)4;
    event->timer = (uint16)0;
    event->stamp = (uint16)0;
    event_stamp = (2180 * state->race_ticks + 0x8000) >> 16 | 0xC000;
    event->stamp = ((uint16)event_stamp);
    rider->dynamics.control_lock_time = 0;
    return;
}
}

static void update_peer_follow_target(RIDER_ACTOR *rider, uint16 other_id)
{
    RIDER_ACTOR *other;
    sint32 delta;
    FUNCTION_MARKER(0x800BB5B8, "RASHCDG.BIN");
    if (other_id == 224)
        return;
    if (rider->motion.mode_flags & 0x600)
        return;
    XASSERT(actor_pool_state[0].allocation.reservation && other_id < actor_pool_state[0].capacity && other_id < RIDER_ACTOR_LIMIT);

    other = &rider_actors[other_id];
    if ((rider->descriptor->kind_flags & 0x0F) == 2)
        delta = vector3_dot_offset(other->motion.spatial.collision.origin.values, (rider->motion.spatial.collision.basis.values + 6), rider->motion.spatial.collision.origin.values);
    else
        delta = (rider->motion.spatial.race_progress - ((uint32)other->motion.spatial.race_progress)) << 4;
    if (!rider_peer_follow_allowed(rider, other, delta))
    {
        rider_pop_event(rider);
        return;
    }
    if (delta < ((sint32)(3 * (rider->motion.spatial.speed - (uint32)other->motion.spatial.speed))))
    {
        sint32 relative = other->motion.spatial.route.state.lateral + (uint32)rider->motion.spatial.route.state.lateral;
        sint32 limit;
        sint32 response;
        uint32 kind;
        if (((sint32)(other->motion.spatial.road_position.direction ^ ((uint32)rider->motion.spatial.road_position.direction))) >= 0)
            relative = other->motion.spatial.route.state.lateral - rider->motion.spatial.route.state.lateral;
        uint32 queued = rider_event_count(&rider->events);
        XASSERT(queued <= RIDER_EVENT_CAPACITY);

        const RIDER_EVENT *previous = queued >= 2 ? rider_event_at(&rider->events, queued - 2) : NULL;
        if (previous)
            kind = previous->code;
        limit = previous && kind - 14 < 2 ? 0x20000 : ((sint32)(rider->motion.spatial.collision.half_width + other->motion.spatial.collision.half_width));
        {
            uint32 positive = 0;
            if (limit >= relative)
            {
                if (((sint32)rider_ai_tuning.interaction[5]) >= delta || -limit >= relative)
                    positive = 1;
                else
                {
                    const ROAD_PIECE *piece = rider->motion.spatial.route.state.piece_ref;
                    XASSERT(piece != NULL);
                    XASSERT(piece);

                    positive = (uint32)piece->tangent_angle >> 31 == (uint32)(((sint32)((uint32)rider->motion.spatial.road_position.direction)) > 0);
                }
            }
            if (positive)
                response = rider_ai_tuning.interaction[2];
            else
                response = -((sint32)rider_ai_tuning.interaction[2]);
        }
        if (rider_peer_response_shift(other, rider->motion.descriptor.state.tag, response))
        {
            if (previous && kind - 14 < 3)
                response = -response;
            else
                response = (uint32)response << 1;
        }
        rider_apply_peer_contact(rider, other, response);
    }
    else if (((sint16)rider->events.control_timer) > 0)
    {
        sint32 magnitude = vector3_length(rider->contact.blend_delta.values);
        if (magnitude < 16)
        {
            rider->contact.blend_phase = 0;
            rider->events.control_timer = (uint16)0;
        }
        else
        {
            uint32 ratio = fixed_unsigned_ratio(163840, magnitude);
            uint32 inverse = fixed_unsigned_ratio(magnitude, 163840);
            rider->contact.blend_rate = ratio;
            rider->events.control_timer = ((uint16)(((sint32)(0 - ((inverse << 8) + 0x8000))) >> 16));
        }
    }
    if (((uint16)rider->motion.spatial.participation_flags.word) & 2)
    {
        uint32 flags = rider->motion.state_flags;
        if (other->motion.descriptor.state.tag < cur_session->player_count)
            flags |= 0x200;
        rider->motion.state_flags = flags;
        rider->speed.target_speed = rider->physics->max_speed;
    }
    if (!(rider->motion.state_flags & 0x80000))
    {
        uint32 target_speed_sq = (uint32)fixed_mul(rider->speed.target_speed, rider->speed.target_speed);
        rider->speed.target_distance = delta;
        rider->speed.target_speed_sq = target_speed_sq;
        rider->motion.state_flags &= 0xFFF7FFFF;
    }
    return;
}

static uint32 dispatch_finish_events(uint32 mode)
{
    RIDER_ACTOR *primary = rider_actor_roots.primary;
    SESSION_STATE *state = cur_session;
    RIDER_EVENT event = {0};
    VEC3 primary_body_delta, rider_body_delta;
    uint32 slot = 0;
    uint32 affected = 0;
    sint32 remaining;
    FUNCTION_MARKER(0x800CA05C, "RASHCDG.BIN");
    XASSERT(primary);

    event.code = 18;
    if (mode)
    {
        RIDER_STATE *descriptor = primary->descriptor;
        descriptor->rank = 0xFE;
        descriptor->finish_ticks = state->race_ticks;
    }
    else
    {
        RIDER_ACTOR *linked = primary->motion.paired_rider;
        XASSERT(linked);

        rider_pop_event(linked);
        event.arg = primary->motion.descriptor.state.tag;
        rider_event_enqueue(linked, &event, 0);
        RIDER_BODY_STATE *body = primary->motion.body;
        rider_body_require(body);
        body->action_flags |= 0x10;
    }
    remaining = *actor_pools[0].last_idx;
    while (remaining >= 0)
    {
        XASSERT(actor_pool_state[0].allocation.reservation && slot < actor_pool_state[0].capacity && slot < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[slot];
        RIDER_BODY_STATE *body;
        uint32 type;
        if (!(uint16)rider->motion.spatial.participation_flags.word)
            goto next_rider;
        type = rider->descriptor->kind_flags & 0x0F;
        if (type == 2 || type == (uint32)(primary->descriptor->kind_flags & 0x0F))
            goto next_rider;
        body = rider->motion.body;
        rider_body_require(body);
        if ((uint16)body->action_selection != 64)
            goto next_rider;
        if (mode)
        {
            RIDER_BODY_STATE *primary_body = primary->motion.body;
            sint32 primary_body_distance;
            sint32 alignment_dot;
            sint32 length_product;
            sint32 alignment;
            rider_body_require(primary_body);
            primary_body_delta.x = primary_body->spatial.position.x - body->spatial.position.x;
            primary_body_delta.y = primary_body->spatial.position.y - body->spatial.position.y;
            primary_body_delta.z = primary_body->spatial.position.z - body->spatial.position.z;
            primary_body_distance = vector3_length(primary_body_delta.values);
            if (primary_body_distance <= 0x3FFFF)
            {
                session_state.race_control.completion_delay = 0x50000;
                goto next_rider;
            }
            rider_body_delta.x = rider->motion.spatial.position.x - body->spatial.position.x;
            rider_body_delta.y = rider->motion.spatial.position.y - body->spatial.position.y;
            rider_body_delta.z = rider->motion.spatial.position.z - body->spatial.position.z;
            length_product = (sint32)(((sint64)primary_body_distance * (sint32)vector3_length(rider_body_delta.values)) >> 16);
            alignment_dot = vector3_dot_wide(primary_body_delta.values, rider_body_delta.values);
            alignment = fixed_unsigned_ratio(alignment_dot > 0 ? (uint32)alignment_dot : (uint32)-alignment_dot, length_product > 0 ? (uint32)length_product : (uint32)-length_product);
            if (alignment_dot > 0 && length_product <= 0 || alignment_dot <= 0 && length_product > 0)
                alignment = -alignment;
            if (alignment <= 52427)
                goto next_rider;
            ++affected;
        }
        rider_pop_event(rider);
        event.arg = rider->motion.descriptor.state.tag;
        rider_event_enqueue(rider, &event, 0);
        if (!mode)
        {
            uint32 blend = random_next() & 0x1F;
            sint32 delay_ticks;
            if (blend >= 17)
                blend -= 16;
            delay_ticks = (16 - blend) * race_rules.event_delay_ticks[0] + blend * race_rules.event_delay_ticks[1];
            delay_ticks = delay_ticks < 0 ? (delay_ticks + 15) >> 4 : delay_ticks >> 4;
            rider_event_at(&rider->events, 1)->timer = (uint16)((79u * delay_ticks) >> 14);
        }
    next_rider:
        --remaining;
        ++slot;
    }
    if (affected)
        session_state.race_control.completion_delay = race_rules.event_delay_ticks[0] + 0xA0000;
    return session_state.race_control.completion_delay;
}

static uint32 update_mission_target(void)
{
    RIDER_ACTOR *actor = rider_actor_roots.primary;
    SESSION_STATE *state = cur_session;
    const ROAD_PIECE *piece;
    uint32 target_z;
    sint32 distance;
    FUNCTION_MARKER(0x800C9E74, "RASHCDG.BIN");
    XASSERT(actor);

    distance = ((sint8)race_rules.mission_target_distance) * 65536;
    distance -= actor->motion.spatial.road_position.progress;
    distance = distance + ((uint32)race_rules_checkpoint_progress(state->mission_phase - 1) << 16);
    if (distance > 0xA0000)
    {
        sint32 product;
        piece = actor->motion.spatial.route.state.piece_ref;
        product = actor->descriptor->collision_speed_scale * (sint32)actor->physics->max_speed;
        if (product < 0)
            product += 0x7F;
        actor->speed.target_speed = product >> 7;
        XASSERT(piece);

        target_z = vector3_add_scaled(piece->origin.values, piece->tangent, distance > 0x280000 ? 0x280000 : (uint32)distance, actor->contact.target_pos.values);
        if (distance <= 0x280000)
        {
            actor = rider_actor_roots.primary;
            XASSERT(actor);

            piece = actor->motion.spatial.route.state.piece_ref;
            XASSERT(piece);

            target_z = vector3_add_scaled(actor->contact.target_pos.values, piece->normal, (uint32)((sint8)race_rules.mission_normal_offset) << 16, actor->contact.target_pos.values);
        }
        return target_z;
    }
    actor->speed.target_speed = 0;
    target_z = vector3_add_scaled(actor->motion.spatial.collision.origin.values, actor->motion.spatial.direction.values, actor->motion.spatial.collision.half_length << 3, actor->contact.target_pos.values);
    actor->motion.input_flags |= 0x40000;
    if (!(actor->motion.state_flags & 0x80000))
    {
        actor->speed.target_distance = 0;
        actor->speed.target_speed_sq = 0;
        actor->motion.state_flags &= 0xFFF7FFFF;
    }
    if (state->mission_phase == 2 && actor->motion.spatial.speed <= 0x7FFF)
    {
        RIDER_ACTOR *linked = actor->motion.paired_rider;
        XASSERT(linked);

        uint32 queued = rider_event_count(&linked->events);
        XASSERT(queued <= RIDER_EVENT_CAPACITY);

        if (queued && !rider_event_at(&linked->events, queued - 1)->code)
            return dispatch_finish_events(0);
    }
    return target_z;
}

static void update_motion(RIDER_ACTOR *rider, const RIDER_EVENT *contact)
{
    SESSION_STATE *state = cur_session;
    uint32 actor_id = rider->motion.descriptor.state.tag;
    uint32 actor_type = rider->descriptor->kind_flags & 0x0F;
    RIDER_ACTOR *primary = rider_actor_roots.primary;
    uint32 retained = 0;
    FUNCTION_MARKER(0x800BADB8, "RASHCDG.BIN");
    if (actor_id < state->player_count && (uint32)(state->mission_phase - 1) < 2)
    {
        update_mission_target();
    }
    else if (rider->motion.spatial.speed > 0x8000)
    {
        if (state->mission_phase >= 4)
        {
            XASSERT(primary);

            if (actor_type != (uint32)(primary->descriptor->kind_flags & 0x0F))
            {
                sint32 relative;
                sint32 magnitude;
                uint32 target_speed = (uint32)rider->motion.speed - 0xA0000;
                rider->speed.target_speed = (sint32)target_speed < 0 ? 0 : target_speed;
                relative = rider->motion.spatial.route.state.lateral + (uint32)primary->motion.spatial.route.state.lateral;
                if ((sint32)(rider->motion.spatial.road_position.direction ^ (uint32)primary->motion.spatial.road_position.direction) >= 0)
                    relative = rider->motion.spatial.route.state.lateral - (uint32)primary->motion.spatial.route.state.lateral;
                if (rider->motion.spatial.surface_contact.state.first_surface_ref && !(uint16)(rider->motion.spatial.road_position.route_key >> 16))
                {
                    magnitude = rider->motion.spatial.surface_contact.state.surface_parameter * (sint16)(relative < 0 ? (sint16)(uint16)rider->motion.spatial.surface_contact.state.sides[0].material_word : (sint16)(uint16)rider->motion.spatial.surface_contact.state.sides[1].material_word);
                }
                else
                {
                    magnitude = 0x39999;
                }
                if (relative < 0)
                    magnitude = 0u - magnitude;
                magnitude -= (uint32)((sint16)rider->contact.side_speed) << 5;
                rider_apply_contact_blend(rider, NULL, &rider->contact.target_dir, &magnitude, 1);
                return;
            }
        }
        rider->speed.target_speed = 0;
        if (rider->motion.descriptor.state.tag < cur_session->player_count || actor_type != 2 || contact->arg == 224)
        {
            vector3_add_scaled(rider->motion.spatial.collision.origin.values, rider->motion.spatial.direction.values, ((uint32)fixed_mul(0x80000, rider->motion.spatial.collision.half_length)), rider->contact.target_pos.values);
            rider->motion.input_flags |= 0x40000;
        }
        else
        {
            uint32 slot = contact->arg;
            XASSERT(actor_pool_state[0].allocation.reservation && slot < actor_pool_state[0].capacity && slot < RIDER_ACTOR_LIMIT);

            RIDER_ACTOR *other = &rider_actors[slot];
            sint32 peer_distance = rider_peer_distance(&rider->motion.spatial, other);
            uint32 sign = peer_distance >> 31;
            retained = sign + peer_distance ^ sign;
            if (retained <= 0xFFFF)
                retained = 0x10000;
            if (other->motion.spatial.surface_contact.state.first_surface_ref)
            {
                const ROAD_PIECE *piece = other->motion.spatial.route.state.piece_ref;
                XASSERT(piece);

                if (other->motion.spatial.surface_contact.state.flags & 1)
                    vector3_add_scaled(piece->origin.values, piece->tangent, other->motion.spatial.route.state.progress, rider->contact.target_pos.values);
                else
                {
                    uint32 direction = other->motion.spatial.road_position.direction < 0 ? 0xFFFF0000 : 0x10000;
                    vector3_add_scaled(rider->motion.spatial.position.values, piece->tangent, ((uint32)fixed_mul(direction, rider->motion.spatial.collision.half_length)), rider->contact.target_pos.values);
                }
            }
        }
        if (rider->motion.state_flags & 0x200)
            rider->motion.state_flags &= 0xFFFFFDFF;
        if (!(rider->motion.state_flags & 0x80000))
        {
            rider->speed.target_distance = retained;
            rider->speed.target_speed_sq = 0;
            rider->motion.state_flags &= 0xFFF7FFFF;
        }
    }
    {
        RIDER_BODY_STATE *secondary = rider->motion.body;
        rider_body_require(secondary);
        uint32 secondary_id = (uint16)secondary->action_selection;
        if (contact->stamp & 0x8000 && secondary->mode == 1 && (secondary_id < 26 || secondary_id >= 38) && animation_action_kind(secondary_id) != 3)
        {
            uint32 event = 9;
            SESSION_STATE *action_state = cur_session;
            if (rider->motion.descriptor.state.tag < action_state->player_count)
            {
                if (rider->descriptor->finish_ticks && rider->descriptor->rank < 4 && !action_state->mission_phase)
                    event = 1;
            }
            actor_play_action(event, &secondary->model, 2);
        }
    }
    {
        SESSION_STATE *camera_state = cur_session;
        uint32 camera_slot = rider->motion.descriptor.state.tag;
        if (camera_slot < camera_state->player_count)
        {
            XASSERT(camera_slot < CAMERA_COUNT);

            CAMERA *player = &cameras[camera_slot];
            if (!(player->effect_flags & 0x44) && camera_state->race_mode != 44)
                camera_request_mode(player, 10);
        }
    }
}

static void update_peer_fight_approach(RIDER_ACTOR *rider, uint16 other_id)
{
    RIDER_ACTOR *other;
    sint32 delta;
    FUNCTION_MARKER(0x800BBE00, "RASHCDG.BIN");
    if (other_id == 224)
        return;
    XASSERT(actor_pool_state[0].allocation.reservation && other_id < actor_pool_state[0].capacity && other_id < RIDER_ACTOR_LIMIT);

    other = &rider_actors[other_id];
    delta = (rider->motion.spatial.race_progress - ((uint32)other->motion.spatial.race_progress)) << 4;
    if (rider_peer_action_allowed(rider, other, delta) && (sint32)((uint32)((sint32)(delta < 0 ? (0 - ((uint32)delta)) : (uint32)delta))) < ((sint32)rider_ai_tuning.interaction[8]))
        rider_update_peer_fight(rider, other);
    update_peer_lateral_target(rider, other_id);
}

static void update_peer_combat(RIDER_ACTOR *rider, uint16 other_id)
{
    RIDER_BODY_STATE *rider_body = rider->motion.body;
    RIDER_ACTOR *other = NULL;
    uint32 has_peer_id = other_id != 224;
    uint32 action_setup = 0;
    uint32 hit_pending = 0;
    uint32 hit_flags;
    sint32 forward_offset;
    sint32 lateral_offset;

    uint32 peer_response_flags;
    uint32 paired_side_flags;
    FUNCTION_MARKER(0x800C035C, "RASHCDG.BIN");
    if (has_peer_id && actor_pool_state[0].allocation.reservation && other_id < actor_pool_state[0].capacity && other_id < RIDER_ACTOR_LIMIT)
        other = &rider_actors[other_id];
    hit_flags = (rider->descriptor->action & 0x40) ? 32 : 0;
    if (!(rider->motion.input_flags & 0x08000000) && !(rider_body_require(rider_body)->action_flags & 0x40))
    {
        if ((uint16)rider_body->action_selection - 30 < 8u)
        {
            rider_body_finish_item_action(rider_body);
            return;
        }
        if (animation_action_kind((uint16)rider_body->action_selection) == 3)
            hit_pending = rider_update_fight_step(rider);
        else
        {
            XASSERT(!has_peer_id || other);

            rider_begin_peer_fight(rider, other);
            action_setup = 1;
        }
        if (!has_peer_id)
            return;
    }
    else if (!has_peer_id)
        return;
    XASSERT(other);

    forward_offset = vector3_dot_offset(rider->motion.spatial.collision.origin.values, other->motion.spatial.collision.basis.values + 6, other->motion.spatial.collision.origin.values);
    if (cur_session->mission_phase == 3 && other->motion.descriptor.state.tag < cur_session->player_count)
        peer_response_flags = 5;
    else
        peer_response_flags = rider_peer_action_allowed(rider, other, 0 - ((uint32)forward_offset));
    {
        if (rider->motion.spatial.road_position.route_key == other->motion.spatial.road_position.route_key && (!(rider->motion.spatial.road_position.route_key >> 16) || rider->motion.spatial.route.state.segment_ref == other->motion.spatial.route.state.segment_ref))
        {
            lateral_offset = rider->motion.spatial.route.state.lateral - (uint32)other->motion.spatial.route.state.lateral;
            if (other->motion.spatial.road_position.direction < 0)
                lateral_offset = 0 - ((uint32)lateral_offset);
        }
        else
            lateral_offset = vector3_dot_offset(rider->motion.spatial.position.values, other->motion.spatial.world_basis.values, other->motion.spatial.position.values);
    }
    paired_side_flags = 0;
    if (rider_body_require(other->motion.body)->action_flags & 0x10)
    {
        RIDER_ACTOR *paired = other->motion.paired_rider;
        if (paired != rider)
        {
            XASSERT(paired);

            if (rider_body_require(paired->motion.body)->mode < 2)
                paired_side_flags = lateral_offset > 0 ? 2 : 0;
        }
    }
    if (rider->motion.input_flags & 0x08000000 || rider_body_require(rider_body)->action_flags & 0x40)
    {
        if (animation_action_kind((uint16)rider_body_require(rider_body)->action_selection) == 3)
            hit_pending = rider_update_fight_step(rider);
        if (peer_response_flags & 4 || rider_resolve_peer_fight(rider, other, forward_offset, peer_response_flags | paired_side_flags))
        {
            if (!(rider->motion.mode_flags & 0x600) && rider->motion.input_flags & 0x08000000)
                rider_update_close_peer(rider, other, forward_offset);
            if ((uint16)rider_body_require(rider_body)->action_selection - 30 < 8u)
                return;
        }
        else
            return;
    }
    if (!peer_response_flags)
        return;
    if (peer_response_flags & 4)
    {
        uint32 moving_pair = 0;
        if (other->motion.speed >= 6553 && rider_body_require(other->motion.body)->mode == 1)
        {
            RIDER_ACTOR *paired = other->motion.paired_rider;
            XASSERT(paired);

            moving_pair = rider_body_require(paired->motion.body)->mode == 1;
        }
        if (!moving_pair && (sint32)(forward_offset < 0 ? (0 - ((uint32)forward_offset)) : (uint32)forward_offset) <= 983039)
        {
            rider->speed.target_speed = 0;
            rider->motion.state_flags |= 0x80000;
            other->descriptor->rank = 0xFE;
            if (!other->descriptor->finish_ticks)
            {
                if (rider_body_require(other->motion.body)->mode < 2)
                    rider_begin_finish(other, 9);
                other->descriptor->finish_ticks = cur_session->race_ticks;
            }
            other->speed.target_speed = 0;
            other->motion.state_flags |= 0x80000;
            return;
        }
    }
    if (paired_side_flags)
    {
        RIDER_ACTOR *paired = other->motion.paired_rider;
        XASSERT(paired);

        lateral_offset = lateral_offset - other->motion.spatial.collision.half_width - paired->motion.spatial.collision.half_width;
    }
    if ((sint32)(lateral_offset < 0 ? (0 - ((uint32)lateral_offset)) : (uint32)lateral_offset) > 2 * (sint32)rider_ai_tuning.interaction[9] || (sint32)(forward_offset < 0 ? (0 - ((uint32)forward_offset)) : (uint32)forward_offset) > 45875)
        return;
    {
        uint32 side_flags = lateral_offset > 0 ? 0x100 : 0;
        if (paired_side_flags)
            other = other->motion.paired_rider;
        if ((rider->motion.input_flags & 0x08000000 || rider_body_require(rider_body)->action_flags & 0x40) && animation_action_kind((uint16)rider_body_require(rider_body)->action_selection) != 3)
        {
            rider_prepare_fight_action(rider, side_flags);
            action_setup = 1;
        }
        if (action_setup && rider->descriptor->inventory.selected_amount && rider->descriptor->action & 0x80 && rider_body->action.attachment_slot != -1)
        {
            hit_flags |= 0x100;
            if (rider_check_fight_contact(rider, other, lateral_offset, forward_offset, &hit_flags))
            {
                rider->descriptor->inventory.selected_amount -= 1;
                rider->descriptor->inventory.packed_amounts &= ~(0x0Fu << (4u * rider->descriptor->inventory.selected_item & 31));
                rider->descriptor->inventory.packed_amounts |= (rider->descriptor->inventory.selected_amount & 0x0F) << (4u * rider->descriptor->inventory.selected_item & 31);
            }
            hit_flags &= 0xFFFFFEFF;
        }
        if (rider->descriptor->action == 32)
            rider_transfer_peer_item(rider, other, side_flags, &hit_flags);
        if (hit_pending && rider_check_fight_contact(rider, other, lateral_offset, forward_offset, &hit_flags))
        {
            XASSERT(other);

            rider_apply_combat_hit(rider, other, side_flags, hit_flags);
            return;
        }
    }
    return;
}

static uint32 prepare_events(uint32 delta, uint32 skip_mask, uint32 *active_out, uint32 *marked_out)
{
    uint32 count = actor_pool_state[0].active_count;
    uint32 index;
    FUNCTION_MARKER(0x800BA304, "RASHCDG.BIN");
    if ((sint32)count <= 0)
        return 0x80060000;
    for (index = 0; (sint32)index < (sint32)count; ++index, count = actor_pool_state[0].active_count)
    {
        uint32 bit = 1u << (index & 31);
        uint32 state;
        if (skip_mask & bit)
            continue;
        XASSERT(actor_pool_state[0].allocation.reservation && (uint32)index < actor_pool_state[0].capacity && (uint32)index < RIDER_ACTOR_LIMIT);

        RIDER_ACTOR *rider = &rider_actors[index];
        uint32 queued = rider_event_count(&rider->events);
        XASSERT(queued <= RIDER_EVENT_CAPACITY);

        const RIDER_EVENT *packet = queued ? rider_event_at(&rider->events, queued - 1) : NULL;
        if (packet)
            state = packet->code;
        if (rider->motion.state_flags & 0x200)
            *marked_out |= bit;
        if (packet && state - 3 < 15)
        {
            rider_update_target_speed(rider, delta);
            if (state < 4 || !rider_update_route_target(rider))
                continue;
            *active_out |= bit;
            if (state < 5)
                continue;
            if (rider->descriptor->finish_ticks || rider->descriptor->rank >= 0xF8)
                continue;
            rider_pop_event(rider);
        }
        else
        {
            if (rider->descriptor->finish_ticks && rider->motion.spatial.speed >= 132 && rider->motion.input_flags & 0x08000000 && ((sint16)rider->motion.spatial.participation_flags.parts.active_flags))
                rider_update_target_speed(rider, delta);
        }
    }
    return (sint32)index < (sint32)count;
}

static void update_finish(RIDER_ACTOR *rider, uint32 delta)
{
    XASSERT(rider);

    SESSION_STATE *race = cur_session;
    RIDER_BODY_STATE *body = rider->motion.body;
    rider_body_require(body);
    RIDER_ACTOR *source = rider;
    uint32 linked_mode = body->action_flags >> 5 & 1;
    uint32 player = rider->motion.descriptor.state.tag < race->player_count;
    uint32 blocked = 0;
    uint32 far = 0;
    sint32 distance;
    FUNCTION_MARKER(0x80092E04, "RASHCDG.BIN");
    if (linked_mode)
    {
        RIDER_ACTOR *owner = body->rider;
        XASSERT(owner);

        source = owner->motion.paired_rider;
        XASSERT(source);
    }
    if (race->mission_phase == 2)
    {
        if (player)
        {
            RIDER_STATE *descriptor = source->descriptor;
            if (!descriptor->finish_ticks && descriptor->rank < 0xF8)
            {
                dispatch_finish_events(1);
                return;
            }
            {
                (void)descriptor->finish_ticks;
                return;
            }
        }
        else
        {
            uint32 queued = rider_event_count(&source->events);
            XASSERT(queued && queued <= RIDER_EVENT_CAPACITY);

            RIDER_EVENT *event_contact = rider_event_at(&source->events, queued - 1);
            if (event_contact->timer)
            {
                uint32 step = ((sint32)(300 * delta)) >> 16;
                if (((sint32)(event_contact->timer - step)) > 0)
                {
                    event_contact->timer = ((uint16)(event_contact->timer - step));
                    {
                        (void)step;
                        return;
                    }
                }
                event_contact->timer = (uint16)0;
            }
            else
            {
                RIDER_ACTOR *current = rider_actor_roots.primary;
                XASSERT(current);

                if (current->descriptor->finish_ticks || current->descriptor->rank >= 0xF8)
                {
                    RIDER_BODY_STATE *current_body = current->motion.body;
                    rider_body_require(current_body);
                    sint32 dx = (body->spatial.position.x - current_body->spatial.position.x) >> 16;
                    sint32 dz = (body->spatial.position.z - current_body->spatial.position.z) >> 16;
                    uint32 major = (dx < 0 ? (0 - ((uint32)dx)) : (uint32)dx);
                    uint32 minor = (dz < 0 ? (0 - ((uint32)dz)) : (uint32)dz);
                    if (major < minor)
                    {
                        uint32 swap = major;
                        major = minor;
                        minor = swap;
                    }
                    if (major - (major >> 5) - (major >> 7) + ((minor + (minor >> 1)) >> 2) + ((minor + (minor >> 1)) >> 6) < 25)
                        session_state.race_control.completion_delay = 0x20000;
                }
            }
        }
    }
    if (!((sint16)((uint16)body->spatial.participation_flags.word)))
    {
        (void)0;
        return;
    }
    if (body->flags & 0x1000 || source->motion.paired_rider && source->list_node.next && !linked_mode || player && session_state.race_control.demo_mode)
        blocked = 1;
    if (!blocked && player && ((sint16)((uint16)source->motion.spatial.participation_flags.word)) && source->motion.spatial.surface_contact.state.flags & 1 && source->motion.mode_flags & 0x100)
    {
        const ROAD_PIECE *track = source->motion.spatial.route.state.piece_ref;
        XASSERT(track);

        uint32 dot = ((sint32)((((sint64)(source->motion.spatial.position.x - track->origin.x)) * (track->side_axis[0] * 16)) >> 16));
        dot += ((uint32)((((sint64)(source->motion.spatial.position.y - track->origin.y)) * (track->side_axis[1] * 16)) >> 16));
        dot += ((uint32)((((sint64)(source->motion.spatial.position.z - track->origin.z)) * (track->side_axis[2] * 16)) >> 16));
        blocked = ((sint32)((0 - (dot >> 31)) ^ dot + (0 - (dot >> 31)))) > 0x10000;
    }
    distance = vector3_distance_estimate((body->spatial.position.x - source->motion.spatial.position.x) >> 16, (body->spatial.position.y - source->motion.spatial.position.y) >> 16, (body->spatial.position.z - source->motion.spatial.position.z) >> 16);
    if (player)
        far = distance >= 201;
    if (!blocked && far && source->motion.input_flags & 0x08000000)
        blocked = 1;
    {
        uint32 type = (uint16)body->action_selection;
        if (animation_action_kind(type) != 8)
        {
            if (type - 69 >= 2)
            {
                (void)0;
                return;
            }
            uint32 animation_complete = animation_instance_is_complete(body->animation_instance);
            if (!animation_complete || !blocked)
            {
                return;
            }
        }
    }
    body->flags &= 0xFFFFEFFF;
    if (blocked)
    {
        RIDER_ACTOR *linked;
        {
            RIDER_ACTOR *recovery_actor = source;
            const ROAD_PIECE *track = body->spatial.route.state.piece_ref;
            XASSERT(track);

            uint32 index;
            uint32 old_negative;
            uint32 old_motion_flags;
            recovery_actor->motion.spatial.participation_flags.word = recovery_actor->motion.spatial.participation_flags.word & 0xFFFF0000 | ((uint16)1);
            body->spatial.route.state.progress = 0;
            body->spatial.route.state.lateral = 0;
            recovery_actor->motion.spatial.route.state.progress = 0;
            recovery_actor->motion.spatial.route.state.lateral = 0;
            recovery_actor->motion.spatial.collision.origin.x = track->origin.x;
            recovery_actor->motion.spatial.collision.origin.y = track->origin.y;
            recovery_actor->motion.spatial.collision.origin.z = track->origin.z;
            for (index = 0; index < 3; ++index)
            {
                recovery_actor->motion.spatial.position.values[index] = recovery_actor->motion.spatial.collision.origin.values[index];
                recovery_actor->motion.spatial.collision.basis.values[6 + index] = track->tangent[index];
                recovery_actor->motion.spatial.collision.basis.values[3 + index] = ((uint16)-track->side_axis[index]);
                recovery_actor->motion.spatial.collision.basis.values[index] = track->normal[index];
            }

            recovery_actor->motion.spatial.route = body->spatial.route;
            recovery_actor->motion.spatial.intersection = body->spatial.intersection;
            road_sync_intersection(&recovery_actor->motion.spatial, &recovery_actor->motion.descriptor, 1, NULL);
            rider_align_road_heading(recovery_actor);
            old_negative = recovery_actor->motion.spatial.world_basis.values[1] < 0;
            for (index = 0; index < 3; ++index)
            {
                recovery_actor->motion.spatial.world_basis.values[6 + index] = recovery_actor->motion.spatial.collision.basis.values[6 + index];
                recovery_actor->motion.spatial.world_basis.values[index] = recovery_actor->motion.spatial.collision.basis.values[3 + index];
                recovery_actor->motion.spatial.world_basis.values[3 + index] = recovery_actor->motion.spatial.collision.basis.values[index];
            }

            if (!old_negative)
            {
                for (index = 0; index < 3; ++index)
                {
                    recovery_actor->motion.spatial.world_basis.values[3 + index] = ((uint16)-recovery_actor->motion.spatial.world_basis.values[3 + index]);
                }
            }
            else
            {
                for (index = 0; index < 3; ++index)
                {
                    recovery_actor->motion.spatial.world_basis.values[index] = ((uint16)-recovery_actor->motion.spatial.world_basis.values[index]);
                }
            }
            for (index = 0; index < 3; ++index)
            {
                recovery_actor->motion.spatial.direction.values[index] = recovery_actor->motion.spatial.collision.basis.values[6 + index];
            }

            {
                const sint16 route_direction[3] = {(uint16)recovery_actor->motion.spatial.direction.x, (uint16)recovery_actor->motion.spatial.direction.y, (uint16)recovery_actor->motion.spatial.direction.z};
                const ROAD_ROUTE route_record = recovery_actor->motion.spatial.route;
                ROAD_POSITION updated_position = recovery_actor->motion.spatial.road_position;
                road_route_update_position(route_direction, &route_record, &updated_position);
                recovery_actor->motion.spatial.road_position = updated_position;
            }
            old_motion_flags = recovery_actor->motion.mode_flags;
            recovery_actor->motion.spatial.movement.x = 0;
            recovery_actor->motion.spatial.movement.y = 0;
            recovery_actor->motion.spatial.movement.z = 0;
            for (index = 0; index < 3; ++index)
            {
                recovery_actor->pose.support_n[2 * index / 2] = recovery_actor->motion.spatial.collision.basis.values[index];
            }

            rider_reset_motion(recovery_actor);
            recovery_actor->motion.mode_flags = recovery_actor->motion.mode_flags | ((old_motion_flags & 0x100) ? 0x100 : 0x900);
            recovery_actor->dynamics.steer_angle = (old_negative ? 0xFFFE6DE1 : 102943);
            recovery_actor->motion.spatial.road_selection.state.side_ref = body->spatial.road_selection.state.side_ref;
            recovery_actor->motion.spatial.road_selection.state.record_ref = body->spatial.road_selection.state.record_ref;
            recovery_actor->motion.spatial.surface_contact = body->spatial.surface_contact;
            recovery_actor->motion.spatial.race_progress = body->spatial.race_progress;
            recovery_actor->motion.spatial.route.state.lateral = 0;
            recovery_actor->motion.spatial.route.state.progress = 0;
            recovery_actor->motion.spatial.surface_contact.state.band.kind = ((uint16)4);
            recovery_actor->motion.spatial.surface_contact.state.band.material = ((uint16)1);
            recovery_actor->motion.spatial.surface_contact.state.flags &= 0xFFFFFFFE;
            road_update_environment_flags(&recovery_actor->motion.model.flags, &recovery_actor->motion.descriptor, &recovery_actor->motion.spatial, &recovery_actor->motion.model);
        }
        linked = source->motion.paired_rider;
        if (linked && source->list_node.next)
        {
            linked->motion.spatial.route = source->motion.spatial.route;
            linked->motion.spatial.intersection = source->motion.spatial.intersection;
            road_sync_intersection(&linked->motion.spatial, &linked->motion.descriptor, 1, NULL);
            linked->motion.spatial.road_position.route_key = source->motion.spatial.road_position.route_key;
            linked->motion.spatial.road_position.direction = source->motion.spatial.road_position.direction;
            linked->motion.spatial.road_position.progress = source->motion.spatial.road_position.progress;
            linked->motion.spatial.road_selection.state.side_ref = source->motion.spatial.road_selection.state.side_ref;
            linked->motion.spatial.road_selection.state.record_ref = source->motion.spatial.road_selection.state.record_ref;
            linked->motion.spatial.surface_contact = source->motion.spatial.surface_contact;
            linked->motion.spatial.route.state.lateral = 0;
            linked->motion.spatial.route.state.progress = 0;
            linked->motion.spatial.surface_contact.state.band.kind = ((uint16)4);
            linked->motion.spatial.surface_contact.state.band.material = ((uint16)1);
            linked->motion.spatial.participation_flags.word = linked->motion.spatial.participation_flags.word & 0xFFFF0000 | ((uint16)1);
            linked->motion.spatial.race_progress = body->spatial.race_progress;
            linked->motion.spatial.surface_contact.state.flags &= 0xFFFFFFFE;
            vector3_add_scaled(source->motion.spatial.position.values, source->motion.spatial.world_basis.values, source->motion.spatial.collision.half_width + linked->motion.spatial.collision.half_width, linked->motion.spatial.position.values);
        }
        if (source->motion.descriptor.state.tag < cur_session->player_count)
        {
            if (!source->descriptor->durability || !source->descriptor->strength_limit)
            {
                rider_begin_finish(source, 8);
                {
                    rider_body_reset_pos(source, body);
                    return;
                }
            }
            else
            {
                uint32 camera_slot = source->motion.descriptor.state.tag;
                XASSERT(camera_slot < CAMERA_COUNT);

                CAMERA *feedback_camera = &cameras[camera_slot];
                feedback_camera->flags = feedback_camera->flags & 0xFF807FF9 | 6;
                camera_reset_follow(feedback_camera);
            }
        }
        {
            rider_enter_wait(source);
            return;
        }
    }
    if (source->descriptor->rank >= 0xF7)
    {
        body->flags &= 0xFFEFFFE7;
        return;
    }
    body->spatial.motion_response.state.parameter = 0x7FFF0000;
    if (far || source->motion.input_flags & 0x02000000 && distance < 3)
    {
        body->flags |= 0x01000800;
    }
    else
    {
        uint32 timer_active = body->flags >> 20 & 1;
        if (timer_active)
        {
            sint32 timer = body->recovery.response.time_left - delta;
            body->recovery.response.time_left = timer;
            if (timer > 0)
                body->flags |= 0x100;
            else
            {
                timer_active = 0;
                body->flags &= 0xFFEFFFFF;
            }
        }
        if (!timer_active)
        {
            ACTOR_DIRECTION recovery_axis;
            ACTOR_DIRECTION recovery_dir;
            if (rider_body_prepare_recovery_axes(body, source, &recovery_axis, &recovery_dir))
            {
                VEC3 anchor_delta;
                uint32 use_fixed_response = 0;
                uint32 distance_sq;
                anchor_delta.x = body->recovery.anchor.x - body->spatial.position.x;
                anchor_delta.y = body->recovery.anchor.y - body->spatial.position.y;
                anchor_delta.z = body->recovery.anchor.z - body->spatial.position.z;
                if (((sint32)(anchor_delta.x < 0 ? (0 - ((uint32)anchor_delta.x)) : (uint32)anchor_delta.x)) <= 5931008 && ((sint32)(anchor_delta.y < 0 ? (0 - ((uint32)anchor_delta.y)) : (uint32)anchor_delta.y)) <= 5931008 && ((sint32)(anchor_delta.z < 0 ? (0 - ((uint32)anchor_delta.z)) : (uint32)anchor_delta.z)) <= 5931008)
                    distance_sq = vector3_length_sq(anchor_delta.values);
                else
                {
                    distance_sq = 0x7FFF0000;
                    use_fixed_response = 1;
                }
                if (linked_mode && ((sint32)distance_sq) <= 0x3FFFF)
                {
                    if (!source->motion.spatial.speed)
                        rider_restore_participation(source, 0);
                }
                else
                {
                    uint32 contact = (body->flags & 0x18) != 0;
                    if (!(body->flags & 0x800) || contact || ((sint32)distance_sq) <= 0x3FFFF)
                    {
                        body->flags &= 0xFFFFF07F;
                        if (contact && (source->motion.spatial.speed || source->motion.spatial.motion_response.state.accumulator))
                        {
                            body->flags &= 0xFFFFFFE7;
                            contact = 0;
                        }
                        if (contact)
                        {
                            if (body->flags & 8)
                            {
                                if (player && (!source->descriptor->durability || !source->descriptor->strength_limit))
                                    rider_begin_finish(source, 8);
                                rider_body_update_recovery_pos(body, &recovery_axis, &recovery_dir, distance_sq, use_fixed_response);
                            }
                            if (body->flags & 0x10)
                                rider_body_update_basis_response(body, &recovery_axis, &recovery_dir, delta);
                        }
                        else
                        {
                            rider_body_update_recovery_approach(body, source, &anchor_delta, distance_sq, use_fixed_response, delta);
                        }
                    }
                }
            }
        }
    }
    if (body->flags & 0x800)
    {
        body->flags &= 0xFFEFFFE7;
        if ((uint32)body->descriptor.state.tag >> 5 == 1 && (body->descriptor.state.tag & 31) < ((sint32)cur_session->player_count))
        {
            RIDER_ACTOR *owner = body->rider;
            XASSERT(owner);

            uint32 camera_slot = owner->motion.descriptor.state.tag;
            XASSERT(camera_slot < CAMERA_COUNT);

            CAMERA *feedback_camera = &cameras[camera_slot];
            feedback_camera->flags &= 0xFFFFFF7F;
        }
    }
    return;
}

void rider_pop_event(RIDER_ACTOR *rider)
{
    FUNCTION_MARKER(0x800BC8DC, "RASHCDG.BIN");
    RIDER_EVENT_QUEUE *queue = &rider->events;
    uint32 count = rider_event_count(queue);
    RIDER_EVENT *last;
    uint32 kind;
    RIDER_STATE *descriptor;
    uint32 target;
    SESSION_STATE *global;
    uint32 index;
    uint32 mask;
    if (!count)
        return;
    XASSERT(count <= RIDER_EVENT_CAPACITY);

    last = rider_event_at(queue, count - 1);
    if ((uint32)last->code - 10 < 7)
    {
        descriptor = rider->descriptor;
        descriptor->behavior_levels = (uint8)(descriptor->behavior_levels & 240);
    }
    if (rider->motion.input_flags & 0x08000000)
    {
        RIDER_BODY_STATE *linked = rider->motion.body;
        rider->dynamics.event_time = 0;
        kind = (uint16)rider_body_require(linked)->action_selection;
        if (animation_action_kind(kind) == 3)
        {
            index = linked->action.group_idx;
            {
                FIGHT_GROUP_HEADER header;
                uint32 field_offset = FIGHT_RECORD_BYTES * index + (uint32)offsetof(FIGHT_GROUP_HEADER, default_clip);
                XASSERT(fight_data.file && field_offset <= fight_data.file_bytes && sizeof(header.default_clip) <= fight_data.file_bytes - field_offset);

                memcpy(&header.default_clip, fight_data.file + field_offset, sizeof(header.default_clip));
                target = header.default_clip;
            }
            actor_play_action(target, &linked->model, 2);
        }
    }
    memset(last, 0, sizeof(RIDER_EVENT));
    count = rider_event_count(queue);
    XASSERT(count && count <= RIDER_EVENT_CAPACITY);

    --count;
    rider_event_set_count(queue, (uint8)count);
    if (!count)
        return;
    last = rider_event_at(queue, count - 1);
    if (last->code != 16)
        return;
    global = cur_session;
    index = last->arg;
    if (index >= global->player_count)
        return;
    if ((uint32)global->race_mode == 36 || (uint32)global->race_mode == 44)
        return;
    mask = collision_state.pending_player_interactions[index];
    if (mask && (mask & (0 - mask)) != mask)
        rider_pop_event(rider);
}

void rider_begin_finish(struct RIDER_ACTOR *rider, uint32 reason)
{
    FUNCTION_MARKER(0x80092C7C, "RASHCDG.BIN");
    RIDER_STATE *descriptor = rider->descriptor;
    uint32 finish_ticks;
    CAMERA *camera;
    uint32 camera_idx;
    rider->motion.input_flags |= 0x08000000;
    finish_ticks = descriptor->finish_ticks;
    session_state.race_control.transition_ticks = 0;
    if (!finish_ticks)
    {
        descriptor->rank = ((uint8)(reason == 9 ? 254 : 255));
        descriptor->finish_ticks = cur_session->race_ticks;
        rider_reset_finish_events(rider);
        if ((uint32)descriptor->rank == 255 && rider_body_require(rider->motion.body)->mode < 2)
        {
            rider_reset_motion(rider);
            rider->motion.mode_flags |= 0x08000000;
        }
    }
    camera_idx = rider->motion.descriptor.state.tag;
    XASSERT(camera_idx < CAMERA_COUNT);

    camera = &cameras[camera_idx];
    if (reason == 10)
    {
        camera->director.active = 1;
        camera_idx = rider->motion.descriptor.state.tag;
        XASSERT(camera_idx < CAMERA_COUNT);

        camera = &cameras[camera_idx];
        camera->effect_flags |= 20;
        return;
    }
    if (!(camera->effect_flags & 4))
        camera_request_mode(camera, reason);
    return;
}
