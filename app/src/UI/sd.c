/*
 * SD card (SPI, FAT) helpers: mounting, run-id bookkeeping, appending log lines.
 */

#include "UI/sd.h"

#include <errno.h>
#include <stdlib.h>
#include <zephyr/fs/fs.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <ff.h>

LOG_MODULE_REGISTER(sd_card, LOG_LEVEL_INF);

static FATFS sd_fat_fs;
static struct fs_mount_t sd_mp = {
	.type = FS_FATFS,
	.fs_data = &sd_fat_fs,
	.mnt_point = SD_MOUNT_PT,
};

int sd_mount(int attempts)
{
	int ret = -EIO;

	for (int attempt = 1; attempt <= attempts; attempt++) {
		ret = fs_mount(&sd_mp);
		if (ret == 0) {
			LOG_INF("SD mounted at %s", SD_MOUNT_PT);
			break;
		}
		LOG_WRN("SD mount attempt %d/%d failed: %d", attempt, attempts, ret);
		k_msleep(500);
	}
	return ret;
}

static int sd_write_all(struct fs_file_t *file, const char *buf, int len)
{
	int written = 0;

	while (written < len) {
		ssize_t n = fs_write(file, buf + written, len - written);

		if (n < 0) {
			return (int)n;
		}
		if (n == 0) {
			return -EIO;
		}
		written += n;
	}
	return 0;
}

int sd_read_run_next(uint32_t *run_out)
{
	struct fs_file_t file;
	char buf[16];
	ssize_t n;
	int ret;

	fs_file_t_init(&file);
	ret = fs_open(&file, SD_RUN_NEXT_PATH, FS_O_READ);
	if (ret == -ENOENT) {
		*run_out = 1;
		return 0;
	}
	if (ret != 0) {
		return ret;
	}

	n = fs_read(&file, buf, sizeof(buf) - 1);
	fs_close(&file);
	if (n < 0) {
		return (int)n;
	}
	buf[n] = '\0';

	{
		unsigned long v = strtoul(buf, NULL, 10);

		*run_out = (v == 0 || v > 99999UL) ? 1U : (uint32_t)v;
	}
	return 0;
}

int sd_write_run_next(uint32_t next_run)
{
	struct fs_file_t file;
	char buf[16];
	int len;
	int ret;

	len = snprintk(buf, sizeof(buf), "%u\n", next_run);
	if (len <= 0 || len >= (int)sizeof(buf)) {
		return -EINVAL;
	}

	fs_file_t_init(&file);
	ret = fs_open(&file, SD_RUN_NEXT_PATH, FS_O_CREATE | FS_O_WRITE | FS_O_TRUNC);
	if (ret != 0) {
		return ret;
	}
	ret = sd_write_all(&file, buf, len);
	fs_close(&file);
	return ret;
}

int sd_append_line(const char *path, const char *line, int len)
{
	struct fs_file_t file;
	int ret;

	fs_file_t_init(&file);
	ret = fs_open(&file, path, FS_O_CREATE | FS_O_RDWR | FS_O_APPEND);
	if (ret != 0) {
		return ret;
	}
	ret = sd_write_all(&file, line, len);
	fs_close(&file);
	return ret;
}

int sd_start_run(char *path, size_t path_sz, uint32_t *run_out)
{
	uint32_t run;
	int len;
	int ret;

	ret = sd_read_run_next(&run);
	if (ret != 0) {
		LOG_ERR("read %s failed: %d", SD_RUN_NEXT_PATH, ret);
		return ret;
	}

	len = snprintk(path, path_sz, "%s/RUN%05u.TXT", SD_MOUNT_PT, run);
	if (len <= 0 || len >= (int)path_sz) {
		LOG_ERR("run path too long");
		return -ENAMETOOLONG;
	}

	ret = sd_write_run_next(run + 1);
	if (ret != 0) {
		LOG_ERR("write %s failed: %d", SD_RUN_NEXT_PATH, ret);
		return ret;
	}

	*run_out = run;
	return 0;
}
