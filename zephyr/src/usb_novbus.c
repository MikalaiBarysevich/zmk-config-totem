/* Stop reacting to USB VBUS removal once the device is up.
 *
 * drivers/usb/device/usb_dc_nrfx.c maps NRFX_POWER_USB_EVT_REMOVED to
 * USBD_DETACHED, and the peripheral is reattached only when a matching
 * DETECTED event arrives. A spurious removal - the working theory is RF
 * coupling from the radio onto the VBUS pin, which would explain why the
 * driver-less bootloader and a BLE-less build both keep USB alive - therefore
 * detaches USB for good until the cable is replugged.
 *
 * For a dongle that stays plugged in, losing removal detection costs nothing.
 */
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <nrfx_power.h>

LOG_MODULE_REGISTER(totem_usb_novbus, LOG_LEVEL_INF);

static void disable_evt(struct k_work *work)
{
	nrfx_power_usbevt_disable();
	LOG_INF("USB VBUS events disabled; USB stays attached until reset");
}

static K_WORK_DELAYABLE_DEFINE(disable_work, disable_evt);

static int usb_novbus_init(void)
{
	/* Three seconds is comfortably past enumeration and past the moment the
	 * radio starts, which is when the false event was being seen. */
	k_work_schedule(&disable_work, K_SECONDS(3));
	return 0;
}

SYS_INIT(usb_novbus_init, APPLICATION, 99);
