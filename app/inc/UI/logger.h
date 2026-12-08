#ifndef LOGGER_H
#define LOGGER_H

#include <stdint.h>

/*
 * Sensor logger: each poll reads every SHT30 and DS18B20 once and writes one
 * JSON line to the run file on the SD card (and to RTT). Logs ~1 Hz for the
 * first 2 minutes, then every 60 s, until logger_stop().
 */

/*
 * Mounts the SD card, opens a new RUN#####.TXT and writes its run_start line.
 * If the card isn't usable, polls still read sensors and print to RTT.
 */
void logger_init(void);

/*
 * One poll: reads every sensor once and logs the line. Does not sleep.
 *
 * @return ms until the next poll is due (0 if already due), or -1 if the
 *         logger isn't running (never started, or logger_stop() was called).
 */
int32_t logger_poll(void);

/* Ends the run: writes run_end to the card. logger_poll() does nothing until logger_init() again. */
void logger_stop(void);

#endif /* LOGGER_H */
