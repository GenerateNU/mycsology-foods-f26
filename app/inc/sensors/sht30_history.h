#ifndef SHT30_HISTORY_H
#define SHT30_HISTORY_H

#include "sensors/sht30.h"

#include <stddef.h>
#include <stdint.h>

/** Number of samples kept per sensor for sliding-window PID / other consumers. */
#define SHT30_HISTORY_LEN 10

/**
 * One ring buffer of recent samples (temp + RH paired per slot) per SHT30.
 *
 * ch selects the sensor: 0 … SHT30_COUNT-1 (same order as sht30_read_all()).
 * sht30_read_all() pushes every successful reading automatically.
 *
 * Index convention for getters:
 *   i = 0 → newest
 *   i = count-1 → oldest still stored
 *
 * No timestamps yet — add later if PID needs them.
 */

/** Clear every sensor's history (count → 0). */
void sht30_history_reset(void);

/** Append one sample for sensor ch. Overwrites the oldest when full. */
void sht30_history_push(int ch, const struct sht30_sample *sample);

/** How many samples are stored for sensor ch (0 … SHT30_HISTORY_LEN; 0 if ch is invalid). */
size_t sht30_history_count(int ch);

/**
 * Milliseconds since sensor ch's newest sample was stored, or -1 if none is
 * stored (or ch is invalid). Use it to ignore a sensor that stopped responding:
 * its stored samples stay in the history until it reads again.
 */
int64_t sht30_history_age_ms(int ch);

/** Average temperature of sensor ch's stored samples (0 if none). */
int16_t sht30_history_avg_temp(int ch);

/** Average humidity of sensor ch's stored samples (0 if none). */
uint16_t sht30_history_avg_hum(int ch);

/**
 * Copy sensor ch's sample at index i into *out.
 *
 * @return 0 on success, -EINVAL if ch or i is out of range or out is NULL
 */
int sht30_history_get(int ch, size_t i, struct sht30_sample *out);

/**
 * Copy sensor ch's newest sample into *out.
 *
 * @return 0 on success, -ENOENT if that history is empty, -EINVAL if ch is invalid or out is NULL
 */
int sht30_history_newest(int ch, struct sht30_sample *out);

/**
 * Average of sensor ch's stored readings (the last SHT30_HISTORY_LEN, or fewer
 * if not that many yet).
 *
 * @param out  out->temp_c_x100 / out->rh_x100 = average temperature / humidity
 * @return 0 on success, -ENOENT if no readings are stored yet,
 *         -EINVAL if ch is invalid or out is NULL
 */
int sht30_avg_get(int ch, struct sht30_sample *out);

#endif /* SHT30_HISTORY_H */
