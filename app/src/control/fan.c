#include <stdint.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(fan);

//static const struct pwm_dt_spec fan = PWM_DT_SPEC_GET(DT_ALIAS(fan_pwm));
static const struct pwm_dt_spec f1 = PWM_DT_SPEC_GET(DT_NODELABEL(fan_humid_pwm));
static const struct pwm_dt_spec f2 = PWM_DT_SPEC_GET(DT_NODELABEL(fan_pwm));
static const struct pwm_dt_spec f3 = PWM_DT_SPEC_GET(DT_NODELABEL(fan_conv_pwm));

static int init_fan(const struct pwm_dt_spec *dev) {
    if (!pwm_is_ready_dt(dev)) {
        LOG_ERR("fan: device not ready.");
        return 1;
    }
    LOG_INF("fan: init success.");
    return 0;
}

int init_all_fans() {
    int ret = init_fan(&f1) || init_fan(&f2) || init_fan(&f3);
    LOG_INF("Init fans.");
    return ret;
}

static inline int set_fan_percent(const struct pwm_dt_spec *dev, uint8_t pct) {
    if (pct > 100) {
        pct = 100;
    }
    uint32_t pulse = (uint32_t)(((uint64_t)dev->period * pct) / 100);
    return pwm_set_pulse_dt(dev, pulse);
}

int set_humid_fan_percent(uint8_t pct) {
    LOG_INF("Humid fan set to %d%%", pct);
    return set_fan_percent(&f1, pct);
}

int set_vent_fan_percent(uint8_t pct) {
    LOG_INF("Vent fan set to %d%%", pct);
    return set_fan_percent(&f2, pct);
}

int set_convection_fan_percent(uint8_t pct) {
    LOG_INF("Conv fan set to %d%%", pct);
    return set_fan_percent(&f3, pct);
}