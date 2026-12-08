#ifndef SENSORS_H
#define SENSORS_H

#include <stdbool.h>

#define NUM_HUMID_SENSORS 2

struct sensor_readings {
	float chamber_temp_c[NUM_HUMID_SENSORS]; /* SHT30 temps */
	float humidity_rh[NUM_HUMID_SENSORS];    /* SHT30 RH */
	bool  sht30_valid[NUM_HUMID_SENSORS];
	float substrate_temp_c;                  /* DS18B20 */
	bool  substrate_valid;
};

int sensors_init(void);                        /* TODO: real SHT30 / DS18B20 init */
int sensors_read(struct sensor_readings *out); /* TODO: fake values for now */

#endif /* SENSORS_H */
