/*
 * SD JSONL logger (SPI breakout) + SHT30s + DS18B20s.
 *
 * Per boot: new 8.3 file RUN#####.TXT (run id from RUN.NXT on the card).
 * Sensors are read every SENSOR_READ_INTERVAL_MS (keeps the sht30/ds18b20
 * history fresh for the control loop). Lines are written ~1 Hz for the first
 * 2 minutes (bring-up), then every 60 s, until logger_stop() is called.
 *
 * Sample line (missing sensors → JSON null):
 *   sht_t1/rh1, sht_t2/rh2, ds_t1 … ds_t6  (all x100 fixed-point)
 *
 * sht1: mux ch0, else Feather STEMMA direct @0x44
 * sht2: mux ch1
 * ds_tN: DS2482-800 channel N-1 (Skip ROM, one probe per channel)
 */

#include "UI/logger.h"

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include "sensors/sht30.h"
#include "sensors/ds18b20.h"
#include "UI/sd.h"

LOG_MODULE_REGISTER(logger, LOG_LEVEL_INF);

#define LOG_BURST_MS          (2 * 60 * 1000)
#define LOG_BURST_INTERVAL_MS 1000
#define LOG_CYCLE_INTERVAL_MS (60 * 1000)
/* After the burst, sensors are still read this often (the six DS18B20s alone take ~1.2 s) */
#define SENSOR_READ_INTERVAL_MS 2000

/* FatFS + snprintk need a fair amount of stack (main used 4 KB for this code) */
#define LOGGER_STACK_SIZE 4096
/* Preemptible, lower priority than main (0), so the UI / control loop always wins */
#define LOGGER_PRIORITY   K_PRIO_PREEMPT(7)

/* One round of sensor readings. A value is only meaningful when its _ok flag is set. */
struct sample {
	struct sht30_sample sht[SHT30_COUNT];
	bool sht_ok[SHT30_COUNT];
	struct ds18b20_sample ds[DS18B20_COUNT];
	bool ds_ok[DS18B20_COUNT];
};

static void read_sample(struct sample *s)
{
	sht30_read_all(s->sht, s->sht_ok);
	ds18b20_read_all(s->ds, s->ds_ok);
}

/* Appends ",\"key\":value" (or null when !ok) at pos; returns the new pos or -ENOMEM */
static int json_append_field(char *buf, size_t buf_sz, int pos, const char *key,
			     bool ok, int32_t v)
{
	int n;

	if (pos < 0 || (size_t)pos >= buf_sz) {
		return -ENOMEM;
	}
	if (ok) {
		n = snprintk(buf + pos, buf_sz - (size_t)pos, ",\"%s\":%d", key, v);
	} else {
		n = snprintk(buf + pos, buf_sz - (size_t)pos, ",\"%s\":null", key);
	}
	if (n < 0 || (size_t)n >= buf_sz - (size_t)pos) {
		return -ENOMEM;
	}
	return pos + n;
}

static int format_sample_line(char *line, size_t line_sz, uint32_t run,
			      uint32_t seq, int64_t ms, bool in_burst,
			      const struct sample *s)
{
	char key[16];
	int pos;

	pos = snprintk(line, line_sz,
		       "{\"v\":1,\"run\":%u,\"seq\":%u,\"ms\":%lld,\"phase\":\"%s\"",
		       run, seq, (long long)ms, in_burst ? "burst" : "cycle");

	for (int i = 0; i < SHT30_COUNT; i++) {
		snprintk(key, sizeof(key), "sht_t%d_x100", i + 1);
		pos = json_append_field(line, line_sz, pos, key,
					s->sht_ok[i], s->sht[i].temp_c_x100);
		snprintk(key, sizeof(key), "sht_rh%d_x100", i + 1);
		pos = json_append_field(line, line_sz, pos, key,
					s->sht_ok[i], s->sht[i].rh_x100);
	}
	for (int i = 0; i < DS18B20_COUNT; i++) {
		snprintk(key, sizeof(key), "ds_t%d_x100", i + 1);
		pos = json_append_field(line, line_sz, pos, key,
					s->ds_ok[i], s->ds[i].temp_c_x100);
	}
	if (pos < 0) {
		return pos;
	}

	pos += snprintk(line + pos, line_sz - (size_t)pos, "}\n");
	if (pos < 0 || (size_t)pos >= line_sz) {
		return -ENOMEM;
	}
	return pos;
}

/* Logger state kept between polls */
static struct {
	char path[20];   /* this run's file, valid when sd_ready */
	char line[384];  /* scratch buffer for one JSON line */
	uint32_t run;
	uint32_t seq;    /* samples logged so far */
	int64_t t0;      /* uptime when the run started */
	int64_t next_log_ms; /* uptime when the next line is due */
	bool in_burst;   /* first LOG_BURST_MS: sample every LOG_BURST_INTERVAL_MS */
	bool sd_ready;   /* false → readings only go to RTT */
	bool running;    /* between logger_init() and logger_stop() */
} lg;

/* Serializes logger_poll() (logger thread) and logger_stop() (any thread) */
static K_MUTEX_DEFINE(lg_lock);

K_THREAD_STACK_DEFINE(logger_stack, LOGGER_STACK_SIZE);
static struct k_thread logger_thread;
static bool logger_started;

static void logger_init(void)
{
	int ret;
	int len;

	lg.seq = 0;
	lg.in_burst = true;
	lg.sd_ready = false;
	lg.running = true;

	ret = sd_mount(3);
	if (ret != 0) {
		LOG_ERR("SD mount failed (%d) — continuing with RTT sensor output only", ret);
	} else if (sd_start_run(lg.path, sizeof(lg.path), &lg.run) == 0) {
		len = snprintk(lg.line, sizeof(lg.line),
			       "{\"v\":1,\"type\":\"run_start\",\"run\":%u,"
			       "\"burst_ms\":%u,\"cycle_ms\":%u,"
			       "\"sht30\":2,\"ds18b20\":6}\n",
			       lg.run, LOG_BURST_MS, LOG_CYCLE_INTERVAL_MS);
		if (len > 0 && len < (int)sizeof(lg.line) &&
		    sd_append_line(lg.path, lg.line, len) == 0) {
			lg.sd_ready = true;
			LOG_INF("logging to %s (run %u)", lg.path, lg.run);
		} else {
			LOG_ERR("create %s failed", lg.path);
		}
	}

	lg.t0 = k_uptime_get();
	lg.next_log_ms = lg.t0;
}

static void log_sample_rtt(const struct sample *smp)
{
	uint8_t ds_mask = 0;
	int32_t ds_t[DS18B20_COUNT];

	for (int i = 0; i < DS18B20_COUNT; i++) {
		ds_t[i] = smp->ds_ok[i] ? smp->ds[i].temp_c_x100 : 0;
		ds_mask |= smp->ds_ok[i] ? BIT(i) : 0;
	}
	LOG_INF("%s seq=%u sht1=%s(%d,%d) sht2=%s(%d,%d) ds=[%d,%d,%d,%d,%d,%d] ok=0x%02x",
		lg.sd_ready ? "logged" : "rtt", lg.seq,
		smp->sht_ok[0] ? "ok" : "null",
		smp->sht_ok[0] ? smp->sht[0].temp_c_x100 : 0,
		smp->sht_ok[0] ? smp->sht[0].rh_x100 : 0,
		smp->sht_ok[1] ? "ok" : "null",
		smp->sht_ok[1] ? smp->sht[1].temp_c_x100 : 0,
		smp->sht_ok[1] ? smp->sht[1].rh_x100 : 0,
		ds_t[0], ds_t[1], ds_t[2], ds_t[3], ds_t[4], ds_t[5],
		ds_mask);
}

/*
 * One poll: reads every sensor once (which fills the history), and writes a
 * line when one is due. Does not sleep. Caller holds lg_lock.
 *
 * @return ms until the next poll is due (0 if already due), or -1 if stopped.
 */
static int32_t logger_poll(void)
{
	if (!lg.running) {
		return -1;
	}

	struct sample smp;
	int64_t poll_start = k_uptime_get();
	int64_t elapsed = poll_start - lg.t0;
	int len;

	if (lg.in_burst && elapsed >= LOG_BURST_MS) {
		lg.in_burst = false;
		LOG_INF("burst done → cycle every %u ms", LOG_CYCLE_INTERVAL_MS);
	}

	read_sample(&smp);

	uint32_t read_period_ms = lg.in_burst ? LOG_BURST_INTERVAL_MS : SENSOR_READ_INTERVAL_MS;
	uint32_t log_period_ms = lg.in_burst ? LOG_BURST_INTERVAL_MS : LOG_CYCLE_INTERVAL_MS;

	/* due within half a read period counts as due, so jitter can't skip a slot */
	if (poll_start + read_period_ms / 2 >= lg.next_log_ms) {
		lg.next_log_ms = poll_start + log_period_ms;

		elapsed = k_uptime_get() - lg.t0;
		len = format_sample_line(lg.line, sizeof(lg.line), lg.run, lg.seq, elapsed,
					 lg.in_burst, &smp);
		if (len < 0) {
			LOG_ERR("sample format failed: %d", len);
		} else {
			if (lg.sd_ready) {
				int ret = sd_append_line(lg.path, lg.line, len);

				if (ret != 0) {
					LOG_ERR("fs append %s failed: %d", lg.path, ret);
				}
			}
			log_sample_rtt(&smp);
			lg.seq++;
		}
	}

	int64_t used_ms = k_uptime_get() - poll_start;

	return (used_ms < read_period_ms) ? (int32_t)(read_period_ms - used_ms) : 0;
}

void logger_stop(void)
{
	k_mutex_lock(&lg_lock, K_FOREVER);
	if (!lg.running) {
		k_mutex_unlock(&lg_lock);
		return;
	}

	int64_t elapsed = k_uptime_get() - lg.t0;

	if (lg.sd_ready) {
		int len = snprintk(lg.line, sizeof(lg.line),
				   "{\"v\":1,\"type\":\"run_end\",\"run\":%u,"
				   "\"seq\":%u,\"ms\":%lld}\n",
				   lg.run, lg.seq, (long long)elapsed);
		if (len > 0 && len < (int)sizeof(lg.line)) {
			(void)sd_append_line(lg.path, lg.line, len);
		}
	}
	LOG_INF("logging stopped (run %u, %u samples)", lg.run, lg.seq);
	lg.sd_ready = false;
	lg.running = false;
	k_mutex_unlock(&lg_lock);
}

static void logger_thread_fn(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	k_mutex_lock(&lg_lock, K_FOREVER);
	logger_init();
	k_mutex_unlock(&lg_lock);

	while (1) {
		k_mutex_lock(&lg_lock, K_FOREVER);
		int32_t wait_ms = logger_poll();
		k_mutex_unlock(&lg_lock);

		/* -1 = stopped: idle (cheap) */
		k_msleep(wait_ms >= 0 ? wait_ms : 1000);
	}
}

void logger_start(void)
{
	if (logger_started) {
		return;
	}
	logger_started = true;

	k_thread_create(&logger_thread, logger_stack, K_THREAD_STACK_SIZEOF(logger_stack),
			logger_thread_fn, NULL, NULL, NULL,
			LOGGER_PRIORITY, 0, K_NO_WAIT);
	k_thread_name_set(&logger_thread, "logger");
}
