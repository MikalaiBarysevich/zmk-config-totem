#ifndef TOTEM_SPLIT_SLEEP_H
#define TOTEM_SPLIT_SLEEP_H

#include <stdbool.h>
#include <zephyr/bluetooth/uuid.h>

#define TOTEM_SLEEP_SERVICE_UUID BT_UUID_128_ENCODE(0xb0679a61, 0x7185, 0x4246, 0xb278, 0xa1840d6dfb36)
#define TOTEM_SLEEP_NOTICE_UUID BT_UUID_128_ENCODE(0xb0679a62, 0x7185, 0x4246, 0xb278, 0xa1840d6dfb36)
#define TOTEM_SLEEP_NOTICE_V1 1
#define TOTEM_SLEEP_NOTICE_LIFETIME_MS 2000

/* Called only from the peripheral's activity workqueue, before device suspend. */
bool totem_split_sleep_ready(void);
void totem_split_sleep_cancel(void);

#endif
