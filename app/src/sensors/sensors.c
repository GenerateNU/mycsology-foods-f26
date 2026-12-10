/*
 * Sensor aggregation for the control loop.
 *
 * Reads nothing from the bus: the logger thread reads every SHT30 and DS18B20
 * every ~2 s into the history buffers, and this turns those into the values
 * the control loop uses (average of each sensor's last 10 readings).
 */

#include "sensors/sensors.h"

#include <zephyr/sys/util.h>

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include "sensors/sht30_history.h"
#include "sensors/ds18b20_history.h"

BUILD_ASSERT(NUM_HUMID_SENSORS == SHT30_COUNT, "one humidity slot per SHT30");

/* history age in range [0, SENSOR_STALE_MS] → the sensor is still reading */
static bool fresh(int64_t age_ms)
{
	return age_ms >= 0 && age_ms <= SENSOR_STALE_MS;
}

int sensors_read(struct sensor_readings *out)
{
	if (out == NULL) {
		return -EINVAL;
	}

	for (int i = 0; i < SHT30_COUNT; i++) {
		struct sht30_sample avg;

		out->sht30_valid[i] = fresh(sht30_history_age_ms(i)) &&
				      sht30_avg_get(i, &avg) == 0;
		out->chamber_temp_c[i] = out->sht30_valid[i] ? avg.temp_c_x100 / 100.0f : 0.0f;
		out->humidity_rh[i] = out->sht30_valid[i] ? avg.rh_x100 / 100.0f : 0.0f;
	}

	out->substrate_valid = false;
	out->substrate_temp_c = 0.0f;
	out->substrate_hottest_c = 0.0f;

	for (int i = 0; i < DS18B20_COUNT; i++) {
		struct ds18b20_sample avg;

		if (!fresh(ds18b20_history_age_ms(i)) || ds18b20_avg_get(i, &avg) != 0) {
			continue;
		}
		float t = avg.temp_c_x100 / 100.0f;

		if (!out->substrate_valid) {
			out->substrate_temp_c = t;
			out->substrate_hottest_c = t;
			out->substrate_valid = true;
		} else {
			out->substrate_temp_c = MIN(out->substrate_temp_c, t);
			out->substrate_hottest_c = MAX(out->substrate_hottest_c, t);
		}
	}

	return 0;
}
