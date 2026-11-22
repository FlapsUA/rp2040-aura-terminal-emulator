// Состояние подсветки (контракт: docs/architecture.md, раздел 10).
#include "aura_light.h"

#include <cstring>

namespace {

// Байты пакета 0x40 (индексы без Report ID, раздел 9)
constexpr uint8_t kDirectChannelMask = 0x0F;
constexpr uint8_t kDirectOverflow = 0x10;  // смещение >= 256
constexpr uint8_t kDirectApply = 0x80;     // последний пакет кадра
constexpr size_t kDirectDataOffset = 4;    // pkt[4 + 3k .. 6 + 3k] = R,G,B

static_assert(kDirectDataOffset + 3 * (AURA_DIRECT_LEDS_PER_PACKET) <= AURA_REPORT_SIZE,
              "AURA_DIRECT_LEDS_PER_PACKET LED не помещаются в пакет");
static_assert((AURA_LEDS_PER_CHANNEL) <= 0xFFFF, "frame_len/pending_len — uint16_t");
static_assert((AURA_TOTAL_CHANNELS) >= 1 && (AURA_TOTAL_CHANNELS) <= 16,  // канал в 0x40 — 4 бита
              "канал в пакете 0x40 кодируется 4 битами");

}  // namespace

AuraLightState::AuraLightState() : dirty_(true) {
    std::memset(channels_, 0, sizeof(channels_));
    for (auto& ch : channels_) {
        ch.mode = static_cast<uint8_t>(AURA_DEFAULT_MODE);
        ch.r = static_cast<uint8_t>(AURA_DEFAULT_COLOR_R);
        ch.g = static_cast<uint8_t>(AURA_DEFAULT_COLOR_G);
        ch.b = static_cast<uint8_t>(AURA_DEFAULT_COLOR_B);
    }
}

void AuraLightState::onDirect(const uint8_t pkt[AURA_REPORT_SIZE]) {
    if (pkt == nullptr) {
        return;
    }
    const uint8_t ch_idx = pkt[1] & kDirectChannelMask;
    if (ch_idx >= AURA_TOTAL_CHANNELS) {
        return;  // несуществующий канал — пакет игнорируется целиком
    }
    AuraChannelState& ch = channels_[ch_idx];

    const size_t base = static_cast<size_t>(pkt[2]) + ((pkt[1] & kDirectOverflow) ? 256u : 0u);
    const size_t count = pkt[3] < AURA_DIRECT_LEDS_PER_PACKET ? pkt[3] : AURA_DIRECT_LEDS_PER_PACKET;

    for (size_t k = 0; k < count; ++k) {
        const size_t led = base + k;
        if (led >= AURA_LEDS_PER_CHANNEL) {
            break;  // дальше LED только за пределами буфера — отбрасываются
        }
        std::memcpy(&ch.direct[led * 3], &pkt[kDirectDataOffset + 3 * k], 3);
    }

    size_t end = base + count;
    if (end > AURA_LEDS_PER_CHANNEL) {
        end = AURA_LEDS_PER_CHANNEL;
    }
    if (end > ch.pending_len) {
        ch.pending_len = static_cast<uint16_t>(end);
    }

    if (pkt[1] & kDirectApply) {
        const size_t len = ch.pending_len;
        std::memcpy(ch.frame, ch.direct, len * 3);
        std::memset(ch.frame + len * 3, 0, sizeof(ch.frame) - len * 3);
        ch.frame_len = ch.pending_len;
        ch.pending_len = 0;
        ++ch.frames;
        ch.mode = AURA_MODE_DIRECT;  // неявное переключение в Direct
        dirty_ = true;
        // direct после apply намеренно не очищается
    }
}

void AuraLightState::onEffect(const uint8_t pkt[AURA_REPORT_SIZE]) {
    if (pkt == nullptr) {
        return;
    }
    const uint8_t ch_idx = pkt[1];
    if (ch_idx >= AURA_TOTAL_CHANNELS) {
        return;
    }
    AuraChannelState& ch = channels_[ch_idx];
    ch.mode = pkt[3];
    ch.r = pkt[4];
    ch.g = pkt[5];
    ch.b = pkt[6];
    dirty_ = true;  // даже если значения не изменились
}

const AuraChannelState& AuraLightState::channel(uint8_t i) const {
    // Контракт требует i < AURA_TOTAL_CHANNELS; за пределами — последний канал, чтобы не выйти из массива
    return channels_[i < AURA_TOTAL_CHANNELS ? i : AURA_TOTAL_CHANNELS - 1];
}

bool AuraLightState::consumeDirty() {
    const bool was = dirty_;
    dirty_ = false;
    return was;
}

void AuraLightState::onSpeed(const uint8_t pkt[AURA_REPORT_SIZE]) {
    if (pkt == nullptr) {
        return;
    }
    const uint8_t ch_idx = pkt[1];  // весь байт — номер канала
    if (ch_idx >= AURA_TOTAL_CHANNELS) {
        return;
    }
    AuraChannelState& ch = channels_[ch_idx];
    ch.speed_effect = pkt[3];
    ch.speed = pkt[4];
    dirty_ = true;
}
