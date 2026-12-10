#ifndef DS18B20_HISTORY_H
#define DS18B20_HISTORY_H

#include "sensors/ds18b20.h"

#include <stddef.h>
#include <stdint.h>

/** Number of samples kept per probe. */
#define DS18B20_HISTORY_LEN 10

/**
 * One ring buffer of recent samples per DS18B20 probe.
 *
 * ch selects the probe: 0 … DS18B20_COUNT-1 (DS2482-800 channel, same order
 * as ds18b20_read_all()). ds18b20_read_all() pushes every successful reading
 * automatically; failed reads are not stored.
 *
 * Index convention for getters:
 *   i = 0 → newest
 *   i = count-1 → oldest still stored
 */

/** Clear every probe's history (count → 0). */
void ds18b20_history_reset(void);

/** Append one sample for probe ch. Overwrites the oldest when full. */
void ds18b20_history_push(int ch, const struct ds18b20_sample *sample);

/** How many samples are stored for probe ch (0 … DS18B20_HISTORY_LEN; 0 if ch is invalid). */
size_t ds18b20_history_count(int ch);

/**
 * Milliseconds since probe ch's newest sample was stored, or -1 if none is
 * stored (or ch is invalid). Use it to ignore a probe that stopped responding:
 * its stored samples stay in the history until it reads again.
 */
int64_t ds18b20_history_age_ms(int ch);

/** Average temperature of probe ch's stored samples (0 if none). */
int16_t ds18b20_history_avg_temp(int ch);

/**
 * Copy probe ch's sample at index i into *out.
 *
 * @return 0 on success, -EINVAL if ch or i is out of range or out is NULL
 */
int ds18b20_history_get(int ch, size_t i, struct ds18b20_sample *out);

/**
 * Copy probe ch's newest sample into *out.
 *
 * @return 0 on success, -ENOENT if that history is empty, -EINVAL if ch is invalid or out is NULL
 */
int ds18b20_history_newest(int ch, struct ds18b20_sample *out);

/**
 * Average of probe ch's stored readings (the last DS18B20_HISTORY_LEN, or fewer
 * if not that many yet).
 *
 * @param out  out->temp_c_x100 = average temperature
 * @return 0 on success, -ENOENT if no readings are stored yet,
 *         -EINVAL if ch is invalid or out is NULL
 */
int ds18b20_avg_get(int ch, struct ds18b20_sample *out);

#endif /* DS18B20_HISTORY_H */
