/*
 * Put the unused QSPI flash into deep power-down, and read its JEDEC id the
 * slow but safe way: bit-bang single-SPI on the QSPI pins instead of going
 * through nrf_qspi_nor.
 *
 * The nRF driver's probe fails on this board (the JEDEC id does not match the
 * devicetree), and flash_read_jedec_id() on a not-ready device blocks on the
 * QSPI semaphore forever, because the driver failed before IRQ_CONNECT. A
 * bit-banged 0x9F cannot hang: it only writes GPIOs and waits a few
 * microseconds. It also lets us log the real chip id, and 0xB9 leaves the
 * flash in deep power-down even though nothing else uses it.
 *
 * Pin map is the XIAO nRF52840 QSPI wiring, same as the board pinctrl:
 *   SCK P0.21, IO0/MOSI P0.20, IO1/MISO P0.24, IO2 P0.22, IO3 P0.23, CSN P0.25
 */
#include <errno.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <hal/nrf_gpio.h>
#include <hal/nrf_qspi.h>
#include <nrfx.h>

#if IS_ENABLED(CONFIG_ZMK_USB_LOGGING)
#include <zephyr/bluetooth/conn.h>
#endif

LOG_MODULE_REGISTER(totem_qspi_off, LOG_LEVEL_INF);

#define QSPI_FLASH_NODE DT_NODELABEL(gd25q16)

#define PIN_SCK  NRF_GPIO_PIN_MAP(0, 21)
#define PIN_MOSI NRF_GPIO_PIN_MAP(0, 20)
#define PIN_MISO NRF_GPIO_PIN_MAP(0, 24)
#define PIN_IO2  NRF_GPIO_PIN_MAP(0, 22)
#define PIN_IO3  NRF_GPIO_PIN_MAP(0, 23)
#define PIN_CSN  NRF_GPIO_PIN_MAP(0, 25)

#define CMD_RDPD 0xAB /* release from deep power-down */
#define CMD_RDID 0x9F /* read JEDEC id */
#define CMD_DPD  0xB9 /* enter deep power-down */

static void bb_delay(void)
{
	/* ~1 us at 64 MHz; the flash is happy at any speed below 104 MHz. */
	k_busy_wait(1);
}

static void bb_send_byte(uint8_t value)
{
	for (int bit = 7; bit >= 0; bit--) {
		if (value & BIT(bit)) {
			nrf_gpio_pin_set(PIN_MOSI);
		} else {
			nrf_gpio_pin_clear(PIN_MOSI);
		}
		bb_delay();
		nrf_gpio_pin_set(PIN_SCK);
		bb_delay();
		nrf_gpio_pin_clear(PIN_SCK);
	}
}

static uint8_t bb_recv_byte(void)
{
	uint8_t value = 0;

	for (int bit = 7; bit >= 0; bit--) {
		nrf_gpio_pin_set(PIN_SCK);
		bb_delay();
		if (nrf_gpio_pin_read(PIN_MISO)) {
			value |= BIT(bit);
		}
		nrf_gpio_pin_clear(PIN_SCK);
	}

	return value;
}

static void bb_pins_acquire(void)
{
	/* The QSPI peripheral may have been left enabled by a failed probe. */
	nrf_qspi_disable(NRF_QSPI);

	nrf_gpio_cfg_output(PIN_CSN);
	nrf_gpio_pin_set(PIN_CSN);
	nrf_gpio_cfg_output(PIN_SCK);
	nrf_gpio_pin_clear(PIN_SCK);
	nrf_gpio_cfg_output(PIN_MOSI);
	nrf_gpio_pin_clear(PIN_MOSI);
	nrf_gpio_cfg_input(PIN_MISO, NRF_GPIO_PIN_NOPULL);
	nrf_gpio_cfg_output(PIN_IO2);
	nrf_gpio_pin_set(PIN_IO2);
	nrf_gpio_cfg_output(PIN_IO3);
	nrf_gpio_pin_set(PIN_IO3);
}

static void bb_pins_release(void)
{
	nrf_gpio_cfg_default(PIN_CSN);
	nrf_gpio_cfg_default(PIN_SCK);
	nrf_gpio_cfg_default(PIN_MOSI);
	nrf_gpio_cfg_default(PIN_MISO);
	nrf_gpio_cfg_default(PIN_IO2);
	nrf_gpio_cfg_default(PIN_IO3);
}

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
	uint8_t id[3];

	LOG_INF("gd25q16: status okay=%d, dt JEDEC %02x %02x %02x",
		DT_NODE_HAS_STATUS(QSPI_FLASH_NODE, okay),
		DT_PROP_BY_IDX(QSPI_FLASH_NODE, jedec_id, 0),
		DT_PROP_BY_IDX(QSPI_FLASH_NODE, jedec_id, 1),
		DT_PROP_BY_IDX(QSPI_FLASH_NODE, jedec_id, 2));

	bb_pins_acquire();

	/* If a previous boot left it in DPD, wake it first. */
	nrf_gpio_pin_clear(PIN_CSN);
	bb_send_byte(CMD_RDPD);
	nrf_gpio_pin_set(PIN_CSN);
	k_busy_wait(100);

	nrf_gpio_pin_clear(PIN_CSN);
	bb_send_byte(CMD_RDID);
	id[0] = bb_recv_byte();
	id[1] = bb_recv_byte();
	id[2] = bb_recv_byte();
	nrf_gpio_pin_set(PIN_CSN);

	LOG_INF("bitbang JEDEC %02x %02x %02x", id[0], id[1], id[2]);

	nrf_gpio_pin_clear(PIN_CSN);
	bb_send_byte(CMD_DPD);
	nrf_gpio_pin_set(PIN_CSN);
	k_busy_wait(10);

	bb_pins_release();

	LOG_INF("QSPI flash is in deep power-down");

#if IS_ENABLED(CONFIG_ZMK_USB_LOGGING)
	/* The log backend starts late; report the real link params after it. */
	k_work_reschedule(&log_conn_dwork, K_SECONDS(6));
#endif

	return 0;
}

/* After the flash driver's POST_KERNEL init, before anything else runs. */
SYS_INIT(totem_qspi_off_init, APPLICATION, 90);
