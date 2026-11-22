// Обработка команд протокола Aura (контракт: docs/architecture.md, разделы 5, 11 и 17).
#include "aura_protocol.h"

#include <cstring>

namespace {

// Смещения в ответе 0xB0 (индексы в reply, т.е. без Report ID)
constexpr size_t kConfigTableOffset = 3;    // reply[3..62] = table[0..59]
constexpr size_t kConfigTableSize = 60;
constexpr size_t kConfigTableChannels = 2;  // table[2] = число каналов
constexpr size_t kConfigTableMask = 3;      // table[3] = маска каналов (Armoury Crate, popcount)
constexpr size_t kConfigTableLedsHi = 6;    // table[6] = (LED на канал >> 8) & 0x0F
constexpr size_t kConfigTableLedsLo = 7;    // table[7] = LED на канал & 0xFF

static_assert(kConfigTableOffset + kConfigTableSize <= AURA_REPORT_SIZE, "таблица не влезает в ответ");

// Ответ readback (0xDB): reply[6 .. 6+3n) = RGB, n <= 19
constexpr size_t kReadbackDataOffset = 6;
constexpr size_t kReadbackMaxLeds = 19;

static_assert(kReadbackDataOffset + 3 * kReadbackMaxLeds <= AURA_REPORT_SIZE - 1,
              "readback должен помещаться в 63 байта IN-репорта");

}  // namespace

AuraProtocol::AuraProtocol(const char* fw_version, uint8_t channels)
    : AuraProtocol(fw_version, channels, nullptr) {}

AuraProtocol::AuraProtocol(const char* fw_version, uint8_t channels, AuraLightState* light)
    : channels_(channels), light_(light) {
    std::memset(fw_version_, 0, sizeof(fw_version_));
    if (fw_version != nullptr) {
        // Копируем не более 15 символов; остаток буфера уже нулевой
        for (size_t i = 0; i < kFwVersionMaxLen && fw_version[i] != '\0'; ++i) {
            fw_version_[i] = fw_version[i];
        }
    }
}

bool AuraProtocol::handle(const uint8_t pkt[AURA_REPORT_SIZE], uint8_t reply[AURA_REPORT_SIZE]) {
    if (pkt == nullptr || reply == nullptr) {
        return false;
    }

    switch (pkt[0]) {
        case AURA_CMD_FIRMWARE_VERSION:
            // reply[0]=0x02, reply[1..16] — строка версии с нулями, reply[16] всегда 0
            std::memset(reply, 0, AURA_REPORT_SIZE);
            reply[0] = AURA_REPLY_FIRMWARE;
            std::memcpy(reply + 1, fw_version_, kFwVersionMaxLen);
            return true;

        case AURA_CMD_CONFIG_TABLE:
            // reply[0]=0x30, reply[1]=reply[2]=0, reply[3..62] — таблица; ненулевые только
            // table[2] = channels, table[3] = маска каналов, table[6..7] = LED на канал (правка 3.1)
            std::memset(reply, 0, AURA_REPORT_SIZE);
            reply[0] = AURA_REPLY_CONFIG_TABLE;
            reply[kConfigTableOffset + kConfigTableChannels] = channels_;
            reply[kConfigTableOffset + kConfigTableMask] = static_cast<uint8_t>((AURA_CHANNEL_MASK) & 0xFF);
            reply[kConfigTableOffset + kConfigTableLedsHi] =
                static_cast<uint8_t>(((AURA_TABLE_LEDS_PER_CHANNEL) >> 8) & 0x0F);
            reply[kConfigTableOffset + kConfigTableLedsLo] = static_cast<uint8_t>((AURA_TABLE_LEDS_PER_CHANNEL) & 0xFF);
            return true;

        case AURA_CMD_DIRECT:
            if (light_ != nullptr) {
                light_->onDirect(pkt);
            }
            return false;

        case AURA_CMD_EFFECT_SPEED:
            if (light_ != nullptr) {
                light_->onSpeed(pkt);
            }
            return false;

        case AURA_CMD_EFFECT:
            if (light_ != nullptr) {
                light_->onEffect(pkt);
            }
            return false;

#if AURA_DEBUG_READBACK
        case AURA_CMD_DEBUG_READBACK:
            if (light_ == nullptr) {
                return false;  // без состояния подсветки — обычная неизвестная команда
            }
            fillReadback(pkt, reply);
            return true;
#endif

        default:
            return false;
    }
}

// Ответ 0xDB: reply[0]=0xDB, [1]=канал, [2..3]=смещение (LE), [4]=mode, [5]=n,
// [6 .. 6+3n) = RGB из frame начиная со смещения; остальное до reply[63] = 0.
void AuraProtocol::fillReadback(const uint8_t pkt[AURA_REPORT_SIZE], uint8_t reply[AURA_REPORT_SIZE]) const {
    std::memset(reply, 0, AURA_REPORT_SIZE);
    const uint8_t ch_idx = pkt[1];
    const size_t offset = static_cast<size_t>(pkt[2]) | (static_cast<size_t>(pkt[3]) << 8);

    reply[0] = AURA_CMD_DEBUG_READBACK;
    reply[1] = ch_idx;
    reply[2] = pkt[2];
    reply[3] = pkt[3];

    if (light_ == nullptr || ch_idx >= AURA_TOTAL_CHANNELS) {
        return;  // mode = 0, n = 0
    }
    const AuraChannelState& ch = light_->channel(ch_idx);
    reply[4] = ch.mode;
    if (offset >= AURA_LEDS_PER_CHANNEL) {
        return;  // n = 0
    }
    const size_t left = AURA_LEDS_PER_CHANNEL - offset;
    const size_t n = left < kReadbackMaxLeds ? left : kReadbackMaxLeds;
    reply[5] = static_cast<uint8_t>(n);
    std::memcpy(reply + kReadbackDataOffset, ch.frame + offset * 3, n * 3);
}
