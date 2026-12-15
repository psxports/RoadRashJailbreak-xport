#ifndef RUNTIME_H
#define RUNTIME_H

#include "xport.h"
#include "common.h"
#include "psx.h"

/* Host device state for native callbacks, counters and display waits */
typedef struct HOST_CONTEXT HOST_CONTEXT;
typedef void (*DISPLAY_WAIT_SERVICE)(void);

struct HOST_CONTEXT
{
    volatile uint16 callback_active;
    /* Explicit root-counter MMIO registers */
    uint8 root_counters[48];
    DISPLAY_WAIT_SERVICE display_wait_service;
};

void host_context_bind(HOST_CONTEXT *host);

/* Host device state is separate from original game arguments */
HOST_CONTEXT *host_context_cur(void);
void disp_wait_step(void);

void host_exit_critical(void);

int runtime_init(HOST_CONTEXT *host);
int runtime_frame(void);

typedef struct GAME_TIMER
{
    uint32 event_handle;
    volatile uint32 ticks, wraps;
} GAME_TIMER;

extern GAME_TIMER game_timer;

uint32 game_timer_init(void);

void game_wait_events(void);

int wip_options(int *argc, char **argv, HOST_CONTEXT *host);
void wip_frame(uint32 frame);
void wip_site(HOST_CONTEXT *host, uint32 original_pc, const char *site_kind, const char *subsystem, const char *function_name, const char *source_file, int source_line, int recoverable, const char *fallback_policy, const uint32 *call_arguments, unsigned argument_count);
void wip_handoff(HOST_CONTEXT *host, uint32 original_pc, const char *subsystem, const char *function_name, const char *source_file, int source_line, const char *fallback_policy, const uint32 *call_arguments, unsigned argument_count);

#define WIP_SITE(host, original_pc, site_kind, subsystem, fallback_policy, call_arguments, argument_count) wip_site(host, original_pc, site_kind, subsystem, __func__, __FILE__, __LINE__, 1, fallback_policy, call_arguments, argument_count)
#define WIP_CALL3(host, original_pc, subsystem, arg0, arg1, arg2) WIP_SITE(host, original_pc, "callee", subsystem, "skip_call_return_zero", ((const uint32[]){arg0, arg1, arg2}), 3)

#endif
