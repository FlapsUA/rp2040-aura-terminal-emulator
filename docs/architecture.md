# Архитектура эмулятора Aura Terminal: контракт (этап 2)

Протокол: `docs/protocol.md`. Этот документ — **контракт**: программист и программист тестов
работают по нему независимо. Чего здесь нет, остаётся на усмотрение программиста, и тесты на это не опираются.

## 1. Структура

```
aura-terminal/
  platformio.ini          env:pico (прошивка), env:native (юнит-тесты на ПК)
  include/config.h        все константы
  lib/aura_core/          чистый C++17 без Arduino, собирается и на ПК, и на RP2040
    aura_protocol.h/.cpp
    aura_usb.h/.cpp       нормализация OUT-репорта, очередь пакетов
    aura_hex.h/.cpp       форматирование hex для отладочного лога
  src/main.cpp            Arduino: USB HID (Adafruit TinyUSB), loop()
  src/debug_log.h         отладочный лог, включается #define
  test/test_aura_core/    Unity-тесты для lib/aura_core (pio test -e native)
  tools/aura_test.py      (этап позже)
```

Правило: `lib/aura_core` не включает `Arduino.h` и TinyUSB, только `<cstdint>`, `<cstddef>`, `<cstring>`, `<atomic>` и `config.h`.

## 2. config.h (обязательные имена)

| Имя | Значение по умолчанию | Смысл |
|---|---|---|
| `AURA_USB_VID` | `0x0B05` | |
| `AURA_USB_PID` | `0x1889` | |
| `AURA_USB_MANUFACTURER` | `"ASUSTeK Computer Inc."` | TODO: сверить с дампом |
| `AURA_USB_PRODUCT` | `"AURA LED Controller"` | TODO: сверить с дампом |
| `AURA_USB_SERIAL` | `"9876543210"` | TODO: сверить с дампом |
| `AURA_HID_USAGE_PAGE` | `0xFF72` | предположение |
| `AURA_HID_USAGE` | `0x00A1` | предположение |
| `AURA_REPORT_ID` | `0xEC` | |
| `AURA_REPORT_SIZE` | `64` | байт данных без Report ID |
| `AURA_FW_VERSION` | `"AUTA0-S072-0101"` | ≤ 15 символов |
| `AURA_REPORTED_CHANNELS` | `4` | число каналов в таблице (`table[2]`) |
| `AURA_PHYSICAL_CHANNELS` | `1` | сколько каналов реально выводится, 1..4 |
| `AURA_CHANNEL_PINS` | `{2, 3, 4, 5}` | GPIO каналов (используются первые `AURA_PHYSICAL_CHANNELS`) |
| `AURA_LEDS_PER_CHANNEL` | `120` | |
| `AURA_STATUS_LED_PIN` | `-1` | встроенный WS2812 платы, -1 = нет (YD-RP2040: 23, задаётся в env) |
| `AURA_MAX_CURRENT_MA` | `3000` | общий лимит тока |
| `AURA_RX_QUEUE_DEPTH` | `32` | глубина очереди OUT-пакетов, степень двойки |
| `AURA_DEBUG` | `0` | 1 = hex-лог входящих/исходящих пакетов |
| `AURA_DEBUG_USE_CDC` | `0` | 0 = лог в UART (Serial1, GP0/GP1, 115200), 1 = в USB CDC |

Каждая константа обёрнута в `#ifndef`, чтобы её можно было переопределить через `build_flags`.

## 3. Формат пакета внутри прошивки

Везде внутри прошивки пакет — это **64 байта данных без Report ID**. `pkt[0]` = код команды
(это `buf[1]` в терминах hidapi/OpenRGB). Ответ — тоже 64 байта без Report ID, отправляется с ID `0xEC`.

## 4. aura_usb.h

```cpp
// Приводит OUT-репорт из TinyUSB к 64 байтам без Report ID.
// Допустимые варианты входа:
//  (а) report_id == AURA_REPORT_ID, buf — данные без ID, len >= 1 (сверх 64 — обрезается, true);
//  (б) report_id == 0, buf[0] == AURA_REPORT_ID, len >= 2 — ID стоит первым байтом, его надо отрезать
//      (сверх 65 — обрезается, true). Вариант (б) с len == 1 (только ID, без данных) → false.
// Недостающие до 64 байт дополняются нулями. Лишние байты сверх 64 (после отрезания ID) отбрасываются.
// Возвращает false (и out не трогает) для всего остального: другой report_id, len == 0,
// вариант (б) с buf[0] != 0xEC, buf == nullptr.
bool aura_normalize_out_report(uint8_t report_id, const uint8_t* buf, size_t len,
                               uint8_t out[AURA_REPORT_SIZE]);

// Кольцевая очередь пакетов: один писатель (USB-колбэк), один читатель (loop()).
template <size_t N>   // N — степень двойки, ёмкость N-1 пакетов или N, на выбор программиста, но не меньше N-1
class AuraPacketQueue {
public:
    bool push(const uint8_t pkt[AURA_REPORT_SIZE]);  // false, если очередь полна (пакет отброшен)
    bool pop(uint8_t pkt[AURA_REPORT_SIZE]);         // false, если пусто
    bool empty() const;
    uint32_t dropped() const;                        // сколько push вернули false с момента создания
};
using AuraRxQueue = AuraPacketQueue<AURA_RX_QUEUE_DEPTH>;
```
Порядок FIFO обязателен. `push`/`pop` без блокировок, на `std::atomic` индексах.

## 5. aura_protocol.h

```cpp
enum : uint8_t {
    AURA_CMD_FIRMWARE_VERSION = 0x82,
    AURA_CMD_CONFIG_TABLE     = 0xB0,
    AURA_CMD_EFFECT           = 0x3B,
    AURA_CMD_DIRECT           = 0x40,
    AURA_REPLY_FIRMWARE       = 0x02,
    AURA_REPLY_CONFIG_TABLE   = 0x30,
};

class AuraProtocol {
public:
    // fw_version — строка, копируется не более 15 символов; channels — значение table[2].
    AuraProtocol(const char* fw_version, uint8_t channels);

    // Обработать один пакет (64 байта без ID). Если нужен ответ — заполняет reply (64 байта)
    // и возвращает true; иначе возвращает false и reply не трогает.
    bool handle(const uint8_t pkt[AURA_REPORT_SIZE], uint8_t reply[AURA_REPORT_SIZE]);
};
```

Ответы (байты reply, без Report ID; в скобках — индекс в буфере hidapi):
- `0x82` → `reply[0]=0x02`; `reply[1..16]` (`buf[2..17]`) — строка версии, дополненная нулями;
  строка длиннее 15 символов обрезается до 15, так что `reply[16]` всегда `0`; `reply[17..63]=0`.
- `0xB0` → `reply[0]=0x30`; `reply[1]=reply[2]=0`; `reply[3..62]` (`buf[4..63]`) — таблица 60 байт;
  таблица вся нулевая, кроме `table[2] = channels` → `reply[5] = channels`; `reply[63]=0`.
- Любая другая команда (в том числе 0x3B, 0x40, 0x35, 0x36, 0x3F, 0x52 и неизвестные) → ответа нет (`false`).
  Обработку 0x3B и 0x40 добавит этап 3/4; на этапе 2 они просто принимаются.
- Ответ не зависит от остальных байт запроса и от предыдущих пакетов.

## 6. aura_hex.h

```cpp
// Пишет в out строку вида "EC 82 00 ..." : prefix-байт не добавляется, байты через один пробел,
// заглавные hex, без пробела в конце, с завершающим '\0'. Если места не хватает — пишет столько
// целых байтов ("XX" и разделитель), сколько помещается, и всё равно завершает '\0'.
// Возвращает длину записанной строки без '\0'. При out_size == 0 возвращает 0 и ничего не пишет.
size_t aura_format_hex(const uint8_t* data, size_t len, char* out, size_t out_size);
```

## 7. main.cpp (поведение, тестируется вручную/QA-ревью)

- USB: только HID-интерфейс (CDC отключён, если `AURA_DEBUG_USE_CDC == 0`), VID/PID и строки из `config.h`.
- HID report descriptor: vendor Usage Page/Usage из `config.h`, Collection(Application),
  Report ID `0xEC`, Input 64 байта, Output 64 байта. OUT-endpoint включён.
- Колбэк `set_report`: только `aura_normalize_out_report` + `queue.push`. Никакого вывода, логов, ответов.
- `loop()`: забирает пакеты из очереди, при `AURA_DEBUG` пишет hex-лог, вызывает `AuraProtocol::handle`,
  при ответе ждёт готовности HID и шлёт `sendReport(AURA_REPORT_ID, reply, 64)`.
- Устройство не шлёт IN-репорты по своей инициативе.

### Особенности стека (добавлено по итогам этапа 2)
- В Adafruit TinyUSB для RP2040 `CFG_TUD_HID_EP_BUFSIZE = 64`, а репорт с ID занимает 65 байт.
  Поэтому подключён свой `include/aura_tusb_config.h` (через `-DCFG_TUSB_CONFIG_FILE`): буфер 65.
  Подкласс `AuraHid` при этом держит `wMaxPacketSize = 64` (Full Speed), репорт идёт транзакциями 64 + 1.
- CDC убирается в `setup()`: `detach()` → `Serial.end()` (внутри `clearConfiguration()`) → `setID`/строки → HID `begin()` → `attach()`.
  Без CDC прошивка заливается только через BOOTSEL/picotool.
- Колбэк дополнительно отбрасывает `report_type` INPUT/FEATURE.

### Правка 2.1: IN-репорт 63 байта (дефект QA)
Дефект: в `dcd_rp2040.c` (Adafruit TinyUSB) interrupt-endpoint получает в DPRAM только 64 байта,
а передача 65 байт (64 + 1) кладёт второй пакет по адресу `dpram_buf + 64`. Это буфер следующего
endpoint'а (HID OUT). Когда ответы идут подряд, `buf[64]` ответа портится (там оказывается 0xEC),
а подготовка IN может затереть начало входящего OUT-пакета. Аллокатор и `hw_buffer_ptr` в библиотеке
статические, снаружи их не переопределить.

Решение:
- **Input-репорт = Report ID + 63 байта** (ровно один пакет 64 байта, второй буфер не используется).
  OpenRGB читает только до `buf[63]` (таблица `buf[4..63]`, версия `buf[2..17]`), так что ничего не теряется:
  `reply[63]` по контракту и так всегда 0.
- **Output-репорт остаётся Report ID + 64 байта** (65 байт, как шлёт OpenRGB). Второй пакет OUT ложится
  в `OUT.dpram_buf + 64`. Это безопасно, только пока HID OUT — **последний** выделенный endpoint
  (порядок в дескрипторе интерфейса: сначала IN, потом OUT; CDC, если включён, создаётся раньше HID).
- Новая константа `AURA_INPUT_REPORT_SIZE = 63` в `config.h`. `AURA_REPORT_SIZE = 64` остаётся
  размером OUT-пакета и внутреннего буфера ответа. Отправка: `sendReport(AURA_REPORT_ID, reply, AURA_INPUT_REPORT_SIZE)`.
- HID report descriptor вынесен в `lib/aura_core/aura_hid_descriptor.h`, чтобы его можно было тестировать:
  ```cpp
  extern const uint8_t AURA_HID_REPORT_DESCRIPTOR[];
  extern const size_t  AURA_HID_REPORT_DESCRIPTOR_SIZE;
  ```
  Байты (Usage Page/Usage/ID из config.h):
  `06 72 FF  0A A1 00  A1 01  85 EC  15 00  26 FF 00  75 08  95 3F  09 01  81 02  95 40  09 02  91 02  C0`
  (Input: Report Count 63; Output: Report Count 64.)
- **Ограничение для следующих этапов:** HID OUT обязан оставаться последним выделенным endpoint'ом.
  Нельзя добавлять интерфейсы, которые создаются после HID. Порядок IN→OUT обеспечивает
  `AuraHid::getInterfaceDescriptor` (штатный `TUD_HID_INOUT_DESCRIPTOR` ставит OUT первым).
- TODO (дамп настоящего устройства): если у Terminal Input = 64 байта и Armoury Crate это проверяет,
  придётся патчить аллокатор DPRAM в библиотеке.

---

# Этап 3: Direct-режим и вывод на ленты

Решение по выводу: `docs/adr/0001-led-output-pio-dma.md`.

## 8. Новые константы config.h (каждая под `#ifndef`)

| Имя | По умолчанию | Смысл |
|---|---|---|
| `AURA_DIRECT_LEDS_PER_PACKET` | `20` | максимум LED в пакете 0x40 |
| `AURA_DEFAULT_MODE` | `1` (Static) | режим всех каналов при включении |
| `AURA_DEFAULT_COLOR_R/G/B` | `0, 0, 64` | цвет эффекта при включении |
| `AURA_BRIGHTNESS` | `255` | общая яркость 0..255, применяется до лимита тока |
| `AURA_LED_MA_PER_COLOR` | `20` | ток одного цвета одного LED при значении 255, мА |
| `AURA_STATUS_LED_BRIGHTNESS` | `64` | яркость статусного диода 0..255 (в лимит тока не входит) |
| `AURA_LED_RESET_US` | `300` | пауза сброса WS2812B между кадрами, мкс |
| `AURA_DEBUG_READBACK` | `0` | 1 = отладочная команда 0xDB (см. 11) |

## 9. Внутренний формат пакетов (64 байта без ID, `pkt[0]` = команда)

- `0x40` Direct: `pkt[1]` = cmd (`канал` в битах 0..3, `0x10` = переполнение смещения, `0x80` = apply),
  `pkt[2]` = смещение (младшие 8 бит), `pkt[3]` = число LED, `pkt[4 + 3k .. 6 + 3k]` = R,G,B.
- `0x3B` эффект: `pkt[1]` = канал, `pkt[2]` = 0, `pkt[3]` = режим, `pkt[4..6]` = R,G,B.

## 10. lib/aura_core/aura_light.h

```cpp
enum : uint8_t {   // номера режимов (protocol.md, раздел 5)
    AURA_MODE_OFF = 0, AURA_MODE_STATIC = 1, AURA_MODE_BREATHING = 2, AURA_MODE_FLASHING = 3,
    AURA_MODE_SPECTRUM_CYCLE = 4, AURA_MODE_RAINBOW = 5, AURA_MODE_DIRECT = 0xFF,
};

struct AuraChannelState {
    uint8_t  mode;                                // режим канала
    uint8_t  r, g, b;                             // цвет эффекта (из 0x3B)
    uint8_t  direct[AURA_LEDS_PER_CHANNEL * 3];   // собираемый Direct-кадр (RGB)
    uint8_t  frame[AURA_LEDS_PER_CHANNEL * 3];    // последний применённый кадр (RGB)
    uint16_t frame_len;                           // LED в последнем применённом кадре
    uint16_t pending_len;                         // max(offset+count) с прошлого apply, ≤ LEDS
    uint32_t frames;                              // сколько кадров применено
};

class AuraLightState {
public:
    AuraLightState();   // все AURA_REPORTED_CHANNELS каналов: mode = AURA_DEFAULT_MODE,
                        // цвет = AURA_DEFAULT_COLOR_*, буферы и счётчики = 0, dirty = true
    void onDirect(const uint8_t pkt[AURA_REPORT_SIZE]);
    void onEffect(const uint8_t pkt[AURA_REPORT_SIZE]);
    const AuraChannelState& channel(uint8_t i) const;   // i < AURA_REPORTED_CHANNELS
    bool consumeDirty();   // true, если с прошлого вызова было изменение; сбрасывает флаг
};
```

`onDirect`:
- `ch = pkt[1] & 0x0F`; если `ch >= AURA_REPORTED_CHANNELS` — пакет игнорируется целиком (ничего не меняется).
- `base = pkt[2] + (pkt[1] & 0x10 ? 256 : 0)`; `count = min(pkt[3], AURA_DIRECT_LEDS_PER_PACKET)`.
- Для `k < count`: если `base + k < AURA_LEDS_PER_CHANNEL`, LED `base + k` в `direct` = `pkt[4+3k..6+3k]`;
  LED за пределами буфера отбрасываются.
- `pending_len = max(pending_len, min(base + count, AURA_LEDS_PER_CHANNEL))`.
- Если `pkt[1] & 0x80` (apply): `frame[0 .. pending_len)` = `direct[0 .. pending_len)`, остальные LED `frame` = 0;
  `frame_len = pending_len`; `pending_len = 0`; `frames++`; `mode = AURA_MODE_DIRECT` (неявное переключение
  в Direct); dirty. Буфер `direct` после apply **не очищается**.
- Без apply меняются только `direct` и `pending_len`; `frame`, `mode`, dirty не меняются.

`onEffect`:
- `ch = pkt[1]`; если `ch >= AURA_REPORTED_CHANNELS` — игнор.
- `mode = pkt[3]`, `r,g,b = pkt[4..6]`; dirty (даже если значения те же). Буферы не трогаются.
  При переходе в Direct (`mode = 0xFF`) показывается последний применённый `frame`.

## 11. Изменения AuraProtocol

- Новый конструктор `AuraProtocol(const char* fw, uint8_t channels, AuraLightState* light)`.
  Старый (2 аргумента) остаётся и равносилен `light = nullptr`.
- `handle`: `0x40` → `light->onDirect(pkt)`, `0x3B` → `light->onEffect(pkt)` (если `light != nullptr`); ответа нет.
  Ответы на 0x82/0xB0 — как прежде.
- **Отладочная команда `0xDB` (readback)** — только при `AURA_DEBUG_READBACK == 1` и `light != nullptr`,
  иначе это обычная неизвестная команда (ответа нет). Запрос: `pkt[1]` = канал, `pkt[2..3]` = смещение (LE).
  Ответ: `reply[0]=0xDB`, `reply[1]=канал`, `reply[2..3]=смещение`, `reply[4]=mode`, `reply[5]=n`,
  `reply[6 .. 6+3n)` = RGB из `frame` начиная со смещения, `n = min(19, LEDS - смещение)` (0, если канал ≥
  REPORTED или смещение ≥ LEDS), остальное до `reply[63]` включительно = 0.
  Для канала ≥ REPORTED `reply[4] = 0`.

Уточнения по итогам тестов (намеренное поведение):
- Канал в `onEffect` — весь байт `pkt[1]` (OpenRGB шлёт номер зоны), в `onDirect` — биты 0..3.
- Пакет 0x40 целиком за пределами буфера всё равно даёт `pending_len = AURA_LEDS_PER_CHANNEL`
  (зона в OpenRGB длиннее ленты: кадр покрывает весь буфер).
- Apply с `count = 0` сразу после apply гасит кадр (`frame_len = 0`). OpenRGB таких пакетов не шлёт.

## 12. lib/aura_core/aura_render.h

```cpp
// Отрисовать канал в rgb (nleds LED, RGB). Этап 3: OFF → чёрный; DIRECT → frame
// (LED ≥ AURA_LEDS_PER_CHANNEL → чёрный); любой другой режим → все LED = (r,g,b).
void aura_render_channel(const AuraChannelState& ch, uint8_t* rgb, size_t nleds);

// Коэффициент лимита тока: est = sum(всех байт rgb) * ma_per_color / 255 (целочисленно, 64-бит).
// est <= max_ma → 255; иначе floor(255 * max_ma / est). nleds == 0 → 255.
uint8_t aura_current_scale(const uint8_t* rgb, size_t nleds, uint32_t max_ma, uint32_t ma_per_color);

// v = v * scale / 255 для каждого байта (целочисленно, вниз); scale == 255 не меняет ничего.
void aura_scale_rgb(uint8_t* rgb, size_t nleds, uint8_t scale);
```

## 13. main.cpp и драйвер (проверяется на железе и ревью)

- `src/ws2812_pio.*` — драйвер по ADR 0001: init(pin, pio, sm), `busy()`, `show(const uint32_t* grb, n)` без блокировки.
- `loop()`: забрать все пакеты → протокол; если `light.consumeDirty()` (или есть отложенный кадр) и все драйверы
  свободны: для каждого физического канала `aura_render_channel` в общий буфер →
  `aura_scale_rgb(AURA_BRIGHTNESS)` → `aura_current_scale` по сумме всех физических каналов → `aura_scale_rgb`
  → перевод в GRB → `show`. Если драйвер занят, кадр откладывается до следующего прохода `loop()` (не теряется).
- Статусный диод (если `AURA_STATUS_LED_PIN >= 0`): цвет LED 0 канала 0 после лимита × `AURA_STATUS_LED_BRIGHTNESS / 255`.
- Последний кадр держится, пока не придёт новый (никаких таймаутов).

## 14. Инструмент tools/aura_test.py

Python 3, `hidapi` (`import hid`). Подкоманды:
`info` (версия + таблица, hex), `chase`, `fill R G B`, `rainbow` (Direct, `--fps 60`, `--leds N` по умолчанию 120,
`--channel C`, `--seconds S`), `effect MODE [R G B] [--channel C]` (0x3B), `readback [--channel C]` (0xDB, печать кадра).
Пакеты строятся ровно как в OpenRGB (protocol.md, раздел 6): по 20 LED, apply в последнем пакете.

## 15. env:yd_rp2040_dev

То же, что `yd_rp2040`, плюс `-DAURA_DEBUG_READBACK=1`. Для релиза и Armoury Crate — `yd_rp2040` (readback выключен).

---

# Правка 3.1: совместимость с Armoury Crate

Источник: `docs/armoury_protocol.md` (разбор `AacStripBusHal_x86.dll` и `ArmouryTerminalLedSDK.dll`).
Причина «enumerated device count 0»: HAL считает каналы как `popcount(buf[7])` ответа `0xB0`, а у нас `buf[7] = 0`.

## 16. Новые константы config.h

| Имя | По умолчанию | Смысл |
|---|---|---|
| `AURA_TOTAL_CHANNELS` | `5` | каналов в состоянии подсветки: 4 разъёма + канал логотипа (Armoury Crate) |
| `AURA_LOGO_CHANNEL` | `4` | номер канала логотипа (1 LED в Armoury Crate) |
| `AURA_CHANNEL_MASK` | `0x1F` | `table[3]` (`buf[7]`): битовая маска каналов для Armoury Crate |
| `AURA_TABLE_LEDS_PER_CHANNEL` | `90` | `table[6..7]` (`buf[10..11]`): `table[6] = (v >> 8) & 0x0F`, `table[7] = v & 0xFF` |
| `AURA_STATUS_LED_CHANNEL` | `4` | какой канал показывает статусный диод (его LED 0); `0` = первый разъём |
| `AURA_STATUS_LED_BRIGHTNESS` | `128` (было 64) | |

`AURA_REPORTED_CHANNELS = 4` остаётся (`table[2]`, OpenRGB видит 4 зоны).
`static_assert`: `AURA_REPORTED_CHANNELS <= AURA_TOTAL_CHANNELS <= 8`, `AURA_LOGO_CHANNEL < AURA_TOTAL_CHANNELS`,
`AURA_STATUS_LED_CHANNEL < AURA_TOTAL_CHANNELS`.

## 17. Изменения поведения

- Ответ `0xB0`: дополнительно `reply[6] = AURA_CHANNEL_MASK` (`buf[7]`), `reply[9] = (AURA_TABLE_LEDS_PER_CHANNEL >> 8) & 0x0F`
  (`buf[10]`), `reply[10] = AURA_TABLE_LEDS_PER_CHANNEL & 0xFF` (`buf[11]`). `reply[5] = channels` (`buf[6]`), как прежде.
  Остальное — нули. (Индексы `reply` — без Report ID: `reply[i] = buf[i+1]`.)
  Параметры конструктора `AuraProtocol` прежние; маска и LED берутся из config.h.
- `AuraLightState`: каналов `AURA_TOTAL_CHANNELS` (вместо `AURA_REPORTED_CHANNELS`) во всех проверках границ
  (`onDirect`, `onEffect`, `onSpeed`, `channel(i)`, readback). Буфер каждого канала — по-прежнему `AURA_LEDS_PER_CHANNEL`.
- Новое: команда `0x3C` (скорость эффекта, ответа нет): `pkt[1]` = канал (весь байт; вне диапазона — игнор),
  `pkt[3]` = id эффекта, `pkt[4]` = speed. `AuraChannelState` получает поля `uint8_t speed_effect, speed`
  (начальные 0); `onSpeed` записывает оба и ставит dirty. Рендер их пока не использует (этап 4).
  `AuraProtocol::handle`: `0x3C` → `light->onSpeed(pkt)`.
- Статусный диод показывает LED 0 канала `AURA_STATUS_LED_CHANNEL`, отрендеренного так же, как ленты
  (тот же `aura_render_channel`, яркость `AURA_BRIGHTNESS`, затем `× AURA_STATUS_LED_BRIGHTNESS / 255`;
  в лимит тока не входит). Каналы ≥ `AURA_PHYSICAL_CHANNELS` (в т.ч. логотип) на ленты не выводятся.

## 18. tools/aura_test.py

- Вывод в консоль Windows без «кракозябр»: `sys.stdout.reconfigure(encoding="utf-8")` (или вывод без кириллицы, если консоль
  не UTF-8 — выбрать надёжный способ).
- Сброс входного буфера без 15-мс пустого `read`: `dev.set_nonblocking(1)` → вычитать всё → `set_nonblocking(0)`.
- `--channel` допускает 0..4.

---

# Правка 3.3: длина реальной ленты (замечание QA к 3.2)

Проблема: рендер, лимит тока и вывод работают по всему буферу канала (`AURA_LEDS_PER_CHANNEL = 120`),
а физически подключено меньше (у пользователя 30 LED от USB). Оценка тока завышается: Armoury Crate шлёт 90 LED,
эффекты рендерятся на 120, и лента приглушается сильнее, чем нужно.

- Новая константа `AURA_STRIP_LEDS` (под `#ifndef`, по умолчанию `AURA_LEDS_PER_CHANNEL`): сколько LED реально
  подключено к каждому физическому каналу. `static_assert(1 <= AURA_STRIP_LEDS && AURA_STRIP_LEDS <= AURA_LEDS_PER_CHANNEL)`.
- `main.cpp`: для каждого физического канала рендерится, учитывается в `aura_current_scale` и выводится в драйвер
  ровно `AURA_STRIP_LEDS` LED. Буферы приёма (`AuraLightState`) не меняются: принимаются все 120, лишние просто не выводятся.
- `env:yd_rp2040_usb`: добавить `-DAURA_STRIP_LEDS=30`.
- Протокол и ответы не меняются.

---

# Правка 3.4: 4 физических канала с разной длиной и разным током LED

Сборка пользователя: лента 30 LED + вентиляторы Arctic BioniX A-RGB (16 LED, по спецификации 0,6 А при 5 В на
вентилятор, т.е. 12,5 мА на цвет одного LED при 255). Каналы: 0 = лента (30), 1 = 3×P14 спереди (48),
2 = 3×P12 снизу (48), 3 = 1×P14 сзади (16). Питание лент и вентиляторов от Molex.

## 19. Длина и ток по каналам

- `AURA_STRIP_LEDS_LIST` — инициализатор массива длин физических каналов (`{…}`), по умолчанию
  `{ AURA_STRIP_LEDS, AURA_STRIP_LEDS, AURA_STRIP_LEDS, AURA_STRIP_LEDS }`. Используются первые `AURA_PHYSICAL_CHANNELS`.
  Каждое значение 1..`AURA_LEDS_PER_CHANNEL` (проверка `static_assert` или `constexpr`-функцией).
- `AURA_LED_MA_PER_COLOR_LIST` — то же для тока одного цвета LED при 255, мА; по умолчанию все `AURA_LED_MA_PER_COLOR`.
- Поведение `main.cpp`: канал `c` рендерится, учитывается в лимите и выводится длиной `len[c]`.
  Старый `AURA_STRIP_LEDS` остаётся значением по умолчанию для списка (сборки `yd_rp2040`, `yd_rp2040_usb` не меняются).

## 20. lib/aura_core/aura_render.h — новая функция

```cpp
// Лимит тока по нескольким каналам с разным током LED.
// est = Σ_c ( sum(байт rgb[c][0 .. 3*nleds[c])) * ma_per_color[c] / 255 ), считается в 64 битах
// (деление на 255 — для каждого канала отдельно, целочисленно вниз, затем сумма).
// est <= max_ma → 255; иначе floor(255 * max_ma / est). nch == 0 или все nleds == 0 → 255.
uint8_t aura_current_scale_multi(const uint8_t* const* rgb, const size_t* nleds,
                                 const uint32_t* ma_per_color, size_t nch, uint32_t max_ma);
```
При `nch == 1` результат совпадает с `aura_current_scale(rgb[0], nleds[0], max_ma, ma_per_color[0])`.

## 21. Профили сборки

Наборы значений для конкретной сборки — в `include/profiles/<имя>.h` (только `#define`), подключаются через
`-include include/profiles/<имя>.h` в `build_flags` (раньше `config.h`, поэтому `#ifndef` в config.h их не перекрывает).

Новый профиль `include/profiles/molex4.h` и окружение `env:yd_rp2040_molex4` (extends `yd_rp2040`):
- `AURA_PHYSICAL_CHANNELS 4` (пины GP2..GP5);
- `AURA_STRIP_LEDS_LIST {30, 48, 48, 16}`;
- `AURA_LED_MA_PER_COLOR_LIST {20, 13, 13, 13}` (лента — модель 60 мА/LED; Arctic — 0,6 А/16 LED ≈ 12,5 → 13);
- `AURA_MAX_CURRENT_MA 5000` (запас от расчётных ~6 А на белом; Molex +5 В держит больше).
