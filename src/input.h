#ifndef INPUT_H
#define INPUT_H

#include "runtime.h"
#include "xport.h"

/* One keyboard-backed digital controller; port two disconnected. */
void input_read(void);
void input_latch(void);

enum
{
    PAD_AXIS_CURVE_POINTS = 6
};

typedef struct PAD_AXIS_CURVE
{
    uint16 values[PAD_AXIS_CURVE_POINTS];
} PAD_AXIS_CURVE;

enum
{
    PAD_INPUT_COUNT = 4,
    PAD_POLLED_BUTTON_COUNT = 19,
    PAD_BUTTON_COUNT = 20,
    PAD_MAPPING_COUNT = 5,
    PAD_ACTION_COUNT = 15
};

enum
{
    PAD_COMBAT_CHORD_COUNT = 9,
    PAD_COMBAT_NO_SECONDARY = 15
};

typedef struct PAD_COMBAT_CHORD
{
    uint8 primary, secondary;
} PAD_COMBAT_CHORD;

const PAD_COMBAT_CHORD *pad_combat_chord(uint32 index);

enum
{
    PAD_PORT_COUNT = 2,
    PAD_PORT_PACKET_BYTES = 36,
    PAD_PORT_PUBLISHED_BYTES = 34
};

typedef struct PAD_PORT_PACKET
{
    uint8 status, type;
    uint8 payload[PAD_PORT_PACKET_BYTES - 2];
} PAD_PORT_PACKET;

extern PAD_PORT_PACKET pad_ports[PAD_PORT_COUNT];
void pad_port_read(uint32 controller, uint8 packet[4]);

enum
{
    PAD_BUTTON_REPEAT_PERIODIC = 0,
    PAD_BUTTON_REPEAT_INITIAL = 1,
    PAD_BUTTON_REPEAT_SUPPRESSED = 255
};

typedef struct PAD_BUTTON
{
    uint32 held;
    uint8 repeat_phase, released_ticks, event, repeat_ticks;
} PAD_BUTTON;

typedef struct PAD_INPUT
{
    uint32 ticks, bits;
    uint8 axes[4];
    uint32 device, analog;
    PAD_BUTTON buttons[PAD_BUTTON_COUNT];
    uint32 mode;
    const uint32 *mapping;
    uint32 disconnected;
} PAD_INPUT;

enum
{
    PAD_ANALOG_DRIVE,
    PAD_ANALOG_STEER,
    PAD_ANALOG_COUNT
};

typedef struct PAD_CONTROL_STATE
{
    uint32 missing_controller, pause_player;
    uint32 rumble_idle_frames[PAD_INPUT_COUNT];
    uint32 analog[PAD_INPUT_COUNT][PAD_ANALOG_COUNT];
} PAD_CONTROL_STATE;

extern PAD_CONTROL_STATE pad_control;

extern PAD_INPUT pad_sampled[PAD_INPUT_COUNT], pad_latched[PAD_INPUT_COUNT];
void pad_input_set_mode(PAD_INPUT *pad, uint32 mode);
uint32 pad_input_sample(void);
uint32 pad_input_init(void);

uint32 pad_process_input(void);

enum
{
    PAD_ACTUATOR_COUNT = 4,
    PAD_MOTOR_COUNT = 2
};

typedef struct PAD_SERIAL_TIMING
{
    uint32 start_ticks, limit_ticks;
} PAD_SERIAL_TIMING;

extern PAD_SERIAL_TIMING pad_serial_timing;

typedef struct PAD_ACTUATOR_STATE
{
    uint32 port, phase, enabled;
    uint8 motors[PAD_MOTOR_COUNT];
    uint32 expires[PAD_MOTOR_COUNT];
} PAD_ACTUATOR_STATE;

extern PAD_ACTUATOR_STATE pad_actuators[PAD_ACTUATOR_COUNT];
uint32 pad_motor_pulse(uint32 index, sint32 delay);
uint32 pad_motor_level(uint32 index, sint32 delay, uint32 motor_level);
uint32 pad_motors_pulse(uint32 index, sint32 pulse_delay, sint32 level_delay, uint32 motor_level);
uint32 pad_actuators_update(uint32 player, uint32 multitap);
uint32 pad_init_devices(void);

#endif
