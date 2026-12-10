/*
 * Fixed-size rings of recent SHT30 samples (one per sensor) in normal RAM
 * (linker-allocated). Not bare-metal absolute SRAM addresses — Zephyr owns
 * the memory map.
 *
 * Thread-safe: the logger thread pushes while other threads (e.g. the control
 * loop) read, so every public function takes hist_lock.
 */

#include "sensors/sht30_history.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>

struct sht30_ring {
	struct sht30_sample buf[SHT30_HISTORY_LEN];
	size_t head;  /* index of newest sample when count > 0 */
	size_t count;
	int64_t updated_ms;  /* k_uptime_get() at the newest push */
};

static struct sht30_ring rings[SHT30_COUNT];
static K_MUTEX_DEFINE(hist_lock);

static struct sht30_ring *ring_get(int ch)
{
	return (ch >= 0 && ch < SHT30_COUNT) ? &rings[ch] : NULL;
}

/* ---- unlocked helpers (caller holds hist_lock, r->count > 0) ---- */

static int16_t ring_avg_temp(const struct sht30_ring *r)
{
	int32_t sum = 0;

	for (size_t i = 0; i < r->count; i++) {
		sum += r->buf[i].temp_c_x100;
	}
	return (int16_t)(sum / (int32_t)r->count);
}

static uint16_t ring_avg_hum(const struct sht30_ring *r)
{
	uint32_t sum = 0;

	for (size_t i = 0; i < r->count; i++) {
		sum += r->buf[i].rh_x100;
	}
	return (uint16_t)(sum / (uint32_t)r->count);
}

/* ---- public ---- */

void sht30_history_reset(void)
{
	k_mutex_lock(&hist_lock, K_FOREVER);
	memset(rings, 0, sizeof(rings));
	k_mutex_unlock(&hist_lock);
}

void sht30_history_push(int ch, const struct sht30_sample *sample)
{
	struct sht30_ring *r = ring_get(ch);

	if (r == NULL || sample == NULL) {
		return;
	}

	k_mutex_lock(&hist_lock, K_FOREVER);
	if (r->count == 0) {
		r->head = 0;
	} else {
		r->head = (r->head + 1) % SHT30_HISTORY_LEN;
	}

	r->buf[r->head] = *sample;
	r->updated_ms = k_uptime_get();

	if (r->count < SHT30_HISTORY_LEN) {
		r->count++;
	}
	k_mutex_unlock(&hist_lock);
}

size_t sht30_history_count(int ch)
{
	struct sht30_ring *r = ring_get(ch);
	size_t count;

	if (r == NULL) {
		return 0;
	}
	k_mutex_lock(&hist_lock, K_FOREVER);
	count = r->count;
	k_mutex_unlock(&hist_lock);
	return count;
}

int64_t sht30_history_age_ms(int ch)
{
	struct sht30_ring *r = ring_get(ch);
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

int16_t sht30_history_avg_temp(int ch)
{
	struct sht30_ring *r = ring_get(ch);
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

uint16_t sht30_history_avg_hum(int ch)
{
	struct sht30_ring *r = ring_get(ch);
	uint16_t avg = 0;

	if (r == NULL) {
		return 0;
	}
	k_mutex_lock(&hist_lock, K_FOREVER);
	if (r->count > 0) {
		avg = ring_avg_hum(r);
	}
	k_mutex_unlock(&hist_lock);
	return avg;
}

int sht30_avg_get(int ch, struct sht30_sample *out)
{
	struct sht30_ring *r = ring_get(ch);
	int ret = 0;

	if (r == NULL || out == NULL) {
		return -EINVAL;
	}

	k_mutex_lock(&hist_lock, K_FOREVER);
	if (r->count == 0) {
		ret = -ENOENT;
	} else {
		out->temp_c_x100 = ring_avg_temp(r);
		out->rh_x100 = ring_avg_hum(r);
	}
	k_mutex_unlock(&hist_lock);
	return ret;
}

int sht30_history_get(int ch, size_t i, struct sht30_sample *out)
{
	struct sht30_ring *r = ring_get(ch);
	int ret = 0;

	if (r == NULL || out == NULL) {
		return -EINVAL;
	}

	k_mutex_lock(&hist_lock, K_FOREVER);
	if (i >= r->count) {
		ret = -EINVAL;
	} else {
		/* i=0 newest → walk backward from head */
		*out = r->buf[(r->head + SHT30_HISTORY_LEN - i) % SHT30_HISTORY_LEN];
	}
	k_mutex_unlock(&hist_lock);
	return ret;
}

int sht30_history_newest(int ch, struct sht30_sample *out)
{
	struct sht30_ring *r = ring_get(ch);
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
