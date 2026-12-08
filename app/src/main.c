#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(main_thread);

#if 0  /* PC0 DEBUG_LED blink — set to 1 for LED test; 0 = SD logger */
#include <zephyr/drivers/gpio.h>

/* Jake overlay: debug_led on PC0, aliased as led0 */
static const struct gpio_dt_spec blink_led = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);

int main(void)
{
	int ret;

	if (!gpio_is_ready_dt(&blink_led)) {
		LOG_ERR("DEBUG_LED (PC0) GPIO not ready");
		return -1;
	}

	ret = gpio_pin_configure_dt(&blink_led, GPIO_OUTPUT_INACTIVE);
	if (ret != 0) {
		LOG_ERR("DEBUG_LED configure failed: %d", ret);
		return ret;
	}

	LOG_INF("DEBUG_LED blink on PC0 (500 ms)");
	while (1) {
		gpio_pin_toggle_dt(&blink_led);
		k_msleep(500);
	}

	return 0;
}

#elif 0  /* UI firmware — disabled while testing SD + SHT30. Set back to 1 to restore the UI main. */

#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/pwm.h>
#include "types.h"
#include "seven_seg.h"
#include "buzzer.h"
#include "buttons.h"
#include "dial.h"
#include "fan.h"
#include "heater.h"
#include "motor.h"
#include "ui.h"

float default_set_points[7] = {1, 2, 3, 4, 5, 6, 7};
float default_current_values[7] = {-1, -1, -1, -1, -1, -1, -1};

mcu_t mcu = { 
    .limit_switch_state = 0, 
    .button_events = ATOMIC_INIT(0), 
    .set_points = default_set_points, 
    .current_values = default_current_values, 
    .bake_start = false 
};

const struct device *setpoint = DEVICE_DT_GET(DT_NODELABEL(ht16k33));
static const struct device *buzzer_dev = DEVICE_DT_GET(DT_NODELABEL(buzzer));
static const struct pwm_dt_spec fan = PWM_DT_SPEC_GET(DT_ALIAS(fan_pwm));
static const struct pwm_dt_spec heater = PWM_DT_SPEC_GET(DT_ALIAS(heater_pwm));

int main(void) {
    k_sleep(K_MSEC(3000));

    clear_seven_seg(setpoint);
    display_seven_seg(setpoint, "belo.");
    // Should display: belo.

    buzzer_play_tune(buzzer_dev, done_tune, 4);
    // Should play done tune.

    init_all_buttons();
    init_limit_switch();

    if (init_dial() != 0) {
        return -1;
    }

    init_fan(&fan);

    int32_t last_pos = dial_get_position();

    init_heater(&heater);

    init_motors();
    mover_stepper_move_deg(360);
    //rake_motion();

    ui_sequence();

    while (1) {
        //rake_stepper_move_deg(-360);
        /*
        int32_t pos = dial_get_position();
        int32_t delta = pos - last_pos;
        delta = delta / 2;
        last_pos = pos;
        LOG_INF("delta = %d", delta);

        fan_speed = CLAMP(fan_speed + delta, 0, 100);
        LOG_INF("fan speed = %d", fan_speed);
        set_fan_percent(&fan, fan_speed);
        */
        k_sleep(K_MSEC(500));
    }
    
    return 0;
}

#else
/*
 * SD JSONL logger (SPI breakout) + SHT30s + DS18B20s.
 *
 * Per boot: new 8.3 file RUN#####.TXT (run id from RUN.NXT on the card).
 * Cadence: ~1 Hz for the first 2 minutes (bring-up), then every 60 s for a
 * 72 h cycle. Stops after 72 h.
 *
 * Sample line (missing sensors → JSON null):
 *   sht_t1/rh1, sht_t2/rh2, ds_t1 … ds_t6  (all x100 fixed-point)
 *
 * sht1: mux ch0, else Feather STEMMA direct @0x44
 * sht2: mux ch1
 * ds_tN: DS2482-800 channel N-1 (Skip ROM, one probe per channel)
 */
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/fs/fs.h>
#include <ff.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include "sensors/sht30.h"
#include "sensors/ds18b20.h"

#define SD_MOUNT_PT "/SD:"
#define SD_RUN_NEXT_PATH SD_MOUNT_PT "/RUN.NXT"

#define LOG_BURST_MS          (2 * 60 * 1000)
#define LOG_BURST_INTERVAL_MS 1000
#define LOG_CYCLE_INTERVAL_MS (60 * 1000)
#define LOG_RUN_DURATION_MS   (72ULL * 60 * 60 * 1000)

#define SHT30_COUNT 2
#define DS18_COUNT  6

static FATFS sd_fat_fs;
static struct fs_mount_t sd_mp = {
	.type = FS_FATFS,
	.fs_data = &sd_fat_fs,
	.mnt_point = SD_MOUNT_PT,
};

#if DT_NODE_EXISTS(DT_NODELABEL(sht30))
static const struct i2c_dt_spec sht30_direct =
	I2C_DT_SPEC_GET(DT_NODELABEL(sht30));
#define SHT30_HAS_DIRECT 1
#else
#define SHT30_HAS_DIRECT 0
#endif
static const struct i2c_dt_spec sht30_mux0 =
	I2C_DT_SPEC_GET(DT_NODELABEL(sht30_0));
static const struct i2c_dt_spec sht30_mux1 =
	I2C_DT_SPEC_GET(DT_NODELABEL(sht30_1));

static const struct device *const ds18_buses[DS18_COUNT] = {
	DEVICE_DT_GET(DT_NODELABEL(w1_0)),
	DEVICE_DT_GET(DT_NODELABEL(w1_1)),
	DEVICE_DT_GET(DT_NODELABEL(w1_2)),
	DEVICE_DT_GET(DT_NODELABEL(w1_3)),
	DEVICE_DT_GET(DT_NODELABEL(w1_4)),
	DEVICE_DT_GET(DT_NODELABEL(w1_5)),
};

struct log_i32 {
	bool ok;
	int32_t v;
};

static int sd_write_all(struct fs_file_t *file, const char *buf, int len)
{
	int written = 0;

	while (written < len) {
		ssize_t n = fs_write(file, buf + written, len - written);

		if (n < 0) {
			return (int)n;
		}
		if (n == 0) {
			return -EIO;
		}
		written += n;
	}
	return 0;
}

static int sd_read_run_next(uint32_t *run_out)
{
	struct fs_file_t file;
	char buf[16];
	ssize_t n;
	int ret;

	fs_file_t_init(&file);
	ret = fs_open(&file, SD_RUN_NEXT_PATH, FS_O_READ);
	if (ret == -ENOENT) {
		*run_out = 1;
		return 0;
	}
	if (ret != 0) {
		return ret;
	}

	n = fs_read(&file, buf, sizeof(buf) - 1);
	fs_close(&file);
	if (n < 0) {
		return (int)n;
	}
	buf[n] = '\0';

	{
		unsigned long v = strtoul(buf, NULL, 10);

		*run_out = (v == 0 || v > 99999UL) ? 1U : (uint32_t)v;
	}
	return 0;
}

static int sd_write_run_next(uint32_t next_run)
{
	struct fs_file_t file;
	char buf[16];
	int len;
	int ret;

	len = snprintk(buf, sizeof(buf), "%u\n", next_run);
	if (len <= 0 || len >= (int)sizeof(buf)) {
		return -EINVAL;
	}

	fs_file_t_init(&file);
	ret = fs_open(&file, SD_RUN_NEXT_PATH, FS_O_CREATE | FS_O_WRITE | FS_O_TRUNC);
	if (ret != 0) {
		return ret;
	}
	ret = sd_write_all(&file, buf, len);
	fs_close(&file);
	return ret;
}

static int sd_append_line(const char *path, const char *line, int len)
{
	struct fs_file_t file;
	int ret;

	fs_file_t_init(&file);
	ret = fs_open(&file, path, FS_O_CREATE | FS_O_RDWR | FS_O_APPEND);
	if (ret != 0) {
		return ret;
	}
	ret = sd_write_all(&file, line, len);
	fs_close(&file);
	return ret;
}

static int json_append_i32(char *buf, size_t buf_sz, int pos, struct log_i32 v)
{
	int n;

	if (pos < 0 || (size_t)pos >= buf_sz) {
		return -ENOMEM;
	}
	if (v.ok) {
		n = snprintk(buf + pos, buf_sz - (size_t)pos, "%d", v.v);
	} else {
		n = snprintk(buf + pos, buf_sz - (size_t)pos, "null");
	}
	if (n < 0 || (size_t)n >= buf_sz - (size_t)pos) {
		return -ENOMEM;
	}
	return pos + n;
}

static void read_sht_pair(struct log_i32 *t1, struct log_i32 *rh1,
			  struct log_i32 *t2, struct log_i32 *rh2)
{
	struct sht30_sample s0;
	struct sht30_sample s1;
	struct sht30_sample sd;
	bool ok0;
	bool ok1;

	ok0 = (sht30_read(&sht30_mux0, SHT30_REPEAT_HIGH, &s0) == 0);
	ok1 = (sht30_read(&sht30_mux1, SHT30_REPEAT_HIGH, &s1) == 0);

	if (ok0) {
		*t1 = (struct log_i32){ .ok = true, .v = s0.temp_c_x100 };
		*rh1 = (struct log_i32){ .ok = true, .v = s0.rh_x100 };
#if SHT30_HAS_DIRECT
	} else if (sht30_read(&sht30_direct, SHT30_REPEAT_HIGH, &sd) == 0) {
		*t1 = (struct log_i32){ .ok = true, .v = sd.temp_c_x100 };
		*rh1 = (struct log_i32){ .ok = true, .v = sd.rh_x100 };
#endif
	} else {
		*t1 = (struct log_i32){ .ok = false, .v = 0 };
		*rh1 = (struct log_i32){ .ok = false, .v = 0 };
	}

	if (ok1) {
		*t2 = (struct log_i32){ .ok = true, .v = s1.temp_c_x100 };
		*rh2 = (struct log_i32){ .ok = true, .v = s1.rh_x100 };
	} else {
		*t2 = (struct log_i32){ .ok = false, .v = 0 };
		*rh2 = (struct log_i32){ .ok = false, .v = 0 };
	}
}

static void read_ds18_all(struct log_i32 out[DS18_COUNT])
{
	for (int i = 0; i < DS18_COUNT; i++) {
		struct ds18b20_sample sample;

		out[i].ok = false;
		out[i].v = 0;

		if (!device_is_ready(ds18_buses[i])) {
			continue;
		}
		/* 10-bit: ~188 ms/probe so six channels stay near 1 s budget */
		if (ds18b20_read(ds18_buses[i], DS18B20_RES_10BIT, &sample) == 0) {
			out[i].ok = true;
			out[i].v = sample.temp_c_x100;
		}
	}
}

static int format_sample_line(char *line, size_t line_sz, uint32_t run,
			      uint32_t seq, int64_t ms, bool in_burst,
			      struct log_i32 sht_t1, struct log_i32 sht_rh1,
			      struct log_i32 sht_t2, struct log_i32 sht_rh2,
			      const struct log_i32 ds[DS18_COUNT])
{
	int pos;

	pos = snprintk(line, line_sz,
		       "{\"v\":1,\"run\":%u,\"seq\":%u,\"ms\":%lld,\"phase\":\"%s\","
		       "\"sht_t1_x100\":",
		       run, seq, (long long)ms, in_burst ? "burst" : "cycle");
	pos = json_append_i32(line, line_sz, pos, sht_t1);
	if (pos < 0) {
		return pos;
	}
	pos += snprintk(line + pos, line_sz - (size_t)pos, ",\"sht_rh1_x100\":");
	pos = json_append_i32(line, line_sz, pos, sht_rh1);
	if (pos < 0) {
		return pos;
	}
	pos += snprintk(line + pos, line_sz - (size_t)pos, ",\"sht_t2_x100\":");
	pos = json_append_i32(line, line_sz, pos, sht_t2);
	if (pos < 0) {
		return pos;
	}
	pos += snprintk(line + pos, line_sz - (size_t)pos, ",\"sht_rh2_x100\":");
	pos = json_append_i32(line, line_sz, pos, sht_rh2);
	if (pos < 0) {
		return pos;
	}

	for (int i = 0; i < DS18_COUNT; i++) {
		pos += snprintk(line + pos, line_sz - (size_t)pos,
				",\"ds_t%d_x100\":", i + 1);
		pos = json_append_i32(line, line_sz, pos, ds[i]);
		if (pos < 0) {
			return pos;
		}
	}

	pos += snprintk(line + pos, line_sz - (size_t)pos, "}\n");
	if (pos < 0 || (size_t)pos >= line_sz) {
		return -ENOMEM;
	}
	return pos;
}

int main(void)
{
	char path[20];
	char line[384];
	uint32_t run = 0;
	uint32_t seq = 0;
	int64_t t0;
	int len;
	int ret = -EIO;
	bool in_burst = true;
	bool sd_ready = false;

	k_sleep(K_MSEC(1000));
	LOG_INF("SD run logger (SHT30 x2 + DS18 x6) starting");

	(void)sht30_init(&sht30_mux0);
	(void)sht30_init(&sht30_mux1);

	for (int attempt = 1; attempt <= 3; attempt++) {
		ret = fs_mount(&sd_mp);
		if (ret == 0) {
			break;
		}
		LOG_WRN("SD mount attempt %d/3 failed: %d", attempt, ret);
		k_msleep(500);
	}

	if (ret != 0) {
		LOG_ERR("SD mount failed (%d) — continuing with RTT sensor output only", ret);
	} else {
		LOG_INF("SD mounted at %s", SD_MOUNT_PT);

		ret = sd_read_run_next(&run);
		if (ret != 0) {
			LOG_ERR("read %s failed: %d", SD_RUN_NEXT_PATH, ret);
		} else {
			len = snprintk(path, sizeof(path), "%s/RUN%05u.TXT", SD_MOUNT_PT, run);
			if (len <= 0 || len >= (int)sizeof(path)) {
				LOG_ERR("run path too long");
			} else if (sd_write_run_next(run + 1) != 0) {
				LOG_ERR("write %s failed", SD_RUN_NEXT_PATH);
			} else {
				len = snprintk(line, sizeof(line),
					       "{\"v\":1,\"type\":\"run_start\",\"run\":%u,"
					       "\"burst_ms\":%u,\"cycle_ms\":%u,\"duration_ms\":%llu,"
					       "\"sht30\":2,\"ds18b20\":6}\n",
					       run, LOG_BURST_MS, LOG_CYCLE_INTERVAL_MS,
					       (unsigned long long)LOG_RUN_DURATION_MS);
				if (len > 0 && len < (int)sizeof(line) &&
				    sd_append_line(path, line, len) == 0) {
					sd_ready = true;
					LOG_INF("logging to %s (run %u)", path, run);
				} else {
					LOG_ERR("create %s failed", path);
				}
			}
		}
	}

	t0 = k_uptime_get();

	while (1) {
		struct log_i32 sht_t1, sht_rh1, sht_t2, sht_rh2;
		struct log_i32 ds[DS18_COUNT];
		int64_t elapsed = k_uptime_get() - t0;
		int64_t slot_start;
		uint32_t period_ms;
		int64_t used_ms;

		if (elapsed >= (int64_t)LOG_RUN_DURATION_MS) {
			if (sd_ready) {
				len = snprintk(line, sizeof(line),
					       "{\"v\":1,\"type\":\"run_end\",\"run\":%u,"
					       "\"seq\":%u,\"ms\":%lld}\n",
					       run, seq, (long long)elapsed);
				if (len > 0 && len < (int)sizeof(line)) {
					(void)sd_append_line(path, line, len);
				}
			}
			LOG_INF("72 h cycle complete (run %u, %u samples)", run, seq);
			break;
		}

		if (in_burst && elapsed >= LOG_BURST_MS) {
			in_burst = false;
			LOG_INF("burst done → cycle every %u ms", LOG_CYCLE_INTERVAL_MS);
		}

		slot_start = k_uptime_get();
		read_sht_pair(&sht_t1, &sht_rh1, &sht_t2, &sht_rh2);
		read_ds18_all(ds);

		elapsed = k_uptime_get() - t0;
		len = format_sample_line(line, sizeof(line), run, seq, elapsed,
					 in_burst, sht_t1, sht_rh1, sht_t2,
					 sht_rh2, ds);
		if (len < 0) {
			LOG_ERR("sample format failed: %d", len);
		} else {
			if (sd_ready) {
				ret = sd_append_line(path, line, len);
				if (ret != 0) {
					LOG_ERR("fs append %s failed: %d", path, ret);
				}
			}
			LOG_INF("%s seq=%u sht1=%s(%d,%d) sht2=%s(%d,%d) ds=[%d,%d,%d,%d,%d,%d] ok=0x%02x",
				sd_ready ? "logged" : "rtt", seq,
				sht_t1.ok ? "ok" : "null",
				sht_t1.ok ? sht_t1.v : 0,
				sht_rh1.ok ? sht_rh1.v : 0,
				sht_t2.ok ? "ok" : "null",
				sht_t2.ok ? sht_t2.v : 0,
				sht_rh2.ok ? sht_rh2.v : 0,
				ds[0].ok ? ds[0].v : 0,
				ds[1].ok ? ds[1].v : 0,
				ds[2].ok ? ds[2].v : 0,
				ds[3].ok ? ds[3].v : 0,
				ds[4].ok ? ds[4].v : 0,
				ds[5].ok ? ds[5].v : 0,
				(ds[0].ok ? 0x01 : 0) | (ds[1].ok ? 0x02 : 0) |
				(ds[2].ok ? 0x04 : 0) | (ds[3].ok ? 0x08 : 0) |
				(ds[4].ok ? 0x10 : 0) | (ds[5].ok ? 0x20 : 0));
			seq++;
		}

		period_ms = in_burst ? LOG_BURST_INTERVAL_MS : LOG_CYCLE_INTERVAL_MS;
		used_ms = k_uptime_get() - slot_start;
		if (used_ms < period_ms) {
			k_msleep((uint32_t)(period_ms - used_ms));
		}
	}

	while (1) {
		k_sleep(K_FOREVER);
	}

	return 0;
}

#if 0
/*
 * Reference only — SHT30 history smoke test (not built).
 * Swap this in locally when flashing sensor-only; do not enable on main.
 */
#include <zephyr/kernel.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>

#include "sensors/sht30.h"
#include "sensors/sht30_history.h"

LOG_MODULE_REGISTER(main);

static const struct i2c_dt_spec sht30_i2c = I2C_DT_SPEC_GET(DT_NODELABEL(sht30));

int main(void)
{
	struct sht30_sample sample;

	LOG_INF("SHT30 smoke test starting");
	if (sht30_init(&sht30_i2c) != 0) {
		LOG_ERR("sht30_init failed");
		return -1;
	}

	sht30_history_reset();

	while (1) {
		int err = sht30_read(&sht30_i2c, SHT30_REPEAT_HIGH, &sample);

		if (err == 0) {
			sht30_history_push(&sample);
			int16_t avgt = sht30_history_avg_temp();
			uint16_t avgh = sht30_history_avg_hum();

			int t = sample.temp_c_x100;
			unsigned t_frac = (unsigned)((t < 0) ? -t : t) % 100;
			unsigned avgt_frac = (unsigned)((avgt < 0) ? -avgt : avgt) % 100;

			LOG_INF("T=%d.%02u C  RH=%u.%02u %%  (history=%u)",
				t / 100, t_frac,
				sample.rh_x100 / 100,
				sample.rh_x100 % 100,
				(unsigned)sht30_history_count());

			LOG_INF("AVG T=%d.%02u C  AVG RH=%u.%02u %%",
				avgt / 100, avgt_frac,
				avgh / 100, avgh % 100);
		} else {
			LOG_ERR("sht30_read failed: %d", err);
		}

		k_msleep(1000);
	}

	return 0;
}
#endif

#if 0
/*
 * Reference only — DS18B20 smoke test via DS2482-800 @ I2C 0x18, ch0.
 * Swap this in locally when flashing sensor-only; do not enable on main.
 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "sensors/ds18b20.h"

LOG_MODULE_REGISTER(main);

static const struct device *w1 = DEVICE_DT_GET(DT_NODELABEL(w1));

int main(void)
{
	struct ds18b20_sample sample;

	LOG_INF("DS18B20 smoke test starting (DS2482-800 @ 0x18 ch0)");

	if (!device_is_ready(w1)) {
		LOG_ERR("W1 bus not ready (DS2482 init failed?)");
		return -1;
	}

	while (1) {
		int err = ds18b20_read(w1, DS18B20_RES_12BIT, &sample);

		if (err == 0) {
			int t = sample.temp_c_x100;
			unsigned t_frac = (unsigned)((t < 0) ? -t : t) % 100;

			LOG_INF("T=%d.%02u C", t / 100, t_frac);
		} else {
			LOG_ERR("ds18b20_read failed: %d", err);
		}

		k_msleep(2000);
	}

	return 0;
}
#endif

#endif /* blink / UI / SD logger */
