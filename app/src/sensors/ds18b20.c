/*
 * DS18B20 app driver — protocol from Zephyr's maxim/ds18b20, API like sht30.
 *
 * Bus I/O is Zephyr w1 (DS2482-800 channel here); we only issue commands.
 */

#include "sensors/ds18b20.h"
#include "sensors/ds18b20_history.h"

#include <errno.h>
#include <string.h>
#include <zephyr/drivers/w1.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

LOG_MODULE_REGISTER(ds18b20, LOG_LEVEL_INF);

#define DS18B20_CMD_CONVERT_T        0x44
#define DS18B20_CMD_WRITE_SCRATCHPAD 0x4E
#define DS18B20_CMD_READ_SCRATCHPAD  0xBE

/* Same waits as zephyr/drivers/sensor/maxim/ds18b20/ds18b20.c */
static const uint16_t measure_wait_ms[] = { 94, 188, 376, 750 };

struct ds18b20_scratchpad {
	int16_t temp;
	uint8_t alarm_temp_high;
	uint8_t alarm_temp_low;
	uint8_t config;
	uint8_t res[3];
	uint8_t crc;
} __packed;

static bool slave_responded(const uint8_t *buf, size_t len)
{
	uint8_t cmp = 0xff;

	for (size_t i = 0; i < len; i++) {
		cmp &= buf[i];
	}
	return cmp != 0xff;
}

static int convert_t(const struct device *w1, enum ds18b20_resolution res)
{
	const uint8_t cfg = (uint8_t)(((uint8_t)res << 5) | 0x1f);
	int ret;

	/*
	 * Configure resolution in volatile SRAM (Write Scratchpad 0x4E — no
	 * EEPROM wear), then start Convert T under one bus lock.
	 * Do not call w1_reset_select() here — it takes the same mutex
	 * and would deadlock (Zephyr k_mutex is not recursive).
	 */
	(void)w1_lock_bus(w1);

	ret = w1_reset_bus(w1);
	if (ret == 0) {
		ret = -ENODEV;
		goto out;
	}
	if (ret < 0) {
		goto out;
	}

	ret = w1_write_byte(w1, W1_CMD_SKIP_ROM);
	if (ret < 0) {
		goto out;
	}
	ret = w1_write_byte(w1, DS18B20_CMD_WRITE_SCRATCHPAD);
	if (ret < 0) {
		goto out;
	}
	ret = w1_write_byte(w1, 0x00);
	if (ret < 0) {
		goto out;
	}
	ret = w1_write_byte(w1, 0x00);
	if (ret < 0) {
		goto out;
	}
	ret = w1_write_byte(w1, cfg);
	if (ret < 0) {
		goto out;
	}

	ret = w1_reset_bus(w1);
	if (ret == 0) {
		ret = -ENODEV;
		goto out;
	}
	if (ret < 0) {
		goto out;
	}

	ret = w1_write_byte(w1, W1_CMD_SKIP_ROM);
	if (ret < 0) {
		goto out;
	}

	ret = w1_write_byte(w1, DS18B20_CMD_CONVERT_T);

out:
	(void)w1_unlock_bus(w1);
	return ret;
}

static int wait_conversion_done(const struct device *w1,
				enum ds18b20_resolution res)
{
	uint32_t waited = measure_wait_ms[res];

	k_msleep(waited);

	/*
	 * Poll conversion-complete bit (external VDD: 0 = busy, 1 = done).
	 * Protects against clones that ignore 0x4E and stay at 12-bit (750 ms).
	 */
	while (waited < 800) {
		int bit;

		(void)w1_lock_bus(w1);
		bit = w1_read_bit(w1);
		(void)w1_unlock_bus(w1);

		if (bit < 0) {
			return bit;
		}
		if (bit > 0) {
			return 0;
		}
		k_msleep(10);
		waited += 10;
	}
	return 0;
}

static int read_scratchpad(const struct device *w1,
			   const struct w1_slave_config *cfg,
			   struct ds18b20_scratchpad *sp)
{
	uint8_t cmd = DS18B20_CMD_READ_SCRATCHPAD;
	uint8_t crc;
	int ret;

	memset(sp, 0, sizeof(*sp));
	ret = w1_write_read(w1, cfg, &cmd, 1, (uint8_t *)sp, sizeof(*sp));
	if (ret != 0) {
		LOG_ERR("write failed");
		return ret;
	}

	if (!slave_responded((uint8_t *)sp, sizeof(*sp))) {
		LOG_WRN("Slave not reachable");
		return -ENODEV;
	}

	/*
	 * All-0x00 also "passes" CRC (crc8(zeros)==0) but is not a real
	 * scratchpad — usually means the 1-Wire line never rose (weak pullup).
	 * Valid config has bits [4:0]=11111b (e.g. 0x7F at 12-bit POR).
	 */
	LOG_DBG("scratchpad: %02x %02x %02x %02x %02x %02x %02x %02x crc=%02x",
		((uint8_t *)sp)[0], ((uint8_t *)sp)[1], ((uint8_t *)sp)[2],
		((uint8_t *)sp)[3], ((uint8_t *)sp)[4], ((uint8_t *)sp)[5],
		((uint8_t *)sp)[6], ((uint8_t *)sp)[7], sp->crc);

	if ((sp->config & 0x1f) != 0x1f) {
		LOG_WRN("Invalid config byte 0x%02x (bus read garbage?)", sp->config);
		return -EIO;
	}

	crc = w1_crc8((uint8_t *)sp, sizeof(*sp) - 1);
	if (crc != sp->crc) {
		LOG_WRN("CRC mismatch (got 0x%02x want 0x%02x)", crc, sp->crc);
		return -EIO;
	}

	return 0;
}

int ds18b20_read(const struct device *w1,
		 enum ds18b20_resolution res,
		 struct ds18b20_sample *out)
{
	struct w1_slave_config slave = { 0 };
	struct ds18b20_scratchpad sp;
	int16_t raw;
	int ret;

	if (w1 == NULL || out == NULL) {
		LOG_ERR("NULLs");
		return -EINVAL;
	}
	if (res > DS18B20_RES_12BIT) {
		LOG_ERR("res > DS18B20_RES_12BIT");
		return -EINVAL;
	}
	if (!device_is_ready(w1)) {
		LOG_ERR("W1 bus not ready");
		return -ENODEV;
	}

	ret = convert_t(w1, res);
	if (ret < 0) {
		if (ret == -ENODEV) {
			LOG_DBG("No probe present");
		} else {
			LOG_ERR("Convert T failed: %d", ret);
		}
		return ret;
	}

	ret = wait_conversion_done(w1, res);
	if (ret < 0) {
		LOG_ERR("Conversion wait failed: %d", ret);
		return ret;
	}

	ret = read_scratchpad(w1, &slave, &sp);
	if (ret < 0) {
		LOG_ERR("Read scratchpad failed: %d", ret);
		return ret;
	}

	raw = sys_get_le16((uint8_t *)&sp.temp);
	/* LSB = 1/16 °C → hundredths: (raw * 100) / 16 */
	out->temp_c_x100 = (int16_t)((int32_t)raw * 100 / 16);

	return 0;
}

/* ---- Board sensors ---- */

#if DT_NODE_EXISTS(DT_NODELABEL(w1_0)) && DT_NODE_EXISTS(DT_NODELABEL(w1_5))

static const struct device *const ds18_buses[DS18B20_COUNT] = {
	DEVICE_DT_GET(DT_NODELABEL(w1_0)),
	DEVICE_DT_GET(DT_NODELABEL(w1_1)),
	DEVICE_DT_GET(DT_NODELABEL(w1_2)),
	DEVICE_DT_GET(DT_NODELABEL(w1_3)),
	DEVICE_DT_GET(DT_NODELABEL(w1_4)),
	DEVICE_DT_GET(DT_NODELABEL(w1_5)),
};

void ds18b20_read_all(struct ds18b20_sample out[DS18B20_COUNT], bool ok[DS18B20_COUNT])
{
	for (int i = 0; i < DS18B20_COUNT; i++) {
		ok[i] = device_is_ready(ds18_buses[i]) &&
			ds18b20_read(ds18_buses[i], DS18B20_RES_10BIT, &out[i]) == 0;
		if (ok[i]) {
			ds18b20_history_push(i, &out[i]);
		}
	}
}

#endif /* w1_0 .. w1_5 */
