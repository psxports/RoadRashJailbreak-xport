#include <string.h>
#include <stdlib.h>

#include "input.h"
#include "online.h"
#include "xport.h"
#include "psx.h"
#include "effects.h"
#include "animation.h"
#include "audio.h"
#include "camera.h"
#include "common.h"
#include "race_audio.h"
#include "race_hud.h"
#include "race_ui.h"
#include "rider.h"
#include "rider_body.h"
#include "runtime.h"
#include "environment.h"
#include "session.h"

/* Windows digital-pad boundary backed by the reused AA PsyQ PadRead.
 * Keyboard devices have no analog mode or vibration actuators. */

void input_read(void)
{
    uint32 buttons = online_pad(0) ^ 0xffff;
    pad_ports[0].status = 0;
    pad_ports[0].type = 0x41;
    pad_ports[0].payload[0] = (uint8)(buttons >> 8);
    pad_ports[0].payload[1] = (uint8)buttons;
    memset(pad_ports[0].payload + 2, 0, 4);
    pad_input_sample();
}

void input_latch(void)
{
    pad_process_input();
}

/* Raw PSX controller decoding and original per-button repeat state. */

PAD_PORT_PACKET pad_ports[PAD_PORT_COUNT];

PAD_INPUT pad_sampled[PAD_INPUT_COUNT], pad_latched[PAD_INPUT_COUNT];
PAD_CONTROL_STATE pad_control;
static const uint32 pad_button_masks[15] = {32768, 8192, 4096, 16384, 128, 32, 16, 64, 4, 1, 8, 2, 2048, 256, 512};
static const uint32 pad_mappings[PAD_MAPPING_COUNT][PAD_ACTION_COUNT] = {
    {13, 12, 5,  7,  4,  0,  1,  3,  9,  10, 8,  11, 6, 2,  3 },
    {13, 12, 11, 10, 8,  0,  1,  3,  9,  6,  5,  7,  4, 2,  3 },
    {13, 12, 9,  7,  4,  0,  1,  3,  6,  8,  11, 10, 5, 2,  3 },
    {13, 12, 3,  19, 19, 19, 19, 19, 14, 10, 8,  11, 9, 17, 18},
    {13, 12, 3,  19, 19, 19, 19, 19, 14, 8,  11, 10, 9, 17, 18},
};

static const PAD_COMBAT_CHORD pad_combat_chords[PAD_COMBAT_CHORD_COUNT] = {
    {12, PAD_COMBAT_NO_SECONDARY},
    {9,  PAD_COMBAT_NO_SECONDARY},
    {10, PAD_COMBAT_NO_SECONDARY},
    {11, PAD_COMBAT_NO_SECONDARY},
    {11, 13                     },
    {9,  13                     },
    {10, 13                     },
    {9,  14                     },
    {11, 14                     },
};

const PAD_COMBAT_CHORD *pad_combat_chord(uint32 index)
{
    XASSERT(!(index >= PAD_COMBAT_CHORD_COUNT));

    return &pad_combat_chords[index];
}

void pad_input_set_mode(PAD_INPUT *pad, uint32 mode)
{
    FUNCTION_MARKER(0x8001C4A8, "SLUS_010.53");
    const uint32 *table = pad_mappings[mode];
    pad->mapping = table;
    pad->mode = mode + 1;
}

uint32 pad_input_sample(void)
{
    FUNCTION_MARKER(0x8001C5F8, "SLUS_010.53");
    uint32 pad_count, has_multitap, direct_pad_count_supported, pad_idx;
    PAD_INPUT *pad_input = pad_sampled;
    pad_control.missing_controller = 0;
    has_multitap = (uint32)pad_ports[0].type >> 4 == 8;
    pad_count = cur_session->pad_count;
    direct_pad_count_supported = ((sint32)pad_count) < 3;
    if (!has_multitap && !direct_pad_count_supported)
    {
        pad_count = 2;
        if (!session_state.race_control.demo_mode)
        {
            pad_control.missing_controller = 1;
        }
    }
    if (((sint32)pad_count) <= 0)
        return direct_pad_count_supported;
    for (pad_idx = 0; pad_idx < pad_count; ++pad_idx, ++pad_input)
    {
        uint8 *packet_bytes = (uint8 *)&pad_ports[has_multitap ? 0 : pad_idx] + (has_multitap ? 2 + 8 * pad_idx : 0);
        uint32 inverted_packet, device_type, prev_device_type, button_idx, button_count = 15, button_down[19], packed_packet;
        uint8 packet_snapshot[8];
        pad_port_read(pad_idx, packet_bytes);
        pad_input->analog = 0;
        pad_input->ticks = cur_session->ticks;
        if (has_multitap)
            for (uint32 packet_byte_idx = 0; packet_byte_idx < 8; ++packet_byte_idx)
            {
                packet_snapshot[packet_byte_idx] = packet_bytes[packet_byte_idx];
            }
        memcpy(&packed_packet, has_multitap ? packet_snapshot : packet_bytes, sizeof(packed_packet));
        inverted_packet = ~packed_packet;
        pad_input->bits = inverted_packet;
        if (!(inverted_packet & 255))
        {
            if (!session_state.race_control.demo_mode && (pad_idx < 2 || (uint32)cur_session->team_setting[pad_idx - 2] == 1))
                pad_control.missing_controller = 1;
            pad_input->disconnected = 1;
            pad_input->bits = 0;
        }
        else
        {
            prev_device_type = pad_input->device;
            pad_input->disconnected = 0;
            device_type = (~pad_input->bits & 0xff00) >> 8;
            pad_input->device = device_type;
            if (prev_device_type != device_type)
            {
                uint32 input_mode = pad_input->mode;
                if (device_type == 0x73)
                    pad_input_set_mode(pad_input, input_mode - 1 < 2 ? 3 : 4);
                else if (device_type == 0x41)
                    pad_input_set_mode(pad_input, (input_mode == 4 || input_mode == 1) ? 0 : 2);
            }
            device_type = pad_input->device;
            if (device_type == 0x73)
                pad_input->analog = 1;
            else if (device_type != 0x41)
                pad_input->device = 0;
            pad_input->axes[0] = ((uint8)(has_multitap ? packet_snapshot[7] : (uint32)packet_bytes[7]));
            pad_input->axes[1] = ((uint8)(has_multitap ? packet_snapshot[5] : (uint32)packet_bytes[5]));
            pad_input->axes[2] = ((uint8)(has_multitap ? packet_snapshot[6] : (uint32)packet_bytes[6]));
            pad_input->bits = pad_input->bits >> 24 | pad_input->bits >> 8 & 0xff00;
        }
        for (button_idx = 0; button_idx < 15; ++button_idx)
        {
            button_down[button_idx] = pad_input->bits & pad_button_masks[button_idx];
        }
        if (pad_input->analog)
        {
            button_count = 19;
            button_down[15] = (uint32)pad_input->axes[1] == 0;
            button_down[16] = (uint32)pad_input->axes[1] == 255;
            button_down[17] = (uint32)pad_input->axes[0] == 0;
            button_down[18] = (uint32)pad_input->axes[0] == 255;
        }
        for (button_idx = 0; button_idx < button_count; ++button_idx)
        {
            PAD_BUTTON *button_state = &pad_input->buttons[button_idx];
            if (button_down[button_idx])
            {
                if (((sint32)button_state->held) > 0)
                {
                    if ((uint32)button_state->repeat_phase < 128 && (uint32)button_state->repeat_ticks >= ((uint32)button_state->repeat_phase ? 31 : 3u))
                    {
                        button_state->repeat_phase = PAD_BUTTON_REPEAT_PERIODIC;
                        button_state->event = ((uint8)255);
                        button_state->repeat_ticks = ((uint8)0);
                    }
                    button_state->repeat_ticks = ((uint8)(button_state->repeat_ticks + 1));
                }
                else
                {
                    button_state->held = pad_input->ticks;
                    button_state->event = ((uint8)((uint32)button_state->released_ticks < 11 ? 2 : 1));
                    button_state->released_ticks = ((uint8)0);
                    button_state->repeat_ticks = ((uint8)0);
                    button_state->repeat_phase = PAD_BUTTON_REPEAT_INITIAL;
                }
            }
            else
            {
                button_state->repeat_phase = PAD_BUTTON_REPEAT_PERIODIC;
                if (((sint32)button_state->held) > 0)
                    button_state->held -= pad_input->ticks;
            }
            if ((uint32)button_state->released_ticks < 31)
                button_state->released_ticks = ((uint8)(button_state->released_ticks + 1));
        }
        pad_actuators_update(pad_idx, has_multitap);
    }
    return 0;
}

uint32 pad_input_init(void)
{
    unsigned index;
    FUNCTION_MARKER(0x8001C4D0, "SLUS_010.53");
    memset(&pad_latched[0], 0, sizeof(pad_latched[0]));
    pad_input_set_mode(&pad_latched[0], 0);
    for (index = 0; index < PAD_POLLED_BUTTON_COUNT; ++index)
    {
        pad_latched[0].buttons[18 - index].released_ticks = 30;
    }
    for (index = 1; index < PAD_INPUT_COUNT; ++index)
    {
        pad_latched[index] = pad_latched[0];
    }
    xport_bios_enter_critical();
    memcpy(pad_sampled, pad_latched, sizeof(pad_sampled));
    host_exit_critical();
    return 0;
}

static sint32 axis_scale(uint32 input, const PAD_AXIS_CURVE *response)
{
    const uint16 *curve = response->values;
    sint32 centered_axis = (sint32)input - 127;
    sint32 magnitude = centered_axis < 0 ? 1 - centered_axis : centered_axis;
    uint32 threshold = environment_tuning.axis_deadzone;
    uint32 step = environment_tuning.axis_step;
    const uint16 *limit = curve + 4;
    uint32 total;
    sint32 scaled_magnitude;
    FUNCTION_MARKER(0x8001CA58, "SLUS_010.53");
    if ((sint32)threshold >= magnitude)
        return 0;
    total = threshold + step;
    while ((sint32)total < magnitude && curve < limit)
    {
        total += step;
        ++curve;
    }
    if (curve < limit)
    {
        uint32 offset = magnitude - (total - step);
        scaled_magnitude = (*curve) + (sint32)(offset * (curve[1] - (*curve))) / (sint32)step;
    }
    else if (magnitude < 128)
    {
        sint32 adjusted = step - (total - 128);
        uint32 offset = magnitude + step - total;
        scaled_magnitude = (*curve) + (sint32)(offset * (curve[1] - (*curve))) / adjusted;
    }
    else
    {
        scaled_magnitude = 0x10000;
    }
    return centered_axis < 0 ? -scaled_magnitude : scaled_magnitude;
}

uint32 pad_process_input(void)
{
    SESSION_STATE *session;
    uint32 pad_count;
    uint32 pad_idx;
    uint32 mode_changed = 0;
    sint32 session_mode;
    FUNCTION_MARKER(0x8001CB3C, "SLUS_010.53");
    xport_bios_enter_critical();
    memcpy(pad_latched, pad_sampled, sizeof(pad_latched));
    pad_count = cur_session->pad_count;
    for (pad_idx = 0; ((sint32)pad_idx) < ((sint32)pad_count); ++pad_idx)
    {
        uint32 button_idx;
        PAD_BUTTON *button_state = pad_sampled[pad_idx].buttons;
        for (button_idx = 0; button_idx < 19; ++button_idx, ++button_state)
        {
            uint32 held = button_state->held;
            button_state->event = (uint8)0;
            if (((sint32)held) < 0)
                held = 0;
            button_state->held = held;
        }
    }

    session = cur_session;
    session_mode = (sint8)session->mode;
    if (session_mode == 2)
    {
        host_exit_critical();
        return 0;
    }
    if (session_mode == 1 && pad_control.missing_controller)
    {
        session->mode = (uint8)3;
        mode_changed = 1;
    }
    else
    {
        session = cur_session;
        pad_count = session->pad_count;
        pad_idx = 0;
        if (pad_count)
        {
            do
            {
                PAD_INPUT *input = &pad_latched[pad_idx];
                const uint32 *map = input->mapping;
                if (input->buttons[map[1]].event)
                {
                    if (((session->mode | ((uint32)session->restart_pending) << 24) & 0xFF0000FF) == 1)
                    {
                        session->mode = (uint8)3;
                        pad_control.pause_player = pad_idx;
                        mode_changed = 1;
                    }
                    else if (((sint8)session->mode) == 6)
                        result_screen_state.continue_requested = 1;
                }
                session = cur_session;
                pad_count = session->pad_count;
                ++pad_idx;
            } while (pad_idx < pad_count);
        }
    }
    session = cur_session;
    if (session->restart_pending)
    {
        session->mode = (uint8)1;
        mode_changed = 1;
    }
    session = cur_session;
    session_mode = (sint8)session->mode;
    if (session_mode == 1 && !mode_changed)
        session->frame_ticks = session->ticks - session->prev_ticks;
    else if (session_mode == 1 && ((sint8)session->step_requested))
    {
        session->step_ticks = 15;
        session->frame_ticks = 15;
    }
    else
    {
        session->step_ticks = 0;
        session->frame_ticks = 0;
    }
    session = cur_session;
    {
        uint32 demo_mode = session_state.race_control.demo_mode;
        session->prev_ticks = session->ticks;
        if (demo_mode)
        {
            if (pad_latched[0].bits || pad_latched[1].bits || pad_latched[2].bits || pad_latched[3].bits)
            {
                session = cur_session;
                session->mode = (uint8)2;
            }
            return 0;
        }
    }
    host_exit_critical();
    if (mode_changed)
    {
        audio_levels_suspend(((sint8)cur_session->mode) == 3);
    }
    {
        pad_count = cur_session->pad_count;
        if ((uint32)(pad_ports[0].type >> 4) != 8 && ((sint32)pad_count) >= 3)
            pad_count = 2;
    }
    for (pad_idx = 0; ((sint32)pad_idx) < ((sint32)pad_count); ++pad_idx)
    {
        PAD_INPUT *input = &pad_latched[pad_idx];
        RIDER_ACTOR *input_rider;
        uint32 input_enabled;
        CAMERA *input_camera = NULL;
        uint32 *idle_counter = &pad_control.rumble_idle_frames[pad_idx];
        if (!pad_idx)
        {
            input_rider = rider_actor_roots.primary;
            XASSERT(input_rider);

            input_enabled = (input_rider->motion.input_flags >> 27 ^ 1) & 1;
            input_camera = &cameras[0];
        }
        else if (pad_idx == 1)
        {
            input_rider = rider_actor_roots.secondary;
            if (input_rider)
            {
                input_enabled = (input_rider->motion.input_flags >> 27 ^ 1) & 1;
                input_camera = &cameras[1];
            }
            else
            {
                RIDER_ACTOR *primary_input_rider = rider_actor_roots.primary;
                XASSERT(primary_input_rider);

                input_rider = primary_input_rider->motion.paired_rider;
                input_enabled = (primary_input_rider->motion.input_flags >> 27 ^ 1) & 1;
            }
        }
        else if (pad_idx == 2)
        {
            RIDER_ACTOR *primary_input_rider = rider_actor_roots.primary;
            XASSERT(primary_input_rider);

            input_rider = primary_input_rider->motion.paired_rider;
            input_enabled = 0;
            if (!(primary_input_rider->motion.input_flags & 0x08000000))
            {
                input_enabled = cur_session->team_setting[0] == 1;
            }
        }
        else
        {
            RIDER_ACTOR *secondary_input_rider = rider_actor_roots.secondary;
            XASSERT(secondary_input_rider);

            input_rider = secondary_input_rider->motion.paired_rider;
            input_enabled = 0;
            if (!(secondary_input_rider->motion.input_flags & 0x08000000))
            {
                input_enabled = cur_session->team_setting[1] == 1;
            }
        }
        if (((sint8)cur_session->mode) != 1 || !input_enabled)
        {
            pad_motor_level(pad_idx, -1, 0);
            pad_motor_pulse(pad_idx, -1);
            *idle_counter = 0;
            continue;
        }
        if (input->analog)
        {
            pad_control.analog[pad_idx][PAD_ANALOG_DRIVE] = axis_scale(input->axes[1], &environment_tuning.drive_curve);
            pad_control.analog[pad_idx][PAD_ANALOG_STEER] = axis_scale(input->axes[2], &environment_tuning.steer_curve);
        }
        {
            XASSERT(input_rider);

            RIDER_BODY_STATE *input_body = input_rider->motion.body;
            rider_body_require(input_body);
            if (((uint16)input_body->spatial.participation_flags.word))
            {
                if (input_body->mode < 2)
                {
                    uint32 set_flags = 0;
                    uint32 clear_flags = 0;
                    uint32 pressed;
                    if (input->analog)
                    {
                        sint32 analog_drive_event = (sint8)input->buttons[15].event;
                        set_flags = analog_drive_event > 0;
                        if (((sint8)input->buttons[16].event) > 0)
                            set_flags |= 0x20;
                        if (((sint8)input->buttons[18].event) >= 2)
                            set_flags |= 4;
                        pressed = 0;
                        if (analog_drive_event >= 2 && ((sint8)input_rider->pose.boost_count) > 0)
                        {
                            pressed = 1;
                            set_flags |= 0x0C;
                        }
                        if (((sint8)input->buttons[16].event) >= 2 && ((sint32)input->buttons[18].held) > 0)
                            set_flags |= 0x400;
                    }
                    else
                    {
                        const uint32 *map = input->mapping;
                        uint32 input_flags = input_rider->motion.input_flags;
                        pressed = ((sint32)input->buttons[map[3]].held) > 0;
                        if (!(input_flags & 2))
                            set_flags = (0 - pressed) & 3;
                        clear_flags = pressed ? 0 : 2;
                        pressed = ((sint32)input->buttons[map[4]].held) > 0;
                        if (!(input_flags & 0x40) && pressed)
                            set_flags |= 0x60;
                        if (!pressed)
                            clear_flags |= 0x40;
                        if (input->mode == 2)
                        {
                            pressed = ((sint32)input->buttons[map[5]].held) > 0;
                            if (pressed && ((sint32)input->buttons[3].held) > 0)
                                pressed = 0;
                            else if (pressed && ((sint32)input->buttons[2].held) > 0)
                                pressed = 1;
                            else
                            {
                                map = input->mapping;
                                pressed = ((sint32)input->buttons[map[5]].held) > 0;
                            }
                        }
                        else
                            pressed = ((sint32)input->buttons[map[5]].held) > 0;
                        input_flags = input_rider->motion.input_flags;
                        if (!(input_flags & 0x100))
                            set_flags |= pressed ? 0x180 : 0;
                        if (!pressed)
                        {
                            set_flags |= (input_flags & 0x100) ? 0x80 : 0;
                            clear_flags |= 0x100;
                        }
                        if (input->mode == 2)
                        {
                            map = input->mapping;
                            pressed = ((sint32)input->buttons[map[6]].held) > 0;
                            if (pressed && ((sint32)input->buttons[3].held) > 0)
                                pressed = 0;
                            else if (pressed && ((sint32)input->buttons[2].held) > 0)
                                pressed = 1;
                            else
                            {
                                map = input->mapping;
                                pressed = ((sint32)input->buttons[map[6]].held) > 0;
                            }
                        }
                        else
                        {
                            map = input->mapping;
                            pressed = ((sint32)input->buttons[map[6]].held) > 0;
                        }
                        input_flags = input_rider->motion.input_flags;
                        if (!(input_flags & 0x200))
                            set_flags |= pressed ? 0x280 : 0;
                        if (!pressed)
                        {
                            set_flags |= (input_flags & 0x200) ? 0x80 : 0;
                            clear_flags |= 0x200;
                        }
                        map = input->mapping;
                        if (((sint8)input->buttons[map[3]].event) >= 2)
                            set_flags |= 4;
                        pressed = ((sint32)input->buttons[map[7]].held) > 0;
                        if (pressed && ((sint8)input->buttons[map[4]].event) >= 2)
                            set_flags |= 0x400;
                    }
                    set_flags |= 8 * pressed;
                    if (!pressed)
                        clear_flags |= 8;
                    input_rider->motion.input_flags = input_rider->motion.input_flags & ~clear_flags | set_flags;
                    uint32 queued = rider_event_count(&input_rider->events);
                    XASSERT(queued <= RIDER_EVENT_CAPACITY);

                    if (queued && rider_event_at(&input_rider->events, queued - 1)->code == 16)
                    {
                        RIDER_BODY_STATE *fight_body = input_rider->motion.body;
                        rider_body_require(fight_body);
                        rider_body_process_fight_input(input, fight_body);
                    }
                    else
                    {
                        rider_apply_action_input(input, input_rider);
                    }
                    input_body = input_rider->motion.body;
                    rider_body_require(input_body);
                    if (((uint16)input_body->action_selection) && !(input_rider->descriptor->flags & 0x40))
                    {
                        RIDER_ACTOR *hud_rider = input_rider->list_node.next ? input_rider : input_rider->motion.paired_rider;
                        XASSERT(hud_rider);

                        uint32 hud_slot = hud_rider->motion.descriptor.state.tag;
                        uint32 refresh_bits = rider_cycle_sel_item(input, input_rider, -1);
                        race_hud.refresh_requested[hud_slot] |= refresh_bits;
                    }
                    session = cur_session;
                    {
                        if (session->race_mode & 1 && ((sint32)session->rider[(uint32)((session->player_count >= 2) ? (pad_idx != 0) : 0)]) >= 18 && ((sint32)input->buttons[3].held) > 0 && ((sint8)input->buttons[6].event))
                        {
                            race_audio_play_positioned_sound(0, 0, 107, 0);
                            audio_levels_cycle();
                            input_body = input_rider->motion.body;
                            rider_body_require(input_body);
                            if (((uint16)input_body->action_selection) && !(input_rider->descriptor->flags & 0x40))
                            {
                                RIDER_ACTOR *hud_rider = input_rider->list_node.next ? input_rider : input_rider->motion.paired_rider;
                                XASSERT(hud_rider);

                                uint32 hud_slot = hud_rider->motion.descriptor.state.tag;
                                uint32 refresh_bits = rider_cycle_sel_item(input, input_rider, 1);
                                race_hud.refresh_requested[hud_slot] |= refresh_bits;
                            }
                        }
                    }
                    if (((sint8)input->buttons[input->mapping[8]].event) > 0)
                        rider_play_voice(input_rider, 0);
                    pressed = ((sint32)input->buttons[input->mapping[8]].held) > 0;
                    input_body = input_rider->motion.body;
                    rider_body_require(input_body);
                    if (pressed)
                        input_body->flags |= 0x00800000;
                    else
                        input_body->flags &= 0xFF7FFFFF;
                }
                else if (!input_rider->descriptor->finish_ticks)
                {
                    uint32 action_kind = animation_action_kind((uint16)input_body->action_selection);
                    uint32 analog = input->analog;
                    uint32 body_control_flags = 0;
                    uint32 active = 0;
                    if (action_kind == 8)
                    {
                        body_control_flags = ((uint32)((((sint32)input->buttons[2].held) > 0) | (((sint32)input->buttons[7].held) > 0))) << 8;
                        if (((sint32)input->buttons[0].held) > 0)
                            body_control_flags |= 0x200;
                        body_control_flags |= ((uint32)((((sint32)input->buttons[3].held) > 0) | (((sint32)input->buttons[4].held) > 0))) << 7;
                        if (((sint32)input->buttons[1].held) > 0)
                            body_control_flags |= 0x400;
                        active = body_control_flags != 0 || analog && (pad_control.analog[pad_idx][PAD_ANALOG_DRIVE] || pad_control.analog[pad_idx][PAD_ANALOG_STEER]);
                        if (((sint32)input->buttons[6].held) <= 0)
                            input_body->flags &= ~0x1000;
                    }
                    if (((sint8)input->buttons[6].event) > 0)
                    {
                        body_control_flags |= 0x1000;
                        pad_sampled[pad_idx].buttons[6].repeat_phase = PAD_BUTTON_REPEAT_SUPPRESSED;
                        pad_sampled[pad_idx].buttons[6].event = (uint8)1;
                    }
                    input_body->flags = input_body->flags & 0xFFFFF07F | body_control_flags | (0 - active) & 0x01000800;
                }
                if (input_camera)
                {
                    if (((sint8)input->buttons[input->mapping[0]].event) && !input_camera->director.active)
                    {
                        race_audio_play_positioned_sound(0, 0, 107, 0);
                        camera_request_mode(input_camera, input_camera->mode + 1 & 3);
                    }
                    if (((sint32)input->buttons[input->mapping[2]].held) > 0)
                    {
                        if (input_camera->mode < 4)
                        {
                            if (!(input_camera->flags & 1))
                                input_camera->flags |= 7;
                        }
                    }
                    else
                    {
                        if (input_camera->flags & 1)
                            input_camera->flags = input_camera->flags & ~1 | 6;
                    }
                }
            }
        }
        if (session_state.race_control.demo_mode)
            continue;
        if (pad_actuators[pad_idx].expires[1])
        {
            *idle_counter = 0;
            continue;
        }
        {
            uint32 slip_ratio = 0;
            uint32 motor_level = 0;
            uint32 slow = input_rider->motion.spatial.speed <= 146485;
            if (input_rider->dynamics.heading_angle)
            {
                uint32 heading_sign = ((sint32)((uint32)input_rider->dynamics.heading_angle)) >> 31;
                uint32 heading_mag = heading_sign + input_rider->dynamics.heading_angle ^ heading_sign;
                if (((sint32)heading_mag) <= 0)
                {
                    heading_mag = 0 - heading_mag;
                    if (((sint32)input_rider->physics->slide_speed_threshold) > 0)
                        slip_ratio = 0 - fixed_unsigned_ratio(heading_mag, input_rider->physics->slide_speed_threshold);
                    else
                        slip_ratio = fixed_unsigned_ratio(heading_mag, 0 - input_rider->physics->slide_speed_threshold);
                }
                else if (((sint32)input_rider->physics->slide_speed_threshold) <= 0)
                    slip_ratio = 0 - fixed_unsigned_ratio(heading_mag, 0 - input_rider->physics->slide_speed_threshold);
                else
                    slip_ratio = fixed_unsigned_ratio(heading_mag, input_rider->physics->slide_speed_threshold);
            }
            if (((sint32)input_rider->dynamics.drive_slip) > 73727 && ((sint32)slip_ratio) < 32768)
                slip_ratio = 32768;
            if (((sint16)((uint16)input_rider->motion.spatial.participation_flags.word)) && rider_body_require(input_rider->motion.body)->mode < 2 && (slip_ratio || input_rider->motion.spatial.surface_contact.state.flags & 1 && !slow || input_rider->motion.descriptor.state.geometry_kind < 9 && slow))
            {
                if (slip_ratio)
                {
                    motor_level = 110 + ((sint32)(145 * slip_ratio)) / 65536;
                    *idle_counter = 0;
                }
                else if (slow)
                {
                    uint32 idle_frames = (*idle_counter) + 1;
                    *idle_counter = idle_frames;
                    motor_level = (((sint32)idle_frames) < 601) ? 50 : 0;
                }
                if (input_rider->motion.spatial.surface_contact.state.flags & 1)
                {
                    sint32 surface_motor_level = ((sint32)((uint32)fixed_mul(input_rider->motion.spatial.speed, 491520))) >> 16;
                    if (surface_motor_level >= 151)
                        surface_motor_level = 150;
                    *idle_counter = 0;
                    if (surface_motor_level >= ((sint32)motor_level))
                        motor_level = surface_motor_level;
                }
                pad_motor_level(pad_idx, -1, motor_level);
            }
            else
            {
                pad_motor_level(pad_idx, -1, 0);
                *idle_counter = 0;
            }
        }
    }

    return 0;
}

/* Controller state and actuator handshake, MIPS 8001DDC4. */

PAD_SERIAL_TIMING pad_serial_timing;

PAD_ACTUATOR_STATE pad_actuators[PAD_ACTUATOR_COUNT];
static uint8 pad_actuator_alignment[6] = {0, 1, 255, 255, 255, 255};

uint32 pad_motor_pulse(uint32 index, sint32 delay)
{
    XASSERT(index < PAD_ACTUATOR_COUNT);
    if (index >= PAD_ACTUATOR_COUNT)
        return 0;

    PAD_ACTUATOR_STATE *record = &pad_actuators[index];
    uint32 enabled = record->enabled ? 1 : 0;
    FUNCTION_MARKER(0x8001DC94, "SLUS_010.53");
    if (enabled && delay >= 0)
    {
        record->motors[0] = (uint8)1;
        if (delay == -1)
            record->expires[0] = 0;
        else
        {
            uint32 expiry_tick = cur_session->ticks + delay;
            record->expires[0] = expiry_tick;
            return expiry_tick;
        }
    }
    else
    {
        record->motors[0] = (uint8)0;
        record->expires[0] = 0;
    }
    return enabled;
}

uint32 pad_motor_level(uint32 index, sint32 delay, uint32 motor_level)
{
    XASSERT(index < PAD_ACTUATOR_COUNT);
    if (index >= PAD_ACTUATOR_COUNT)
        return 0;

    PAD_ACTUATOR_STATE *record = &pad_actuators[index];
    uint32 enabled_mask = record->enabled ? UINT32_MAX : 0;
    FUNCTION_MARKER(0x8001DD08, "SLUS_010.53");
    if (enabled_mask && motor_level)
    {
        enabled_mask = 0xFFFFFFFF;
        record->motors[1] = ((uint8)motor_level);
        if (delay == -1)
            record->expires[1] = 0;
        else
        {
            uint32 expiry_tick = cur_session->ticks + delay;
            record->expires[1] = expiry_tick;
            return expiry_tick;
        }
    }
    else
    {
        record->motors[1] = (uint8)0;
        record->expires[1] = 0;
    }
    return enabled_mask;
}

uint32 pad_motors_pulse(uint32 index, sint32 pulse_delay, sint32 level_delay, uint32 motor_level)
{
    FUNCTION_MARKER(0x8001DD74, "SLUS_010.53");
    pad_motor_pulse(index, pulse_delay);
    return pad_motor_level(index, level_delay, motor_level);
}

uint32 pad_actuators_update(uint32 player, uint32 multi)
{
    FUNCTION_MARKER(0x8001DDC4, "SLUS_010.53");
    PAD_ACTUATOR_STATE *pad;
    sint32 port;
    uint32 i;
    uint32 state;
    uint32 mode_info;
    if (player == 1)
        pad_actuators[1].port = (multi ? 1 : 16);
    pad = &pad_actuators[player];
    port = pad->port;
    for (i = 0; i < 2; ++i)
    {
        uint32 until = pad->expires[i];
        if (until && ((sint32)until) < ((sint32)cur_session->ticks))
        {
            pad->motors[i] = ((uint8)0);
            pad->expires[i] = 0;
        }
    }
    state = PadGetState(port);
    if (!state)
    {
        pad->phase = 0;
        return 1;
    }
    if (state == 1)
    {
        pad->phase = 0;
        pad->motors[1] = ((uint8)0);
        pad->motors[0] = ((uint8)0);
        pad->expires[1] = 0;
        pad->expires[0] = 0;
    }
    if (pad->phase)
    {
        mode_info = PadInfoMode(port, 2, 0);
        if (mode_info)
            return mode_info;
        if (pad->expires[0])
        {
            pad->motors[0] = ((uint8)64);
            pad->motors[1] = ((uint8)1);
            return 1;
        }
        pad->motors[0] = ((uint8)64);
        pad->motors[1] = ((uint8)0);
        return 64;
    }
    PadSetAct(port, pad->motors, 2);
    if (state == 2)
    {
        pad->phase = 2;
        return 6;
    }
    if (state != 6)
        return 6;
    if (PadSetActAlign(port, pad_actuator_alignment))
        pad->phase = 1;
    return 1;
}

uint32 pad_init_devices(void)
{
    sint32 index;
    FUNCTION_MARKER(0x8001C590, "SLUS_010.53");
    PadInitDirect((uint8 *)&pad_ports[0], (uint8 *)&pad_ports[1]);
    xport_input_init();
    for (index = 3; index >= 0; --index)
    {
        pad_actuators[((uint32)index)].port = index;
    }
    pad_actuators[1].enabled = 1;
    pad_actuators[0].enabled = 1;
    PadStartCom();
    return pad_input_init();
}
