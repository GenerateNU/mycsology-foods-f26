/*
 * Fixed-size rings of recent DS18B20 samples (one per probe) in normal RAM
 * (linker-allocated). Not bare-metal absolute SRAM addresses — Zephyr owns
 * the memory map.
 *
 * Thread-safe: the logger thread pushes while other threads (e.g. the control
 * loop) read, so every public function takes hist_lock.
 */

#include "sensors/ds18b20_history.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>

struct ds18b20_ring {
	struct ds18b20_sample buf[DS18B20_HISTORY_LEN];
	size_t head;  /* index of newest sample when count > 0 */
	size_t count;
	int64_t updated_ms;  /* k_uptime_get() at the newest push */
};

static struct ds18b20_ring rings[DS18B20_COUNT];
static K_MUTEX_DEFINE(hist_lock);

static struct ds18b20_ring *ring_get(int ch)
{
	return (ch >= 0 && ch < DS18B20_COUNT) ? &rings[ch] : NULL;
}

/* ---- unlocked helpers (caller holds hist_lock, r->count > 0) ---- */

static int16_t ring_avg_temp(const struct ds18b20_ring *r)
{
	int32_t sum = 0;

	for (size_t i = 0; i < r->count; i++) {
		sum += r->buf[i].temp_c_x100;
	}
	return (int16_t)(sum / (int32_t)r->count);
}

/* ---- public ---- */

void ds18b20_history_reset(void)
{
	k_mutex_lock(&hist_lock, K_FOREVER);
	memset(rings, 0, sizeof(rings));
	k_mutex_unlock(&hist_lock);
}

void ds18b20_history_push(int ch, const struct ds18b20_sample *sample)
{
	struct ds18b20_ring *r = ring_get(ch);

	if (r == NULL || sample == NULL) {
		return;
	}

	k_mutex_lock(&hist_lock, K_FOREVER);
	if (r->count == 0) {
		r->head = 0;
	} else {
		r->head = (r->head + 1) % DS18B20_HISTORY_LEN;
	}

	r->buf[r->head] = *sample;
	r->updated_ms = k_uptime_get();

	if (r->count < DS18B20_HISTORY_LEN) {
		r->count++;
	}
	k_mutex_unlock(&hist_lock);
}

size_t ds18b20_history_count(int ch)
{
	struct ds18b20_ring *r = ring_get(ch);
	size_t count;

	if (r == NULL) {
		return 0;
	}
	k_mutex_lock(&hist_lock, K_FOREVER);
	count = r->count;
	k_mutex_unlock(&hist_lock);
	return count;
}

int64_t ds18b20_history_age_ms(int ch)
{
	struct ds18b20_ring *r = ring_get(ch);
	int64_t age = -1;

	if (r == NULL) {
		return -1;
	}
	k_mutex_lock(&hist_lock, K_FOREVER);
	if (r->count > 0) {
		age = k_uptime_get() - r->updated_ms;
	}
	k_mutex_unlock(&hist_lock);
	return age;
}

int16_t ds18b20_history_avg_temp(int ch)
{
	struct ds18b20_ring *r = ring_get(ch);
	int16_t avg = 0;

	if (r == NULL) {
		return 0;
	}
	k_mutex_lock(&hist_lock, K_FOREVER);
	if (r->count > 0) {
		avg = ring_avg_temp(r);
	}
	k_mutex_unlock(&hist_lock);
	return avg;
}

int ds18b20_avg_get(int ch, struct ds18b20_sample *out)
{
	struct ds18b20_ring *r = ring_get(ch);
	int ret = 0;

	if (r == NULL || out == NULL) {
		return -EINVAL;
	}

	k_mutex_lock(&hist_lock, K_FOREVER);
	if (r->count == 0) {
		ret = -ENOENT;
	} else {
		out->temp_c_x100 = ring_avg_temp(r);
	}
	k_mutex_unlock(&hist_lock);
	return ret;
}

int ds18b20_history_get(int ch, size_t i, struct ds18b20_sample *out)
{
	struct ds18b20_ring *r = ring_get(ch);
	int ret = 0;

	if (r == NULL || out == NULL) {
		return -EINVAL;
	}

	k_mutex_lock(&hist_lock, K_FOREVER);
	if (i >= r->count) {
		ret = -EINVAL;
	} else {
		/* i=0 newest → walk backward from head */
		*out = r->buf[(r->head + DS18B20_HISTORY_LEN - i) % DS18B20_HISTORY_LEN];
	}
	k_mutex_unlock(&hist_lock);
	return ret;
}

int ds18b20_history_newest(int ch, struct ds18b20_sample *out)
{
	struct ds18b20_ring *r = ring_get(ch);
	int ret = 0;

	if (r == NULL || out == NULL) {
		return -EINVAL;
	}

	k_mutex_lock(&hist_lock, K_FOREVER);
	if (r->count == 0) {
		ret = -ENOENT;
	} else {
		*out = r->buf[r->head];
	}
	k_mutex_unlock(&hist_lock);
	return ret;
}
