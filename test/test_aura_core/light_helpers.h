// Общие помощники для тестов этапа 3 (AuraLightState, протокол, рендер).
#pragma once

#include <unity.h>
#include <cstdint>
#include <cstddef>
#include <cstring>

#include "config.h"
#include "aura_light.h"

namespace lh {

constexpr size_t LEDS = AURA_LEDS_PER_CHANNEL;
constexpr size_t PER_PKT = AURA_DIRECT_LEDS_PER_PACKET;

// Узнаваемый цвет LED номер led для «узора» seed (ни один компонент не равен 0).
inline uint8_t pat(uint32_t seed, size_t led, size_t comp) {
    return static_cast<uint8_t>(((seed * 53u + led * 7u + comp * 89u) % 254u) + 1u);
}

// Пакет 0x40: cmd = pkt[1] (канал | флаги), offset8 = pkt[2], count = pkt[3];
// RGB для k-го LED пакета берётся из узора seed для LED (logical_base + k), сколько влезает в 64 байта.
inline void make_direct(uint8_t* pkt, uint8_t cmd, uint8_t offset8, uint8_t count,
                        uint32_t seed, size_t logical_base) {
    std::memset(pkt, 0, AURA_REPORT_SIZE);
    pkt[0] = 0x40;
    pkt[1] = cmd;
    pkt[2] = offset8;
    pkt[3] = count;
    for (size_t k = 0; 4 + 3 * k + 2 < AURA_REPORT_SIZE; ++k)
        for (size_t c = 0; c < 3; ++c) pkt[4 + 3 * k + c] = pat(seed, logical_base + k, c);
}

// Пакет 0x40 для канала ch, смещение offset (< 256), count LED, apply по флагу.
inline void make_direct_simple(uint8_t* pkt, uint8_t ch, size_t offset, uint8_t count,
                               bool apply, uint32_t seed) {
    make_direct(pkt, static_cast<uint8_t>(ch | (apply ? 0x80 : 0x00)),
                static_cast<uint8_t>(offset), count, seed, offset);
}

// Пакет 0x3B: канал, режим, цвет.
inline void make_effect(uint8_t* pkt, uint8_t ch, uint8_t mode, uint8_t r, uint8_t g, uint8_t b) {
    std::memset(pkt, 0, AURA_REPORT_SIZE);
    pkt[0] = 0x3B;
    pkt[1] = ch;
    pkt[2] = 0;
    pkt[3] = mode;
    pkt[4] = r;
    pkt[5] = g;
    pkt[6] = b;
}

// Кадр как в OpenRGB: пакеты по 20 LED по возрастанию смещения, apply в последнем.
inline void send_openrgb_frame(AuraLightState& s, uint8_t ch, size_t nleds, uint32_t seed) {
    uint8_t pkt[AURA_REPORT_SIZE];
    for (size_t off = 0; off < nleds; off += PER_PKT) {
        size_t cnt = nleds - off < PER_PKT ? nleds - off : PER_PKT;
        bool last = off + cnt >= nleds;
        make_direct_simple(pkt, ch, off, static_cast<uint8_t>(cnt), last, seed);
        s.onDirect(pkt);
    }
}

// Проверить: buf (RGB) для LED [from, to) равен узору seed.
inline void assert_pattern(const uint8_t* buf, size_t from, size_t to, uint32_t seed) {
    for (size_t led = from; led < to; ++led)
        for (size_t c = 0; c < 3; ++c) TEST_ASSERT_EQUAL_HEX8(pat(seed, led, c), buf[led * 3 + c]);
}

// Проверить: buf (RGB) для LED [from, to) нулевой.
inline void assert_zero(const uint8_t* buf, size_t from, size_t to) {
    for (size_t i = from * 3; i < to * 3; ++i) TEST_ASSERT_EQUAL_HEX8(0, buf[i]);
}

// Поэлементное сравнение двух состояний канала.
inline void assert_channel_equal(const AuraChannelState& a, const AuraChannelState& b) {
    TEST_ASSERT_EQUAL_HEX8(a.mode, b.mode);
    TEST_ASSERT_EQUAL_HEX8(a.r, b.r);
    TEST_ASSERT_EQUAL_HEX8(a.g, b.g);
    TEST_ASSERT_EQUAL_HEX8(a.b, b.b);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(a.direct, b.direct, LEDS * 3);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(a.frame, b.frame, LEDS * 3);
    TEST_ASSERT_EQUAL_UINT16(a.frame_len, b.frame_len);
    TEST_ASSERT_EQUAL_UINT16(a.pending_len, b.pending_len);
    TEST_ASSERT_EQUAL_UINT32(a.frames, b.frames);
    TEST_ASSERT_EQUAL_HEX8(a.speed_effect, b.speed_effect);
    TEST_ASSERT_EQUAL_HEX8(a.speed, b.speed);
}

// Пакет 0x3C: канал, id эффекта (pkt[3]), скорость (pkt[4]).
inline void make_speed(uint8_t* pkt, uint8_t ch, uint8_t effect, uint8_t speed) {
    std::memset(pkt, 0, AURA_REPORT_SIZE);
    pkt[0] = 0x3C;
    pkt[1] = ch;
    pkt[3] = effect;
    pkt[4] = speed;
}

// Число единичных битов.
inline int popcount8(uint8_t v) {
    int n = 0;
    for (; v; v &= static_cast<uint8_t>(v - 1)) ++n;
    return n;
}

// Снимок всех каналов.
struct Snapshot {
    AuraChannelState ch[AURA_TOTAL_CHANNELS];
};

inline void take(const AuraLightState& s, Snapshot& snap) {
    for (uint8_t i = 0; i < AURA_TOTAL_CHANNELS; ++i) snap.ch[i] = s.channel(i);
}

inline void assert_same(const AuraLightState& s, const Snapshot& snap) {
    for (uint8_t i = 0; i < AURA_TOTAL_CHANNELS; ++i) assert_channel_equal(snap.ch[i], s.channel(i));
}

}  // namespace lh
