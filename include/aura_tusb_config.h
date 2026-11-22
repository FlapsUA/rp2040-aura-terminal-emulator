// Конфигурация TinyUSB для эмулятора Aura Terminal.
// Подключается вместо стандартного tusb_config.h через
//   -DCFG_TUSB_CONFIG_FILE=\"aura_tusb_config.h\"   (см. platformio.ini),
// это штатный механизм tusb_option.h.
//
// Зачем: в Adafruit TinyUSB для RP2040 CFG_TUD_HID_EP_BUFSIZE = 64 задан без #ifndef.
// Наш репорт — Report ID (1 байт) + 64 байта данных = 65 байт. С буфером 64:
//  - tud_hid_n_report(id=0xEC, len=64) не проходит проверку tu_memcpy_s(..., 63, ..., 64)
//    и молча возвращает false — ответы 0x82/0xB0 никогда бы не ушли;
//  - OUT-транзакция завершалась бы на 64 байтах, последний байт данных (pkt[63]) терялся бы
//    и приходил отдельным «пакетом» длиной 1.
// Поэтому берём стандартный конфиг и переопределяем только размер HID-буфера.
// wMaxPacketSize endpoint'ов при этом остаётся 64 (предел Full Speed) — это делается
// в src/main.cpp; 65-байтный репорт идёт двумя транзакциями (64 + 1), что допустимо для HID.
//
// Флаг -D глобальный, и этот файл попадает в два контекста:
//  1) библиотека Adafruit TinyUSB и src/ — "tusb_config.h" там находится в
//     libraries/Adafruit_TinyUSB_Arduino/src (он подключает arduino/ports/rp2040/tusb_config_rp2040.h);
//     именно этот стек реально работает при USE_TINYUSB — здесь буфер увеличиваем;
//  2) файлы ядра arduino-pico (cores/rp2040: USB.h, sdkoverride/*_device.c — weak-заглушки
//     для встроенного стека pico-sdk) — там "tusb_config.h" находится в framework/include;
//     их конфиг оставляем как есть, ровно как было бы без этого файла.
#pragma once

#include "tusb_config.h"  // штатный конфиг для данной единицы трансляции

#ifdef _TUSB_CONFIG_RP2040_H_  // контекст 1: конфиг Adafruit TinyUSB для RP2040
#include "config.h"
#undef CFG_TUD_HID_EP_BUFSIZE
#define CFG_TUD_HID_EP_BUFSIZE ((AURA_REPORT_SIZE) + 1)
#endif
