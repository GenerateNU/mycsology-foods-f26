/*
 * Fixed-size rings of recent DS18B20 samples (one per probe) in normal RAM.
 * Same layout and index convention as sht30_history.
 */

#include "sensors/ds18b20_history.h"

#include <errno.h>
#include <string.h>

struct ds18b20_ring {
	struct ds18b20_sample buf[DS18B20_HISTORY_LEN];
	size_t head;  /* index of newest sample when count > 0 */
	size_t count;
};

static struct ds18b20_ring rings[DS18B20_COUNT];

static struct ds18b20_ring *ring_get(int ch)
{
	return (ch >= 0 && ch < DS18B20_COUNT) ? &rings[ch] : NULL;
}

void ds18b20_history_reset(void)
{
	memset(rings, 0, sizeof(rings));
}

void ds18b20_history_push(int ch, const struct ds18b20_sample *sample)
{
	struct ds18b20_ring *r = ring_get(ch);

	if (r == NULL || sample == NULL) {
		return;
	}

	if (r->count == 0) {
		r->head = 0;
	} else {
		r->head = (r->head + 1) % DS18B20_HISTORY_LEN;
	}

	r->buf[r->head] = *sample;

	if (r->count < DS18B20_HISTORY_LEN) {
		r->count++;
	}
}

size_t ds18b20_history_count(int ch)
{
	struct ds18b20_ring *r = ring_get(ch);

	return (r == NULL) ? 0 : r->count;
}

int16_t ds18b20_history_avg_temp(int ch)
{
	struct ds18b20_ring *r = ring_get(ch);

	if (r == NULL || r->count == 0) {
		return 0;
	}

	int32_t sum = 0;
	for (size_t i = 0; i < r->count; i++) {
		sum += r->buf[i].temp_c_x100;
	}
	return (int16_t)(sum / (int32_t)r->count);
}

int ds18b20_avg_get(int ch, struct ds18b20_sample *out)
{
	if (ring_get(ch) == NULL || out == NULL) {
		return -EINVAL;
	}
	if (ds18b20_history_count(ch) == 0) {
		return -ENOENT;
	}

	out->temp_c_x100 = ds18b20_history_avg_temp(ch);
	return 0;
}

int ds18b20_history_get(int ch, size_t i, struct ds18b20_sample *out)
{
	struct ds18b20_ring *r = ring_get(ch);

	if (r == NULL || out == NULL || i >= r->count) {
		return -EINVAL;
	}

	/* i=0 newest → walk backward from head */
	size_t idx = (r->head + DS18B20_HISTORY_LEN - i) % DS18B20_HISTORY_LEN;
	*out = r->buf[idx];
	return 0;
}

int ds18b20_history_newest(int ch, struct ds18b20_sample *out)
{
	struct ds18b20_ring *r = ring_get(ch);

	if (r == NULL || out == NULL) {
		return -EINVAL;
	}
	if (r->count == 0) {
		return -ENOENT;
	}

	*out = r->buf[r->head];
	return 0;
}
