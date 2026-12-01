#ifndef FAN_H
#define FAN_H

#include <stdint.h>
#include <zephyr/drivers/pwm.h>

int init_fan(const struct pwm_dt_spec *dev);
int set_humid_fan_percent(uint8_t pct);
int set_vent_fan_percent(uint8_t pct);
int set_convection_fan_percent(uint8_t pct);

#endif // FAN_H