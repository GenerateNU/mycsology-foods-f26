#include <stdint.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(fan);

//static const struct pwm_dt_spec fan = PWM_DT_SPEC_GET(DT_ALIAS(fan_pwm));
static const struct pwm_dt_spec f1;
static const struct pwm_dt_spec f2;
static const struct pwm_dt_spec f3;

int init_fan(const struct pwm_dt_spec *dev) {
    if (!pwm_is_ready_dt(dev)) {
        LOG_ERR("fan: device not ready.");
        return 1;
    }
    LOG_INF("fan: init success.");
    return 0;
}

static inline int set_fan_percent(const struct pwm_dt_spec *dev, uint8_t pct) {
    if (pct > 100) {
        pct = 100;
    }
    uint32_t pulse = (uint32_t)(((uint64_t)dev->period * pct) / 100);
    return pwm_set_pulse_dt(dev, pulse);
}

int set_humid_fan_percent(uint8_t pct) {
    return set_fan_percent(&f1, pct);
}

int set_vent_fan_percent(uint8_t pct) {
    return set_fan_percent(&f2, pct);
}

int set_convection_fan_percent(uint8_t pct) {
    return set_fan_percent(&f3, pct);
}