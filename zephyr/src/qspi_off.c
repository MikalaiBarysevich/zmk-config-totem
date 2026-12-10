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
#include <zephyr/kernel.h>
#include <zephyr/pm/device.h>
#include <zephyr/logging/log.h>

#if IS_ENABLED(CONFIG_ZMK_USB_LOGGING)
#include <zephyr/bluetooth/conn.h>
#endif

LOG_MODULE_REGISTER(totem_qspi_off, LOG_LEVEL_INF);

/*
 * The ZMK board DTS declares the flash as gd25q16 and the nrf_qspi_nor driver
 * only instantiates instance 0, i.e. that first node. The separate p25q16h
 * node that ZMK's board overlay adds has no driver behind it, so it cannot be
 * used here; totem.dtsi instead corrects gd25q16's JEDEC id and size to match
 * the P25Q16H that genuine XIAO boards actually carry.
 */
#define QSPI_FLASH_NODE DT_NODELABEL(gd25q16)

#if IS_ENABLED(CONFIG_ZMK_USB_LOGGING)
static void log_conn_params(struct bt_conn *conn, void *data)
{
	struct bt_conn_info info;

	ARG_UNUSED(data);

	if (bt_conn_get_info(conn, &info) == 0) {
		LOG_INF("conn role=%d interval=%d latency=%d timeout=%d", info.role,
			info.le.interval, info.le.latency, info.le.timeout);
	}
}

static void log_conn_work(struct k_work *work)
{
	ARG_UNUSED(work);

	bt_conn_foreach(BT_CONN_TYPE_LE, log_conn_params, NULL);
}

static K_WORK_DELAYABLE_DEFINE(log_conn_dwork, log_conn_work);
#endif

static int totem_qspi_off_init(void)
{
	const struct device *flash = DEVICE_DT_GET(QSPI_FLASH_NODE);
	int ret;

	/*
	 * Safe facts only: what the devicetree expects and whether the driver's
	 * probe left the device ready. The driver itself logs the real JEDEC id
	 * when they differ; do not call flash_read_jedec_id() here, it blocks on
	 * a not-ready QSPI device and hangs the boot before USB comes up.
	 */
	LOG_INF("gd25q16: status okay=%d, dt JEDEC %02x %02x %02x",
		DT_NODE_HAS_STATUS(QSPI_FLASH_NODE, okay),
		DT_PROP_BY_IDX(QSPI_FLASH_NODE, jedec_id, 0),
		DT_PROP_BY_IDX(QSPI_FLASH_NODE, jedec_id, 1),
		DT_PROP_BY_IDX(QSPI_FLASH_NODE, jedec_id, 2));

	if (!device_is_ready(flash)) {
		LOG_ERR("QSPI flash is not ready, leaving it alone");
	} else {
		ret = pm_device_action_run(flash, PM_DEVICE_ACTION_SUSPEND);
		if (ret < 0 && ret != -EALREADY) {
			LOG_ERR("Could not suspend the QSPI flash: %d", ret);
		} else {
			LOG_INF("QSPI flash is in deep power-down");
		}
	}

#if IS_ENABLED(CONFIG_ZMK_USB_LOGGING)
	/* The log backend starts late; report the real link params after it. */
	k_work_reschedule(&log_conn_dwork, K_SECONDS(6));
#endif

	return 0;
}

/* After the flash driver's POST_KERNEL init, before anything else runs. */
SYS_INIT(totem_qspi_off_init, APPLICATION, 90);
