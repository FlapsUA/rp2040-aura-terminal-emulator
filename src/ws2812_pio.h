// Драйвер WS2812/WS2812B на PIO + DMA (решение: docs/adr/0001-led-output-pio-dma.md).
//
// Один экземпляр = одна лента (или один диод) = одна state machine PIO + один канал DMA.
// show() не блокирует: копирует кадр во внутренний буфер драйвера и запускает DMA в TX FIFO
// state machine. Пока идёт вывод (DMA, хвост FIFO/OSR и пауза сброса AURA_LED_RESET_US),
// busy() == true и show() отказывает — так DMA никогда не читает буфер, который сейчас
// перезаписывается, а вызывающий код может сразу готовить следующий кадр в своём буфере.
#pragma once

#include <cstddef>
#include <cstdint>

#include "config.h"
#include "hardware/pio.h"

class Ws2812Pio {
public:
    // Максимум LED на экземпляр (размер внутреннего буфера)
    static constexpr size_t kMaxLeds = AURA_LEDS_PER_CHANNEL;

    // Слово для show(): значимы старшие 24 бита в порядке передачи WS2812 — G, R, B.
    static constexpr uint32_t pack(uint8_t r, uint8_t g, uint8_t b) {
        return (static_cast<uint32_t>(g) << 24) | (static_cast<uint32_t>(r) << 16) |
               (static_cast<uint32_t>(b) << 8);
    }

    Ws2812Pio() = default;
    Ws2812Pio(const Ws2812Pio&) = delete;
    Ws2812Pio& operator=(const Ws2812Pio&) = delete;

    // Захватывает state machine sm в pio и свободный канал DMA, загружает программу
    // (один раз на блок PIO), настраивает пин. false — если sm занята, нет места под программу
    // или нет свободного DMA-канала.
    bool init(uint pin, PIO pio, uint sm);

    // true, пока предыдущий кадр выводится или не истекла пауза сброса
    bool busy() const;

    // Запустить вывод n слов (см. pack()); n > kMaxLeds обрезается.
    // Возвращает сразу. false — драйвер не инициализирован или занят (кадр не принят).
    bool show(const uint32_t* grb, size_t n);

private:
    PIO pio_ = nullptr;
    uint sm_ = 0;
    int dma_ = -1;
    bool ready_ = false;
    uint64_t idle_at_us_ = 0;  // момент, после которого линия гарантированно в reset
    uint32_t buf_[kMaxLeds] = {};
};
