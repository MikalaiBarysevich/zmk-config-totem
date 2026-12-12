#include <errno.h>

#include <zephyr/bluetooth/att.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

#include "split_sleep.h"

#define NOTICE_TIMEOUT_MS 750
#define DISCONNECT_TIMEOUT_MS 250

enum sleep_phase {
    SLEEP_START,
    SLEEP_DISCOVER,
    SLEEP_WRITE,
    SLEEP_DISCONNECT,
};

static enum sleep_phase phase;
static struct bt_conn *sleep_conn;
static uint32_t started;

/* Only the activity worker starts requests. The BT RX callback publishes each
 * result, and the worker never reuses pending params, even after a timeout.
 */
static atomic_t att_result;
static struct bt_gatt_discover_params discover;
static struct bt_gatt_write_params write;
static const struct bt_uuid_128 notice_uuid = BT_UUID_INIT_128(TOTEM_SLEEP_NOTICE_UUID);
static const uint8_t notice = TOTEM_SLEEP_NOTICE_V1;

static uint8_t discovered(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                          struct bt_gatt_discover_params *params)
{
    ARG_UNUSED(conn);
    ARG_UNUSED(params);
    atomic_set(&att_result, attr ? bt_gatt_attr_value_handle(attr) : -ENOENT);
    return BT_GATT_ITER_STOP;
}

static void acknowledged(struct bt_conn *conn, uint8_t err, struct bt_gatt_write_params *params)
{
    ARG_UNUSED(conn);
    ARG_UNUSED(params);
    atomic_set(&att_result, err ? -EIO : 0);
}

static void find_split_connection(struct bt_conn *conn, void *data)
{
    struct bt_conn **result = data;
    struct bt_conn_info info;
    if (!*result && bt_conn_get_info(conn, &info) == 0 &&
        info.role == BT_CONN_ROLE_PERIPHERAL && info.state == BT_CONN_STATE_CONNECTED &&
        bt_conn_get_security(conn) >= BT_SECURITY_L2) {
        *result = bt_conn_ref(conn);
    }
}

void totem_split_sleep_cancel(void)
{
    if (sleep_conn) {
        bt_conn_unref(sleep_conn);
        sleep_conn = NULL;
    }
    phase = SLEEP_START;
}

bool totem_split_sleep_ready(void)
{
    struct bt_conn_info info;
    atomic_val_t result = atomic_get(&att_result);
    uint32_t now = k_uptime_get_32();

    switch (phase) {
    case SLEEP_START:
        if (result == -EINPROGRESS) {
            break; /* An older cancelled attempt still owns the ATT params. */
        }
        bt_conn_foreach(BT_CONN_TYPE_LE, find_split_connection, &sleep_conn);
        if (!sleep_conn) {
            break;
        }
        discover = (struct bt_gatt_discover_params){
            .uuid = &notice_uuid.uuid,
            .func = discovered,
            .start_handle = BT_ATT_FIRST_ATTRIBUTE_HANDLE,
            .end_handle = BT_ATT_LAST_ATTRIBUTE_HANDLE,
            .type = BT_GATT_DISCOVER_CHARACTERISTIC,
        };
        atomic_set(&att_result, -EINPROGRESS);
        if (bt_gatt_discover(sleep_conn, &discover)) {
            atomic_set(&att_result, -EIO);
            break;
        }
        phase = SLEEP_DISCOVER;
        started = now;
        return false;
    case SLEEP_DISCOVER:
        if (now - started >= NOTICE_TIMEOUT_MS) {
            break;
        }
        if (result == -EINPROGRESS) {
            return false;
        }
        if (result <= 0) {
            break;
        }
        write = (struct bt_gatt_write_params){
            .func = acknowledged,
            .handle = result,
            .data = &notice,
            .length = sizeof(notice),
        };
        atomic_set(&att_result, -EINPROGRESS);
        if (bt_gatt_write(sleep_conn, &write)) {
            atomic_set(&att_result, -EIO);
            break;
        }
        phase = SLEEP_WRITE;
        return false;
    case SLEEP_WRITE:
        if (now - started >= NOTICE_TIMEOUT_MS) {
            break;
        }
        if (result == -EINPROGRESS) {
            return false;
        }
        /* A link timeout after a notice is still not an announced sleep.
         * The dongle must receive this explicit remote-power-off reason too.
         */
        if (result || bt_conn_disconnect(sleep_conn, BT_HCI_ERR_REMOTE_POWER_OFF)) {
            break;
        }
        phase = SLEEP_DISCONNECT;
        started = now;
        return false;
    case SLEEP_DISCONNECT:
        if (now - started < DISCONNECT_TIMEOUT_MS && bt_conn_get_info(sleep_conn, &info) == 0 &&
            info.state != BT_CONN_STATE_DISCONNECTED) {
            return false;
        }
        break;
    }

    /* A missing peer, unsupported firmware or lost reply cannot prevent sleep. */
    totem_split_sleep_cancel();
    return true;
}
