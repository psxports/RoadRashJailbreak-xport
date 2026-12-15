#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "actors.h"
#include "model.h"
#include "common.h"
#include "track_map.h"
#include "psx.h"
#include "ambient_actors.h"
#include "rider.h"
#include "xport.h"
#include "animation.h"
#include "rider_body.h"
#include "environment.h"
#include "session.h"
#include "road_route.h"
#include "input.h"
#include "race_audio.h"
#include "resource_stream.h"
#include "scene_resources.h"
#include "effects.h"
#include "geometry.h"

static uint32 update_avoidance(struct AMBIENT_ACTOR_STATE *actor);

static uint32 initialize_spawn_movement(AMBIENT_ACTOR_STATE *ambient);

AMBIENT_ACTOR_STATE ambient_actor_states[AMBIENT_ACTOR_LIMIT];
AMBIENT_ACTION ambient_actions[AMBIENT_ACTION_COUNT];
uint16 ambient_animation_words[AMBIENT_ANIMATION_COUNT];

void ambient_actions_init(void)
{
    FUNCTION_MARKER(0x80068500, "RASHCDI.BIN");
    for (uint32 index = 0; index < AMBIENT_ANIMATION_COUNT; ++index)
    {
        ambient_animation_words[index] = (uint16)(0x5000 + index);
    }
    ambient_actions[0] = (AMBIENT_ACTION){73, 0, 0};
    ambient_actions[1] = (AMBIENT_ACTION){230, 0, 0};
    ambient_actions[2] = (AMBIENT_ACTION){230, 0, 0};
    ambient_actions[3] = (AMBIENT_ACTION){50, 4, 0};
    ambient_actions[4] = (AMBIENT_ACTION){70, 0, 0};
    ambient_actions[5] = (AMBIENT_ACTION){69, 0, 0};
}

static void clear_runtime(AMBIENT_ACTOR_STATE *state)
{
    state->descriptor = (ACTOR_DESCRIPTOR){0};
    state->spatial = (ACTOR_SPATIAL){0};
    state->animation_instance = NULL;
    state->action_selection = 0;
    state->action_ticks = 0;
    state->flags = 0;
    state->travel_limit = 0;
    state->travel_distance = 0;
    state->movement_mode = 0;
    state->movement_flags = 0;
    state->profile_idx = 0;
    state->attachment_slot = 0;
    state->contact_flags = 0;
}

void ambient_actor_clear(AMBIENT_ACTOR_STATE *state)
{
    if (state)
        clear_runtime(state);
}

void ambient_actor_reset_all(void)
{
    uint32 index;
    for (index = 0; index < AMBIENT_ACTOR_LIMIT; ++index)
    {
        clear_runtime(&ambient_actor_states[index]);
    }
}

const AMBIENT_ACTOR_PROFILE ambient_actor_profiles[AMBIENT_ACTOR_PROFILE_COUNT] = {
    {0, 225, 227, 228, 87891,  10},
    {1, 72,  230, 228, 43945,  12},
    {1, 72,  227, 236, 58594,  10},
    {1, 72,  230, 228, 73243,  7 },
    {1, 73,  230, 228, 87891,  10},
    {1, 73,  227, 236, 102540, 8 },
    {1, 73,  230, 228, 117188, 7 },
    {1, 224, 227, 228, 58594,  10},
    {1, 224, 230, 236, 87891,  7 },
    {1, 229, 230, 236, 87891,  10},
    {1, 229, 227, 228, 73243,  13},
    {1, 226, 230, 236, 87891,  10},
    {1, 226, 227, 228, 102540, 8 },
    {0, 231, 230, 236, 87891,  10},
    {0, 232, 227, 228, 87891,  10},
    {0, 233, 230, 228, 292972, 10},
    {0, 234, 227, 236, 58594,  10},
    {0, 235, 230, 236, 87891,  10},
    {0, 235, 227, 228, 102540, 8 },
};

static ANIMATION_RESOURCE *ambient_animation_resource(uint32 animation)
{
    uint32 index;

    if (animation < 224)
        index = animation_action_at(animation)->group;
    else
    {
        XASSERT(animation - AMBIENT_ANIMATION_FIRST < AMBIENT_ANIMATION_COUNT);

        index = ambient_animation_words[animation - AMBIENT_ANIMATION_FIRST] >> 12;
    }
    XASSERT(!(index >= ANIMATION_RESOURCE_GROUPS));

    return animation_pool.groups[index];
}

static uint32 begin_animation(AMBIENT_ACTOR_STATE *ambient, uint32 type, uint32 variant, uint32 animation, uint32 speed)
{
    ANIMATION_INSTANCE *object;
    uint32 identity;
    uint32 flags;
    ANIMATION_RESOURCE *set;
    set = ambient_animation_resource(animation);
    object = ambient->animation_instance;
    animation_instance_set_resource(object, set);
    if (type)
    {
        if (type == 2)
        {
            sint32 x = ambient->spatial.position.x;
            const AMBIENT_ACTOR_PROFILE *profile = ambient_actor_profiles + ambient->profile_idx;
            sint32 z = ambient->spatial.position.z;
            animation = profile->reaction_animation;
            actor_play_collision_sound(x, z, NULL, 0);
        }
        else if (type == 1)
            animation = ambient_actor_profiles[ambient->profile_idx].alternate_animation;
        identity = ((animation < 224) ? animation_action_at(animation)->clip_idx : (ambient_animation_words[animation - AMBIENT_ANIMATION_FIRST] & 0xFFF));
        object = ambient->animation_instance;
        animation_instance_play_once(object, identity, variant, speed, 0);
        ambient->movement_flags = (uint8)(ambient->movement_flags | 1);
    }
    else
    {
        animation = 231;
        if (ambient->spatial.surface_contact.state.flags & 1)
            ambient->movement_flags = (uint8)(ambient->movement_flags | 1);
        else
        {
            const AMBIENT_ACTOR_PROFILE *profile;
            ambient->movement_flags = (uint8)(ambient->movement_flags & 0xFE);
            profile = ambient_actor_profiles + ambient->profile_idx;
            animation = profile->loop_animation;
            ambient->spatial.speed = profile->movement_speed;
        }
        set = ambient_animation_resource(animation);
        object = ambient->animation_instance;
        animation_instance_set_resource(object, set);
        identity = ((animation < 224) ? animation_action_at(animation)->clip_idx : (ambient_animation_words[animation - AMBIENT_ANIMATION_FIRST] & 0xFFF));
        object = ambient->animation_instance;
        animation_instance_play_loop(object, identity, variant, speed, 0);
    }
    flags = ambient->flags;
    ambient->action_selection = ambient->action_selection & ~0xFFFF | (uint16)animation;
    flags &= 0xFFFFFFFE;
    ambient->flags = flags;
    return flags;
}

static uint32 update_animation(AMBIENT_ACTOR_STATE *ambient)
{
    uint32 type;
    uint32 flags;
    uint32 variant;
    uint32 animation;
    uint32 speed;
    uint32 transition;
    uint32 complete;
    FUNCTION_MARKER(0x800CAAF0, "RASHCDG.BIN");
    XASSERT(ambient);

    type = (uint8)(ambient->flags >> 8);
    flags = ambient->flags;
    variant = (uint8)(ambient->flags >> 16);
    animation = ambient_actions[type].animation;
    speed = ambient_actor_profiles[ambient->profile_idx].playback_speed;
    if (flags & 1)
        return begin_animation(ambient, type, variant, animation, speed);
    transition = flags >> 29 & 1;
    if (!transition)
        complete = animation_instance_is_complete(ambient->animation_instance);
    else if (flags & 0x40000000)
        complete = 0;
    else
    {
        complete = actor_update_ground_animation(&ambient->model);
        if (complete)
        {
            const AMBIENT_ACTOR_PROFILE *profile = ambient_actor_profiles + ((uint8)ambient->profile_idx);
            uint32 state;
            uint32 selected_speed = profile->movement_speed;
            ambient->movement_flags = (uint8)(ambient->movement_flags & 0xFB);
            ambient->spatial.speed = selected_speed;
            animation = (uint16)ambient->action_selection;
            ambient_actions[3].next_action = (uint16)((animation == 51 || animation == 45 || animation == 61 || animation == 62 || animation == 68 || animation == 57 || animation == 53) ? 4 : 5);
            animation = (uint16)ambient->action_selection;
            state = ambient_actions[3].next_variant;
            ambient_actions[3].next_variant = (uint8)(state & 0xEF | ((animation - 60 < 4 || animation == 44) ? 16 : 0));
            ambient->flags &= 0xDFFFFFFF;
        }
    }
    if (complete)
    {
        if ((uint32)((uint16)ambient->action_selection) == 63)
        {
            ambient->travel_distance = 0;
            ambient->spatial.world_basis.values[1] = (uint16)0;
            ambient->spatial.direction.x = ((uint16)-ambient->spatial.direction.x);
            ambient->spatial.direction.y = ((uint16)-ambient->spatial.direction.y);
            ambient->spatial.direction.z = ((uint16)-ambient->spatial.direction.z);
            ambient->spatial.world_basis.values[6] = ambient->spatial.direction.x;
            ambient->movement_flags = (uint8)(ambient->movement_flags & 0xFD | (((uint32)ambient->movement_flags & 2) ? 0 : 2));
            ambient->spatial.world_basis.values[7] = ambient->spatial.direction.y;
            ambient->spatial.world_basis.values[2] = ((uint16)-ambient->spatial.direction.x);
            ambient->spatial.world_basis.values[8] = ambient->spatial.direction.z;
            ambient->spatial.world_basis.values[0] = ambient->spatial.direction.z;
        }
        {
            const AMBIENT_ACTION *entry = &ambient_actions[type];
            uint32 next_flags = ambient->flags;
            next_flags = (uint32)entry->next_action << 8 | next_flags & 0xFFFF00FF | 1;
            ambient->flags = next_flags;
            next_flags = next_flags & 0xFF00FFFF | entry->next_variant << 16;
            ambient->flags = next_flags;
        }
    }
    if (!transition && type - 4 >= 2)
        update_avoidance(ambient);
    flags = ambient->flags & 1;
    if (flags)
        return update_animation(ambient);
    return flags;
}

void ambient_evict_farthest(void)
{
    FUNCTION_MARKER(0x8008CC94, "RASHCDG.BIN");
    AMBIENT_ACTOR_STATE *farthest_actor = NULL;
    sint32 farthest_distance = 0;
    uint32 remaining_last_idx = (*actor_pools[2].last_idx);
    uint32 slot = 0;
    RIDER_ACTOR *player;
    uint32 progress_delta;
    sint32 progress_distance;
    uint32 progress_sign_mask;
    if ((sint32)remaining_last_idx >= 0)
    {
        XASSERT(remaining_last_idx < AMBIENT_ACTOR_LIMIT && actor_pool_state[2].allocation.reservation);

        player = rider_actor_roots.primary;
        do
        {
            AMBIENT_ACTOR_STATE *ambient = &ambient_actor_states[slot];
            if (ambient->descriptor.state.tag)
            {
                XASSERT(player != NULL);
                XASSERT(player);

                progress_delta = player->motion.spatial.race_progress - (uint32)ambient->spatial.race_progress;
                progress_sign_mask = ((!31) ? progress_delta : (progress_delta >> ((uint32)31) | ((progress_delta & 0x80000000) ? (0xFFFFFFFF << 1) : 0)));
                progress_distance = progress_delta + progress_sign_mask ^ progress_sign_mask;
                if (farthest_distance < progress_distance)
                {
                    farthest_distance = progress_distance;
                    farthest_actor = ambient;
                }
            }
            --remaining_last_idx;
            ++slot;
        } while ((sint32)remaining_last_idx >= 0);
    }
    if (!farthest_actor)
        return;
    actor_pool_release(&farthest_actor->descriptor, 2);
    return;
}

static uint32 update_avoidance(AMBIENT_ACTOR_STATE *actor);
void ambient_actor_update_all(sint32 delta);

static uint32 update_avoidance(AMBIENT_ACTOR_STATE *actor)
{
    XASSERT(actor);

    const RIDER_ACTOR *player = rider_actor_roots.primary;
    XASSERT(player);

    const RIDER_BODY_STATE *body = player->motion.body;
    rider_body_require(body);
    const ACTOR_SPATIAL *reference = &player->motion.spatial;
    uint32 type = (uint8)(actor->flags >> 8);
    uint32 projection = 0;
    uint32 mismatch;
    sint32 speed;
    sint32 absolute_projection;
    sint32 difference;
    sint32 sign;
    sint32 direction_dot;
    uint32 index;
    FUNCTION_MARKER(0x800CB02C, "RASHCDG.BIN");
    if (body->mode >= 3)
        reference = &body->spatial;
    difference = actor->spatial.speed - (uint32)reference->speed;
    sign = difference >> 31;
    speed = difference + ((uint32)sign) ^ sign;
    mismatch = ((uint32)actor->spatial.road_position.direction) >> 31 != ((uint32)(((sint32)((uint32)actor->spatial.route.state.lateral)) < reference->route.state.lateral));
    for (index = 0; index < 3; ++index)
    {
        projection += (uint32)fixed_mul((actor->spatial.position.values[index] - reference->position.values[index]), actor->spatial.world_basis.values[6 + index] * 16);
    }

    const RIDER_ACTOR *direction_rider = rider_actor_roots.primary;
    XASSERT(direction_rider);

    direction_dot = vector3_dot((direction_rider->motion.spatial.world_basis.values + 6), (actor->spatial.world_basis.values + 6));
    sign = ((sint32)projection) >> 31;
    absolute_projection = projection + sign ^ sign;
    if (((sint32)projection) >= 0 || absolute_projection >= ((sint32)fixed_mul(speed, 457800)) || direction_dot >= -58982)
    {
        uint32 selected = type - 1 < 2;
        if (selected)
        {
            uint32 flags = mismatch << 16 | actor->flags & 0xFF0000FF | 1;
            actor->flags = flags;
            return flags;
        }
        return selected;
    }
    if (type - 1 >= 2)
    {
        uint32 selected = ((sint32)session_state.race_control.ambient_avoidance_delay_ticks) < (sint32)(cur_session->race_ticks - actor->action_ticks);
        if (selected)
        {
            actor->flags = mismatch << 16 | actor->flags & 0xFF00FFFF;
            actor->flags = actor->flags & 0xFFFF00FF | ((((sint32)fixed_mul(speed, 261600)) >= absolute_projection) ? 0x201 : 0x101);
            actor->action_ticks = cur_session->race_ticks;
            selected = random_next() % 900 + 300;
            session_state.race_control.ambient_avoidance_delay_ticks = selected;
        }
        return selected;
    }
    return 0x80060000;
}

void ambient_actor_update_all(sint32 delta)
{
    sint32 remaining = (*actor_pools[2].last_idx);
    uint32 index = 0;
    FUNCTION_MARKER(0x800CB4F8, "RASHCDG.BIN");
    XASSERT(remaining < AMBIENT_ACTOR_LIMIT);

    while (remaining >= 0)
    {
        XASSERT(index < AMBIENT_ACTOR_LIMIT && actor_pool_state[2].allocation.reservation);

        AMBIENT_ACTOR_STATE *ambient = &ambient_actor_states[index];
        if (ambient->descriptor.state.tag)
        {
            if (((uint16)ambient->spatial.participation_flags.word))
            {
                uint8 state;
                if (ambient->model.render_flags & 3 || ((uint8)(ambient->flags >> 8)))
                {
                    state = ambient->movement_flags;
                    if (state & 8)
                    {
                        animation_instance_resume(ambient->animation_instance);
                        ambient->movement_flags = (uint8)(state & 0xF7);
                    }
                    update_animation(ambient);
                }
                else if (!(ambient->movement_flags & 8))
                {
                    animation_instance_suspend(ambient->animation_instance);
                    ambient->movement_flags = (uint8)(ambient->movement_flags | 8);
                }
                if (ambient->contact_flags & 2)
                {
                    road_refresh_actor(&ambient->spatial, &ambient->descriptor, &ambient->model.flags, &ambient->model);
                    actor_snap_to_surface(&ambient->spatial, ambient->model.view_distance, ambient->flags);
                    ambient->contact_flags = (ambient->contact_flags | 1) & ~2;
                }
                if (ambient->flags & 0x20000000)
                {
                    if (ambient->flags & 0x40000000)
                    {
                        sint32 drag_step = (sint32)fixed_mul(environment_tuning.body_drag, delta);
                        sint32 speed;
                        ambient->spatial.movement.x -= fixed_mul(drag_step, ambient->spatial.movement.x);
                        ambient->spatial.movement.y -= fixed_mul(drag_step, ambient->spatial.movement.y) - fixed_mul(643207, delta);
                        ambient->spatial.movement.z -= fixed_mul(drag_step, ambient->spatial.movement.z);
                        speed = vector3_length(ambient->spatial.movement.values);
                        ambient->spatial.speed = speed;
                        if (speed)
                        {
                            uint32 magnitude = (speed < 0) ? (0 - ((uint32)speed)) : ((uint32)speed);
                            sint32 direction_scale = 0x80000000 / ((magnitude >> 1) + ((magnitude - 2) >> 31));
                            vector3_scale_to_short((speed < 0) ? ((uint32)-direction_scale) : ((uint32)direction_scale), ambient->spatial.movement.values, ambient->spatial.direction.values);
                        }
                        ambient->flags &= 0x7FFFFFFF;
                    }
                    else if (!(ambient->flags & 0x04000000))
                    {
                        actor_update_ground_motion(NULL, ambient, delta);
                    }
                }
            }
            else
            {
                actor_pool_release(&ambient->descriptor, 2);
            }
        }
        ++index;
        --remaining;
    }
}

static uint32 limit_step(AMBIENT_ACTOR_STATE *actor, sint32 *travel_step)
{
    sint32 travel_delta;

    sint32 positive_side_delta;

    sint32 negative_side_delta;

    sint32 lateral_pos = actor->spatial.route.state.lateral;
    sint32 surface_mode = ((sint32)actor->spatial.surface_contact.state.flags) >> 20;
    sint32 remaining_distance = (travel_delta = ((sint32)actor->travel_limit) - ((sint32)actor->travel_distance), (uint32)((sint32)(travel_delta < 0 ? (0 - ((uint32)travel_delta)) : (uint32)travel_delta)));
    sint32 side_clearance = 0;
    if (!(surface_mode & 0xF))
        side_clearance = (lateral_pos >= 0) ? ((sint32)(positive_side_delta = ((sint32)actor->spatial.surface_contact.state.sides[1].width) - lateral_pos, (uint32)((sint32)(positive_side_delta < 0 ? (0 - ((uint32)positive_side_delta)) : (uint32)positive_side_delta)))) : ((sint32)(negative_side_delta = ((sint32)actor->spatial.surface_contact.state.sides[0].width) - lateral_pos, (uint32)((sint32)(negative_side_delta < 0 ? (0 - ((uint32)negative_side_delta)) : (uint32)negative_side_delta))));
    if (side_clearance < remaining_distance && (*travel_step) >= side_clearance)
    {
        const ROAD_PIECE *piece = actor->spatial.route.state.piece_ref;
        XASSERT(piece);

        sint32 normal_alignment = vector3_dot(piece->normal, (actor->spatial.world_basis.values + 6));
        if (lateral_pos >= 0 && normal_alignment > 0 || lateral_pos < 0 && normal_alignment < 0)
        {
            *travel_step = side_clearance;
            return 1;
        }
    }
    if ((*travel_step) < remaining_distance)
        return 0;
    *travel_step = remaining_distance;
    return 1;
}

static void negate_short_vector(sint16 vector[3])
{
    vector[0] = (uint16)-vector[0];
    vector[1] = (uint16)-vector[1];
    vector[2] = (uint16)-vector[2];
}

static void reflect_motion(AMBIENT_ACTOR_STATE *actor)
{
    negate_short_vector(actor->spatial.direction.values);
    actor->travel_distance = 0;
    actor->spatial.world_basis.values[1] = (uint16)0;
    actor->spatial.world_basis.values[6] = actor->spatial.direction.x;
    actor->spatial.world_basis.values[7] = actor->spatial.direction.y;
    actor->spatial.world_basis.values[8] = actor->spatial.direction.z;
    actor->spatial.world_basis.values[0] = actor->spatial.direction.z;
    actor->spatial.world_basis.values[2] = ((uint16)-actor->spatial.direction.x);
    {
        actor->movement_flags = ((uint8)(((actor->movement_flags & 2) ? 0 : 2) | actor->movement_flags & 0xFD));
    }
}

static uint32 move_across_road(AMBIENT_ACTOR_STATE *ambient, sint32 delta)
{
    FUNCTION_MARKER(0x800CA564, "RASHCDG.BIN");
    XASSERT(ambient);

    sint32 step = (sint32)fixed_mul(delta, ambient->spatial.speed);
    const ROAD_PIECE *piece = ambient->spatial.route.state.piece_ref;
    if (!(ambient->movement_flags & 4))
    {
        ambient->spatial.world_basis.values[3] = (uint16)0;
        ambient->spatial.world_basis.values[4] = (uint16)4096;
        ambient->spatial.world_basis.values[5] = (uint16)0;
        XASSERT(piece);

        memory_copy_halfwords(3, piece->normal, (ambient->spatial.world_basis.values + 6));
        if (!ambient->movement_mode && ((sint32)((uint32)ambient->spatial.route.state.lateral)) > 0)
            negate_short_vector((ambient->spatial.world_basis.values + 6));
        vector3_cross_short_saturated((ambient->spatial.world_basis.values + 3), (ambient->spatial.world_basis.values + 6), ambient->spatial.world_basis.values);
        memory_copy_halfwords(3, (ambient->spatial.world_basis.values + 6), ambient->spatial.direction.values);
        ambient->movement_flags = (uint8)(ambient->movement_flags | 4);
        ambient->travel_limit = ambient->spatial.surface_contact.state.sides[1].width - ambient->spatial.route.state.lateral;
    }
    if (limit_step(ambient, &step))
    {
        vector3_add_scaled((&ambient->spatial.position.values[0]), ambient->spatial.direction.values, step, (&ambient->spatial.position.values[0]));
        reflect_motion(ambient);
        ambient->travel_limit = ambient->spatial.surface_contact.state.sides[1].width - ambient->spatial.surface_contact.state.sides[0].width;
    }
    else
    {
        ambient->travel_distance += step;
        vector3_add_scaled((&ambient->spatial.position.values[0]), ambient->spatial.direction.values, step, (&ambient->spatial.position.values[0]));
    }
    road_refresh_actor(&ambient->spatial, &ambient->descriptor, &ambient->model.flags, &ambient->model);
    ambient->spatial.race_progress = road_compute_distance(&ambient->spatial, &ambient->descriptor);
    {
        XASSERT(piece);

        uint32 offset = vector3_dot_offset((&ambient->spatial.position.values[0]), piece->side_axis, piece->origin.values);
        return vector3_add_scaled((&ambient->spatial.position.values[0]), piece->side_axis, 0 - offset, (&ambient->spatial.position.values[0]));
    }
}

static uint32 move_along_road(AMBIENT_ACTOR_STATE *ambient, sint32 delta)
{
    sint32 travel_step;
    sint32 prev_lateral;
    const ROAD_PIECE *piece;
    uint16 z;
    uint32 lateral_offset;
    FUNCTION_MARKER(0x800CA7C4, "RASHCDG.BIN");
    XASSERT(ambient);

    travel_step = (sint32)fixed_mul(delta, ambient->spatial.speed);
    prev_lateral = ambient->spatial.route.state.lateral;
    if (!(ambient->movement_flags & 4))
    {
        piece = ambient->spatial.route.state.piece_ref;
        ambient->spatial.world_basis.values[3] = (uint16)0;
        ambient->spatial.world_basis.values[4] = (uint16)4096;
        ambient->spatial.world_basis.values[5] = (uint16)0;
        XASSERT(piece);

        ambient->spatial.world_basis.values[6] = piece->tangent[0];
        ambient->spatial.world_basis.values[7] = piece->tangent[1];
        z = piece->tangent[2];
        ambient->spatial.world_basis.values[1] = (uint16)0;
        ambient->movement_flags = (uint8)(ambient->movement_flags | 4);
        ambient->spatial.world_basis.values[8] = z;
        ambient->spatial.world_basis.values[6] = ((uint16)-ambient->spatial.world_basis.values[6]);
        z = (uint16)-z;
        ambient->spatial.world_basis.values[8] = z;
        ambient->spatial.world_basis.values[0] = z;
        ambient->spatial.direction.z = z;
        ambient->spatial.world_basis.values[7] = ((uint16)-ambient->spatial.world_basis.values[7]);
        ambient->spatial.world_basis.values[2] = ((uint16)-ambient->spatial.world_basis.values[6]);
        ambient->spatial.direction.x = ambient->spatial.world_basis.values[6];
        ambient->spatial.direction.y = ambient->spatial.world_basis.values[7];
    }
    if (limit_step(ambient, &travel_step))
    {
        vector3_add_scaled((&ambient->spatial.position.values[0]), ambient->spatial.direction.values, travel_step, (&ambient->spatial.position.values[0]));
        ambient->travel_distance = 0;
        ambient->spatial.world_basis.values[1] = (uint16)0;
        ambient->spatial.direction.x = ((uint16)-ambient->spatial.direction.x);
        ambient->spatial.direction.y = ((uint16)-ambient->spatial.direction.y);
        ambient->spatial.direction.z = ((uint16)-ambient->spatial.direction.z);
        ambient->spatial.world_basis.values[6] = ambient->spatial.direction.x;
        ambient->movement_flags = (uint8)(((ambient->movement_flags & 2) ? 0 : 2) | ambient->movement_flags & 0xFD);
        ambient->spatial.world_basis.values[7] = ambient->spatial.direction.y;
        ambient->spatial.world_basis.values[2] = ((uint16)-ambient->spatial.direction.x);
        ambient->spatial.world_basis.values[8] = ambient->spatial.direction.z;
        ambient->spatial.world_basis.values[0] = ambient->spatial.direction.z;
    }
    else
    {
        ambient->travel_distance += travel_step;
        vector3_add_scaled((&ambient->spatial.position.values[0]), ambient->spatial.direction.values, travel_step, (&ambient->spatial.position.values[0]));
    }
    road_refresh_actor(&ambient->spatial, &ambient->descriptor, &ambient->model.flags, &ambient->model);
    ambient->spatial.race_progress = road_compute_distance(&ambient->spatial, &ambient->descriptor);
    piece = ambient->spatial.route.state.piece_ref;
    XASSERT(piece);

    lateral_offset = vector3_dot_offset((&ambient->spatial.position.values[0]), piece->side_axis, piece->origin.values);
    vector3_add_scaled((&ambient->spatial.position.values[0]), ambient->spatial.route.state.piece_ref->side_axis, 0 - lateral_offset, (&ambient->spatial.position.values[0]));
    vector3_add_scaled((&ambient->spatial.position.values[0]), ambient->spatial.route.state.piece_ref->normal, (uint32)prev_lateral - ambient->spatial.route.state.lateral, (&ambient->spatial.position.values[0]));
    piece = ambient->spatial.route.state.piece_ref;
    ambient->spatial.route.state.lateral = prev_lateral;
    XASSERT(piece);

    ambient->spatial.direction.x = piece->tangent[0];
    ambient->spatial.direction.y = piece->tangent[1];
    z = piece->tangent[2];
    ambient->spatial.direction.z = z;
    if (!(ambient->movement_flags & 2))
    {
        ambient->spatial.direction.x = ((uint16)-ambient->spatial.direction.x);
        ambient->spatial.direction.z = ((uint16)-z);
        ambient->spatial.direction.y = ((uint16)-ambient->spatial.direction.y);
    }
    ambient->spatial.world_basis.values[1] = (uint16)0;
    ambient->spatial.world_basis.values[6] = ambient->spatial.direction.x;
    uint32 basis_axis0_z = -(uint16)ambient->spatial.direction.x;
    ambient->spatial.world_basis.values[7] = ambient->spatial.direction.y;
    ambient->spatial.world_basis.values[8] = ambient->spatial.direction.z;
    ambient->spatial.world_basis.values[0] = ambient->spatial.direction.z;
    ambient->spatial.world_basis.values[2] = ((uint16)basis_axis0_z);
    return basis_axis0_z;
}

static uint32 move_actor(AMBIENT_ACTOR_STATE *ambient, sint32 delta)
{
    FUNCTION_MARKER(0x800CAA44, "RASHCDG.BIN");
    XASSERT(ambient);

    if (ambient->movement_flags & 1)
        return 1;
    if (ambient->movement_mode == 1)
        return move_across_road(ambient, delta);
    if (ambient->movement_mode == 2)
        return move_along_road(ambient, delta);
    return 2;
}

void ambient_actor_move_all(sint32 delta)
{
    FUNCTION_MARKER(0x800CB304, "RASHCDG.BIN");
    sint32 count = (*actor_pools[2].last_idx);
    uint32 index = 0;
    XASSERT(count < AMBIENT_ACTOR_LIMIT);

    while (count >= 0)
    {
        XASSERT(index < AMBIENT_ACTOR_LIMIT && actor_pool_state[2].allocation.reservation);

        AMBIENT_ACTOR_STATE *ambient = &ambient_actor_states[index];
        uint16 presence;
        if (ambient->descriptor.state.tag)
        {
            if (((uint16)ambient->spatial.participation_flags.word))
            {
                ambient->spatial.previous_position.y = ambient->spatial.position.y;
                ambient->spatial.previous_position.x = ambient->spatial.position.x;
                ambient->spatial.previous_position.z = ambient->spatial.position.z;
                if (ambient->flags & 0x20000000)
                {
                    if (ambient->flags & 0x40000000)
                    {
                        vector3_add_scaled_wide((&ambient->spatial.position.values[0]), ambient->spatial.movement.values, delta, (&ambient->spatial.position.values[0]));
                        road_refresh_actor(&ambient->spatial, &ambient->descriptor, &ambient->model.flags, &ambient->model);
                        actor_snap_to_surface(&ambient->spatial, ambient->model.view_distance, ambient->flags);
                    }
                    else
                    {
                        sint32 vertical;
                        vector3_add_scaled((&ambient->spatial.position.values[0]), ambient->spatial.direction.values, ((uint32)fixed_mul(delta, ambient->spatial.speed)), (&ambient->spatial.position.values[0]));
                        vertical = ambient->spatial.collision.origin.y;
                        if (vertical > 0)
                        {
                            uint32 vertical_step = (vertical < 6553) ? ((uint32)vertical) : 6553;
                            vertical -= 6553;
                            if (vertical < 0)
                                vertical = 0;
                            ambient->spatial.collision.origin.y = vertical;
                            vector3_add_scaled((&ambient->spatial.position.values[0]), (ambient->spatial.collision.basis.values + 3), vertical_step, (&ambient->spatial.position.values[0]));
                        }
                        if (road_refresh_actor(&ambient->spatial, &ambient->descriptor, &ambient->model.flags, &ambient->model))
                        {
                            actor_snap_to_surface(&ambient->spatial, ambient->model.view_distance, ambient->flags);
                            ambient->contact_flags |= 1;
                        }
                    }
                }
                else if (!((uint8)(ambient->flags >> 8)))
                {
                    move_actor(ambient, delta);
                }
                actor_update_action_bounds(&ambient->spatial, &ambient->descriptor, &ambient->action_selection);
                {
                    uint32 angle = fixed_atan2_angle(ambient->spatial.world_basis.values[6] * 16, ambient->spatial.world_basis.values[8] * 16);
                    ambient->spatial.collision.heading = angle;
                    ambient->spatial.collision.heading_cosine = ((sint16)rcos(angle & 0xFFF)) * 16;
                    ambient->spatial.collision.heading_sine = ((sint16)rsin(angle & 0xFFF)) * 16;
                }
            }
            (presence = ((uint16)actor_update_road_presence(&ambient->spatial, &ambient->descriptor)), ambient->spatial.participation_flags.word = ambient->spatial.participation_flags.word & 0xFFFF0000 | presence);
        }
        ++index;
        --count;
    }

    return;
}

static uint32 initialize_spawn_movement(AMBIENT_ACTOR_STATE *ambient)
{
    FUNCTION_MARKER(0x800CAAA8, "RASHCDG.BIN");
    XASSERT(ambient);

    if (ambient->movement_mode == 2)
        return move_along_road(ambient, 0);
    return move_across_road(ambient, 0);
}

AMBIENT_ACTOR_STATE *ambient_actor_spawn_from_placement(SCENE_AMBIENT_PLACEMENT *record, uint32 mode, const RIDER_ACTOR *src_rider)
{
    ROAD_ROUTE route_geometry;
    ROAD_POSITION initial_position;
    const ROAD_BLOCK *road;
    AMBIENT_ACTOR_STATE *ambient = NULL;
    uint16 presence;
    const ROAD_PIECE *basis;
    uint32 subtype;
    ANIMATION_INSTANCE *animation;
    sint32 selected;
    FUNCTION_MARKER(0x800CB8C8, "RASHCDG.BIN");
    if (animation_pool.active_count == animation_pool.capacity || !geometry_selection.groups[4].count)
        return 0;
    initial_position.route_key = record->placement.route_key_le;
    initial_position.direction = ((sint16)record->placement.direction_le);
    initial_position.progress = record->placement.progress_le;
    road = road_select_actor_block(NULL, NULL, &initial_position);
    if (!road)
        return 0;
    selected = actor_pool_state[2].first_free;
    XASSERT(((uint32)selected) <= AMBIENT_ACTOR_LIMIT);

    if (actor_pool_state[2].allocation.reservation && selected < 4 && ((sint32)actor_pool_state[2].active_count) < ((sint32)actor_spawn_rules.ambient_limit))
    {
        sint32 next = selected + 1;
        while (next < AMBIENT_ACTOR_LIMIT)
        {
            AMBIENT_ACTOR_STATE *next_actor = &ambient_actor_states[next];
            if (!next_actor->descriptor.state.tag && next_actor->model.transforms.records)
                break;
            ++next;
        }

        actor_pool_state[2].first_free = next;
        ambient = &ambient_actor_states[selected];
        ambient->descriptor.state.tag = (uint16)(selected + 64);
        actor_pool_state[2].active_count += 1;
        if (((sint32)actor_pool_state[2].last_idx) < selected)
            actor_pool_state[2].last_idx = selected;
    }
    if (!ambient)
        return 0;
    ambient->attachment_slot = (uint8)0xFF;
    ambient->model.children[0].model = NULL;
    if (record->placement.x_spread_le)
        record->placement.position_le[0] = record->placement.position_le[0] + ((random_next() % record->placement.x_spread_le) << 16);
    if (record->placement.z_spread_le)
        record->placement.position_le[2] = record->placement.position_le[2] + ((random_next() % record->placement.z_spread_le) << 16);
    if (!road_route_from_block_position(road, &initial_position, &route_geometry))
        goto cleanup;
    ambient->spatial.route = route_geometry;
    basis = ambient->spatial.route.state.piece_ref;
    ambient->descriptor.state.geometry_kind = model_select_geometry(&ambient->model, 4, 0xFFFF, 0);
    if (ambient->descriptor.state.geometry_kind == 0xFFFF)
        goto cleanup;
    if ((uint32)record->placement.selector_le < 19)
    {
        subtype = record->placement.selector_le;
        ambient->profile_idx = ((uint8)subtype);
        if (!ambient_actor_profiles[subtype].has_direction_variants)
            ambient->movement_mode = (uint8)0;
        else
            ambient->movement_mode = (uint8)((random_next() & 1) ? 1 : 2);
    }
    else if ((uint32)record->placement.selector_le == 19 || (uint32)record->placement.selector_le == 20)
    {
        ambient->movement_mode = (uint8)(((uint32)record->placement.selector_le == 19) ? 1 : 2);
        ambient->profile_idx = ((uint8)(random_next() % 13));
    }
    else if ((uint32)record->placement.selector_le == 21)
    {
        subtype = random_next() % 13;
        ambient->profile_idx = ((uint8)subtype);
        ambient->movement_mode = (uint8)(ambient_actor_profiles[subtype].has_direction_variants ? ((random_next() & 1) ? 1 : 2) : 0);
    }
    else if ((uint32)record->placement.selector_le == 22)
    {
        ambient->movement_mode = (uint8)0;
        ambient->profile_idx = ((uint8)(random_next() % 6 + 13));
    }
    else
    {
        subtype = random_next() % 19;
        ambient->profile_idx = ((uint8)subtype);
        ambient->movement_mode = (uint8)(ambient_actor_profiles[subtype].has_direction_variants ? ((random_next() & 1) ? 1 : 2) : 0);
    }
    actor_init_collision_bounds(&ambient->spatial, &ambient->descriptor, &ambient->model, 0);
    if (mode)
    {
        ambient->spatial.position.x = record->placement.position_le[0];
        ambient->spatial.position.y = record->placement.position_le[1];
        ambient->spatial.position.z = record->placement.position_le[2];
        road_piece_coordinates((&ambient->spatial.position.values[0]), basis, (uint32 *)(&ambient->spatial.route.state.lateral), (uint32 *)(&ambient->spatial.route.state.progress));
    }
    else
    {
        ambient->spatial.position.x = basis->origin.x;
        ambient->spatial.position.y = basis->origin.y;
        ambient->spatial.position.z = basis->origin.z;
        vector3_add_scaled(basis->origin.values, basis->tangent, ambient->spatial.route.state.progress, (&ambient->spatial.position.values[0]));
    }
    ambient->spatial.speed = ambient_actor_profiles[ambient->profile_idx].movement_speed;
    ambient->spatial.world_basis.values[3] = (uint16)0;
    ambient->spatial.world_basis.values[4] = (uint16)4096;
    ambient->spatial.world_basis.values[5] = (uint16)0;
    ambient->spatial.world_basis.values[6] = ((uint16)-basis->tangent[0]);
    ambient->spatial.world_basis.values[7] = ((uint16)-basis->tangent[1]);
    ambient->spatial.world_basis.values[8] = ((uint16)-basis->tangent[2]);
    ambient->spatial.position.y -= 0x10000;
    ambient->spatial.world_basis.values[0] = ambient->spatial.world_basis.values[8];
    ambient->spatial.world_basis.values[1] = (uint16)0;
    ambient->spatial.world_basis.values[2] = ((uint16)-ambient->spatial.world_basis.values[6]);
    ambient->spatial.direction.x = ambient->spatial.world_basis.values[6];
    ambient->spatial.direction.y = ambient->spatial.world_basis.values[7];
    ambient->spatial.direction.z = ambient->spatial.world_basis.values[8];
    {
        const sint16 route_direction[3] = {(uint16)ambient->spatial.direction.x, (uint16)ambient->spatial.direction.y, (uint16)ambient->spatial.direction.z};
        const ROAD_ROUTE route_record = ambient->spatial.route;
        ROAD_POSITION updated_position = ambient->spatial.road_position;
        road_route_update_position(route_direction, &route_record, &updated_position);
        ambient->spatial.road_position = updated_position;
    }
    ambient->spatial.road_position.direction = ((sint16)record->placement.direction_le);
    road_sync_intersection(&ambient->spatial, &ambient->descriptor, 0, src_rider ? &src_rider->motion.spatial.intersection : NULL);
    ambient->spatial.race_progress = road_compute_distance(&ambient->spatial, &ambient->descriptor);
    ambient->spatial.participation_flags.word = ambient->spatial.participation_flags.word & 0xFFFF | ((uint32)record->placement.participation_flags_le) << 16;
    ambient->spatial.mass = 4915200;
    ambient->travel_limit = record->travel_limit_le << 4;
    (presence = ((uint16)actor_update_road_presence(&ambient->spatial, &ambient->descriptor)), ambient->spatial.participation_flags.word = ambient->spatial.participation_flags.word & 0xFFFF0000 | presence);
    if (!((uint16)ambient->spatial.participation_flags.word))
        goto cleanup;
    road_refresh_contact(&ambient->spatial, &ambient->descriptor, 1, 0, 0xFFFFFFFF);
    road_refresh_selection(&ambient->spatial, 1, 0xFFFFFFFF);
    {
        sint32 offset = ambient->spatial.route.state.lateral;
        if (offset < 0 && offset < ((sint32)ambient->spatial.surface_contact.state.sides[0].width))
            vector3_add_scaled((&ambient->spatial.position.values[0]), basis->normal, ambient->spatial.surface_contact.state.sides[0].width - offset + 0x10000, (&ambient->spatial.position.values[0]));
        else if (((sint32)ambient->spatial.surface_contact.state.sides[1].width) < offset)
            vector3_add_scaled((&ambient->spatial.position.values[0]), basis->normal, ambient->spatial.surface_contact.state.sides[1].width - offset - 0x10000, (&ambient->spatial.position.values[0]));
    }
    if (!mode)
    {
        sint32 offset = record->placement.lateral_le;
        ambient->spatial.route.state.lateral = offset;
        if (((offset >> 31) + offset ^ offset >> 31) == 0x10000)
        {
            const ROAD_SURFACE_DATA *linked = ambient->spatial.surface_contact.state.first_surface_ref;
            if (linked)
            {
                if (offset <= 0)
                    offset = linked->profiles[0].inner_count ? (((sint32)linked->profiles[0].inner_width) - 0x10000) : (((sint32)linked->profiles[0].main_width) + 0x10000);
                else
                    offset = linked->profiles[1].inner_count ? (((sint32)linked->profiles[1].inner_width) + 0x10000) : (((sint32)linked->profiles[1].main_width) - 0x10000);
                ambient->spatial.route.state.lateral = offset;
            }
        }
        vector3_add_scaled((&ambient->spatial.position.values[0]), basis->normal, ambient->spatial.route.state.lateral, (&ambient->spatial.position.values[0]));
    }
    ambient->flags = 1;
    ambient->animation_instance = NULL;
    ambient->movement_flags = (uint8)0;
    ambient->travel_distance = 0;
    animation = animation_instance_allocate(&animation_pool, &ambient->model);
    ambient->animation_instance = animation;
    ambient->model.transform_mode = 3;
    if (!animation)
        goto cleanup;
    update_animation(ambient);
    initialize_spawn_movement(ambient);
    update_avoidance(ambient);
    ambient->descriptor.state.scene_id = 0xFFFFFFFF;
    ambient->action_ticks = cur_session->race_ticks;
    if (!ambient->profile_idx)
        actor_attachment_claim(ambient, 10, 9);
    return ambient;
cleanup:
    actor_pool_release(&ambient->descriptor, 2);

    return 0;
}

static void release_attachment(AMBIENT_ACTOR_STATE *ambient)
{
    FUNCTION_MARKER(0x800CB84C, "RASHCDG.BIN");
    uint32 id = ((sint8)ambient->attachment_slot);
    uint32 mask;
    if (id == 0xFFFFFFFF)
        return;
    mask = 1u << (id & 31);
    if (!(actor_attachment_pool.used_mask & mask))
        return;
    actor_attachment_pool.used_mask &= ~mask;
    id = ((sint8)ambient->attachment_slot);
    XASSERT(id < ACTOR_ATTACHMENT_SLOTS);

    model_detach_child(&ambient->model, &attachment_model_bindings[id], 0);
}

void ambient_stop_attachment(AMBIENT_ACTOR_STATE *ambient)
{
    FUNCTION_MARKER(0x800CC0B0, "RASHCDG.BIN");
    XASSERT(ambient != NULL);
    XASSERT(ambient);

    ANIMATION_INSTANCE *animation = ambient->animation_instance;
    if (animation)
    {
        animation->flags = 0;
        animation_pool.active_count -= 1;
        ambient->animation_instance = NULL;
    }
    if (!ambient->profile_idx)
        release_attachment(ambient);
}
