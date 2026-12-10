#pragma once
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include "buttons.h"
#include "buzzer.h"
#include "dial.h"
#include "seven_seg.h"
#include <stdio.h>

int32_t dial_delta(int32_t *last_pos);
int ui_sequence();
int toggle_bake_light();

#define UI_BAKE_STOP 1

/* UI service during a bake (called from control_loop) */
void ui_bake_begin(void);
int ui_bake_tick(void);   /* returns UI_BAKE_STOP when START is held 3 s, else 0 */
void ui_bake_end(void);

