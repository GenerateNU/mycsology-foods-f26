#include "control.h"
#include "heater.h"
#include "fan.h"
#include "pid.h"
#include "types.h"

#define E_STOP_TEMP 40.0f

#define SAMPLE_TIME_S 1.0f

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

int control_loop() {
    PIDController temp_pid = {
        .Kp = 2.0f,
        .Ki = 0.5f,
        .Kd = 0.05f,
        .tau = 5.0f,       // Low-pass filter time constant (typically 2x to 5x T)
        .lim_min = -100.0f, // e.g., -100% PWM duty cycle
        .lim_max = 100.0f,  // e.g., +100% PWM duty cycle
        .T = SAMPLE_TIME_S,
        .setpoint = 30.0f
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
        .setpoint = 50.0f
    };

    PID_Init(&humid_pid);

    set_all_heater_percents(0);
    set_vent_fan_percent(0);
    set_humid_fan_percent(0);

    while (1) {
        // read the sliding average of the temp and humidity sensors

        /*
        TODO: Add real sensor input
        */
        //read_avg_sensors();

        float *temps;
        size_t temps_len;

        float *humids;
        size_t humids_len;

        /*
        end TODO
        */

        // check max temp
        float temp_max = find_max(temps, temps_len);
        if (temp_max >= E_STOP_TEMP) {
            set_all_heater_percents(0);
            set_vent_fan_percent(100);
            k_msleep(1000);
            continue;
        }
        float temp_min = find_min(temps, temps_len);
        float humid_min = find_min(humids, humids_len);

        // send to temp PID
        float temp_pid_out = PID_Update(&temp_pid, temp_min);

        // semd to humidity PID
        float humid_pid_out = PID_Update(&humid_pid, humid_min);

        uint8_t heater_percent = (uint8_t) (CLAMP(temp_pid_out, 0.0f, 100.0f));
        uint8_t vent_fan_percent = (uint8_t) (-1.0f * (CLAMP(temp_pid_out, -100.0f, 0.0f)));
        uint8_t humid_fan_percent = (uint8_t) humid_pid_out;

        set_all_heater_percents(heater_percent);
        set_vent_fan_percent(vent_fan_percent);
        set_humid_fan_percent(humid_fan_percent);
        
        k_msleep((int32_t) (SAMPLE_TIME_S * 1000));
    }
}

