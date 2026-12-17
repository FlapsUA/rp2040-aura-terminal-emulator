// Отрисовка каналов и лимит тока (контракт: docs/architecture.md, раздел 12).
#include "aura_render.h"

#include <cstring>

void aura_render_channel(const AuraChannelState& ch, uint8_t* rgb, size_t nleds) {
    if (rgb == nullptr || nleds == 0) {
        return;
    }
    switch (ch.mode) {
        case AURA_MODE_OFF:
            std::memset(rgb, 0, nleds * 3);
            break;

        case AURA_MODE_DIRECT: {
            // frame за пределами frame_len уже нулевой (см. onDirect), копируем буфер целиком
            const size_t n = nleds < AURA_LEDS_PER_CHANNEL ? nleds : AURA_LEDS_PER_CHANNEL;
            std::memcpy(rgb, ch.frame, n * 3);
            if (nleds > n) {
                std::memset(rgb + n * 3, 0, (nleds - n) * 3);
            }
            break;
        }

        default:
            // Этап 3: все прочие режимы (Static, Breathing, ... и неизвестные) — сплошной цвет
            for (size_t i = 0; i < nleds; ++i) {
                rgb[i * 3 + 0] = ch.r;
                rgb[i * 3 + 1] = ch.g;
                rgb[i * 3 + 2] = ch.b;
            }
            break;
    }
}

uint8_t aura_current_scale(const uint8_t* rgb, size_t nleds, uint32_t max_ma, uint32_t ma_per_color) {
    if (rgb == nullptr || nleds == 0) {
        return 255;
    }
    uint64_t sum = 0;
    const size_t nbytes = nleds * 3;
    for (size_t i = 0; i < nbytes; ++i) {
        sum += rgb[i];
    }
    const uint64_t est = sum * ma_per_color / 255u;
    if (est <= max_ma) {
        return 255;
    }
    // est > max_ma, поэтому результат < 255
    return static_cast<uint8_t>(255u * static_cast<uint64_t>(max_ma) / est);
}

void aura_scale_rgb(uint8_t* rgb, size_t nleds, uint8_t scale) {
    if (rgb == nullptr || scale == 255) {
        return;
    }
    const size_t nbytes = nleds * 3;
    const uint32_t s = scale;
    for (size_t i = 0; i < nbytes; ++i) {
        // floor(x / 255) без деления: на Cortex-M0+ нет UMULL, и x / 255 компилируется в вызов
        // __aeabi_uidiv. Тождество (x + 1 + (x >> 8)) >> 8 == x / 255 точно для 0 <= x <= 255*255
        // (проверено перебором), а здесь x = v * scale <= 255 * 254.
        const uint32_t x = static_cast<uint32_t>(rgb[i]) * s;
        rgb[i] = static_cast<uint8_t>((x + 1u + (x >> 8)) >> 8);
    }
}

uint8_t aura_current_scale_multi(const uint8_t* const* rgb, const size_t* nleds,
                                 const uint32_t* ma_per_color, size_t nch, uint32_t max_ma) {
    if (rgb == nullptr || nleds == nullptr || ma_per_color == nullptr || nch == 0) {
        return 255;
    }
    uint64_t est = 0;
    bool any = false;
    for (size_t c = 0; c < nch; ++c) {
        if (rgb[c] == nullptr || nleds[c] == 0) {
            continue;
        }
        any = true;
        uint64_t sum = 0;
        const size_t nbytes = nleds[c] * 3;
        for (size_t i = 0; i < nbytes; ++i) {
            sum += rgb[c][i];
        }
        est += sum * ma_per_color[c] / 255u;  // деление — по каждому каналу отдельно
    }
    if (!any || est <= max_ma) {
        return 255;
    }
    return static_cast<uint8_t>(255u * static_cast<uint64_t>(max_ma) / est);
}
