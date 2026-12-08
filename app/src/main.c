#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(main_thread);

#if 0  /* PC0 DEBUG_LED blink — set to 1 for LED test; 0 = SD logger */
#include <zephyr/drivers/gpio.h>

/* Jake overlay: debug_led on PC0, aliased as led0 */
static const struct gpio_dt_spec blink_led = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);

int main(void)
{
	int ret;

	if (!gpio_is_ready_dt(&blink_led)) {
		LOG_ERR("DEBUG_LED (PC0) GPIO not ready");
		return -1;
	}

	ret = gpio_pin_configure_dt(&blink_led, GPIO_OUTPUT_INACTIVE);
	if (ret != 0) {
		LOG_ERR("DEBUG_LED configure failed: %d", ret);
		return ret;
	}

	LOG_INF("DEBUG_LED blink on PC0 (500 ms)");
	while (1) {
		gpio_pin_toggle_dt(&blink_led);
		k_msleep(500);
	}

	return 0;
}

#elif 0  /* UI firmware — disabled while testing SD + SHT30. Set back to 1 to restore the UI main. */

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

float default_set_points[7] = {1, 2, 3, 4, 5, 6, 7};
float default_current_values[7] = {-1, -1, -1, -1, -1, -1, -1};

mcu_t mcu = { 
    .limit_switch_state = 0, 
    .button_events = ATOMIC_INIT(0), 
    .set_points = default_set_points, 
    .current_values = default_current_values, 
    .bake_start = false 
};

const struct device *setpoint = DEVICE_DT_GET(DT_NODELABEL(ht16k33));
static const struct device *buzzer_dev = DEVICE_DT_GET(DT_NODELABEL(buzzer));
static const struct pwm_dt_spec fan = PWM_DT_SPEC_GET(DT_ALIAS(fan_pwm));
static const struct pwm_dt_spec heater = PWM_DT_SPEC_GET(DT_ALIAS(heater_pwm));

int main(void) {
    k_sleep(K_MSEC(3000));

    clear_seven_seg(setpoint);
    display_seven_seg(setpoint, "belo.");
    // Should display: belo.

    buzzer_play_tune(buzzer_dev, done_tune, 4);
    // Should play done tune.

    init_all_buttons();
    init_limit_switch();

    if (init_dial() != 0) {
        return -1;
    }

    init_fan(&fan);

    int32_t last_pos = dial_get_position();

    init_heater(&heater);

    init_motors();
    mover_stepper_move_deg(360);
    //rake_motion();

    ui_sequence();

    while (1) {
        //rake_stepper_move_deg(-360);
        /*
        int32_t pos = dial_get_position();
        int32_t delta = pos - last_pos;
        delta = delta / 2;
        last_pos = pos;
        LOG_INF("delta = %d", delta);

        fan_speed = CLAMP(fan_speed + delta, 0, 100);
        LOG_INF("fan speed = %d", fan_speed);
        set_fan_percent(&fan, fan_speed);
        */
        k_sleep(K_MSEC(500));
    }
    
    return 0;
}

#else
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
	logger_init();

	/* Logs until something calls logger_stop(); nothing does yet. */
	while (1) {
		int32_t wait_ms = logger_poll();

		/* -1 = stopped: idle until restarted */
		k_msleep(wait_ms >= 0 ? wait_ms : 1000);
	}

	return 0;
}

#if 0
/*
 * Reference only — SHT30 history smoke test (not built).
 * Swap this in locally when flashing sensor-only; do not enable on main.
 */
#include <zephyr/kernel.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>

#include "sensors/sht30.h"
#include "sensors/sht30_history.h"

LOG_MODULE_REGISTER(main);

static const struct i2c_dt_spec sht30_i2c = I2C_DT_SPEC_GET(DT_NODELABEL(sht30));

int main(void)
{
	struct sht30_sample sample;

	LOG_INF("SHT30 smoke test starting");
	if (sht30_init(&sht30_i2c) != 0) {
		LOG_ERR("sht30_init failed");
		return -1;
	}

	sht30_history_reset();

	while (1) {
		int err = sht30_read(&sht30_i2c, SHT30_REPEAT_HIGH, &sample);

		if (err == 0) {
			sht30_history_push(0, &sample);
			int16_t avgt = sht30_history_avg_temp(0);
			uint16_t avgh = sht30_history_avg_hum(0);

			int t = sample.temp_c_x100;
			unsigned t_frac = (unsigned)((t < 0) ? -t : t) % 100;
			unsigned avgt_frac = (unsigned)((avgt < 0) ? -avgt : avgt) % 100;

			LOG_INF("T=%d.%02u C  RH=%u.%02u %%  (history=%u)",
				t / 100, t_frac,
				sample.rh_x100 / 100,
				sample.rh_x100 % 100,
				(unsigned)sht30_history_count(0));

			LOG_INF("AVG T=%d.%02u C  AVG RH=%u.%02u %%",
				avgt / 100, avgt_frac,
				avgh / 100, avgh % 100);
		} else {
			LOG_ERR("sht30_read failed: %d", err);
		}

		k_msleep(1000);
	}

	return 0;
}
#endif

#if 0
/*
 * Reference only — DS18B20 smoke test via DS2482-800 @ I2C 0x18, ch0.
 * Swap this in locally when flashing sensor-only; do not enable on main.
 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "sensors/ds18b20.h"

LOG_MODULE_REGISTER(main);

static const struct device *w1 = DEVICE_DT_GET(DT_NODELABEL(w1));

int main(void)
{
	struct ds18b20_sample sample;

	LOG_INF("DS18B20 smoke test starting (DS2482-800 @ 0x18 ch0)");

	if (!device_is_ready(w1)) {
		LOG_ERR("W1 bus not ready (DS2482 init failed?)");
		return -1;
	}

	while (1) {
		int err = ds18b20_read(w1, DS18B20_RES_12BIT, &sample);

		if (err == 0) {
			int t = sample.temp_c_x100;
			unsigned t_frac = (unsigned)((t < 0) ? -t : t) % 100;

			LOG_INF("T=%d.%02u C", t / 100, t_frac);
		} else {
			LOG_ERR("ds18b20_read failed: %d", err);
		}

		k_msleep(2000);
	}

	return 0;
}
#endif

#endif /* blink / UI / SD logger */
