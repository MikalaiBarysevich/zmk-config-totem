# USB-канал заряда половин TOTEM: технический проект

После миграции на Zephyr 4.1 плата — `xiao_ble//zmk`, точные версии
зафиксированы в [config/west.yml](../config/west.yml). Ссылки на v0.3.0
ниже описывают исходную реализацию. Формат USB-отчётов v2 сохранён.

## Расширение: объявленный сон (протокол v2)

Две цели `*-periph-genuine` из `build.yaml` включают `TOTEM_SPLIT_SLEEP_NOTICE`.
Небольшой патч [`split-sleep-activity.patch`](../zephyr/split-sleep-activity.patch)
применяется к копии `activity.c` в каталоге сборки, не меняя checkout ZMK.
Таймер штатного сна остаётся 15 минут. Перед приостановкой устройств
[`split_sleep.c`](../zephyr/src/split_sleep.c) ищет характеристику на
зашифрованной split-связи и отправляет GATT Write Request. Успешный Write
Response подтверждает, что донгл принял уведомление. Половина затем закрывает
BLE-связь с причиной `REMOTE_POWER_OFF`. Если уведомление не поддерживается,
теряется, не подтверждается в течение 750 мс или разрыв задерживается дольше
250 мс после запроса, ZMK всё равно выполняет обычный глубокий сон.
Обработчик не ждёт ответа синхронно: условие сна проверяется снова между шагами.

Донгл считает сон объявленным, только если на **том же соединении** получены
уведомление и штатный разрыв с `REMOTE_POWER_OFF` в течение двух секунд.
Обычный таймаут BLE и выключение без уведомления не считаются сном.
Отметка снимается при новом соединении. Это подтверждает объявленный переход,
но донгл не измеряет физическое состояние половины после разрыва.

В USB Input Report 3 версия становится `2`, а длина — 8 байт. Первые семь
байтов сохраняют назначение полей v1. Байт 7: биты 0/1 — левая/правая половина
подключена; биты 2/3 — объявленный сон левой/правой половины; биты 4–7
зарезервированы. Отчёты 1 и 2 остаются двухбайтовыми. Waybar читает v1 и v2,
показывает `󰒲` только для объявленного сна в USB-режиме, `~процент` при
неактуальном кэше и `?`, когда значения ещё нет.

Для ввода в эксплуатацию обновить донгл и обе половины, сохранив спаривание.
Контрольные сценарии: штатный сон после 15 минут → `󰒲`; выключение половины
тумблером → `~процент`; пробуждение → значок исчезает. При несовпадении версий
половина и донгл сохраняют старое поведение клавиатуры, но сон не подтверждается.

Ниже — исходный проект v1. Его C/Python-эскизы и побайтовые примеры описывают
первый релиз; спецификация расширения v2 приведена выше.

## 1. Решение и границы проверки

**Рекомендация:** собственный `zephyr/src/usb_battery_hid.c` в существующем
локальном Zephyr-модуле. Донгл получает заряд половин через штатные события ZMK
и предоставляет его отдельным USB HID-интерфейсом `HID_1`. Клавиатурный `HID_0`
и существующий транспорт ZMK Studio не модифицируются.

- База: ZMK `v0.3.0`, зависимость Zephyr `v3.5.0+zmk-fixes` из `app/west.yml`.
- Устройства: USB-донгл `totem_dongle` и две BLE-периферии `totem_left/right`,
  платы `seeeduino_xiao_ble`.
- Хост: `7.3.8-1-cachyos`, UPower `1.91.5`. Проверялись исходники upstream Linux
  с тегами `v7.0`, `v7.1`, `v7.2`, `v7.3`, а не исходники сборки CachyOS.
- Реализация: [`zephyr/src/usb_battery_hid.c`](../zephyr/src/usb_battery_hid.c).
  Локально собраны четыре цели из `build.yaml`; USB, UPower, сон и реконнект
  ещё не проверены на прошитом донгле. C-эскиз ниже поясняет устройство модуля;
  актуальный код находится в исходнике.
- Модуль включён только в конфиге донгла. Конфиги половин, overlay, `west.yml`,
  `build.yaml` и CI сохраняются.

Целевой результат на Linux — две батареи в `power_supply` и, если поддерживается
пользовательской частью, в UPower. **Автоматическое отображение в DE не
гарантируется.** Резервный путь — явный `GET_REPORT` через `hidraw`, без
необходимости держать демон запущенным. Автообновление собственного виджета,
разумеется, потребует его периодического запуска или фонового процесса.

## 2. Готовые решения и выбор

| Решение | Что использовать как образец | Почему не брать целиком |
| --- | --- | --- |
| [ZMK PR #2938](https://github.com/zmkfirmware/zmk/pull/2938) | HID Battery System и интеграция батарей | Большой бэкпорт ради небольшого USB-канала; собственный форк ZMK |
| [zampierilucas/zmk, individual-hid-battery-reporting-v2](https://github.com/zampierilucas/zmk/tree/feat/individual-hid-battery-reporting-v2), `d57e61907e37ba7b0bcf4a21ee2db12c12edd3b2` | Отдельные интерфейсы, vendor-обёртка `0xFF00:0x14`, пустая physical collection для Linux | Исследованная ревизия использует более новую базу ZMK/Zephyr; нужна миграция и повторная проверка энергопотребления |
| [xythobuz/glove80-dongle](https://github.com/xythobuz/glove80-dongle) | Практический пример донгла и индивидуальных батарей | Другая клавиатура и набор зависимостей, не готовая замена TOTEM-конфига |
| [undergroundpost/kibodo-firmware](https://github.com/undergroundpost/kibodo-firmware), `d5da90ba3b549e88cf89c038a254bc6cd6cd7bcc` | Регистрация `HID_1` из модуля | Vendor-протокол и дополнительные метаданные периферии; полный вариант затрагивает половины и требует своего клиента |
| [zzeneg/zmk-raw-hid](https://github.com/zzeneg/zmk-raw-hid), `6a37765dfab6197292e7a9f47305dcf87386d56a` | Изоляция raw HID от клавиатуры | Не даёт системных батарей сам по себе; лишняя зависимость для этого проекта |

Локального модуля достаточно: ZMK уже предоставляет события заряда, USB API и
низкоприоритетную очередь. Нет причины одновременно менять аппаратную модель,
имена плат и поведение PM/QSPI. `regout0.c` на настоящих XIAO уже отключён
параметрами `build.yaml`; его наличие не означает, что он активен.

Это не утверждение, что новые версии ZMK плохи: миграция — отдельная задача,
не обязательное условие передачи двух процентов по USB.

## 3. Данные и честная семантика состояний

### 3.1. Источник

В `config/totem_dongle.conf` уже включено:

```ini
CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_FETCHING=y
CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_PROXY=y
CONFIG_HID_INTERRUPT_EP_MPS=64
```

Fetching делает первоначальный GATT Read BAS и подписывается на уведомления.
Периферия измеряет заряд с интервалом `CONFIG_ZMK_BATTERY_REPORT_INTERVAL=300`
секунд в ACTIVE; уведомление зависит от изменения значения. В IDLE/SLEEP таймер
останавливается. Heartbeat USB читает только RAM донгла и не опрашивает половины.
Дополнительный BLE-трафик этим проектом не вводится; численный ток без измерений
не обещаем.

```text
Половины: ADC → BAS (Read/Notify)
    → донгл: split/bluetooth/central.c → очередь периферийных событий
    → split/central.c → zmk_peripheral_battery_state_changed(source, SoC)
    → локальное состояние под spinlock
    → HID_1: GET_REPORT по EP0 и попытки push по отдельному Interrupt IN
    → Linux power_supply / UPower либо явный hidraw-ридер
```

Индекс `source` — слот, а не аппаратный признак Left/Right. Сохранённые адреса
периферии удерживают соответствие после реконнекта. При первоначальном
спаривании нужно проверить стороны отдельно. Если они перепутаны, применяется
`CONFIG_TOTEM_USB_BATTERY_SWAP_HALVES`; порядок обычного пробуждения не должен
менять подписи.

### 3.2. Ноль не является достоверным признаком отключения

В ZMK `v0.3.0` функция `split_central_disconnected()` посылает батарейное
событие `.level = 0`. Событие с реальным измерением `0%` имеет такой же вид.
По `zmk_peripheral_battery_state_changed` эти случаи **неразличимы**.
Более того, постановка синтетического события в очередь через
`k_msgq_put(..., K_NO_WAIT)` может не удаться при переполнении.

Поэтому модуль не обещает точный статус BLE, сна, выключателя или зарядки:

| Полученное событие | Кэш | Текущая выборка | Диагностика |
| --- | --- | --- | --- |
| До первого измерения | `0xFF` | `0xFF` | Нет данных |
| `1..100` | Сохранить значение | То же значение | Выборка пригодна, связь независимо не проверена |
| `0` | Сохранить прежнее значение, если было | `0xFF` | Неоднозначный ноль: отключение **или** реальные 0% |
| `>100` | Не изменять | Не изменять | Некорректное событие игнорируется |

Следствия:

- Стандартный HID-канал после неоднозначного нуля отдаёт последний ненулевой
  заряд, а не ложные 0%. Это намеренно **кэшированная**, потенциально устаревшая
  величина. Кэш сохраняется при сне половины, но не при перезапуске донгла.
- Настоящие `0%` в этом варианте также не экспортируются. Нельзя обосновывать
  это предположением, что половина «всё равно сейчас выключится».
- Биты пригодности выборки не называются `connected`; ридер не пишет
  `sleeping` или `active` на основании одного батарейного события.
- Кэш не имеет срока годности: BAS может не присылать неизменившийся уровень.
  Вывод «батарея свежая» по одному USB heartbeat недопустим.
- Для точного различения нужен отдельный тип события состояния периферии
  или изменение ZMK. Приватный `peripheral_slot_index_for_conn()` и зависимость
  от порядка `bt_conn_cb` здесь не используются.

### 3.3. Собственная батарея донгла и зарядка

Модуль подписан **только** на `zmk_peripheral_battery_state_changed`.
`zmk_battery_state_of_charge()` донгла не читается. Поэтому его ADC/`vbatt`
не создаёт третью батарею в новом USB-интерфейсе.

Удалять `vbatt` и `chosen/zmk,battery` не нужно: `battery.c` при отсутствии
chosen переходит к deprecated-поиску `device_get_binding("BATTERY")` и может
вернуть `-ENODEV`. Отдельное отключение измерений донгла вне этого проекта.
BLE BAS proxy можно оставить как есть; это не часть нового USB-протокола.

Половины ZMK v0.3.0 передают уровень BAS `0x2A19`, но не достоверный статус
зарядного чипа. Поле HID Charging **не объявляется**. Если Linux всё же
показывает `Discharging`, это значение по умолчанию в hid-input, не измерение.

## 4. Протокол HID_1

### 4.1. Отчёты

Предыдущий черновик с ID `0x90..0x92` не был внедрён. В исправленном проекте
используются непрерывные ID `1..3`, локальные для `HID_1`. Совпадение с ID
клавиатуры на **другом** интерфейсе допустимо.

| ID | Назначение | Все байты на USB, включая ID | Размер |
| --- | --- | --- | --- |
| `0x01` | Левая батарея | `[0x01, left_cached]` | 2 |
| `0x02` | Правая батарея | `[0x02, right_cached]` | 2 |
| `0x03` | TOTEM diagnostics v1 | `[0x03, 1, flags, left_sample, right_sample, left_cached, right_cached]` | 7 |

Стандартные отчёты содержат `1..100`. Пока кэш неизвестен, они не пушатся,
а GET_REPORT возвращает ошибку, приводящую к control STALL; неизвестность не
кодируется фиктивными `0%` или `100%`. Реакция UPower на это проверяется тестом.
В диагностическом отчёте неизвестная выборка/кэш кодируется `0xFF`.

Биты `flags`:

| Бит | Значение |
| --- | --- |
| 0 / 1 | Для Left / Right последним принятым корректным событием было `1..100` |
| 2 / 3 | Для Left / Right существует ненулевой кэш |
| 4 / 5 | Для Left / Right последним корректным событием был неоднозначный `0` |
| 6 | Зарезервирован, всегда 0 |
| 7 | Включена перестановка слотов |

### 4.2. Linux: что действительно подтверждено

- В upstream `v7.1` есть несколько `hid_battery`, разделённых Report ID;
  в проверенном `v7.0` ещё одна батарея на HID-устройство. Для старого ядра
  обе стороны доступны через diagnostic GET_REPORT, но две нативные батареи
  на одном интерфейсе не обещаются.
- В `v7.1` и `v7.2` запрос capacity читает **`buf[1]`**. В `v7.3` учитывается
  `report_offset`. Поэтому SoC в новом протоколе всегда первым байтом после ID.
- Разбор батарей требует `hidinput_connect()`. Для прохождения его проверки
  `IS_INPUT_APPLICATION()` в descriptor оставлена пустая Generic Desktop
  physical collection, как в исследованном zamp-подходе. Данных клавиатуры,
  dummy key и `KEY_UNKNOWN` нет.
- Батареи создаются до удаления непополненного input-устройства.
  В `v7.3` `present` по умолчанию **true**; false используется для dynamic
  quirk, а не потому, что отсутствует фиктивная клавиша.
- Для обычного `hid-generic` у этого descriptor нет полей, наполняющих
  input-устройство: SoC обрабатывается отдельно как EV_PWR, а страницу
  `0xFF00` generic mapping игнорирует как `HID_UP_MSVENDOR`. После удаления
  пустых input-устройств `hidinput_connect()` возвращает ошибку, но уже
  созданные devm-батареи остаются. `HID_CLAIMED_INPUT` не устанавливается,
  и `hid-core` не вызывает для push-отчётов `hidinput_hid_event()`.
  Поэтому **для этого descriptor нативный путь рассчитан на GET_REPORT**,
  а не на уведомления capacity по Interrupt IN.
- Регистрация input-устройства сама по себе не равна его открытию.
  Interrupt IN зависит от открытия транспорта (`usbhid_open()`), например
  hidraw-клиентом, и от quirks. **Появление power_supply не гарантирует push.**
  Даже наличие `HID_CLAIMED_INPUT` не было бы достаточной гарантией.
  И наоборот: открытие hidraw запускает транспорт, но само по себе **не**
  устанавливает `HID_CLAIMED_INPUT`; ридер не «чинит» нативные уведомления.
- В выбранном варианте чтение capacity делает GET_REPORT; фактическая частота
  таких чтений в UPower/DE не доказана. В других вариантах descriptor после
  push ядро может предпочитать свой кэш. Проверять нужно именно выбранную
  комбинацию descriptor/ядра, а не переносить поведение чужого проекта.
- Необходим `CONFIG_HID_BATTERY_STRENGTH=y`. Видимость и автообновление
  в UPower/DE — отдельный критерий приёмки, не установленный факт.

Для нового протокола ожидаемые имена в современных upstream-ядрах:
`hid-<uniq-or-device>-battery-1` и `hid-<uniq-or-device>-battery-2`.
Конкретный префикс и отображаемое имя не зашиваются в клиент.

### 4.3. Дескриптор

Обёртка `0xFF00:0x14` заимствована из accessory-battery подхода; это не
универсальный стандарт отображения батарей на всех ОС. Поле SoC стандартное
`Battery System / Absolute State of Charge (0x85:0x65)`.

```c
#define STD_BATTERY_DESC(id)                         \
    0x06, 0x00, 0xFF, /* Vendor page 0xFF00 */      \
    0x09, 0x14,       /* Accessory battery */       \
    0xA1, 0x01,       /* Application */             \
    0x85, (id),       /* Report ID */               \
    0x05, 0x01,       /* Generic Desktop */         \
    0x09, 0x00,       /* Undefined (no key data) */  \
    0xA1, 0x00,       /* Physical: Linux gate */    \
    0xC0,             /* End physical */            \
    0x05, 0x85,       /* Battery System */          \
    0x09, 0x65,       /* Absolute State of Charge */\
    0x15, 0x00, 0x25, 0x64, /* Logical 0..100 */    \
    0x35, 0x00, 0x45, 0x64, /* Physical 0..100 */   \
    0x75, 0x08, 0x95, 0x01, /* 8 bits x 1 */       \
    0x81, 0x02,       /* Input: Data, Var, Abs */   \
    0xC0              /* End application */

static const uint8_t report_desc[] = {
    STD_BATTERY_DESC(1),
    STD_BATTERY_DESC(2),
    0x06, 0x00, 0xFF, 0x09, 0x01, 0xA1, 0x01,
    0x85, 0x03, 0x09, 0x02,
    0x15, 0x00, 0x26, 0xFF, 0x00,
    0x35, 0x00, 0x46, 0xFF, 0x00,
    0x75, 0x08, 0x95, 0x06, 0x81, 0x02, 0xC0,
};
```

## 5. Интеграция в сборку

Задействованы четыре файла прошивки:

| Файл | Изменение |
| --- | --- |
| `zephyr/Kconfig` | Опция модуля, swap и heartbeat |
| `zephyr/CMakeLists.txt` | Подключить C-файл и ZMK include |
| `zephyr/src/usb_battery_hid.c` | Новый модуль |
| `config/totem_dongle.conf` | Включить модуль, два HID и три idle-report slots |

**Overlay не меняется.** `USB_HID_DEVICE_COUNT` задаётся явно в dongle-конфиге,
а не дополнительным default с зависимостью от порядка разбора Kconfig.

Добавление к `zephyr/Kconfig`:

```kconfig
config TOTEM_USB_BATTERY_HID
    bool "TOTEM split battery USB HID interface"
    depends on ZMK_SPLIT && ZMK_SPLIT_ROLE_CENTRAL && ZMK_USB
    depends on ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_FETCHING
    select ZMK_LOW_PRIORITY_WORK_QUEUE
    default n

if TOTEM_USB_BATTERY_HID

config TOTEM_USB_BATTERY_SWAP_HALVES
    bool "Swap peripheral slots for Left/Right"
    default n

config TOTEM_USB_BATTERY_HEARTBEAT_SEC
    int "USB-only battery heartbeat (0 disables)"
    range 0 3600
    default 60

endif
```

Планируемое содержимое `zephyr/CMakeLists.txt`:

```cmake
if(CONFIG_TOTEM_REGOUT0_3V3 OR CONFIG_TOTEM_QSPI_OFF OR CONFIG_TOTEM_USB_BATTERY_HID)
  zephyr_library()
endif()

if(CONFIG_TOTEM_REGOUT0_3V3)
  zephyr_library_sources(src/regout0.c)
endif()

if(CONFIG_TOTEM_QSPI_OFF)
  zephyr_library_sources(src/qspi_off.c)
endif()

if(CONFIG_TOTEM_USB_BATTERY_HID)
  zephyr_library_sources(src/usb_battery_hid.c)
  zephyr_library_include_directories(${APPLICATION_SOURCE_DIR}/include)
endif()
```

Добавление к `config/totem_dongle.conf`:

```ini
CONFIG_TOTEM_USB_BATTERY_HID=y
CONFIG_USB_HID_DEVICE_COUNT=2
CONFIG_USB_HID_REPORTS=3
```

`CONFIG_USB_HID_REPORTS` в Zephyr 3.5 индексирует Idle по `report_id - 1`,
не умея компактно обслуживать разреженные ID. `1..3` решают это без массива
на 146 элементов. Настройка общая для HID-инстансов; текущие ID `HID_0`
также укладываются в `1..3`. Реализация периодического HID Idle не заявляется:
heartbeat модуля — отдельный механизм. SET/GET_IDLE нужно проверить на хосте.

## 6. Исправленный C-эскиз

Это остальная часть C-файла; `report_desc` из §4.3 вставляется после include.
Эскиз намеренно привязан к поведению `usb_dc_nrfx.c` выбранной версии Zephyr.
При переносе на другой USB-драйвер модель владения TX-буферами проверяется заново.

### 6.1. Состояние, снимки и GET_REPORT

```c
#include <errno.h>
#include <stdint.h>
#include <zephyr/device.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>
#include <zephyr/usb/usb_device.h>
#include <zephyr/usb/class/usb_hid.h>
#include <zmk/event_manager.h>
#include <zmk/events/battery_state_changed.h>
#include <zmk/events/usb_conn_state_changed.h>
#include <zmk/usb.h>
#include <zmk/workqueue.h>

/* Insert report_desc and STD_BATTERY_DESC from section 4.3 here. */

#define UNKNOWN 0xFF
#define ALL_REPORTS 0x07

BUILD_ASSERT(CONFIG_ZMK_SPLIT_BLE_CENTRAL_PERIPHERALS == 2);
BUILD_ASSERT(CONFIG_USB_HID_DEVICE_COUNT == 2);
BUILD_ASSERT(CONFIG_USB_HID_REPORTS >= 3);
BUILD_ASSERT(CONFIG_HID_INTERRUPT_EP_MPS >= 7);
BUILD_ASSERT(CONFIG_APPLICATION_INIT_PRIORITY < CONFIG_ZMK_USB_INIT_PRIORITY);

static const struct device *battery_hid;
static atomic_t initialized;
static struct k_spinlock state_lock;
static struct {
    uint8_t cached[2]; /* Side order, not slot order */
    bool usable[2];
    bool zero_ambiguous[2];
    uint32_t generation[3];
    uint8_t pending;
} state = { .cached = { UNKNOWN, UNKNOWN } };

/* USB control context is the only writer of this buffer. */
static uint8_t control_reply[8] __aligned(4);
/* Only push_work writes these; last accepted slot remains immutable. */
static uint8_t tx[2][8] __aligned(4);
static uint8_t staging;
static uint8_t next_report;

/* All helpers with _locked suffix require state_lock. */
static void mark_locked(uint8_t mask)
{
    state.pending |= mask;
    for (int i = 0; i < 3; i++) {
        if (mask & BIT(i)) {
            state.generation[i]++;
        }
    }
}

static int encode_locked(uint8_t id, uint8_t *out)
{
    if (id < 1 || id > 3) {
        return -EINVAL;
    }
    out[0] = id;
    if (id <= 2) {
        if (state.cached[id - 1] == UNKNOWN) {
            return -ENODATA;
        }
        out[1] = state.cached[id - 1];
        return 2;
    }

    uint8_t flags = IS_ENABLED(CONFIG_TOTEM_USB_BATTERY_SWAP_HALVES) ? BIT(7) : 0;
    for (int side = 0; side < 2; side++) {
        if (state.usable[side]) {
            flags |= BIT(side);
        }
        if (state.cached[side] != UNKNOWN) {
            flags |= BIT(side + 2);
        }
        if (state.zero_ambiguous[side]) {
            flags |= BIT(side + 4);
        }
        out[3 + side] = state.usable[side] ? state.cached[side] : UNKNOWN;
        out[5 + side] = state.cached[side];
    }
    out[1] = 1; /* Protocol version */
    out[2] = flags;
    return 7;
}

static int get_report(const struct device *dev, struct usb_setup_packet *setup,
                      int32_t *len, uint8_t **data)
{
    ARG_UNUSED(dev);
    if ((setup->wValue & 0xFF00) != 0x0100) { /* Input report only */
        return -ENOTSUP;
    }
    k_spinlock_key_t key = k_spin_lock(&state_lock);
    int size = encode_locked(setup->wValue & 0xFF, control_reply);
    k_spin_unlock(&state_lock, key);
    if (size < 0) {
        return size;
    }
    *data = control_reply;
    *len = MIN(size, setup->wLength);
    return 0;
}
```

Spinlock удерживается только на короткое копирование нескольких полей;
никаких USB-вызовов или ожиданий под ним нет. GET_REPORT использует отдельный
статический ответ, который не меняют ни события, ни push-воркер. EP0 сериализует
control requests; при новом SETUP предыдущий transfer должен завершиться или
быть отменён стеком. Сценарий с прерванным control request входит в тест-план.

### 6.2. Неблокирующая отправка без семафора

`hid_int_ep_write()` вызывает `usb_write()` → `usb_dc_ep_write()`.
В проверенном nRF-драйвере:

1. `write_in_progress` запрещает вторую отправку (`-EAGAIN`).
2. При успешной отправке драйвер передаёт **указатель** в
   `nrfx_usbd_ep_transfer()`, а не копирует пакет. Буфер должен жить дальше.
3. Завершение передачи освобождает busy; reset/disable отменяют передачу и
   сбрасывают состояние endpoint.

Отсюда безопасная схема для **единственного писателя**:
заполнять только staging-слот; переключать его только после успешного write.
Последний принятый драйвером слот не трогать. Если новая отправка принята,
предыдущая уже не занята или отменена драйвером, и её слот можно использовать
следующим. При ошибке staging не переключается. Это устраняет зависимость от
потерянного `int_in_ready` при reset и не требует искусственно выдавать семафор.

```c
static void push_handler(struct k_work *work);
static void heartbeat_handler(struct k_work *work);
K_WORK_DELAYABLE_DEFINE(push_work, push_handler);
K_WORK_DELAYABLE_DEFINE(heartbeat_work, heartbeat_handler);

static void kick(k_timeout_t delay)
{
    if (atomic_get(&initialized)) {
        k_work_reschedule_for_queue(zmk_workqueue_lowprio_work_q(), &push_work, delay);
    }
}

static bool usb_sendable(void)
{
    if (!zmk_usb_is_hid_ready()) {
        return false;
    }
    switch (zmk_usb_get_status()) {
    case USB_DC_CONFIGURED:
    case USB_DC_RESUME:
    case USB_DC_CLEAR_HALT:
        return true;
    default: /* Includes SUSPEND, RESET, DISCONNECTED, ERROR */
        return false;
    }
}

static void push_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    if (!usb_sendable()) {
        return; /* Keep pending; next USB event/heartbeat retries. */
    }

    int selected = -1;
    int size = 0;
    uint32_t generation = 0;
    k_spinlock_key_t key = k_spin_lock(&state_lock);
    for (int n = 0; n < 3; n++) {
        uint8_t i = (next_report + n) % 3;
        if (!(state.pending & BIT(i))) {
            continue;
        }
        size = encode_locked(i + 1, tx[staging]);
        if (size < 0) { /* Unknown standard report: never send fake zero. */
            state.pending &= ~BIT(i);
            continue;
        }
        selected = i;
        generation = state.generation[i];
        next_report = (i + 1) % 3;
        break;
    }
    k_spin_unlock(&state_lock, key);
    if (selected < 0) {
        return;
    }

    int err = hid_int_ep_write(battery_hid, tx[staging], size, NULL);
    if (!err) {
        staging ^= 1;
        key = k_spin_lock(&state_lock);
        if (generation == state.generation[selected]) {
            state.pending &= ~BIT(selected);
        }
        k_spin_unlock(&state_lock, key);
    }
    /* Any error retains pending and the current staging slot. */
    key = k_spin_lock(&state_lock);
    bool more = state.pending != 0;
    k_spin_unlock(&state_lock, key);
    if (more) {
        kick(err ? K_SECONDS(1) : K_MSEC(10));
    }
}

static void heartbeat_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    k_spinlock_key_t key = k_spin_lock(&state_lock);
    mark_locked(ALL_REPORTS);
    k_spin_unlock(&state_lock, key);
    kick(K_NO_WAIT);
#if CONFIG_TOTEM_USB_BATTERY_HEARTBEAT_SEC > 0
    k_work_reschedule_for_queue(zmk_workqueue_lowprio_work_q(), &heartbeat_work,
        K_SECONDS(CONFIG_TOTEM_USB_BATTERY_HEARTBEAT_SEC));
#endif
}
```

Успешный write означает принятие драйвером, **не подтверждение доставки хосту**.
При reset последняя принятая передача может быть потеряна; повторная синхронизация
по USB-событию/heartbeat восстанавливает актуальный снимок. Отключение heartbeat
убирает периодическую страховку. История всех измерений не сохраняется —
несколько обновлений объединяются в последнее состояние.

При отсутствии Interrupt IN polling первый пакет может остаться в endpoint,
а следующие попытки будут возвращать busy. Без новых внешних событий повторы
ограничены одним за секунду; нет `k_sem_take(100 ms)` или цикла ожидания.
GET_REPORT через EP0 остаётся
независимым. Внутренние retries `usb_write()` и журнал busy тоже надо оценить
на железе; общий low-priority worker не должен постоянно тратить на них время.
Этот push обеспечивает поток для открытого hidraw-клиента, но не заменяет
GET_REPORT-путь нативных батарей выбранного descriptor (§4.2).

### 6.3. События и инициализация

```c
static int battery_listener(const zmk_event_t *eh)
{
    const struct zmk_peripheral_battery_state_changed *ev =
        as_zmk_peripheral_battery_state_changed(eh);
    if (ev) {
        if (ev->source >= 2 || ev->state_of_charge > 100) {
            return ZMK_EV_EVENT_BUBBLE;
        }
        uint8_t side = ev->source ^
            (IS_ENABLED(CONFIG_TOTEM_USB_BATTERY_SWAP_HALVES) ? 1 : 0);
        k_spinlock_key_t key = k_spin_lock(&state_lock);
        if (ev->state_of_charge == 0) {
            state.usable[side] = false;
            state.zero_ambiguous[side] = true;
            mark_locked(BIT(2));
        } else {
            state.cached[side] = ev->state_of_charge;
            state.usable[side] = true;
            state.zero_ambiguous[side] = false;
            mark_locked(BIT(side) | BIT(2));
        }
        k_spin_unlock(&state_lock, key);
        kick(K_NO_WAIT);
        return ZMK_EV_EVENT_BUBBLE;
    }

    if (as_zmk_usb_conn_state_changed(eh)) {
        /* This event's HID state includes SUSPEND: it is NOT a reset signal. */
        k_spinlock_key_t key = k_spin_lock(&state_lock);
        mark_locked(ALL_REPORTS);
        k_spin_unlock(&state_lock, key);
        kick(K_MSEC(500)); /* Worker checks actual USB status before write. */
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(totem_usb_battery, battery_listener);
ZMK_SUBSCRIPTION(totem_usb_battery, zmk_peripheral_battery_state_changed);
ZMK_SUBSCRIPTION(totem_usb_battery, zmk_usb_conn_state_changed);

static const struct hid_ops battery_ops = {
    .get_report = get_report,
    /* No int_in_ready semaphore; the nRF driver is the busy authority. */
};

static int battery_hid_init(void)
{
    battery_hid = device_get_binding("HID_1");
    if (!battery_hid || !device_is_ready(battery_hid)) {
        return -ENODEV;
    }
    usb_hid_register_device(battery_hid, report_desc, sizeof(report_desc), &battery_ops);
    int err = usb_hid_init(battery_hid);
    if (err) {
        return err;
    }
    atomic_set(&initialized, 1);
    k_spinlock_key_t key = k_spin_lock(&state_lock);
    mark_locked(ALL_REPORTS);
    k_spin_unlock(&state_lock, key);
    kick(K_MSEC(500));
#if CONFIG_TOTEM_USB_BATTERY_HEARTBEAT_SEC > 0
    k_work_reschedule_for_queue(zmk_workqueue_lowprio_work_q(), &heartbeat_work,
        K_SECONDS(CONFIG_TOTEM_USB_BATTERY_HEARTBEAT_SEC));
#endif
    return 0;
}

SYS_INIT(battery_hid_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
```

`HID_1` создаётся на `POST_KERNEL`; low-priority queue тоже запускается на
`POST_KERNEL`. Инициализация модуля на APPLICATION priority 90 предшествует
ZMK `usb_enable()` на 94. Штатный `HID_0` инициализируется на 95 — его порядок
не меняем и не объявляем доказательством отсутствия гонок всей USB-энумерации.

События до окончания init могут обновить состояние, но `kick()` не запустит
отправку раньше времени. Статические work items готовы заранее.

**Ни один путь телеметрии не вызывает `usb_wakeup_request()`.** Проверка
состояния до write не атомарна относительно suspend, но второй барьер есть в
`hid_int_ep_write()`: suspended/not-configured отвергается драйверным слоем.
Это не гарантия отсутствия пробуждений от других подсистем клавиатуры.

## 7. Host side

### 7.1. Linux: проверка нативного пути

Команды для интерактивного `fish`:

```fish
uname -r
upower --version
```

Если конфигурация ядра доступна через proc:

```fish
zgrep CONFIG_HID_BATTERY_STRENGTH /proc/config.gz
```

Либо через файл установленного ядра:

```fish
grep CONFIG_HID_BATTERY_STRENGTH /boot/config-(uname -r)
```

Просмотр всех HID-батарей без ошибки glob при их отсутствии:

```fish
find /sys/class/power_supply/ -maxdepth 1 -name 'hid-*-battery*' -print
upower -e
upower -d
```

Для каждого найденного пути проверить `capacity`, `present`, `model_name`,
`scope`. `status=Discharging` не считать информацией о зарядном кабеле половины.
Две записи sysfs, две записи UPower и два корректно обновляющихся виджета —
разные уровни проверки. Не существует стандартного override
`UPOWER_BATTERY_LABEL`; подписи Left/Right задаёт клиент по ID/проверке сторон.

### 7.2. Явный GET_REPORT: минимальный Linux-ридер

Ниже Python для Linux x86_64 с обычной `_IOC`-разметкой. Зависимостей, кроме
стандартной библиотеки, нет. `HIDIOCGINPUT` действительно имеет номер `0x0A`
в `<linux/hidraw.h>`; эта часть старого черновика была правильной.
Продолжительность запроса не обещается: она зависит от USB и хоста.

Автопоиск проверяет VID/PID по умолчанию ZMK и последовательность descriptor
диагностической коллекции. VID/PID не уникальны для TOTEM. При нескольких
подходящих устройствах нужно передать конкретный `/dev/hidrawX`.

```python
#!/usr/bin/env python3
"""TOTEM battery diagnostic GET_REPORT; Linux x86_64, protocol v1."""
import fcntl
import glob
import os
import sys

SIGNATURE = bytes.fromhex("06 00 ff 09 01 a1 01 85 03 09 02")


def hidiocginput(length):
    return (3 << 30) | (length << 16) | (ord("H") << 8) | 0x0A


def find_device():
    matches = []
    for path in sorted(glob.glob("/sys/class/hidraw/hidraw*")):
        try:
            with open(path + "/device/uevent", encoding="utf-8") as file:
                values = dict(line.rstrip().split("=", 1) for line in file if "=" in line)
            parts = values.get("HID_ID", "").split(":")
            if len(parts) != 3 or tuple(int(x, 16) for x in parts) != (3, 0x1D50, 0x615E):
                continue
            with open(path + "/device/report_descriptor", "rb") as file:
                if SIGNATURE in file.read():
                    matches.append("/dev/" + os.path.basename(path))
        except OSError:
            continue
    if len(matches) != 1:
        raise RuntimeError(f"Expected one TOTEM battery HID, found {matches}; pass its path")
    return matches[0]


def describe(sample, cached, flags, side):
    usable = bool(flags & (1 << side))
    seen = bool(flags & (1 << (side + 2)))
    ambiguous = bool(flags & (1 << (side + 4)))
    if usable:
        if not seen or ambiguous or sample != cached or not 1 <= sample <= 100:
            raise ValueError("Inconsistent usable sample")
        return f"{sample}% (sample; BLE connection not independently verified)"
    if sample != 0xFF or seen != (cached != 0xFF):
        raise ValueError("Inconsistent unavailable sample")
    if cached != 0xFF and not 1 <= cached <= 100:
        raise ValueError("Invalid cached SoC")
    suffix = "zero/disconnect ambiguous" if ambiguous else "no current sample"
    return f"{cached}% cached ({suffix})" if seen else f"unknown ({suffix})"


def main():
    if len(sys.argv) > 2:
        raise SystemExit("Usage: battery_reader.py [/dev/hidrawX]")
    path = sys.argv[1] if len(sys.argv) == 2 else find_device()
    fd = os.open(path, os.O_RDWR | os.O_CLOEXEC)
    try:
        data = bytearray([3, 0, 0, 0, 0, 0, 0])
        count = fcntl.ioctl(fd, hidiocginput(len(data)), data, True)
        rid, version, flags, left, right, left_cache, right_cache = data
        if count != 7 or rid != 3 or version != 1 or flags & 0x40:
            raise ValueError(f"Unexpected TOTEM report: {data.hex()} (length {count})")
        print(f"Device: {path}; swapped={bool(flags & 0x80)}")
        print("Left: ", describe(left, left_cache, flags, 0))
        print("Right:", describe(right, right_cache, flags, 1))
    finally:
        os.close(fd)


if __name__ == "__main__":
    main()
```

Открытие hidraw может временно включить Interrupt IN polling. Это не включает
обработку батарейных input-событий без `HID_CLAIMED_INPUT`; успешный запуск
этого ридера **не доказывает**, что UPower вообще обновляет свой UI.

### 7.3. Доступ без root и диагностика

Для постоянного доступа использовать узкое правило по **реальному USB serial**
донгла, полученному через:

```fish
udevadm info --attribute-walk --name=/dev/hidrawX
```

Пример содержимого `/etc/udev/rules.d/72-totem-battery.rules` для текущей
сборки с Boot Keyboard на `HID_0`, после подстановки serial:

```udev
SUBSYSTEM=="hidraw", ENV{ID_VENDOR_ID}=="1d50", ENV{ID_MODEL_ID}=="615e", ENV{ID_SERIAL_SHORT}=="REPLACE_WITH_DONGLE_SERIAL", ATTRS{bInterfaceClass}=="03", ATTRS{bInterfaceProtocol}=="00", TAG+="uaccess"
```

Правило должно предшествовать обработке `uaccess` в `73-seat-late.rules`
на системе с logind. Правило выдаёт активному локальному пользователю доступ
к HID-интерфейсу с protocol `00` данного донгла; клавиатурный protocol `01`
исключён. Если меняется режим клавиатуры или состав интерфейсов, нужно снова
проверить совпадение. Если serial отсутствует или не уникален, нужен другой
критерий или разовый диагностический доступ.

```fish
sudo udevadm control --reload-rules; and sudo udevadm trigger --subsystem-match=hidraw
```

После переподключения проверить ACL. Доступ headless-службам таким правилом
не обещается.

Дамп descriptor и потока **только батарейного интерфейса**:

```fish
lsusb -v -d 1d50:615e
sudo usbhid-dump -d 1d50:615e -i BATTERY_INTERFACE_NUMBER -e all
```

Вместо `BATTERY_INTERFACE_NUMBER` подставить десятичный номер из USB descriptor,
не имя `HID_1`. У `usbhid-dump -i` числовой аргумент; `-i all` неверен.
`255` означает все интерфейсы, но здесь этого делать не следует:
утилита может временно отсоединить kernel HID driver и прервать ввод.
Даже дамп батарейного интерфейса может временно убрать его power_supply.

### 7.4. macOS и Windows

Проверенных на железе результатов нет. Vendor-обёртка предназначена для
accessory battery, а не Power Device/UPS; классификация конкретной ОС проверяется
отдельно. Нельзя обещать ни появление в `pmset`, ни две батареи в системном UI.
Некоторые исследованные решения используют отдельный интерфейс на каждую
батарею ради macOS; это возможное расширение, не часть текущего проекта.

Резерв: `IOHIDDeviceGetReport`/`HidD_GetInputReport` или соответствующий
`get_input_report` в hidapi, если его предоставляет версия binding.
`hidapi.read()` — чтение interrupt-потока, не замена GET_REPORT.
В Windows нужно выбирать соответствующую top-level collection, а не считать,
что любой handle того же VID/PID принимает все ID.
Автоматический драйвер, права доступа, TCC и поведение нескольких collections
подлежат проверке; отсутствие dummy-клавиши само по себе этого не гарантирует.

## 8. Ресурсы, ограничения и риски

- nRF52840 имеет control EP0 и 7 обычных IN + 7 OUT endpoints; iso endpoints
  отдельные. В собранной конфигурации два HID занимают 2 IN плюс EP0, ZMK Studio
  использует BLE (UART-транспорт не включён). Если вернуть CDC ACM, он добавит
  2 IN и 1 OUT.
- Номера интерфейсов и адреса endpoint назначаются стеком. Не фиксировать
  `0x81`, номер CDC или номер батарейного интерфейса.
- Максимальный Input-report здесь 7 байт при MPS=64. Это соблюдение длины,
  **не доказательство невозможности babble/EPROTO**; USB-контроллер, URB,
  descriptor и другие функции также влияют на результат.
- `CONFIG_ZMK_USB_BOOT` включает boot handling глобально. Для `HID_1` не
  устанавливается keyboard protocol code; фактические interface descriptors
  и ввод в UEFI/GRUB всё равно проверяются.
- Отдельный endpoint не означает аппаратной независимости: CPU, USB bus,
  драйверный lock, EP0 и low-priority queue общие. Измерить задержки ввода
  и работоспособность Studio под нагрузкой.
- Проектная оценка — **1–2 рабочих дня** на реализацию и проверку Linux,
  если нативный путь работает. Изменения ядра/UPower, миграция ZMK и проверка
  macOS/Windows в эту оценку не входят. Размер flash/RAM выясняется сборкой,
  а не выдуманной оценкой «220 байт».
- Совместимость двухбатарейного нативного пути с хостом — контрольная точка
  до заявления о готовности. Если UPower не обновляется, допустимый fallback —
  собственный периодический GET_REPORT-клиент. Это явно отличается от
  требования «две нативные автоматически обновляющиеся батареи без клиента».

## 9. Тест-план и критерии приёмки

Сначала проверка модели/эскиза, затем будущая сборка и прошивка **только донгла**.
Сборка всех четырёх целей из `build.yaml` нужна как проверка регрессий,
не как требование перепрошить половины.

| Тест | Проверить | Критерий |
| --- | --- | --- |
| Descriptor | Разбор всех полей | Input ID 1/2/3: 2/2/7 байт; SoC offset 0 в payload; нет Charging/клавиш |
| Холодный старт | Обе половины выключены | Vendor `[3,1,0,255,255,255,255]` без swap; стандартные запросы не выдумывают заряд |
| Первый ноль | Ноль до любого ненулевого события | Кэш остаётся FF; sample FF; установлен только zero-bit соответствующей стороны |
| Настоящий 0% | Подать ноль после измерения | Та же неоднозначность, что при disconnect; старый кэш сохранён, «точный disconnect» не заявляется |
| Некорректный SoC | Подать 101/255 | Состояние не изменяется |
| Стороны и swap | Подключать половины по одной, затем менять порядок пробуждения | Стабильные Left/Right; swap меняет обе формы отчётов и bit 7 |
| Гонки | Частые события параллельно GET_REPORT и push | Каждый снимок согласован; control не изменяет TX; активный DMA-слот неизменяем |
| Busy | Отсутствие polling и серия `-EAGAIN` | Pending не теряется; не более одного повторного worker-run в секунду без внешних событий; ввод не блокируется |
| Обновление при write | Изменение generation во время отправки | Новое состояние остаётся pending, даже если предыдущий write успешен |
| Reset/перевтыкание | Reset между write и завершением | Нет зависшего семафора; последняя выборка повторяется по событию/heartbeat |
| USB suspend | События батареи и выключение половины при спящем ПК | Модуль не вызывает wakeup; состояние сохраняется до resume |
| Прерванный control | GET_REPORT с коротким wLength и новый SETUP до конца предыдущего | Корректная длина, нет повреждения ответа и USB-ошибок |
| Idle | SET_IDLE/GET_IDLE для ID 0,1,2,3 | Нет ошибки диапазона для объявленных ID; heartbeat не выдаётся за реализацию HID Idle |
| Linux без ридера | Sysfs/UPower, изменение SoC, сон/пробуждение | Две батареи и проверенное обновление, либо зафиксировано, что нативный критерий не выполнен |
| Linux после ридера | Открыть и закрыть hidraw, затем изменить SoC | Нативное чтение через GET_REPORT по-прежнему работает; изменение состояния транспорта не подменяет проверку UPower |
| Linux версии | Проверка GET_REPORT на 7.1/7.2 или тест чтения buf[1] | Там расположен SoC, а не padding |
| Совместимость | Studio RPC, клавиши, мышь, UEFI/GRUB | Нет регрессий; побайтовая идентичность разных сборок не требуется |

**Обязательная приёмка:** диагностический GET_REPORT достоверно следует §3–4,
нет ложного 0% при сне, нет пробуждения от телеметрии, нет потерь pending при
busy и регрессий ввода/Studio. Для объявления *нативной интеграции* дополнительно
обязательны две обновляющиеся батареи в sysfs/UPower без удержания ридером
hidraw открытым. Скриншот начальных процентов недостаточен.

Если последнее условие не выполняется, не маскировать его dummy-клавишей:
зафиксировать fallback или отдельно согласовать изменение архитектуры.

### Выполненная проверка документа

Без сборки прошивки выполнены отдельные проверки примеров:

- Разбор descriptor: 98 байт, Input-отчёты 2/2/7 байт с ID 1/2/3,
  SoC на нулевом смещении payload, без клавиш и Charging.
- Python-ридер: синтаксис, значение ioctl, валидные/неизвестные/кэшированные
  пакеты; отклонение неверных ID, версии, reserved bit, длины и несогласованных
  значений.
- Python-модель алгоритма: старт, первый ноль, сохранение кэша, swap,
  некорректный SoC, busy, reset, обновление generation во время write.
  100 000 перемежающихся операций без изменения активного DMA-снимка.
- Markdown: парность code fences и отсутствие trailing whitespace.

Это тесты descriptor, ридера и **модели**, не исполнение C-кода, не тест
драйвера/конкурентности на устройстве и не подтверждение работы UPower.
Вспомогательный скрипт текущей сессии:
`/tmp/opencode/validate_usb_battery_rfc.py`; он не добавлен в репозиторий.

### Откат

Вернуть предыдущую проверенную прошивку донгла. В будущем конфиге отключить
`TOTEM_USB_BATTERY_HID` и вернуть `USB_HID_DEVICE_COUNT`/`USB_HID_REPORTS`
к прежним значениям (либо удалить добавленные overrides). Отключения одного
флага недостаточно: оставшийся второй HID без регистрации нежелателен.
Сброс BLE bonds, NVS и перепрошивка половин для отката не нужны.

## 10. Источники

Имена функций надёжнее номеров строк, которые отличались в прежнем черновике.
Ревизии сторонних решений в §2 — снимки исследования, не обещание состояния
их текущих веток.

- [ZMK v0.3.0 manifest](https://github.com/zmkfirmware/zmk/blob/v0.3.0/app/west.yml)
- [ZMK battery.c](https://github.com/zmkfirmware/zmk/blob/v0.3.0/app/src/battery.c)
- [ZMK split central](https://github.com/zmkfirmware/zmk/blob/v0.3.0/app/src/split/central.c)
- [ZMK BLE central: BAS и disconnect sentinel](https://github.com/zmkfirmware/zmk/blob/v0.3.0/app/src/split/bluetooth/central.c)
- [ZMK ble.c: сохранение адресов слотов](https://github.com/zmkfirmware/zmk/blob/v0.3.0/app/src/ble.c)
- [ZMK usb.c: статусы, включая SUSPEND → HID](https://github.com/zmkfirmware/zmk/blob/v0.3.0/app/src/usb.c)
- [ZMK usb_hid.c](https://github.com/zmkfirmware/zmk/blob/v0.3.0/app/src/usb_hid.c)
- [ZMK workqueue.c](https://github.com/zmkfirmware/zmk/blob/v0.3.0/app/src/workqueue.c)
- [Zephyr HID core](https://github.com/zmkfirmware/zephyr/blob/v3.5.0%2Bzmk-fixes/subsys/usb/device/class/hid/core.c)
- [Zephyr HID Kconfig](https://github.com/zmkfirmware/zephyr/blob/v3.5.0%2Bzmk-fixes/subsys/usb/device/class/hid/Kconfig)
- [Zephyr nRF USB driver: write/busy/reset и DMA](https://github.com/zmkfirmware/zephyr/blob/v3.5.0%2Bzmk-fixes/drivers/usb/device/usb_dc_nrfx.c)
- [Zephyr USB device core: EP0 и usb_write](https://github.com/zmkfirmware/zephyr/blob/v3.5.0%2Bzmk-fixes/subsys/usb/device/usb_device.c)
- [Linux v7.0 hid-input](https://github.com/torvalds/linux/blob/v7.0/drivers/hid/hid-input.c)
- [Linux v7.1 hid-input](https://github.com/torvalds/linux/blob/v7.1/drivers/hid/hid-input.c)
- [Linux v7.2 hid-input: buf[1]](https://github.com/torvalds/linux/blob/v7.2/drivers/hid/hid-input.c)
- [Linux v7.3 hid-input: offsets, present, power_supply](https://github.com/torvalds/linux/blob/v7.3/drivers/hid/hid-input.c)
- [Linux v7.3 usbhid: открытие Interrupt IN](https://github.com/torvalds/linux/blob/v7.3/drivers/hid/usbhid/hid-core.c)
- [Linux hidraw ioctl ABI](https://github.com/torvalds/linux/blob/v7.3/include/uapi/linux/hidraw.h)
- `usbhid-dump --help` на хосте: числовой `-i`, 255 означает любой интерфейс.
