#ifndef SENSORS_H
#define SENSORS_H

#include <stdbool.h>

#define NUM_HUMID_SENSORS 2

/* A sensor whose newest reading is older than this is treated as invalid */
#define SENSOR_STALE_MS 10000

/*
 * Control-loop view of the sensors, built from the sht30 / ds18b20 history
 * (average of each sensor's last 10 readings; the logger thread keeps it fresh).
 */
struct sensor_readings {
	float chamber_temp_c[NUM_HUMID_SENSORS]; /* SHT30 temps */
	float humidity_rh[NUM_HUMID_SENSORS];    /* SHT30 RH */
	bool  sht30_valid[NUM_HUMID_SENSORS];
	float substrate_temp_c;                  /* coldest DS18B20 probe (PID input) */
	float substrate_hottest_c;               /* hottest DS18B20 probe (E-stop) */
	bool  substrate_valid;                   /* at least one probe is valid */
};

/*
 * Fills *out from the sensor history. Doesn't touch the bus, so it's fast.
 *
 * @return 0, or -EINVAL if out is NULL
 */
int sensors_read(struct sensor_readings *out);

#endif /* SENSORS_H */
