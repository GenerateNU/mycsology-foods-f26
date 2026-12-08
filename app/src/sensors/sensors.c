/*
 * Sensor aggregation for the control loop.
 *
 * TODO: this currently returns FAKE values. Replace with real SHT30 x2 +
 * DS18B20 reads (see sht30.c / ds18b20.c) once the devicetree is wired up.
 */

#include "sensors/sensors.h"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <zephyr/kernel.h>

int sensors_init(void)
{
	/* TODO: init both SHT30s and the DS18B20 (via DS2482) */
	return 0;
}

/* Pseudo-random offset in [-0.5, +0.5] (tiny LCG, fake data only) */
static float jitter(void)
{
	static uint32_t state = 12345u;

	state = state * 1664525u + 1013904223u;
	return ((float)((state >> 16) % 1001) / 1000.0f) - 0.5f;
}

int sensors_read(struct sensor_readings *out)
{
	if (out == NULL) {
		return -EINVAL;
	}

	/* TODO: replace with real SHT30 + DS18B20 reads */
	out->chamber_temp_c[0] = 25.0f + jitter();
	out->chamber_temp_c[1] = 25.0f + jitter();
	out->humidity_rh[0] = 60.0f + jitter();
	out->humidity_rh[1] = 60.0f + jitter();
	out->sht30_valid[0] = true;
	out->sht30_valid[1] = true;
	out->substrate_temp_c = 25.0f + jitter();
	out->substrate_valid = true;
	/* end TODO */

	return 0;
}
