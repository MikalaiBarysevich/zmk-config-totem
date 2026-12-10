/*
 * Put the unused QSPI flash into deep power-down once, after the driver has
 * probed it.
 *
 * ZMK's idle state does not suspend devices; only deep sleep does, right
 * before entering System OFF. So between keypresses the P25Q16H sits out of
 * DPD and the QSPI pins stay in their default pinctrl state. Deep sleep
 * measures 13 uA on these halves, which means DPD + pinctrl sleep is the
 * state worth staying in -- and nothing here reads or writes that flash.
 */
#include <errno.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/init.h>
#include <zephyr/pm/device.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(totem_qspi_off, LOG_LEVEL_INF);

/*
 * The ZMK board DTS declares the flash as gd25q16 and the nrf_qspi_nor driver
 * only instantiates instance 0, i.e. that first node. The separate p25q16h
 * node that ZMK's board overlay adds has no driver behind it, so it cannot be
 * used here; totem.dtsi instead corrects gd25q16's JEDEC id and size to match
 * the P25Q16H that genuine XIAO boards actually carry.
 */
#define QSPI_FLASH_NODE DT_NODELABEL(gd25q16)

static int totem_qspi_off_init(void)
{
	const struct device *flash = DEVICE_DT_GET(QSPI_FLASH_NODE);
	int ret;

	if (!device_is_ready(flash)) {
		LOG_ERR("QSPI flash is not ready, leaving it alone");
		return 0;
	}

	ret = pm_device_action_run(flash, PM_DEVICE_ACTION_SUSPEND);
	if (ret < 0 && ret != -EALREADY) {
		LOG_ERR("Could not suspend the QSPI flash: %d", ret);
		return 0;
	}

	LOG_INF("QSPI flash is in deep power-down");
	return 0;
}

/* After the flash driver's POST_KERNEL init, before anything else runs. */
SYS_INIT(totem_qspi_off_init, APPLICATION, 90);
