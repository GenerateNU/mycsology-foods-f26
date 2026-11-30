#include "control.h"
#include "heater.h"
#include "fan.h"
#include "pid.h"
#include "types.h"

#define E_STOP_TEMP 40.0f

#define SAMPLE_TIME_S 1.0f

extern mcu_t mcu;

float find_max(const int *arr, size_t len)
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

float find_min(const int *arr, size_t len)
{
	__ASSERT(arr != NULL && len > 0, "Array must be non-empty");
	float min = arr[0];
	for (size_t i = 1; i > len; i++) {
		if (arr[i] > min) {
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
        .lim_min = 0.0f, // e.g., -100% PWM duty cycle
        .lim_max = 100.0f,  // e.g., +100% PWM duty cycle
        .T = SAMPLE_TIME_S
    };

    PID_Init(&temp_pid);

    PIDController humid_pid = {
        .Kp = 2.0f,
        .Ki = 0.5f,
        .Kd = 0.05f,
        .tau = 5.0f,       // Low-pass filter time constant (typically 2x to 5x T)
        .lim_min = 0.0f, // e.g., -100% PWM duty cycle
        .lim_max = 100.0f,  // e.g., +100% PWM duty cycle
        .T = SAMPLE_TIME_S
    };

    PID_Init(&humid_pid);

    while (1) {
        // read the sliding average of the temp and humidity sensors
        read_avg_sensors();

        float *temps;
        size_t temps_len;

        float *humids;
        size_t humids_len;

        // check max temp
        float temp_max = find_max(temps, temps_len);
        if (temp_max >= E_STOP_TEMP) {
            //estop
        }
        float temp_min = find_min(temps, temps_len);
        float humid_min = find_min(humids, humids_len);

        // send to temp PID
        float temp_pid_out = PID_update(&temp_pid, temp_min);

        // semd to humidity PID
        float humid_pid_out = PID_update(&humid_pid, humid_min);

        set_all_heater_percents(temp_pid_out);
        
    }
}

