#include "motor.h"
#include <errno.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <math.h>
#include "types.h"
#include "hall_effect.h"
#include "buttons.h"

LOG_MODULE_REGISTER(motor);

#define STEPS_PER_REV 200
#define DEGS_PER_STEP 1.8

#define BELT_PITCH_MM 2.0f
#define PULLEY_TEETH 24.0f
#define MM_TO_DEG_RATIO 360.0f / (PULLEY_TEETH * BELT_PITCH_MM)

#define MM_PER_INCH 25.4f

/* lower_angle() formula constants. asinf() needs its argument in [-1, 1]: valid for
 * heights of 21.8-174.1 mm (0.86-6.85 in), which covers both substrate levels. */
#define RAKE_PIVOT_OFFSET_MM 21.821f
#define RAKE_ARM_MM          76.12928f

/* Limit switch is checked this often while homing (one step is 10 ms, so overshoot < 1 step) */
#define HOME_POLL_MS 2
/* Longest homing run: full track ~14.3 s at 10 ms/step, plus margin */
#define MOVER_HOME_TIMEOUT_MS 25000
/* Longest single mover move: full sweep ~14.3 s, plus margin */
#define MOVE_TIMEOUT_MS 25000

extern mcu_t mcu;

static const struct device *rake_dev = DEVICE_DT_GET(DT_ALIAS(stepper));
static const struct device *move_dev = DEVICE_DT_GET(DT_ALIAS(mover_stepper));

static const struct device *hall = DEVICE_DT_GET(DT_NODELABEL(hall));

/* A4988 control pins from zephyr,user. All are GPIO_ACTIVE_LOW in the overlay,
 * so ACTIVE = physically low, INACTIVE = physically high. */
#define ZUSER DT_PATH(zephyr_user)
static const struct gpio_dt_spec rake_en    = GPIO_DT_SPEC_GET(ZUSER, stepper_en_gpios);
static const struct gpio_dt_spec rake_reset = GPIO_DT_SPEC_GET(ZUSER, stepper_reset_gpios);
static const struct gpio_dt_spec rake_sleep = GPIO_DT_SPEC_GET(ZUSER, stepper_sleep_gpios);
static const struct gpio_dt_spec move_en    = GPIO_DT_SPEC_GET(ZUSER, mover_stepper_en_gpios);
static const struct gpio_dt_spec move_reset = GPIO_DT_SPEC_GET(ZUSER, mover_stepper_reset_gpios);
static const struct gpio_dt_spec move_sleep = GPIO_DT_SPEC_GET(ZUSER, mover_stepper_sleep_gpios);

inline static int32_t angle_to_steps(int32_t deg) {
    return roundf(deg / DEGS_PER_STEP);
};

/* Enable an A4988: ENABLE low, RESET high, SLEEP high. */
static int enable_driver(const char *name, const struct gpio_dt_spec *en,
                         const struct gpio_dt_spec *reset, const struct gpio_dt_spec *sleep) {
    if (!gpio_is_ready_dt(en) || !gpio_is_ready_dt(reset) || !gpio_is_ready_dt(sleep)) {
        LOG_ERR("motor: %s control GPIOs not ready.", name);
        return 1;
    }
    if (gpio_pin_configure_dt(reset, GPIO_OUTPUT_INACTIVE) ||  // physically HIGH: out of reset
        gpio_pin_configure_dt(sleep, GPIO_OUTPUT_INACTIVE) ||  // physically HIGH: awake
        gpio_pin_configure_dt(en, GPIO_OUTPUT_ACTIVE)) {       // physically LOW: outputs on
        LOG_ERR("motor: %s control GPIO configure failed.", name);
        return 1;
    }
    return 0;
}

int init_motors() {
    if (enable_driver("rake", &rake_en, &rake_reset, &rake_sleep) ||
        enable_driver("move", &move_en, &move_reset, &move_sleep)) {
        return 1;
    }
    /* A4988 needs ~1 ms after leaving sleep before it accepts STEP pulses. */
    k_msleep(2);

    if (!device_is_ready(rake_dev)) {
        LOG_ERR("motor: rake device not ready.");
        return 1;
    }
    if (!device_is_ready(move_dev)) {
        LOG_ERR("motor: move device not ready.");
        return 1;
    }

    if (!device_is_ready(hall)) {
        LOG_ERR("hall: hall device not ready.");
        return 1;
    }

    /* 10 ms between microsteps = 100 microsteps/s 30 RPM*/
    stepper_ctrl_set_microstep_interval(rake_dev, 10000000);
    stepper_ctrl_set_microstep_interval(move_dev, 10000000);

    LOG_INF("motor: device init success");
    return 0;
}

int stepper_move_deg(const struct device *dev, int32_t deg) {
    int32_t steps = angle_to_steps(deg);
    int ret = stepper_ctrl_move_by(dev, steps);
    return ret;
}

int mover_stepper_move_mm(int32_t mm) {
    return stepper_move_deg(move_dev, MM_TO_DEG_RATIO * mm);
}

int rake_stepper_move_deg(int32_t deg) {
    return stepper_move_deg(rake_dev, deg);
}

/*
 * Waits until dev has finished its current move.
 *
 * @return 0 once stopped, -ETIMEDOUT (motor stopped) after timeout_ms,
 *         or the driver's error
 */
static int wait_until_stopped(const struct device *dev, int32_t timeout_ms) {
    int64_t deadline = k_uptime_get() + timeout_ms;
    bool moving = true;

    while (1) {
        int ret = stepper_ctrl_is_moving(dev, &moving);
        if (ret != 0) {
            return ret;
        }
        if (!moving) {
            return 0;
        }
        if (k_uptime_get() >= deadline) {
            stepper_ctrl_stop(dev);
            return -ETIMEDOUT;
        }
        k_msleep(10);
    }
}

/*
 * go home = move until the limit switch is pressed.
 *
 * Checks the switch's pin level, so contact bounce can't hide the hit, and it
 * returns at once if the switch is already pressed.
 *
 * @return 0 at the switch, -ETIMEDOUT (motor stopped) if the switch was never reached
 */
int go_home_mover() {
    if (limit_switch_pressed()) {
        stepper_ctrl_stop(move_dev);
        LOG_INF("*** Limit switch already pressed.");
        return 0;
    }

    stepper_ctrl_run(move_dev, STEPPER_CTRL_DIRECTION_POSITIVE);
    LOG_INF("Homing mover...");

    int64_t deadline = k_uptime_get() + MOVER_HOME_TIMEOUT_MS;
    while (!limit_switch_pressed()) {
        if (k_uptime_get() >= deadline) {
            stepper_ctrl_stop(move_dev);
            LOG_ERR("Limit switch not reached after %d ms, mover stopped.", MOVER_HOME_TIMEOUT_MS);
            return -ETIMEDOUT;
        }
        k_msleep(HOME_POLL_MS);
    }
    stepper_ctrl_stop(move_dev);
    LOG_INF("*** Limit switch reached.");
    return 0;
};

int go_home_rake() {
    stepper_ctrl_run(rake_dev, STEPPER_CTRL_DIRECTION_POSITIVE);
    struct sensor_value present;
    while(1) {
        if (sensor_sample_fetch(hall) != 0) {
			LOG_INF("ADC error\n");
			k_msleep(500);
			continue;
		}
        sensor_channel_get(hall, SENSOR_CHAN_MAGNET_PRESENT, &present);
        if (present.val1 == 1) {
            stepper_ctrl_stop(rake_dev);
            LOG_INF("*** MAGNET %s ***\n", present.val1 ? "PRESENT" : "NOT PRESENT");
            return 0;
        }
        LOG_INF("*** MAGNET %s ***\n", present.val1 ? "PRESENT" : "NOT PRESENT");
        k_msleep(10);
    }
}

#define RAD_TO_DEG (180.0f / 3.14159265f)

/*
 * Rake angle (whole degrees) to reach the substrate surface, from the
 * SUBSTRATE_LEVEL setpoint (1 or 3 inches, set in the UI).
 */
static int32_t lower_angle() {
    float h_mm = substrate_level_snap(mcu.set_points[SUBSTRATE_LEVEL]) * MM_PER_INCH;

    // Shrey formula; asinf() gives radians
    return lroundf(asinf(1.0f - ((h_mm - RAKE_PIVOT_OFFSET_MM) / RAKE_ARM_MM)) * RAD_TO_DEG);
};

int rake_motion() {
    // go home
    if (go_home_mover() != 0) {
        return -ETIMEDOUT;
    }
    mover_stepper_move_mm(-40);
    k_msleep(1500);
    go_home_rake();
    k_msleep(100);

    // rake 180
    rake_stepper_move_deg(-90); // ccw
    k_sleep(K_MSEC(1000));

    // move carrige to back (exact number to come)

    // put in (ccw)
    // same angle for "put in" and the flip, even if the setpoint changes meanwhile
    const int32_t angle = lower_angle();
    rake_stepper_move_deg(-1 * angle);
    k_sleep(K_MSEC(1000));

    // do first sweep (full track)
    mover_stepper_move_mm(-344); // 14in -> 355.6mm - 10mm from small move - 2mm to be safe
    k_sleep(K_MSEC(9000)); //10sec
    mover_stepper_move_mm(75);
    k_sleep(K_MSEC(3000));

    // flip long way around (cw)
    rake_stepper_move_deg((2 * angle) + 180);
    k_sleep(K_MSEC(2000));

    // sweep back (full)
    if (go_home_mover() != 0) {
        return -ETIMEDOUT;
    }
    mover_stepper_move_mm(-10);

    // maybe repeat (?)

    // bring rake straight up
    go_home_rake();

    return 0;
} //need from shrey: length of track, formula for tray height to rake angle, maybe how far to move back, probably cm to deg for mover.

