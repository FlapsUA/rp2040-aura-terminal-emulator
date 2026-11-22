// Обработка команд протокола Aura (контракт: docs/architecture.md, разделы 5 и 11).
// Чистый C++17: без Arduino и TinyUSB.
#pragma once

#include <cstddef>
#include <cstdint>

#include "aura_light.h"
#include "config.h"

enum : uint8_t {
    AURA_CMD_FIRMWARE_VERSION = 0x82,
    AURA_CMD_CONFIG_TABLE     = 0xB0,
    AURA_CMD_EFFECT           = 0x3B,
    AURA_CMD_DIRECT           = 0x40,
    AURA_CMD_EFFECT_SPEED     = 0x3C,  // правка 3.1: скорость эффекта (Armoury Crate)
    AURA_REPLY_FIRMWARE       = 0x02,
    AURA_REPLY_CONFIG_TABLE   = 0x30,
};

// Отладочная команда readback (только при AURA_DEBUG_READBACK == 1 и light != nullptr)
enum : uint8_t {
    AURA_CMD_DEBUG_READBACK = 0xDB,
};

class AuraProtocol {
public:
    // Максимальная длина строки версии (без '\0')
    static constexpr size_t kFwVersionMaxLen = 15;

    // fw_version — строка, копируется не более 15 символов; channels — значение table[2].
    // Равносилен конструктору с light = nullptr: 0x40/0x3B принимаются без действия.
    AuraProtocol(const char* fw_version, uint8_t channels);

    // light — состояние подсветки, куда идут 0x40 (onDirect), 0x3B (onEffect) и 0x3C (onSpeed);
    // может быть nullptr.
    AuraProtocol(const char* fw_version, uint8_t channels, AuraLightState* light);

    // Обработать один пакет (64 байта без ID). Если нужен ответ — заполняет reply (64 байта)
    // и возвращает true; иначе возвращает false и reply не трогает.
    bool handle(const uint8_t pkt[AURA_REPORT_SIZE], uint8_t reply[AURA_REPORT_SIZE]);

private:
    void fillReadback(const uint8_t pkt[AURA_REPORT_SIZE], uint8_t reply[AURA_REPORT_SIZE]) const;

    char fw_version_[kFwVersionMaxLen + 1];  // всегда завершена '\0'
    uint8_t channels_;
    AuraLightState* light_;
};
