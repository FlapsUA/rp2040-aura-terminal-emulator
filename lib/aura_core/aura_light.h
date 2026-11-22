// Состояние подсветки: режимы каналов, сборка Direct-кадров (контракт: docs/architecture.md, раздел 10).
// Чистый C++17: без Arduino и TinyUSB.
#pragma once

#include <cstddef>
#include <cstdint>

#include "config.h"

enum : uint8_t {  // номера режимов (protocol.md, раздел 5)
    AURA_MODE_OFF = 0,
    AURA_MODE_STATIC = 1,
    AURA_MODE_BREATHING = 2,
    AURA_MODE_FLASHING = 3,
    AURA_MODE_SPECTRUM_CYCLE = 4,
    AURA_MODE_RAINBOW = 5,
    AURA_MODE_DIRECT = 0xFF,
};

struct AuraChannelState {
    uint8_t mode;                                // режим канала
    uint8_t r, g, b;                             // цвет эффекта (из 0x3B)
    uint8_t direct[AURA_LEDS_PER_CHANNEL * 3];   // собираемый Direct-кадр (RGB)
    uint8_t frame[AURA_LEDS_PER_CHANNEL * 3];    // последний применённый кадр (RGB)
    uint16_t frame_len;                          // LED в последнем применённом кадре
    uint16_t pending_len;                        // max(offset+count) с прошлого apply, <= LEDS
    uint32_t frames;                             // сколько кадров применено
    uint8_t speed_effect;                        // id эффекта из 0x3C (правка 3.1; рендер пока не использует)
    uint8_t speed;                               // скорость из 0x3C
};

class AuraLightState {
public:
    // Все AURA_TOTAL_CHANNELS каналов: mode = AURA_DEFAULT_MODE, цвет = AURA_DEFAULT_COLOR_*,
    // буферы и счётчики = 0, dirty = true.
    AuraLightState();

    // Пакет 0x40 (Direct), 64 байта без Report ID
    void onDirect(const uint8_t pkt[AURA_REPORT_SIZE]);
    // Пакет 0x3B (эффект), 64 байта без Report ID
    void onEffect(const uint8_t pkt[AURA_REPORT_SIZE]);
    // Пакет 0x3C (скорость эффекта): pkt[1] = канал, pkt[3] = id эффекта, pkt[4] = speed
    void onSpeed(const uint8_t pkt[AURA_REPORT_SIZE]);

    // i < AURA_TOTAL_CHANNELS
    const AuraChannelState& channel(uint8_t i) const;

    // true, если с прошлого вызова было изменение; сбрасывает флаг
    bool consumeDirty();

private:
    AuraChannelState channels_[AURA_TOTAL_CHANNELS];
    bool dirty_;
};
