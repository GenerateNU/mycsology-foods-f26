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

