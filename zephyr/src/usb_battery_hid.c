#include <errno.h>
#include <stdint.h>

#include <zephyr/bluetooth/att.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/device.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>
#include <zephyr/usb/usb_device.h>

#include <zmk/event_manager.h>
#include <zmk/events/battery_state_changed.h>
#include <zmk/events/usb_conn_state_changed.h>
#include <zmk/usb.h>
#include <zmk/workqueue.h>

#include "split_sleep.h"

LOG_MODULE_REGISTER(totem_usb_battery, CONFIG_ZMK_LOG_LEVEL);

enum {
    LEFT_REPORT = 1,
    RIGHT_REPORT,
    DIAGNOSTIC_REPORT,
    REPORT_COUNT = DIAGNOSTIC_REPORT,
    ALL_REPORTS = BIT_MASK(REPORT_COUNT),
    DIAGNOSTIC_MASK = BIT(DIAGNOSTIC_REPORT - LEFT_REPORT),
    DIAGNOSTIC_SIZE = 8,
    UNKNOWN_SOC = 0xff,
};

BUILD_ASSERT(CONFIG_ZMK_SPLIT_BLE_CENTRAL_PERIPHERALS == 2);
BUILD_ASSERT(CONFIG_USB_HID_DEVICE_COUNT == 2);
BUILD_ASSERT(CONFIG_USB_HID_REPORTS >= REPORT_COUNT);
BUILD_ASSERT(CONFIG_HID_INTERRUPT_EP_MPS >= DIAGNOSTIC_SIZE);
BUILD_ASSERT(CONFIG_APPLICATION_INIT_PRIORITY < CONFIG_ZMK_USB_INIT_PRIORITY);

#define STANDARD_BATTERY(id)                                                        \
    0x06, 0x00, 0xff, 0x09, 0x14, 0xa1, 0x01, 0x85, (id), /* Accessory Battery */  \
    0x05, 0x01, 0x09, 0x00, 0xa1, 0x00, 0xc0, /* Empty Linux input-app marker */    \
    0x05, 0x85, 0x09, 0x65, /* Battery System: Absolute State of Charge */           \
    0x15, 0x00, 0x25, 0x64, 0x35, 0x00, 0x45, 0x64, /* Range 0..100 */             \
    0x75, 0x08, 0x95, 0x01, 0x81, 0x02, 0xc0

static const uint8_t report_descriptor[] = {
    STANDARD_BATTERY(LEFT_REPORT),
    STANDARD_BATTERY(RIGHT_REPORT),
    0x06, 0x00, 0xff, 0x09, 0x01, 0xa1, 0x01,
    0x85, DIAGNOSTIC_REPORT, 0x09, 0x02,
    0x15, 0x00, 0x26, 0xff, 0x00, 0x35, 0x00, 0x46, 0xff, 0x00,
    0x75, 0x08, 0x95, DIAGNOSTIC_SIZE - 1, 0x81, 0x02, 0xc0,
};

static const struct device *battery_hid;
static atomic_t initialized;
static struct k_spinlock state_lock;
static struct {
    struct {
        /* Side order, after the optional slot swap. Only compared, never dereferenced. */
        struct bt_conn *connection;
        uint32_t notice_time;
        uint8_t cached;
        bool notice_received;
        bool announced_sleep;
        bool sample_usable;
        bool ambiguous_zero;
    } halves[2];
    uint32_t generation[REPORT_COUNT];
    uint8_t pending;
} state = { .halves = { { .cached = UNKNOWN_SOC }, { .cached = UNKNOWN_SOC } } };

static uint8_t control_reply[DIAGNOSTIC_SIZE] __aligned(4);
/* Only push_work writes these buffers. The last accepted one belongs to DMA. */
static uint8_t tx[2][DIAGNOSTIC_SIZE] __aligned(4);
static uint8_t staging;
static uint8_t next_report;

/* Private slot lookup in ZMK v0.3.0. Use it on connect, when the slot exists;
 * on disconnect use our saved pointer, regardless of callback order.
 */
extern int peripheral_slot_index_for_conn(struct bt_conn *conn);

static uint8_t side_for_slot(uint8_t slot)
{
    return slot ^ IS_ENABLED(CONFIG_TOTEM_USB_BATTERY_SWAP_HALVES);
}

static void mark_pending_locked(uint8_t mask)
{
    state.pending |= mask;
    for (int i = 0; i < REPORT_COUNT; i++) {
        if (mask & BIT(i)) {
            state.generation[i]++;
        }
    }
}

static int encode_report_locked(uint8_t id, uint8_t *out)
{
    out[0] = id;
    if (id == LEFT_REPORT || id == RIGHT_REPORT) {
        uint8_t soc = state.halves[id - LEFT_REPORT].cached;
        if (soc == UNKNOWN_SOC) {
            return -ENODATA;
        }
        out[1] = soc;
        return 2;
    }
    if (id != DIAGNOSTIC_REPORT) {
        return -EINVAL;
    }

    uint8_t flags = IS_ENABLED(CONFIG_TOTEM_USB_BATTERY_SWAP_HALVES) ? BIT(7) : 0;
    uint8_t links = 0;
    for (int side = 0; side < ARRAY_SIZE(state.halves); side++) {
        uint8_t cached = state.halves[side].cached;
        out[3 + side] = UNKNOWN_SOC;
        out[5 + side] = cached;
        if (cached != UNKNOWN_SOC) {
            flags |= BIT(side + 2);
        }
        if (state.halves[side].ambiguous_zero) {
            flags |= BIT(side + 4);
        }
        if (state.halves[side].sample_usable) {
            flags |= BIT(side);
            out[3 + side] = cached;
        }
        if (state.halves[side].connection) {
            links |= BIT(side);
        }
        if (state.halves[side].announced_sleep) {
            links |= BIT(side + 2);
        }
    }
    out[1] = 2; /* Diagnostic protocol version. */
    out[2] = flags;
    out[7] = links;
    return DIAGNOSTIC_SIZE;
}

static int battery_get_report(const struct device *dev, struct usb_setup_packet *setup,
                              int32_t *len, uint8_t **data)
{
    ARG_UNUSED(dev);
    if ((setup->wValue >> 8) != 1) { /* HID Input Report. */
        return -ENOTSUP;
    }

    k_spinlock_key_t key = k_spin_lock(&state_lock);
    int size = encode_report_locked((uint8_t)setup->wValue, control_reply);
    k_spin_unlock(&state_lock, key);
    if (size < 0) {
        return size;
    }
    *data = control_reply;
    *len = MIN(size, setup->wLength);
    return 0;
}

static void push_handler(struct k_work *work);
K_WORK_DELAYABLE_DEFINE(push_work, push_handler);

static void schedule_push(k_timeout_t delay)
{
    if (atomic_get(&initialized)) {
        k_work_schedule_for_queue(zmk_workqueue_lowprio_work_q(), &push_work, delay);
    }
}

static int side_for_connection_locked(struct bt_conn *conn)
{
    for (int side = 0; side < ARRAY_SIZE(state.halves); side++) {
        if (state.halves[side].connection == conn) {
            return side;
        }
    }
    return -ENOENT;
}

static ssize_t sleep_notice_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                                  const void *buf, uint16_t len, uint16_t offset, uint8_t flags)
{
    ARG_UNUSED(attr);
    if (offset) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
    }
    if (len != 1) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
    }
    if (flags || *(const uint8_t *)buf != TOTEM_SLEEP_NOTICE_V1) {
        return BT_GATT_ERR(BT_ATT_ERR_WRITE_NOT_PERMITTED);
    }
    k_spinlock_key_t key = k_spin_lock(&state_lock);
    int side = side_for_connection_locked(conn);
    if (side >= 0) {
        state.halves[side].notice_time = k_uptime_get_32();
        state.halves[side].notice_received = true;
    }
    k_spin_unlock(&state_lock, key);
    /* A successful ATT Write Response is the acknowledgement. */
    return side >= 0 ? len : BT_GATT_ERR(BT_ATT_ERR_WRITE_NOT_PERMITTED);
}

BT_GATT_SERVICE_DEFINE(totem_sleep_service,
    BT_GATT_PRIMARY_SERVICE(BT_UUID_DECLARE_128(TOTEM_SLEEP_SERVICE_UUID)),
    BT_GATT_CHARACTERISTIC(BT_UUID_DECLARE_128(TOTEM_SLEEP_NOTICE_UUID), BT_GATT_CHRC_WRITE,
                           BT_GATT_PERM_WRITE_ENCRYPT, NULL, sleep_notice_write, NULL));

static void split_connected(struct bt_conn *conn, uint8_t err)
{
    if (err) {
        return;
    }
    int slot = peripheral_slot_index_for_conn(conn);
    if (slot < 0 || slot >= ARRAY_SIZE(state.halves)) {
        return;
    }
    uint8_t side = side_for_slot(slot);
    k_spinlock_key_t key = k_spin_lock(&state_lock);
    state.halves[side].connection = conn;
    state.halves[side].notice_received = false;
    state.halves[side].announced_sleep = false;
    state.halves[side].sample_usable = false;
    state.halves[side].ambiguous_zero = false;
    mark_pending_locked(DIAGNOSTIC_MASK);
    k_spin_unlock(&state_lock, key);
    schedule_push(K_NO_WAIT);
}

static void split_disconnected(struct bt_conn *conn, uint8_t reason)
{
    k_spinlock_key_t key = k_spin_lock(&state_lock);
    int side = side_for_connection_locked(conn);
    if (side >= 0) {
        state.halves[side].announced_sleep =
            reason == BT_HCI_ERR_REMOTE_POWER_OFF && state.halves[side].notice_received &&
            k_uptime_get_32() - state.halves[side].notice_time <= TOTEM_SLEEP_NOTICE_LIFETIME_MS;
        state.halves[side].connection = NULL;
        state.halves[side].sample_usable = false;
        state.halves[side].notice_received = false;
        mark_pending_locked(DIAGNOSTIC_MASK);
    }
    k_spin_unlock(&state_lock, key);
    if (side >= 0) {
        schedule_push(K_NO_WAIT);
    }
}

BT_CONN_CB_DEFINE(totem_sleep_connections) = {
    .connected = split_connected,
    .disconnected = split_disconnected,
};

static void push_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    enum usb_dc_status_code status = zmk_usb_get_status();
    if (!zmk_usb_is_hid_ready() ||
        (status != USB_DC_CONFIGURED && status != USB_DC_RESUME && status != USB_DC_CLEAR_HALT)) {
        return;
    }

    int selected = -1;
    int size = 0;
    uint32_t generation = 0;
    k_spinlock_key_t key = k_spin_lock(&state_lock);
    for (int n = 0; n < REPORT_COUNT; n++) {
        uint8_t i = (next_report + n) % REPORT_COUNT;
        if (!(state.pending & BIT(i))) {
            continue;
        }
        size = encode_report_locked(i + LEFT_REPORT, tx[staging]);
        if (size < 0) {
            state.pending &= ~BIT(i);
            continue;
        }
        selected = i;
        generation = state.generation[i];
        next_report = (i + 1) % REPORT_COUNT;
        break;
    }
    k_spin_unlock(&state_lock, key);
    if (selected < 0) {
        return;
    }

    /* nrfx rejects a second write while busy and clears busy on reset.
     * Only a successful write releases the previously accepted buffer to us.
     */
    int err = hid_int_ep_write(battery_hid, tx[staging], size, NULL);
    key = k_spin_lock(&state_lock);
    if (!err) {
        staging ^= 1;
        if (generation == state.generation[selected]) {
            state.pending &= ~BIT(selected);
        }
    }
    bool more = state.pending != 0;
    k_spin_unlock(&state_lock, key);
    if (more) {
        schedule_push(err ? K_SECONDS(1) : K_MSEC(10));
    }
}

static void refresh_all(k_timeout_t delay)
{
    k_spinlock_key_t key = k_spin_lock(&state_lock);
    mark_pending_locked(ALL_REPORTS);
    k_spin_unlock(&state_lock, key);
    schedule_push(delay);
}

#if CONFIG_TOTEM_USB_BATTERY_HEARTBEAT_SEC > 0
static void heartbeat_handler(struct k_work *work)
{
    refresh_all(K_NO_WAIT);
    k_work_schedule_for_queue(zmk_workqueue_lowprio_work_q(), k_work_delayable_from_work(work),
                              K_SECONDS(CONFIG_TOTEM_USB_BATTERY_HEARTBEAT_SEC));
}
K_WORK_DELAYABLE_DEFINE(heartbeat_work, heartbeat_handler);
#endif

static int battery_listener(const zmk_event_t *eh)
{
    const struct zmk_peripheral_battery_state_changed *event =
        as_zmk_peripheral_battery_state_changed(eh);
    if (event && event->source < ARRAY_SIZE(state.halves) && event->state_of_charge <= 100) {
        uint8_t side = side_for_slot(event->source);
        uint8_t mask = DIAGNOSTIC_MASK;
        k_spinlock_key_t key = k_spin_lock(&state_lock);
        /* ZMK uses zero for both an actual reading and a disconnect. */
        state.halves[side].ambiguous_zero = event->state_of_charge == 0;
        state.halves[side].sample_usable =
            state.halves[side].connection && !state.halves[side].ambiguous_zero;
        if (!state.halves[side].ambiguous_zero) {
            state.halves[side].cached = event->state_of_charge;
            mask |= BIT(side);
        }
        mark_pending_locked(mask);
        k_spin_unlock(&state_lock, key);
        schedule_push(K_NO_WAIT);
    } else if (as_zmk_usb_conn_state_changed(eh)) {
        /* The ZMK event alone does not distinguish suspend from active HID. */
        refresh_all(K_MSEC(500));
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(totem_usb_battery, battery_listener);
ZMK_SUBSCRIPTION(totem_usb_battery, zmk_peripheral_battery_state_changed);
ZMK_SUBSCRIPTION(totem_usb_battery, zmk_usb_conn_state_changed);

static const struct hid_ops battery_ops = {
    .get_report = battery_get_report,
};

static int battery_hid_init(void)
{
    battery_hid = device_get_binding("HID_1");
    if (!battery_hid) {
        LOG_ERR("HID_1 unavailable");
        return -ENODEV;
    }

    usb_hid_register_device(battery_hid, report_descriptor, sizeof(report_descriptor), &battery_ops);
    int err = usb_hid_init(battery_hid);
    if (err) {
        LOG_ERR("HID_1 initialization failed: %d", err);
        return err;
    }
    atomic_set(&initialized, 1);
    refresh_all(K_MSEC(500));
#if CONFIG_TOTEM_USB_BATTERY_HEARTBEAT_SEC > 0
    k_work_schedule_for_queue(zmk_workqueue_lowprio_work_q(), &heartbeat_work,
                              K_SECONDS(CONFIG_TOTEM_USB_BATTERY_HEARTBEAT_SEC));
#endif
    return 0;
}

SYS_INIT(battery_hid_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
