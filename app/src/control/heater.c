#include "heater.h"
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(heater);

//static const struct pwm_dt_spec heater = PWM_DT_SPEC_GET(DT_ALIAS(heater_pwm));

static const struct pwm_dt_spec h1 = PWM_DT_SPEC_GET(DT_NODELABEL(heater_pwm));
static const struct pwm_dt_spec h2 = PWM_DT_SPEC_GET(DT_NODELABEL(heater2_pwm));
static const struct pwm_dt_spec h3 = PWM_DT_SPEC_GET(DT_NODELABEL(heater3_pwm));
static const struct pwm_dt_spec h4 = PWM_DT_SPEC_GET(DT_NODELABEL(heater4_pwm));



int init_heater(const struct pwm_dt_spec *dev) {
    if (!pwm_is_ready_dt(dev)) {
        LOG_ERR("heater: device not ready.");
        return 1;
    }
    LOG_INF("heater: init success.");
    return 0;
}

int init_all_heaters() {
    int ret = init_heater(&h1) || init_heater(&h2) || init_heater(&h3) || init_heater(&h4);
    return ret;
}

int set_heater_percent(const struct pwm_dt_spec *dev, uint8_t pct) {
    if (pct > 100) {
        pct = 100;
    }
    uint32_t pulse = (uint32_t)(((uint64_t)dev->period * pct) / 100);
    return pwm_set_pulse_dt(dev, pulse);
}

int set_all_heater_percents(uint8_t pct) {
    int ret = set_heater_percent(&h1, pct) || 
        set_heater_percent(&h2, pct) || 
        set_heater_percent(&h3, pct) || 
        set_heater_percent(&h4, pct);
    LOG_INF("Set heaters to %d %%", pct);
    return ret;
}