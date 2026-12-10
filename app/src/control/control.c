#include "control.h"
#include "heater.h"
#include "fan.h"
#include "pid.h"
#include "types.h"
#include "ui.h"
#include "buzzer.h"
#include "sensors/sensors.h"
#include <math.h>
#include <zephyr/logging/log.h>

#define E_STOP_TEMP 40.0f

#define SAMPLE_TIME_S 1.0f
#define TICK_MS 100
#define TICKS_PER_SAMPLE ((int)(SAMPLE_TIME_S * 1000) / TICK_MS)

LOG_MODULE_REGISTER(control);

extern mcu_t mcu;

static float find_max(const float *arr, size_t len)
{
	__ASSERT(arr != NULL && len > 0, "Array must be non-empty");
	float max = arr[0];
	for (size_t i = 1; i < len; i++) {
		if (arr[i] > max) {
			max = arr[i];
		}
	}
	return max;
}

static float find_min(const float *arr, size_t len)
{
	__ASSERT(arr != NULL && len > 0, "Array must be non-empty");
	float min = arr[0];
	for (size_t i = 1; i < len; i++) {
		if (arr[i] < min) {
			min = arr[i];
		}
	}
	return min;
}

/* Average of the values whose valid flag is set, or -1 if none are valid */
static float avg_valid(const float *vals, const bool *valid, size_t len)
{
	float sum = 0.0f;
	size_t n = 0;

	for (size_t i = 0; i < len; i++) {
		if (valid[i]) {
			sum += vals[i];
			n++;
		}
	}
	return (n > 0) ? sum / (float)n : -1.0f;
}

static void all_outputs_off(void)
{
	set_all_heater_percents(0);
	set_vent_fan_percent(0);
	set_humid_fan_percent(0);
	set_convection_fan_percent(0);
}

/* Turns everything off and puts the live values back to "----" for the idle UI */
static void bake_finish(void)
{
	all_outputs_off();
	for (int i = 0; i < NUM_UI_STATES; i++) {
		mcu.current_values[i] = -1;
	}
	ui_bake_end();
}

/* One 1 s control step: read sensors, update live values, run the PIDs */
static void control_step(PIDController *temp_pid, PIDController *humid_pid)
{
	struct sensor_readings r;

	if (sensors_read(&r) != 0) {
		r.sht30_valid[0] = r.sht30_valid[1] = false;
		r.substrate_valid = false;
	}

	mcu.current_values[HUMIDITY] = avg_valid(r.humidity_rh, r.sht30_valid, NUM_HUMID_SENSORS);
	mcu.current_values[CHAMBER_TEMP] = avg_valid(r.chamber_temp_c, r.sht30_valid, NUM_HUMID_SENSORS);
	mcu.current_values[SUBSTRATE_TEMP] = r.substrate_valid ? r.substrate_temp_c : -1.0f;

	float temps[NUM_HUMID_SENSORS + 1];
	size_t temps_len = 0;
	float humids[NUM_HUMID_SENSORS];
	size_t humids_len = 0;

	for (int i = 0; i < NUM_HUMID_SENSORS; i++) {
		if (r.sht30_valid[i]) {
			temps[temps_len++] = r.chamber_temp_c[i];
			humids[humids_len++] = r.humidity_rh[i];
		}
	}
	if (r.substrate_valid) {
		temps[temps_len++] = r.substrate_temp_c;
	}

	// hottest reading, including the hottest substrate probe (temps[] only has the coldest)
	float temp_max = (temps_len > 0) ? find_max(temps, temps_len) : 0.0f;
	if (r.substrate_valid) {
		temp_max = MAX(temp_max, r.substrate_hottest_c);
	}

	// no temperature reading or too hot: E-stop
	if (temps_len == 0 || temp_max >= E_STOP_TEMP) {
		LOG_WRN("E-stop (%s): heaters off, vent 100%%",
			temps_len == 0 ? "no valid temp" : "over temp");
		set_all_heater_percents(0);
		set_vent_fan_percent(100);
		return;
	}

	// temp PID on the coldest reading
	float temp_pid_out = PID_Update(temp_pid, find_min(temps, temps_len));
	uint8_t heater_percent = (uint8_t)(CLAMP(temp_pid_out, 0.0f, 100.0f));
	uint8_t vent_fan_percent = (uint8_t)(-1.0f * (CLAMP(temp_pid_out, -100.0f, 0.0f)));

	set_all_heater_percents(heater_percent);
	set_vent_fan_percent(vent_fan_percent);

	// humidity PID on the driest reading
	if (humids_len > 0) {
		float humid_pid_out = PID_Update(humid_pid, find_min(humids, humids_len));
		set_humid_fan_percent((uint8_t)CLAMP(humid_pid_out, 0.0f, 100.0f));
	} else {
		set_humid_fan_percent(0);
	}
}

int control_loop() {
    PIDController temp_pid = {
        .Kp = 2.0f,
        .Ki = 0.5f,
        .Kd = 0.05f,
        .tau = 5.0f,       // Low-pass filter time constant (typically 2x to 5x T)
        .lim_min = -100.0f, // e.g., -100% PWM duty cycle
        .lim_max = 100.0f,  // e.g., +100% PWM duty cycle
        .T = SAMPLE_TIME_S,
        .setpoint = mcu.set_points[SUBSTRATE_TEMP]
    };

    PID_Init(&temp_pid);

    PIDController humid_pid = {
        .Kp = 2.0f,
        .Ki = 0.5f,
        .Kd = 0.05f,
        .tau = 5.0f,       // Low-pass filter time constant (typically 2x to 5x T)
        .lim_min = 0.0f, // e.g., -100% PWM duty cycle
        .lim_max = 100.0f,  // e.g., +100% PWM duty cycle
        .T = SAMPLE_TIME_S,
        .setpoint = mcu.set_points[HUMIDITY]
    };

    PID_Init(&humid_pid);

    set_all_heater_percents(0);
    set_vent_fan_percent(0);
    set_humid_fan_percent(0);
    set_convection_fan_percent((uint8_t)CLAMP(lroundf(mcu.set_points[FAN_SPEED]), 0, 100));

    int64_t bake_minutes = MAX(lroundf(mcu.set_points[TIME]), 1);
    int64_t bake_end_ms = k_uptime_get() + bake_minutes * 60 * 1000;

    ui_bake_begin();
    LOG_INF("bake started: %lld min", bake_minutes);

    for (int tick = 0; ; tick++) {
        int64_t remaining_ms = bake_end_ms - k_uptime_get();
        if (remaining_ms <= 0) {
            bake_finish();
            LOG_INF("bake done.");
            buzzer_play_tune(done_tune, ARRAY_SIZE(done_tune));
            return 0;
        }
        // ceil to whole minutes: shows 00:01 during the last minute
        mcu.current_values[TIME] = (float)((remaining_ms + 59999) / 60000);

        if (ui_bake_tick() == UI_BAKE_STOP) {
            bake_finish();
            LOG_INF("bake stopped early.");
            buzzer_play_tune(confirm_tune, ARRAY_SIZE(confirm_tune));
            return 1;
        }

        if (tick % TICKS_PER_SAMPLE == 0) {
            control_step(&temp_pid, &humid_pid);
        }

        k_msleep(TICK_MS);
    }
}
