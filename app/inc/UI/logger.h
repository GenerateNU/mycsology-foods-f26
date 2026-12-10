#ifndef LOGGER_H
#define LOGGER_H

/*
 * Sensor logger, running in its own thread. It reads every SHT30 and DS18B20
 * every ~2 s (filling the sht30/ds18b20 history buffers the control loop
 * uses) and writes a JSON line to the run file on the SD card (and to RTT)
 * ~1 Hz for the first 2 minutes, then every 60 s, until logger_stop().
 */

/*
 * Starts the logger thread: mounts the SD card, opens a new RUN#####.TXT,
 * then polls on schedule. If the card isn't usable, polls still read sensors
 * and print to RTT. Call once after sht30_init_all(); later calls do nothing.
 */
void logger_start(void);

/*
 * Ends the run: writes run_end to the card and stops polling (the sensor
 * history stops updating too). Safe from any thread; waits for an in-progress
 * poll (up to ~1.2 s) to finish.
 */
void logger_stop(void);

#endif /* LOGGER_H */
