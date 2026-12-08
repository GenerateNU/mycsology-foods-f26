#ifndef SD_H
#define SD_H

#include <stddef.h>
#include <stdint.h>

#define SD_MOUNT_PT "/SD:"
#define SD_RUN_NEXT_PATH SD_MOUNT_PT "/RUN.NXT"

/* Mounts the SD card at SD_MOUNT_PT, trying up to `attempts` times (500 ms apart) */
int sd_mount(int attempts);

/* Reads the next run id from RUN.NXT (1 if the file doesn't exist or is invalid) */
int sd_read_run_next(uint32_t *run_out);

/* Writes the next run id to RUN.NXT */
int sd_write_run_next(uint32_t next_run);

/*
 * Starts a new run on a mounted card: reads the run id from RUN.NXT, builds this
 * run's file path (SD_MOUNT_PT/RUN#####.TXT) into path, and bumps RUN.NXT for the
 * next boot. Logs its own errors. path needs >= 20 bytes.
 */
int sd_start_run(char *path, size_t path_sz, uint32_t *run_out);

/* Appends len bytes of line to the file at path, creating it if needed */
int sd_append_line(const char *path, const char *line, int len);

#endif /* SD_H */
