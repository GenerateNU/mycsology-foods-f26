#ifndef FAN_H
#define FAN_H

#include <stdint.h>
#include <zephyr/drivers/pwm.h>

int init_all_fans();
int set_humid_fan_percent(uint8_t pct);
int set_vent_fan_percent(uint8_t pct);
int set_convection_fan_percent(uint8_t pct);

#endif // FAN_H