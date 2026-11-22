// Отладочная команда 0xDB (readback), раздел 11 контракта.
//
// Важно: AURA_DEBUG_READBACK должен быть одинаковым и в тесте, и в lib/aura_core/aura_protocol.cpp.
// #define в этом файле на библиотеку не действует (она компилируется отдельно), поэтому
// значение берётся из сборки (build_flags / PLATFORMIO_BUILD_FLAGS):
//  - AURA_DEBUG_READBACK == 0 (env:native по умолчанию): проверяется, что 0xDB без ответа,
//    тесты формата помечаются IGNORE;
//  - AURA_DEBUG_READBACK == 1: проверяется формат ответа.
// Запуск с readback без правки platformio.ini:
//   PLATFORMIO_BUILD_FLAGS=-DAURA_DEBUG_READBACK=1 pio test -e native -f test_readback
#include <unity.h>
#include <cstdint>
#include <cstddef>
#include <cstring>

#include "config.h"
#include "aura_light.h"
#include "aura_protocol.h"
#include "../test_aura_core/light_helpers.h"

using namespace lh;

void setUp() {}
void tearDown() {}

namespace {

const uint8_t RS = 0xA5;

// Запрос 0xDB: канал, смещение (LE), остальное — fill.
void make_rb(uint8_t* pkt, uint8_t ch, uint16_t offset, uint8_t fill = 0) {
    std::memset(pkt, fill, AURA_REPORT_SIZE);
    pkt[0] = 0xDB;
    pkt[1] = ch;
    pkt[2] = static_cast<uint8_t>(offset & 0xFF);
    pkt[3] = static_cast<uint8_t>(offset >> 8);
}

bool call(AuraProtocol& p, const uint8_t* pkt, uint8_t* reply) {
    std::memset(reply, RS, AURA_REPORT_SIZE);
    return p.handle(pkt, reply);
}

#if AURA_DEBUG_READBACK == 1
// Ожидаемый ответ по контракту для существующего канала.
void expected(const AuraChannelState& c, uint8_t ch, uint16_t offset, uint8_t* exp) {
    std::memset(exp, 0, AURA_REPORT_SIZE);
    exp[0] = 0xDB;
    exp[1] = ch;
    exp[2] = static_cast<uint8_t>(offset & 0xFF);
    exp[3] = static_cast<uint8_t>(offset >> 8);
    exp[4] = c.mode;
    size_t n = offset >= LEDS ? 0 : (LEDS - offset < 19 ? LEDS - offset : 19);
    exp[5] = static_cast<uint8_t>(n);
    std::memcpy(exp + 6, c.frame + offset * 3, n * 3);
}
#endif

}  // namespace

#if AURA_DEBUG_READBACK == 1

// Состояние: канал 0 — кадр OpenRGB (Direct), канал 1 — Static, без кадра.
struct Fixture {
    AuraLightState light;
    AuraProtocol proto;
    Fixture() : proto(AURA_FW_VERSION, AURA_REPORTED_CHANNELS, &light) {
        send_openrgb_frame(light, 0, LEDS, 301);
        light.consumeDirty();
    }
};

// Смещение 0: n = 19, данные frame[0..19), reply[63] = 0, весь ответ записан.
static void test_rb_offset0() {
    Fixture f;
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE], exp[AURA_REPORT_SIZE];
    make_rb(pkt, 0, 0);
    TEST_ASSERT_TRUE(call(f.proto, pkt, reply));
    expected(f.light.channel(0), 0, 0, exp);
    TEST_ASSERT_EQUAL_HEX8(19, exp[5]);
    TEST_ASSERT_EQUAL_HEX8(AURA_MODE_DIRECT, exp[4]);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, reply, AURA_REPORT_SIZE);
    TEST_ASSERT_EQUAL_HEX8(0, reply[63]);
}

// Разные смещения у конца буфера: n = min(19, LEDS - offset).
static void test_rb_offsets_near_end() {
    Fixture f;
    const uint16_t offs[] = {1, 19, 100, 101, 102, 110, 119};
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE], exp[AURA_REPORT_SIZE];
    for (uint16_t off : offs) {
        make_rb(pkt, 0, off);
        TEST_ASSERT_TRUE(call(f.proto, pkt, reply));
        expected(f.light.channel(0), 0, off, exp);
        TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, reply, AURA_REPORT_SIZE);
    }
}

// Смещение ≥ LEDS (в т.ч. старший байт): n = 0, данные нулевые.
static void test_rb_offset_out_of_range() {
    Fixture f;
    const uint16_t offs[] = {LEDS, 200, 255, 0x0100, 0x0105, 0xFFFF};
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE], exp[AURA_REPORT_SIZE];
    for (uint16_t off : offs) {
        make_rb(pkt, 0, off);
        TEST_ASSERT_TRUE(call(f.proto, pkt, reply));
        expected(f.light.channel(0), 0, off, exp);
        TEST_ASSERT_EQUAL_HEX8(0, exp[5]);
        TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, reply, AURA_REPORT_SIZE);
    }
}

// Режим канала отражается в reply[4]; Static-канал без кадра — нули.
static void test_rb_mode_and_other_channel() {
    Fixture f;
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE], exp[AURA_REPORT_SIZE];
    make_rb(pkt, 1, 0);
    TEST_ASSERT_TRUE(call(f.proto, pkt, reply));
    expected(f.light.channel(1), 1, 0, exp);
    TEST_ASSERT_EQUAL_HEX8(AURA_DEFAULT_MODE, exp[4]);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, reply, AURA_REPORT_SIZE);
    // После 0x3B канала 0 в Static: mode = 1, данные — всё ещё frame.
    make_effect(pkt, 0, AURA_MODE_STATIC, 1, 2, 3);
    TEST_ASSERT_FALSE(call(f.proto, pkt, reply));
    make_rb(pkt, 0, 0);
    TEST_ASSERT_TRUE(call(f.proto, pkt, reply));
    expected(f.light.channel(0), 0, 0, exp);
    TEST_ASSERT_EQUAL_HEX8(AURA_MODE_STATIC, reply[4]);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, reply, AURA_REPORT_SIZE);
}

// Канал ≥ TOTAL (правка 3.1): mode (reply[4]) = 0, n = 0, данные нулевые.
static void test_rb_channel_out_of_range() {
    Fixture f;
    const uint8_t chans[] = {AURA_TOTAL_CHANNELS, 0x0F, 0x10, 0x80, 0x84, 0xFF};
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE];
    for (uint8_t ch : chans) {
        make_rb(pkt, ch, 0);
        TEST_ASSERT_TRUE(call(f.proto, pkt, reply));
        TEST_ASSERT_EQUAL_HEX8(0xDB, reply[0]);
        TEST_ASSERT_EQUAL_HEX8(ch, reply[1]);
        TEST_ASSERT_EQUAL_HEX8(0, reply[2]);
        TEST_ASSERT_EQUAL_HEX8(0, reply[3]);
        TEST_ASSERT_EQUAL_HEX8(0, reply[4]);
        TEST_ASSERT_EQUAL_HEX8(0, reply[5]);
        for (size_t i = 6; i < AURA_REPORT_SIZE; ++i) TEST_ASSERT_EQUAL_HEX8(0, reply[i]);
    }
}

// Канал логотипа (4) читается как обычный канал (правка 3.1).
static void test_rb_logo_channel() {
    Fixture f;
    send_openrgb_frame(f.light, AURA_LOGO_CHANNEL, LEDS, 321);
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE], exp[AURA_REPORT_SIZE];
    const uint16_t offs[] = {0, 110};
    for (uint16_t off : offs) {
        make_rb(pkt, AURA_LOGO_CHANNEL, off);
        TEST_ASSERT_TRUE(call(f.proto, pkt, reply));
        expected(f.light.channel(AURA_LOGO_CHANNEL), AURA_LOGO_CHANNEL, off, exp);
        TEST_ASSERT_EQUAL_HEX8(AURA_MODE_DIRECT, exp[4]);
        TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, reply, AURA_REPORT_SIZE);
    }
}

// Мусор в pkt[4..63] не влияет; readback не меняет light.
static void test_rb_ignores_garbage_no_side_effects() {
    Fixture f;
    Snapshot before;
    take(f.light, before);
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE], exp[AURA_REPORT_SIZE];
    make_rb(pkt, 0, 50, 0xEE);
    pkt[2] = 50;
    pkt[3] = 0;
    TEST_ASSERT_TRUE(call(f.proto, pkt, reply));
    expected(f.light.channel(0), 0, 50, exp);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, reply, AURA_REPORT_SIZE);
    assert_same(f.light, before);
    TEST_ASSERT_FALSE(f.light.consumeDirty());
}

// Без light (2-аргументный конструктор и nullptr) — ответа нет.
static void test_rb_without_light() {
    AuraProtocol p2(AURA_FW_VERSION, AURA_REPORTED_CHANNELS);
    AuraProtocol p3(AURA_FW_VERSION, AURA_REPORTED_CHANNELS, nullptr);
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE];
    make_rb(pkt, 0, 0);
    TEST_ASSERT_FALSE(call(p2, pkt, reply));
    for (size_t i = 0; i < AURA_REPORT_SIZE; ++i) TEST_ASSERT_EQUAL_HEX8(RS, reply[i]);
    TEST_ASSERT_FALSE(call(p3, pkt, reply));
    for (size_t i = 0; i < AURA_REPORT_SIZE; ++i) TEST_ASSERT_EQUAL_HEX8(RS, reply[i]);
}

#else  // AURA_DEBUG_READBACK != 1

// Readback выключен: 0xDB — неизвестная команда, ответа нет.
static void test_rb_disabled_no_reply() {
    AuraLightState light;
    send_openrgb_frame(light, 0, LEDS, 311);
    AuraProtocol p(AURA_FW_VERSION, AURA_REPORTED_CHANNELS, &light);
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE];
    make_rb(pkt, 0, 0);
    TEST_ASSERT_FALSE(call(p, pkt, reply));
    for (size_t i = 0; i < AURA_REPORT_SIZE; ++i) TEST_ASSERT_EQUAL_HEX8(RS, reply[i]);
}

static void test_rb_format_skipped() {
    TEST_IGNORE_MESSAGE("AURA_DEBUG_READBACK != 1: 0xDB format not checked "
                        "(run: PLATFORMIO_BUILD_FLAGS=-DAURA_DEBUG_READBACK=1 pio test -e native -f test_readback)");
}

#endif

int main(int, char**) {
    UNITY_BEGIN();
#if AURA_DEBUG_READBACK == 1
    RUN_TEST(test_rb_offset0);
    RUN_TEST(test_rb_offsets_near_end);
    RUN_TEST(test_rb_offset_out_of_range);
    RUN_TEST(test_rb_mode_and_other_channel);
    RUN_TEST(test_rb_channel_out_of_range);
    RUN_TEST(test_rb_logo_channel);
    RUN_TEST(test_rb_ignores_garbage_no_side_effects);
    RUN_TEST(test_rb_without_light);
#else
    RUN_TEST(test_rb_disabled_no_reply);
    RUN_TEST(test_rb_format_skipped);
#endif
    return UNITY_END();
}
