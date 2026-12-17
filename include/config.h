// Все константы эмулятора Aura Terminal (контракт: docs/architecture.md, раздел 2).
// Каждая обёрнута в #ifndef, чтобы её можно было переопределить через build_flags.
#pragma once

// ---------------- USB-идентификация ----------------
#ifndef AURA_USB_VID
#define AURA_USB_VID 0x0B05
#endif

#ifndef AURA_USB_PID
#define AURA_USB_PID 0x1889
#endif

// TODO: сверить строки с дампом дескрипторов настоящего Terminal
#ifndef AURA_USB_MANUFACTURER
#define AURA_USB_MANUFACTURER "ASUSTeK Computer Inc."
#endif

#ifndef AURA_USB_PRODUCT
#define AURA_USB_PRODUCT "AURA LED Controller"
#endif

#ifndef AURA_USB_SERIAL
#define AURA_USB_SERIAL "9876543210"
#endif

// ---------------- HID ----------------
// Vendor-defined Usage Page/Usage — предположение (см. docs/protocol.md)
#ifndef AURA_HID_USAGE_PAGE
#define AURA_HID_USAGE_PAGE 0xFF72
#endif

#ifndef AURA_HID_USAGE
#define AURA_HID_USAGE 0x00A1
#endif

#ifndef AURA_REPORT_ID
#define AURA_REPORT_ID 0xEC
#endif

// Размер данных репорта без Report ID
#ifndef AURA_REPORT_SIZE
#define AURA_REPORT_SIZE 64
#endif

// Размер данных Input-репорта (device->host) без Report ID.
// 63, а не 64: Report ID + 63 = ровно один пакет 64 байта. Передача 65 байт (64 + 1) в
// dcd_rp2040.c кладёт второй пакет в DPRAM следующего endpoint'а (см. architecture.md, правка 2.1).
// OUT-репорт и внутренний буфер ответа остаются AURA_REPORT_SIZE = 64; reply[63] всегда 0.
#ifndef AURA_INPUT_REPORT_SIZE
#define AURA_INPUT_REPORT_SIZE 63
#endif

// ---------------- Протокол ----------------
// Строка версии прошивки, не длиннее 15 символов
#ifndef AURA_FW_VERSION
#define AURA_FW_VERSION "AUTA0-S072-0101"
#endif

// Число каналов, сообщаемое в таблице конфигурации (table[2])
#ifndef AURA_REPORTED_CHANNELS
#define AURA_REPORTED_CHANNELS 4
#endif

// ---------------- Правка 3.1: совместимость с Armoury Crate ----------------
// Каналов в состоянии подсветки: 4 разъёма + канал логотипа (Armoury Crate)
#ifndef AURA_TOTAL_CHANNELS
#define AURA_TOTAL_CHANNELS 5
#endif

// Номер канала логотипа (1 LED в Armoury Crate)
#ifndef AURA_LOGO_CHANNEL
#define AURA_LOGO_CHANNEL 4
#endif

// table[3] (buf[7]) ответа 0xB0: битовая маска каналов. HAL Armoury Crate считает каналы
// как popcount этого байта; 0x1F = 5 каналов
#ifndef AURA_CHANNEL_MASK
#define AURA_CHANNEL_MASK 0x1F
#endif

// table[6..7] (buf[10..11]) ответа 0xB0: LED на канал для Armoury Crate (12 бит)
#ifndef AURA_TABLE_LEDS_PER_CHANNEL
#define AURA_TABLE_LEDS_PER_CHANNEL 90
#endif

// Какой канал показывает статусный диод (его LED 0); 0 = первый разъём
#ifndef AURA_STATUS_LED_CHANNEL
#define AURA_STATUS_LED_CHANNEL 4
#endif

// Сколько каналов реально выводится, 1..4
#ifndef AURA_PHYSICAL_CHANNELS
#define AURA_PHYSICAL_CHANNELS 1
#endif

// GPIO каналов (используются первые AURA_PHYSICAL_CHANNELS); это список-инициализатор
#ifndef AURA_CHANNEL_PINS
#define AURA_CHANNEL_PINS {2, 3, 4, 5}
#endif

#ifndef AURA_LEDS_PER_CHANNEL
#define AURA_LEDS_PER_CHANNEL 120
#endif

// GPIO встроенного статусного светодиода (WS2812), -1 = нет.
// На этапе 2 только объявлен; вывод на светодиод — этап 3.
// В env:yd_rp2040 задаётся через build_flags = 23 (PIN_NEOPIXEL платы YD-RP2040).
#ifndef AURA_STATUS_LED_PIN
#define AURA_STATUS_LED_PIN -1
#endif

// Сколько LED реально подключено к каждому физическому каналу (правка 3.3); не больше
// AURA_LEDS_PER_CHANNEL. Рендер, лимит тока и вывод — только по ним.
#ifndef AURA_STRIP_LEDS
#define AURA_STRIP_LEDS AURA_LEDS_PER_CHANNEL
#endif

// Общий лимит тока, мА
#ifndef AURA_MAX_CURRENT_MA
#define AURA_MAX_CURRENT_MA 3000
#endif

// Глубина очереди OUT-пакетов, степень двойки
#ifndef AURA_RX_QUEUE_DEPTH
#define AURA_RX_QUEUE_DEPTH 32
#endif

// ---------------- Этап 3: Direct и вывод на ленты ----------------
// Максимум LED в одном пакете 0x40 (Direct)
#ifndef AURA_DIRECT_LEDS_PER_PACKET
#define AURA_DIRECT_LEDS_PER_PACKET 20
#endif

// Режим всех каналов при включении (1 = Static)
#ifndef AURA_DEFAULT_MODE
#define AURA_DEFAULT_MODE 1
#endif

// Цвет эффекта при включении
#ifndef AURA_DEFAULT_COLOR_R
#define AURA_DEFAULT_COLOR_R 0
#endif
#ifndef AURA_DEFAULT_COLOR_G
#define AURA_DEFAULT_COLOR_G 0
#endif
#ifndef AURA_DEFAULT_COLOR_B
#define AURA_DEFAULT_COLOR_B 64
#endif

// Общая яркость 0..255, применяется до лимита тока
#ifndef AURA_BRIGHTNESS
#define AURA_BRIGHTNESS 255
#endif

// Ток одного цвета одного LED при значении 255, мА
#ifndef AURA_LED_MA_PER_COLOR
#define AURA_LED_MA_PER_COLOR 20
#endif

// Правка 3.4: длина и ток по каждому физическому каналу (инициализаторы массивов, первые
// AURA_PHYSICAL_CHANNELS значений). По умолчанию все каналы одинаковые — из AURA_STRIP_LEDS и
// AURA_LED_MA_PER_COLOR. Каждая длина 1..AURA_LEDS_PER_CHANNEL (проверяется в src/main.cpp).
// Наборы для конкретной сборки — в include/profiles/*.h.
#ifndef AURA_STRIP_LEDS_LIST
#define AURA_STRIP_LEDS_LIST {AURA_STRIP_LEDS, AURA_STRIP_LEDS, AURA_STRIP_LEDS, AURA_STRIP_LEDS}
#endif

#ifndef AURA_LED_MA_PER_COLOR_LIST
#define AURA_LED_MA_PER_COLOR_LIST \
    {AURA_LED_MA_PER_COLOR, AURA_LED_MA_PER_COLOR, AURA_LED_MA_PER_COLOR, AURA_LED_MA_PER_COLOR}
#endif

// Яркость статусного диода 0..255 (в лимит тока не входит)
#ifndef AURA_STATUS_LED_BRIGHTNESS
#define AURA_STATUS_LED_BRIGHTNESS 128
#endif

// Пауза сброса WS2812B между кадрами, мкс
#ifndef AURA_LED_RESET_US
#define AURA_LED_RESET_US 300
#endif

// 1 = отладочная команда 0xDB (readback кадра), только для dev-сборки
#ifndef AURA_DEBUG_READBACK
#define AURA_DEBUG_READBACK 0
#endif

// ---------------- Отладка ----------------
// 1 = hex-лог входящих/исходящих пакетов
#ifndef AURA_DEBUG
#define AURA_DEBUG 0
#endif

// 0 = лог в UART (Serial1, GP0/GP1, 115200), 1 = в USB CDC
#ifndef AURA_DEBUG_USE_CDC
#define AURA_DEBUG_USE_CDC 0
#endif

// Проверки значений на этапе компиляции (только C++: файл может попасть и в C-код)
#ifdef __cplusplus
static_assert((AURA_RX_QUEUE_DEPTH) >= 2 && (((AURA_RX_QUEUE_DEPTH) & ((AURA_RX_QUEUE_DEPTH) - 1)) == 0),
              "AURA_RX_QUEUE_DEPTH должен быть степенью двойки (>= 2)");
static_assert((AURA_PHYSICAL_CHANNELS) >= 1 && (AURA_PHYSICAL_CHANNELS) <= 4,
              "AURA_PHYSICAL_CHANNELS должен быть в диапазоне 1..4");
static_assert((AURA_REPORTED_CHANNELS) <= (AURA_TOTAL_CHANNELS) && (AURA_TOTAL_CHANNELS) <= 8,
              "нужно AURA_REPORTED_CHANNELS <= AURA_TOTAL_CHANNELS <= 8");
static_assert((AURA_STRIP_LEDS) >= 1 && (AURA_STRIP_LEDS) <= (AURA_LEDS_PER_CHANNEL),
              "AURA_STRIP_LEDS должен быть в диапазоне 1..AURA_LEDS_PER_CHANNEL");
static_assert((AURA_LOGO_CHANNEL) < (AURA_TOTAL_CHANNELS), "AURA_LOGO_CHANNEL вне AURA_TOTAL_CHANNELS");
static_assert((AURA_STATUS_LED_CHANNEL) < (AURA_TOTAL_CHANNELS), "AURA_STATUS_LED_CHANNEL вне AURA_TOTAL_CHANNELS");
#endif
