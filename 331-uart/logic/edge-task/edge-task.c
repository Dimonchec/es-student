#include "edge-task/edge-task.h"
#include "systime/systime.h"
#include <stddef.h>

#define EMPTY_V 0.05f
#define RISE_V 2.0f
#define FULL_V 3.2f
#define FALL_V 1.3f
#define TIMEOUT_US 2000000

typedef enum {
    EDGE_IDLE,
    EDGE_DISCHARGE,
    EDGE_RISE,
    EDGE_CHARGE,
    EDGE_FALL,
} edge_state_t;

static edge_state_t state = EDGE_IDLE;
static platform_line_mode_t current_mode;
static edge_task_callback_t callback = NULL;
static uint64_t phase_start_us;
static uint32_t rise_time_us;
static uint32_t fall_time_us;

static void enter(edge_state_t new_state)
{
    state = new_state;
    phase_start_us = systime_us();
}

static void finish(bool ok)
{
    state = EDGE_IDLE;
    if (callback != NULL)
    {
        callback(current_mode, ok, rise_time_us, fall_time_us);
        callback = NULL;
    }
}

bool edge_task_start(platform_line_mode_t mode, edge_task_callback_t on_done)
{
    if (state != EDGE_IDLE) return false;
    current_mode = mode;
    callback = on_done;
    platform_line_set(mode, false);
    enter(EDGE_DISCHARGE);
    return true;
}

void edge_task_handle(void)
{
    if (state == EDGE_IDLE) return;

    float voltage = platform_voltage_read();
    uint64_t now = systime_us();

    if (now - phase_start_us > TIMEOUT_US)
    {
        finish(false);
        return;
    }

    switch (state)
    {
        case EDGE_DISCHARGE:
            if (voltage < EMPTY_V)
            {
                rise_time_us = 0;
                fall_time_us = 0;
                platform_line_set(current_mode, true);
                enter(EDGE_RISE);
            }
            break;

        case EDGE_RISE:
            if (voltage > RISE_V)
            {
                rise_time_us = (uint32_t)(now - phase_start_us);
                enter(EDGE_CHARGE);
            }
            break;

        case EDGE_CHARGE:
            if (voltage > FULL_V)
            {
                platform_line_set(current_mode, false);
                enter(EDGE_FALL);
            }
            break;

        case EDGE_FALL:
            if (voltage < FALL_V)
            {
                fall_time_us = (uint32_t)(now - phase_start_us);
                finish(true);
            }
            break;

        case EDGE_IDLE:
            break;
    }
}