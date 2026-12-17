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

// Лимит тока по нескольким каналам с разным током LED (правка 3.4).
// est = Σ_c ( sum(байт rgb[c][0 .. 3*nleds[c])) * ma_per_color[c] / 255 ), считается в 64 битах
// (деление на 255 — для каждого канала отдельно, целочисленно вниз, затем сумма).
// est <= max_ma -> 255; иначе floor(255 * max_ma / est). nch == 0 или все nleds == 0 -> 255.
// При nch == 1 совпадает с aura_current_scale(rgb[0], nleds[0], max_ma, ma_per_color[0]).
uint8_t aura_current_scale_multi(const uint8_t* const* rgb, const size_t* nleds,
                                 const uint32_t* ma_per_color, size_t nch, uint32_t max_ma);
