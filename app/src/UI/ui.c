#include "ui.h"
#include <zephyr/logging/log.h>
#include <math.h>
#include "buzzer.h" 
#include "motor.h"

LOG_MODULE_REGISTER(ui);

static const char *const cata_names[NUM_UI_STATES] = {
    "SUBSTRATE_LEVEL", "TIME", "HUMIDITY", "SUBSTRATE_TEMP", "CHAMBER_TEMP", "FAN_SPEED", "AUTO",
};

// Category LEDs, one per ui_state_t. Missing aliases (cata-led0..cata-led6 in app.overlay) are skipped.
static const struct gpio_dt_spec cata_leds[NUM_UI_STATES] = {
    GPIO_DT_SPEC_GET(DT_NODELABEL(level_led), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(time_led), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(rh_led), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(substr_temp_led), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(ch_temp_led), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(fan_spd_led), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(auto_led), gpios),
};

static const struct gpio_dt_spec pgrs_led = GPIO_DT_SPEC_GET(DT_NODELABEL(progress_led), gpios);
static const struct gpio_dt_spec mix_led = GPIO_DT_SPEC_GET(DT_NODELABEL(mix_led), gpios);

static const struct device *current_seven_seg = DEVICE_DT_GET(DT_NODELABEL(ht16k33_2));
static const struct device *setpoint_seven_seg = DEVICE_DT_GET(DT_NODELABEL(ht16k33_1));

static int edit_cata(ui_state_t cata, int32_t *last_pos);

static void init_all_leds(void) {
    for (int i = 0; i < NUM_UI_STATES; i++) {
        if (cata_leds[i].port != NULL && gpio_is_ready_dt(&cata_leds[i])) {
            gpio_pin_configure_dt(&cata_leds[i], GPIO_OUTPUT_INACTIVE);
        }
    }
    if (pgrs_led.port != NULL && gpio_is_ready_dt(&pgrs_led)) {
        gpio_pin_configure_dt(&pgrs_led, GPIO_OUTPUT_INACTIVE);
    }
    if (mix_led.port != NULL && gpio_is_ready_dt(&mix_led)) {
        gpio_pin_configure_dt(&mix_led, GPIO_OUTPUT_INACTIVE);
    }
}

int toggle_bake_light() {
    return gpio_pin_configure_dt(&pgrs_led, (mcu.bake_start)? GPIO_OUTPUT_ACTIVE : GPIO_OUTPUT_INACTIVE);
}

static int toggle_mix_light() {
    return gpio_pin_configure_dt(&mix_led, (mcu.mix_start)? GPIO_OUTPUT_ACTIVE : GPIO_OUTPUT_INACTIVE);
}

#define TIME_MIN_MINUTES 1
#define TIME_MAX_MINUTES 5999   /* 99:59 */
#define PERCENT_MAX      100

/* Amount one dial click changes a setpoint by while editing */
static float cata_step(ui_state_t cata) {
    switch (cata) {
        case SUBSTRATE_LEVEL: /* inches: one click switches 1 <-> 3 */
            return SUBSTRATE_LEVEL_HIGH_IN - SUBSTRATE_LEVEL_LOW_IN;
        case TIME:          /* minutes */
        case HUMIDITY:      /* percent */
        case FAN_SPEED:     /* percent */
            return 1.0f;
        default:
            return 0.1f;
    }
}

/* Lower limit for a setpoint */
static float cata_min(ui_state_t cata) {
    switch (cata) {
        case TIME:
            return TIME_MIN_MINUTES;
        case SUBSTRATE_LEVEL:
            return SUBSTRATE_LEVEL_LOW_IN;
        default:
            return 0.0f;
    }
}

/* Upper limit for a setpoint */
static float cata_max(ui_state_t cata) {
    switch (cata) {
        case TIME:
            return TIME_MAX_MINUTES;
        case HUMIDITY:
        case FAN_SPEED:
            return PERCENT_MAX;
        case SUBSTRATE_LEVEL:
            return SUBSTRATE_LEVEL_HIGH_IN;
        default:
            return 99.9f;
    }
}

/* Formats value for the given category into str (needs >= 6 bytes for "HH:MM"),
 * "auto" for AUTO, or "----" if value is -1 (no value). */
static void format_value(ui_state_t cata, float value, char *str, size_t len) {
    if (cata == AUTO) {
        snprintf(str, len, "auto");
        return;
    }
    if (value == -1) {
        snprintf(str, len, "----");
        return;
    }
    switch (cata) {
        case SUBSTRATE_LEVEL:
            snprintf(str, len, "%.0f", (double)value);
            break;
        case TIME: {
            /* minutes -> HH:MM; round so float error can't drop a minute */
            unsigned int mins = (unsigned int)CLAMP(lroundf(value), 0, TIME_MAX_MINUTES);
            snprintf(str, len, "%02u:%02u", (mins / 60) % 100, mins % 60);
            break;
        }
        case HUMIDITY:
        case FAN_SPEED:
            snprintf(str, len, "%ld", lroundf(value));
            break;
        default:
            snprintf(str, len, "%.1f", (double)value);
            break;
    }
}

/* Shows a value on a display, or "----" if value is -1 (no value). Skips missing displays. */
static void show_value(const struct device *dev, const char *name, float value) {
    if (dev == NULL) {
        return;
    }
    char str[8];
    format_value(mcu.cata_state, value, str, sizeof(str));
    int ret = display_seven_seg(dev, str);
    if (ret) {
        LOG_ERR("%s display: failed to show \"%s\" (%d)", name, str, ret);
    }
}

static void set_cata_led(ui_state_t cata, int value) {
    if (cata_leds[cata].port != NULL) {
        gpio_pin_set_dt(&cata_leds[cata], value);
    }
}

/* Moves the selected category by the dial's delta and updates the category LEDs */
static void ui_handle_dial(int32_t *last_pos) {
    int32_t delta = dial_delta(last_pos);

    if (delta != 0) {
        set_cata_led(mcu.cata_state, 0);
        int next = ((int)mcu.cata_state + delta) % NUM_UI_STATES;
        if (next < 0) {
            next += NUM_UI_STATES;
        }
        mcu.cata_state = (ui_state_t)next;
        set_cata_led(mcu.cata_state, 1);
        LOG_INF("dial delta=%d -> category %s", delta, cata_names[mcu.cata_state]);
    }
}

/* Shows the selected category's current value and setpoint */
static void ui_refresh_displays(void) {
    show_value(current_seven_seg, "current", mcu.current_values[mcu.cata_state]);
    show_value(setpoint_seven_seg, "setpoint", mcu.set_points[mcu.cata_state]);
}

/* Drops any pending button presses so they don't act later */
static void ui_clear_button_events(void) {
    button_pressed(BTN_START);
    button_pressed(BTN_MIX);
    button_pressed(BTN_UI);
}

#define BAKE_STOP_HOLD_MS 3000

static int32_t bake_last_pos;
static int64_t start_hold_ms; /* 0 = START not being held */

void ui_bake_begin(void) {
    bake_last_pos = dial_get_position();
    start_hold_ms = 0;
    ui_clear_button_events();
}

int ui_bake_tick(void) {
    /* no editing / mixing / restarting during the bake */
    ui_clear_button_events();

    if (button_is_down(BTN_START)) {
        int64_t now = k_uptime_get();
        if (start_hold_ms == 0) {
            start_hold_ms = now;
        } else if (now - start_hold_ms >= BAKE_STOP_HOLD_MS) {
            LOG_INF("START held %d ms, stopping bake.", BAKE_STOP_HOLD_MS);
            start_hold_ms = 0;
            return UI_BAKE_STOP;
        }
    } else {
        start_hold_ms = 0;
    }

    ui_handle_dial(&bake_last_pos);
    ui_refresh_displays();
    return 0;
}

void ui_bake_end(void) {
    ui_clear_button_events();
}

int ui_sequence() {
    LOG_INF("UI sequence start");
    if (current_seven_seg == NULL) {
        LOG_WRN("current display not set, skipping it");
    } else {
        clear_seven_seg(current_seven_seg);
    }
    if (setpoint_seven_seg == NULL) {
        LOG_WRN("setpoint display not set, skipping it");
    } else {
        clear_seven_seg(setpoint_seven_seg);
    }

    init_all_leds();
    set_cata_led(mcu.cata_state, 1);
    int32_t last_pos = dial_get_position();

    while (1) {
        if (button_pressed(BTN_START)) {
            LOG_INF("bake started normally.");
            mcu.bake_start = true;
            return 0;
        }
        if (button_pressed(BTN_MIX)) {
            LOG_INF("mix started normally.");
            mcu.mix_start = true;
            toggle_mix_light();
            rake_motion();
            mcu.mix_start = false;
            toggle_mix_light();
        }
        if (button_pressed(BTN_UI) && 
        (mcu.cata_state == SUBSTRATE_LEVEL || 
            mcu.cata_state == TIME || 
            mcu.cata_state == HUMIDITY || 
            mcu.cata_state == SUBSTRATE_TEMP || 
            mcu.cata_state == FAN_SPEED)) 
            {
            LOG_INF("editing %s", cata_names[mcu.cata_state]);

            int ret = edit_cata(mcu.cata_state, &last_pos);
            if (ret == 1 && mcu.bake_start) {
                LOG_INF("bake started during editing.");
                return 0;
            } else if (ret == 1 && mcu.mix_start) {
                LOG_INF("mix started during editing.");
                toggle_mix_light();
                rake_motion();
                mcu.mix_start = false;
                toggle_mix_light();
            }
            LOG_INF("done editing %s", cata_names[mcu.cata_state]);
        }

        ui_handle_dial(&last_pos);
        ui_refresh_displays();

        k_sleep(K_MSEC(100));
    }
}

static int edit_cata(ui_state_t cata, int32_t *last_pos) {
    const float step = cata_step(cata);
    const float min = cata_min(cata);
    const float max = cata_max(cata);
    float current_value = mcu.set_points[cata];
    if (step >= 1.0f) {
        /* whole-number categories: start on an integer so +1 steps stay exact */
        current_value = roundf(current_value);
    }
    if (cata == SUBSTRATE_LEVEL) {
        current_value = substrate_level_snap(current_value);
    }
    current_value = CLAMP(current_value, min, max);
    int64_t last_change = 0;
    while(1) {
        if (button_pressed(BTN_START)) {
            mcu.bake_start = true;
            return 1;
        } else if (button_pressed(BTN_MIX)) {
            mcu.mix_start = true;
            return 1;
        }
        if (button_pressed(BTN_UI)) {
            buzzer_play_tune(confirm_tune, 2);
            mcu.set_points[cata] = current_value;
            char saved_str[8];
            format_value(cata, current_value, saved_str, sizeof(saved_str));
            LOG_INF("%s setpoint saved: %s", cata_names[cata], saved_str);
            return 0;
        }
        int32_t delta = dial_delta(last_pos);
        current_value += step * delta;
        current_value = CLAMP(current_value, min, max);

        // on for 500 ms, off for 500 ms
        if (delta != 0) {
            last_change = k_uptime_get();
        }
        bool blink_on = (k_uptime_get() - last_change < 500) ||
                        ((k_uptime_get() / 500) % 2 == 0);

        char set_str[8];
        format_value(cata, current_value, set_str, sizeof(set_str));
        if (blink_on) {
            display_seven_seg(setpoint_seven_seg, set_str);
        } else {

            clear_seven_seg(setpoint_seven_seg);
        }

        k_sleep(K_MSEC(50));
    }
}

// Encoder counts per mechanical click (detent)
#define DIAL_COUNTS_PER_DETENT 2

int32_t dial_delta(int32_t *last_pos) {
    int32_t pos = dial_get_position();
    int32_t raw = pos - *last_pos;
    if (raw != 0) {
        LOG_DBG("dial pos=%d raw=%d", pos, raw);
    }
    // Only consume whole detents; keep the partial-click remainder in last_pos
    // so passing the halfway edge doesn't count as a step.
    int32_t steps = raw / DIAL_COUNTS_PER_DETENT;
    *last_pos += steps * DIAL_COUNTS_PER_DETENT;
    return steps;
}
