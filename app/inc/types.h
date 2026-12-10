#ifndef TYPES_H
#define TYPES_H

#include <zephyr/device.h>
#include <stdint.h>
#include <stdbool.h>
#include <zephyr/sys/atomic.h>

enum button_event {
    BTN_START,
    BTN_MIX,
    BTN_UI,
};

typedef enum {
    SUBSTRATE_LEVEL,
    TIME,
    HUMIDITY,
    SUBSTRATE_TEMP,
    CHAMBER_TEMP,
    FAN_SPEED,
    AUTO,
    NUM_UI_STATES
} ui_state_t;

typedef struct {
    volatile bool limit_switch_state;
    atomic_t button_events;
    volatile bool bake_start;
    volatile bool mix_start;
    ui_state_t cata_state;

    volatile float *set_points;
    volatile float *current_values;
} mcu_t;

extern mcu_t mcu;

/* SUBSTRATE_LEVEL setpoint (inches) can only be one of these two */
#define SUBSTRATE_LEVEL_LOW_IN  1.0f
#define SUBSTRATE_LEVEL_HIGH_IN 3.0f

/* Snaps any value to the nearest allowed substrate level */
static inline float substrate_level_snap(float inches) {
    return (inches >= (SUBSTRATE_LEVEL_LOW_IN + SUBSTRATE_LEVEL_HIGH_IN) / 2.0f)
           ? SUBSTRATE_LEVEL_HIGH_IN : SUBSTRATE_LEVEL_LOW_IN;
}

#endif