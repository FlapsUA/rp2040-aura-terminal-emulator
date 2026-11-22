// Отрисовка каналов и лимит тока (контракт: docs/architecture.md, раздел 12).
// Чистый C++17: без Arduino и TinyUSB.
#pragma once

#include <cstddef>
#include <cstdint>

#include "aura_light.h"

// Отрисовать канал в rgb (nleds LED, RGB). Этап 3: OFF -> чёрный; DIRECT -> frame
// (LED >= AURA_LEDS_PER_CHANNEL -> чёрный); любой другой режим -> все LED = (r,g,b).
void aura_render_channel(const AuraChannelState& ch, uint8_t* rgb, size_t nleds);

// Коэффициент лимита тока: est = sum(всех байт rgb) * ma_per_color / 255 (целочисленно, 64-бит).
// est <= max_ma -> 255; иначе floor(255 * max_ma / est). nleds == 0 -> 255.
uint8_t aura_current_scale(const uint8_t* rgb, size_t nleds, uint32_t max_ma, uint32_t ma_per_color);

// v = v * scale / 255 для каждого байта (целочисленно, вниз); scale == 255 не меняет ничего.
void aura_scale_rgb(uint8_t* rgb, size_t nleds, uint8_t scale);
