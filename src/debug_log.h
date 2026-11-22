// Отладочный лог (контракт: docs/architecture.md, разделы 2 и 7).
// Включается AURA_DEBUG=1. При AURA_DEBUG=0 все функции пустые и вырезаются компилятором.
//
// Куда пишем:
//  - AURA_DEBUG_USE_CDC == 0 -> Serial1 (UART0, TX = GP0, RX = GP1, 115200).
//    В ядре arduino-pico с USE_TINYUSB объект Serial — это USB CDC (Adafruit_USBD_CDC),
//    а CDC в этом режиме выключен, поэтому лог идёт в аппаратный UART.
//  - AURA_DEBUG_USE_CDC == 1 -> Serial (USB CDC, CDC остаётся в составе устройства).
//
// Логирование вызывается только из loop(), никогда из USB-колбэка.
#pragma once

#include <Arduino.h>

#include "aura_hex.h"
#include "config.h"

#if AURA_DEBUG

#if AURA_DEBUG_USE_CDC
#define AURA_LOG_PORT Serial
#else
#define AURA_LOG_PORT Serial1
#endif

inline void aura_log_begin() {
#if !AURA_DEBUG_USE_CDC
    Serial1.setTX(0);  // GP0
    Serial1.setRX(1);  // GP1
#endif
    AURA_LOG_PORT.begin(115200);
}

inline void aura_log_text(const char* text) {
    AURA_LOG_PORT.println(text);
}

// Строка вида "RX EC 82 00 ...": tag, Report ID, затем 64 байта данных.
inline void aura_log_packet(const char* tag, const uint8_t* data, size_t len) {
    // 3 символа на байт ("XX ") с запасом на '\0'
    char hex[AURA_REPORT_SIZE * 3 + 1];
    aura_format_hex(data, len, hex, sizeof(hex));
    AURA_LOG_PORT.printf("%s %02X %s\r\n", tag, static_cast<unsigned>(AURA_REPORT_ID), hex);
}

inline void aura_log_dropped(uint32_t total) {
    AURA_LOG_PORT.printf("RX queue overflow, dropped total: %lu\r\n", static_cast<unsigned long>(total));
}

// Время подготовки кадра (render + яркость + лимит + GRB + запуск DMA) и коэффициент лимита тока
inline void aura_log_render(uint32_t us, uint8_t current_scale) {
    AURA_LOG_PORT.printf("frame: %lu us, current scale %u/255\r\n", static_cast<unsigned long>(us),
                         static_cast<unsigned>(current_scale));
}

#else  // AURA_DEBUG == 0

inline void aura_log_begin() {}
inline void aura_log_text(const char*) {}
inline void aura_log_packet(const char*, const uint8_t*, size_t) {}
inline void aura_log_dropped(uint32_t) {}
inline void aura_log_render(uint32_t, uint8_t) {}

#endif  // AURA_DEBUG
