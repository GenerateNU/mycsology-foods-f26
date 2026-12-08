/*
 * Fixed-size rings of recent SHT30 samples (one per sensor) in normal RAM
 * (linker-allocated). Not bare-metal absolute SRAM addresses — Zephyr owns
 * the memory map.
 */

#include "sensors/sht30_history.h"

#include <errno.h>
#include <string.h>

struct sht30_ring {
	struct sht30_sample buf[SHT30_HISTORY_LEN];
	size_t head;  /* index of newest sample when count > 0 */
	size_t count;
};

static struct sht30_ring rings[SHT30_COUNT];

static struct sht30_ring *ring_get(int ch)
{
	return (ch >= 0 && ch < SHT30_COUNT) ? &rings[ch] : NULL;
}

void sht30_history_reset(void)
{
	memset(rings, 0, sizeof(rings));
}

void sht30_history_push(int ch, const struct sht30_sample *sample)
{
	struct sht30_ring *r = ring_get(ch);

	if (r == NULL || sample == NULL) {
		return;
	}

	if (r->count == 0) {
		r->head = 0;
	} else {
		r->head = (r->head + 1) % SHT30_HISTORY_LEN;
	}

	r->buf[r->head] = *sample;

	if (r->count < SHT30_HISTORY_LEN) {
		r->count++;
	}
}

size_t sht30_history_count(int ch)
{
	struct sht30_ring *r = ring_get(ch);

	return (r == NULL) ? 0 : r->count;
}

int16_t sht30_history_avg_temp(int ch)
{
	struct sht30_ring *r = ring_get(ch);

	if (r == NULL || r->count == 0) {
		return 0;
	}

	int32_t sum = 0;
	for (size_t i = 0; i < r->count; i++) {
		sum += r->buf[i].temp_c_x100;
	}
	return (int16_t)(sum / (int32_t)r->count);
}

uint16_t sht30_history_avg_hum(int ch)
{
	struct sht30_ring *r = ring_get(ch);

	if (r == NULL || r->count == 0) {
		return 0;
	}

	uint32_t sum = 0;
	for (size_t i = 0; i < r->count; i++) {
		sum += r->buf[i].rh_x100;
	}
	return (uint16_t)(sum / (uint32_t)r->count);
}

int sht30_avg_get(int ch, struct sht30_sample *out)
{
	if (ring_get(ch) == NULL || out == NULL) {
		return -EINVAL;
	}
	if (sht30_history_count(ch) == 0) {
		return -ENOENT;
	}

	out->temp_c_x100 = sht30_history_avg_temp(ch);
	out->rh_x100 = sht30_history_avg_hum(ch);
	return 0;
}

int sht30_history_get(int ch, size_t i, struct sht30_sample *out)
{
	struct sht30_ring *r = ring_get(ch);

	if (r == NULL || out == NULL || i >= r->count) {
		return -EINVAL;
	}

	/* i=0 newest → walk backward from head */
	size_t idx = (r->head + SHT30_HISTORY_LEN - i) % SHT30_HISTORY_LEN;
	*out = r->buf[idx];
	return 0;
}

int sht30_history_newest(int ch, struct sht30_sample *out)
{
	struct sht30_ring *r = ring_get(ch);

	if (r == NULL || out == NULL) {
		return -EINVAL;
	}
	if (r->count == 0) {
		return -ENOENT;
	}

	*out = r->buf[r->head];
	return 0;
}
