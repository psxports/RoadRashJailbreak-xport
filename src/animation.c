#include "runtime.h"
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <stdio.h>

#include "actors.h"
#include "animation.h"
#include "psx.h"
#include "rider.h"
#include "rider_body.h"
#include "ambient_actors.h"
#include "model.h"
#include "session.h"
#include "common.h"
#include "geometry.h"
#include "race_audio.h"
#include "resource_io.h"

static ANIMATION_ACTION animation_actions[ANIMATION_ACTION_RECORDS];

static const ANIMATION_ACTION animation_action_defaults[ANIMATION_ACTION_RECORDS] = {
    {0,   0, 0, 0x00000000},
    {18,  0, 0, 0x00000060},
    {19,  1, 0, 0xFFFFFFFF},
    {1,   0, 0, 0x00000070},
    {2,   0, 0, 0x00000070},
    {3,   0, 0, 0x00000070},
    {4,   0, 0, 0x00000060},
    {5,   1, 0, 0x00000060},
    {6,   1, 0, 0x0000007F},
    {7,   1, 0, 0x00000060},
    {8,   1, 0, 0x0000007F},
    {9,   1, 0, 0x0000007F},
    {10,  1, 0, 0x0000007F},
    {11,  1, 0, 0x0000007F},
    {12,  1, 0, 0x0000007F},
    {13,  1, 0, 0x0000007F},
    {14,  1, 0, 0x0000007F},
    {15,  1, 0, 0x0000007F},
    {16,  2, 0, 0x0000007F},
    {21,  2, 0, 0x0000007F},
    {40,  2, 0, 0x0000007F},
    {17,  4, 0, 0x0000007F},
    {20,  1, 0, 0x0000007F},
    {37,  1, 0, 0x0000007F},
    {38,  1, 0, 0x0000007F},
    {39,  1, 0, 0x0000007F},
    {28,  4, 0, 0xFFFFFFFF},
    {29,  4, 0, 0xFFFFFFFF},
    {30,  4, 0, 0xFFFFFFFF},
    {31,  4, 0, 0xFFFFFFFF},
    {25,  4, 0, 0xFFFFFFFF},
    {27,  4, 0, 0xFFFFFFFF},
    {24,  4, 0, 0xFFFFFFFF},
    {26,  4, 0, 0xFFFFFFFF},
    {23,  4, 0, 0xFFFFFFFF},
    {22,  4, 0, 0xFFFFFFFF},
    {41,  4, 0, 0xFFFFFFFF},
    {42,  4, 0, 0xFFFFFFFF},
    {32,  5, 0, 0x000001E0},
    {33,  5, 0, 0x000001E0},
    {34,  5, 0, 0x000001E0},
    {35,  5, 0, 0x000001E0},
    {36,  5, 0, 0x000001E0},
    {1,   6, 1, 0x000001E0},
    {0,   6, 1, 0x000001E0},
    {2,   6, 1, 0x000001E0},
    {3,   6, 1, 0x000001E0},
    {4,   6, 1, 0x000001E0},
    {5,   6, 1, 0x000001E0},
    {6,   6, 1, 0x000001E0},
    {7,   6, 1, 0x000001E0},
    {8,   6, 1, 0x000001E0},
    {9,   6, 1, 0x000001E0},
    {10,  6, 1, 0x000001E0},
    {11,  6, 1, 0x000001E0},
    {12,  6, 1, 0x000001E0},
    {13,  6, 1, 0x000001E0},
    {14,  6, 1, 0x000001E0},
    {15,  6, 1, 0x000001E0},
    {16,  6, 1, 0x000001E0},
    {8,   7, 2, 0x000001E0},
    {9,   7, 2, 0x000001E0},
    {3,   7, 2, 0x000001E0},
    {10,  7, 2, 0x000001E0},
    {11,  8, 2, 0x000001E0},
    {12,  8, 2, 0x000001E0},
    {13,  8, 2, 0x000001E0},
    {4,   7, 2, 0x000001E0},
    {5,   7, 2, 0x000001E0},
    {7,   7, 2, 0x000001E0},
    {6,   7, 2, 0x000001E0},
    {0,   8, 2, 0x000001E0},
    {2,   8, 2, 0x000001E0},
    {1,   8, 2, 0x000001E0},
    {1,   2, 6, 0x0000007F},
    {2,   2, 6, 0x0000007F},
    {8,   1, 6, 0x0000007F},
    {0,   1, 6, 0x0000007F},
    {3,   1, 6, 0x0000007F},
    {4,   1, 6, 0x0000007F},
    {5,   1, 6, 0x0000007F},
    {6,   2, 6, 0x0000007F},
    {7,   2, 6, 0x0000007F},
    {9,   1, 6, 0x0000007F},
    {10,  1, 6, 0x0000007F},
    {11,  1, 6, 0x0000007F},
    {12,  1, 6, 0x0000007F},
    {13,  1, 6, 0x0000007F},
    {14,  5, 6, 0x000001E0},
    {15,  5, 6, 0x000001E0},
    {16,  5, 6, 0x000001E0},
    {17,  5, 6, 0x000001E0},
    {43,  3, 0, 0xFFFFFFFF},
    {44,  3, 0, 0xFFFFFFFF},
    {45,  3, 0, 0xFFFFFFFF},
    {46,  3, 0, 0xFFFFFFFF},
    {47,  3, 0, 0xFFFFFFFF},
    {48,  3, 0, 0xFFFFFFFF},
    {49,  3, 0, 0xFFFFFFFF},
    {50,  3, 0, 0xFFFFFFFF},
    {51,  3, 0, 0xFFFFFFFF},
    {52,  3, 0, 0xFFFFFFFF},
    {53,  3, 0, 0xFFFFFFFF},
    {54,  3, 0, 0xFFFFFFFF},
    {55,  3, 0, 0xFFFFFFFF},
    {56,  3, 0, 0xFFFFFFFF},
    {57,  3, 0, 0xFFFFFFFF},
    {58,  3, 0, 0xFFFFFFFF},
    {59,  3, 0, 0xFFFFFFFF},
    {60,  3, 0, 0xFFFFFFFF},
    {61,  3, 0, 0xFFFFFFFF},
    {62,  3, 0, 0xFFFFFFFF},
    {63,  3, 0, 0xFFFFFFFF},
    {64,  3, 0, 0xFFFFFFFF},
    {65,  3, 0, 0xFFFFFFFF},
    {66,  3, 0, 0xFFFFFFFF},
    {67,  3, 0, 0xFFFFFFFF},
    {68,  3, 0, 0xFFFFFFFF},
    {69,  3, 0, 0xFFFFFFFF},
    {70,  3, 0, 0xFFFFFFFF},
    {71,  3, 0, 0xFFFFFFFF},
    {72,  3, 0, 0xFFFFFFFF},
    {73,  3, 0, 0xFFFFFFFF},
    {74,  3, 0, 0xFFFFFFFF},
    {75,  3, 0, 0xFFFFFFFF},
    {103, 3, 0, 0xFFFFFFFF},
    {104, 3, 0, 0xFFFFFFFF},
    {105, 3, 0, 0xFFFFFFFF},
    {106, 3, 0, 0xFFFFFFFF},
    {107, 3, 0, 0xFFFFFFFF},
    {108, 3, 0, 0xFFFFFFFF},
    {109, 3, 0, 0xFFFFFFFF},
    {110, 3, 0, 0xFFFFFFFF},
    {111, 3, 0, 0xFFFFFFFF},
    {112, 3, 0, 0xFFFFFFFF},
    {113, 3, 0, 0xFFFFFFFF},
    {114, 3, 0, 0xFFFFFFFF},
    {115, 3, 0, 0xFFFFFFFF},
    {116, 3, 0, 0xFFFFFFFF},
    {117, 3, 0, 0xFFFFFFFF},
    {118, 3, 0, 0xFFFFFFFF},
    {119, 3, 0, 0xFFFFFFFF},
    {120, 3, 0, 0xFFFFFFFF},
    {121, 3, 0, 0xFFFFFFFF},
    {122, 3, 0, 0xFFFFFFFF},
    {76,  3, 0, 0xFFFFFFFF},
    {77,  3, 0, 0xFFFFFFFF},
    {78,  3, 0, 0xFFFFFFFF},
    {79,  3, 0, 0xFFFFFFFF},
    {80,  3, 0, 0xFFFFFFFF},
    {81,  3, 0, 0xFFFFFFFF},
    {82,  3, 0, 0xFFFFFFFF},
    {83,  3, 0, 0xFFFFFFFF},
    {84,  3, 0, 0xFFFFFFFF},
    {85,  3, 0, 0xFFFFFFFF},
    {86,  3, 0, 0xFFFFFFFF},
    {87,  3, 0, 0xFFFFFFFF},
    {88,  3, 0, 0xFFFFFFFF},
    {89,  3, 0, 0xFFFFFFFF},
    {90,  3, 0, 0xFFFFFFFF},
    {91,  3, 0, 0xFFFFFFFF},
    {92,  3, 0, 0xFFFFFFFF},
    {93,  3, 0, 0xFFFFFFFF},
    {94,  3, 0, 0xFFFFFFFF},
    {95,  3, 0, 0xFFFFFFFF},
    {96,  3, 0, 0xFFFFFFFF},
    {97,  3, 0, 0xFFFFFFFF},
    {98,  3, 0, 0xFFFFFFFF},
    {99,  3, 0, 0xFFFFFFFF},
    {100, 3, 0, 0xFFFFFFFF},
    {101, 3, 0, 0xFFFFFFFF},
    {102, 3, 0, 0xFFFFFFFF},
    {51,  3, 6, 0xFFFFFFFF},
    {52,  3, 6, 0xFFFFFFFF},
    {53,  3, 6, 0xFFFFFFFF},
    {54,  3, 6, 0xFFFFFFFF},
    {55,  3, 6, 0xFFFFFFFF},
    {56,  3, 6, 0xFFFFFFFF},
    {57,  3, 6, 0xFFFFFFFF},
    {58,  3, 6, 0xFFFFFFFF},
    {59,  3, 6, 0xFFFFFFFF},
    {60,  3, 6, 0xFFFFFFFF},
    {61,  3, 6, 0xFFFFFFFF},
    {62,  3, 6, 0xFFFFFFFF},
    {63,  3, 6, 0xFFFFFFFF},
    {64,  3, 6, 0xFFFFFFFF},
    {18,  3, 6, 0xFFFFFFFF},
    {19,  3, 6, 0xFFFFFFFF},
    {20,  3, 6, 0xFFFFFFFF},
    {21,  3, 6, 0xFFFFFFFF},
    {22,  3, 6, 0xFFFFFFFF},
    {23,  3, 6, 0xFFFFFFFF},
    {24,  3, 6, 0xFFFFFFFF},
    {25,  3, 6, 0xFFFFFFFF},
    {26,  3, 6, 0xFFFFFFFF},
    {27,  3, 6, 0xFFFFFFFF},
    {28,  3, 6, 0xFFFFFFFF},
    {29,  3, 6, 0xFFFFFFFF},
    {30,  3, 6, 0xFFFFFFFF},
    {31,  3, 6, 0xFFFFFFFF},
    {32,  3, 6, 0xFFFFFFFF},
    {33,  3, 6, 0xFFFFFFFF},
    {34,  3, 6, 0xFFFFFFFF},
    {35,  3, 6, 0xFFFFFFFF},
    {36,  3, 6, 0xFFFFFFFF},
    {37,  3, 6, 0xFFFFFFFF},
    {38,  3, 6, 0xFFFFFFFF},
    {39,  3, 6, 0xFFFFFFFF},
    {40,  3, 6, 0xFFFFFFFF},
    {41,  3, 6, 0xFFFFFFFF},
    {42,  3, 6, 0xFFFFFFFF},
    {43,  3, 6, 0xFFFFFFFF},
    {44,  3, 6, 0xFFFFFFFF},
    {45,  3, 6, 0xFFFFFFFF},
    {46,  3, 6, 0xFFFFFFFF},
    {47,  3, 6, 0xFFFFFFFF},
    {48,  3, 6, 0xFFFFFFFF},
    {49,  3, 6, 0xFFFFFFFF},
    {50,  3, 6, 0xFFFFFFFF},
    {65,  3, 6, 0xFFFFFFFF},
    {66,  3, 6, 0xFFFFFFFF},
    {67,  3, 6, 0xFFFFFFFF},
    {68,  3, 6, 0xFFFFFFFF},
    {0,   0, 0, 0x00000000},
    {0,   0, 0, 0x00000000},
};

void animation_actions_init_guard(void)
{
    FUNCTION_MARKER(0x800403CC, "SLUS_010.53");
    if (!animation_actions[ANIMATION_ACTION_CTOR_ALIAS].next_mask)
        animation_actions[ANIMATION_ACTION_CTOR_ALIAS].next_mask = 1;
}

void animation_actions_reset(void)
{
    memcpy(animation_actions, animation_action_defaults, sizeof(animation_actions));
}

const ANIMATION_ACTION *animation_action_at(uint32 idx)
{
    XASSERT(idx < ANIMATION_ACTION_RECORDS);

    return &animation_actions[idx];
}

uint16 animation_action_kind(uint32 idx)
{
    XASSERT(idx < ANIMATION_ACTION_RECORDS);

    return animation_actions[idx].kind;
}

static uint32 animation_action_next_mask(uint32 idx)
{
    XASSERT(idx < ANIMATION_ACTION_RECORDS);

    return animation_actions[idx].next_mask;
}

uint32 actor_next_action(MODEL_BINDING *binding, uint32 *flags_out)
{
    FUNCTION_MARKER(0x800C45D8, "RASHCDG.BIN");
    XASSERT(binding && flags_out);

    XASSERT(binding->owner.kind == MODEL_OWNER_BODY || binding->owner.kind == MODEL_OWNER_AMBIENT);
    RIDER_BODY_STATE *body = NULL;
    const uint32 *action_selection;
    if (binding->owner.kind == MODEL_OWNER_BODY)
    {
        body = binding->owner.actor.body;
        action_selection = &body->action_selection;
    }
    else if (binding->owner.kind == MODEL_OWNER_AMBIENT)
        action_selection = &binding->owner.actor.ambient->action_selection;
    else
        XASSERT(0);
    uint32 action_id = (uint16)*action_selection;
    uint32 next_action;
    *flags_out = 16;
    switch (action_id)
    {
        case 0:
            return 4;
        case 2:
        case 22:
            *flags_out = 3;
            return 11;
        case 3:
            return 7;
        case 6:
        {
            XASSERT(body && body->rider);

            RIDER_ACTOR *rider = body->rider;
            return rider->motion.spatial.speed > 0x7FFF ? 7 : action_id;
        }
        case 9:
        case 10:
        case 76:
            XASSERT(body);

            next_action = 8;
            if (!(body->action_flags & 0x20))
            {
                RIDER_ACTOR *rider = body->rider;
                XASSERT(rider);

                if (rider->motion.spatial.speed <= 0x7FFF)
                {
                    SESSION_STATE *session = cur_session;
                    next_action = 5;
                    if (rider->motion.descriptor.state.tag < session->player_count)
                    {
                        RIDER_STATE *descriptor = rider->descriptor;
                        XASSERT(descriptor);

                        if (descriptor->finish_ticks && descriptor->rank < 4 && !session->mission_phase)
                            next_action = 1;
                    }
                }
            }
            *flags_out |= 2;
            return next_action;
        case 12:
        case 13:
        case 17:
        case 23:
            *flags_out = 1;
            return 13;
        case 45:
        case 53:
        case 57:
            *flags_out = 3;
            return 51;
        case 50:
        case 51:
        case 71:
        case 79:
            return action_id;
        case 52:
        case 56:
        case 58:
            *flags_out = 3;
            return 50;
        case 54:
        case 59:
            next_action = 49;
            break;
        case 60:
        case 63:
            *flags_out = 4096;
            next_action = 69;
            break;
        case 67:
            next_action = 69;
            break;
        case 61:
        case 62:
            *flags_out = 4096;
            next_action = 70;
            break;
        case 68:
            next_action = 70;
            break;
        case 69:
        case 70:
            next_action = 71;
            break;
        case 78:
            return 79;
        default:
            if (model_owner_descriptor(binding)->state.tag >> 5 != 1)
                return 48;
            XASSERT(body);

            if (body->mode < 2 && body->action_flags & 0x20)
                return 77;
            {
                static const uint16 default_body_actions[] = {4, 11, 38, 48, 73};
                uint32 body_mode = body->mode;

                XASSERT(!(body_mode >= sizeof(default_body_actions) / sizeof(default_body_actions[0])));

                return default_body_actions[body_mode];
            }
    }
    *flags_out |= 2;
    return next_action;
}

static uint32 begin_action(uint32 type, MODEL_BINDING *binding, uint32 *flags_out);
static void apply_action_effects(uint32 type, MODEL_BINDING *binding, uint32 flags);

uint32 actor_publish_action(uint32 action_id, MODEL_BINDING *binding, uint32 flags)
{
    RIDER_BODY_STATE *body = NULL;
    uint32 *selection;
    uint32 *state_flags;
    uint32 actor_tag;
    uint32 action_kind;
    uint32 body_mode;
    SESSION_STATE *session;
    uint32 actor_flags;
    uint32 action_ticks;
    FUNCTION_MARKER(0x800C2FF4, "RASHCDG.BIN");
    XASSERT(binding != NULL);
    XASSERT(binding);

    XASSERT(binding->owner.kind == MODEL_OWNER_BODY || binding->owner.kind == MODEL_OWNER_AMBIENT);
    if (binding->owner.kind == MODEL_OWNER_BODY)
    {
        body = binding->owner.actor.body;
        XASSERT(body != NULL);
        XASSERT(body);

        actor_tag = body->descriptor.state.tag;
        selection = &body->action_selection;
        state_flags = &body->flags;
    }
    else
    {
        AMBIENT_ACTOR_STATE *ambient;
        XASSERT(!(binding->owner.kind != MODEL_OWNER_AMBIENT));

        ambient = binding->owner.actor.ambient;
        XASSERT(ambient != NULL);
        XASSERT(ambient);

        actor_tag = ambient->descriptor.state.tag;
        selection = &ambient->action_selection;
        state_flags = &ambient->flags;
    }
    if (actor_tag >> 5 != 1)
    {
        actor_flags = *state_flags;
        *selection = *selection & ~0xffffu | (uint32)(uint16)action_id << 0;
        *state_flags = (actor_flags | 0x20000000) & 0xffff00ff | 0x300;
        return 0xffff00ff;
    }
    XASSERT(body != NULL);
    XASSERT(body);

    action_kind = animation_action_kind(action_id & 65535);
    body_mode = action_kind == 0 ? 0 : action_kind < 5 ? 1 : action_kind == 5 ? 2 : action_kind == 6 ? 3 : 4;
    session = cur_session;
    actor_flags = *state_flags;
    body->mode = body_mode;
    *selection = *selection & ~0xffffu | (uint32)(uint16)action_id << 0;
    action_ticks = session->race_ticks;
    actor_flags |= 0x02000000;
    *state_flags = actor_flags;
    body->action_selection_ticks = action_ticks;
    actor_flags = body_mode - 2 < 2 ? actor_flags | 0x20000000 : actor_flags & 0xdfffffff;
    *state_flags = actor_flags;
    actor_flags = *state_flags;
    actor_flags = (flags & 0x100) ? actor_flags | 0x08000000 : actor_flags & 0xf7ffffff;
    *state_flags = actor_flags;
    *selection = *selection & ~0xff0000u | (uint32)(uint8)0 << 16;
    return actor_flags;
}

static uint32 begin_action(uint32 action_id, MODEL_BINDING *binding, uint32 *flags_out)
{
    uint32 flags = *flags_out;
    uint32 transition_mode = flags & 6;
    uint32 command_flags = flags >> 8;
    uint32 loop_requested = flags & 1;
    uint32 speed = flags >> 16 & 255;
    RIDER_BODY_STATE *body = NULL;
    uint32 *action_selection;
    uint32 *actor_flags;
    ACTOR_SPATIAL *spatial;
    uint32 actor_tag;
    ANIMATION_INSTANCE *animation;
    uint32 is_body;
    uint32 transition_gate = flags & 24;
    uint32 queued_action = 224;
    uint32 transition_allowed = 0;
    uint32 old_action;
    uint32 new_action;
    uint32 clip_id;
    const ANIMATION_EVENT *payload;
    uint32 old_group;
    uint32 new_group;
    FUNCTION_MARKER(0x800C3E9C, "RASHCDG.BIN");
    XASSERT(binding != NULL);
    XASSERT(binding);

    if (binding->owner.kind == MODEL_OWNER_BODY)
    {
        body = binding->owner.actor.body;
        XASSERT(body != NULL);
        XASSERT(body);

        actor_tag = body->descriptor.state.tag;
        action_selection = &body->action_selection;
        actor_flags = &body->flags;
        spatial = &body->spatial;
        old_action = (uint16)*action_selection;
        animation = body->animation_instance;
    }
    else
    {
        AMBIENT_ACTOR_STATE *ambient;
        XASSERT(binding->owner.kind == MODEL_OWNER_AMBIENT);

        ambient = binding->owner.actor.ambient;
        XASSERT(ambient != NULL);
        XASSERT(ambient);

        actor_tag = ambient->descriptor.state.tag;
        action_selection = &ambient->action_selection;
        actor_flags = &ambient->flags;
        spatial = &ambient->spatial;
        old_action = (uint16)*action_selection;
        animation = ambient->animation_instance;
    }
    is_body = actor_tag >> 5 == 1;
    action_id &= 65535;
    if (!(uint16)spatial->participation_flags.word)
        return 0;
    if (action_id == 11 || action_id == 77 || action_id == 13 || action_id == 78 || action_id == 4)
    {
        flags &= 0xfffffffe;
        command_flags |= 64;
    }
    int old_catalogue = !is_body && old_action >= AMBIENT_ANIMATION_FIRST;
    if (old_catalogue)
    {
        XASSERT(old_action - AMBIENT_ANIMATION_FIRST < AMBIENT_ANIMATION_COUNT);
    }
    if (!old_catalogue && animation_action_kind(old_action) == 2 && transition_mode == 4)
        transition_mode = 2;
    if (old_action == action_id && (action_id == 11 || action_id == 77 || action_id == 13 || action_id == 78 || action_id == 4))
        return 0;
    if (!is_body || transition_gate == 16 || old_action == 224)
        transition_allowed = 1;
    else if (transition_gate == 8 || transition_gate == 0)
    {
        uint32 action_kind = animation_action_kind(action_id);
        if (animation_action_next_mask(old_action) & 1u << (action_kind & 31))
            transition_allowed = 1;
        else if (!transition_gate && !(flags & 32))
        {
            queued_action = rider_body_queue_action_route(body, action_id) & 65535;
            if (queued_action != 224)
                transition_allowed = 1;
        }
    }
    if (!transition_allowed)
        return 0;
    if (queued_action != 224)
        action_id = queued_action;
    else if (is_body && !(flags & 32))
    {
        XASSERT(body != NULL);
        XASSERT(body);

        if (body->transition_count)
            body->transition_count = (uint16)0;
    }
    if (!old_action && action_id != 4)
        return 0;
    animation->flags = (flags & 64) << 7 | animation->flags & 0xffffff7f;
    new_action = action_id;
    int new_catalogue = !is_body && new_action >= AMBIENT_ANIMATION_FIRST;
    if (new_catalogue)
    {
        XASSERT(new_action - AMBIENT_ANIMATION_FIRST < AMBIENT_ANIMATION_COUNT);
    }
    old_group = old_catalogue ? ambient_animation_words[old_action - AMBIENT_ANIMATION_FIRST] >> 12 : animation_action_at(old_action)->group;
    new_group = new_catalogue ? ambient_animation_words[new_action - AMBIENT_ANIMATION_FIRST] >> 12 : animation_action_at(new_action)->group;
    if (old_group != new_group)
    {
        animation_instance_set_resource(animation, animation_pool.groups[new_group]);
        if (is_body && animation_action_kind(old_action) == 5 && animation_action_kind(new_action) == 6)
        {
            RIDER_ACTOR *attachment_rider;
            uint32 attachment_slot = 0;
            XASSERT(body != NULL);
            XASSERT(body);

            attachment_rider = body->rider;
            XASSERT(attachment_rider != NULL);
            XASSERT(attachment_rider);

            if (body->action_flags & 32)
            {
                attachment_rider = attachment_rider->motion.paired_rider;
                attachment_slot = 1;
            }
            XASSERT(attachment_rider != NULL);
            XASSERT(attachment_rider);

            model_detach_child(&attachment_rider->motion.model, binding, attachment_slot);
            binding->transform_mode = 3;
        }
    }
    uint32 next_state_flags = *actor_flags & 0xefffffff;
    *actor_flags = next_state_flags;
    if (transition_mode)
    {
        uint32 queue_mode = 1;
        if (transition_mode == 2)
        {
            *actor_flags = next_state_flags | 0x10000000;
            queue_mode = 0;
        }
        else if (!animation_instance_can_transition(animation))
        {
            if (queued_action != 224)
            {
                XASSERT(body != NULL);
                XASSERT(body);

                uint32 transition_idx = body->transition_count;
                body->transition_count = (uint16)(transition_idx + 1);
                body->transitions[transition_idx] = (uint16)action_id;
            }
            return 0;
        }
        clip_id = new_catalogue ? ambient_animation_words[new_action - AMBIENT_ANIMATION_FIRST] & 4095 : animation_action_at(new_action)->clip_idx;
        payload = animation_event_lookup(action_id);
        animation_instance_queue_transition(animation, clip_id, queue_mode, command_flags & 255, loop_requested == 0, flags >> 7 & 1, speed, payload);
    }
    else
    {
        clip_id = new_catalogue ? ambient_animation_words[new_action - AMBIENT_ANIMATION_FIRST] & 4095 : animation_action_at(new_action)->clip_idx;
        payload = animation_event_lookup(action_id);
        if (loop_requested)
            animation_instance_play_loop(animation, clip_id, command_flags & 255, speed, payload);
        else if (flags & 0x8000)
            animation_instance_play_range(animation, clip_id, command_flags & 255, 6, 11, speed, payload);
        else
            animation_instance_play_once(animation, clip_id, command_flags & 255, speed, payload);
    }
    *flags_out = flags;
    if (queued_action != 224)
        *flags_out = flags | 32;
    return 1;
}

static void apply_action_effects(uint32 type, MODEL_BINDING *binding, uint32 flags)
{
    uint32 kind;
    uint32 old;
    RIDER_BODY_STATE *body = NULL;
    RIDER_ACTOR *parent;
    ANIMATION_INSTANCE *animation;
    FUNCTION_MARKER(0x800C4454, "RASHCDG.BIN");
    type &= 65535;
    XASSERT(binding != NULL);
    XASSERT(binding);

    kind = animation_action_kind(type);
    if (binding->owner.kind == MODEL_OWNER_BODY)
    {
        body = binding->owner.actor.body;
        XASSERT(body != NULL);
        XASSERT(body);

        old = (uint16)body->action_selection;
    }
    else
    {
        AMBIENT_ACTOR_STATE *ambient;
        XASSERT(binding->owner.kind == MODEL_OWNER_AMBIENT);

        ambient = binding->owner.actor.ambient;
        XASSERT(ambient != NULL);
        XASSERT(ambient);

        old = (uint16)ambient->action_selection;
    }
    if (kind == 3)
    {
        rider_body_begin_fight_action(body, old, type, flags);
        return;
    }
    if (type)
        return;
    XASSERT(body != NULL);
    XASSERT(body);

    parent = body->rider;
    XASSERT(parent != NULL);
    XASSERT(parent);

    animation = parent->motion.animation_instance;
    if (flags & 0x8000)
        animation_instance_play_range(animation, 0, flags >> 8 & 255, 6, 11, 0, 0);
    else
        animation_instance_play_once(animation, 0, flags >> 8 & 255, 0, 0);
}

uint32 actor_finish_prev_action(uint32 type, MODEL_BINDING *binding, uint32 flags)
{
    uint32 previous;
    RIDER_BODY_STATE *body = NULL;
    FUNCTION_MARKER(0x800C4500, "RASHCDG.BIN");
    XASSERT(binding != NULL);
    XASSERT(binding);

    if (binding->owner.kind == MODEL_OWNER_BODY)
    {
        body = binding->owner.actor.body;
        XASSERT(body != NULL);
        XASSERT(body);

        previous = (uint16)body->action_selection;
    }
    else
    {
        AMBIENT_ACTOR_STATE *ambient;
        XASSERT(binding->owner.kind == MODEL_OWNER_AMBIENT);

        ambient = binding->owner.actor.ambient;
        XASSERT(ambient != NULL);
        XASSERT(ambient);

        previous = (uint16)ambient->action_selection;
        if (previous >= AMBIENT_ANIMATION_FIRST)
        {
            XASSERT(previous - AMBIENT_ANIMATION_FIRST < AMBIENT_ANIMATION_COUNT);

            return 3;
        }
    }
    if (animation_action_kind(previous) != 3)
        return 3;
    return rider_body_finish_fight_action(body, previous, type & 65535);
}

uint32 actor_play_action(uint32 action_id, MODEL_BINDING *binding, uint32 flags)
{
    FUNCTION_MARKER(0x800C4550, "RASHCDG.BIN");
    uint32 action_started;
    action_id &= 65535;
    action_started = begin_action(action_id, binding, &flags);
    if (action_started == 1)
    {
        actor_finish_prev_action(action_id, binding, flags);
        apply_action_effects(action_id, binding, flags);
        actor_publish_action(action_id, binding, flags);
    }
    return action_started;
}

enum
{
    ANIMATION_DECODE_CLIPS = 124
};

typedef struct ANIMATION_DECODE
{
    uint32 count;
    ANIMATION_CLIP clips[ANIMATION_DECODE_CLIPS];
} ANIMATION_DECODE;

static uint32 animation_decode_add_clip(ANIMATION_DECODE *decode, const uint8 *chunk, uint32 size, const uint8 *file_end)
{
    uint32 index;
    uint16 clip_word;
    ANIMATION_CLIP *clip;
    FUNCTION_MARKER(0x8005BAF8, "RASHCDI.BIN");
    index = (uint8)decode->count;
    XASSERT(index < ANIMATION_CLIP_CAPACITY);

    clip = &decode->clips[index];
    clip->data = chunk;
    clip->file_end = file_end;
    clip->size = size;
    clip->id = (uint8)index;
    clip->flags = chunk[13];
    clip->joint_count = chunk[15];
    memcpy(&clip_word, chunk + 16, sizeof(clip_word));
    clip->frame_count = clip_word;
    memcpy(&clip_word, chunk + 18, sizeof(clip_word));
    clip->period = clip_word;
    XASSERT(clip->joint_count <= ANIMATION_POSE_JOINTS && clip->frame_count != 0);
    XASSERT(!(clip->joint_count > ANIMATION_POSE_JOINTS || !clip->frame_count));

    ++decode->count;
    return 0;
}

uint32 animation_resource_decode(ANIMATION_RESOURCE *entry, uint8 *file, uint32 bytes)
{
    uint32 cursor = 0, span, count, i;
    uint32 chunk_word;
    ANIMATION_DECODE decode;
    FUNCTION_MARKER(0x8005BB6C, "RASHCDI.BIN");
    decode.count = 0;
    while (cursor < bytes)
    {
        XASSERT(!(bytes - cursor < 8));

        memcpy(&chunk_word, file + cursor + 4, sizeof(chunk_word));
        span = chunk_word;
        XASSERT(!(span < 8 || span > bytes - cursor));

        memcpy(&chunk_word, file + cursor, sizeof(chunk_word));
        if (chunk_word == 0x33444D44)
        {
            XASSERT(!(span < 24));

            if (animation_decode_add_clip(&decode, file + cursor, span, file + bytes) == UINT32_MAX)
                return UINT32_MAX;
        }
        cursor += span;
    }
    entry->flags |= 1;
    count = decode.count;
    entry->file = file;
    entry->file_bytes = bytes;
    if ((sint32)count > 0)
    {
        entry->clip_count = (uint16)count;
        entry->clip_table_allocation = heap_alloc(4 * count, 0);
        XASSERT(entry->clip_table_allocation);

        for (i = 0; i < entry->clip_count; ++i)
        {
            entry->clips[i] = decode.clips[i];
        }
    }
    else
    {
        entry->clip_count = 0;
        entry->clip_table_allocation = 0;
    }
    return 0;
}

uint32 animation_channel_cache_initialize(ANIMATION_INSTANCE *instance)
{
    XASSERT(instance);

    static const uint8 repeat_code_by_width[] = {0, 1, 1, 3, 8, 16, 32, 64};
    uint16 channel_word;

    FUNCTION_MARKER(0x8005E2BC, "RASHCDG.BIN");
    const ANIMATION_CLIP *clip = instance->clip;
    const uint8 *channel_stream = clip->data + 24;
    uint32 remaining_bytes, channel_stride, joint_channel_count, channel_idx;
    uint32 short_tail;
    uint32 cache_idx = 0;
    instance->cache_channel_count = (uint16)(4 * clip->joint_count + 3);
    remaining_bytes = clip->size;
    channel_stride = 2 * clip->frame_count;
    joint_channel_count = 4 * clip->joint_count;
    instance->cache_frame = (uint16)0xffff;
    remaining_bytes -= 24;
    if (clip->flags & 1)
    {
        for (channel_idx = 0; channel_idx < 3; ++channel_idx)
        {
            XASSERT(channel_stride <= remaining_bytes);

            remaining_bytes -= channel_stride;
            instance->channels[cache_idx].flags &= 0xfd;
            instance->channels[cache_idx].stream = channel_stream;
            instance->channels[cache_idx].file_end = clip->file_end;
            memcpy(&channel_word, channel_stream, sizeof(channel_word));
            uint32 first_sample = channel_word;

            instance->channel_samples[cache_idx][0] = (uint16)first_sample;
            instance->channel_samples[cache_idx][1] = (uint16)first_sample;
            channel_stream += 2u * clip->frame_count;

            ++cache_idx;
        }
    }
    else
    {
        for (channel_idx = 0; channel_idx < 3; ++channel_idx)
        {
            uint32 channel_flags = instance->channels[cache_idx].flags;
            instance->channel_samples[cache_idx][1] = 0;
            instance->channel_samples[cache_idx][0] = 0;
            instance->channels[cache_idx].flags = (uint8)(channel_flags & 0xfc | 2);

            ++cache_idx;
        }
    }
    short_tail = ((sint32)remaining_bytes) < 3;
    if (clip->flags & 2)
    {
        if (short_tail)
        {
            XASSERT(joint_channel_count == 0);
            XASSERT(!(joint_channel_count));

            return 0x800d0000;
        }
        do
        {
            sint32 payload_word_count;
            uint32 channel_bytes;
            XASSERT(cache_idx < 4 * ANIMATION_POSE_JOINTS + 3 && remaining_bytes >= 4);

            memcpy(&channel_word, channel_stream, sizeof(channel_word));
            payload_word_count = (sint16)channel_word;
            channel_bytes = 2 * (payload_word_count + 1u);
            XASSERT(payload_word_count >= 1 && channel_bytes <= remaining_bytes);

            memcpy(&channel_word, channel_stream + 2, sizeof(channel_word));
            XASSERT(!(channel_word & 0x8000 && channel_bytes < 8));

            uint32 channel_flags = instance->channels[cache_idx].flags | 2;
            instance->channels[cache_idx].flags = ((uint8)channel_flags);
            memcpy(&channel_word, channel_stream + 2, sizeof(channel_word));
            channel_flags = channel_flags & 0xfe | channel_word >> 15;
            instance->channels[cache_idx].flags = ((uint8)channel_flags);
            memcpy(&channel_word, channel_stream + 2, sizeof(channel_word));
            uint32 initial_accumulator = channel_word & 0x7fff;
            instance->channels[cache_idx].accumulator = initial_accumulator;
            if (initial_accumulator & 0x4000)
                instance->channels[cache_idx].accumulator = initial_accumulator | 0xffff8000;
            if (instance->channels[cache_idx].flags & 1)
            {
                uint32 product, bits;
                memcpy(&channel_word, channel_stream + 4, sizeof(channel_word));
                uint32 channel_scale = channel_word & 0x7fff;
                instance->channels[cache_idx].scale = (uint16)channel_scale;
                product = instance->channels[cache_idx].accumulator * channel_scale;
                memcpy(&channel_word, channel_stream + 6, sizeof(channel_word));
                bits = (channel_word & 0x7fff) >> 8;
                XASSERT(!(bits == 0 || bits >= sizeof(repeat_code_by_width)));

                instance->channels[cache_idx].width = ((uint8)bits);
                instance->channel_samples[cache_idx][0] = (uint16)((!9) ? product : (product >> ((uint32)9) | ((product & 0x80000000) ? (0xFFFFFFFF << 23) : 0)));
                instance->channels[cache_idx].stream = channel_stream + 6;
                instance->channels[cache_idx].file_end = clip->file_end;
                instance->channels[cache_idx].bit = (uint8)8;
                uint32 stream_flags = instance->channels[cache_idx].flags;
                instance->channels[cache_idx].remaining = 0;
                instance->channels[cache_idx].delta = (uint8)0;
                instance->channels[cache_idx].flags = ((uint8)(stream_flags & 0xfb));
                instance->channels[cache_idx].repeat_code = repeat_code_by_width[bits];
            }
            else
            {
                uint32 constant_sample = instance->channels[cache_idx].accumulator << 6;
                instance->channel_samples[cache_idx][0] = (uint16)constant_sample;
                instance->channel_samples[cache_idx][1] = (uint16)constant_sample;
            }
            uint32 initial_sample = instance->channel_samples[cache_idx][0];

            instance->channel_samples[cache_idx][1] = (uint16)initial_sample;
            memcpy(&channel_word, channel_stream, sizeof(channel_word));
            uint32 encoded_word_count = (channel_word << 16) >> 16;

            ++cache_idx;
            remaining_bytes -= 2 * (encoded_word_count + 1);
            channel_stream += 2 * (encoded_word_count + 1);
            short_tail = ((sint32)remaining_bytes) < 3;
        } while (!short_tail);
        XASSERT(cache_idx == joint_channel_count + 3);
    }
    else if (joint_channel_count)
    {
        for (channel_idx = 0; channel_idx < joint_channel_count; ++channel_idx)
        {
            XASSERT(channel_stride <= remaining_bytes);

            remaining_bytes -= channel_stride;
            instance->channels[cache_idx].flags &= 0xfd;
            instance->channels[cache_idx].stream = channel_stream;
            instance->channels[cache_idx].file_end = clip->file_end;
            memcpy(&channel_word, channel_stream, sizeof(channel_word));
            uint32 first_sample = channel_word;

            instance->channel_samples[cache_idx][0] = (uint16)first_sample;
            instance->channel_samples[cache_idx][1] = (uint16)first_sample;
            channel_stream += 2u * clip->frame_count;

            ++cache_idx;
        }
        return 0;
    }
    return short_tail;
}

static uint32 animation_channel_read_bits(ANIMATION_CHANNEL *channel)
{
    uint32 bit_offset = channel->bit;
    const uint8 *stream = channel->stream;
    uint32 bit_width = channel->width;
    uint32 current_word, decoded_bits;
    uint16 stream_word;
    FUNCTION_MARKER(0x8005E558, "RASHCDG.BIN");
    XASSERT(bit_width > 0 && bit_width < 8 && bit_offset < 16 && stream <= channel->file_end && channel->file_end - stream >= 2);
    XASSERT(!(!bit_width || bit_width >= 8 || bit_offset >= 16 || stream > channel->file_end || channel->file_end - stream < 2));

    memcpy(&stream_word, stream, sizeof(stream_word));
    current_word = stream_word;
    if (bit_offset + bit_width <= 16)
        decoded_bits = current_word >> (16 - bit_offset - bit_width) & (1u << bit_width) - 1u;
    else
    {
        XASSERT(channel->file_end - stream >= 4);

        memcpy(&stream_word, stream + 2, sizeof(stream_word));
        decoded_bits = ((current_word << 16 | stream_word) << bit_offset) >> (32 - bit_width) & 0xFF;
    }
    channel->stream = stream + ((bit_offset + bit_width) >> 3 & 0x1E);
    channel->bit = (uint8)(bit_offset + bit_width & 15);
    return decoded_bits;
}

uint32 animation_channel_cache_update(ANIMATION_INSTANCE *instance)
{
    XASSERT(instance);

    sint32 frame_idx = instance->clock.frame;
    sint32 next_frame = frame_idx + 1;
    const ANIMATION_CLIP *clip = instance->clip;
    sint32 channel_count = (sint16)instance->cache_channel_count;
    sint32 channel_idx;
    uint32 more_channels = 0;

    FUNCTION_MARKER(0x8005E5A4, "RASHCDG.BIN");
    if (clip->frame_count - 1 < next_frame)
        next_frame = frame_idx;
    for (channel_idx = 0; channel_idx < channel_count; ++channel_idx)
    {
        ANIMATION_CHANNEL *channel = &instance->channels[channel_idx];
        uint16 *samples_out = instance->channel_samples[channel_idx];
        uint32 flags = channel->flags;
        if (!(flags & 2))
        {
            const uint8 *samples = channel->stream;
            uint16 sample_word;
            uint32 sample_count = (uint32)(channel->file_end - samples) / 2u;
            XASSERT(frame_idx >= 0 && next_frame >= 0 && (uint32)frame_idx < sample_count && (uint32)next_frame < sample_count);

            memcpy(&sample_word, samples + 2 * (uint32)frame_idx, sizeof(sample_word));
            samples_out[0] = sample_word;
            memcpy(&sample_word, samples + 2 * (uint32)next_frame, sizeof(sample_word));
            samples_out[1] = sample_word;
        }
        else if (flags & 1)
        {
            sint32 prev_frame = (sint16)instance->cache_frame;
            sint32 step;
            for (step = prev_frame + 1; step < next_frame; ++step)
            {
                uint32 width = channel->width;
                sint32 decoded;
                if (flags & 4)
                {
                    sint32 remaining = ((sint32)channel->remaining) - 1;
                    channel->decoded = channel->delta;
                    flags &= ~4;
                    channel->remaining = remaining;
                    if (remaining > 0)
                        flags |= 4;
                    channel->flags = ((uint8)flags);
                }
                else
                {
                    decoded = (sint8)animation_channel_read_bits(channel);
                    channel->decoded = ((uint8)decoded);
                    if (decoded == (sint8)channel->repeat_code)
                    {
                        sint32 remaining = 0;
                        sint32 limit = 1 << width;
                        do
                        {
                            decoded = (sint8)animation_channel_read_bits(channel);
                            channel->decoded = ((uint8)decoded);
                            if (decoded != limit - 1)
                                break;
                            remaining = remaining - 1 + limit;
                        } while (1);
                        remaining += 4 + decoded;
                        decoded = (sint8)animation_channel_read_bits(channel);
                        channel->delta = ((uint8)decoded);
                        channel->decoded = ((uint8)decoded);
                        channel->remaining = remaining - 1;
                        flags |= 4;
                        channel->flags = ((uint8)flags);
                    }
                }
                decoded = (sint8)channel->decoded;
                if (decoded >> (width - 1) & 1)
                    decoded -= 1 << width;
                channel->accumulator += (uint32)(16 * decoded);
                samples_out[0] = samples_out[1];
                samples_out[1] = (uint16)((uint16)((((sint32)channel->accumulator) * channel->scale) >> 9));
            }
            if (next_frame == frame_idx)
                samples_out[0] = samples_out[1];
        }
        more_channels = channel_idx + 1 < channel_count;
    }
    instance->cache_frame = (uint16)frame_idx;
    return channel_count > 0 ? more_channels : (uint32)channel_count;
}

uint32 animation_instance_suspend(ANIMATION_INSTANCE *animation);
uint32 animation_instance_resume(ANIMATION_INSTANCE *animation);
uint32 animation_instance_evaluate_pose(ANIMATION_INSTANCE *actor);
void animation_instance_step(ANIMATION_INSTANCE *actor, uint32 delta);
static void restart_clip(ANIMATION_INSTANCE *actor);
static uint32 step_command(ANIMATION_INSTANCE *actor, uint32 delta);
static uint32 advance_clock(ANIMATION_INSTANCE *actor, uint32 delta);
uint32 animation_instance_pause(ANIMATION_INSTANCE *animation);
uint32 animation_instance_set_resource(ANIMATION_INSTANCE *object, ANIMATION_RESOURCE *set);
uint32 animation_instance_can_transition(ANIMATION_INSTANCE *object);
uint32 animation_instance_is_complete(ANIMATION_INSTANCE *object);
static uint32 resolve_command(ANIMATION_INSTANCE *object);
const ANIMATION_CLIP *animation_instance_select_clip(ANIMATION_INSTANCE *object, uint32 id);
static void start_command(ANIMATION_INSTANCE *object);
uint32 animation_instance_restart(ANIMATION_INSTANCE *object);
static void command_tail(ANIMATION_COMMAND *animation, uint32 kind);
void animation_instance_play_once(ANIMATION_INSTANCE *object, uint32 id, uint32 flags, uint32 speed, const ANIMATION_EVENT *payload);
void animation_instance_play_loop(ANIMATION_INSTANCE *object, uint32 id, uint32 flags, uint32 speed, const ANIMATION_EVENT *payload);
void animation_instance_play_range(ANIMATION_INSTANCE *object, uint32 id, uint32 flags, uint32 start, uint32 end, uint32 speed, const ANIMATION_EVENT *payload);
void animation_instance_queue_transition(ANIMATION_INSTANCE *object, uint32 target, uint32 mode, uint32 flags, uint32 play_once_after, uint32 extra, uint32 speed, const ANIMATION_EVENT *payload);
void animation_instance_read_root_quat(ANIMATION_INSTANCE *actor, QUAT *output);
void animation_instance_write_root_quat(ANIMATION_INSTANCE *actor, const QUAT *input);

uint32 animation_instance_suspend(ANIMATION_INSTANCE *animation)
{
    XASSERT(animation);

    FUNCTION_MARKER(0x8005BE20, "RASHCDG.BIN");
    if (animation->flags & 2)
    {
        uint32 paused_flags = animation->flags & 0xFFFFFFFD;
        animation->flags = paused_flags;
        return paused_flags;
    }
    return 0xFFFFFFFD;
}

uint32 animation_instance_resume(ANIMATION_INSTANCE *animation)
{
    XASSERT(animation);

    uint32 flags;
    FUNCTION_MARKER(0x8005BE44, "RASHCDG.BIN");
    flags = animation->flags;
    animation->clock.remainder = 0;
    flags |= 2;
    animation->flags = flags;
    return flags;
}

uint32 animation_instance_evaluate_pose(ANIMATION_INSTANCE *actor)
{
    XASSERT(actor);

    ANIMATION_COMMAND *descriptor = actor->commands + actor->command_index;
    FUNCTION_MARKER(0x8005D2A8, "RASHCDG.BIN");
    if (descriptor[0].kind == 3)
        animation_pose_blend(actor);
    else
    {
        animation_channel_cache_update(actor);
        animation_pose_apply(actor);
    }
    actor->flags = ((uint8)actor->flags) | 0x10;
    uint32 invert_action_mark = descriptor[0].flags & 0x10;
    if (invert_action_mark)
    {
        MODEL_BINDING *target = actor->target;
        XASSERT(target);

        uint32 *action_selection;
        XASSERT((target->owner.kind == MODEL_OWNER_BODY) || (target->owner.kind == MODEL_OWNER_AMBIENT));
        if (target->owner.kind == MODEL_OWNER_BODY)
            action_selection = &target->owner.actor.body->action_selection;
        else if (target->owner.kind == MODEL_OWNER_AMBIENT)
            action_selection = &target->owner.actor.ambient->action_selection;
        else
            XASSERT(0);
        uint32 action_word = *action_selection;
        *action_selection = action_word & 0x00FFFFFF | ((uint32)((uint8)(0u - ((uint8)(action_word >> 24))))) << 24;
        uint32 command_flags = descriptor[0].flags & 0xEF;
        descriptor[0].flags = (uint8)command_flags;
        return command_flags;
    }
    return invert_action_mark;
}

void animation_instance_step(ANIMATION_INSTANCE *actor, uint32 delta)
{
    XASSERT(actor);

    uint32 command_complete;

    FUNCTION_MARKER(0x8005CB04, "RASHCDG.BIN");
    command_complete = step_command(actor, delta);
    if (command_complete && actor->flags & 2)
    {
        uint32 next_command_idx = actor->command_index + 1;

        actor->command_index = (next_command_idx == actor->command_count ? 0 : next_command_idx);
        actor->command_index = resolve_command(actor);
        start_command(actor);
        return;
    }
    return;
}

static void restart_clip(ANIMATION_INSTANCE *actor)
{
    XASSERT(actor);

    ANIMATION_COMMAND *descriptor = actor->commands + actor->command_index;
    const ANIMATION_EVENT *events;

    FUNCTION_MARKER(0x8005C52C, "RASHCDG.BIN");
    animation_instance_select_clip(actor, descriptor[0].clip);
    actor->clock.frame = 0;
    actor->clock.remainder = 0;
    events = descriptor[0].payload;
    actor->event_cursor = events;
}

static uint32 step_command(ANIMATION_INSTANCE *instance, uint32 delta)
{
    XASSERT(instance);

    ANIMATION_COMMAND *commands = instance->commands;
    ANIMATION_COMMAND *command = commands + instance->command_index;
    const ANIMATION_CLIP *clip = instance->clip;
    uint32 command_kind = command[0].kind;
    sint32 progress;

    FUNCTION_MARKER(0x8005C58C, "RASHCDG.BIN");
    if (command_kind == 0)
    {
        advance_clock(instance, delta);
        progress = instance->clock.frame;
        if (progress >= clip->frame_count - 1)
            instance->clock.fraction = 0;
        if (progress < clip->frame_count)
            return 0;
        if (instance->repeat_count != 0xFFFF)
            instance->repeat_count -= 1;
        if (instance->repeat_count)
        {
            restart_clip(instance);
            return 0;
        }
        return 1;
    }
    if (command_kind == 1)
    {
        advance_clock(instance, delta);
        progress = instance->clock.frame;
        if (progress >= command[0].boundary.end_frame)
            instance->clock.fraction = 0;
        return progress > command[0].boundary.end_frame;
    }
    if (command_kind == 5)
        return 1;
    if (command_kind != 3)
        return 0;
    advance_clock(instance, delta);
    if (((sint32)instance->clock.frame) < command[0].arg.blend_frames)
        return 0;
    instance->clock.frame = 0;
    instance->clock.fraction = 0;
    if (command[0].flags & 4)
    {
        uint8 flags, transition_type;

        instance->command_index = instance->command_count - 1;
        commands[0].flags = command[2].flags;
        commands[0].payload = command[2].payload;
        transition_type = command[0].clip;
        commands[0].clip = (uint8)command[2].arg.clip_id;
        flags = commands[0].flags;
        commands[0].frame_period = (flags & 8) ? command[2].frame_period : 0;
        if (transition_type == 1)
        {
            commands[0].kind = 1;
            commands[0].arg.start_frame = 0;
            commands[0].boundary.end_frame = clip->frame_count - 1;
            commands[1].kind = 5;
        }
        else
        {
            commands[0].kind = 0;
            commands[0].arg.repeat_code = UINT16_MAX;
            commands[0].boundary.end_frame = 0;
            commands[1].kind = 2;
        }
        commands[1].flags = flags;
        commands[1].payload = commands[0].payload;
        commands[1].clip = commands[0].clip;
        commands[1].frame_period = commands[0].frame_period;
        commands[1].arg.jump_idx = 0;
        commands[1].boundary.end_frame = 0;
    }
    return 1;
}

static uint32 advance_clock(ANIMATION_INSTANCE *actor, uint32 delta)
{
    XASSERT(actor);

    sint32 period = actor->clock.period;
    sint32 remainder = delta + actor->clock.remainder;

    FUNCTION_MARKER(0x8005C4EC, "RASHCDG.BIN");
    while (remainder >= period)
    {
        remainder -= period;
        actor->clock.frame += 1;
    }
    actor->clock.fraction = remainder;
    actor->clock.remainder = remainder;
    return remainder < period;
}

uint32 animation_instance_pause(ANIMATION_INSTANCE *animation)
{
    XASSERT(animation);

    FUNCTION_MARKER(0x8005BE0C, "RASHCDG.BIN");
    uint32 paused_flags = animation->flags & 0xfffffffd;
    animation->flags = paused_flags;
    return paused_flags;
}

uint32 animation_instance_set_resource(ANIMATION_INSTANCE *instance, ANIMATION_RESOURCE *resource)
{
    XASSERT(instance);

    FUNCTION_MARKER(0x80012858, "SLUS_010.53");
    MODEL_BINDING *target = instance->target;
    ANIMATION_COMMAND *commands;
    instance->resource = resource ? animation_resource_require(resource) : (NULL);
    instance->cache_frame = (uint16)0;
    XASSERT(target);

    target->render_flags |= 4;
    commands = instance->commands;
    commands[0].kind = 5;
    return 5;
}

uint32 animation_instance_can_transition(ANIMATION_INSTANCE *instance)
{
    XASSERT(instance);

    FUNCTION_MARKER(0x8005BEF4, "RASHCDG.BIN");
    ANIMATION_COMMAND *commands = instance->commands;
    if (commands[0].kind == 5 || instance->command_index == 1 && commands[1].kind == 5)
        return 1;
    if (commands[0].kind >= 2 || commands[1].kind == 3)
        return 0;
    return instance->command_index == 0;
}

uint32 animation_instance_is_complete(ANIMATION_INSTANCE *instance)
{
    XASSERT(instance);

    FUNCTION_MARKER(0x8005BE58, "RASHCDG.BIN");
    ANIMATION_COMMAND *commands, *command;
    if (!(instance->flags & 2))
        return 1;
    commands = instance->commands;
    command = commands + instance->command_index;
    if ((uint32)command[0].kind == 5)
        return 1;
    if ((uint32)command[0].kind != 1 || commands[0].kind == 3 || commands[1].kind == 3)
        return 0;
    return ((sint32)instance->clock.frame) >= command[0].boundary.end_frame;
}

static uint32 resolve_command(ANIMATION_INSTANCE *instance)
{
    XASSERT(instance);

    FUNCTION_MARKER(0x8005C418, "RASHCDG.BIN");
    ANIMATION_COMMAND *commands = instance->commands;
    uint32 index = instance->command_index;
    uint32 count = instance->command_count, attempt = index, done = 0;
    for (;;)
    {
        ANIMATION_COMMAND *command = commands + index;
        sint32 prior;
        switch ((uint32)command[0].kind)
        {
            case 0:
            case 1:
            case 3:
                done = 1;
                break;
            case 2:
                index = command[0].arg.jump_idx;
                break;
            case 4:
                ++index;
                if (index == count)
                    index = 0;
                break;
            case 5:
                done = 1;
                instance->flags &= 0xfffffffd;
                break;
            default:
                break;
        }
        prior = attempt++;
        if (((sint32)count) < prior)
        {
            instance->flags &= 0xfffffffd;
            return index;
        }
        if (done)
            return index;
    }
}

const ANIMATION_CLIP *animation_instance_select_clip(ANIMATION_INSTANCE *instance, uint32 clip_id)
{
    XASSERT(instance);

    FUNCTION_MARKER(0x8005C39C, "RASHCDG.BIN");
    const ANIMATION_CLIP *cached_clip = instance->clip;
    clip_id &= 255;
    if (!cached_clip || cached_clip->id != clip_id || instance->cache_frame != 65535)
    {
        instance->clip = animation_resource_clip(instance->resource, clip_id);
        animation_channel_cache_initialize(instance);
    }
    return instance->clip;
}

static void start_command(ANIMATION_INSTANCE *instance)
{
    XASSERT(instance);

    FUNCTION_MARKER(0x8005C8F4, "RASHCDG.BIN");
    ANIMATION_COMMAND *commands = instance->commands;
    ANIMATION_COMMAND *command = commands + instance->command_index;
    uint32 command_kind = command[0].kind;
    uint32 frame_period;
    const ANIMATION_CLIP *clip;
    if (command_kind == 3)
    {
        if (!(command[0].flags & 2) || !((uint32)command[0].flags >> 7))
        {
            animation_pose_capture_transition(instance, command, &instance->transition);
            command->flags |= 2;
        }
        instance->clock.frame = 0;
        instance->event_cursor = command[0].payload;
        frame_period = (command[0].flags & 8) ? command[0].frame_period : instance->transition.period;
        if (!frame_period)
            frame_period = 10;
        instance->clock.period = frame_period;
        return;
    }
    if (command_kind != 0 && command_kind != 1)
        return;
    clip = animation_instance_select_clip(instance, command[0].clip);
    if (command_kind == 0)
        instance->clock.frame = 0;
    frame_period = (command[0].flags & 8) ? command[0].frame_period : clip->period;
    if (!frame_period)
        frame_period = 10;
    instance->clock.period = frame_period;
    instance->clock.remainder = 0;
    if (command_kind == 0)
    {
        instance->repeat_count = ((sint16)command[0].arg.repeat_code);
        instance->event_cursor = command[0].payload;
        return;
    }
    instance->event_cursor = command[0].payload;
    uint32 frame_count = clip->frame_count;
    if (command[0].boundary.end_frame >= (sint32)frame_count)
        command[0].boundary.end_frame = frame_count - 1;
    instance->clock.frame = command[0].arg.start_frame;
    return;
}

uint32 animation_instance_restart(ANIMATION_INSTANCE *instance)
{
    XASSERT(instance);

    FUNCTION_MARKER(0x8005BD74, "RASHCDG.BIN");
    instance->command_index = 0;
    instance->clock.frame = 0;
    instance->repeat_count = 0;
    instance->clock.remainder = 0;
    instance->clock.fraction = 0;
    instance->event_cursor = NULL;
    instance->clock.period = 10;
    instance->flags &= 0xe5;
    instance->command_index = resolve_command(instance);
    start_command(instance);
    uint32 command_count = instance->command_count;
    if (!command_count)
        return command_count;
    uint32 playback_flags = instance->flags & 0xfffffffd | 2;
    instance->flags = playback_flags;
    return playback_flags;
}

static void command_tail(ANIMATION_COMMAND *commands, uint32 kind)
{
    uint32 flags = commands[0].flags;
    const ANIMATION_EVENT *payload = commands[0].payload;
    uint32 clip_id = commands[0].clip, frame_period = commands[0].frame_period;
    if (kind == 2)
    {
        commands[0].arg.repeat_code = 0xffff;
        commands[0].boundary.end_frame = 0;
    }
    commands[1].kind = (uint8)kind;
    commands[1].arg.jump_idx = 0;
    commands[1].boundary.end_frame = 0;
    commands[1].payload = payload;
    commands[1].flags = (uint8)flags;
    commands[1].clip = (uint8)clip_id;
    commands[1].frame_period = (uint8)frame_period;
}

void animation_instance_play_once(ANIMATION_INSTANCE *instance, uint32 clip_id, uint32 flags, uint32 frame_period, const ANIMATION_EVENT *payload)
{
    XASSERT(instance);

    FUNCTION_MARKER(0x8005BF6C, "RASHCDG.BIN");
    ANIMATION_RESOURCE *resource = instance->resource;
    ANIMATION_COMMAND *commands = instance->commands;
    const ANIMATION_CLIP *clip = animation_resource_clip(resource, clip_id);
    uint32 frame_count = clip->frame_count;
    commands[0].flags = (uint8)flags;
    commands[0].kind = 1;
    commands[0].clip = (uint8)clip_id;
    commands[0].arg.start_frame = 0;
    commands[0].payload = payload;
    commands[0].boundary.end_frame = frame_count - 1;
    commands[0].frame_period = (uint8)((flags & 8) ? frame_period : 0);
    command_tail(commands, 5);
    animation_instance_restart(instance);
    instance->playback_initialized = 1;
}

void animation_instance_play_loop(ANIMATION_INSTANCE *instance, uint32 clip_id, uint32 flags, uint32 frame_period, const ANIMATION_EVENT *payload)
{
    XASSERT(instance);

    FUNCTION_MARKER(0x8005C0B0, "RASHCDG.BIN");
    ANIMATION_COMMAND *commands = instance->commands;
    commands[0].flags = (uint8)flags;
    commands[0].payload = payload;
    commands[0].clip = (uint8)clip_id;
    commands[0].kind = 0;
    commands[0].frame_period = (uint8)((flags & 8) ? frame_period : 0);
    command_tail(commands, 2);
    animation_instance_restart(instance);
    instance->playback_initialized = 1;
}

void animation_instance_play_range(ANIMATION_INSTANCE *instance, uint32 clip_id, uint32 flags, uint32 start_frame, uint32 end_frame, uint32 frame_period, const ANIMATION_EVENT *payload)
{
    XASSERT(instance);

    FUNCTION_MARKER(0x8005C018, "RASHCDG.BIN");
    ANIMATION_COMMAND *commands = instance->commands;
    commands[0].flags = (uint8)flags;
    commands[0].clip = (uint8)clip_id;
    commands[0].kind = 1;
    commands[0].arg.start_frame = start_frame;
    commands[0].boundary.end_frame = end_frame;
    commands[0].payload = payload;
    commands[0].frame_period = (uint8)((flags & 8) ? frame_period : 0);
    command_tail(commands, 5);
    animation_instance_restart(instance);
    instance->playback_initialized = 1;
}

void animation_instance_queue_transition(ANIMATION_INSTANCE *instance, uint32 target_clip_id, uint32 mode, uint32 flags, uint32 play_once_after, uint32 extra, uint32 frame_period, const ANIMATION_EVENT *payload)
{
    XASSERT(instance);

    FUNCTION_MARKER(0x8005C140, "RASHCDG.BIN");
    XASSERT(instance->playback_initialized);

    ANIMATION_COMMAND *commands = instance->commands;
    uint32 new_bit = flags & 1;
    uint32 old_bit = commands[0].flags & 1;
    uint32 prev_clip_id = commands[0].clip, frame, captured_period;
    play_once_after &= 255;
    if (mode == 1)
    {
        if (animation_instance_is_complete(instance))
            mode = 0;
        else if (!commands[0].kind)
            commands[0].kind = 1;
    }
    if (!mode)
        frame = instance->clock.frame;
    else if (mode == 1)
    {
        const ANIMATION_CLIP *source_clip = animation_resource_clip(instance->resource, prev_clip_id);
        frame = ((source_clip->frame_count - 1) << 16) >> 16;
        ++commands;
    }
    else
    {
        frame = 0xffffffff;
        new_bit = 0;
    }
    commands[0].flags = (uint8)flags;
    if (flags & 8)
    {
        commands[0].flags = (uint8)(flags | 8);
        commands[0].frame_period = (uint8)frame_period;
    }
    else
        commands[0].frame_period = 0;
    uint32 blend_command_flags = commands[0].flags;
    commands[0].clip = (uint8)play_once_after;
    commands[0].kind = 3;
    commands[0].arg.blend_frames = 5;
    commands[0].boundary.end_frame = 0;
    commands[0].payload = 0;
    commands[1].clip = 0;
    commands[1].flags = (uint8)flags;
    commands[1].kind = 4;
    commands[1].arg.clip_id = prev_clip_id;
    commands[1].boundary.source_frame = frame;
    commands[1].payload = 0;
    commands[2].flags = 0;
    commands[2].clip = 0;
    commands[0].flags = (uint8)(extra << 5 | blend_command_flags & 0xdf | 0x84);
    commands[1].flags = (uint8)(flags & 0xfe | old_bit);
    if (flags & 8)
        commands[2].flags |= 8;
    captured_period = commands[0].frame_period;
    uint32 target_command_flags = commands[2].flags;
    commands[2].kind = 4;
    commands[2].arg.clip_id = target_clip_id;
    commands[2].boundary.source_frame = 0;
    commands[3].clip = 0;
    commands[3].kind = 5;
    commands[2].payload = payload;
    commands[2].frame_period = (uint8)captured_period;
    commands[2].flags = (uint8)(target_command_flags & 0xfe | new_bit);
    if (!mode)
        animation_instance_restart(instance);
}

void animation_instance_read_root_quat(ANIMATION_INSTANCE *actor, QUAT *output)
{
    XASSERT(actor);

    FUNCTION_MARKER(0x8005C338, "RASHCDG.BIN");
    uint32 component;
    for (component = 0; component < 4; ++component)
    {
        output->v[component] = actor->channel_samples[3 + component][0];
    }
}

void animation_instance_write_root_quat(ANIMATION_INSTANCE *actor, const QUAT *input)
{
    XASSERT(actor);

    FUNCTION_MARKER(0x8005C36C, "RASHCDG.BIN");
    uint32 component;
    for (component = 0; component < 4; ++component)
    {
        actor->channel_samples[3 + component][0] = input->v[component];
    }
}

ANIMATION_POOL animation_pool;
ANIMATION_EVENT_DATA animation_event_data;

#pragma pack(push, 1)

typedef struct ANIMATION_EVENT_FILE_HEADER
{
    uint32 retained_word0, payload_bytes;
} ANIMATION_EVENT_FILE_HEADER;

typedef struct ANIMATION_EVENT_FILE_RECORD
{
    uint32 frame, descriptor, next_encoded;
} ANIMATION_EVENT_FILE_RECORD;

#pragma pack(pop)

typedef char animation_event_file_layout[(sizeof(ANIMATION_EVENT_FILE_HEADER) == 8 && offsetof(ANIMATION_EVENT_FILE_HEADER, payload_bytes) == 4 && sizeof(ANIMATION_EVENT_FILE_RECORD) == 12 && offsetof(ANIMATION_EVENT_FILE_RECORD, descriptor) == 4 && offsetof(ANIMATION_EVENT_FILE_RECORD, next_encoded) == 8) ? 1 : -1];

uint32 animation_pool_init(ANIMATION_POOL *owner)
{
    uint32 resource_idx = 0;
    ANIMATION_RESOURCE *entry;
    uint32 more_resources = 0;
    FUNCTION_MARKER(0x8005D130, "RASHCDI.BIN");
    free(owner->instances);
    owner->instances = NULL;
    owner->instance_count = 0;
    owner->resource_capacity = 10;
    owner->instances_allocation = NULL;
    owner->controls_allocation = NULL;
    owner->capacity = 0;
    owner->active_count = 0;
    owner->resource_count = 0;
    if (((sint32)owner->resource_capacity) <= 0)
        return more_resources;
    do
    {
        entry = &owner->resources[resource_idx];
        ++resource_idx;
        entry->flags = (uint8)0;
        entry->clip_count = (uint16)0;
        entry->clip_table_allocation = NULL;
        entry->reserved = (uint8)0;
        free(entry->file);
        entry->file = NULL;
        entry->file_bytes = 0;
        more_resources = (sint32)resource_idx < ((sint32)owner->resource_capacity);
    } while (more_resources);
    return more_resources;
}

void animation_pool_allocate(ANIMATION_POOL *owner, sint32 instance_capacity)
{
    HEAP_BLOCK *instance_reservation;
    HEAP_BLOCK *control_reservation;
    uint32 instance_idx = 0;
    ANIMATION_INSTANCE *instance;
    uint32 more_instances;
    FUNCTION_MARKER(0x8005D1A0, "RASHCDI.BIN");
    instance_reservation = heap_alloc(2108 * (uint32)instance_capacity, 0);
    owner->instances_allocation = instance_reservation;
    control_reservation = heap_alloc(60 * (uint32)instance_capacity, 0);
    owner->capacity = instance_capacity;
    owner->controls_allocation = control_reservation;
    owner->active_count = 0;
    free(owner->instances);
    owner->instances = NULL;
    owner->instance_count = 0;
    if (instance_capacity <= 0)
        return;
    XASSERT(!(!instance_reservation || !control_reservation));

    XASSERT(!((uintptr)instance_capacity > (uintptr)-1 / sizeof(*owner->instances)));

    owner->instances = malloc((uintptr)instance_capacity * sizeof(*owner->instances));
    XASSERT(owner->instances);

    owner->instance_count = instance_capacity;
    do
    {
        ++instance_idx;
        instance = &owner->instances[instance_idx - 1];
        instance->flags = 0;
        instance->resource = NULL;
        instance->commands[0].kind = 5;
        instance->command_count = 5;
        instance->joint_mask = 0xFFFFFFFF;
        instance->event_cursor = NULL;
        instance->clip = NULL;
        instance->playback_initialized = 0;
        more_instances = (sint32)instance_idx < ((sint32)owner->capacity);
    } while (more_instances);
    return;
}

ANIMATION_RESOURCE *animation_resource_require(ANIMATION_RESOURCE *resource)
{
    uint32 idx;
    for (idx = 0; idx < ANIMATION_RESOURCE_SLOTS; ++idx)
    {
        if (resource == &animation_pool.resources[idx])
            return resource;
    }
    XASSERT(0);
}

void animation_events_reset(void)
{
    free(animation_event_data.records);
    free(animation_event_data.table);
    animation_event_data = (ANIMATION_EVENT_DATA){0};
}

static const ANIMATION_EVENT *decode_event_link(uint32 offset)
{
    uint32 index;
    if (!offset)
        return NULL;
    XASSERT(offset >= 8 && (offset - 8) % 12 == 0);
    XASSERT(!(offset < 8 || (offset - 8) % 12));

    index = (offset - 8) / 12;
    XASSERT(index < animation_event_data.record_count);

    return &animation_event_data.records[index];
}

const ANIMATION_EVENT *animation_event_lookup(uint32 id)
{
    if (!animation_event_data.table)
        return NULL;
    XASSERT(id < animation_event_data.table_count);
    if (id >= animation_event_data.table_count)
        return NULL;
    return animation_event_data.table[id];
}

void animation_events_load(void)
{
    HEAP_BLOCK *reservation = NULL;
    uint32 file_bytes, record_bytes, table_offset, table_bytes, event_idx;
    uint8 *file_data = NULL;
    FUNCTION_MARKER(0x80063158, "RASHCDI.BIN");
    if (animation_event_data.allocation_ref)
        return;
    {
        uint32 file_handle = data_file_open("DATA\\ANIMNOIZ.DAT");
        reservation = 0;
        file_bytes = UINT32_MAX;
        if (file_handle != UINT32_MAX)
        {
            DATA_FILE *file_record = &data_files[file_handle];
            reservation = heap_alloc(file_record->size, 0);
            if (reservation)
            {
                file_data = malloc(file_record->size ? file_record->size : 1);
                XASSERT(file_data);

                file_bytes = data_file_read(file_handle, file_data, file_record->size);
            }
        }
        data_file_close(file_handle);
    }
    if ((sint32)file_bytes <= 0)
    {
        free(file_data);
        return;
    }
    XASSERT(file_bytes >= 16);

    const ANIMATION_EVENT_FILE_HEADER *records_header = (const ANIMATION_EVENT_FILE_HEADER *)file_data;
    record_bytes = records_header->payload_bytes;
    XASSERT(!(record_bytes > file_bytes - 16 || record_bytes % 12));

    table_offset = 8 + record_bytes;
    const ANIMATION_EVENT_FILE_HEADER *table_block = (const ANIMATION_EVENT_FILE_HEADER *)(file_data + table_offset);
    table_bytes = table_block->payload_bytes;
    XASSERT(!(table_bytes > file_bytes - table_offset - 8 || table_bytes % 4));

    animation_event_data.allocation_ref = reservation;
    animation_event_data.record_count = record_bytes / 12;
    animation_event_data.table_count = table_bytes / 4;
    if (animation_event_data.record_count)
    {
        animation_event_data.records = malloc((uintptr)animation_event_data.record_count * sizeof(*animation_event_data.records));
        XASSERT(animation_event_data.records);
    }
    for (event_idx = 0; event_idx < animation_event_data.record_count; ++event_idx)
    {
        ANIMATION_EVENT *event = &animation_event_data.records[event_idx];
        const ANIMATION_EVENT_FILE_RECORD *file_event = (const ANIMATION_EVENT_FILE_RECORD *)(file_data + 8 + 12 * event_idx);
        event->frame = file_event->frame;
        event->descriptor = file_event->descriptor;
        event->next = decode_event_link(file_event->next_encoded);
    }
    if (animation_event_data.table_count)
    {
        animation_event_data.table = malloc((uintptr)animation_event_data.table_count * sizeof(*animation_event_data.table));
        XASSERT(animation_event_data.table);
    }
    const uint32 *encoded_table = (const uint32 *)(file_data + table_offset + 8);
    for (event_idx = 0; event_idx < animation_event_data.table_count; ++event_idx)
    {
        animation_event_data.table[event_idx] = decode_event_link(encoded_table[event_idx]);
    }
    free(file_data);
}

const ANIMATION_CLIP *animation_resource_clip(ANIMATION_RESOURCE *resource, uint32 id)
{
    resource = animation_resource_require(resource);
    XASSERT(id < resource->clip_count);

    return &resource->clips[id];
}

ANIMATION_RESOURCE *animation_resource_load(ANIMATION_POOL *owner, const char *path)
{
    ANIMATION_RESOURCE *resource = NULL;
    HEAP_BLOCK *reservation = NULL;
    uint32 bytes_read = 0, resource_idx, file_handle, allocation_bytes = 0;
    uint8 *file_data = NULL;
    sint32 resource_capacity;
    FUNCTION_MARKER(0x8005BCDC, "RASHCDI.BIN");
    resource_capacity = owner->resource_capacity;
    for (resource_idx = 0; (sint32)resource_idx < resource_capacity; ++resource_idx)
    {
        if (!(owner->resources[resource_idx].flags & 1))
        {
            resource = &owner->resources[resource_idx];
            owner->resource_count += 1;
            break;
        }
    }
    XASSERT(resource);
    file_handle = data_file_open_default(path);
    if (file_handle == UINT32_MAX)
        bytes_read = UINT32_MAX;
    else
    {
        DATA_FILE *file = &data_files[file_handle];
        reservation = heap_alloc(file->size, 0);
        if (reservation)
        {
            allocation_bytes = file->size;
            file_data = malloc(allocation_bytes ? allocation_bytes : 1);
            XASSERT(file_data);

            bytes_read = data_file_read_count(file_handle, file->size, file_data);
        }
        else
            bytes_read = UINT32_MAX;
    }
    data_file_close_result(file_handle);
    XASSERT(reservation && bytes_read && bytes_read <= allocation_bytes);
    resource->file_reservation = reservation;
    animation_resource_decode(resource, file_data, bytes_read);
    return resource;
}

static uint32 animation_resource_unload(ANIMATION_RESOURCE *entry)
{
    FUNCTION_MARKER(0x8005BA9C, "RASHCDI.BIN");
    uint32 resource_loaded = entry->flags & 1;
    if (resource_loaded)
    {
        heap_release(entry->file_reservation);
        uint32 release_status = heap_release(entry->clip_table_allocation);
        free(entry->file);
        entry->flags = (uint8)0;
        entry->clip_count = (uint16)0;
        entry->clip_table_allocation = NULL;
        entry->reserved = (uint8)0;
        entry->file = NULL;
        entry->file_bytes = 0;
        return release_status;
    }
    return resource_loaded;
}

static uint32 animation_resource_release(ANIMATION_POOL *owner, ANIMATION_RESOURCE *entry)
{
    FUNCTION_MARKER(0x8005BCA0, "RASHCDI.BIN");
    animation_resource_unload(entry);
    owner->resource_count -= 1;
    return 0;
}

uint32 animation_pool_release(ANIMATION_POOL *owner)
{
    uint32 resource_capacity, index = 0;
    uint32 more_resources = 0;
    ANIMATION_RESOURCE *entry;
    FUNCTION_MARKER(0x8005D274, "RASHCDI.BIN");
    heap_release(owner->instances_allocation);
    heap_release(owner->controls_allocation);
    resource_capacity = owner->resource_capacity;
    owner->instances_allocation = NULL;
    owner->controls_allocation = NULL;
    if ((sint32)resource_capacity > 0)
    {
        do
        {
            entry = &owner->resources[index];
            if (entry->flags & 1)
                animation_resource_release(owner, entry);
            ++index;
            more_resources = (sint32)index < ((sint32)owner->resource_capacity);
        } while (more_resources);
    }
    free(owner->instances);
    owner->instances = NULL;
    owner->instance_count = 0;
    return (sint32)resource_capacity > 0 ? more_resources : resource_capacity;
}

void animation_events_unload(void)
{
    HEAP_BLOCK *reservation;
    FUNCTION_MARKER(0x8006326C, "RASHCDI.BIN");
    reservation = animation_event_data.allocation_ref;
    if (reservation)
    {
        heap_release(reservation);
        animation_event_data.allocation_ref = 0;
    }
    animation_events_reset();
}

static const ANIMATION_EVENT *dispatch_event(uint32 x, uint32 z, const ANIMATION_EVENT *event, uint32 flags)
{
    uint32 descriptor = event->descriptor;
    uint32 sound;
    uint32 kind;
    int triggered = 0;

    FUNCTION_MARKER(0x80017DA0, "SLUS_010.53");
    if (descriptor & 0x01000000 || descriptor & 0x04000000 && flags & 0x80 || descriptor & 0x02000000 && !(flags & 0x80) || descriptor & 0x40000000 && (flags >> 4 & 3) != 2)
        triggered = 1;
    else if (descriptor & 0x20000000 && (flags >> 4 & 3) == 0 && !(flags & 0x40))
    {
        uint32 sample = runtime_frame_sample() & 0xFF;

        if ((9 * sample) >> 8 == 0)
            triggered = 1;
    }

    if (!triggered)
        return event->next;

    sound = (uint16)event->descriptor;
    kind = descriptor & 0xFF000000;
    if (kind == 0x14000000)
        sound = (flags & 15) + 61;
    else if (kind == 0x09000000)
    {
        uint32 sample = runtime_frame_sample() & 0xFF;

        sound += ((descriptor >> 16 & 0xFF) * sample) >> 8;
    }
    else if (kind == 0x40000000)
    {
        uint32 side = (runtime_frame_sample() & 0xFFu) >> 7;

        sound = side + (((flags >> 4 & 3) == 1) ? 92 : 90);
    }

    race_audio_play_positioned_sound(x, z, sound, 0);
    return event->next;
}

uint32 animation_pool_step(ANIMATION_POOL *pool)
{
    uint32 active_count = pool->active_count;
    sint32 instance_capacity = pool->capacity;
    sint32 instance_idx;
    uint32 more_instances = 0;
    FUNCTION_MARKER(0x8005E1D8, "RASHCDG.BIN");
    if (!active_count || instance_capacity <= 0)
        return active_count;
    for (instance_idx = 0; instance_idx < instance_capacity; ++instance_idx)
    {
        XASSERT(pool->instances && (uint32)instance_idx < pool->instance_count);

        ANIMATION_INSTANCE *instance = &pool->instances[instance_idx];
        uint32 flags = instance->flags;
        if (flags & 2)
        {
            MODEL_BINDING *target = instance->target;
            XASSERT(target);

            if (target->render_flags & 3 || !(flags & 0x10))
                animation_instance_evaluate_pose(instance);
            if (!(instance->flags & 8))
                animation_instance_step(instance, cur_session->step_ticks);
        }
        more_instances = instance_idx + 1 < instance_capacity;
    }

    return more_instances;
}

ANIMATION_INSTANCE *animation_instance_allocate(ANIMATION_POOL *pool, MODEL_BINDING *target)
{
    FUNCTION_MARKER(0x80012884, "SLUS_010.53");
    uint32 capacity = pool->capacity;
    uint32 index = 0;
    ANIMATION_INSTANCE *slot;
    uint32 flags;
    uint32 kind;
    if (pool->active_count == capacity)
        return NULL;
    if (((sint32)capacity) > 0)
    {
        while (index < capacity)
        {
            XASSERT(pool->instances && index < pool->instance_count);

            slot = &pool->instances[index];
            if (!slot->flags)
                break;
            ++index;
        }
    }
    XASSERT(pool->instances && index < pool->instance_count);

    slot = &pool->instances[index];
    flags = slot->flags;
    XASSERT(target);

    slot->target = target;
    slot->joint_mask = 0xffffffff;
    slot->flags = flags | 5;
    kind = (geometry_model_header(geometry_model_require(target->geometry)).flags & 120) >> 3;
    if (kind == 1 || kind == 4)
    {
        slot->joint_mask = model_lod_joint_mask(kind == 4);
        slot->flags = slot->flags & 0xfffffffb | 4;
    }
    slot->commands[0].kind = 5;
    pool->active_count += 1;
    return slot;
}

uint32 animation_pool_dispatch_events(ANIMATION_POOL *pool)
{
    uint32 active_count = pool->active_count;
    uint32 instance_capacity;
    uint32 instance_idx;
    FUNCTION_MARKER(0x80018E54, "SLUS_010.53");
    if (!active_count)
        return active_count;
    instance_capacity = pool->capacity;
    if (((sint32)instance_capacity) <= 0)
        return instance_capacity;
    for (instance_idx = 0; ((sint32)instance_idx) < ((sint32)pool->capacity); ++instance_idx)
    {
        XASSERT(pool->instances && instance_idx < pool->instance_count);

        ANIMATION_INSTANCE *instance = &pool->instances[instance_idx];
        const ANIMATION_EVENT *event;
        if (!(instance->flags & 2) || !(event = instance->event_cursor))
            continue;
        while (instance->clock.frame >= event->frame)
        {
            MODEL_BINDING *target_model = instance->target;
            MODEL_BINDING *position_model;
            uint32 event_flags;
            const ACTOR_SPATIAL *spatial;
            XASSERT(target_model);

            position_model = target_model;
            event_flags = ((uint8)instance->flags) & 0x80;
            if (target_model->owner.kind == MODEL_OWNER_BODY && target_model->owner.actor.body->mode < 3)
            {
                RIDER_ACTOR *rider = target_model->owner.actor.body->rider;
                XASSERT(rider);

                position_model = &rider->motion.model;
                event_flags |= rider->descriptor->inventory.selected_item & 15 | (rider->descriptor->kind_flags & 3u) << 4;
                if (rider->motion.descriptor.state.tag < cur_session->player_count)
                    event_flags |= 0x40;
            }
            spatial = model_owner_spatial(position_model);
            XASSERT(spatial);

            event = dispatch_event(spatial->position.x, spatial->position.z, event, event_flags);
            instance->event_cursor = event;
            if (!event)
                break;
        }
    }

    return 0;
}

const ANIMATION_POSE_RULES animation_pose_rules = {
    {0, 1, 2, 3, 4, 8, 9, 10, 5, 6, 7, 14, 15, 16, 11, 12, 13},
    0x00004931,
    {{0, 160, 48}},
    {
     {{2163, 0, 0, 16241}},
     {{0, 0, 0, 16384}},
     {{0, 0, 0, 16384}},
     {{0, 0, 0, 16384}},
     {{0, 0, -1808, 16284}},
     {{0, 0, -23, 16384}},
     {{0, 0, 0, 16384}},
     {{0, 0, 0, 16384}},
     {{0, 0, -610, 16373}},
     {{0, 0, 0, 16384}},
     {{0, 0, 0, 16384}},
     {{0, 0, -306, 16381}},
     {{0, 0, 0, 16384}},
     {{0, 0, 0, 16384}},
     {{0, 0, 209, 16383}},
     {{0, 0, 0, 16384}},
     {{0, 0, 0, 16384}},
     }
};

static sint32 asr(sint32 value, uint32 shift);
static sint32 ratio_signed(sint32 numerator, sint32 denominator);
static sint32 blend_quat(uint32 amount, const QUAT *start_quat, const QUAT *end_quat, QUAT *output);
uint32 animation_pose_blend(ANIMATION_INSTANCE *actor);
void animation_pose_apply(ANIMATION_INSTANCE *actor);
static uint32 multiply_quat(const QUAT *left, const QUAT *right, QUAT *output);
static uint32 capture_joints(ANIMATION_INSTANCE *instance, const ANIMATION_CLIP *clip, QUAT joint_poses[][2], uint32 pose_slot, uint32 mirror_joints, uint32 correction_mode);
uint32 animation_pose_capture_transition(ANIMATION_INSTANCE *object, const ANIMATION_COMMAND *record, ANIMATION_TRANSITION_POSE *output);

static sint32 asr(sint32 value, uint32 shift)
{
    uint32 bits = value;

    if (!shift)
        return value;
    bits >>= shift;
    if (value < 0)
        bits |= ~0u << (32 - shift);
    return bits;
}

static sint32 ratio_signed(sint32 numerator, sint32 denominator)
{
    uint32 ratio = fixed_unsigned_ratio((numerator < 0 ? 0 - (uint32)numerator : (uint32)numerator), (denominator < 0 ? 0 - (uint32)denominator : (uint32)denominator));

    if (numerator < 0 != denominator < 0)
        ratio = 0 - ratio;
    return ratio;
}

static sint32 blend_quat(uint32 amount, const QUAT *start_quat, const QUAT *end_quat, QUAT *output)
{
    sint64 dot = 0;
    sint32 scaled_dot;
    uint32 magnitude;
    sint32 remaining = 0x10000 - amount;
    sint32 start_weight = remaining;
    sint32 end_weight = amount;
    int negative;
    uint32 i;

    for (i = 0; i < 4; ++i)
    {
        dot += start_quat->v[i] * end_quat->v[i];
    }
    /* Preserve the original low-word dot before Q14 scaling */
    scaled_dot = (uint32)asr(((uint32)dot), 14) << 2;
    negative = scaled_dot < 0;
    magnitude = negative ? 0 - (uint32)scaled_dot : (uint32)scaled_dot;
    if (((sint32)(0x10000 - magnitude)) > 16)
    {
        uint32 angle = 1024 - fixed_asin_angle(magnitude);
        sint32 denominator = rsin(angle & 0xFFF) * 16;
        uint32 start_angle = (uint32)fixed_mul(remaining, angle);
        uint32 end_angle = (uint32)fixed_mul(amount, angle);

        start_weight = ratio_signed(rsin(start_angle & 0xFFF) * 16, denominator);
        end_weight = ratio_signed(rsin(end_angle & 0xFFF) * 16, denominator);
    }
    if (negative)
        end_weight = 0u - end_weight;
    start_weight = asr((uint32)start_weight << 14, 16);
    end_weight = asr((uint32)end_weight << 14, 16);
    for (i = 0; i < 4; ++i)
    {
        sint32 start_term = fixed_mul_low_asr(start_weight, start_quat->v[i], 14);
        sint32 end_term = fixed_mul_low_asr(end_weight, end_quat->v[i], 14);

        output->v[i] = (sint16)(start_term + end_term);
    }
    return output->w;
}

uint32 animation_pose_blend(ANIMATION_INSTANCE *actor)
{
    XASSERT(actor);

    ANIMATION_COMMAND *segment = actor->commands + actor->command_index;
    sint32 segment_length = segment[0].arg.blend_frames;
    sint32 amount = ((sint32)(actor->clock.frame << 16)) / segment_length;
    sint16 position[3];
    MODEL_BINDING *binding;
    const GEOMETRY_MODEL *model;
    uint32 count;
    uint32 i;
    FUNCTION_MARKER(0x8005D36C, "RASHCDG.BIN");
    if (actor->flags & 4)
    {
        amount = ((uint32)amount) + ((uint32)(((sint32)(actor->clock.fraction << 16)) / ((sint32)((uint32)(((sint64)((sint32)actor->clock.period)) * segment_length)))));
    }
    for (i = 0; i < 3; ++i)
    {
        sint64 start_translation_term = fixed_mul(0x10000u - amount, actor->transition.translation[0].v[i]);
        sint64 end_translation_term = fixed_mul(amount, actor->transition.translation[1].v[i]);
        position[i] = (sint16)(start_translation_term + end_translation_term);
    }

    binding = actor->target;
    XASSERT(binding);

    model = geometry_model_require(binding->geometry);
    if (geometry_model_header(model).flags & 1 && !binding->parent)
    {
        sint32 scale = (sint32)geometry_model_header(model).format_value;
        for (i = 0; i < 3; ++i)
        {
            sint32 component = ((uint32)position[i]) << 12;
            position[i] = (sint16)asr(((uint32)(((sint64)component) * scale)), 24);
        }
    }
    if (segment[0].flags & 0x20)
    {
        const uint32 *action_selection;
        XASSERT((binding->owner.kind == MODEL_OWNER_BODY) || (binding->owner.kind == MODEL_OWNER_AMBIENT));
        if (binding->owner.kind == MODEL_OWNER_BODY)
            action_selection = &binding->owner.actor.body->action_selection;
        else if (binding->owner.kind == MODEL_OWNER_AMBIENT)
            action_selection = &binding->owner.actor.ambient->action_selection;
        else
            XASSERT(0);
        uint32 model_id = (uint16)(*action_selection);
        int has_action_class = binding->owner.kind == MODEL_OWNER_BODY || model_id < AMBIENT_ANIMATION_FIRST;
        if (!has_action_class)
        {
            XASSERT(model_id - AMBIENT_ANIMATION_FIRST < AMBIENT_ANIMATION_COUNT);
        }
        int preserve_vertical = has_action_class && animation_action_kind(model_id) == 8;
        position[0] = 0;
        position[2] = 0;
        if (!preserve_vertical && model_id - 69 >= 2)
            position[1] = 0;
    }
    binding->local_offset[0] = position[0];
    binding->local_offset[1] = position[1];
    binding->local_offset[2] = position[2];
    count = actor->transition.joint_count;
    for (i = 0; i < count; ++i)
    {
        if (actor->transition.mask >> (i & 31) & 1u)
        {
            const QUAT *transition_quats = actor->transition.quats[i];
            QUAT start_quat = transition_quats[0];
            QUAT end_quat = transition_quats[1];
            QUAT blended;
            QUAT32 quaternion;
            MODEL_TRANSFORM_RANGE model_transforms = binding->transforms;
            uint32 j;
            blend_quat(amount, &start_quat, &end_quat, &blended);
            for (j = 0; j < 4; ++j)
            {
                quaternion.v[j] = blended.v[j] * 4;
            }

            quaternion_to_matrix(model_transform_rotation(&model_transforms, i), &quaternion);
        }
    }

    return 0;
}

void animation_pose_apply(ANIMATION_INSTANCE *instance)
{
    XASSERT(instance);

    uint32 command_flags = (instance->commands + instance->command_index)[0].flags;
    uint32 mirror = command_flags & 1;
    uint32 joint_mask = (command_flags & 0x40) ? (UINT32_MAX) : instance->joint_mask;
    const ANIMATION_CLIP *pose_clip = instance->clip;
    MODEL_BINDING *target_model;
    uint32 parent_geometry_subtype = 0;
    QUAT quaternion;
    QUAT32 expanded_quaternion;
    sint32 sample_blend = 0;
    sint32 x_offset = 0;
    sint32 y_offset = 0;
    sint16 root_translation[3];
    FUNCTION_MARKER(0x8005D63C, "RASHCDG.BIN");
    if (instance->flags & 4)
    {
        sint32 fraction_numerator = instance->clock.fraction << 16;
        sint32 frame_period = instance->clock.period;
        sample_blend = (frame_period == 0) ? ((fraction_numerator < 0) ? 1 : (-1)) : (((fraction_numerator == INT32_MIN) && frame_period == -1) ? (INT32_MIN) : (fraction_numerator / frame_period));
    }
    target_model = instance->target;
    XASSERT(target_model);

    if (target_model->flags >> 18 & 1 && target_model->parent)
    {
        x_offset = 1148;
        y_offset = (((sint32)target_model->scale) > 65535) ? 10 : 140;
    }
    else if ((geometry_model_header(geometry_model_require(target_model->geometry)).flags & 0x78) >> 3 == 1)
    {
        MODEL_BINDING *parent_model = target_model->parent;
        if (parent_model)
            parent_geometry_subtype = (geometry_model_header(geometry_model_require(parent_model->geometry)).flags & 0xF80) >> 7;
    }
    for (uint32 axis = 0; axis < 3; ++axis)
    {
        root_translation[axis] = instance->channel_samples[axis][0];
    }

    if (sample_blend)
    {
        sint16 next_translation[3];
        for (uint32 axis = 0; axis < 3; ++axis)
        {
            next_translation[axis] = instance->channel_samples[axis][1];
        }

        for (uint32 axis = 0; axis < 3; ++axis)
        {
            root_translation[axis] = fixed_mul(0x10000u - sample_blend, root_translation[axis]) + fixed_mul(sample_blend, next_translation[axis]);
        }
    }
    if (parent_geometry_subtype == 1)
        for (uint32 axis = 0; axis < 3; ++axis)
        {
            root_translation[axis] += animation_pose_rules.translation.v[axis];
        }

    if (mirror)
        root_translation[0] = x_offset - root_translation[0];
    root_translation[1] += y_offset;
    for (uint32 axis = 0; axis < 3; ++axis)
    {
        target_model->local_offset[axis] = root_translation[axis];
    }

    for (uint32 joint_idx = 0; joint_idx < pose_clip->joint_count; ++joint_idx)
    {
        uint32 target_joint_idx = mirror ? animation_pose_rules.mirrored_joint[joint_idx] : joint_idx;
        uint32 geometry_mode;
        uint32 component;
        sint32 sample_blend_q14 = (sint16)(sample_blend >> 2);
        if ((joint_mask >> (target_joint_idx & 31) & 1) == 0)
            continue;
        target_model = instance->target;
        XASSERT(target_model);

        geometry_mode = (geometry_model_header(geometry_model_require(target_model->geometry)).flags & 0x78) >> 3;
        for (component = 0; component < 4; ++component)
        {
            const uint16 *sample_pair = instance->channel_samples[3 + 4 * joint_idx + component];
            sint32 cur_sample = (sint16)sample_pair[0];
            if (sample_blend_q14)
                quaternion.v[component] = (((0x4000 - sample_blend_q14) * cur_sample) >> 14) + ((sample_blend_q14 * (sint16)sample_pair[1]) >> 14);
            else
                quaternion.v[component] = cur_sample;
        }

        if ((geometry_mode == 1 || geometry_mode == 4) && parent_geometry_subtype == 1 && animation_pose_rules.correction_mask >> (joint_idx & 31) & 1)
        {
            multiply_quat(&animation_pose_rules.correction[joint_idx], &quaternion, &quaternion);
        }
        if (mirror)
        {
            if ((geometry_mode == 1 || geometry_mode == 4) && joint_idx == 0)
            {
                QUAT unmirrored = quaternion;
                quaternion.x = (sint16)-unmirrored.z;
                quaternion.y = (sint16)-unmirrored.w;
                quaternion.z = (sint16)-unmirrored.x;
                quaternion.w = (sint16)-unmirrored.y;
            }
            else if (geometry_mode == 1 || geometry_mode == 4 || geometry_mode == 5)
            {
                quaternion.x = (sint16)-quaternion.x;
                quaternion.y = (sint16)-quaternion.y;
            }
            else
            {
                quaternion.y = (sint16)-quaternion.y;
                quaternion.z = (sint16)-quaternion.z;
            }
        }
        for (component = 0; component < 4; ++component)
        {
            expanded_quaternion.v[component] = quaternion.v[component] * 4;
        }

        target_model = instance->target;
        XASSERT(target_model);

        MODEL_TRANSFORM_RANGE model_transforms = target_model->transforms;
        quaternion_to_matrix(model_transform_rotation(&model_transforms, target_joint_idx), &expanded_quaternion);
    }

    target_model = instance->target;
    XASSERT(target_model);

    if (target_model->owner.kind != MODEL_OWNER_BODY || ((uint16)target_model->owner.actor.body->action_selection) != 42)
        return;
    {
        sint32 fraction_numerator = instance->clock.fraction << 16;
        sint32 frame_period = instance->clock.period;
        sint32 frame_fraction = (frame_period == 0) ? ((fraction_numerator < 0) ? 1 : (-1)) : (((fraction_numerator == INT32_MIN) && frame_period == -1) ? (INT32_MIN) : (fraction_numerator / frame_period));
        sint32 frame_position = (instance->clock.frame << 16) + frame_fraction;
        ANIMATION_RESOURCE *clip_resource = animation_resource_require(instance->resource);
        const ANIMATION_CLIP *command_clip;
        sint32 last_frame;
        sint32 pose_steer_angle;
        sint32 rotation_angle;
        sint32 c;
        sint32 s;
        uint32 rotation[5];
        command_clip = animation_resource_clip(clip_resource, (instance->commands + instance->command_index)[0].clip);
        last_frame = (sint16)(command_clip->frame_count - 1);
        RIDER_ACTOR *rider = target_model->owner.actor.body->rider;
        XASSERT(rider);

        pose_steer_angle = rider->dynamics.steer_angle;
        if (frame_position < ((sint32)(((uint32)(last_frame / 2)) << 16)))
        {
            sint32 doubled_frame = ((uint32)frame_position) << 1;
            sint32 steer_weight = (last_frame == 0) ? ((doubled_frame < 0) ? 1 : (-1)) : (((doubled_frame == INT32_MIN) && last_frame == -1) ? (INT32_MIN) : (doubled_frame / last_frame));
            pose_steer_angle = (uint32)fixed_mul(pose_steer_angle, steer_weight);
        }
        rotation_angle = ((sint32)(652 * (uint32)pose_steer_angle)) >> 16;
        c = (sint16)((uint16)rcos(rotation_angle & 0xFFF));
        s = (sint16)((uint16)rsin(rotation_angle & 0xFFF));
        rotation[0] = ((uint16)c) | ((uint32)((uint16)s)) << 16;
        rotation[1] = ((uint32)((uint16)-s)) << 16;
        rotation[2] = (uint16)c;
        rotation[3] = 0;
        rotation[4] = 4096;
        for (uint32 control_idx = 0; control_idx < 5; ++control_idx)
        {
            xport_gte_write_control(control_idx, rotation[control_idx]);
        }

        for (uint32 column = 0; column < 3; ++column)
        {
            MODEL_BINDING *column_binding = instance->target;
            XASSERT(column_binding);

            MODEL_TRANSFORM_RANGE column_transforms = column_binding->transforms;
            sint16 *native_rotation = model_transform_rotation(&column_transforms, 0);
            for (uint32 row = 0; row < 3; ++row)
            {
                xport_gte_write_data(9 + row, (uint16)native_rotation[3 * row + column]);
            }

            xport_gte_execute(0x49E012);
            for (uint32 row = 0; row < 3; ++row)
            {
                native_rotation[3 * row + column] = (uint16)xport_gte_read_data(9 + row);
            }
        }

        for (uint32 control_idx = 0; control_idx < 5; ++control_idx)
        {
            xport_gte_write_control(control_idx, rotation[control_idx]);
        }

        MODEL_BINDING *position_binding = instance->target;
        XASSERT(position_binding);

        xport_gte_write_data(0, (uint16)position_binding->local_offset[0] | ((uint32)(uint16)position_binding->local_offset[1]) << 16);
        /* VZ0 consumes only its low halfword */
        xport_gte_write_data(1, (uint16)position_binding->local_offset[2]);
        xport_gte_execute(0x486012);
        for (uint32 axis = 0; axis < 3; ++axis)
        {
            position_binding->local_offset[axis] = xport_gte_read_data(9 + axis);
        }

        return;
    }
}

static uint32 multiply_quat(const QUAT *left, const QUAT *right, QUAT *output)
{
    uint32 a[4], b[4], r[4], i;
    for (i = 0; i < 4; ++i)
    {
        a[i] = (sint32)((uint32)((uint16)left->v[i]) << 16) >> 16;
        b[i] = (sint32)((uint32)((uint16)right->v[i]) << 16) >> 16;
    }
    r[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
    r[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    r[1] = a[3] * b[1] + a[1] * b[3] + a[2] * b[0] - a[0] * b[2];
    r[2] = a[3] * b[2] + a[2] * b[3] + a[0] * b[1] - a[1] * b[0];
    for (i = 0; i < 4; ++i)
    {
        output->v[i] = (sint16)((sint32)r[i] >> 14);
    }
    return (uint16)output->w;
}

static uint32 capture_joints(ANIMATION_INSTANCE *instance, const ANIMATION_CLIP *clip, QUAT joint_poses[][2], uint32 pose_slot, uint32 mirror_joints, uint32 correction_mode)
{
    uint32 joint_idx = 0;
    uint32 joint_mask = 0;
    if (!clip->joint_count)
        return 0;
    XASSERT(instance);

    do
    {
        uint32 mapped_joint = mirror_joints ? animation_pose_rules.mirrored_joint[joint_idx] : joint_idx;
        MODEL_BINDING *target_model = instance->target;
        XASSERT(target_model);

        uint32 model_kind = (geometry_model_header(geometry_model_require(target_model->geometry)).flags & 0x78u) >> 3;
        QUAT joint_rotation;
        QUAT output_rotation;
        uint32 component_idx;
        joint_mask |= 1u << (mapped_joint & 31);
        for (component_idx = 0; component_idx < 4; ++component_idx)
        {
            joint_rotation.v[component_idx] = instance->channel_samples[3 + 4 * joint_idx + component_idx][0];
        }

        if ((model_kind == 1 || model_kind == 4) && correction_mode == 1 && animation_pose_rules.correction_mask >> (mapped_joint & 31) & 1)
        {
            multiply_quat(&animation_pose_rules.correction[mapped_joint], &joint_rotation, &joint_rotation);
        }
        for (component_idx = 0; component_idx < 4; ++component_idx)
        {
            output_rotation.v[component_idx] = joint_rotation.v[component_idx];
        }

        if (mirror_joints)
        {
            if ((model_kind == 1 || model_kind == 4) && mapped_joint == 0)
            {
                output_rotation.x = (sint16)-joint_rotation.z;
                output_rotation.y = (sint16)-joint_rotation.w;
                output_rotation.z = (sint16)-joint_rotation.x;
                output_rotation.w = (sint16)-joint_rotation.y;
            }
            else if (model_kind == 1 || model_kind == 4 || model_kind == 5)
            {
                output_rotation.x = (sint16)-joint_rotation.x;
                output_rotation.y = (sint16)-joint_rotation.y;
            }
            else
            {
                output_rotation.y = (sint16)-joint_rotation.y;
                output_rotation.z = (sint16)-joint_rotation.z;
            }
        }
        for (component_idx = 0; component_idx < 4; ++component_idx)
        {
            joint_poses[mapped_joint][pose_slot].v[component_idx] = output_rotation.v[component_idx];
        }

        ++joint_idx;
    } while (joint_idx < clip->joint_count);
    return joint_mask;
}

uint32 animation_pose_capture_transition(ANIMATION_INSTANCE *instance, const ANIMATION_COMMAND *transition_commands, ANIMATION_TRANSITION_POSE *transition_pose)
{
    XASSERT(instance);

    FUNCTION_MARKER(0x8005CB70, "RASHCDG.BIN");
    MODEL_BINDING *binding;
    uint32 joint_mask;
    uint32 target_clip_id;
    uint32 correction = 0;
    uint32 translation_offset_x = 0;
    uint32 translation_offset_y = 0;
    uint32 mirror;
    uint32 pose_masks[2];
    uint32 pose_idx;
    uint32 axis;
    ANIMATION_TRANSLATION translation;
    const ANIMATION_CLIP *pose_clip = NULL;
    transition_pose->period = 10;
    binding = instance->target;
    XASSERT(binding);

    target_clip_id = (uint8)transition_commands[2].arg.clip_id;
    if (binding->flags & 0x40000 && binding->parent)
    {
        translation_offset_x = 1148;
        translation_offset_y = (((sint32)binding->scale) > 65535) ? 10 : 140;
    }
    else
    {
        binding = instance->target;
        XASSERT(binding);

        if ((geometry_model_header(geometry_model_require(binding->geometry)).flags & 0x78) >> 3 == 1)
        {
            MODEL_BINDING *parent_model = binding->parent;
            if (parent_model)
                correction = (geometry_model_header(geometry_model_require(parent_model->geometry)).flags & 0xf80) >> 7;
        }
    }
    for (pose_idx = 0; pose_idx < 2; ++pose_idx)
    {
        if (pose_idx)
            pose_clip = animation_instance_select_clip(instance, target_clip_id);
        translation.v[0] = instance->channel_samples[0][0];
        if (!pose_idx)
            pose_clip = instance->clip;
        mirror = transition_commands[pose_idx ? 2 : 1].flags & 1;
        translation.v[1] = instance->channel_samples[1][0];
        translation.v[2] = instance->channel_samples[2][0];
        if (correction == 1)
            for (axis = 0; axis < 3; ++axis)
            {
                translation.v[axis] = (sint16)(translation.v[axis] + animation_pose_rules.translation.v[axis]);
            }

        transition_pose->translation[pose_idx].v[0] = (sint16)(mirror ? (translation_offset_x - translation.v[0]) : translation.v[0]);
        transition_pose->translation[pose_idx].v[1] = (sint16)(translation.v[1] + translation_offset_y);
        transition_pose->translation[pose_idx].v[2] = translation.v[2];
        if (pose_idx)
            transition_pose->joint_count = ANIMATION_TRANSITION_JOINTS;
        pose_masks[pose_idx] = capture_joints(instance, pose_clip, transition_pose->quats, pose_idx, mirror, correction);
    }

    joint_mask = pose_masks[0] & pose_masks[1] & instance->joint_mask;
    transition_pose->mask = joint_mask;
    return joint_mask;
}
