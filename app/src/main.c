#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/pwm.h>
#include "types.h"
#include "seven_seg.h"
#include "buzzer.h"
#include "buttons.h"
#include "dial.h"
#include "fan.h"
#include "heater.h"
#include "motor.h"
#include "ui.h"
#include "control.h"
#include "sht30.h"
#include "logger.h"

LOG_MODULE_REGISTER(main_thread);

float default_set_points[7] = {1, 4320, 50, 30, 30, 100, 7};
float default_current_values[7] = {-1, -1, -1, -1, -1, -1, -1};

mcu_t mcu = { 
    .limit_switch_state = 0, 
    .button_events = ATOMIC_INIT(0), 
    .set_points = default_set_points, 
    .current_values = default_current_values, 
    .bake_start = false 
};

int main(void) {
    k_sleep(K_MSEC(3000));

    init_all_buttons();
    init_limit_switch();
	init_all_heaters();
	init_motors();
	init_dial();
    init_all_fans();
	sht30_init_all();
	logger_start();
    
    set_convection_fan_percent(50);

    while (1) {
        ui_sequence();
		if (mcu.bake_start) {
			toggle_bake_light();
			buzzer_play_tune(confirm_tune, 2);
			control_loop();
			mcu.bake_start = false;
			toggle_bake_light();
		}
        k_sleep(K_MSEC(500));
    }
    
    return 0;
}

#if 0
/*
 * SD JSONL logger firmware: SHT30 x2 + DS18B20 x6 (see UI/logger.c).
 */
#include "sensors/sht30.h"
#include "UI/logger.h"

int main(void)
{
	k_sleep(K_MSEC(1000));
	LOG_INF("SD run logger (SHT30 x2 + DS18 x6) starting");

	sht30_init_all();
	logger_start();   /* logs in its own thread */

	while (1) {
		k_sleep(K_FOREVER);
	}

	return 0;
}

#endif